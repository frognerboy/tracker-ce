// PTFX_NAME: Tape Machine
// PTFX_AUTHOR: frognerboy
// PTFX_FLAGS: EFFECT, STEREO, MONO_ONCE
// PTFX_SCRATCH: 65536

// Analog tape: record equaliser, magnetic hysteresis at 8 x 44.1 kHz, playback head and transport.
//
// Magnetisation is the Jiles-Atherton picture of a magnetic material without its small coupling
// term: a reversible part that follows the anhysteretic curve at once, and an irreversible part
// that is dragged along behind it and stays where it is when the field turns round. Bias sets how
// much of each there is, as the ultrasonic bias of a recorder does. Without the coupling term the
// step between two samples has an exact solution, so the model needs no numerical integration.

#include "tracker_plugin.h"

#define PI_F      3.14159265358979323846f
#define SR        44100.0f
#define DELAY_LEN 1024u // wobble, power of two

const PluginParam PLUGIN_PARAMS[8] = {
    PTFX_PARAM_INT ("Drive",    0.0f, 100.0f, 35.0f, 1.0f, "%"),
    PTFX_PARAM_LIST("Speed",  1, "30 ips|15 ips|7.5 ips|Cassette"),
    PTFX_PARAM_INT ("Tone",  -100.0f, 100.0f,  0.0f, 1.0f, ""),
    PTFX_PARAM_INT ("Mix",      0.0f, 100.0f, 100.0f, 1.0f, "%"),
    PTFX_PARAM_INT ("Bias",  -100.0f, 100.0f,  0.0f, 1.0f, ""),
    PTFX_PARAM_INT ("Wobble",   0.0f, 100.0f,  0.0f, 1.0f, "%"),
    PTFX_PARAM_INT ("Hiss",     0.0f, 100.0f,  0.0f, 1.0f, "%"),
    PTFX_PARAM_FLOAT("Output", -12.0f, 12.0f,  0.0f, 0.5f, "dB")
};

// What changes with the speed of the tape
typedef struct {
    float emph_hz, emph_gain; // record boost of the highs, taken out again on playback
    float bump_hz, bump_gain; // low resonance of the playback head
    float dip_gain;           // and the shallow dip an octave above it
    float top_hz;             // loss of the highs on playback
    float drive;              // slower tape is full sooner
    float offset;             // asymmetry of the amplifiers: some second harmonic
    float hiss;
} Speed;

static const Speed SPEEDS[4] = {
    { 5200.0f, 1.00f,  92.0f, 0.22f, 0.05f, 24000.0f, 0.85f, 0.03f, 0.7f }, // 30 ips
    { 3600.0f, 1.35f,  56.0f, 0.32f, 0.07f, 17500.0f, 1.00f, 0.05f, 1.0f }, // 15 ips
    { 2500.0f, 1.80f,  44.0f, 0.36f, 0.08f, 11500.0f, 1.20f, 0.07f, 1.5f }, // 7.5 ips
    { 1900.0f, 2.40f,  78.0f, 0.42f, 0.10f,  7800.0f, 1.45f, 0.10f, 2.6f }, // cassette
};

typedef struct { float s1, s2; } Svf;
typedef struct { float x[4], y[4]; } Half; // two chains of two allpasses

typedef struct {
    Half  up[3], down[3];           // the tape
    Half  dry_up[3], dry_down[3];   // the untouched signal, delayed by the same filters
    float emph, deemph, top1, tone, dc_x, dc_y;
    Svf   top2, bump, dip;
    float h, m_irr;                 // field and irreversible magnetisation
    float hiss_a, hiss_b;
    float delay[DELAY_LEN];
} Channel;

static const PtfxHostApi* s_host = 0;
static Channel* s_ch = 0;
static float s_param[8];
static uint8_t s_dirty = 1u;
static uint8_t s_is_mono = 1u;
static uint32_t s_pos = 0u, s_seed = 1u;
static float s_wow, s_flut1, s_flut2, s_drift, s_drift_lp;

static float s_drive, s_makeup, s_rev, s_width, s_offset;
static float s_emph_a, s_emph_g, s_top_g, s_top2_g, s_top2_d, s_bump_g, s_bump_d, s_dip_g, s_dip_d;
static float s_bump, s_dip, s_tone_a, s_tone_lo, s_tone_hi, s_mix, s_out, s_hiss, s_depth, s_dc;

