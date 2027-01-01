// PTFX_NAME: Robot Voice
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: GENERATOR
// PTFX_SCRATCH: 24576
//
// A machine that sings its text on one note. The sound is a wave with a fixed pitch behind the filters of a
// vocoder, which open as the formants of a voice would have them. Each syllable begins on a step of the
// beat, and the sample is a whole number of steps long.

#include "tracker_plugin.h"

const PluginParam PLUGIN_PARAMS[12] = {
    PTFX_PARAM_TEXT("Text", "I AM A MACHINE"),
    PTFX_PARAM_LIST("Note", 0, "C|C#|D|D#|E|F|F#|G|G#|A|A#|B"),
    PTFX_PARAM_INT("Octave", -3.0f, 5.0f, 2.0f, 1.0f, ""),
    PTFX_PARAM_INT("BPM", 40.0f, 300.0f, 120.0f, 1.0f, ""),
    PTFX_PARAM_LIST("Step", 3, "1/32|1/16|1/8T|1/8|1/4T|1/4|1/2|1/1"),
    PTFX_PARAM_INT("Gate", 10.0f, 100.0f, 100.0f, 1.0f, "%"),
    PTFX_PARAM_LIST("Chord", 0, "Off|Octave|Fifth|Minor|Major|Sus 4"),
    PTFX_PARAM_LIST("Wave", 0, "Saw|Pulse|Square|Thick"),
    PTFX_PARAM_INT("Formant", -12.0f, 12.0f, 0.0f, 1.0f, "st"),
    PTFX_PARAM_LIST("Bands", 3, "8|12|16|20"),
    PTFX_PARAM_INT("Hiss", 0.0f, 100.0f, 50.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Smooth", 0.0f, 100.0f, 45.0f, 1.0f, "%")
};

#include "../speech_phonemes.h"

#define RATE             44100.0f
#define SAY_MAX_PHONES   256
#define MAX_SEGMENTS     300
#define MAX_BANDS        20
#define CONTROL          64
#define MAX_SAMPLES      441000u

typedef struct {
    uint8_t phone_id;
    uint8_t is_second; // the other half of a diphthong
} QueuedPhone;

typedef struct {
    uint32_t start, end;
    uint8_t  phone;  // PH_SIL: nothing, as in the closure before a stop
    uint8_t  shape;  // whose formants
    uint8_t  is_burst;
} Segment;

typedef struct {
    float b, a1, a2; // the same for both of its halves
    float z[4];
    float gain, target;
    float center, width;
} Band;

typedef struct {
    QueuedPhone queue[SAY_MAX_PHONES];
    uint16_t    queue_len;
    uint32_t    total_internal_samples; // for speech_text.h
    uint8_t     is_question;
    char        expanded[192];

    Segment  segments[MAX_SEGMENTS];
    uint16_t segment_count;
    uint16_t segment;
    uint32_t total, at;
    Band     bands[MAX_BANDS];
    int      band_count;
    float    phases[4], steps[4];
    int      voice_count;
    float    voiced, noisy, voiced_target, noisy_target;
    float    dc;
    uint32_t seed;
    uint8_t  is_ready;
} SayState;

static const PtfxHostApi* s_host = 0;
static SayState*          s_st = 0;
static float              s_values[12];

static void push_phone(SayState* st, uint8_t ph, uint8_t stress) {
    (void)stress;
    if (ph == PH_SIL || ph >= PH_COUNT || st->queue_len >= SAY_MAX_PHONES - 1) return;
    uint8_t second = 0;
    if (ph == PH_AY) { ph = PH_AA; second = PH_IY; }
    else if (ph == PH_AW) { ph = PH_AA; second = PH_UW; }
    else if (ph == PH_OY) { ph = PH_AO; second = PH_IY; }
    st->queue[st->queue_len].phone_id = ph;
    st->queue[st->queue_len++].is_second = 0;
    if (second) {
        st->queue[st->queue_len].phone_id = second;
        st->queue[st->queue_len++].is_second = 1;
    }
}

#include "../speech_text.h"

static int is_kind(uint8_t ph, uint8_t kind) { return (kPhoneTable[ph].flags & kind) != 0; }
static int is_pause(uint8_t ph) { return ph >= PH_PAU_WORD; }
static int is_glide(uint8_t ph) { return ph == PH_L || ph == PH_R || ph == PH_W || ph == PH_Y; }

static float get_step_samples(void) {
    static const unsigned char kSteps[8] = { 3, 6, 8, 12, 16, 24, 48, 96 }; // 24 is a quarter
    int step = (int)(s_values[4] + 0.5f);
    if (step < 0 || step > 7) step = 3;
    return RATE * 60.0f / (s_values[3] < 1.0f ? 120.0f : s_values[3]) * (float)kSteps[step] / 24.0f;
}

static uint32_t add_segment(uint32_t start, float length, uint8_t phone, uint8_t shape, uint8_t is_burst) {
    SayState* st = s_st;
    const uint32_t end = start + (uint32_t)length;
    if (st->segment_count < MAX_SEGMENTS && end > start) {
        Segment* s = &st->segments[st->segment_count++];
        s->start = start;
        s->end = end;
        s->phone = phone;
        s->shape = shape;
        s->is_burst = is_burst;
    }
    return end;
}

static float get_consonant_length(uint8_t ph) {
    return (float)kPhoneTable[ph].dur_ms * (RATE / 1000.0f) * 0.9f;
}

static uint32_t add_consonant(uint32_t start, float length, uint8_t ph, uint8_t vowel) {
    if (is_kind(ph, PF_STOP | PF_AFFRIC)) {
        start = add_segment(start, 0.45f * length, is_kind(ph, PF_VOICED) ? PH_M : PH_SIL, ph, 0);
        return add_segment(start, 0.55f * length, ph, ph, 1);
    }
    return add_segment(start, length, ph, ph == PH_HH ? vowel : ph, 0);
}

// One syllable: sounds from first to last, the vowel (or what stands for it) in between
static void add_syllable(int first, int nucleus, int nucleus_end, int last, float start, float length) {
    const QueuedPhone* q = s_st->queue;
    const float room = length * s_values[5] * 0.01f;
    const uint8_t vowel = q[nucleus].phone_id;
    float before = 0.0f, after = 0.0f;
    for (int i = first; i < nucleus; i++) before += get_consonant_length(q[i].phone_id);
    for (int i = nucleus_end; i < last; i++) after += get_consonant_length(q[i].phone_id);
    // However short the step is, half of it is for the vowel.
    const float scale = before + after > 0.5f * room ? 0.5f * room / (before + after) : 1.0f;

    uint32_t at = (uint32_t)start;
    for (int i = first; i < nucleus; i++) {
        at = add_consonant(at, scale * get_consonant_length(q[i].phone_id), q[i].phone_id, vowel);
    }
    const float vowel_length = (start + room - scale * after - (float)at) / (float)(nucleus_end - nucleus);
    for (int i = nucleus; i < nucleus_end; i++) {
        at = add_segment(at, vowel_length, q[i].phone_id, q[i].phone_id, 0);
    }
    for (int i = nucleus_end; i < last; i++) {
        at = add_consonant(at, scale * get_consonant_length(q[i].phone_id), q[i].phone_id, vowel);
    }
}

static void make_plan(void) {
    SayState* st = s_st;
    if (!st) return;
    text_to_phonemes(st, s_host->get_text_param ? s_host->get_text_param(0) : 0);

    const float step = get_step_samples();
    const QueuedPhone* q = st->queue;
    const int count = st->queue_len;
    int steps = 0;
    st->segment_count = 0;
    int i = 0;
    while (i < count && (float)(steps + 1) * step <= (float)MAX_SAMPLES) {
        if (is_pause(q[i].phone_id)) {
            // Between words there is none. A comma is a step of silence, the end of a sentence two.
            if (steps > 0 && i + 1 < count) {
                steps += q[i].phone_id == PH_PAU_COMMA ? 1 : q[i].phone_id == PH_PAU_PERIOD ? 2 : 0;
            }
            i++;
            continue;
        }
        int word_end = i;
        while (word_end < count && !is_pause(q[word_end].phone_id)) word_end++;
        while (i < word_end && (float)(steps + 1) * step <= (float)MAX_SAMPLES) {
            int nucleus = i;
            while (nucleus < word_end && !is_kind(q[nucleus].phone_id, PF_VOWEL)) nucleus++;
            if (nucleus == word_end) { // a word without a vowel: its loudest sound is held
                nucleus = i;
                for (int k = i; k < word_end; k++) {
                    if (kPhoneTable[q[k].phone_id].v_gain > kPhoneTable[q[nucleus].phone_id].v_gain) nucleus = k;
                }
            }
            int nucleus_end = nucleus + 1;
            while (nucleus_end < word_end && q[nucleus_end].is_second) nucleus_end++;
            int next_vowel = nucleus_end;
            while (next_vowel < word_end && !is_kind(q[next_vowel].phone_id, PF_VOWEL)) next_vowel++;
            int last = word_end;
            if (next_vowel < word_end) {
                // The last consonant goes with the next vowel, and one in front of an L, R, W or Y, too.
                last = next_vowel > nucleus_end ? next_vowel - 1 : next_vowel;
                if (last > nucleus_end && is_glide(q[last].phone_id) &&
                    is_kind(q[last - 1].phone_id, PF_STOP | PF_FRIC)) {
                    last--;
                }
            }
            add_syllable(i, nucleus, nucleus_end, last, (float)steps * step, step);
            steps++;
            i = last;
        }
    }
    if (steps == 0) steps = 1;
    float total = (float)steps * step;
    if (total > (float)MAX_SAMPLES) total = (float)MAX_SAMPLES;
    st->total = (uint32_t)(total + 0.5f);
    if (s_host->set_extra_samples) {
        s_host->set_extra_samples(0, st->total);
    }
}

static void make_sound(void) {
    static const unsigned char kBands[4] = { 8, 12, 16, 20 };
    static const signed char kChords[6][3] = {
        { 0, 0, 0 }, { -12, 0, 0 }, { 7, 0, 0 }, { 3, 7, 0 }, { 4, 7, 0 }, { 5, 7, 0 }
    };
    SayState* st = s_st;
    int bands = (int)(s_values[9] + 0.5f);
    st->band_count = kBands[bands < 0 || bands > 3 ? 2 : bands];
    const float lowest = 110.0f, highest = 7600.0f;
    const float ratio = s_host->powf(highest / lowest, 1.0f / (float)(st->band_count - 1));
    for (int i = 0; i < st->band_count; i++) {
        Band* band = &st->bands[i];
        band->center = lowest * s_host->powf(ratio, (float)i);
        band->width = band->center * (ratio - 1.0f);
        const float w = 6.2831853f * band->center / RATE;
        const float alpha = s_host->sinf(w) * band->width * 1.25f / (2.0f * band->center);
        const float a0 = 1.0f / (1.0f + alpha);
        band->b = alpha * a0;
        band->a1 = -2.0f * s_host->cosf(w) * a0;
        band->a2 = (1.0f - alpha) * a0;
    }
    int chord = (int)(s_values[6] + 0.5f);
    if (chord < 0 || chord > 5) chord = 0;
    const int wave = (int)(s_values[7] + 0.5f);
    const float note = 12.0f * (s_values[2] + 1.0f) + s_values[1]; // octave 4 has A = 440 Hz
    st->voice_count = 1;
    st->steps[0] = 440.0f * s_host->powf(2.0f, (note - 69.0f) / 12.0f) / RATE;
    for (int i = 0; i < 3; i++) {
        if (kChords[chord][i] != 0) {
            st->steps[st->voice_count++] = st->steps[0] * s_host->powf(2.0f, (float)kChords[chord][i] / 12.0f);
        }
    }
    if (wave == 3 && st->voice_count < 4) {
        st->steps[st->voice_count++] = st->steps[0] * 1.006f;
    }
    st->seed = 1;
}

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_st = scratch_mem && scratch_size >= sizeof(SayState) ? (SayState*)scratch_mem : 0;
    for (int i = 0; i < 12; i++) {
        s_values[i] = PLUGIN_PARAMS[i].default_val;
    }
    if (s_st) {
        host->memset(s_st, 0, sizeof(SayState));
    }
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 12) {
        s_values[index] = value;
        if (s_st) s_st->is_ready = 0;
        make_plan();
    }
}

