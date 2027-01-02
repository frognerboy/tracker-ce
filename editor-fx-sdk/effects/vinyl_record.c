// PTFX_NAME: Vinyl Record
// PTFX_AUTHOR: Tracker CE
// PTFX_FLAGS: EFFECT, STEREO
// PTFX_SCRATCH: 232000
//
// The sample as it comes back from a record: how it was cut and pressed, where on the side it is, the needle
// that reads it, and a turntable that is not quite even. Scratches come round with each turn.

#include "tracker_plugin.h"

const PluginParam PLUGIN_PARAMS[12] = {
    PTFX_PARAM_LIST("Speed", 1, "33 LP|45 Single|78"),
    PTFX_PARAM_LIST("Record", 1, "Lacquer|Vinyl|Worn|Shellac"),
    PTFX_PARAM_LIST("Needle", 0, "Studio|Club|Home|Crystal"),
    PTFX_PARAM_INT("Inside", 0.0f, 100.0f, 30.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Warp", 0.0f, 100.0f, 30.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Crackle", 0.0f, 100.0f, 30.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Surface", 0.0f, 100.0f, 25.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Rumble", 0.0f, 100.0f, 15.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Drive", 0.0f, 100.0f, 25.0f, 1.0f, "%"),
    PTFX_PARAM_INT("Width", 0.0f, 100.0f, 90.0f, 1.0f, "%"),
    PTFX_PARAM_INT("SpinUp", 0.0f, 2000.0f, 0.0f, 50.0f, "ms"),
    PTFX_PARAM_INT("Output", -12.0f, 12.0f, 0.0f, 1.0f, "dB")
};

#define RATE      44100.0f
#define LINE      54000 // a second for the start, and the warp
#define CONTROL   32
#define SCRATCHES 5
#define TURN      6.2831853f

typedef struct { float b0, b1, b2, a1, a2; } Shape;
typedef struct { float z1, z2; } Memory;

typedef struct {
    float high_cut;   // Hz, at the outside of a side at 45
    float distortion; // of the top, which the needle cannot follow
    float crackle, surface;
} Pressing;
typedef struct {
    float low_cut, high_cut;
    float bell_hz, bell_db, bell_q;
    float bass_db; // at 90 Hz
} Needle;

static const Pressing kPressings[4] = {
    { 19000.0f, 0.10f, 0.25f, 0.35f },
    { 16000.0f, 0.20f, 1.0f,  1.0f  },
    { 9500.0f,  0.60f, 2.2f,  2.0f  },
    { 6000.0f,  0.50f, 2.6f,  4.0f  },
};
static const Needle kNeedles[4] = {
    { 20.0f,  20000.0f, 12000.0f, 1.0f, 0.8f, 0.0f },
    { 25.0f,  17000.0f, 8000.0f,  2.0f, 0.7f, 2.5f },
    { 70.0f,  12000.0f, 3200.0f,  2.0f, 0.6f, -1.0f },
    { 180.0f, 5200.0f,  2400.0f,  6.0f, 0.8f, -4.0f },
};

typedef struct {
    Memory low_cut, bell, bass, top1, top2, side;
    float  last, hiss, pink;
    float  ring1, ring2; // of a crackle
} Channel;

typedef struct {
    Channel  channel[2];
    float    delay, step, phase, drift1, drift2;
    float    rumble1, rumble2, rumble3;
    float    scratch_level[SCRATCHES];
    uint32_t seed, time;
    int      control, write;
} Work;

typedef struct {
    int16_t line[2][LINE];
    Work    work;
} State;

static const PtfxHostApi* s_host = 0;
static State* s_state = 0;
static float  s_values[12];

static void update_tail(void) {
    // While it comes up to speed half of the time is lost.
    if (s_host && s_host->set_extra_samples) {
        s_host->set_extra_samples(0, (uint32_t)(s_values[10] * 0.5f * (RATE / 1000.0f)));
    }
}

void plugin_init(void* scratch_mem, uint32_t scratch_size, const PtfxHostApi* host) {
    s_host = host;
    s_state = scratch_mem && scratch_size >= sizeof(State) ? (State*)scratch_mem : 0;
    for (int i = 0; i < 12; i++) {
        s_values[i] = PLUGIN_PARAMS[i].default_val;
    }
    if (s_state) {
        host->memset(s_state, 0, sizeof(State));
        s_state->work.seed = 1;
    }
    update_tail();
}

void plugin_set_param(uint8_t index, float value) {
    if (index < 12) {
        s_values[index] = value;
        update_tail();
    }
}

static inline float filter(const Shape* s, Memory* m, float x) {
    const float y = s->b0 * x + m->z1;
    m->z1 = s->b1 * x - s->a1 * y + m->z2;
    m->z2 = s->b2 * x - s->a2 * y;
    return y;
}

enum { kLowPass, kHighPass, kBell, kLowShelf };

static Shape make_shape(int kind, float hz, float q, float db) {
    Shape s;
    if (hz > 20000.0f) hz = 20000.0f;
    const float w = TURN * hz / RATE, c = s_host->cosf(w);
    const float alpha = s_host->sinf(w) / (2.0f * q);
    const float a = s_host->powf(10.0f, db / 40.0f);
    float a0 = 1.0f + alpha;
    s.a1 = -2.0f * c;
    s.a2 = 1.0f - alpha;
    if (kind == kLowPass) {
        s.b1 = 1.0f - c;
        s.b0 = s.b2 = 0.5f * s.b1;
    } else if (kind == kHighPass) {
        s.b1 = -1.0f - c;
        s.b0 = s.b2 = -0.5f * s.b1;
    } else if (kind == kBell) {
        s.b0 = 1.0f + alpha * a;
        s.b1 = s.a1;
        s.b2 = 1.0f - alpha * a;
        a0 = 1.0f + alpha / a;
        s.a2 = 1.0f - alpha / a;
    } else {
        const float r = 2.0f * s_host->sqrtf(a) * alpha;
        s.b0 = a * ((a + 1.0f) - (a - 1.0f) * c + r);
        s.b1 = 2.0f * a * ((a - 1.0f) - (a + 1.0f) * c);
        s.b2 = a * ((a + 1.0f) - (a - 1.0f) * c - r);
        a0 = (a + 1.0f) + (a - 1.0f) * c + r;
        s.a1 = -2.0f * ((a - 1.0f) + (a + 1.0f) * c);
        s.a2 = (a + 1.0f) + (a - 1.0f) * c - r;
    }
    a0 = 1.0f / a0;
    s.b0 *= a0, s.b1 *= a0, s.b2 *= a0, s.a1 *= a0, s.a2 *= a0;
    return s;
}

static inline float noise(uint32_t* seed) {
    *seed = *seed * 1664525u + 1013904223u;
    return (float)(int32_t)*seed * (1.0f / 2147483648.0f);
}

static int get_choice(int index, int count) {
    const int choice = (int)(s_values[index] + 0.5f);
    return choice < 0 || choice >= count ? 0 : choice;
}

int32_t plugin_process_block(const int16_t** in, int16_t** out, uint32_t samples, uint8_t channels) {
    static const float kTurnsPerSecond[3] = { 0.5555556f, 0.75f, 1.3f };
    static const float kReach[3] = { 0.85f, 1.0f, 1.0f }; // a slower record has less of the top
    // Where the scratches are on the record, in parts of a turn
    static const float kPlaces[SCRATCHES] = { 0.11f, 0.19f, 0.52f, 0.57f, 0.83f };

    if (!out || !out[0] || !s_state || channels == 0) {
        return 0;
    }
    const int speed = get_choice(0, 3);
    const Pressing pressing = kPressings[get_choice(1, 4)];
    const Needle needle = kNeedles[get_choice(2, 4)];
    const float inside = s_values[3] * 0.01f;
    const float turns = kTurnsPerSecond[speed];

    float top_hz = pressing.high_cut * kReach[speed] * (1.0f - 0.5f * inside);
    if (top_hz > needle.high_cut) top_hz = needle.high_cut;
    const Shape low_cut = make_shape(kHighPass, needle.low_cut, 0.7071f, 0.0f);
    const Shape bell = make_shape(kBell, needle.bell_hz, needle.bell_q, needle.bell_db);
    const Shape bass = make_shape(kLowShelf, 90.0f, 0.7071f, needle.bass_db);
    const Shape top1 = make_shape(kLowPass, top_hz, 0.5412f, 0.0f);
    const Shape top2 = make_shape(kLowPass, top_hz, 1.3066f, 0.0f);
    const Shape side_cut = make_shape(kHighPass, 150.0f, 0.7071f, 0.0f); // the bass is cut in the middle

    const float warp = s_values[4] * 0.01f;
    const float reach = warp * warp * 0.035f / (TURN * turns) * RATE; // samples, 60 cents at most
    const float crackle = s_values[5] * 0.01f;
    const float pops = crackle * crackle * pressing.crackle * 22.0f / RATE; // for each sample
    const float pop_level = (0.04f + 0.18f * crackle) * (crackle > 0.0f ? 1.0f : 0.0f);
    const float surface = s_values[6] * s_values[6] * 0.0001f * pressing.surface * 0.02f;
    const float rumble = s_values[7] * s_values[7] * 0.0001f * 60.0f;
    const float drive = 0.25f + 2.75f * s_values[8] * 0.01f;
    const float bent = (0.3f + 0.7f * inside) * (0.3f + 1.4f * s_values[8] * 0.01f) * pressing.distortion;
    const float width = s_values[9] * 0.01f;
    const float output = s_host->powf(10.0f, s_values[11] / 20.0f) * 32767.0f;
    const float spin_up = s_values[10] * (RATE / 1000.0f);

    const int is_tail = !in || !in[0];
    Work work; // on the stack while it works, as the scratch memory is slow
    s_host->memcpy(&work, &s_state->work, sizeof(work));
    const float turn_step = turns / RATE;

    for (uint32_t i = 0; i < samples; i++) {
        if (work.control == 0) {
            work.control = CONTROL;
            work.drift1 += 0.002f * (noise(&work.seed) - work.drift1);
            work.drift2 += 0.002f * (work.drift1 - work.drift2);
            const float angle = TURN * work.phase;
            const float curve = 1.0f - s_host->cosf(angle) + 0.15f * (1.0f - s_host->cosf(2.0f * angle));
            float delay = 2.0f + reach * curve * (1.0f + 10.0f * work.drift2);
            if (spin_up > 0.0f) {
                // From still to full speed: the needle falls behind, and then stays there.
                const float part = (float)work.time < spin_up ? (float)work.time / spin_up : 1.0f;
                delay += spin_up * (part - 0.5f * part * part);
            }
            if (delay > (float)(LINE - 8)) delay = (float)(LINE - 8);
            if (work.time == 0) work.delay = delay;
            work.step = (delay - work.delay) * (1.0f / CONTROL);
        }
        work.control--;
        work.delay += work.step;

        const float before = work.phase;
        work.phase += turn_step;
        int pop = 0;
        float pop_size = 0.0f, pop_side = 0.0f;
        for (int s = 0; s < SCRATCHES; s++) {
            if (before < kPlaces[s] && work.phase >= kPlaces[s]) {
                // The next groove is a little further out, where the scratch is a little different.
                work.scratch_level[s] = 0.6f * work.scratch_level[s] + 0.4f * (0.5f + 0.5f * noise(&work.seed));
                pop = crackle > 0.0f;
                pop_size = 0.8f * work.scratch_level[s] * (0.4f + 0.6f * crackle);
                pop_side = s & 1 ? 0.5f : -0.4f;
            }
        }
        if (work.phase >= 1.0f) work.phase -= 1.0f;
        if (!pop && 0.5f + 0.5f * noise(&work.seed) < pops) {
            const float size = 0.5f + 0.5f * noise(&work.seed);
            pop = 1;
            pop_size = 0.08f + size * size * size; // most of them are small
            pop_side = noise(&work.seed);
        }

        float x[2];
        for (int c = 0; c < 2; c++) {
            const float input = is_tail ? 0.0f : (float)(in[c] ? in[c] : in[0])[i];
            s_state->line[c][work.write] = (int16_t)input;
        }
        const int whole = (int)work.delay;
        const float t = 1.0f - (work.delay - (float)whole);
        int at = work.write - whole - 1;
        if (at < 0) at += LINE;
        const int at0 = at == 0 ? LINE - 1 : at - 1;
        const int at2 = at + 1 == LINE ? 0 : at + 1;
        const int at3 = at2 + 1 == LINE ? 0 : at2 + 1;
        for (int c = 0; c < 2; c++) {
            const int16_t* line = s_state->line[c];
            const float y0 = line[at0], y1 = line[at], y2 = line[at2], y3 = line[at3];
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            x[c] = (((c3 * t + c2) * t + c1) * t + y1) * (1.0f / 32768.0f);
        }
        if (++work.write == LINE) work.write = 0;
        if (spin_up > 0.0f && (float)work.time < 0.1f * spin_up) {
            const float part = (float)work.time / (0.1f * spin_up); // too slow to be loud
            x[0] *= part, x[1] *= part;
        }
        work.time++;

        // How it is cut: the bass in the middle, and not too wide
        const float middle = 0.5f * (x[0] + x[1]);
        const float side = filter(&side_cut, &work.channel[0].side, 0.5f * (x[0] - x[1]) * width);

        // The motor shakes the needle up and down: most of it is different on both sides.
        work.rumble1 += 0.006f * (noise(&work.seed) - work.rumble1);
        work.rumble2 += 0.006f * (work.rumble1 - work.rumble2);
        work.rumble3 += 0.0008f * (work.rumble2 - work.rumble3);
        const float shake = rumble * 0.04f * (work.rumble2 - work.rumble3);

        for (int c = 0; c < 2; c++) {
            Channel* ch = &work.channel[c];
            float y = c ? middle - side : middle + side;

            // A round needle in a sharp groove: fast movements come out bent.
            const float change = y - ch->last;
            ch->last = y;
            float tracing = bent * 6.0f * change * change;
            if (tracing > 0.25f) tracing = 0.25f;
            y += change > 0.0f ? tracing : -0.6f * tracing;
            const float pushed = y * drive > 3.0f ? 3.0f : y * drive < -3.0f ? -3.0f : y * drive;
            y = pushed * (27.0f + pushed * pushed) / (27.0f + 9.0f * pushed * pushed) / drive;

            const float white = noise(&work.seed);
            ch->pink += 0.15f * (white - ch->pink);
            ch->hiss += 0.03f * (ch->pink - ch->hiss);
            y += surface * (0.4f * white + 1.6f * (ch->pink - ch->hiss));
            y += c ? -0.7f * shake : shake;

            // A grain of dust is over in no time, but the needle rings.
            float kick = 0.0f;
            if (pop) {
                kick = pop_level * pop_size * (c ? 1.0f - pop_side * 0.6f : 1.0f + pop_side * 0.6f);
            }
            const float ring = kick + 1.30f * ch->ring1 - 0.62f * ch->ring2;
            ch->ring2 = ch->ring1;
            ch->ring1 = ring < 1e-15f && ring > -1e-15f ? 0.0f : ring;
            y += ring;

            y = filter(&low_cut, &ch->low_cut, y);
            y = filter(&bass, &ch->bass, y);
            y = filter(&bell, &ch->bell, y);
            y = filter(&top1, &ch->top1, y);
            y = filter(&top2, &ch->top2, y);
            if (c < channels && out[c]) {
                out[c][i] = (int16_t)SATURATE_16BIT((int32_t)(y * output));
            }
        }
    }
    s_host->memcpy(&s_state->work, &work, sizeof(work));
    return (int32_t)samples;
}
