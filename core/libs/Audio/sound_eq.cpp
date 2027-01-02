#include "sound_eq.h"
#include "config.h"
#include "utility/dspinst.h"

#include <cmath>
#include <cstring>

// A multiplication and an addition take 2 cycles on the Cortex-M4, both in one instruction take 3.
#pragma GCC optimize("fp-contract=off")

namespace
{
constexpr int kFrequencies = 99;
constexpr int kLowShelfAt = 26;  // 120 Hz
constexpr int kMidAt = 56;       // 970 Hz
constexpr int kHighShelfAt = 85; // 7.2 kHz

struct Angle
{
    float cosine, sine;
};
struct Tables
{
    Angle angle[kFrequencies];
    float amplitude[2 * SoundEqParams::kGainMax + 1]; // square root of the gain
};

constexpr double exponential(double x)
{
    double sum = 1.0, term = 1.0;
    for (int i = 1; i < 40; i++)
    {
        term *= x / i;
        sum += term;
    }
    return sum;
}
constexpr double sine(double x)
{
    double sum = x, term = x;
    for (int i = 1; i < 20; i++)
    {
        term *= -x * x / ((2 * i) * (2 * i + 1));
        sum += term;
    }
    return sum;
}
constexpr Tables makeTables()
{
    constexpr double kPi = 3.14159265358979324;
    Tables tables = {};
    for (int i = 0; i < kFrequencies; i++)
    {
        const double frequency =
          20.0 * exponential(0.693147180559945309 * i / SoundEqParams::kStepsPerOctave);
        const double angle = 2.0 * kPi * frequency / (double)AUDIO_SAMPLE_RATE_EXACT;
        tables.angle[i].sine = (float)sine(angle);
        tables.angle[i].cosine = (float)sine(kPi / 2 - angle);
    }
    for (int i = 0; i <= 2 * SoundEqParams::kGainMax; i++)
    {
        // half dB / 40 * ln 10
        tables.amplitude[i] =
          (float)exponential((i - SoundEqParams::kGainMax) * 0.5 / 40.0 * 2.302585092994045684);
    }
    return tables;
}
constexpr Tables kTables = makeTables();

constexpr float kButterworth = 0.70710678f; // 1 / 2Q
constexpr float kMidWidth = 0.55f;
constexpr float kShelfWidth = 0.80f;

enum Band
{
    kLowCut,
    kLow,
    kMid,
    kHigh,
    kHighCut
};

int clampIndex(int value, int top) { return value < 0 ? 0 : value > top ? top : value; }
float amplitude(int gain)
{
    return kTables.amplitude[clampIndex(gain + SoundEqParams::kGainMax, 2 * SoundEqParams::kGainMax)];
}
} // namespace

// Returns false for a flat band.
AUDIO_CORE_RAM bool SoundEq::design(const SoundEqParams& params, int band, eq::Coefs& to)
{
    const auto at = [](int index) { return kTables.angle[clampIndex(index, kFrequencies - 1)]; };
    switch (band)
    {
        case kLowCut:
        case kHighCut:
        {
            const bool isLowCut = band == kLowCut;
            if ((isLowCut ? params.lowCut : params.highCut) == 0)
            {
                return false;
            }
            const Angle angle = at(isLowCut ? params.lowCut - 1 : kFrequencies - params.highCut);
            eq::designCut(to, isLowCut, angle.cosine, angle.sine, kButterworth);
            return true;
        }
        case kMid:
        {
            if (params.mid == 0)
            {
                return false;
            }
            const Angle angle = at(kMidAt + params.midFreq);
            eq::designBell(to, angle.cosine, angle.sine, kMidWidth, amplitude(params.mid));
            return true;
        }
        default:
        {
            const bool isLow = band == kLow;
            const int gain = isLow ? params.low : params.high;
            if (gain == 0)
            {
                return false;
            }
            const Angle angle = at(isLow ? kLowShelfAt : kHighShelfAt);
            eq::designShelf(to, isLow, angle.cosine, angle.sine, kShelfWidth, amplitude(gain));
            return true;
        }
    }
}

AUDIO_CORE_RAM void SoundEq::set(const SoundEqParams& params, bool isJump, float newGain)
{
    if (params == wanted && newGain == wantedGain)
    {
        return;
    }
    // The audio interrupt looks at these only after the count has changed. If this interrupts it
    // half way, it reads them again in the next block.
    wanted = params;
    wantedGain = newGain;
    isWantedAtOnce = isJump;
    changes = changes + 1;
}

AUDIO_CORE_RAM bool SoundEq::isRinging() const
{
    return isActive && row.isRinging();
}

AUDIO_CORE_RAM void SoundEq::clear()
{
    row.clear();
}

namespace
{
struct VoiceLevel
{
    float now, step;
};
EQ_INLINE void store(int16_t& to, float value, VoiceLevel& level)
{
    constexpr float kRound = 65536.5f; // to the nearest, without a choice for each sample
    level.now += level.step;
    to = signed_saturate_rshift((int32_t)(value * level.now + kRound) - (int32_t)kRound, 16, 0);
}
} // namespace

AUDIO_CORE_RAM void SoundEq::process(int16_t* dst,
                                     const int16_t* src,
                                     int32_t gainFrom,
                                     int32_t gainTo)
{
    static const int16_t silence[AUDIO_BLOCK_SAMPLES] = {};
    src = src == nullptr ? silence : src;

    if (!isActive)
    {
        row.begin(src[0]);
        isActive = true;
    }
    const float gainBefore = gain;
    if (changes != seenChanges)
    {
        seenChanges = changes;
        const SoundEqParams params = wanted;
        const bool isAtOnce = isWantedAtOnce;
        gainGoal = wantedGain;
        row.setGoals(isAtOnce,
                     [&params](int band, eq::Coefs& to) { return design(params, band, to); });
        gain = isAtOnce ? gainGoal : gain;
    }
    if (row.isGliding())
    {
        const float part = row.glide();
        gain = part == 1.0f ? gainGoal : gain + (gainGoal - gain) * part;
    }

    constexpr float kUnity = 1.0f / 65536.0f;
    VoiceLevel level = { gainBefore * kUnity * gainFrom, 0.0f };
    level.step = (gain * kUnity * gainTo - level.now) * (1.0f / AUDIO_BLOCK_SAMPLES);

    float between[AUDIO_BLOCK_SAMPLES];
    row.process(dst, src, between, level);

    isActive = row.hasBands() || row.isGliding() || gain != 1.0f;
}

const SoundEq* volatile SoundEqListener::listeningTo = nullptr;
volatile int SoundEqListener::heard = 0;
int16_t SoundEqListener::samples[kSamples] __attribute__((section(".noinit.$EXTERNAL_RAM")));

AUDIO_CORE_RAM void SoundEqListener::hear(const int16_t* block)
{
    memcpy(&samples[heard], block, AUDIO_BLOCK_SAMPLES * sizeof(int16_t));
    heard = heard + AUDIO_BLOCK_SAMPLES;
    if (heard == kSamples)
    {
        listeningTo = nullptr;
    }
}
