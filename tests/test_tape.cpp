// The live tape on the master: loudness, harmonics, response, overload and the end of the sound.
#include "FakeTimer.h"
#include "tape.h"
#include <cmath>
#include <cstdio>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

static constexpr int kBlock = 128, kLength = 44100;

static std::vector<double> play(SaturationType type, double hz, double dB, int peakOver = 1)
{
    Tape tape;
    std::vector<double> out;
    int32_t in[kBlock];
    int16_t block[kBlock];
    for (int i = 0; i < 2 * kLength; i += kBlock)
    {
        for (int n = 0; n < kBlock; n++)
            in[n] = lround(peakOver * 32767 * pow(10, dB / 20) * sin(2 * M_PI * hz * (i + n) / 44100));
        tape.process(block, in, type);
        for (int16_t s : block)
            out.push_back(s / 32767.0);
    }
    out.resize(2 * kLength);
    return { out.begin() + kLength, out.end() };
}

// Level of one whole frequency over one second
static double level(const std::vector<double>& x, double hz)
{
    double re = 0, im = 0;
    for (int i = 0; i < kLength; i++)
    {
        re += x[i] * cos(2 * M_PI * hz * i / 44100);
        im += x[i] * sin(2 * M_PI * hz * i / 44100);
    }
    return 2 * sqrt(re * re + im * im) / kLength;
}
static double dB(double x) { return 20 * log10(x + 1e-9); }

int main()
{
    const char* names[] = { "Light", "Medium", "Heavy" };
    double lastThird = -200;
    for (int t = 0; t < 3; t++)
    {
        const auto type = (SaturationType)(kTapeLight + t);
        printf("Tape %s\n", names[t]);

        printf("  1 kHz   ");
        double gain9 = 0, third = 0;
        for (double in : { -30, -18, -9, -6, -3, 0, 6 })
        {
            const auto y = play(type, 1000, in);
            const double g = dB(level(y, 1000)) - in, h3 = dB(level(y, 3000)) - dB(level(y, 1000));
            printf("%+.0f: %+.1f (3rd %.0f, 2nd %.0f)  ", in, g, h3, dB(level(y, 2000)) - dB(level(y, 1000)));
            if (in == -9)
                gain9 = g, third = h3;
        }
        printf("\n  -30 dB  ");
        std::vector<double> response;
        for (double hz : { 30, 50, 80, 120, 300, 1000, 5000, 10000, 15000, 18000 })
        {
            response.push_back(dB(level(play(type, hz, -30), hz)) + 30);
            printf("%.0f: %+.1f  ", hz, response.back());
        }
        printf("\n  0 dB    ");
        for (double hz : { 100, 1000, 5000, 10000, 15000 })
            printf("%.0f: %+.1f  ", hz, dB(level(play(type, hz, 0), hz)));

        // Anything at a frequency that isn't a harmonic is a false tone
        const auto y = play(type, 6000, -6);
        double worst = -200;
        for (int hz = 100; hz < 20000; hz += 100)
            if (hz % 6000)
                worst = fmax(worst, dB(level(y, hz)) - dB(level(y, 6000)));
        printf("\n  false tones at 6 kHz, -6 dB: %.0f dB\n", worst);

        CHECK(fabs(gain9 + 1.5) < 0.5); // leaves room for the bump
        CHECK(third > lastThird + 3 && third < -20);
        lastThird = third;
        CHECK(fmax(response[1], response[2]) > response[5] + 1.0); // low bump
        CHECK(fabs(response[6] - response[5]) < 1.0);
        CHECK(worst < -60);

        // Twice full scale: rounded, never folded over
        double peak = 0;
        for (double s : play(type, 100, 6))
            peak = fmax(peak, fabs(s));
        printf("  peak of a 100 Hz tone 6 dB over: %.2f\n", peak);
        CHECK(peak > 0.5 && peak <= 1.0001);

        Tape tape;
        int32_t in[kBlock] = {};
        int16_t out[kBlock];
        tape.process(out, in, type);
        CHECK(!tape.isRinging() && out[0] == 0 && out[127] == 0);
        for (int32_t& s : in)
            s = 20000;
        tape.process(out, in, type);
        CHECK(tape.isRinging());
        for (int32_t& s : in)
            s = 0;
        int blocks = 0, before = 0;
        while (tape.isRinging() && blocks < 1000)
        {
            before = out[127];
            tape.process(out, in, type);
            blocks++;
        }
        printf("  rings for %d blocks, last sample %d\n", blocks, before);
        CHECK(blocks < 100 && abs(before) <= 1);
    }
    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