// The anhysteretic curve. Two widths together bend more gradually than one, like the spread of
// particle sizes on a tape.
static inline float curve(float x) {
    float w = 0.36f * x;
    return 0.62f * x / s_host->sqrtf(1.0f + x * x) + 1.0555f * w / s_host->sqrtf(1.0f + w * w) * 0.36f;
}

static inline float magnetise(Channel* c, float h) {
    float man = curve(h);
    float gap = man - c->m_irr;
    float dh = h - c->h;
    if (gap * dh > 0.0f) {
        // d(irr)/d|H| = (man - irr) / width, solved over the step
        float z = (dh > 0.0f ? dh : -dh) * s_width;
        c->m_irr += gap * (1.0f - 1.0f / (1.0f + z * (1.0f + z * (0.5f + z * 0.1667f))));
    }
    c->h = h;
    return s_rev * man + (1.0f - s_rev) * c->m_irr;
}

// Half-band filter of two allpass chains: hardly any delay, and more than 70 dB of rejection.
static inline float allpass(Half* f, int i, float a, float x) {
    float y = a * (x - f->y[i]) + f->x[i];
    f->x[i] = x;
    f->y[i] = y;
    return y;
}
#define A0 0.0798664f
#define A1 0.5453536f
#define A2 0.2838293f
#define A3 0.8344119f

static inline void up2(Half* f, float x, float* a, float* b) {
    *a = allpass(f, 1, A1, allpass(f, 0, A0, x));
    *b = allpass(f, 3, A3, allpass(f, 2, A2, x));
}

static inline float down2(Half* f, float a, float b) {
    float p = allpass(f, 3, A3, allpass(f, 2, A2, a));
    float q = allpass(f, 1, A1, allpass(f, 0, A0, b));
    return 0.5f * (p + q);
}

static inline float svf_band(Svf* s, float g, float d, float r, float x, float* low) {
    float hp = (x - (r + g) * s->s1 - s->s2) * d;
    float bp = g * hp + s->s1;
    float lp = g * bp + s->s2;
    s->s1 = g * hp + bp;
    s->s2 = g * bp + lp;
    if (low) *low = lp;
    return bp * r;
}

static float warp(float hz) { return s_host->tanf(PI_F * (hz < 20500.0f ? hz : 20500.0f) / SR); }

static float noise(void) {
    s_seed = s_seed * 1664525u + 1013904223u;
    return (float)(int32_t)s_seed * (1.0f / 2147483648.0f);
}

static void update(void) {
    const Speed* v = &SPEEDS[(int)(s_param[1] + 0.5f) & 3];
    float bias = s_param[4] * 0.01f;
    s_dirty = 0u;

    // 0 dBFS lies from well below to far into the bend
    s_drive = 0.35f * s_host->powf(18.0f, s_param[0] * 0.01f) * v->drive;

    // Little bias: more of the irreversible part and a wider loop. Much bias: the opposite, and
    // the bias itself erases some highs.
    s_rev = 0.80f + (bias > 0.0f ? 0.15f : 0.38f) * bias;
    s_width = 1.0f / (0.30f * (1.0f - 0.65f * bias));

    s_emph_a = 1.0f - s_host->expf(-2.0f * PI_F * v->emph_hz / SR);
    s_emph_g = v->emph_gain * (1.0f - s_emph_a);

    float top = v->top_hz * (1.0f - 0.35f * (bias > 0.0f ? bias : 0.4f * bias));
    s_top_g = warp(top * 1.35f);
    s_top_g = s_top_g / (1.0f + s_top_g);
    s_top2_g = warp(top);
    s_top2_d = 1.0f / (1.0f + s_top2_g * (1.41f + s_top2_g));

    s_bump_g = warp(v->bump_hz);
    s_bump_d = 1.0f / (1.0f + s_bump_g * (1.1f + s_bump_g));
    s_dip_g = warp(v->bump_hz * 2.3f);
    s_dip_d = 1.0f / (1.0f + s_dip_g * (1.3f + s_dip_g));
    s_bump = v->bump_gain;
    s_dip = -v->dip_gain;

    float tone = s_param[2] * 0.01f;
    s_tone_a = 1.0f - s_host->expf(-2.0f * PI_F * 900.0f / SR);
    s_tone_hi = s_host->powf(10.0f, tone * 0.25f);
    s_tone_lo = s_host->powf(10.0f, tone * -0.15f);

    s_offset = v->offset;

    // Same loudness at every setting: play a sine at -9 dBFS to the tape and see what is left of it
    Channel* c = &s_ch[1];
    float h0 = c->h, irr0 = c->m_irr, in = 0.0f, out = 0.0f;
    c->h = s_offset;
    c->m_irr = curve(s_offset);
    for (int i = 0; i < 768; i++) {
        float x = 0.355f * s_host->sinf(2.0f * PI_F * (float)(i & 255) * (1.0f / 256.0f));
        float m = magnetise(c, x * s_drive + s_offset);
        if (i >= 512) {
            in += x * x;
            out += m * x;
        }
    }
    c->h = h0;
    c->m_irr = irr0;
    s_makeup = in / out;

    s_mix = s_param[3] * 0.01f;
    s_out = s_host->powf(10.0f, s_param[7] * 0.05f);
    s_hiss = s_param[6] > 0.0f ? 0.0004f * v->hiss * s_host->powf(10.0f, s_param[6] * 0.01f) : 0.0f;
    float wobble = s_param[5] * 0.01f;
    s_depth = 420.0f * wobble * wobble;
    s_dc = 1.0f - 2.0f * PI_F * 12.0f / SR;
}

