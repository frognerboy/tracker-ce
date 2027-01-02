#include "studio_delay.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include "config.h"
#include "utility/dspinst.h"

namespace
{
constexpr float kRate = 44100.0f;
constexpr uint16_t kLowCutHertz[StudioDelay::kLowCuts] = { 0, 60, 120, 200, 350, 600 };
constexpr float kRightParts[StudioDelay::kRights] = { 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 4.0f / 3.0f, 1.5f, 2.0f, 3.0f };
constexpr float kFull = 32768.0f;
constexpr uint32_t kMask = StudioDelay::kLineLength - 1;

// Two samples at any address: the processor can do that, the compiler has to be told.
struct __attribute__((packed, may_alias)) Pair
{
    uint32_t both;
};

// Of a one-pole filter. Near enough to the exact one, and cheap.
inline float getPole(float hertz)
{
    const float w = hertz * (6.2831853f / kRate);
    return w / (1.0f + w);
}

inline int32_t toSample(float x) // towards zero, so that the repeats end
{
    const int32_t whole = (int32_t)x;
#ifdef __arm__
    int32_t sample;
    __asm("ssat %0, #16, %1" : "=r"(sample) : "r"(whole));
    return sample;
#else
    return whole > 32767 ? 32767 : whole < -32768 ? -32768 : whole;
#endif
}
} // namespace

float StudioDelay::getRight(int right) { return kRightParts[right >= 0 && right < StudioDelay::kRights ? right : 4]; }

void StudioDelay::setMemory(int16_t* memory)
{
    sides[0].line = memory;
    sides[1].line = memory + kLineLength;
    restart();
}

void StudioDelay::setFilter(float hertz)
{
    filter = hertz >= 20000.0f ? 1.0f : getPole(hertz);
}

void StudioDelay::set(const Settings& settings)
{
    Goal goal;
    goal.style = settings.style < kStyles ? settings.style : 0;
    const bool isTape = goal.style == kTape, isDigital = goal.style == kDigital;

    const int hertz = kLowCutHertz[settings.lowCut % kLowCuts];
    goal.lowCut = getPole(std::max(hertz, isTape ? 40 : 5)); // off: still without what is no sound

    if (!isDigital || settings.drive != 0)
    {
        // y = 1.5 x - 0.5 x^3 up to 1, and then back to what it was for a quiet sound
        const float gain = (isDigital ? 0.667f : 0.8f) * exp2f(settings.drive * 0.028f);
        goal.drive = gain / kFull;
        goal.undrive = kFull / (1.5f * gain);
        goal.makeUp = sqrtf(1.5f * gain);
    }

    // The tape is slow and uneven, with a little of it always there. The others have one smooth wave.
    const float wow = settings.wow * 0.01f;
    const float hertz1 = isTape ? 0.55f : 0.4f + 0.5f * wow, hertz2 = 6.3f;
    goal.wow = isTape ? 8.0f + 260.0f * wow * wow : 110.0f * wow * wow;
    goal.flutter = isTape ? 0.8f + 7.0f * wow : 0.0f;
    const float speeds[2] = { hertz1, hertz2 };
    for (int i = 0; i < 2; i++)
    {
        const float turn = speeds[i] * (6.2831853f * kRun / kRate);
        goal.turns[i][0] = sinf(turn);
        goal.turns[i][1] = cosf(turn);
    }

    goal.mid = 0.5f + settings.width * 0.005f;
    goal.side = 0.5f - settings.width * 0.005f;
    goal.right = getRight(settings.right);
    goal.ducking = settings.ducking * 0.01f;

    const int next = 1 - current;
    goals[next] = goal;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    current = next;
}

void StudioDelay::restart()
{
    for (Side& side : sides)
    {
        int16_t* const line = side.line;
        side = Side();
        side.line = line;
    }
    valid = quietSamples = 0;
    isQuiet = true;
    isFreezing = false;
    toFadeIn = 2;
    envelope = calm = 0.0f;
    frozen.now = 0.0f;
}