// Where the filters go for the sound that is on now
static void aim(void) {
    SayState* st = s_st;
    while (st->segment < st->segment_count && st->at >= st->segments[st->segment].end) st->segment++;
    const Segment* s = st->segment < st->segment_count ? &st->segments[st->segment] : 0;
    if (!s || st->at < s->start || s->phone == PH_SIL) {
        st->voiced_target = st->noisy_target = 0.0f;
        return;
    }
    const PhoneDef* sound = &kPhoneTable[s->phone];
    const PhoneDef* shape = &kPhoneTable[s->shape];
    const float shift = s_host->powf(2.0f, s_values[8] / 12.0f);
    const float hiss = s_values[10] * 0.02f;
    st->voiced_target = (float)sound->v_gain * 0.01f;
    st->noisy_target = (float)sound->n_gain * 0.02f * hiss;
    if (s->is_burst) {
        // A stop is loudest when it opens.
        const float part = (float)(st->at - s->start) / (float)(s->end - s->start);
        st->noisy_target *= 1.8f * (1.0f - part);
    }
    const int is_noise = sound->n_gain > 0;
    const float formants[3] = { (float)shape->f1, (float)shape->f2, (float)shape->f3 };
    static const float kLevels[3] = { 1.0f, 0.75f, 0.5f };
    for (int i = 0; i < st->band_count; i++) {
        Band* band = &st->bands[i];
        float gain = 0.0f;
        if (!is_noise || sound->v_gain > 0 || s->phone == PH_HH) {
            for (int f = 0; f < 3; f++) {
                const float width = 40.0f + 0.25f * band->width + 0.02f * formants[f];
                const float x = (band->center - formants[f] * shift) / width;
                gain += kLevels[f] / (1.0f + x * x);
            }
            if (is_noise && s->phone != PH_HH) gain *= 0.5f;
        }
        if (is_noise && s->phone != PH_HH) {
            const float x = (band->center - (float)sound->fric_f * shift) / (0.5f * (float)sound->fric_bw + 0.3f * band->width);
            gain += 1.0f / (1.0f + x * x);
        }
        band->target = gain;
    }
}

