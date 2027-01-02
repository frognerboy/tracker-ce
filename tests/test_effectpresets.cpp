// Every preset of the card through its effect: it is for that effect, is heard, and does not overload
#include "tracker_plugin.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <string>
#include <vector>

struct Preset { char magic[4]; uint16_t version; char file[42]; uint8_t count, mask; float values[12]; };
static_assert(sizeof(Preset) == 100);
struct Effect
{
    const char* file;
    bool isGenerator;
    const PluginParam* params;
    void (*init)(void*, uint32_t, const PtfxHostApi*);
    void (*set)(uint8_t, float);
    int32_t (*process)(const int16_t**, int16_t**, uint32_t, uint8_t);
};
#define DECLARE(name) extern "C" { \
    extern const PluginParam name##_params[]; \
    void name##_init(void*, uint32_t, const PtfxHostApi*); \
    void name##_set(uint8_t, float); \
    int32_t name##_process(const int16_t**, int16_t**, uint32_t, uint8_t); }
#define ENTRY(name, file, isGenerator) { file ".ptfx", isGenerator, name##_params, name##_init, name##_set, name##_process }
DECLARE(echo) DECLARE(shift) DECLARE(robot) DECLARE(vinyl) DECLARE(filter) DECLARE(tape) DECLARE(transient) DECLARE(kick) DECLARE(chip) DECLARE(speech) DECLARE(waves)
static const Effect effects[] = {
    ENTRY(echo, "echo_machine", false), ENTRY(shift, "micro_shift", false), ENTRY(robot, "robot_voice", true), ENTRY(vinyl, "vinyl_record", false),
    ENTRY(filter, "multimode_filter", false), ENTRY(tape, "tape_machine", false), ENTRY(transient, "transient_shaper", false),
    ENTRY(kick, "analog_kick_gen", true), ENTRY(chip, "chiptune_gen", true), ENTRY(speech, "speech_gen", true), ENTRY(waves, "wave_maker", true) };

static uint32_t extra;
static void setExtra(uint32_t, uint32_t append) { extra = append; }
static const char* getText(uint8_t) { return "I AM A MACHINE"; }

using Sound = std::vector<int16_t>;
// Two bars of a kick, a hat and a chord, 3 dB below full scale
static void makeLoop(Sound (&s)[2])
{
    const int length = 2 * 88200;
    std::vector<float> x[2] = { std::vector<float>(length), std::vector<float>(length) };
    float most = 0;
    for (int i = 0; i < length; i++)
    {
        const float t = i / 44100.0f, beat = fmodf(t, 0.5f), half = fmodf(t + 0.25f, 0.5f);
        float chord = 0;
        for (float hz : { 110.0f, 220.0f, 261.6f, 329.6f }) chord += fmodf(t * hz, 1.0f) - 0.5f;
        for (int c = 0; c < 2; c++)
        {
            x[c][i] = sinf(6.2832f * (50 * beat - 3 * expf(-30 * beat))) * expf(-9 * beat) + chord * (c ? 0.16f : 0.12f) + (rand() / (float)RAND_MAX - 0.5f) * 0.5f * expf(-60 * half);
            most = std::max(most, fabsf(x[c][i]));
        }
    }
    for (int c = 0; c < 2; c++) for (float v : x[c]) s[c].push_back(v / most * 23197);
}
static double level(const Sound& s, size_t length)
{
    double sum = 0;
    for (size_t i = 0; i < length; i++) sum += double(s[i]) * s[i];
    return 10 * log10(sum / length / 32768 / 32768 + 1e-12);
}

int main(int count, char** files)
{
    int failures = 0;
    Sound loop[2];
    makeLoop(loop);
    const double before = level(loop[0], loop[0].size());
    for (int n = 1; n < count; n++)
    {
        Preset p = {};
        FILE* f = fopen(files[n], "rb");
        const bool isWhole = f && fread(&p, sizeof(p), 1, f) == 1 && fgetc(f) == EOF;
        if (f) fclose(f);
        const auto* e = std::find_if(std::begin(effects), std::end(effects), [&](const Effect& x) { return strcmp(x.file, p.file) == 0; });
        if (!isWhole || memcmp(p.magic, "PTFP", 4) != 0 || p.version != 1 || e == std::end(effects)) { printf("  FAIL  %s\n", files[n]), failures++; continue; }

        PtfxHostApi host = { 44100, sinf, cosf, tanf, tanhf, powf, expf, sqrtf, logf, log10f, fminf, fmaxf, fabsf, memcpy, memset, rand, setExtra };
        host.get_text_param = getText;
        std::vector<uint8_t> scratch(374000 + 64, 0);
        extra = 0;
        e->init(scratch.data(), 374000, &host);
        for (int i = 0; i < 12; i++) e->set(i, p.values[i]);
        const size_t length = e->isGenerator && extra != 0 ? 0 : loop[0].size(), total = length + extra;
        Sound out[2] = { Sound(total), Sound(total) };
        size_t at = 0;
        while (at < total)
        {
            uint32_t n = std::min<size_t>(4096, total - at);
            const int16_t* from[2] = {};
            if (at < length) n = std::min<size_t>(n, length - at), from[0] = &loop[0][at], from[1] = &loop[1][at];
            int16_t* to[2] = { &out[0][at], &out[1][at] };
            const int made = e->process(from, to, n, 2);
            if (made <= 0) break;
            at += made;
        }
        int most = 0, clipped = 0;
        for (const Sound& s : out) for (int v : s) most = std::max(most, abs(v)), clipped += abs(v) >= 32767;
        const double after = total ? level(out[0], e->isGenerator ? total : length) : -99;
        // A generator may be done before the end of the selection.
        const bool isRight = (at == total || (e->isGenerator && extra == 0 && at > 0)) && total > 1000 && total < 44100 * 45 && most > 1500 && clipped < (int)total / 500 && (e->isGenerator || fabs(after - before) < 24);
        failures += !isRight;
        printf("  %s  %-52s %5.2f s, peak %5.1f dB, %+5.1f dB, %d clipped\n", isRight ? "ok  " : "FAIL", strstr(files[n], "Presets/") + 8, total / 44100.0, 20 * log10(most / 32768.0 + 1e-9), e->isGenerator ? after : after - before, clipped);
    }
    if (count < 50) printf("  FAIL  too few presets\n"), failures++;
    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures != 0;
}
