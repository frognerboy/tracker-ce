#include "tape.h"
#include "AudioStream.h"
#include "util_math.h"

// On the Cortex-M4 a multiply and an add take less time than the combined instruction.
#pragma GCC optimize("fp-contract=off")

namespace
{
struct Machine
{
    float drive; // full scale to field, includes 1 / 32768
    // Back to 1.5 dB below what went in, which leaves room for the bump. Includes 32768
    float makeup;
    float emphasisA, emphasisGain, deemphasisScale;
    float top;
    float bumpG, bumpD, bumpGain;
};

// 30 ips, open; 15 ips, rounder; 15 ips, pushed
const Machine kMachines[] = {
    { 1.6785e-05f, 60623.2f, 0.5233f, 0.38136f, 0.72393f, 0.97538f, 0.0056991f, 0.99374f, 0.198f },
    { 3.0518e-05f, 32698.7f, 0.40125f, 0.65862f, 0.60291f, 0.94213f, 0.0039893f, 0.99562f, 0.308f },
    { 5.7983e-05f, 17270.2f, 0.34782f, 0.91306f, 0.52272f, 0.88201f, 0.0037044f, 0.99593f, 0.374f },
};

constexpr float kReversible = 0.8f;
constexpr float kInverseWidth = 1.0f / 0.3f;
constexpr float kRelease = 0.0015f;

inline float anhysteretic(float h)
{
    // Close to tanh(h), level from 3 on
    if (h > 3.0f)
    {
        return 1.0f;
    }
    if (h < -3.0f)
    {
        return -1.0f;
    }
    const float h2 = h * h;
    return h * (27.0f + h2) / (27.0f + 9.0f * h2);
}

inline float magnetise(float h, float& field, float& irreversible)
{
    const float target = anhysteretic(h);
    const float gap = target - irreversible;
    const float dh = h - field;
    field = h;
    // The irreversible part follows only while the field pulls it towards the curve.
    if (gap * dh > 0.0f)
    {
        const float z = (dh > 0.0f ? dh : -dh) * kInverseWidth;
        irreversible += z < 2.0f ? gap * z * (1.0f - 0.25f * z) : gap;
    }
    else
    {
        // Real tape would stay magnetised when the sound stops. Let go within some milliseconds,
        // or the end of a sound would leave an offset behind.
        irreversible += kRelease * gap;
    }
    return kReversible * target + (1.0f - kReversible) * irreversible;
}
} // namespace

// Done in short passes: one loop with everything in it needs more registers than the processor has
// and spends its time moving numbers about.
AUDIO_CORE_RAM void Tape::process(int16_t* dst, const int32_t* src, SaturationType type)
{
    constexpr float kA0 = 0.0798664f, kA1 = 0.5453536f, kB0 = 0.2838293f, kB1 = 0.8344119f;
    constexpr int kDouble = 2 * AUDIO_BLOCK_SAMPLES;
    const Machine& m = kMachines[type - SaturationType::kTapeLight];

    // At twice the sample rate. All mixers run one after another in the audio interrupt.
    static float tape[kDouble];
    int32_t any = 0;

    // Record equaliser: the highs are recorded louder, so the tape gives way to them first.
    // Then two samples for each one, through a half-band filter made of two allpass chains.
    {
        const float drive = m.drive, coefficient = m.emphasisA, gain = m.emphasisGain;
        float slow = emphasis;
        float x1 = upA[0], a1 = upA[1], a2 = upA[2], b1 = upB[1], b2 = upB[2];
        float* out = tape;
        const int32_t* const end = src + AUDIO_BLOCK_SAMPLES;
        do
        {
            const int32_t sample = *src++;
            any |= sample;
            const float in = (float)sample * drive;
            const float above = in - slow;
            slow += coefficient * above;
            const float x = in + gain * above;

            const float a = kA0 * (x - a1) + x1;
            const float b = kB0 * (x - b1) + x1;
            a2 = kA1 * (a - a2) + a1;
            b2 = kB1 * (b - b2) + b1;
            x1 = x;
            a1 = a;
            b1 = b;
            out[0] = a2;
            out[1] = b2;
            out += 2;
        } while (src < end);
        emphasis = slow;
        upA[0] = x1;
        upA[1] = a1;
        upA[2] = a2;
        upB[1] = b1;
        upB[2] = b2;
    }

    // The tape
    {
        float h1 = field, irr = irreversible;
        float* sample = tape;
        do
        {
            *sample = magnetise(*sample, h1, irr);
        } while (++sample < tape + kDouble);
        field = h1;
        irreversible = irr;
    }

    // Back to the sample rate, and the emphasis taken out again
    {
        const float coefficient = m.emphasisA, gain = m.emphasisGain, scale = m.deemphasisScale;
        float slow = deemphasis;
        float a0 = downA[0], a1 = downA[1], a2 = downA[2];
        float b0 = downB[0], b1 = downB[1], b2 = downB[2];
        const float* in = tape;
        float* out = tape;
        do
        {
            const float first = in[0], second = in[1];
            in += 2;
            const float b = kB0 * (first - b1) + b0;
            const float a = kA0 * (second - a1) + a0;
            b2 = kB1 * (b - b2) + b1;
            a2 = kA1 * (a - a2) + a1;
            b0 = first;
            b1 = b;
            a0 = second;
            a1 = a;
            const float y = (0.5f * (a2 + b2) + gain * slow) * scale;
            slow += coefficient * (y - slow);
            *out++ = y;
        } while (in < tape + kDouble);
        deemphasis = slow;
        downA[0] = a0;
        downA[1] = a1;
        downA[2] = a2;
        downB[0] = b0;
        downB[1] = b1;
        downB[2] = b2;
    }

    // Playback head: a little less at the very top, and the low bump
    {
        const float g = m.bumpG, damping = 1.1f + m.bumpG, scale = m.bumpD, bump = m.bumpGain;
        const float topCoefficient = m.top, makeup = m.makeup;
        float t = top, s1 = bump1, s2 = bump2;
        const float* in = tape;
        do
        {
            t += topCoefficient * (*in++ - t);
            const float high = (t - damping * s1 - s2) * scale;
            const float rise = g * high;
            const float band = rise + s1;
            const float step = g * band;
            s1 = rise + band;
            s2 += step + step;
            const float out = (t + bump * band) * makeup;
            *dst++ =
              clamp<int32_t>((int32_t)(out + (out >= 0.0f ? 0.5f : -0.5f)), INT16_MIN, INT16_MAX);
        } while (in < tape + AUDIO_BLOCK_SAMPLES);
        top = t;
        bump1 = s1;
        bump2 = s2;
    }

    if (any)
    {
        blocksToRing = kRingBlocks;
    }
    else if (blocksToRing > 0 && --blocksToRing == 0)
    {
        reset();
    }
}
