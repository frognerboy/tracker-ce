#include "studio_reverb.h"
#include "util_math.h"
#include "utility/dspinst.h"
#include <cmath>
#include <cstring>

namespace
{
constexpr float kRate = AUDIO_SAMPLE_RATE_EXACT;

// At the middle of Size. All of them are even, so that two samples at a time fit, and twice a prime.
constexpr uint16_t kPassLengths[2][4] = { { 226, 314, 382, 454 }, { 218, 302, 394, 478 } };
struct Room
{
    uint16_t lines[StudioReverb::kLines], passes[StudioReverb::kLines];
    float seconds, longest; // of Decay at 0 and 100 %
    float mod;              // samples at the full depth
    float tank;             // gain of the allpasses in the loop
    float early;            // of the sound ahead of the network
    float out;
};
constexpr Room kRooms[] = {
    { { 1486, 1826, 2174, 2602 }, { 562, 694, 838, 982 }, 0.3f, 12.0f, 14.0f, 0.60f, 0.9f, 0.72f },    // plate
    { { 3254, 3826, 4402, 4958 }, { 898, 1154, 1318, 1562 }, 0.6f, 40.0f, 30.0f, 0.55f, 0.25f, 0.82f }, // hall
    { { 1906, 2302, 2734, 3118 }, { 614, 778, 934, 1094 }, 0.3f, 15.0f, 10.0f, 0.60f, 0.6f, 0.84f },   // chamber
    { { 1000, 1000, 1000, 1000 }, { 626, 722, 842, 934 }, 0.06f, 0.42f, 0.0f, 0.55f, 0.0f, 0.70f },     // gated
};
constexpr uint16_t kLowCutHertz[StudioReverb::kLowCuts] = { 0, 60, 120, 200, 350, 600 };
constexpr uint16_t kHighCutHertz[StudioReverb::kHighCuts] = { 0, 12000, 8000, 6000, 4000, 2500 };
constexpr float kBassEnd = 400.0f; // Hz

int32_t toFixed(float gain) { return (int32_t)lroundf(gain * 65536.0f); } // for (a * gain) >> 16
int32_t getPole(float hertz, float rate)
{
    return hertz <= 0.0f ? 0 : (int32_t)(32767.0f * (1.0f - expf(-6.2831853f * hertz / rate)));
}

// Two samples at any address: the processor can do that, the compiler has to be told.
struct __attribute__((packed, may_alias)) Pair
{
    uint32_t both;
};
inline uint32_t load(const int16_t* from) { return ((const Pair*)from)->both; }
inline void store(int16_t* to, uint32_t both) { ((Pair*)to)->both = both; }

// One-pole: state has 12 more bits than a sample
inline int32_t follow(int32_t& state, int32_t to, int32_t pole)
{
    state += signed_multiply_32x16b(to - state, pole) * 2;
    return state;
}
inline int32_t toNearest(int32_t x, int bits) { return (x + (1 << (bits - 1))) >> bits; }

// What is left of two samples when up to 3 counts as nothing: what goes round for ever by rounding is less.
inline uint32_t getSound(uint32_t both) { return signed_add_16_and_16(both, 0x00030003) & 0xfff8fff8; }

// An allpass over `count` samples: what comes out of its memory is replaced by what goes in. gain: 1/65536
inline uint32_t allPass(int16_t* data, const int16_t* old, int16_t* memory, int32_t gain, int count)
{
    uint32_t bits = 0;
    do
    {
        const uint32_t late = load(old);
        old += 2;
        const uint32_t in = signed_subtract_16_and_16(
          load(data), pack_16b_16b(signed_multiply_32x16t(gain, late), signed_multiply_32x16b(gain, late)));
        store(memory, in);
        memory += 2;
        bits |= getSound(in);
        store(data,
              signed_add_16_and_16(late,
                                   pack_16b_16b(signed_multiply_32x16t(gain, in), signed_multiply_32x16b(gain, in))));
        data += 2;
        count -= 2;
    } while (count > 0);
    return bits;
}
} // namespace

void StudioReverb::setMemory(int16_t* external)
{
    for (int16_t*& line : pre)
    {
        line = external;
        external += kPreLength;
    }
    static_assert(kExternalSamples % kClearSamples == 0);
    for (int i = 0; i < kLines; i++)
    {
        lines[i] = external;
        tankPasses[i] = external + kLineLength;
        external += kLineLength + kTankPassLength;
    }
}

