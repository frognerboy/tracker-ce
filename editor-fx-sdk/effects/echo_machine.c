// PTFX_NAME: Echo Machine
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: EFFECT, STEREO
// PTFX_SCRATCH: 374000
//
// An echo with the sound of eight kinds of machines. Filters, saturation and wobble are inside the loop, so
// each repeat is a little further away from the one before.

#include "tracker_plugin.h"

const PluginParam PLUGIN_PARAMS[12] = {
    PTFX_PARAM_LIST("Style", 1, "Studio|Tape|Worn Tape|Tube|Analog|Lo-Fi|Phone|Diffuse"),
    PTFX_PARAM_LIST("Sync", 6, "Time|1/32|1/16|1/16.|1/8T|1/8|1/8.|1/4T|1/4|1/4.|1/2"),
    PTFX_PARAM_INT("Time", 5.0f, 2000.0f, 375.0f, 5.0f, "ms"),
    PTFX_PARAM_INT("BPM", 40.0f, 300.0f, 120.0f, 1.0f, ""),
    PTFX_PARAM_INT("Fdbk", 0.0f, 120.0f, 45.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Mix", 0.0f, 100.0f, 35.0f, 1.0f, "%"),
    PTFX_PARAM_LIST("Mode", 0, "Single|Wide|Dual 3:4|PingPong"),
    PTFX_PARAM_LIST("Tail", 0, "Ring Out|Cut Off"),
    PTFX_PARAM_INT("Drive", 0.0f, 100.0f, 30.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Wobble", 0.0f, 100.0f, 25.0f, 1.0f, "%"),
    PTFX_PARAM_INT("LowCut", 20.0f, 1000.0f, 60.0f, 10.0f, "Hz"),
    PTFX_PARAM_INT("HighCut", 500.0f, 16000.0f, 9000.0f, 100.0f, "Hz")
};

#define RATE       44100.0f
#define LINE       88700   // two seconds and some room for the wobble
#define MAX_TAIL   264600u // six seconds
#define CONTROL    32      // samples between two looks at the wobble
#define DIFFUSERS  3

typedef struct {
    float low_cut;  // at least, Hz
    float high_cut; // at most
    float bump;     // at 100 Hz, as a tape head has it
    float drive;    // added to the knob
    float bias;     // uneven saturation: even harmonics
    float wobble;
    float noise;
    int   hold;     // samples that are the same
    float steps;    // of the level, 0 = all
    float diffusion;
} Style;

static const Style kStyles[8] = {
    //  low   high    bump  drive  bias  wob   noise    hold steps diff
    {  20.0f, 18000.0f, 0.0f,  0.0f,  0.0f,  0.3f, 0.0f,     1, 0.0f,   0.0f  },
    {  40.0f,  7500.0f, 0.30f, 0.15f, 0.08f, 1.0f, 0.00008f, 1, 0.0f,   0.0f  },
    {  90.0f,  3800.0f, 0.45f, 0.30f, 0.14f, 2.4f, 0.0003f,  1, 0.0f,   0.0f  },
    {  50.0f,  9000.0f, 0.15f, 0.25f, 0.25f, 0.8f, 0.00005f, 1, 0.0f,   0.0f  },
    {  60.0f,  3000.0f, 0.0f,  0.10f, 0.04f, 0.6f, 0.0002f,  1, 0.0f,   0.0f  },
    {  60.0f,  6000.0f, 0.0f,  0.10f, 0.0f,  0.5f, 0.0f,     4, 64.0f,  0.0f  },
    { 450.0f,  2600.0f, 0.0f,  0.45f, 0.10f, 0.4f, 0.0002f,  2, 0.0f,   0.0f  },
    {  40.0f,  8000.0f, 0.0f,  0.0f,  0.0f,  1.0f, 0.0f,     1, 0.0f,   0.62f },
};
static const short kNotes[11] = { 0, 12, 24, 36, 32, 48, 72, 64, 96, 144, 192 }; // 96 is a quarter
static const short kDiffuserLengths[2][DIFFUSERS] = { { 347, 683, 1129 }, { 389, 617, 1201 } };

typedef struct {
    float high1, low1, low2, bump1, bump2, held;
    float delay, step; // in samples, and how it moves
    int   hold_count;
    int   at[DIFFUSERS];
} Channel;

typedef struct {
    int16_t line[2][LINE];
    int16_t diffuser[2][DIFFUSERS][1210];
    Channel channel[2];
} State;

static const PtfxHostApi* s_host = 0;
static State* s_state = 0;
static float  s_values[12];
static int    s_write = 0;
static int    s_control = 0;
static uint32_t s_time = 0, s_tail_at = 0, s_tail = 0, s_seed = 1;
static float  s_drift = 0.0f;

static float get_delay(void) {
    const int note = (int)(s_values[1] + 0.5f);
    float samples = s_values[2] * (RATE / 1000.0f);
    if (note > 0 && note < 11) {
        samples = RATE * 60.0f / (s_values[3] < 1.0f ? 120.0f : s_values[3]) * kNotes[note] / 96.0f;
    }
    return samples < 200.0f ? 200.0f : samples > 88200.0f ? 88200.0f : samples;
}

static void update_tail(void) {
    s_tail = 0;
    if (s_values[7] < 0.5f && s_values[5] > 0.0f) {
        const float feedback = s_values[4] * 0.01f;
        const float delay = get_delay();
        float level = 1.0f, samples = delay;
        while (level > 0.008f && samples < (float)MAX_TAIL) {
            level *= feedback;
            samples += delay;
        }
        s_tail = samples > (float)MAX_TAIL ? MAX_TAIL : (uint32_t)samples;
    }
    if (s_host && s_host->set_extra_samples) {
        s_host->set_extra_samples(0, s_tail);
    }
}

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_state = scratch_mem && scratch_size >= sizeof(State) ? (State*)scratch_mem : 0;
    for (int i = 0; i < 12; i++) {
        s_values[i] = PLUGIN_PARAMS[i].default_val;
    }
    s_write = s_control = 0;
    s_time = s_tail_at = 0;
    s_seed = 1;
    s_drift = 0.0f;
    if (s_state) {
        host->memset(s_state, 0, sizeof(State));
    }
    update_tail();
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 12) {
        s_values[index] = value;
        update_tail();
    }
}