// Takes one sample up to 8 x the rate, through the tape if there is one to go through, and back.
static float oversampled(Channel* c, Half* up, Half* down, float x, int magnetic) {
    float a[8], b[8];
    a[0] = x;
    for (int stage = 0, n = 1; stage < 3; stage++, n *= 2) {
        for (int i = 0; i < n; i++) up2(&up[stage], a[i], &b[2 * i], &b[2 * i + 1]);
        for (int i = 0; i < 2 * n; i++) a[i] = b[i];
    }
    if (magnetic) {
        for (int i = 0; i < 8; i++) a[i] = magnetise(c, a[i] + s_offset);
    }
    for (int stage = 2, n = 4; stage >= 0; stage--, n /= 2) {
        for (int i = 0; i < n; i++) a[i] = down2(&down[stage], a[2 * i], a[2 * i + 1]);
    }
    return a[0];
}

static float tape(Channel* c, float x, float* dry) {
    // The dry signal goes through the same filters, so that Mix does not comb.
    *dry = s_mix < 1.0f ? oversampled(c, c->dry_up, c->dry_down, x, 0) : 0.0f;

    // Record equaliser: the highs reach the bend of the tape first
    float e = x + s_emph_g * (x - c->emph);
    c->emph += s_emph_a * (x - c->emph);

    float y = oversampled(c, c->up, c->down, e * s_drive, 1) * s_makeup;

    y = (y + s_emph_g * c->deemph) / (1.0f + s_emph_g);
    c->deemph += s_emph_a * (y - c->deemph);

    // A tape head hears no DC
    float dc = y - c->dc_x + s_dc * c->dc_y;
    c->dc_x = y;
    c->dc_y = dc;
    y = dc;

    // Playback head: loss of highs, then the low bump and the dip above it
    float v = (y - c->top1) * s_top_g;
    float low = v + c->top1;
    c->top1 = low + v;
    svf_band(&c->top2, s_top2_g, s_top2_d, 1.41f, low, &y);
    y += s_bump * svf_band(&c->bump, s_bump_g, s_bump_d, 1.1f, y, 0) +
         s_dip * svf_band(&c->dip, s_dip_g, s_dip_d, 1.3f, y, 0);

    c->tone += s_tone_a * (y - c->tone);
    return s_tone_lo * c->tone + s_tone_hi * (y - c->tone);
}