static inline float corner(float phase, float step) {
    if (phase < step) {
        const float t = phase / step;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - step) {
        const float t = (phase - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    (void)in;
    SayState* st = s_st;
    if (!st || !out || !out[0]) {
        return 0;
    }
    if (!st->is_ready) {
        make_sound();
        st->is_ready = 1;
    }
    const int wave = (int)(s_values[7] + 0.5f);
    const float smooth = s_values[11] * 0.01f;
    const float glide = 1.0f - s_host->expf(-(float)CONTROL / (RATE * (0.001f + 0.06f * smooth * smooth)));
    const float level = 1.0f / s_host->sqrtf((float)st->voice_count);
    uint32_t made = 0;
    while (made < samples && st->at < st->total) {
        if (st->at % CONTROL == 0) {
            aim();
            for (int b = 0; b < st->band_count; b++) {
                st->bands[b].gain += glide * (st->bands[b].target - st->bands[b].gain);
            }
        }
        // One filter after the other, each for some samples: what they need stays in registers and on the
        // stack, as the scratch memory is slow.
        uint32_t count = CONTROL - st->at % CONTROL;
        if (count > samples - made) count = samples - made;
        if (count > st->total - st->at) count = st->total - st->at;

        float source[CONTROL], sum[CONTROL];
        for (uint32_t i = 0; i < count; i++) {
            source[i] = sum[i] = 0.0f;
        }
        for (int v = 0; v < st->voice_count; v++) {
            const float step = st->steps[v];
            float phase = st->phases[v];
            for (uint32_t i = 0; i < count; i++) {
                phase += step;
                if (phase >= 1.0f) phase -= 1.0f;
                float x = 2.0f * phase - 1.0f - corner(phase, step);
                if (wave == 1 || wave == 2) {
                    float other = phase + (wave == 1 ? 0.88f : 0.5f);
                    if (other >= 1.0f) other -= 1.0f;
                    x -= 2.0f * other - 1.0f - corner(other, step);
                }
                source[i] += x;
            }
            st->phases[v] = phase;
        }
        float voiced = st->voiced, noisy = st->noisy;
        const float voiced_target = st->voiced_target, noisy_target = st->noisy_target;
        uint32_t seed = st->seed;
        for (uint32_t i = 0; i < count; i++) {
            voiced += 0.006f * (voiced_target - voiced);
            noisy += 0.012f * (noisy_target - noisy);
            seed = seed * 1664525u + 1013904223u;
            const float noise = (float)(int32_t)seed * (1.0f / 2147483648.0f);
            source[i] = source[i] * level * voiced + 0.5f * noise * noisy;
        }
        st->voiced = voiced;
        st->noisy = noisy;
        st->seed = seed;

        for (int b = 0; b < st->band_count; b++) {
            Band* band = &st->bands[b];
            const float b0 = band->b, a1 = band->a1, a2 = band->a2;
            float z0 = band->z[0], z1 = band->z[1], z2 = band->z[2], z3 = band->z[3];
            // Neighbours are half a turn apart where they meet: added as they are, they would cancel out.
            const float gain = b & 1 ? -band->gain : band->gain;
            for (uint32_t i = 0; i < count; i++) {
                const float x = b0 * source[i];
                const float y = x + z0;
                z0 = z1 - a1 * y;
                z1 = -x - a2 * y;
                const float x2 = b0 * y;
                const float y2 = x2 + z2;
                z2 = z3 - a1 * y2;
                z3 = -x2 - a2 * y2;
                sum[i] += y2 * gain;
            }
            band->z[0] = z0, band->z[1] = z1, band->z[2] = z2, band->z[3] = z3;
        }

        for (uint32_t i = 0; i < count; i++) {
            float y = 3.0f * sum[i];
            y = y > 3.0f ? 1.0f : y < -3.0f ? -1.0f : y * (27.0f + y * y) / (27.0f + 9.0f * y * y);
            // It can be looped: nothing is cut off at the end.
            const uint32_t left = st->total - st->at;
            if (left < 220) y *= (float)left * (1.0f / 220.0f);
            const int16_t sample = (int16_t)SATURATE_16BIT((int32_t)(y * 30000.0f));
            for (uint8_t c = 0; c < channels; c++) {
                if (out[c]) out[c][made] = sample;
            }
            made++;
            st->at++;
        }
    }
    return (int32_t)made;
}