static inline float saturate(float x) {
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    if (!out || !out[0] || channels == 0) {
        return 0;
    }
    if (!s_state) {
        return 0;
    }
    int number = (int)(s_values[0] + 0.5f);
    const Style style = kStyles[number < 0 || number > 7 ? 0 : number];
    const int   mode = (int)(s_values[6] + 0.5f);
    const float feedback = s_values[4] * 0.01f;
    const float mix = s_values[5] * 0.01f;
    const float dry = mix < 0.5f ? 1.0f : 2.0f - 2.0f * mix;
    const float wet = mix < 0.5f ? 2.0f * mix : 1.0f;
    const float amount = s_values[8] * 0.01f + style.drive;
    const float gain = 0.25f + 5.0f * amount * amount;
    const float makeup = s_host->sqrtf(1.0f + 3.0f * amount * amount);
    const float bias = style.bias;
    const float bias_out = saturate(bias);
    // Quiet sounds come through the curve as loud as they were.
    const float curve = 27.0f + 9.0f * bias * bias;
    const float slope = ((27.0f + 3.0f * bias * bias) * curve - 18.0f * bias * bias * (27.0f + bias * bias)) / (curve * curve);
    const float shrink = 1.0f / (gain * slope);

    const float low_cut = s_values[10] > style.low_cut ? s_values[10] : style.low_cut;
    const float high_cut = s_values[11] < style.high_cut ? s_values[11] : style.high_cut;
    const float high_k = 1.0f - s_host->expf(-6.2832f * low_cut / RATE);
    const float low_k = 1.0f - s_host->expf(-6.2832f * 1.4f * high_cut / RATE);
    const float bump_f = 2.0f * s_host->sinf(3.1416f * 100.0f / RATE);
    const float wobble = s_values[9] * s_values[9] * 0.0001f * style.wobble;
    const float base = get_delay();

    const int is_tail = !in || !in[0];

    // On the stack while it works, as the scratch memory is slow
    Channel channel[2] = { s_state->channel[0], s_state->channel[1] };

    for (uint32_t i = 0; i < samples; i++) {
        if (s_control == 0) {
            const float seconds = (float)s_time * (1.0f / RATE);
            s_seed = s_seed * 1664525u + 1013904223u;
            s_drift += 0.004f * ((float)(int32_t)s_seed * (1.0f / 2147483648.0f) - s_drift);
            for (int c = 0; c < 2; c++) {
                const float side = c ? 1.1f : 0.0f;
                const float moved = wobble * (150.0f * s_host->sinf(3.9f * seconds + side) +
                                              6.0f * s_host->sinf(39.0f * seconds + 2.0f * side) +
                                              900.0f * s_drift);
                float delay = base;
                if (c == 1 && mode == 1) delay = base + 490.0f;
                if (c == 1 && mode == 2) delay = base * 0.75f;
                const float room = delay - 40.0f < 440.0f ? delay - 40.0f : 440.0f;
                delay += moved > room ? room : moved < -room ? -room : moved;
                if (delay > (float)(LINE - 8)) delay = (float)(LINE - 8);
                Channel* ch = &channel[c];
                if (s_time == 0) ch->delay = delay;
                ch->step = (delay - ch->delay) * (1.0f / CONTROL);
            }
            s_control = CONTROL;
        }
        s_control--;
        s_time++;

        float fade = 1.0f;
        if (is_tail && s_tail > 0) {
            const uint32_t left = s_tail > s_tail_at ? s_tail - s_tail_at : 0;
            const uint32_t length = s_tail / 5;
            if (left < length) fade = (float)left / (float)length;
            s_tail_at++;
        }

        float echo[2], input[2];
        for (int c = 0; c < 2; c++) {
            Channel* ch = &channel[c];
            const int16_t* line = s_state->line[c];
            ch->delay += ch->step;

            // Between four samples
            const int whole = (int)ch->delay;
            const float t = 1.0f - (ch->delay - (float)whole);
            int at = s_write - whole - 1;
            if (at < 0) at += LINE;
            const int at0 = at == 0 ? LINE - 1 : at - 1;
            const int at2 = at + 1 == LINE ? 0 : at + 1;
            const int at3 = at2 + 1 == LINE ? 0 : at2 + 1;
            const float y0 = line[at0], y1 = line[at], y2 = line[at2], y3 = line[at3];
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            float x = (((c3 * t + c2) * t + c1) * t + y1) * (1.0f / 32768.0f);

            if (style.hold > 1 || style.steps > 0.0f) {
                if (ch->hold_count == 0) {
                    ch->held = style.steps > 0.0f
                                 ? (float)(int)(x * style.steps + (x < 0.0f ? -0.5f : 0.5f)) / style.steps
                                 : x;
                    ch->hold_count = style.hold;
                }
                ch->hold_count--;
                x = ch->held;
            }
            ch->high1 += high_k * (x - ch->high1);
            x -= ch->high1;
            ch->low1 += low_k * (x - ch->low1);
            ch->low2 += low_k * (ch->low1 - ch->low2);
            x = ch->low2;
            if (style.bump > 0.0f) {
                ch->bump1 += bump_f * ch->bump2;
                ch->bump2 += bump_f * (x - ch->bump1 - 1.2f * ch->bump2);
                x += style.bump * ch->bump2;
            }
            echo[c] = x;
            input[c] = is_tail ? 0.0f : (float)(in[c] ? in[c] : in[0])[i] * (1.0f / 32768.0f);
        }

        for (int c = 0; c < 2; c++) {
            Channel* ch = &channel[c];
            float x = mode == 3 ? (c == 0 ? 0.5f * (input[0] + input[1]) + feedback * echo[1] : echo[0])
                                : input[c] + feedback * echo[c];
            s_seed = s_seed * 1664525u + 1013904223u;
            x += style.noise * (float)(int32_t)s_seed * (1.0f / 2147483648.0f);
            x = (saturate(x * gain + bias) - bias_out) * shrink;
            if (style.diffusion > 0.0f) {
                for (int d = 0; d < DIFFUSERS; d++) {
                    int16_t* place = &s_state->diffuser[c][d][ch->at[d]];
                    const float old = (float)*place * (1.0f / 16384.0f);
                    const float now = x - style.diffusion * old;
                    *place = (int16_t)SATURATE_16BIT((int32_t)(now * 16384.0f));
                    x = old + style.diffusion * now;
                    if (++ch->at[d] == kDiffuserLengths[c][d]) ch->at[d] = 0;
                }
            }
            s_state->line[c][s_write] = (int16_t)SATURATE_16BIT((int32_t)(x * 32767.0f));
        }
        if (++s_write == LINE) s_write = 0;

        for (int c = 0; c < channels && c < 2; c++) {
            if (!out[c]) continue;
            // In step with the first echo, which is on the left
            const float y = dry * input[c] + wet * makeup * echo[c] * fade;
            out[c][i] = (int16_t)SATURATE_16BIT((int32_t)(y * 32767.0f));
        }
    }
    s_state->channel[0] = channel[0];
    s_state->channel[1] = channel[1];
    return (int32_t)samples;
}
