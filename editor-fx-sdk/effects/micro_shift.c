// PTFX_NAME: Micro Shift Width
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: EFFECT, STEREO
// PTFX_SCRATCH: 66000
//
// Width as the pitch shifters of the eighties made it: one side a few cents lower, the other a few cents
// higher, both a little late. When a side has drifted too far it jumps to a place where the wave looks the
// same, so there is no flutter.

#include "tracker_plugin.h"

const PluginParam PLUGIN_PARAMS[8] = {
    PTFX_PARAM_LIST("Style", 0, "Tight|Moving|Wide"),
    PTFX_PARAM_INT("Detune", 0.0f, 200.0f, 100.0f, 2.0f, "%"),
    PTFX_PARAM_INT("Delay", 0.0f, 200.0f, 100.0f, 2.0f, "%"),
    PTFX_PARAM_INT("Focus", 20.0f, 4000.0f, 120.0f, 20.0f, "Hz"),
    PTFX_PARAM_INT("Mix", 0.0f, 100.0f, 50.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Warmth", 0.0f, 100.0f, 15.0f, 1.0f, "%"),
    PTFX_PARAM_LIST("Source", 0, "Each Side|Mono"),
    PTFX_PARAM_LIST("Tail", 1, "Ring Out|Cut Off")
};

#define RATE      44100.0f
#define LINE      8192 // 186 ms
#define FADE      660  // 15 ms, when it jumps
#define MIN_JUMP  220
#define MAX_JUMP  1100
#define CONTROL   32

typedef struct {
    float cents[2];
    float delay[2];  // ms
    float move;      // cents, slowly up and down
    float move_rate; // Hz
} Style;

static const Style kStyles[3] = {
    { { -9.0f, 9.0f },   { 11.0f, 17.0f }, 0.0f, 0.0f  },
    { { -9.0f, 9.0f },   { 15.0f, 23.0f }, 5.0f, 0.37f },
    { { -14.0f, 14.0f }, { 24.0f, 36.0f }, 2.5f, 0.9f  },
};

typedef struct {
    float*  line;
    float   delay;     // where it reads
    float   old_delay; // where it read before the jump
    float   ratio;
    int     fade;      // samples that are left
    float   low1, low2;
} Side;

typedef struct {
    float line[2][LINE];
    Side  side[2];
} State;

static const PtfxHostApi* s_host = 0;
static State*   s_state = 0;
static float    s_values[8];
static int      s_write = 0;
static uint32_t s_time = 0;

static void update_tail(void) {
    if (s_host && s_host->set_extra_samples) {
        s_host->set_extra_samples(0, s_values[7] < 0.5f && s_values[4] > 0.0f ? 4410 : 0);
    }
}

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_state = scratch_mem && scratch_size >= sizeof(State) ? (State*)scratch_mem : 0;
    for (int i = 0; i < 8; i++) {
        s_values[i] = PLUGIN_PARAMS[i].default_val;
    }
    s_write = 0;
    s_time = 0;
    if (s_state) {
        host->memset(s_state, 0, sizeof(State));
    }
    update_tail();
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 8) {
        s_values[index] = value;
        update_tail();
    }
}

