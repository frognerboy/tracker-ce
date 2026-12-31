#ifndef LIBS_AUDIO_EQ_ROW_H_
#define LIBS_AUDIO_EQ_ROW_H_

#include "AudioStream.h"
#include <cmath>
#include <stdint.h>

// Filters in a row, for the equalisers of the sounds and of the master. They share what they
// remember: the output of one is the input of the next. A flat one is left out and costs nothing,
// and going from one setting to another makes no click, as the memory holds what was heard and not
// something of the filter.
//
// A file that includes this should have #pragma GCC optimize("fp-contract=off"): a multiplication
// and an addition take 2 cycles on the Cortex-M4, both in one instruction take 3.
#define EQ_INLINE inline __attribute__((always_inline))

namespace eq
{
struct Coefs
{
    float b0, b1, b2, a1, a2;
};

// Lets all through as it is. A difference with what was heard before fades within 1 ms.
inline constexpr Coefs kFlat = { 1.0f, -0.97f, 0.0f, 0.97f, 0.0f };

// After Robert Bristow-Johnson's Audio EQ Cookbook. a1 and a2 have the opposite sign here. width is
// 1 / 2Q, amplitude the square root of the gain, cosine and sine those of the frequency.
EQ_INLINE void designCut(Coefs& to, bool isLowCut, float cosine, float sine, float width)
{
    const float alpha = sine * width;
    const float scale = 1.0f / (1.0f + alpha);
    const float side = isLowCut ? 1.0f + cosine : 1.0f - cosine;
    to.b0 = to.b2 = 0.5f * side * scale;
    to.b1 = isLowCut ? -side * scale : side * scale;
    to.a1 = 2.0f * cosine * scale;
    to.a2 = (alpha - 1.0f) * scale;
}

EQ_INLINE void designBell(Coefs& to, float cosine, float sine, float width, float amplitude)
{
    const float alpha = sine * width;
    const float scale = 1.0f / (1.0f + alpha / amplitude);
    to.b0 = (1.0f + alpha * amplitude) * scale;
    to.b1 = -2.0f * cosine * scale;
    to.b2 = (1.0f - alpha * amplitude) * scale;
    to.a1 = -to.b1;
    to.a2 = (alpha / amplitude - 1.0f) * scale;
}

// The two shelves are each other's mirror image.
EQ_INLINE void designShelf(
  Coefs& to, bool isLow, float cosine, float sine, float width, float amplitude)
{
    const float a = amplitude;
    const float c = isLow ? cosine : -cosine;
    const float sign = isLow ? 1.0f : -1.0f;
    const float root = 2.0f * sqrtf(a) * sine * width;
    const float plus = a + 1.0f, minus = a - 1.0f;
    const float scale = 1.0f / (plus + minus * c + root);
    to.b0 = a * (plus - minus * c + root) * scale;
    to.b1 = sign * 2.0f * a * (minus - plus * c) * scale;
    to.b2 = a * (plus - minus * c - root) * scale;
    to.a1 = sign * 2.0f * (minus + plus * c) * scale;
    to.a2 = -(plus + minus * c - root) * scale;
}

// For what is stored without any gain
struct NoLevel
{
};
EQ_INLINE void store(float& to, float value, NoLevel&)
{
    to = value;
}

template<int kBands>
class Row
{
  public:
    static constexpr int kGlideBlocks = 8;
    static constexpr int kSettleBlocks = 2; // after gliding, for kFlat to forget

    // The sound was heard as it is until now, so all of the row remembers the same.
    void begin(float sample)
    {
        for (Memory& one : memory)
        {
            one = { sample, sample };
        }
    }
    void clear() { begin(0.0f); }

    bool isRinging() const
    {
        for (const Memory& one : memory)
        {
            if (fabsf(one.last) > 0.5f || fabsf(one.before) > 0.5f)
            {
                return true;
            }
        }
        return false;
    }

    // New goals for all bands. design(band, coefs) returns false for a flat one, and for a band that
    // is on it can be asked again. Not at once: they glide within 25 ms.
    template<typename Design>
    void setGoals(bool isAtOnce, Design design)
    {
        bandsFlat = 0;
        for (int band = 0; band < kBands; band++)
        {
            const uint8_t bit = 1 << band;
            const bool isFlat = !design(band, goals[band]);
            if (isFlat)
            {
                if (!(bandsOn & bit))
                {
                    continue;
                }
                goals[band] = kFlat;
            }
            if (isAtOnce)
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
        blocksToGlide =
          !isAtOnce ? kGlideBlocks + kSettleBlocks : bandsFlat != 0 ? kSettleBlocks : 0;
    }

    // How much of the way is done in this block; 1 = there. A straight line between two stable
    // filters goes through stable ones only.
    float glide()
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
        blocksToGlide--;
        isLastOfGlide = blocksToGlide == 0;
        return part;
    }
    // Left and right become middle and side, or the other way round, in what they remember.
    static void swapMidSide(Row& a, Row& b, bool isToMidSide)
    {
        const float scale = isToMidSide ? 0.5f : 1.0f;
        for (int i = 0; i <= kBands; i++)
        {
            const Memory one = a.memory[i], other = b.memory[i];
            a.memory[i] = { (one.last + other.last) * scale, (one.before + other.before) * scale };
            b.memory[i] = { (one.last - other.last) * scale, (one.before - other.before) * scale };
        }
    }

    bool isGliding() const { return blocksToGlide != 0; }
    bool hasBands() const { return bandsOn != 0; }

    // The first filter reads the samples itself, and the last one stores them with their level:
    // going through the block once more for each of these would take as long as half a filter.
    template<typename From, typename To, typename Level>
    EQ_INLINE void process(To* dst, const From* src, float* between, Level level)
    {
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
        for (int band = 0; band < kBands; band++)
        {
            const Memory input = end;
            if (bandsOn & (1 << band))
            {
                const Coefs& c = coefs[band];
                const Memory* row = &memory[band];
                NoLevel none;
                if (first == last)
                {
                    end = run(src, dst, c, row, level);
                }
                else if (band == first)
                {
                    end = run(src, between, c, row, none);
                }
                else if (band == last)
                {
                    end = run(between, dst, c, row, level);
                }
                else
                {
                    end = run(between, between, c, row, none);
                }
            }
            memory[band] = input;
        }
        memory[kBands] = end;

        if (first == kBands) // only the level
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
            isLastOfGlide = false;
        }
    }

  private:
    struct Memory
    {
        float last, before;
    };

    template<typename From, typename To, typename Level>
    static EQ_INLINE Memory
    run(const From* from, To* to, const Coefs& coefs, const Memory* row, Level level)
    {
        const Coefs c = coefs;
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

    Memory memory[kBands + 1] = {};
    Coefs coefs[kBands];
    Coefs goals[kBands];
    uint8_t bandsOn = 0;   // bits
    uint8_t bandsFlat = 0; // on their way to flat
    uint8_t blocksToGlide = 0;
    bool isLastOfGlide = false;
};
} // namespace eq

#endif /* LIBS_AUDIO_EQ_ROW_H_ */
