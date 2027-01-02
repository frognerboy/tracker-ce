// PTFX_NAME: Speech Gen
// PTFX_AUTHOR: Sandroid
// PTFX_FLAGS: GENERATOR
// PTFX_SCRATCH: 16384
//
// Formant speech synthesizer (Amiga Say homage).
// Uses public-domain NRL Report 7948 (1976) English letter-to-phoneme rules
// paired with a Klatt-style cascade/parallel formant vocal tract model.

#include "tracker_plugin.h"

const PluginParam PLUGIN_PARAMS[8] = {
    PTFX_PARAM_TEXT("Text", "HELLO WORLD"),
    PTFX_PARAM_LIST("Voice", 0, "Male|Female"),
    PTFX_PARAM_LIST("Mode", 0, "Natural|Robot|Whisper"),
    PTFX_PARAM_INT("Pitch", 65.0f, 320.0f, 110.0f, 1.0f, " Hz"),
    PTFX_PARAM_INT("Speed", 40.0f, 400.0f, 150.0f, 5.0f, " WPM"),
    PTFX_PARAM_INT("Mouth", 50.0f, 200.0f, 100.0f, 2.0f, " %"),
    PTFX_PARAM_INT("Throat", 50.0f, 200.0f, 100.0f, 2.0f, " %"),
    PTFX_PARAM_LIST("Grime", 0, "Clean|Amiga 8b|Lo-Fi")
};

#define SAY_INTERNAL_SR 22050.0f
#define SAY_MAX_TEXT    64
#define SAY_MAX_PHONES  256
#define SAY_MAX_SECONDS 10
#define SAY_MAX_SAMPLES (44100u * SAY_MAX_SECONDS)
#define SAY_PI          3.14159265f

#include "speech_phonemes.h"

// ============================================================================
// Resonator & Synth Runtime State (placed in scratch_mem!)
// ============================================================================
typedef struct {
    float a;
    float b;
    float c;
    float y1;
    float y2;
    float x1;
    float x2;
} Resonator;

typedef struct {
    uint8_t  phone_id;
    uint8_t  stress;
    uint16_t dur_samples; // at 22050 Hz
} QueuedPhone;

typedef struct {
    QueuedPhone queue[SAY_MAX_PHONES];
    uint16_t    queue_len;
    uint16_t    queue_pos;
    uint32_t    phone_sample_idx;
    uint32_t    total_internal_samples;
    uint32_t    rendered_internal_samples;
    uint8_t     is_question;
    uint8_t     prepared;

    // Expanded uppercase text buffer
    char        expanded[192];

    // Current interpolated formant parameters
    float cur_f1, cur_f2, cur_f3;
    float cur_bw1, cur_bw2, cur_bw3;
    float cur_fr_f, cur_fr_bw;
    float cur_v_gain, cur_n_gain;
    float cur_pitch;

    // Resonators
    Resonator r1, r2, r3, r4;
    Resonator r_fric;

    // Glottal & noise oscillator state
    float    glot_phase;
    float    prev_glot;
    float    lp_state;
    float    prev_internal_sample;
    float    curr_internal_sample;
    uint8_t  upsample_phase;
    uint8_t  lofi_hold_count;
    float    lofi_held_sample;
    uint32_t rng_state;
} SayState;

// Static parameters (tiny footprint in .bss)
static const PtfxHostApi* s_host = 0;
static SayState*          s_st   = 0;

static uint8_t s_voice  = 0;      // 0=Male, 1=Female
static uint8_t s_mode   = 0;      // 0=Natural, 1=Robot, 2=Whisper
static float   s_pitch  = 110.0f; // Hz
static float   s_speed  = 150.0f; // WPM
static float   s_mouth  = 100.0f; // %
static float   s_throat = 100.0f; // %
static uint8_t s_grime  = 1;      // 0=Clean, 1=Amiga 8b, 2=Lo-Fi

static void push_phone(SayState* st, uint8_t ph, uint8_t stress) {
    if (ph == PH_SIL || ph >= PH_COUNT) return;
    // Expand diphthongs into smooth two-part vowel sequences
    if (ph == PH_AY) { push_phone(st, PH_AA, stress); push_phone(st, PH_IY, 0); return; }
    if (ph == PH_AW) { push_phone(st, PH_AA, stress); push_phone(st, PH_UW, 0); return; }
    if (ph == PH_OY) { push_phone(st, PH_AO, stress); push_phone(st, PH_IY, 0); return; }

    if (st->queue_len >= SAY_MAX_PHONES) return;
    float speed_scale = 150.0f / (s_speed > 20.0f ? s_speed : 150.0f);
    float ms = (float)kPhoneTable[ph].dur_ms * speed_scale;
    if (stress && (kPhoneTable[ph].flags & PF_VOWEL)) {
        ms *= 1.15f;
    }
    uint32_t samps = (uint32_t)(ms * (SAY_INTERNAL_SR / 1000.0f));
    if (samps < 110u) samps = 110u;
    if (samps > 12000u) samps = 12000u;

    st->queue[st->queue_len].phone_id = ph;
    st->queue[st->queue_len].stress = stress;
    st->queue[st->queue_len].dur_samples = (uint16_t)samps;
    st->queue_len++;
    st->total_internal_samples += samps;
}