static float wobble(Channel* c, float x, float back) {
    c->delay[s_pos & (DELAY_LEN - 1u)] = x;
    uint32_t n = (uint32_t)back;
    float t = back - (float)n;
    float p1 = c->delay[(s_pos - n) & (DELAY_LEN - 1u)];
    float p2 = c->delay[(s_pos - n - 1u) & (DELAY_LEN - 1u)];
    float p3 = c->delay[(s_pos - n - 2u) & (DELAY_LEN - 1u)];
    float p0 = n ? c->delay[(s_pos - n + 1u) & (DELAY_LEN - 1u)] : 2.0f * p1 - p2;
    return p1 + 0.5f * t * (p2 - p0 + t * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 +
                                           t * (3.0f * (p1 - p2) + p3 - p0)));
}

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_ch = 0;
    if (scratch_mem && scratch_size >= 2u * sizeof(Channel)) {
        s_ch = (Channel*)scratch_mem;
        host->memset(s_ch, 0, 2u * sizeof(Channel));
    }
    for (int i = 0; i < 8; i++) {
        s_param[i] = 0.0f;
    }
    s_param[0] = 35.0f;
    s_param[1] = 1.0f;
    s_param[3] = 100.0f;
    s_pos = 0u;
    s_seed = 1u;
    s_wow = s_flut1 = s_flut2 = s_drift = s_drift_lp = 0.0f;
    s_dirty = 1u;
    s_is_mono = 1u;
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 8u && value >= PLUGIN_PARAMS[index].min && (value <= PLUGIN_PARAMS[index].max || index == 1u)) {
        s_param[index] = value;
        s_dirty = 1u;
    }
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    uint8_t nch = channels > 2u ? 2u : channels;
    if (!out || !out[0] || !s_ch) return 0;
    if (nch == 2u && !out[1]) nch = 1u;
    if (s_dirty) update();

    // While both sides are the same, one is enough. Hiss is different on both sides.
    if (s_is_mono && (s_hiss > 0.0f || (in && in[1] && in[1] != in[0]))) {
        s_is_mono = 0u;
        s_host->memcpy(&s_ch[1], &s_ch[0], sizeof(Channel));
    }
    const int is_copied = s_is_mono && nch == 2u;
    if (is_copied) nch = 1u;

    for (uint32_t i = 0u; i < samples; i++) {
        float back = 0.0f;
        if (s_depth > 0.0f) {
            // Slow wow, two flutters that never line up, and a little drift
            s_wow += 2.0f * PI_F * 0.55f / SR;
            s_flut1 += 2.0f * PI_F * 6.1f / SR;
            s_flut2 += 2.0f * PI_F * 9.7f / SR;
            if (s_wow > 2.0f * PI_F) s_wow -= 2.0f * PI_F;
            if (s_flut1 > 2.0f * PI_F) s_flut1 -= 2.0f * PI_F;
            if (s_flut2 > 2.0f * PI_F) s_flut2 -= 2.0f * PI_F;
            s_drift += 0.00008f * (noise() - s_drift);
            s_drift_lp += 0.0003f * (s_drift - s_drift_lp);
            back = s_depth * (0.5f * (1.0f - s_host->cosf(s_wow)) + 0.022f * (1.0f - s_host->cosf(s_flut1)) +
                              0.011f * (1.0f - s_host->cosf(s_flut2)) + 20.0f * s_drift_lp);
            if (back < 0.0f) back = 0.0f;
            if (back > (float)(DELAY_LEN - 4u)) back = (float)(DELAY_LEN - 4u);
        }
        for (uint8_t ch = 0u; ch < nch; ch++) {
            Channel* c = &s_ch[ch];
            const int16_t* src = in ? (in[ch] ? in[ch] : in[0]) : 0;
            float dry, y = tape(c, src ? (float)src[i] * (1.0f / 32768.0f) : 0.0f, &dry);
            if (s_depth > 0.0f) y = wobble(c, y, back);
            if (s_hiss > 0.0f) {
                float w = noise();
                c->hiss_a += 0.45f * (w - c->hiss_a);
                c->hiss_b += 0.03f * (c->hiss_a - c->hiss_b);
                y += s_hiss * (c->hiss_a - 0.7f * c->hiss_b);
            }
            y = (dry + s_mix * (y - dry)) * s_out * 32768.0f;
            out[ch][i] = (int16_t)SATURATE_16BIT((int32_t)(y >= 0.0f ? y + 0.5f : y - 0.5f));
        }
        s_pos++;
    }
    if (is_copied) s_host->memcpy(out[1], out[0], samples * sizeof(int16_t));
    return (int32_t)samples;
}
