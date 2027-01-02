#include "tape.h"
#include "util_math.h"

#include <algorithm>
#include <cmath>

// On the Cortex-M4 a multiply and an add take less time than the combined instruction.
#pragma GCC optimize("fp-contract=off")

namespace
{
constexpr float kReversible = 0.9f;
constexpr float kInverseWidth = 1.0f / 0.6f;
constexpr float kRelease = 0.0015f;
constexpr float kDeepPole = 0.01063f, kLowPole = 0.03499f, kHighPole = 0.19246f; // 75, 250, 1500 Hz
constexpr float kReference = 0.903f; // field at full scale with 3 % of third harmonic 2 dB below

struct SpeedValues
{
    float headroom; // dB more field than at 15 ips
    float bias;
    float emphasis;
    float lowHz, lowR, bump; // of the playback head
    float topA, topB;        // -3 dB at 24, 18, 13 and 10.5 kHz
    float hiss;              // dB below full scale
};
constexpr SpeedValues kSpeeds[Tape::kSpeedsCount] = {
    { -1.0f, 0.01f, 0.524f, 68.9f, 1.400f, -0.202f, 1.135f, 0.197f, -74.0f }, // 30 ips
    { 0.0f, 0.02f, 1.297f, 37.0f, 1.370f, -0.081f, 1.092f, 0.224f, -66.0f },  // 15 ips
    { 1.5f, 0.06f, 1.997f, 20.2f, 1.605f, -0.030f, 1.009f, 0.279f, -58.0f },  // 7.5 ips
    { 4.0f, 0.05f, 2.919f, 58.5f, 1.384f, -0.124f, 0.924f, 0.341f, -54.0f },  // cassette
};

// What the tape takes from a tone 9 dB below full scale, in dB, for -14.6 to +17.4 dB of drive
constexpr float kLoss[] = { 0.905f, 0.901f, 0.903f, 0.928f, 1.018f, 1.282f, 1.96f, 3.461f, 6.108f };

inline float ratio(float dB)
{
    return powf(10.0f, dB * 0.05f);
}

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

struct Magnet
{
    float field, irreversible;

    inline float move(float h, float anhystereticShare, float irreversibleShare)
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
            // Real tape would stay magnetised when the sound stops. Let go within some
            // milliseconds, or the end of a sound would leave an offset behind.
            irreversible += kRelease * gap;
        }
        return anhystereticShare * target + irreversibleShare * irreversible;
    }
};
} // namespace

Tape::Machine Tape::goals[2];
volatile uint8_t Tape::current = 0;
volatile uint32_t Tape::version = 0;
volatile uint32_t Tape::restarts = 0;