#include "speech_text.h"

// ============================================================================
// Klatt-Style Formant Resonator DSP
// ============================================================================
static inline void resonator_set(Resonator* r, float freq, float bw) {
    if (!s_host || !s_host->expf || !s_host->cosf) return;
    if (freq < 80.0f) freq = 80.0f;
    if (freq > 9500.0f) freq = 9500.0f;
    if (bw < 35.0f) bw = 35.0f;
    float r_mag = s_host->expf(-SAY_PI * bw / SAY_INTERNAL_SR);
    r->c = -(r_mag * r_mag);
    r->b = 2.0f * r_mag * s_host->cosf(2.0f * SAY_PI * freq / SAY_INTERNAL_SR);
    r->a = 1.0f - r->b - r->c;
}

static inline float resonator_tick(Resonator* r, float x) {
    float y = r->a * x + r->b * r->y1 + r->c * r->y2;
    r->y2 = r->y1;
    r->y1 = y;
    return y;
}

static inline void bandpass_set(Resonator* r, float freq, float bw) {
    if (!s_host || !s_host->expf || !s_host->cosf) return;
    if (freq < 200.0f) freq = 200.0f;
    if (freq > 8000.0f) freq = 8000.0f;
    if (bw < 150.0f) bw = 150.0f;
    float r_mag = s_host->expf(-SAY_PI * bw / SAY_INTERNAL_SR);
    r->c = -(r_mag * r_mag);
    r->b = 2.0f * r_mag * s_host->cosf(2.0f * SAY_PI * freq / SAY_INTERNAL_SR);
    // Constant peak-gain bandpass: zeros at DC and Nyquist, bounded ~1.0x at freq
    r->a = (1.0f - r_mag) * 0.70f;
}

static inline float bandpass_tick(Resonator* r, float x) {
    float y = r->a * (x - r->x2) + r->b * r->y1 + r->c * r->y2;
    r->x2 = r->x1;
    r->x1 = x;
    r->y2 = r->y1;
    r->y1 = y;
    return y;
}

static inline float next_noise(SayState* st) {
    st->rng_state = st->rng_state * 1664525u + 1013904223u;
    int32_t v = (int32_t)(st->rng_state >> 8) - 8388608;
    return (float)v * (1.0f / 8388608.0f);
}

static void prepare_utterance(void) {
    if (!s_st) return;
    const char* txt = (s_host && s_host->get_text_param)
                        ? s_host->get_text_param(0)
                        : "HELLO TRACKER";
    text_to_phonemes(s_st, txt);

    // Inform host of exact output length (2x internal 22.05 kHz samples -> 44.1 kHz)
    uint32_t out_samples = s_st->total_internal_samples * 2u;
    if (out_samples < 4410u) out_samples = 4410u;
    if (out_samples > SAY_MAX_SAMPLES) out_samples = SAY_MAX_SAMPLES;
    if (s_host && s_host->set_extra_samples) {
        s_host->set_extra_samples(0u, out_samples);
    }

    s_st->queue_pos = 0;
    s_st->phone_sample_idx = 0;
    s_st->rendered_internal_samples = 0;
    s_st->cur_f1 = 500.0f;  s_st->cur_f2 = 1500.0f; s_st->cur_f3 = 2500.0f;
    s_st->cur_bw1 = 100.0f; s_st->cur_bw2 = 150.0f; s_st->cur_bw3 = 200.0f;
    s_st->cur_fr_f = 3000.0f; s_st->cur_fr_bw = 1000.0f;
    s_st->cur_v_gain = 0.0f; s_st->cur_n_gain = 0.0f;
    s_st->cur_pitch = s_pitch * (s_voice ? 1.55f : 1.0f);

    if (s_host && s_host->memset) {
        s_host->memset(&s_st->r1, 0, sizeof(Resonator));
        s_host->memset(&s_st->r2, 0, sizeof(Resonator));
        s_host->memset(&s_st->r3, 0, sizeof(Resonator));
        s_host->memset(&s_st->r4, 0, sizeof(Resonator));
        s_host->memset(&s_st->r_fric, 0, sizeof(Resonator));
    }
    resonator_set(&s_st->r4, s_voice ? 3900.0f : 3450.0f, 260.0f);

    s_st->glot_phase = 0.0f;
    s_st->prev_glot = 0.0f;
    s_st->lp_state = 0.0f;
    s_st->prev_internal_sample = 0.0f;
    s_st->curr_internal_sample = 0.0f;
    s_st->upsample_phase = 0;
    s_st->lofi_hold_count = 0;
    s_st->lofi_held_sample = 0.0f;
    s_st->rng_state = 0x12345678u;
    s_st->prepared = 1;
}

