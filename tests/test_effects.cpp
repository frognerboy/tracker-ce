// Effects for the Sample Editor, the same sources as on the card: echo, width, the robot voice and the record
#include "tracker_plugin.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define EFFECT(name) extern "C" { \
    extern const PluginParam name##_params[]; \
    void name##_init(void*, uint32_t, const PtfxHostApi*); \
    void name##_set(uint8_t, float); \
    int32_t name##_process(const int16_t**, int16_t**, uint32_t, uint8_t); }
EFFECT(echo) EFFECT(shift) EFFECT(robot) EFFECT(vinyl)

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static uint32_t extra = 0;
static std::string text;
static const char* getText(uint8_t) { return text.c_str(); }
static void setExtra(uint32_t, uint32_t append) { extra = append; }

using Sound = std::vector<int16_t>;
struct Stereo { Sound side[2]; };
struct Effect
{
    const PluginParam* params;
    int count;
    void (*init)(void*, uint32_t, const PtfxHostApi*);
    void (*set)(uint8_t, float);
    int32_t (*process)(const int16_t**, int16_t**, uint32_t, uint8_t);
    Stereo run(const Stereo* in, std::vector<std::pair<std::string, float>> values = {}, int block = 1024) const
    {
        PtfxHostApi host = { 44100, sinf, cosf, tanf, tanhf, powf, expf, sqrtf, logf, log10f, fminf, fmaxf, fabsf, memcpy, memset, rand, setExtra };
        host.get_text_param = getText;
        std::vector<uint8_t> scratch(374000 + 64, 0);
        extra = 0;
        init(scratch.data(), 374000, &host);
        for (int i = 0; i < 12; i++)
        {
            float value = i < count ? params[i].default_val : 0;
            for (auto& [name, v] : values) if (i < count && name == params[i].label) value = v;
            set(i, value);
        }
        const uint32_t length = in ? in->side[0].size() : 0, total = length + extra;
        Stereo out = { { Sound(total), Sound(total) } };
        for (uint32_t at = 0; at < total;)
        {
            uint32_t n = std::min<uint32_t>(block, total - at);
            const int16_t* from[2] = {};
            if (at < length) n = std::min(n, length - at), from[0] = &in->side[0][at], from[1] = &in->side[1][at];
            int16_t* to[2] = { &out.side[0][at], &out.side[1][at] };
            const int32_t made = process(from, to, n, 2);
            if (made <= 0) { printf("  stopped at %u of %u\n", at, total), failures++; break; }
            at += made;
        }
        return out;
    }
};
static const Effect echo = { echo_params, 12, echo_init, echo_set, echo_process };
static const Effect shift = { shift_params, 8, shift_init, shift_set, shift_process };
static const Effect vinyl = { vinyl_params, 12, vinyl_init, vinyl_set, vinyl_process };
static const Effect robot = { robot_params, 12, robot_init, robot_set, robot_process };

static int peakAt(const Sound& s, int from, int to)
{
    return std::max_element(s.begin() + from, s.begin() + to, [](int a, int b) { return abs(a) < abs(b); }) - s.begin();
}
static Stereo sine(float hz, int length, float level)
{
    Stereo s = { { Sound(length), Sound(length) } };
    for (int i = 0; i < length; i++) s.side[0][i] = s.side[1][i] = level * sinf(6.2831853 * hz * i / 44100);
    return s;
}
static double crossings(const Sound& s, int from, int to) // the frequency
{
    double first = 0, last = 0;
    int n = 0;
    for (int i = from; i < to; i++)
        if (s[i] < 0 && s[i + 1] >= 0) last = i + -s[i] / double(s[i + 1] - s[i]), first = n++ ? first : last;
    return 44100 * (n - 1) / (last - first);
}

