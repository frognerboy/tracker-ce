// The equaliser of an instrument: its curves, going from one to another without a click, and what is
// kept in the file.
#include "FakeTimer.h"
#include "mtStructs.h"
#include "sound_eq.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

static constexpr int kBlock = 128, kUnity = 65536;
static constexpr double kRate = AUDIO_SAMPLE_RATE_EXACT;
using P = SoundEqParams;

static double level(const std::vector<double>& x, size_t from, double hz)
{
    std::complex<double> sum = 0;
    double weights = 0;
    const size_t count = x.size() - from;
    for (size_t i = 0; i < count; i++)
    {
        const double w = 0.5 - 0.5 * cos(2 * M_PI * i / count);
        sum += w * x[from + i] * std::polar(1.0, -2 * M_PI * hz * i / kRate);
        weights += w;
    }
    return 2 * std::abs(sum) / weights;
}

// What comes out of a sine, in dB
static double gain(const P& params, double hz, double amplitude = 8000)
{
    SoundEq eq;
    eq.set(params, true);
    std::vector<double> out;
    int16_t block[kBlock];
    for (int b = 0; b < 200; b++)
    {
        for (int i = 0; i < kBlock; i++)
            block[i] = lround(amplitude * sin(2 * M_PI * hz * (b * kBlock + i) / kRate));
        eq.process(block, block, kUnity, kUnity);
        out.insert(out.end(), block, block + kBlock);
    }
    return 20 * log10(level(out, 40 * kBlock, hz) / amplitude + 1e-9);
}
static bool isNear(double a, double b, double by) { return fabs(a - b) <= by; }

// The largest jump of the slope, where a slow sine has nearly none
static double click(std::vector<double> x)
{
    double worst = 0;
    for (size_t i = 2; i < x.size(); i++)
        worst = std::max(worst, fabs(x[i] - 2 * x[i - 1] + x[i - 2]));
    return worst;
}