static float render_internal_sample(SayState* st) {
    if (st->queue_pos >= st->queue_len) {
        return 0.0f;
    }

    const QueuedPhone* qp = &st->queue[st->queue_pos];
    const PhoneDef* pd = &kPhoneTable[qp->phone_id];

    // Vocal tract scaling: Male (1.0) vs Female (1.18) + Throat/Mouth knobs
    float sex_scale    = s_voice ? 1.18f : 1.0f;
    float throat_scale = (s_throat / 100.0f) * sex_scale;
    float mouth_scale  = (s_mouth  / 100.0f) * sex_scale;

    // Anticipatory coarticulation: during silence/pauses, pre-position formants
    // toward the upcoming phoneme so word-initial W/L/R/stops start on target!
    const PhoneDef* formant_pd = pd;
    if (pd->v_gain == 0 && pd->n_gain == 0 && (st->queue_pos + 1u) < st->queue_len) {
        const PhoneDef* next_pd = &kPhoneTable[st->queue[st->queue_pos + 1u].phone_id];
        if (next_pd->v_gain > 0 || next_pd->n_gain > 0) {
            formant_pd = next_pd;
        }
    }

    float tgt_f1  = (float)formant_pd->f1 * throat_scale;
    float tgt_f2  = (float)formant_pd->f2 * mouth_scale;
    float tgt_f3  = (float)formant_pd->f3 * mouth_scale;
    float tgt_bw1 = (float)formant_pd->bw1;
    float tgt_bw2 = (float)formant_pd->bw2;
    float tgt_bw3 = (float)formant_pd->bw3;
    float tgt_frf = (float)formant_pd->fric_f * (s_voice ? 1.08f : 1.0f);
    float tgt_frb = (float)formant_pd->fric_bw;

    float tgt_v = (float)pd->v_gain * 0.01f;
    float tgt_n = (float)pd->n_gain * 0.01f;

    // Stops & Affricates with authentic English VOT (Voice Onset Time)
    float stop_asp = 0.0f;
    if (pd->flags & PF_STOP) {
        float prog = (float)st->phone_sample_idx / (float)(qp->dur_samples > 0 ? qp->dur_samples : 1);
        if (pd->flags & PF_VOICED) {
            // Voiced B/D/G: voiced closure bar -> gentle burst -> immediate voice onset
            if (prog < 0.55f) {
                tgt_n = 0.0f;
                tgt_v = 0.24f;
            } else if (prog < 0.75f) {
                float u = (prog - 0.55f) / 0.20f;
                float tri = (u < 0.35f) ? (u / 0.35f) : ((1.0f - u) / 0.65f);
                tgt_n = (float)pd->n_gain * 0.01f * tri;
                tgt_v = 0.55f;
            } else {
                tgt_n = 0.0f;
                tgt_v = 0.85f;
            }
        } else {
            // Unvoiced P/T/K: silent closure -> crisp burst -> 30-35ms breathy VOT aspiration
            if (prog < 0.42f) {
                tgt_n = 0.0f;
                tgt_v = 0.0f;
            } else if (prog < 0.60f) {
                float u = (prog - 0.42f) / 0.18f;
                float tri = (u < 0.30f) ? (u / 0.30f) : ((1.0f - u) / 0.70f);
                tgt_n = (float)pd->n_gain * 0.01f * tri;
                tgt_v = 0.0f;
                stop_asp = 0.28f * tri;
            } else {
                float u = (prog - 0.60f) / 0.40f;
                tgt_n = 0.0f;
                tgt_v = 0.0f;
                stop_asp = 0.34f * (1.0f - 0.65f * u);
            }
        }
    } else if (pd->flags & PF_AFFRIC) {
        // Affricates CH / JH: tight closure (0..38%) -> punchy fricative release (38..100%)
        float prog = (float)st->phone_sample_idx / (float)(qp->dur_samples > 0 ? qp->dur_samples : 1);
        if (prog < 0.38f) {
            tgt_n = 0.0f;
            tgt_v = (pd->flags & PF_VOICED) ? 0.22f : 0.0f;
        } else {
            float u = (prog - 0.38f) / 0.62f;
            float env = (u < 0.15f) ? (u / 0.15f) : (1.0f - 0.25f * u);
            tgt_n = (float)pd->n_gain * 0.01f * env;
            tgt_v = (pd->flags & PF_VOICED) ? ((float)pd->v_gain * 0.01f) : 0.0f;
        }
    }

    // Whisper mode: replace voicing with soft aspirated airflow through formants
    int is_whisper = (s_mode == 2);
    float asp_amp = stop_asp;
    if (is_whisper) {
        asp_amp += tgt_v * 0.65f;
        tgt_v = 0.0f;
    } else if (pd->flags & PF_ASPIRATED) {
        asp_amp += tgt_n * 0.70f;
        tgt_n = 0.0f;
    }

    // Smooth coarticulation (update coefficients every 16 internal samples = ~0.72 ms)
    if ((st->rendered_internal_samples & 15u) == 0u) {
        int is_silent_pause = (pd->v_gain == 0 && pd->n_gain == 0);
        float alpha = is_silent_pause ? 0.45f : ((pd->flags & PF_STOP) ? 0.30f : 0.14f);
        st->cur_f1  += (tgt_f1  - st->cur_f1)  * alpha;
        st->cur_f2  += (tgt_f2  - st->cur_f2)  * alpha;
        st->cur_f3  += (tgt_f3  - st->cur_f3)  * alpha;
        st->cur_bw1 += (tgt_bw1 - st->cur_bw1) * alpha;
        st->cur_bw2 += (tgt_bw2 - st->cur_bw2) * alpha;
        st->cur_bw3 += (tgt_bw3 - st->cur_bw3) * alpha;
        st->cur_fr_f  += (tgt_frf - st->cur_fr_f) * 0.25f;
        st->cur_fr_bw += (tgt_frb - st->cur_fr_bw) * 0.25f;

        resonator_set(&st->r1, st->cur_f1, st->cur_bw1);
        resonator_set(&st->r2, st->cur_f2, st->cur_bw2);
        resonator_set(&st->r3, st->cur_f3, st->cur_bw3);
        bandpass_set(&st->r_fric, st->cur_fr_f, st->cur_fr_bw);

        // Pitch contour (Natural vs Robot)
        float base_f0 = s_pitch * (s_voice ? 1.55f : 1.0f);
        if (base_f0 > 450.0f) base_f0 = 450.0f;
        float tgt_pitch = base_f0;
        if (s_mode == 0) {
            float utt_prog = (st->total_internal_samples > 0)
                               ? ((float)st->rendered_internal_samples / (float)st->total_internal_samples)
                               : 0.0f;
            // Natural sentence declination, or rising intonation for questions
            float contour = 1.08f - 0.20f * utt_prog;
            if (st->is_question && utt_prog > 0.72f) {
                float q = (utt_prog - 0.72f) / 0.28f;
                contour += 0.34f * q;
            }
            if (qp->stress) contour += 0.07f;
            tgt_pitch = base_f0 * contour;
        }
        st->cur_pitch += (tgt_pitch - st->cur_pitch) * 0.12f;
    }

    // Per-sample smooth amplitude ramps to prevent clicks
    st->cur_v_gain += (tgt_v - st->cur_v_gain) * 0.025f;
    st->cur_n_gain += (tgt_n - st->cur_n_gain) * 0.035f;

    // Glottal pulse generator (Rosenberg-style opening/closing + lip radiation diff)
    st->glot_phase += st->cur_pitch / SAY_INTERNAL_SR;
    if (st->glot_phase >= 1.0f) st->glot_phase -= 1.0f;

    float glot = 0.0f;
    if (st->glot_phase < 0.40f) {
        float t = st->glot_phase / 0.40f;
        glot = 0.5f * (1.0f - s_host->cosf(SAY_PI * t));
    } else if (st->glot_phase < 0.60f) {
        float t = (st->glot_phase - 0.40f) / 0.20f;
        glot = s_host->cosf(0.5f * SAY_PI * t);
    }
    // Lip radiation first-difference (boosts F2/F3 clarity)
    float glot_rad = (glot - 0.86f * st->prev_glot) * 2.3f;
    st->prev_glot = glot;

    float white = next_noise(st);

    // Cascade vocal tract path (glottal + aspiration)
    float tract_in = glot_rad * st->cur_v_gain + white * asp_amp * 0.45f;
    float y = resonator_tick(&st->r1, tract_in);
    y = resonator_tick(&st->r2, y);
    y = resonator_tick(&st->r3, y);
    y = resonator_tick(&st->r4, y);

    // Parallel fricative/burst noise path (pitch-modulated for voiced fricatives like Z/V/DH)
    float fric_mod = ((pd->flags & (PF_VOICED | PF_FRIC)) == (PF_VOICED | PF_FRIC))
                       ? (0.35f + 0.65f * glot)
                       : 1.0f;
    float fric = bandpass_tick(&st->r_fric, white * st->cur_n_gain * fric_mod * 0.45f);

    float out = y * 0.62f + fric * 0.45f;

    // Advance phoneme position
    st->phone_sample_idx++;
    st->rendered_internal_samples++;
    if (st->phone_sample_idx >= qp->dur_samples) {
        st->phone_sample_idx = 0;
        st->queue_pos++;
    }

    return out;
}