float StudioReverb::getSeconds(const Settings& settings)
{
    const Room& room = kRooms[settings.type < kTypes ? settings.type : 0];
    return room.seconds * powf(room.longest / room.seconds, settings.decay * 0.01f);
}

void StudioReverb::set(const Settings& settings)
{
    const int type = settings.type < kTypes ? settings.type : 0;
    const Room& room = kRooms[type];
    Goal goal;
    goal.type = type;
    goal.isHalf = settings.colour == k70s;
    const float scale = goal.isHalf ? 0.5f : 1.0f, rate = kRate * scale;
    const auto samples = [](float length) { return (uint16_t)((int)(length * 0.5f) * 2); };

    goal.preDelay = kRun + samples(settings.preDelay * 0.0012f * rate);
    goal.lowCut = getPole(kLowCutHertz[settings.lowCut % kLowCuts], rate);
    float top = kHighCutHertz[settings.highCut % kHighCuts];
    if (settings.colour == k80s && (top == 0.0f || top > 9000.0f))
    {
        top = 9000.0f;
    }
    goal.highCut = getPole(top, rate);
    const float smearing = settings.diffusion * 0.01f;
    goal.passGain = toFixed(0.75f * smearing);
    goal.tankGain = toFixed(room.tank * (0.5f + 0.5f * smearing));

    // 0.5 to 1.5 times the size
    const float seconds = getSeconds(settings);
    const float size = (0.5f + settings.size * 0.01f) * scale;
    const float bassSeconds = seconds * exp2f((settings.bass - 50) * 0.03f);
    for (int i = 0; i < kLines; i++)
    {
        goal.lengths[i] = samples(room.lines[i] * size);
        goal.tankPasses[i] = samples(room.passes[i] * size);
        // Each time round, half of it goes to each of the four.
        const float round = -3.0f * (goal.lengths[i] + goal.tankPasses[i]) / rate;
        const float gain = powf(10.0f, round / seconds), bass = powf(10.0f, round / bassSeconds);
        goal.gains[i] = (int32_t)(32767.0f * 0.5f * gain);
        goal.bassGains[i] = (int32_t)(32767.0f * 0.5f * (fminf(bass, 0.999f) - gain));
    }
    goal.damp = getPole(16000.0f * exp2f(settings.damp * -0.035f), rate);
    goal.bassPole = getPole(kBassEnd, rate);
    const float colourDepth = settings.colour == k70s ? 1.5f : settings.colour == k80s ? 1.0f : 0.6f;
    goal.depth = (int32_t)(room.mod * colourDepth * scale * settings.modDepth * 0.01f * 65536.0f);
    const float turn = 6.2831853f * 0.1f * exp2f(settings.modRate * 0.055f) * kRun / rate; // 0.1 to 4.5 Hz
    goal.turnSin = sinf(turn);
    goal.turnCos = cosf(turn);

    for (int side = 0; side < 2; side++)
    {
        static constexpr float kTapPlaces[2][kTaps] = { { 0.0f, 0.17f, 0.37f, 0.55f, 0.77f, 0.96f },
                                                        { 0.05f, 0.21f, 0.33f, 0.61f, 0.72f, 1.0f } };
        for (int i = 0; i < kTaps; i++)
        {
            goal.taps[side][i] = goal.preDelay + samples(kTapPlaces[side][i] * seconds * rate);
        }
    }
    goal.out = toFixed(room.out);
    goal.early = (int32_t)(room.early * 256.0f);

    const int next = 1 - current;
    goals[next] = goal;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    current = next;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    changes = changes + 1;
}

// With an empty memory
void StudioReverb::begin()
{
    running = goals[current];
    memset(passMemory, 0, sizeof(passMemory));
    int start = 0;
    for (int side = 0; side < 2; side++)
    {
        for (int i = 0; i < kPasses; i++)
        {
            const uint16_t length = running.isHalf ? kPassLengths[side][i] / 4 * 2 : kPassLengths[side][i];
            passes[side][i] = { (uint16_t)start, length, 0 };
            start += length;
        }
        cutLow[side] = cutHigh[side] = 0;
    }
    for (int i = 0; i < kLines; i++)
    {
        delays[i] = ((int32_t)running.lengths[i] << 16) + running.depth;
        dampStates[i] = bassStates[i] = 0;
    }
    memset(halfIn, 0, sizeof(halfIn));
    memset(halfOut, 0, sizeof(halfOut));
    quietBlocks = 0;
    isLeaving = false;
    isNew = true;
}