int main()
{
    printf("Curves\n");
    CHECK(isNear(gain({ .low = 12 }, 30), 6, 0.3) && isNear(gain({ .low = 12 }, 120), 3, 0.3) &&
          isNear(gain({ .low = 12 }, 2000), 0, 0.1));
    CHECK(isNear(gain({ .low = -24 }, 25), -12, 0.7));
    CHECK(isNear(gain({ .high = 12 }, 15000), 6, 0.6) && isNear(gain({ .high = 12 }, 7200), 3, 0.3) &&
          isNear(gain({ .high = 12 }, 500), 0, 0.1));
    CHECK(isNear(gain({ .mid = 18 }, 970), 9, 0.1) && isNear(gain({ .mid = 18 }, 60), 0, 0.15));
    CHECK(isNear(gain({ .mid = -24, .midFreq = 30 }, 7760), -12, 0.2));
    CHECK(isNear(gain({ .lowCut = 27 }, 121.3), -3, 0.2) && isNear(gain({ .lowCut = 27 }, 60.6), -12.3, 0.5) &&
          isNear(gain({ .lowCut = 27 }, 2000), 0, 0.1));
    CHECK(isNear(gain({ .highCut = 40 }, 1194), -3, 0.2) && isNear(gain({ .highCut = 40 }, 2388), -12.6, 0.8) &&
          isNear(gain({ .highCut = 40 }, 100), 0, 0.1));
    CHECK(isNear(gain({ .lowCut = 1, .highCut = 1 }, 1000), 0, 0.1));
    // Together they add up.
    CHECK(isNear(gain({ .lowCut = 20, .low = 8, .mid = -8, .high = 8, .highCut = 10 }, 970),
                 gain({ .lowCut = 20 }, 970) + gain({ .low = 8 }, 970) + gain({ .mid = -8 }, 970) +
                   gain({ .high = 8 }, 970) + gain({ .highCut = 10 }, 970), 0.02));

    printf("Quiet sounds stay clean\n");
    {
        SoundEq eq;
        eq.set({ .lowCut = 1, .low = 24 }, true);
        double worst = 0, sum = 0;
        for (int b = 0; b < 3000; b++)
        {
            int16_t block[kBlock] = {};
            if (b < 1000) for (int i = 0; i < kBlock; i++) block[i] = rand() % 20001 - 10000;
            eq.process(block, b < 1000 ? block : nullptr, kUnity, kUnity);
            if (b > 1400) for (int16_t s : block) worst = std::max<double>(worst, abs(s)), sum += s;
        }
        printf("  after the sound at most %g, ringing %d\n", worst, eq.isRinging());
        CHECK(worst <= 1 && !eq.isRinging());
    }

    printf("Nothing to do, nothing done\n");
    {
        SoundEq eq;
        CHECK(!eq.isOn());
        eq.set({}, true);
        eq.set({ .midFreq = 7 }, false);
        int16_t block[kBlock], copy[kBlock];
        for (int i = 0; i < kBlock; i++) block[i] = copy[i] = rand();
        while (eq.isOn()) eq.process(block, block, kUnity, kUnity);
        CHECK(!memcmp(block, copy, sizeof(block)));
        eq.set({ .low = 6 }, false);
        CHECK(eq.isOn());
        eq.process(block, block, kUnity, kUnity);
        eq.set({}, false);
        int blocks = 0;
        while (eq.isOn() && blocks < 100) { eq.process(block, block, kUnity, kUnity); blocks++; }
        printf("  off again after %d blocks\n", blocks);
        CHECK(blocks <= 11);
    }

    printf("Changes while a low sine sounds\n");
    for (bool isJump : { false, true })
    {
        double worst = 0, before = 0;
        for (int round = 0; round < 60; round++)
        {
            srand(round);
            const auto any = [] {
                P p = {};
                if (rand() % 2) p.lowCut = rand() % 30;
                if (rand() % 2) p.low = rand() % 49 - 24;
                if (rand() % 2) p.mid = rand() % 49 - 24;
                p.midFreq = rand() % 54 - 23;
                if (rand() % 2) p.high = rand() % 49 - 24;
                if (rand() % 2) p.highCut = rand() % 50;
                return p;
            };
            SoundEq eq;
            const P first = round % 3 == 0 ? P{} : any(), second = round % 3 == 1 ? P{} : any();
            eq.set(first, true);
            std::vector<double> steady, change;
            for (int b = 0; b < 120; b++)
            {
                int16_t block[kBlock];
                for (int i = 0; i < kBlock; i++)
                    block[i] = lround(4000 * sin(2 * M_PI * 100 * (b * kBlock + i) / kRate + round));
                if (b == 90) eq.set(second, isJump);
                if (eq.isOn()) eq.process(block, block, kUnity, kUnity);
                auto& to = b < 30 ? change : b < 89 ? steady : change;
                if (b >= 30) to.insert(to.end(), block, block + kBlock);
            }
            before = std::max(before, click(steady));
            worst = std::max(worst, click(change));
        }
        printf("  %s: largest corner %.0f, without a change %.0f\n", isJump ? "at once" : "gliding", worst, before);
        CHECK(worst < (isJump ? 700 : 60));
    }

    printf("Everything at its ends, loud, with interrupts\n");
    {
        srand(3);
        long long wrong = 0;
        SoundEq eq;
        for (int i = 0; i < 20000; i++)
        {
            if (rand() % 5 == 0)
                eq.set({ (uint8_t)(rand() % 2 ? 0 : rand() % 61), (int8_t)(rand() % 49 - 24), (int8_t)(rand() % 49 - 24),
                         (int8_t)(rand() % 54 - 23), (int8_t)(rand() % 49 - 24), (uint8_t)(rand() % 2 ? 0 : rand() % 51) },
                       rand() % 2, rand() % 3 ? 1.0f : 0.25f + rand() % 4);
            int16_t block[kBlock];
            for (int16_t& s : block) s = rand() % 2 ? 32767 : -32768;
            if (eq.isOn()) eq.process(block, block, rand() % 200000, rand() % 200000);
        }
        // Whatever happened before, it settles on what was asked for last.
        eq.set({}, false);
        int16_t block[kBlock], copy[kBlock];
        for (int b = 0; b < 40; b++)
        {
            for (int i = 0; i < kBlock; i++) block[i] = copy[i] = 3000 * sin(i * 0.1 + b);
            if (eq.isOn()) eq.process(block, block, kUnity, kUnity);
        }
        CHECK(!eq.isOn() && !memcmp(block, copy, sizeof(block)) && wrong == 0);
    }

    printf("In the file\n");
    {
        strInstrument instrument = defaultInstrumentParams;
        CHECK(instrument.getSoundEq() == P{});
        const P p = { 12, -5, 24, -23, -24, 50 };
        instrument.setSoundEq(p);
        CHECK(instrument.getSoundEq() == p);
        strInstrument copy;
        memcpy(&copy, &instrument, sizeof(copy));
        CHECK(copy.getSoundEq() == p && copy.playMode == instrument.playMode && copy.isActive == 0);
        instrument.setSoundEq({});
        CHECK(!memcmp(&instrument, &defaultInstrumentParams, sizeof(instrument)));
        int taken = 0;
        for (int i = 0; i < 100000; i++)
        {
            for (uint8_t* b : { instrument.eqLow, instrument.eqLow + 1, instrument.eqLow + 2, &instrument.eqCheck,
                                instrument.eqHigh, instrument.eqHigh + 1, &instrument.eqCut })
                *b = rand();
            const P read = instrument.getSoundEq();
            taken += !(read == P{});
            if (!read.isValid()) failures++;
        }
        printf("  random bytes are taken for an equaliser %d times in 100000\n", taken);
        CHECK(taken < 20);
    }
    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