// 32 samples of a line, `from` to `to` samples back
AUDIO_CORE_RAM void StudioDelay::read(const int16_t* line, float from, float to, float* out) const
{
    const float most = std::max(from, to);
    if (most + kRun + 2 > valid)
    {
        for (int n = 0; n < kRun; n++)
        {
            out[n] = 0.0f;
        }
        return;
    }
    const int whole = (int)from + 1;
    // 1/65536 of a sample
    uint32_t at = (uint32_t)((whole - from) * 65536.0f);
    const int32_t stride = 65536 + (int32_t)((from - to) * (65536.0f / kRun));
    const uint32_t first = (place - whole) & kMask;

    alignas(4) uint32_t buffer[50]; // for up to three times as fast
    const int16_t* const aligned = line + (first & ~1u);
    at += (first & 1) << 16;
    const int pairs = std::min<int>(((at + stride * (kRun - 1)) >> 17) + 2, std::size(buffer) - 1);
    const int untilEnd = (kLineLength - (first & ~1u)) / 2;
    const uint32_t* source = (const uint32_t*)aligned;
    if (pairs <= untilEnd)
    {
        for (int i = 0; i < pairs; i++)
        {
            buffer[i] = source[i];
        }
    }
    else
    {
        for (int i = 0; i < pairs; i++)
        {
            buffer[i] = i < untilEnd ? source[i] : ((const uint32_t*)line)[i - untilEnd];
        }
    }

    const int16_t* const data = (const int16_t*)buffer;
    if (stride == 65536 && (at & 0xffff) == 0)
    {
        const int16_t* p = data + (at >> 16);
        for (int n = 0; n < kRun; n++)
        {
            out[n] = *p++;
        }
        return;
    }
    for (int n = 0; n < kRun; n++)
    {
        const uint32_t part = (at & 0xffff) >> 1;
        const uint32_t both = ((const Pair*)(data + (at >> 16)))->both;
        out[n] = multiply_16tx16t_add_16bx16b(both, pack_16b_16b(part, 32767 - part)) * (1.0f / 32767.0f);
        at += stride;
    }
}

// A run of one side into its line. isSteady: no gain is on its way, and `own` is what comes back.
template<bool isSteady, bool hasTone2, bool hasDrive>
AUDIO_CORE_RAM void StudioDelay::write(Side& side, const float* own, const float* other, const float* in, float tone)
{
    const Goal& goal = goals[current];
    const float lowCut = goal.lowCut, highCut = filter, drive = goal.drive, undrive = goal.undrive;
    float low = side.low, high = side.high, tone1 = side.tone, tone2 = side.tone2;
    const Ramp& input = inputs[&side - sides];
    float crossing = cross.now, back = feedback.now, hold = frozen.now, gain = input.now;
    Pair* to = (Pair*)(side.line + (place & kMask));
    Pair* const end = to + kRun / 2;
    uint32_t all = 0;

    const auto next = [&]() __attribute__((always_inline)) {
        float echo = *own++, x = *in++;
        if constexpr (!isSteady)
        {
            echo += (*other++ - echo) * crossing;
            crossing += cross.step;
            x *= gain;
            gain += input.step;
        }
        x += echo * back;
        high += (x - high) * highCut;
        low += (high - low) * lowCut;
        x = high - low;
        if constexpr (hasTone2 || hasDrive)
        {
            tone1 += (x - tone1) * tone;
            x = tone1;
        }
        else
        {
            tone1 = x; // another style goes on from here
        }
        if constexpr (hasTone2)
        {
            tone2 += (x - tone2) * tone;
            x = tone2;
        }
        else
        {
            tone2 = x;
        }
        if constexpr (hasDrive)
        {
            float y = x * drive;
            y = y > 1.0f ? 1.0f : y < -1.0f ? -1.0f : y;
            x = y * (1.5f - 0.5f * y * y) * undrive;
        }
        if constexpr (!isSteady)
        {
            back += feedback.step;
            x += (echo - x) * hold;
            hold += frozen.step;
        }
        return toSample(x);
    };
    do
    {
        const uint32_t first = next();
        const uint32_t both = pack_16b_16b(next(), first);
        all |= both;
        to++->both = both;
    } while (to < end);
    written |= all;
    side.low = low;
    side.high = high;
    side.tone = tone1;
    side.tone2 = tone2;
}

