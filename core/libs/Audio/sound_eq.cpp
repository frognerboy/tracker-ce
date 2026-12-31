#include "sound_eq.h"
#include "config.h"
#include "utility/dspinst.h"

#include <cmath>
#include <cstring>

// A multiplication and an addition take 2 cycles on the Cortex-M4, both in one instruction take 3.
#pragma GCC optimize("fp-contract=off")

namespace
{
constexpr int kGlideBlocks = 8;
constexpr int kSettleBlocks = 2; // after gliding, for kFlat to forget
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
// Lets all through as it is. A difference with what was heard before fades within 1 ms.
constexpr SoundEq::Coefs kFlat = { 1.0f, -0.97f, 0.0f, 0.97f, 0.0f };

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

// The gain is applied by the last filter, and the first one reads the samples itself: going through
// the block once more for each of these would take as long as half a filter.
struct SoundEq::Level
{
    float now, step;
};

inline __attribute__((always_inline)) void SoundEq::store(float& to, float value, Level&)
{
    to = value;
}
inline __attribute__((always_inline)) void SoundEq::store(int16_t& to, float value, Level& level)
{
    constexpr float kRound = 65536.5f; // to the nearest, without a choice for each sample
    level.now += level.step;
    to = signed_saturate_rshift((int32_t)(value * level.now + kRound) - (int32_t)kRound, 16, 0);
}

template<typename From, typename To>
inline __attribute__((always_inline)) SoundEq::Memory SoundEq::run(
  const From* from, To* to, const Coefs& coefs, const Memory* row, Level& voiceLevel)
{
    const Coefs c = coefs;
    Level level = voiceLevel;
    float x1 = row[0].last, x2 = row[0].before;
    float y1 = row[1].last, y2 = row[1].before;
    for (const From* end = from + AUDIO_BLOCK_SAMPLES; from < end; from += 2, to += 2)
    {
        const float a = from[0], b = from[1];
        y2 = c.b0 * a + c.b1 * x1 + c.b2 * x2 + c.a1 * y1 + c.a2 * y2;
        y1 = c.b0 * b + c.b1 * a + c.b2 * x1 + c.a1 * y2 + c.a2 * y1;
        x1 = b;
        x2 = a;
        store(to[0], y2, level);
        store(to[1], y1, level);
    }
    return { y1, y2 };
}

AUDIO_CORE_RAM bool SoundEq::isBandFlat(const SoundEqParams& params, int band)
{
    switch (band)
    {
        case kLowCut: return params.lowCut == 0;
        case kLow: return params.low == 0;
        case kMid: return params.mid == 0;
        case kHigh: return params.high == 0;
        default: return params.highCut == 0;
    }
}

// After Robert Bristow-Johnson's Audio EQ Cookbook. a1 and a2 have the opposite sign here.
AUDIO_CORE_RAM void SoundEq::design(const SoundEqParams& params, int band, Coefs& to)
{
    if (isBandFlat(params, band))
    {
        to = kFlat;
        return;
    }
    const int index = band == kLowCut    ? params.lowCut - 1
                      : band == kLow     ? kLowShelfAt
                      : band == kMid     ? kMidAt + params.midFreq
                      : band == kHigh    ? kHighShelfAt
                                         : kFrequencies - params.highCut;
    const Angle angle = kTables.angle[clampIndex(index, kFrequencies - 1)];
    const float cosine = angle.cosine;

    if (band == kLowCut || band == kHighCut)
    {
        const float alpha = angle.sine * kButterworth;
        const float scale = 1.0f / (1.0f + alpha);
        const float side = band == kLowCut ? 1.0f + cosine : 1.0f - cosine;
        to.b0 = to.b2 = 0.5f * side * scale;
        to.b1 = band == kLowCut ? -side * scale : side * scale;
        to.a1 = 2.0f * cosine * scale;
        to.a2 = (alpha - 1.0f) * scale;
        return;
    }
    if (band == kMid)
    {
        const float a = amplitude(params.mid);
        const float alpha = angle.sine * kMidWidth;
        const float scale = 1.0f / (1.0f + alpha / a);
        to.b0 = (1.0f + alpha * a) * scale;
        to.b1 = -2.0f * cosine * scale;
        to.b2 = (1.0f - alpha * a) * scale;
        to.a1 = -to.b1;
        to.a2 = (alpha / a - 1.0f) * scale;
        return;
    }

    // The two shelves are each other's mirror image.
    const float a = amplitude(band == kLow ? params.low : params.high);
    const float c = band == kLow ? cosine : -cosine;
    const float sign = band == kLow ? 1.0f : -1.0f;
    const float root = 2.0f * sqrtf(a) * angle.sine * kShelfWidth;
    const float plus = a + 1.0f, minus = a - 1.0f;
    const float scale = 1.0f / (plus + minus * c + root);
    to.b0 = a * (plus - minus * c + root) * scale;
    to.b1 = sign * 2.0f * a * (minus - plus * c) * scale;
    to.b2 = a * (plus - minus * c - root) * scale;
    to.a1 = sign * 2.0f * (minus + plus * c) * scale;
    to.a2 = -(plus + minus * c - root) * scale;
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

AUDIO_CORE_RAM void SoundEq::refresh()
{
    seenChanges = changes;
    const SoundEqParams params = wanted;
    const bool isJump = isWantedAtOnce;
    gainGoal = wantedGain;
    bandsFlat = 0;
    for (int band = 0; band < kBands; band++)
    {
        const uint8_t bit = 1 << band;
        const bool isFlat = isBandFlat(params, band);
        if (isFlat && !(bandsOn & bit))
        {
            continue;
        }
        design(params, band, goals[band]);
        if (isJump)
        {
            coefs[band] = goals[band];
        }
        else if (!(bandsOn & bit))
        {
            coefs[band] = kFlat;
        }
        bandsOn |= bit;
        bandsFlat |= isFlat ? bit : 0;
    }
    if (isJump)
    {
        gain = gainGoal;
    }
    blocksToGlide = !isJump ? kGlideBlocks + kSettleBlocks : bandsFlat != 0 ? kSettleBlocks : 0;
}

// A straight line between two stable filters goes through stable ones only.
AUDIO_CORE_RAM void SoundEq::glide()
{
    const bool isThere = blocksToGlide <= kSettleBlocks + 1;
    const float part = isThere ? 1.0f : 1.0f / (blocksToGlide - kSettleBlocks);
    for (int band = 0; band < kBands; band++)
    {
        if (!(bandsOn & (1 << band)))
        {
            continue;
        }
        if (isThere)
        {
            coefs[band] = goals[band];
            continue;
        }
        Coefs& now = coefs[band];
        const Coefs& goal = goals[band];
        now.b0 += (goal.b0 - now.b0) * part;
        now.b1 += (goal.b1 - now.b1) * part;
        now.b2 += (goal.b2 - now.b2) * part;
        now.a1 += (goal.a1 - now.a1) * part;
        now.a2 += (goal.a2 - now.a2) * part;
    }
    gain = isThere ? gainGoal : gain + (gainGoal - gain) * part;
    blocksToGlide--;
}

AUDIO_CORE_RAM bool SoundEq::isRinging() const
{
    if (!isActive)
    {
        return false;
    }
    for (const Memory& one : memory)
    {
        if (fabsf(one.last) > 0.5f || fabsf(one.before) > 0.5f)
        {
            return true;
        }
    }
    return false;
}

AUDIO_CORE_RAM void SoundEq::clear()
{
    for (Memory& one : memory)
    {
        one = {};
    }
}

AUDIO_CORE_RAM void SoundEq::process(int16_t* dst,
                                     const int16_t* src,
                                     int32_t gainFrom,
                                     int32_t gainTo)
{
    static const int16_t silence[AUDIO_BLOCK_SAMPLES] = {};
    src = src == nullptr ? silence : src;

    if (!isActive)
    {
        // The sound was heard as it is until now, so all of the row remembers the same.
        const float start = src[0];
        for (Memory& one : memory)
        {
            one = { start, start };
        }
        isActive = true;
    }
    if (changes != seenChanges)
    {
        refresh();
    }
    const float gainBefore = gain;
    bool isLastOfGlide = false;
    if (blocksToGlide != 0)
    {
        glide();
        isLastOfGlide = blocksToGlide == 0;
    }

    constexpr float kUnity = 1.0f / 65536.0f;
    Level level = { gainBefore * kUnity * gainFrom, 0.0f };
    level.step = (gain * kUnity * gainTo - level.now) * (1.0f / AUDIO_BLOCK_SAMPLES);

    int first = 0;
    while (first < kBands && !(bandsOn & (1 << first)))
    {
        first++;
    }
    int last = kBands - 1;
    while (last > first && !(bandsOn & (1 << last)))
    {
        last--;
    }

    // Of what comes in, and after each filter: the last two samples
    Memory end = { (float)src[AUDIO_BLOCK_SAMPLES - 1], (float)src[AUDIO_BLOCK_SAMPLES - 2] };
    float between[AUDIO_BLOCK_SAMPLES];
    for (int band = 0; band < kBands; band++)
    {
        const Memory input = end;
        if (bandsOn & (1 << band))
        {
            const Coefs& c = coefs[band];
            const Memory* row = &memory[band];
            if (first == last)
            {
                end = run(src, dst, c, row, level);
            }
            else if (band == first)
            {
                end = run(src, between, c, row, level);
            }
            else if (band == last)
            {
                end = run(between, dst, c, row, level);
            }
            else
            {
                end = run(between, between, c, row, level);
            }
        }
        memory[band] = input;
    }
    memory[kBands] = end;

    if (first == kBands) // only the gain
    {
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
        {
            store(dst[i], src[i], level);
        }
    }
    if (isLastOfGlide)
    {
        bandsOn &= ~bandsFlat;
        bandsFlat = 0;
    }

    isActive = bandsOn != 0 || blocksToGlide != 0 || gain != 1.0f;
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