Tape::Machine Tape::makeMachine(const Settings& settings)
{
    const SpeedValues& speed = kSpeeds[std::min<int>(settings.speed, kCassette)];
    const float knob = std::min<uint8_t>(settings.drive, 100);
    const float bump = std::min<uint8_t>(settings.bump, 100) * 0.02f;
    const float tone = clamp<int>(settings.tone, -50, 50) * 0.02f;
    const float mix = std::min<uint8_t>(settings.mix, 100) * 0.01f;
    const float output = ratio(clamp<int>(settings.output, -12, 12));

    // -12 dB to +10 dB, 0 at 50
    const float recorded = (knob < 50 ? 0.24f : 0.2f) * (knob - 50);
    // A modern tape, as BASF SM 900, takes 3 dB more before it bends and is quieter. The knobs for the
    // bias go the way of the sound, as on the P821 plugin: in the machine itself less bias makes a tape
    // brighter and lets it bend earlier, and more makes it darker and cleaner.
    const bool isModern = settings.type == k900;
    const float bias = -0.5f * clamp<int>(settings.hiBias, -10, 10);
    const float drive = recorded + speed.headroom - (isModern ? 3.0f : 0.0f) - 0.5f * bias;

    Machine m;
    m.isOn = settings.drive > 0;
    m.drive = kReference * ratio(drive) / 32768.0f;

    // Back to 1.5 dB below what went in, whatever the drive. That leaves room for the bump.
    const float place = clamp((drive + 14.6f) * 0.25f, 0.0f, 7.99f);
    const int below = (int)place;
    const float loss = kLoss[below] + (place - below) * (kLoss[below + 1] - kLoss[below]);
    m.level = ratio(loss - 1.5f) * output;
    if (!settings.isLinked)
    {
        m.level *= ratio(recorded);
    }

    m.emphasis = speed.emphasis;
    m.bias = speed.bias;
    // The plain sound goes through the same filters as the tape, so the two add up without holes.
    m.wet = mix;
    m.dry = (1.0f - mix) / ratio(loss - 1.5f);
    m.topA = 1.0f + mix * (speed.topA - 1.0f);
    // At 10 kHz about half a dB for each step
    m.topB = mix * (speed.topB + (bias < 0.0f ? 0.062f : 0.036f) * bias);

    // From level to like the machine, and from there on only more of the bump
    const float amount = std::min(bump, 1.0f);
    const float angle = 3.14159265f * speed.lowHz / AUDIO_SAMPLE_RATE_EXACT;
    m.lowG = angle * (1.0f + angle * angle * (1.0f / 3.0f)); // tan, for a small angle
    m.lowR = speed.lowR;
    m.bump = mix * (amount * speed.bump + (bump - amount) * 0.6f);
    m.lowCut = mix * amount;

    // A tilt around 1 kHz
    const float low = ratio(-4.0f * tone), high = ratio(6.0f * tone);
    const float corner = settings.tone == 0 ? 1.0f : sqrtf((1.0f - high * high) / (low * low - 1.0f));
    m.toneA = 1.0f - powf(2.7182818f, -6.2831853f * 900.0f * corner / AUDIO_SAMPLE_RATE_EXACT);
    m.toneHigh = high;
    m.toneLow = low - high;

    const auto share = [](float dB) { return dB == 0.0f ? 0.0f : ratio(dB) - 1.0f; };
    (settings.isPre ? m.preLow : m.postLow) = share(0.7f * clamp<int>(settings.low, -10, 10));
    (settings.isPre ? m.preHigh : m.postHigh) = share(0.7f * clamp<int>(settings.high, -10, 10));
    const float pushed = clamp((recorded + 12.0f) * (1.0f / 15.0f), 0.0f, 1.0f);
    m.postDeep = share(0.1f * clamp<int>(settings.loBias, -10, 10) * (1.0f + 3.0f * pushed) * mix);

    if (settings.hiss > 0)
    {
        // On a tape that is recorded louder there is less of it.
        const float dB = speed.hiss + (isModern ? -2.0f : 0.0f) + (std::min<uint8_t>(settings.hiss, 100) - 50) * 0.36f - recorded;
        m.hiss = 32768.0f * 1.38f * ratio(dB) * output * mix;
    }
    return m;
}

void Tape::set(const Settings& settings)
{
    const uint8_t next = current ^ 1;
    goals[next] = makeMachine(settings);
    // The audio interrupt may come at any time from here on.
    asm volatile("" ::: "memory");
    current = next;
    version = version + 1;
}

void Tape::rest()
{
    state = State();
    state.field = machine.bias;
    state.irreversible = anhysteretic(machine.bias);
}

// On the way to new settings
void Tape::glide()
{
    const Machine& goal = goals[current];
    const float driveBefore = machine.drive;
    if (--blocksToGlide == 0)
    {
        machine = goal;
    }
    else
    {
        constexpr float kPart = 0.06f;
        const auto approach = [](float& x, float to) { x += kPart * (to - x); };
        // 1 dB in a block at most, and together with it the level that belongs to it
        machine.drive = clamp(goal.drive, driveBefore * 0.89f, driveBefore * 1.122f);
        approach(machine.level, goal.level);
        approach(machine.emphasis, goal.emphasis);
        approach(machine.bias, goal.bias);
        approach(machine.wet, goal.wet);
        approach(machine.dry, goal.dry);
        approach(machine.topA, goal.topA);
        approach(machine.topB, goal.topB);
        approach(machine.lowG, goal.lowG);
        approach(machine.lowR, goal.lowR);
        approach(machine.bump, goal.bump);
        approach(machine.lowCut, goal.lowCut);
        approach(machine.toneA, goal.toneA);
        approach(machine.toneHigh, goal.toneHigh);
        approach(machine.toneLow, goal.toneLow);
        approach(machine.hiss, goal.hiss);
        approach(machine.preLow, goal.preLow);
        approach(machine.preHigh, goal.preHigh);
        approach(machine.postLow, goal.postLow);
        approach(machine.postHigh, goal.postHigh);
        approach(machine.postDeep, goal.postDeep);
    }
    // What is on its way already, in the units of the new drive
    const float scale = machine.drive / driveBefore;
    for (float* x : { &state.upA[0], &state.upA[1], &state.upA[2], &state.upB[1], &state.upB[2],
                       &state.downA[0], &state.downA[1], &state.downA[2], &state.downB[0],
                       &state.downB[1], &state.downB[2] })
    {
        *x *= scale;
    }
}

