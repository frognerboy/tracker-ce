// PTFX_NAME: Wave Maker
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: GENERATOR|WAVETABLE
// PTFX_SCRATCH: 24576

// Builds a wavetable of 64 waves from up to three key waves, as on the wavetable synths of the
// eighties: the waves in between are filled in. All of it is made of 64 harmonics.

#include "tracker_plugin.h"

#define WAVE 2048
#define WAVES 64
#define HARMONICS 64

#define SHAPES "Sine|Triangle|Saw|Square|Pulse|Organ|Bell|Vocal A|Vocal E|Vocal I|Vocal O|Vocal U"

const PluginParam PLUGIN_PARAMS[12] = {
    PTFX_PARAM_LIST("Start", 2, SHAPES),
    PTFX_PARAM_LIST("Middle", 0, "None|" SHAPES),
    PTFX_PARAM_LIST("End", 3, SHAPES),
    PTFX_PARAM_INT("Curve", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("BrightA", 1.0f, 64.0f, 64.0f, 1.0f, "h"),
    PTFX_PARAM_INT("BrightB", 1.0f, 64.0f, 64.0f, 1.0f, "h"),
    PTFX_PARAM_INT("PeakA", 1.0f, 64.0f, 1.0f, 1.0f, "h"),
    PTFX_PARAM_INT("PeakB", 1.0f, 64.0f, 32.0f, 1.0f, "h"),
    PTFX_PARAM_INT("PeakAmt", 0.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("Odd-Evn", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("Drift", 0.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_LIST("Grit", 0, "Clean|12 bit|8 bit|6 bit"),
};

static const PtfxHostApi* s_host = 0;
static float s_value[12];
static uint32_t s_wave = 0;

typedef struct {
    float sine[WAVE];
    float mix[WAVE];
    float key[3][HARMONICS];
} Memory;
static Memory* s_mem = 0;

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_wave = 0;
    host->set_extra_samples(0, WAVES * WAVE); // the length of what comes out
    s_mem = scratch_size >= sizeof(Memory) ? (Memory*)scratch_mem : 0;
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 12) s_value[index] = value;
}

static const uint16_t kVowels[5][3] = {
    { 800, 1200, 2600 }, { 450, 1900, 2550 }, { 300, 2250, 3000 }, { 450, 820, 2600 }, { 320, 720, 2300 }
};
static const uint8_t kBell[7] = { 1, 4, 7, 11, 16, 27, 40 };
static const uint8_t kOrgan[7] = { 1, 2, 3, 4, 6, 8, 16 };

static void make_key(float* key, int shape) {
    int h, i;
    for (h = 1; h <= HARMONICS; h++) {
        float a = 0.0f;
        const float n = (float)h;
        switch (shape) {
            case 0: a = (h == 1) ? 1.0f : 0.0f; break;
            case 1: a = (h & 1) ? ((h & 2) ? -1.0f : 1.0f) / (n * n) : 0.0f; break;
            case 2: a = 1.0f / n; break;
            case 3: a = (h & 1) ? 1.0f / n : 0.0f; break;
            case 4: a = s_host->sinf(3.14159265f * 0.1f * n) * 2.0f / n; break;
            case 5: for (i = 0; i < 7; i++) if (kOrgan[i] == h) a = 0.6f; break;
            case 6: for (i = 0; i < 7; i++) if (kBell[i] == h) a = 0.8f - 0.09f * (float)i; break;
            default:
                // Formants of a voice that sings a low C
                a = 0.02f / n;
                for (i = 0; i < 3; i++) {
                    const float f = (float)kVowels[shape - 7][i];
                    const float d = (130.8f * n - f) / (60.0f + 0.07f * f);
                    a += (i == 0 ? 1.0f : i == 1 ? 0.6f : 0.35f) * s_host->expf(-0.5f * d * d);
                }
                break;
        }
        key[h - 1] = a;
    }
    // Same loudness for each key, or the louder one would take over the way between them
    {
        float sum = 0.0f;
        for (h = 0; h < HARMONICS; h++) sum += key[h] * key[h];
        sum = 1.0f / s_host->sqrtf(sum);
        for (h = 0; h < HARMONICS; h++) key[h] *= sum;
    }
}

static int as_int(float v) { return (int)(v + 0.5f); }

static void make_wave(int16_t* out, uint32_t wave) {
    const int middle = as_int(s_value[1]);
    // -100..100 % bends the way from start to end
    const float x = s_host->powf((float)wave / (WAVES - 1), s_host->powf(4.0f, s_value[3] * 0.01f));
    const float bright = s_value[4] + (s_value[5] - s_value[4]) * x;
    const float peak = s_value[6] * s_host->powf(s_value[7] / s_value[6], x);
    const float amount = s_value[8] * 0.01f;
    const float odd = s_value[9] < 0.0f ? 1.0f : 1.0f - s_value[9] * 0.01f;
    const float even = s_value[9] > 0.0f ? 1.0f : 1.0f + s_value[9] * 0.01f;
    const float* a = s_mem->key[0];
    const float* b = s_mem->key[2];
    float blend = x, power = 0.0f, top = 0.0f, gain;
    int h, i, mask;

    if (middle > 0) {
        if (x < 0.5f) { b = s_mem->key[1]; blend = 2.0f * x; }
        else          { a = s_mem->key[1]; blend = 2.0f * x - 1.0f; }
    }

    for (i = 0; i < WAVE; i++) s_mem->mix[i] = 0.0f;
    for (h = 1; h <= HARMONICS; h++) {
        float level = a[h - 1] + (b[h - 1] - a[h - 1]) * blend;
        const float over = (float)h - bright;
        uint32_t phase, step = (uint32_t)h * (4294967296.0f / WAVE);
        if (over > 0.0f) level *= over < 1.0f ? 1.0f - over : 0.0f;
        if (h > 40) level *= s_host->cosf((float)(h - 40) * (1.5707963f / 25.0f));
        if (h > 1) level *= (h & 1) ? odd : even; // the lowest one keeps the pitch
        if (amount > 0.0f) {
            const float r = (float)h / peak, d = 1.0f - r * r;
            level *= 1.0f + amount * (1.0f / s_host->sqrtf(d * d + r * r * 0.04f) - 1.0f);
        }
        if (level == 0.0f) continue;
        power += level * level;
        // Drift: the higher ones run ahead, so that the shape moves and the tone does not
        phase = (uint32_t)(int32_t)(s_value[10] * 0.01f * (float)wave / WAVES *
                                    s_host->sinf((float)h * 1.7f) * 2147483000.0f);
        if (h == 1) phase = 0;
        for (i = 0; i < WAVE; i++) {
            s_mem->mix[i] += level * s_mem->sine[phase >> 21];
            phase += step;
        }
    }
    for (i = 0; i < WAVE; i++) {
        const float v = s_host->fabsf(s_mem->mix[i]);
        if (v > top) top = v;
    }
    // Equally loud, as far as the peaks allow
    gain = 11000.0f / s_host->sqrtf(power + 1e-12f);
    if (top * gain > 30000.0f) gain = 30000.0f / top;

    mask = as_int(s_value[11]) == 1 ? 16 : as_int(s_value[11]) == 2 ? 256 : as_int(s_value[11]) == 3 ? 1024 : 1;
    for (i = 0; i < WAVE; i++) {
        const float v = s_mem->mix[i] * gain / (float)mask;
        out[i] = (int16_t)SATURATE_16BIT((int32_t)(v < 0.0f ? v - 0.5f : v + 0.5f) * mask);
    }
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    uint32_t done = 0;
    uint8_t ch;
    int i;
    (void)in;
    if (!s_mem || !out || !out[0]) return 0;
    if (s_wave == 0) {
        for (i = 0; i < WAVE; i++) s_mem->sine[i] = s_host->sinf((float)i * (6.2831853f / WAVE));
        make_key(s_mem->key[0], as_int(s_value[0]));
        make_key(s_mem->key[1], as_int(s_value[1]) - 1 < 0 ? 0 : as_int(s_value[1]) - 1);
        make_key(s_mem->key[2], as_int(s_value[2]));
    }
    while (s_wave < WAVES && done + WAVE <= samples) {
        make_wave(out[0] + done, s_wave++);
        for (ch = 1; ch < channels; ch++) {
            if (out[ch]) s_host->memcpy(out[ch] + done, out[0] + done, WAVE * sizeof(int16_t));
        }
        done += WAVE;
    }
    return (int32_t)done;
}