void StudioReverb::restart()
{
    if (!isResting())
    {
        memset(pre[0], 0, kExternalSamples * sizeof(int16_t));
        toClear = 0;
    }
    begin();
    quietBlocks = kQuietBlocks;
}

// `count` samples of a line from `from` on, two at a time. They may lie at the end and the start of it.
inline const int16_t* StudioReverb::fetch(const int16_t* line, uint32_t mask, uint32_t from, int count, uint32_t* buffer) const
{
    const uint32_t* const pairs = (const uint32_t*)line;
    const uint32_t pairMask = mask >> 1;
    uint32_t pair = (from & mask) >> 1;
    uint32_t* to = buffer;
    int left = (count >> 1) + 1;
    const int untilEnd = pairMask + 1 - pair;
    if (left <= untilEnd)
    {
        const uint32_t* source = pairs + pair;
        do
        {
            *to++ = *source++;
        } while (--left > 0);
    }
    else
    {
        do
        {
            *to++ = pairs[pair++ & pairMask];
        } while (--left > 0);
    }
    return (const int16_t*)buffer + (from & 1);
}

AUDIO_CORE_RAM void StudioReverb::smear(const Goal& goal, int side, int16_t* data)
{
    for (Pass& pass : passes[side])
    {
        int16_t* at = data;
        int left = kRun;
        do
        {
            int16_t* const memory = &passMemory[pass.start + pass.place];
            const int untilEnd = pass.length - pass.place;
            const int count = left < untilEnd ? left : untilEnd;
            allPass(at, memory, memory, goal.passGain, count);
            at += count;
            left -= count;
            pass.place = count == untilEnd ? 0 : pass.place + count;
        } while (left > 0);
    }
}

AUDIO_CORE_RAM void StudioReverb::runTankPass(const Goal& goal, int line, int16_t* data)
{
    uint32_t buffer[kRun / 2 + 1];
    const int16_t* const old = fetch(tankPasses[line], kTankPassLength - 1, place - goal.tankPasses[line], kRun, buffer);
    written |= allPass(data, old, &tankPasses[line][place & (kTankPassLength - 1)], goal.tankGain, kRun);
}