AUDIO_CORE_RAM bool StudioDelay::process(const int16_t* in, int16_t* left, int16_t* right, const Loop& loop)
{
    const Goal& goal = goals[current];
    const bool isHeld = isFreezing;

    int32_t loudest = 0;
    float input[AUDIO_BLOCK_SAMPLES];
    for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n++)
    {
        const int32_t x = in[n];
        loudest |= x ^ (x >> 31);
        input[n] = x;
    }
    if (isQuiet && loudest == 0)
    {
        return false;
    }
    if (isQuiet)
    {
        isQuiet = false;
        valid = std::min(valid, quietSamples); // only that much is known to be empty
    }

    // Where the sides are going to. The time stays while it is frozen.
    float places[2];
    const float time = loop.time;
    places[0] = std::min<float>(std::max<float>(time, kLeast), kLineLength - 1024);
    places[1] = std::min<float>(std::max<float>(time * goal.right, kLeast), kLineLength - 1024);
    const bool isStarting = toFadeIn != 0;
    for (int i = 0; i < 2; i++)
    {
        if (isHeld)
        {
            places[i] = (float)(int)(sides[i].delay + 0.5f);
        }
        else if (valid == 0)
        {
            sides[i].delay = places[i];
        }
    }

    // The gains go to their new values over the block. What goes in may have been sounding for long.
    const float open = toFadeIn == 2 ? 0.0f : 1.0f;
    if (isStarting)
    {
        if (toFadeIn == 2)
        {
            inputs[0].now = inputs[1].now = 0.0f;
            cross.now = loop.isPingpong ? 1.0f : 0.0f;
            feedback.now = loop.feedback;
            mid.now = goal.mid;
            side.now = goal.side;
            output.now = goal.makeUp;
        }
        toFadeIn--;
    }
    inputs[0].begin(isHeld ? 0.0f : open);
    inputs[1].begin(isHeld || loop.isPingpong ? 0.0f : open);
    cross.begin(loop.isPingpong ? 1.0f : 0.0f);
    feedback.begin(loop.feedback);
    // Once it stands still, what comes back goes in again as it is.
    const auto isAtRest = [&](int i) { return sides[i].wow == 0.0f && sides[i].delay == places[i]; };
    frozen.begin(isHeld && calm >= 1.0f && isAtRest(0) && isAtRest(1) ? 1.0f : 0.0f);
    mid.begin(goal.mid);
    side.begin(goal.side);
    calm = isHeld ? std::min(calm + 1.0f / 16.0f, 1.0f) : std::max(calm - 1.0f / 64.0f, 0.0f);

    {
        float peak = 0.0f; // `loudest` has all bits below the highest one of the block: up to 6 dB more
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n += 2)
        {
            peak = std::max(peak, fabsf(input[n]));
        }
        envelope += (peak - envelope) * (peak > envelope ? 0.4f : 0.012f);
        output.begin(goal.makeUp * (1.0f - goal.ducking * std::min(envelope * (1.0f / 6000.0f), 1.0f)));
    }

    // The further the buckets are spread, the lower their clock and so the treble.
    float tones[2] = { 1.0f, 1.0f };
    for (int i = 0; i < 2; i++)
    {
        if (goal.style == kTape)
        {
            tones[i] = getPole(7000.0f);
        }
        else if (goal.style == kBucketBrigade)
        {
            tones[i] = getPole(std::min(std::max(4.4e7f / places[i], 1800.0f), 9000.0f));
        }
    }

    const bool isGliding = goal.style != kDigital;
    static constexpr float silence[kRun] = {};
    const bool isCrossed = cross.now == 1.0f;
    const auto isStill = [](const Ramp& ramp) { return ramp.step == 0.0f; };
    const bool isSteady = isStill(cross) && (isCrossed || cross.now == 0.0f) && isStill(feedback) && isStill(frozen) &&
                          frozen.now == 0.0f && isStill(inputs[0]) && isStill(inputs[1]) && inputs[0].now == 1.0f &&
                          (inputs[1].now == 1.0f || inputs[1].now == 0.0f);
    written = 0;
    for (int start = 0; start < AUDIO_BLOCK_SAMPLES; start += kRun)
    {
        for (int i = 0; i < 2; i++)
        {
            float* const wave = waves[i];
            const float s = wave[0], c = wave[1];
            wave[0] = s * goal.turns[i][1] + c * goal.turns[i][0];
            wave[1] = c * goal.turns[i][1] - s * goal.turns[i][0];
            const float fix = 1.5f - 0.5f * (wave[0] * wave[0] + wave[1] * wave[1]);
            wave[0] *= fix;
            wave[1] *= fix;
        }
        const float wow = goal.wow * (1.0f - calm), flutter = goal.flutter * (1.0f - calm);
        float echoes[2][kRun];
        for (int i = 0; i < 2; i++)
        {
            Side& s = sides[i];
            // One tape, but two chips
            const float wave = goal.style == kTape || i == 0 ? waves[0][0] : waves[0][1];
            const float wowBefore = s.wow;
            // Another depth, too, comes slowly enough for the head not to run backwards.
            s.wow = std::min(std::max(wow * (1.0f + wave) + flutter * (1.0f + waves[1][0]), s.wow - 0.25f * kRun),
                             s.wow + 0.25f * kRun);
            const float before = s.delay;
            if ((isGliding || isHeld) && s.delay != places[i])
            {
                // At most this much faster or slower, as with the motor of a tape
                const float rest = places[i] - s.delay;
                s.delay = fabsf(rest) < 0.05f ? places[i]
                                              : s.delay + std::min(std::max(rest * 0.02f, -0.7f * kRun), 0.7f * kRun) +
                                                  (rest > 0.0f ? 0.02f : -0.02f);
            }
            read(s.line, before + wowBefore, s.delay + s.wow, echoes[i]);
            if (!isGliding && !isHeld && s.delay != places[i])
            {
                // At once, but without a click: from one place to the other over this block
                float next[kRun];
                read(s.line, places[i] + wowBefore, places[i] + s.wow, next);
                float part = (float)start / AUDIO_BLOCK_SAMPLES;
                for (int n = 0; n < kRun; n++)
                {
                    part += 1.0f / AUDIO_BLOCK_SAMPLES;
                    echoes[i][n] += (next[n] - echoes[i][n]) * part;
                }
                if (start + kRun == AUDIO_BLOCK_SAMPLES)
                {
                    s.delay = places[i];
                }
            }
        }
        for (int i = 0; i < 2; i++)
        {
            const float* const own = echoes[isSteady && isCrossed ? 1 - i : i];
            const float* const in = isSteady && inputs[i].now == 0.0f ? silence : input + start;
            const auto go = [&]<bool isTone2, bool isDrive>() __attribute__((always_inline)) {
                isSteady ? write<true, isTone2, isDrive>(sides[i], own, nullptr, in, tones[i])
                         : write<false, isTone2, isDrive>(sides[i], own, echoes[1 - i], in, tones[i]);
            };
            if (goal.style == kBucketBrigade)
            {
                go.template operator()<true, true>();
            }
            else if (goal.drive != 0.0f)
            {
                go.template operator()<false, true>(); // in the digital one the tone is open
            }
            else
            {
                go.template operator()<false, false>();
            }
        }

        float level = output.now, m = mid.now, d = side.now;
        const float levelStep = output.step;
        for (int n = 0; n < kRun; n++)
        {
            const float a = echoes[0][n] * level, b = echoes[1][n] * level;
            left[start + n] = toSample(a * m + b * d);
            right[start + n] = toSample(b * m + a * d);
            level += levelStep;
            m += mid.step;
            d += side.step;
        }
        for (Ramp* ramp : { &inputs[0], &inputs[1], &cross, &feedback, &frozen, &mid, &side, &output })
        {
            ramp->now += ramp->step * kRun;
        }
        place += kRun;
        valid = std::min<uint32_t>(valid + kRun, kLineLength);
    }

    for (Ramp* ramp : { &inputs[0], &inputs[1], &cross, &feedback, &frozen, &mid, &side, &output })
    {
        ramp->now = ramp->end; // without the error of the sums
    }

    quietSamples = written == 0 ? std::min<uint32_t>(quietSamples + AUDIO_BLOCK_SAMPLES, kLineLength) : 0;
    const float longest = std::max(sides[0].delay + sides[0].wow, sides[1].delay + sides[1].wow) + 1024.0f;
    if (quietSamples > longest && loudest == 0)
    {
        for (Side& s : sides)
        {
            s.low = s.high = s.tone = s.tone2 = 0.0f;
        }
        isQuiet = true;
    }
    return true;
}