// ============================================================================
// .ptfx Plugin Entry Points
// ============================================================================
void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_st = (scratch_mem && scratch_size >= sizeof(SayState)) ? (SayState*)scratch_mem : 0;
    s_voice  = 0;
    s_mode   = 0;
    s_pitch  = 110.0f;
    s_speed  = 150.0f;
    s_mouth  = 100.0f;
    s_throat = 100.0f;
    s_grime  = 1;
    if (s_st && s_host && s_host->memset) {
        s_host->memset(s_st, 0, sizeof(SayState));
    }
}

void plugin_set_param(uint8_t index, float value) {
    if      (index == 1) s_voice  = (uint8_t)(value + 0.5f);
    else if (index == 2) s_mode   = (uint8_t)(value + 0.5f);
    else if (index == 3) s_pitch  = value;
    else if (index == 4) s_speed  = value;
    else if (index == 5) s_mouth  = value;
    else if (index == 6) s_throat = value;
    else if (index == 7) s_grime  = (uint8_t)(value + 0.5f);
    if (s_st) {
        s_st->prepared = 0;
    }
    // Recompute expected length whenever parameters or text change
    prepare_utterance();
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    (void)in;
    if (!s_st || !out || !out[0]) return 0;

    if (!s_st->prepared) {
        prepare_utterance();
    }
    if (s_st->queue_pos >= s_st->queue_len) {
        return 0;
    }

    uint32_t produced = 0;
    for (uint32_t i = 0; i < samples; i++) {
        if (s_st->queue_pos >= s_st->queue_len && s_st->upsample_phase == 0) {
            break;
        }

        float sample_val;
        if (s_st->upsample_phase == 0) {
            s_st->prev_internal_sample = s_st->curr_internal_sample;
            s_st->curr_internal_sample = render_internal_sample(s_st);
            s_st->upsample_phase = 1;
            sample_val = (s_grime == 0)
                           ? 0.5f * (s_st->prev_internal_sample + s_st->curr_internal_sample)
                           : s_st->curr_internal_sample;
        } else {
            s_st->upsample_phase = 0;
            sample_val = s_st->curr_internal_sample;
        }

        // Soft saturation for loud formant peaks with punchy sample level
        if (s_host && s_host->tanhf) {
            sample_val = s_host->tanhf(sample_val * 1.85f);
        }

        // Grime modes: 0=Clean, 1=Amiga 8-bit Paula DAC + gentle analog output filter, 2=Lo-Fi 11kHz/6-bit
        if (s_grime == 1) {
            // Rounded 8-bit signed PCM quantization (avoids harsh zero-crossing fuzz) + warm LED filter
            float scaled = sample_val * 127.0f;
            int32_t qi = (int32_t)(scaled >= 0.0f ? (scaled + 0.5f) : (scaled - 0.5f));
            float q = (float)qi * (1.0f / 127.0f);
            s_st->lp_state += (q - s_st->lp_state) * 0.52f;
            sample_val = s_st->lp_state;
        } else if (s_grime == 2) {
            if (s_st->lofi_hold_count == 0) {
                s_st->lofi_held_sample = (float)((int32_t)(sample_val * 31.0f)) * (1.0f / 31.0f);
                s_st->lofi_hold_count = 3;
            } else {
                s_st->lofi_hold_count--;
            }
            sample_val = s_st->lofi_held_sample;
        }

        int16_t pcm = (int16_t)SATURATE_16BIT((int32_t)(sample_val * 31000.0f));
        for (uint8_t ch = 0; ch < channels; ch++) {
            if (out[ch]) out[ch][i] = pcm;
        }
        produced++;
    }

    return (int32_t)produced;
}