AUDIO_CORE_RAM void StudioReverb::runTank(const Goal& goal, const int16_t* left, const int16_t* right, int32_t* outLeft, int32_t* outRight)
{
    // Four waves, a quarter apart
    const float sine = waveSin * goal.turnCos + waveCos * goal.turnSin;
    const float cosine = waveCos * goal.turnCos - waveSin * goal.turnSin;
    const float correct = 1.5f - 0.5f * (sine * sine + cosine * cosine); // so that it does not grow
    waveSin = sine * correct;
    waveCos = cosine * correct;
    const float waves[kLines] = { waveSin, -waveCos, -waveSin, waveCos };

    int32_t late[kLines][kRun];
    for (int i = 0; i < kLines; i++)
    {
        // From the delay of before to the new one. A jump of Size would be a fast slide: that is limited.
        const int32_t to = ((int32_t)goal.lengths[i] << 16) + goal.depth + (int32_t)(waves[i] * goal.depth);
        int32_t step = (to - delays[i]) / kRun;
        constexpr int32_t kFastest = 65536 / 12;
        step = step > kFastest ? kFastest : step < -kFastest ? -kFastest : step;
        // The place in the line, from the first sample that is fetched on
        const int32_t delay = delays[i];
        const uint32_t whole = (uint32_t)(delay >> 16) + 1;
        uint32_t at = 65536 - (delay & 0xffff);
        const int32_t stride = 65536 - step;
        delays[i] = delay + step * kRun;
        uint32_t buffer[kRun / 2 + 4];
        const int16_t* const old = fetch(lines[i], kLineLength - 1, place - whole, kRun + 5, buffer);

        int32_t* const first = late[i];
        int32_t* const end = first + kRun;
        int32_t* to32 = first;
        do
        {
            const uint32_t part = (at & 0xffff) >> 1;
            *to32 = multiply_16tx16t_add_16bx16b(load(old + (at >> 16)), pack_16b_16b(part, 32767 - part)) >> 3;
            at += stride; // 12 more bits than a sample
        } while (++to32 < end);

        int32_t dampState = dampStates[i];
        const int32_t damp = goal.damp, gain = goal.gains[i], bassGain = goal.bassGains[i];
        to32 = first;
        if (bassGain == 0)
        {
            do
            {
                *to32 = signed_multiply_32x16b(follow(dampState, *to32, damp), gain) * 2;
            } while (++to32 < end);
        }
        else
        {
            int32_t bassState = bassStates[i];
            const int32_t bassPole = goal.bassPole;
            do
            {
                const int32_t x = follow(dampState, *to32, damp);
                *to32 = (signed_multiply_32x16b(x, gain) +
                         signed_multiply_32x16b(follow(bassState, x, bassPole), bassGain)) * 2;
            } while (++to32 < end);
            bassStates[i] = bassState;
        }
        dampStates[i] = dampState;
    }

    int16_t in[kLines][kRun];
    const int32_t early = goal.early;
    for (int n = 0; n < kRun; n++)
    {
        const int32_t a = late[0][n], b = late[1][n], c = late[2][n], d = late[3][n];
        const int32_t sumAb = a + b, difAb = a - b, sumCd = c + d, difCd = c - d;
        const int32_t l = left[n], r = right[n];
        outLeft[n] = ((sumAb - difCd) >> 11) + ((l * early) >> 8);
        outRight[n] = ((difAb + sumCd) >> 11) + ((r * early) >> 8);
        in[0][n] = saturate16(toNearest(sumAb + sumCd, 12) + l);
        in[1][n] = saturate16(toNearest(difAb + difCd, 12) + r);
        in[2][n] = saturate16(toNearest(sumAb - sumCd, 12) + r);
        in[3][n] = saturate16(toNearest(difAb - difCd, 12) - l);
    }
    for (int i = 0; i < kLines; i++)
    {
        runTankPass(goal, i, in[i]);
        uint32_t* to = (uint32_t*)&lines[i][place & (kLineLength - 1)];
        const int16_t* from = in[i];
        uint32_t bits = 0;
        for (int n = 0; n < kRun; n += 2)
        {
            const uint32_t pair = load(from + n);
            *to++ = pair;
            bits |= getSound(pair);
        }
        written |= bits;
    }
}

AUDIO_CORE_RAM void StudioReverb::runGated(const Goal& goal, int16_t* left, int16_t* right, int32_t* outLeft, int32_t* outRight)
{
    // Its two sides come from taps of the two lines, with every other one from the other side.
    int16_t* const data[2] = { left, right };
    int32_t* const outs[2] = { outLeft, outRight };
    for (int side = 0; side < 2; side++)
    {
        int32_t sum[kRun] = {};
        for (int i = 0; i < kTaps; i++)
        {
            uint32_t buffer[kRun / 2 + 1];
            const int16_t* from =
              fetch(pre[(side + (i & 1)) & 1], kPreLength - 1, place - goal.taps[side][i], kRun, buffer);
            // Some of them the other way up, so that they do not add up to a comb
            if (i == 2 || i == 3)
            {
                for (int32_t& x : sum)
                    x -= *from++;
            }
            else
            {
                for (int32_t& x : sum)
                    x += *from++;
            }
        }
        for (int n = 0; n < kRun; n++)
        {
            data[side][n] = saturate16(sum[n] >> 1);
        }
        smear(goal, side, data[side]);
        runTankPass(goal, 2 * side, data[side]);
        runTankPass(goal, 2 * side + 1, data[side]);
        int32_t state = dampStates[side];
        for (int n = 0; n < kRun; n++)
        {
            outs[side][n] = follow(state, data[side][n] * 4096, goal.damp) >> 11;
        }
        dampStates[side] = state;
    }
}