static inline float read_line(const float* line, float delay) {
    const int whole = (int)delay;
    const float t = 1.0f - (delay - (float)whole);
    const int at = s_write - whole - 1;
    const float y0 = line[(at - 1) & (LINE - 1)], y1 = line[at & (LINE - 1)];
    const float y2 = line[(at + 1) & (LINE - 1)], y3 = line[(at + 2) & (LINE - 1)];
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

// How much the wave there is like the one here, for the fade that comes now
static float compare(const float* line, int here, int there, int step) {
    float product = 0.0f, energy = 1e-9f;
    for (int i = 0; i < 1024; i += step) {
        const float a = line[(s_write - here - i) & (LINE - 1)];
        const float b = line[(s_write - there - i) & (LINE - 1)];
        product += a * b;
        energy += b * b;
    }
    return product > 0.0f ? product * product / energy : -product * product / energy;
}

static void jump(Side* side, int direction) {
    const int here = (int)side->delay;
    int best = MAX_JUMP;
    float best_likeness = -1e30f;
    for (int distance = MIN_JUMP; distance <= MAX_JUMP; distance += 3) {
        const float likeness = compare(side->line, here, here + direction * distance, 8);
        if (likeness > best_likeness) {
            best_likeness = likeness;
            best = distance;
        }
    }
    const int around = best;
    best_likeness = -1e30f;
    for (int distance = around - 3; distance <= around + 3; distance++) {
        const float likeness = compare(side->line, here, here + direction * distance, 2);
        if (likeness > best_likeness) {
            best_likeness = likeness;
            best = distance;
        }
    }
    side->old_delay = side->delay;
    side->delay += (float)(direction * best);
    side->fade = FADE;
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    if (!out || !out[0] || !s_state || channels == 0) {
        return 0;
    }
    const int number = (int)(s_values[0] + 0.5f);
    const Style style = kStyles[number < 0 || number > 2 ? 0 : number];
    const float detune = s_values[1] * 0.01f;
    const float late = s_values[2] * 0.01f * (RATE / 1000.0f);
    const float focus = 1.0f - s_host->expf(-6.2832f * s_values[3] / RATE);
    const float angle = s_values[4] * (0.01f * 1.570796f);
    const float dry = s_host->cosf(angle), wet = s_host->sinf(angle);
    const float warmth = s_values[5] * 0.01f;
    const float push = 0.2f + 2.3f * warmth;
    const int is_mono = s_values[6] >= 0.5f;
    const int is_tail = !in || !in[0];

    // On the stack while it works, as the scratch memory is slow
    Side sides[2] = { s_state->side[0], s_state->side[1] };
    sides[0].line = s_state->line[0];
    sides[1].line = s_state->line[1];

    for (uint32_t i = 0; i < samples; i++) {
        if (s_time % CONTROL == 0) {
            const float moved =
              style.move * s_host->sinf(6.2832f * style.move_rate * (float)s_time * (1.0f / RATE));
            for (int c = 0; c < 2; c++) {
                const float cents = detune * (style.cents[c] + (c ? moved : -moved));
                sides[c].ratio = s_host->expf(cents * (0.69314718f / 1200.0f));
                if (s_time == 0) sides[c].delay = 8.0f + late * style.delay[c];
            }
        }
        s_time++;

        float input[2];
        for (int c = 0; c < 2; c++) {
            input[c] = is_tail ? 0.0f : (float)(in[c] ? in[c] : in[0])[i] * (1.0f / 32768.0f);
        }
        const float middle = 0.5f * (input[0] + input[1]);
        for (int c = 0; c < 2; c++) {
            Side* side = &sides[c];
            // What is below the focus stays in the middle, as it was.
            side->low1 += focus * (input[c] - side->low1);
            side->low2 += focus * (side->low1 - side->low2);
            const float high = input[c] - side->low2;
            const float own = is_mono ? middle - 0.5f * (sides[0].low2 + sides[1].low2) : high;
            float x = own * push;
            x = x > 3.0f ? 1.0f : x < -3.0f ? -1.0f : x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
            side->line[s_write & (LINE - 1)] = x / push;

            const float nearest = 8.0f + late * style.delay[c];
            const float farthest = nearest + (float)MAX_JUMP;
            side->delay += 1.0f - side->ratio;
            if (side->fade == 0) {
                if (side->delay < nearest && side->ratio > 1.0f) jump(side, 1);
                else if (side->delay > farthest && side->ratio < 1.0f) jump(side, -1);
            }
            float y = read_line(side->line, side->delay < 3.0f ? 3.0f : side->delay);
            if (side->fade > 0) {
                side->old_delay += 1.0f - side->ratio;
                const float part = (float)side->fade * (1.0f / FADE);
                y += part * (read_line(side->line, side->old_delay < 3.0f ? 3.0f : side->old_delay) - y);
                side->fade--;
            }
            if (c < channels && out[c]) {
                const float result = side->low2 + dry * high + wet * y;
                out[c][i] = (int16_t)SATURATE_16BIT((int32_t)(result * 32767.0f));
            }
        }
        s_write = (s_write + 1) & (LINE - 1);
    }
    s_state->side[0] = sides[0];
    s_state->side[1] = sides[1];
    return (int32_t)samples;
}