int main()
{
    printf("Echo: on the beat, in all styles\n");
    Stereo click = { { Sound(2000), Sound(2000) } };
    for (int i = 0; i < 40; i++) click.side[0][100 + i] = click.side[1][100 + i] = 12000 * sin(M_PI * i / 40);
    for (int style = 0; style < 8; style++)
    {
        const Stereo o = echo.run(&click, { { "Style", style }, { "Sync", 5 }, { "BPM", 120 }, { "Wobble", 0 }, { "Mix", 50 }, { "Fdbk", 50 }, { "LowCut", 20 } });
        bool isOnBeat = true;
        for (int n = 1; n < 4; n++) isOnBeat &= abs(peakAt(o.side[0], n * 11025, n * 11025 + 400) - n * 11025 - 120) < (style == 6 ? 40 : 200);
        if (!isOnBeat || o.side[0].back() != 0) printf("  style %d\n", style), failures++;
    }
    const Stereo pingPong = echo.run(&click, { { "Style", 0 }, { "Sync", 5 }, { "Mode", 3 }, { "Mix", 100 }, { "Wobble", 0 } });
    CHECK(abs(pingPong.side[0][11145]) > 8000 && abs(pingPong.side[1][11145]) < 50);
    CHECK(abs(pingPong.side[1][22170]) > 2000 && abs(pingPong.side[0][22170]) < 50);
    CHECK(echo.run(&click, { { "Tail", 1 } }).side[0].size() == 2000);
    Stereo loud = sine(110, 22050, 32000);
    bool isBounded = true;
    for (int style = 0; style < 8; style++)
    {
        const Stereo o = echo.run(&loud, { { "Style", style }, { "Sync", 2 }, { "Fdbk", 120 }, { "Mix", 100 }, { "Drive", 100 }, { "Wobble", 100 } });
        for (int i = 44100; i < (int)o.side[0].size(); i++) isBounded &= abs(o.side[0][i]) < 32000;
        isBounded &= o.side[0].size() == 22050 + 264600;
    }
    CHECK(isBounded);
    CHECK(echo.run(&loud, {}, 1024).side[1] == echo.run(&loud, {}, 77).side[1]);

    printf("Width: one side lower, the other one higher\n");
    for (float hz : { 110.f, 441.f, 1900.f })
    {
        const Stereo in = sine(hz, 5 * 44100, 10000), o = shift.run(&in, { { "Mix", 100 }, { "Focus", 20 }, { "Warmth", 0 } });
        const double low = 1200 * log2(crossings(o.side[0], 8000, 200000) / hz), high = 1200 * log2(crossings(o.side[1], 8000, 200000) / hz);
        printf("  %.0f Hz: %.2f and %.2f cents\n", hz, low, high);
        if (fabs(low + 9) > 0.3 || fabs(high - 9) > 0.3) failures++;
        int step = 0;
        for (size_t i = 8000; i + 1 < o.side[0].size(); i++) step = std::max(step, abs(o.side[0][i + 1] - o.side[0][i]));
        CHECK(step < 10000 * 6.2832 * hz / 44100 * 1.25 + 30); // it does not click when it jumps
    }
    const Stereo bass = sine(60, 44100, 10000), same = shift.run(&bass, { { "Focus", 4000 } });
    CHECK(abs(same.side[0][30000] - same.side[1][30000]) < 300); // below the focus it stays in the middle
    const Stereo off = shift.run(&loud, { { "Mix", 0 } });
    int difference = 0;
    for (int i = 0; i < 22050; i++) difference = std::max(difference, abs(off.side[0][i] - loud.side[0][i]));
    CHECK(difference <= 3);
    CHECK(shift.run(&loud, { { "Style", 1 } }, 1024).side[1] == shift.run(&loud, { { "Style", 1 } }, 77).side[1]);

    printf("Robot voice: whole steps, one syllable on each\n");
    const auto steps = [&](const char* words, float bpm = 120, float step = 3) { text = words; return robot.run(nullptr, { { "BPM", bpm }, { "Step", step } }).side[0].size(); };
    CHECK(steps("I AM A MACHINE") == 5 * 11025);
    CHECK(steps("ONE, TWO. THREE") == 6 * 11025);
    CHECK(steps("COMPUTER") == 3 * 11025 && steps("COMPUTER", 120, 5) == 3 * 22050 && steps("COMPUTER", 60) == 3 * 22050);
    CHECK(steps("") > 0 && steps("?!") == 11025 && steps("HMM") == 11025);
    CHECK(steps("ONE TWO THREE FOUR FIVE SIX SEVEN EIGHT NINE ONE TWO THREE", 40, 7) <= 441000);
    text = "ONE SIX";
    const Sound gated = robot.run(nullptr, { { "Gate", 50 }, { "Smooth", 0 } }).side[0];
    int rest = 0;
    for (int i = 8500; i < 11000; i++) rest = std::max(rest, abs(gated[i]));
    CHECK(rest < 300 && abs(gated[peakAt(gated, 0, 5000)]) > 8000);
    bool isTuned = true;
    text = "AH";
    for (int octave = -1; octave <= 4; octave++)
    {
        const Sound o = robot.run(nullptr, { { "Octave", octave }, { "Note", 9 }, { "Step", 7 }, { "BPM", 60 } }).side[0];
        const int period = round(44100 / (440 * exp2(octave - 4)));
        double same = 0, energy = 0;
        for (int i = 20000; i < 20000 + 4 * 3208; i++) same += double(o[i]) * o[i + period], energy += double(o[i]) * o[i];
        isTuned &= same > 0.9 * energy;
    }
    CHECK(isTuned);
    text = "HELLO WORLD";
    CHECK(robot.run(nullptr, { { "Chord", 3 } }, 1024).side[0] == robot.run(nullptr, { { "Chord", 3 } }, 77).side[0]);

    printf("Record: the pitch at the speed of the turntable, and scratches that come round\n");
    using Values = std::vector<std::pair<std::string, float>>;
    const auto with = [](Values more) { Values v = { { "Crackle", 0 }, { "Surface", 0 }, { "Rumble", 0 }, { "Warp", 0 }, { "Drive", 0 }, { "Inside", 0 } }; v.insert(v.begin(), more.begin(), more.end()); std::reverse(v.begin(), v.end()); return v; };
    const Stereo tone = sine(1000, 8 * 44100, 8000);
    for (int speed = 0; speed < 3; speed++)
    {
        const Sound o = vinyl.run(&tone, with({ { "Speed", speed }, { "Warp", 100 } })).side[0];
        std::vector<double> cents;
        for (int i = 2000; i + 4410 < (int)o.size(); i += 1102) cents.push_back(1200 * log2(crossings(o, i, i + 2205) / 1000));
        int turns = 0;
        for (size_t i = 1; i < cents.size(); i++) turns += cents[i - 1] < 0 && cents[i] >= 0;
        const double wanted = (speed == 0 ? 33.333 : speed == 1 ? 45 : 78) / 60 * 8, most = *std::max_element(cents.begin(), cents.end());
        printf("  %d turns in 8 s, %.0f cents\n", turns, most);
        if (fabs(turns - wanted) > 1.2 || most < 45 || most > 100) failures++;
    }
    CHECK(fabs(1200 * log2(crossings(vinyl.run(&tone, with({})).side[0], 5000, 300000) / 1000)) < 0.01); // and no more than that
    const Stereo silence = { { Sound(6 * 44100), Sound(6 * 44100) } };
    const Sound none = vinyl.run(&silence, with({})).side[0], dust = vinyl.run(&silence, with({ { "Crackle", 50 } })).side[0];
    CHECK(*std::max_element(none.begin(), none.end()) == 0 && abs(dust[peakAt(dust, 0, dust.size())]) > 1000);
    CHECK(vinyl.run(&tone, with({ { "SpinUp", 1000 } })).side[0].size() == 8 * 44100 + 22050);
    bool isSafe = true;
    for (int record = 0; record < 4; record++)
        for (int needle = 0; needle < 4; needle++)
        {
            const Sound o = vinyl.run(&loud, { { "Record", record }, { "Needle", needle }, { "Inside", 100 }, { "Warp", 100 }, { "Crackle", 100 }, { "Surface", 100 }, { "Rumble", 100 }, { "Drive", 100 }, { "SpinUp", 2000 } }).side[1];
            double sum = 0;
            for (int16_t v : o) sum += v;
            isSafe &= o.size() == 22050 + 44100 && fabs(sum / o.size()) < 200;
        }
    CHECK(isSafe);
    CHECK(vinyl.run(&loud, {}, 1024).side[1] == vinyl.run(&loud, {}, 77).side[1]);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