void Tape::addHiss(float* sound, float level)
{
    // Noise that gets louder towards the top
    uint32_t noise = seed;
    float before = hissBefore;
    const float scale = level * (1.0f / 2147483648.0f);
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        noise = noise * 1664525u + 1013904223u;
        const float now = (float)(int32_t)noise * scale;
        sound[i] += now - 0.5f * before;
        before = now;
    }
    seed = noise;
    hissBefore = before;
}

// Done in short passes: one loop with everything in it needs more registers than the processor has
// and spends its time moving numbers about.
AUDIO_CORE_RAM void Tape::process(int16_t* dst, const int32_t* src)
{
    constexpr float kA0 = 0.0798664f, kA1 = 0.5453536f, kB0 = 0.2838293f, kB1 = 0.8344119f;
    constexpr int kDouble = 2 * AUDIO_BLOCK_SAMPLES;

    const Machine& goal = goals[current];
    float startFade = 0.0f;
    if (seenRestarts != restarts)
    {
        seenRestarts = restarts;
        isActive = false;
        startFade = 1.0f;
    }
    if (isActive && seenVersion != version)
    {
        seenVersion = version;
        if (blocksToRing == 0)
        {
            // Nothing was heard since the last sound, so there is nothing to glide from.
            isActive = false;
            startFade = 1.0f;
        }
        else
        {
            // When it is switched off it fades out as it is.
            blocksToGlide = goal.isOn ? kGlideBlocks : 0;
        }
    }
    if (!isActive)
    {
        if (!goal.isOn)
        {
            for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
            {
                dst[i] = clamp<int32_t>(src[i], INT16_MIN, INT16_MAX);
            }
            return;
        }
        isActive = true;
        machine = goal;
        seenVersion = version;
        blocksToGlide = 0;
        blocksToRing = 0;
        fade = startFade;
        rest();
    }
    if (blocksToGlide > 0)
    {
        glide();
    }

    const Machine& m = machine;
    State& s = state;

    // At twice the sample rate. All mixers run one after another in the audio interrupt.
    typedef float __attribute__((may_alias)) Sample; // can hold whole numbers, too
    static Sample tape[kDouble];
    int32_t any = 0;

    const int32_t* const plainSound = src; // what is in the buffer does not stay there for long
    if (m.preLow != 0.0f || m.preHigh != 0.0f)
    {
        // Into the second half of the buffer: below, two samples are written for each that is read,
        // and they get here after it has been read.
        int32_t* const shaped = (int32_t*)(tape + AUDIO_BLOCK_SAMPLES);
        float low = s.preLow, high = s.preHigh;
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
        {
            const float x = (float)src[i];
            low += kLowPole * (x - low);
            high += kHighPole * (x - high);
            shaped[i] = (int32_t)(x + m.preLow * low + m.preHigh * (x - high));
        }
        s.preLow = low;
        s.preHigh = high;
        src = shaped;
    }

    // Record equaliser: the highs are recorded louder, so the tape gives way to them first.
    // Then two samples for each one, through a half-band filter made of two allpass chains.
    {
        const float drive = m.drive, gain = m.emphasis;
        const int32_t* in = src;
        float before = s.before;
        float x1 = s.upA[0], a1 = s.upA[1], a2 = s.upA[2], b1 = s.upB[1], b2 = s.upB[2];
        Sample* out = tape;
        const int32_t* const end = in + AUDIO_BLOCK_SAMPLES;
        do
        {
            const int32_t sample = *in++;
            any |= sample;
            const float now = (float)sample;
            const float x = (now + gain * (now - before)) * drive;
            before = now;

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
        } while (in < end);
        s.before = before;
        s.upA[0] = x1;
        s.upA[1] = a1;
        s.upA[2] = a2;
        s.upB[1] = b1;
        s.upB[2] = b2;
    }

    // The tape
    {
        Magnet magnet = { s.field, s.irreversible };
        const float bias = m.bias, dry = m.dry;
        const float reversible = m.wet * kReversible, remanent = m.wet * (1.0f - kReversible);
        const float rest = m.wet * anhysteretic(bias); // without a sound
        Sample* sample = tape;
        do
        {
            const float x = *sample;
            *sample = magnet.move(x + bias, reversible, remanent) - rest + dry * x;
        } while (++sample < tape + kDouble);
        s.field = magnet.field;
        s.irreversible = magnet.irreversible;
    }

    // Back to the sample rate and the level that went in, and the record equaliser taken out again
    {
        const float gain = m.emphasis, scale = 1.0f / (1.0f + m.emphasis);
        const float half = 0.5f * m.level / m.drive;
        float before = s.deemphasis;
        float a0 = s.downA[0], a1 = s.downA[1], a2 = s.downA[2];
        float b0 = s.downB[0], b1 = s.downB[1], b2 = s.downB[2];
        const Sample* in = tape;
        Sample* out = tape;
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
            before = (half * (a2 + b2) + gain * before) * scale;
            *out++ = before;
        } while (in < tape + kDouble);
        s.deemphasis = before;
        s.downA[0] = a0;
        s.downA[1] = a1;
        s.downA[2] = a2;
        s.downB[0] = b0;
        s.downB[1] = b1;
        s.downB[2] = b2;
    }

    if (m.hiss > 0.0f)
    {
        const bool isLast = blocksToRing < kHissFadeBlocks && !any;
        addHiss((float*)tape, isLast ? m.hiss * blocksToRing * (1.0f / kHissFadeBlocks) : m.hiss);
    }

    // Playback head: less at the very top, nothing at 0 Hz, the low bump, and then the tone
    {
        const float topA = m.topA, topB = m.topB;
        float t = s.top, dc = s.dc;
        Sample* sample = tape;
        do
        {
            const float last = t;
            t += topA * (*sample - t);
            const float x = t + topB * (last - t) - dc;
            dc += 0.0006f * x; // 4 Hz
            *sample = x;
        } while (++sample < tape + AUDIO_BLOCK_SAMPLES);
        s.top = t;
        s.dc = dc;
    }
    if (m.postLow != 0.0f || m.postHigh != 0.0f || m.postDeep != 0.0f)
    {
        float low = s.postLow, high = s.postHigh, deep = s.postDeep;
        const float lowShare = m.postLow, highShare = m.postHigh, deepShare = m.postDeep;
        Sample* sample = tape;
        do
        {
            const float x = *sample;
            low += kLowPole * (x - low);
            high += kHighPole * (x - high);
            deep += kDeepPole * (x - deep);
            *sample = x + lowShare * low + highShare * (x - high) + deepShare * deep;
        } while (++sample < tape + AUDIO_BLOCK_SAMPLES);
        s.postLow = low;
        s.postHigh = high;
        s.postDeep = deep;
    }
    {
        const float g = m.lowG, damping = m.lowR + g, scale = 1.0f / (1.0f + g * damping);
        const float bump = m.bump, cut = m.lowCut;
        const float toneA = m.toneA, toneHigh = m.toneHigh, toneLow = m.toneLow;
        float s1 = s.low1, s2 = s.low2, tone = s.tone;
        const Sample* in = tape;
        int16_t* out = dst;
        do
        {
            const float x = *in++;
            const float rise = g * ((x - damping * s1 - s2) * scale);
            const float band = rise + s1;
            const float step = g * band;
            const float low = step + s2;
            s1 = rise + band;
            s2 = step + low;
            const float y = x + bump * band - cut * low;
            tone += toneA * (y - tone);
            const float z = y * toneHigh + tone * toneLow;
            *out++ = clamp<int32_t>((int32_t)(z + (z >= 0.0f ? 0.5f : -0.5f)), INT16_MIN, INT16_MAX);
        } while (in < tape + AUDIO_BLOCK_SAMPLES);
        s.low1 = s1;
        s.low2 = s2;
        s.tone = tone;
    }

    if (fade < 1.0f || !goal.isOn)
    {
        // Switched on or off a moment ago
        const float to = clamp(goal.isOn ? fade + kFadeStep : fade - kFadeStep, 0.0f, 1.0f);
        const float step = (to - fade) * (1.0f / AUDIO_BLOCK_SAMPLES);
        float part = fade;
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
        {
            part += step;
            const float plain = clamp<int32_t>(plainSound[i], INT16_MIN, INT16_MAX);
            dst[i] = (int32_t)(plain + part * (dst[i] - plain));
        }
        fade = to;
        isActive = to > 0.0f || goal.isOn;
    }

    if (any)
    {
        blocksToRing = m.hiss > 0.0f ? kHissBlocks : kRingBlocks;
    }
    else if (blocksToRing > 0 && --blocksToRing == 0)
    {
        // Silence. The next sound finds the machine as it is set by then.
        machine = goal;
        blocksToGlide = 0;
        isActive = goal.isOn;
        rest();
    }
}