// 32 samples in place, at the rate of the network
AUDIO_CORE_RAM void StudioReverb::runBlock(const Goal& goal, int16_t* left, int16_t* right)
{
    int16_t* const data[2] = { left, right };
    for (int side = 0; side < 2; side++)
    {
        int32_t low = cutLow[side], high = cutHigh[side];
        uint32_t* to = (uint32_t*)&pre[side][place & (kPreLength - 1)];
        const int32_t lowCut = goal.lowCut, highCut = goal.highCut;
        uint32_t bits = 0;
        const int16_t* from = data[side];
        const int16_t* const end = from + kRun;
        do
        {
            int32_t a = *from++ * 1024, b = *from++ * 1024; // 12 dB down
            if (lowCut != 0)
            {
                a -= follow(low, a, lowCut);
                b -= follow(low, b, lowCut);
            }
            if (highCut != 0)
            {
                a = follow(high, a, highCut);
                b = follow(high, b, highCut);
            }
            const uint32_t both = pack_16b_16b(toNearest(b, 12), toNearest(a, 12));
            bits |= getSound(both);
            *to++ = both;
        } while (from < end);
        written |= bits;
        cutLow[side] = low;
        cutHigh[side] = high;
    }

    int32_t outs[2][kRun];
    if (goal.type == kGated)
    {
        runGated(goal, left, right, outs[0], outs[1]);
    }
    else
    {
        for (int side = 0; side < 2; side++)
        {
            uint32_t buffer[kRun / 2 + 1];
            const int16_t* const from =
              fetch(pre[side], kPreLength - 1, place - goal.preDelay + kRun, kRun, buffer);
            memcpy(data[side], from, kRun * sizeof(int16_t));
            smear(goal, side, data[side]);
        }
        runTank(goal, left, right, outs[0], outs[1]);
    }
    for (int side = 0; side < 2; side++)
    {
        int16_t* to = data[side];
        for (const int32_t out : outs[side])
        {
            *to++ = saturate16(signed_multiply_32x16b(goal.out, saturate16(out)));
        }
    }
    place += kRun;
}

AUDIO_CORE_RAM bool StudioReverb::process(int16_t* left, int16_t* right)
{
    if (toClear > 0)
    {
        toClear -= kClearSamples;
        memset(pre[0] + toClear, 0, kClearSamples * sizeof(int16_t));
        if (toClear == 0)
        {
            begin();
        }
        return false;
    }
    if (seenChanges != changes)
    {
        seenChanges = changes;
        const Goal& next = goals[current];
        if (next.type == running.type && next.isHalf == running.isHalf)
        {
            running = next;
        }
        else if (quietBlocks >= kQuietBlocks)
        {
            begin(); // the memory is empty
        }
        else
        {
            isLeaving = true;
        }
    }
    const Goal& goal = running;

    int16_t* const data[2] = { left, right };
    if (isNew)
    {
        // What goes in may have been sounding for long: without a step
        fadeIn(left);
        fadeIn(right);
        isNew = false;
    }
    written = 0;
    if (!goal.isHalf)
    {
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n += kRun)
        {
            runBlock(goal, left + n, right + n);
        }
    }
    else
    {
        // A half band filter on the way in and out: -1 0 9 16 9 0 -1
        constexpr int kHalf = AUDIO_BLOCK_SAMPLES / 2;
        int16_t low[2][kHalf];
        for (int side = 0; side < 2; side++)
        {
            int16_t x[AUDIO_BLOCK_SAMPLES + 6];
            memcpy(x, halfIn[side], 6 * sizeof(int16_t));
            memcpy(x + 6, data[side], AUDIO_BLOCK_SAMPLES * sizeof(int16_t));
            memcpy(halfIn[side], x + AUDIO_BLOCK_SAMPLES, 6 * sizeof(int16_t));
            for (int n = 0; n < kHalf; n++)
            {
                const int16_t* const p = &x[2 * n];
                low[side][n] = saturate16((9 * (p[2] + p[4]) + 16 * p[3] - p[0] - p[6]) >> 5);
            }
        }
        runBlock(goal, low[0], low[1]);
        runBlock(goal, low[0] + kRun, low[1] + kRun);
        for (int side = 0; side < 2; side++)
        {
            int16_t x[kHalf + 3];
            memcpy(x, halfOut[side], 3 * sizeof(int16_t));
            memcpy(x + 3, low[side], sizeof(low[side]));
            memcpy(halfOut[side], x + kHalf, 3 * sizeof(int16_t));
            for (int n = 0; n < kHalf; n++)
            {
                const int16_t* const p = &x[n];
                data[side][2 * n] = p[1];
                data[side][2 * n + 1] = saturate16((9 * (p[1] + p[2]) - p[0] - p[3]) >> 4);
            }
        }
    }

    if (isLeaving)
    {
        fadeOut(left);
        fadeOut(right);
        isLeaving = false;
        toClear = kExternalSamples;
        return true;
    }

    // Silence has gone in and come round for longer than the longest way through.
    quietBlocks = written == 0 ? quietBlocks + 1 : 0;
    return quietBlocks < kQuietBlocks;
}
