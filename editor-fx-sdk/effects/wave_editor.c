// PTFX_NAME: Wave Editor
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: EFFECT|STEREO
// PTFX_SCRATCH: 24576

// Changes the harmonics of some or all waves of a wavetable, and fills the way between two
// waves. The whole sample has to be selected, so that wave 1 is where the selection starts.

#include "tracker_plugin.h"

#define HARMONICS 64
#define LONGEST 2048

const PluginParam PLUGIN_PARAMS[12] = {
    PTFX_PARAM_LIST("Window", 0, "2048|1024|512|256|128"),
    PTFX_PARAM_INT("From", 1.0f, 256.0f, 1.0f, 1.0f, "wave"),
    PTFX_PARAM_INT("To", 1.0f, 256.0f, 64.0f, 1.0f, "wave"),
    PTFX_PARAM_LIST("Fill", 0, "Off|On"),
    PTFX_PARAM_INT("H 1", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 2", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 3", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 4", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 5-8", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 9-16", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 17-32", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
    PTFX_PARAM_INT("H 33-64", -100.0f, 100.0f, 0.0f, 5.0f, "%"),
};

static const PtfxHostApi* s_host = 0;
static float s_value[12];
static uint32_t s_position = 0;

typedef struct {
    float sine[LONGEST];
    float wave[LONGEST];
    float re[HARMONICS + 1], im[HARMONICS + 1];
} Memory;
static Memory* s_mem = 0;

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_position = 0;
    s_mem = scratch_size >= sizeof(Memory) ? (Memory*)scratch_mem : 0;
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 12) s_value[index] = value;
}

static int as_int(float v) { return (int)(v + 0.5f); }

static float level_of(int h) {
    const int knob = h <= 4 ? h + 3 : h <= 8 ? 8 : h <= 16 ? 9 : h <= 32 ? 10 : 11;
    return s_value[knob] * 0.01f;
}

static void shape(float* w, int size) {
    const int stride = LONGEST / size;
    const int highest = size / 2 - 1 < HARMONICS ? size / 2 - 1 : HARMONICS;
    float loudest = 0.0f;
    int h, i, used = 0;
    for (h = 1; h <= HARMONICS; h++) used |= level_of(h) != 0.0f;
    if (!used) return;

    for (h = 1; h <= highest; h++) {
        float re = 0.0f, im = 0.0f, a;
        for (i = 0; i < size; i++) {
            const uint32_t p = (uint32_t)(i * h * stride);
            re += w[i] * s_mem->sine[(p + LONGEST / 4) & (LONGEST - 1)];
            im += w[i] * s_mem->sine[p & (LONGEST - 1)];
        }
        re *= 2.0f / (float)size;
        im *= 2.0f / (float)size;
        s_mem->re[h] = re;
        s_mem->im[h] = im;
        a = s_host->sqrtf(re * re + im * im);
        if (a > loudest) loudest = a;
    }
    if (loudest < 1.0f) return;

    for (h = 1; h <= highest; h++) {
        const float v = level_of(h);
        float re = s_mem->re[h], im = s_mem->im[h];
        if (v == 0.0f) continue;
        if (v < 0.0f) {
            re *= v;
            im *= v;
        } else {
            // Louder, also where there was nothing. Single ones up to the loudest of the wave
            const float a = s_host->sqrtf(re * re + im * im);
            const float more = v * loudest / (h <= 4 ? 1.0f : s_host->sqrtf((float)h));
            if (a > 0.001f * loudest) {
                re *= more / a;
                im *= more / a;
            } else {
                re = 0.0f;
                im = more;
            }
        }
        for (i = 0; i < size; i++) {
            const uint32_t p = (uint32_t)(i * h * stride);
            w[i] += re * s_mem->sine[(p + LONGEST / 4) & (LONGEST - 1)] + im * s_mem->sine[p & (LONGEST - 1)];
        }
    }
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    const int size = LONGEST >> as_int(s_value[0]);
    int from = as_int(s_value[1]) - 1, to = as_int(s_value[2]) - 1;
    uint8_t ch;
    int i;
    if (!s_mem || !in || !out) return 0;
    if (to < from) { i = to; to = from; from = i; }
    if (s_position == 0) {
        for (i = 0; i < LONGEST; i++) s_mem->sine[i] = s_host->sinf((float)i * (6.2831853f / LONGEST));
    }

    for (ch = 0; ch < channels; ch++) {
        uint32_t done = 0;
        if (!in[ch] || !out[ch]) continue;
        while (done < samples) {
            const int wave = (int)((s_position + done) / (uint32_t)size);
            const int16_t* src = in[ch] + done;
            int16_t* dst = out[ch] + done;
            float top = 0.0f, gain = 1.0f;
            float* w = s_mem->wave;
            if (samples - done < (uint32_t)size || wave < from || wave > to) {
                const uint32_t n = samples - done < (uint32_t)size ? samples - done : (uint32_t)size;
                s_host->memcpy(dst, src, n * sizeof(int16_t));
                done += n;
                continue;
            }
            if (as_int(s_value[3]) == 1 && to > from) {
                // The sample lies in one piece in memory, so both ends are within reach.
                const int16_t* a = src - (wave - from) * size;
                const int16_t* b = src + (to - wave) * size;
                const float x = (float)(wave - from) / (float)(to - from);
                for (i = 0; i < size; i++) w[i] = (float)a[i] + ((float)b[i] - (float)a[i]) * x;
            } else {
                for (i = 0; i < size; i++) w[i] = (float)src[i];
            }
            shape(w, size);
            for (i = 0; i < size; i++) {
                const float v = s_host->fabsf(w[i]);
                if (v > top) top = v;
            }
            if (top > 32000.0f) gain = 32000.0f / top;
            for (i = 0; i < size; i++) {
                const float v = w[i] * gain;
                dst[i] = (int16_t)SATURATE_16BIT((int32_t)(v < 0.0f ? v - 0.5f : v + 0.5f));
            }
            done += (uint32_t)size;
        }
    }
    s_position += samples;
    return (int32_t)samples;
}
