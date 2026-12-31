#include "tape.h"
#include "AudioStream.h"
#include "util_math.h"

#include <cmath>

// On the Cortex-M4 a multiply and an add take less time than the combined instruction.
#pragma GCC optimize("fp-contract=off")

namespace
{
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

const Tape::Machine Tape::kMachines[4] = {
    { 7.62939e-06f, 161646.0f, 0.574655f, 0.255207f, 0.796681f, 0.986078f, 0.0056991f, 0.993738f, 0.055f },
    { 1.67847e-05f, 60674.0f, 0.523303f, 0.381358f, 0.723926f, 0.975384f, 0.0056991f, 0.993738f, 0.198f },
    { 3.05176e-05f, 32669.6f, 0.401251f, 0.658624f, 0.60291f, 0.942128f, 0.00398935f, 0.995615f, 0.308f },
    { 5.79834e-05f, 17251.7f, 0.347815f, 0.913058f, 0.522723f, 0.882008f, 0.00370439f, 0.995928f, 0.374f },
};

void Tape::moveTo(uint8_t newAmount)
{
    const float position = newAmount * 3.0f / kMaxAmount;
    const int lower = position < 2.0f ? (int)position : 2;
    const float blend = position - lower;
    const Machine& a = kMachines[lower];
    const Machine& b = kMachines[lower + 1];
    const auto mix = [blend](float x, float y) { return x + (y - x) * blend; };
    // Levels in equal ratios
    const auto scale = [blend](float x, float y) { return x * powf(y / x, blend); };

    const Machine before = machine;
    machine.drive = scale(a.drive, b.drive);
    machine.makeup = scale(a.makeup, b.makeup);
    machine.emphasisA = mix(a.emphasisA, b.emphasisA);
    machine.emphasisGain = mix(a.emphasisGain, b.emphasisGain);
    machine.deemphasisScale = 1.0f / (1.0f + machine.emphasisGain);
    machine.top = mix(a.top, b.top);
    machine.bumpG = mix(a.bumpG, b.bumpG);
    machine.bumpD = 1.0f / (1.0f + machine.bumpG * (1.1f + machine.bumpG));
    machine.bumpGain = mix(a.bumpGain, b.bumpGain);

    if (amount == 0)
    {
        state = State(); // just switched on
    }
    else
    {
        // What is on the tape already keeps its level.
        state.field *= machine.drive / before.drive;
        state.irreversible *= before.makeup / machine.makeup;
    }
    amount = newAmount;
}

// Done in short passes: one loop with everything in it needs more registers than the processor has
// and spends its time moving numbers about.
AUDIO_CORE_RAM void Tape::process(int16_t* dst, const int32_t* src)
{
    constexpr float kA0 = 0.0798664f, kA1 = 0.5453536f, kB0 = 0.2838293f, kB1 = 0.8344119f;
    constexpr int kDouble = 2 * AUDIO_BLOCK_SAMPLES;
    if (amount != target)
    {
        // Two steps in a block at most
        const int distance = target - amount;
        moveTo(amount + clamp(distance, -2, 2));
    }
    if (amount == 0)
    {
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
        {
            dst[i] = clamp<int32_t>(src[i], INT16_MIN, INT16_MAX);
        }
        return;
    }
    const Machine& m = machine;
    State& s = state;

    // At twice the sample rate. All mixers run one after another in the audio interrupt.
    static float tape[kDouble];
    int32_t any = 0;

    // Record equaliser: the highs are recorded louder, so the tape gives way to them first.
    // Then two samples for each one, through a half-band filter made of two allpass chains.
    {
        const float drive = m.drive, coefficient = m.emphasisA, gain = m.emphasisGain;
        float slow = s.emphasis;
        float x1 = s.upA[0], a1 = s.upA[1], a2 = s.upA[2], b1 = s.upB[1], b2 = s.upB[2];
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
        s.emphasis = slow;
        s.upA[0] = x1;
        s.upA[1] = a1;
        s.upA[2] = a2;
        s.upB[1] = b1;
        s.upB[2] = b2;
    }

    // The tape
    {
        float h1 = s.field, irr = s.irreversible;
        float* sample = tape;
        do
        {
            *sample = magnetise(*sample, h1, irr);
        } while (++sample < tape + kDouble);
        s.field = h1;
        s.irreversible = irr;
    }

    // Back to the sample rate, and the s.emphasis taken out again
    {
        const float coefficient = m.emphasisA, gain = m.emphasisGain, scale = m.deemphasisScale;
        float slow = s.deemphasis;
        float a0 = s.downA[0], a1 = s.downA[1], a2 = s.downA[2];
        float b0 = s.downB[0], b1 = s.downB[1], b2 = s.downB[2];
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
        s.deemphasis = slow;
        s.downA[0] = a0;
        s.downA[1] = a1;
        s.downA[2] = a2;
        s.downB[0] = b0;
        s.downB[1] = b1;
        s.downB[2] = b2;
    }

    // Playback head: a little less at the very top, and the low bump
    {
        const float g = m.bumpG, damping = 1.1f + m.bumpG, scale = m.bumpD, bump = m.bumpGain;
        const float topCoefficient = m.top, makeup = m.makeup;
        float t = s.top, s1 = s.bump1, s2 = s.bump2;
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
        s.top = t;
        s.bump1 = s1;
        s.bump2 = s2;
    }

    if (any)
    {
        s.blocksToRing = kRingBlocks;
    }
    else if (s.blocksToRing > 0 && --s.blocksToRing == 0)
    {
        s = State();
    }
}
