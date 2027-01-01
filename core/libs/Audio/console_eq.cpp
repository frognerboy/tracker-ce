#include "console_eq.h"
#include "config.h"
#include "util_math.h"

#include <algorithm>
#include <cmath>

#pragma GCC optimize("fp-contract=off")

namespace
{
// Of N and S
constexpr uint16_t kLowCutHz[2][ConsoleEq::kLowCuts] = { { 0, 45, 70, 160, 360 }, { 0, 30, 60, 120, 300 } };
constexpr uint16_t kLowHz[2][ConsoleEq::kLows] = { { 35, 60, 110, 220 }, { 50, 100, 200, 400 } };
constexpr uint16_t kMidHz[2][ConsoleEq::kMids] = { { 350, 700, 1600, 3200, 4800, 7200 },
                                                   { 200, 400, 700, 1000, 1500, 2500 } };
constexpr uint16_t kMid2Hz[2][ConsoleEq::kMids] = { { 350, 700, 1600, 3200, 4800, 7200 },
                                                    { 600, 1500, 2500, 3500, 5000, 7000 } };
constexpr uint16_t kHighHz[2][ConsoleEq::kHighs] = { { 10000, 12000, 16000 }, { 6000, 8000, 12000 } };

enum Band
{
    kLowCut, // 18 dB per octave: this one and
    kLowCutEnd,
    kLow,
    kMid,
    kMid2,
    kHigh
};

inline float ratio(float dB) { return powf(10.0f, dB * 0.05f); }

// A clipper without corners: d - d^3 / 3 up to 1, and level from there on
inline float bend(float d)
{
    d = d > 1.0f ? 1.0f : d < -1.0f ? -1.0f : d;
    return d - d * d * d * (1.0f / 3.0f);
}

template<int kCount>
int pick(const uint16_t (&table)[2][kCount], int type, int index)
{
    return table[type == ConsoleEq::kS ? 1 : 0][clamp<int>(index, 0, kCount - 1)];
}
} // namespace

int ConsoleEq::getLowCut(int type, int index) { return pick(kLowCutHz, type, index); }
int ConsoleEq::getLow(int type, int index) { return pick(kLowHz, type, index); }
int ConsoleEq::getMid(int type, int index) { return pick(kMidHz, type, index); }
int ConsoleEq::getMid2(int type, int index) { return pick(kMid2Hz, type, index); }
int ConsoleEq::getHigh(int type, int index) { return pick(kHighHz, type, index); }

void ConsoleEq::makeBands(
  const Settings& settings, const Channel& channel, bool isOther, int index, Goal& goal)
{
    const bool isN = settings.type != kS;
    // No two channels of a console are the same.
    const float detune = isOther ? 1.012f : 1.0f, stronger = isOther ? 1.012f : 1.0f;
    eq::Coefs* coefs = goal.coefs[index];
    uint8_t bands = 0;

    const auto angle = [detune](float hz)
    { return std::min(6.2831853f * hz * detune / AUDIO_SAMPLE_RATE_EXACT, 2.9f); };
    const auto amplitude = [stronger](int gain) // half dB / 40
    {
        const float dB = clamp<int>(gain, -kGainMax, kGainMax) * 0.5f;
        return ratio(dB * 0.5f * stronger);
    };
    const auto bell = [&](int band, int gain, int hz)
    {
        if (gain != 0)
        {
            const float w = angle(hz);
            // N gets narrower the further it is turned.
            const float q = isN ? 0.7f + 0.6f * fabsf((float)gain) / kGainMax : 1.4f;
            eq::designBell(coefs[band], cosf(w), sinf(w), 0.5f / q, amplitude(gain));
            bands |= 1 << band;
        }
    };
    const auto shelf = [&](int band, bool isLow, int gain, float hz, float width)
    {
        if (gain != 0)
        {
            const float w = angle(hz);
            eq::designShelf(coefs[band], isLow, cosf(w), sinf(w), width, amplitude(gain));
            bands |= 1 << band;
        }
    };

    if (channel.lowCut != 0)
    {
        // Butterworth of the third order
        const float w = angle(getLowCut(settings.type, channel.lowCut));
        eq::designCut(coefs[kLowCut], true, cosf(w), sinf(w), 0.5f);
        const float k = tanf(0.5f * w);
        const float b = 1.0f / (1.0f + k);
        coefs[kLowCutEnd] = { b, -b, 0.0f, (1.0f - k) * b, 0.0f };
        bands |= (1 << kLowCut) | (1 << kLowCutEnd);
    }
    // The frequency on the panel is where a shelf begins, and its middle lies further in.
    // That of the highs of N is wide.
    shelf(kLow,
          true,
          channel.low,
          getLow(settings.type, channel.lowFreq) * (isN ? 1.5f : 1.3f),
          isN ? 0.55f : 0.8f);
    bell(kMid, channel.mid, getMid(settings.type, channel.midFreq));
    bell(kMid2, channel.mid2, getMid2(settings.type, channel.mid2Freq));
    shelf(kHigh,
          false,
          channel.high,
          getHigh(settings.type, channel.highFreq) * (isN ? 0.45f : 0.75f),
          isN ? 0.9f : 0.8f);
    goal.bands[index] = bands;
}

ConsoleEq::Stage ConsoleEq::makeStage(const Settings& settings, int drive)
{
    const bool isN = settings.type != kS;
    Stage stage;
    const float hz = isN ? 1500.0f : 6000.0f;
    stage.pole = 1.0f - expf(-6.2831853f * hz / AUDIO_SAMPLE_RATE_EXACT);
    stage.level = ratio(clamp<int>(settings.output, -24, 24) * 0.5f);
    drive = clamp<int>(drive, 0, 100);
    if (drive == 0)
    {
        return stage;
    }
    stage.isOn = true;

    // At 50 a sine 12 dB below full scale has 0.5 % of third harmonic, at 100 it has 8 %.
    const float in = ratio((drive - 50) * 0.24f);
    stage.in = in / 32768.0f;
    const float second = 1.0f - clamp<int>(settings.colour, 0, 100) * 0.01f;
    stage.offset = 0.15f * second * second;

    // What a sine 9 dB below full scale loses, most of it given back
    constexpr int kPoints = 32;
    const float size = 0.355f * in;
    const float slope = 1.0f - stage.offset * stage.offset;
    float sum = 0.0f;
    for (int i = 0; i < kPoints; i++)
    {
        const float wave = sinf(6.2831853f * i / kPoints);
        sum += bend(size * wave + stage.offset) * wave;
    }
    const float kept = sum * 2.0f / (kPoints * size * slope);
    stage.level *= powf(kept, -0.7f);
    return stage;
}

void ConsoleEq::set(const Settings& settings)
{
    const uint8_t next = current ^ 1;
    Goal& goal = goals[next];
    goal.isMidSide = settings.isMidSide;
    if (settings.type == kOff)
    {
        goal.isOn = false;
        goal.bands[0] = goal.bands[1] = 0;
        goal.stage[0] = goal.stage[1] = Stage();
    }
    else
    {
        for (int i = 0; i < kChannelsCount; i++)
        {
            const Channel& channel = settings.channel[settings.isMidSide ? i : 0];
            const bool isOther = i == 1 && !settings.isMidSide && !settings.isExact;
            makeBands(settings, channel, isOther, i, goal);
            goal.stage[i] = makeStage(settings, channel.drive);
        }
        // With nothing turned it costs nothing.
        goal.isOn = goal.bands[0] != 0 || goal.bands[1] != 0 || goal.stage[0].isOn ||
                    goal.stage[1].isOn || settings.output != 0;
    }
    // The audio interrupt may come at any time from here on.
    asm volatile("" ::: "memory");
    current = next;
    version = version + 1;
}

AUDIO_CORE_RAM void ConsoleEq::start(float left, float right)
{
    const bool isPair = goals[current].isMidSide;
    isMidSide = isPair;
    row[0].begin(isPair ? 0.5f * (left + right) : left);
    row[1].begin(isPair ? 0.5f * (left - right) : right);
    for (int i = 0; i < kChannelsCount; i++)
    {
        stage[i] = Stage();
        transformer[i] = Transformer();
    }
}

// While both channels are set the same it makes no difference whether they are left and right or
// middle and side. So that is the time to change over: before they part, and after they have met.
AUDIO_CORE_RAM void ConsoleEq::setMidSide(bool isWanted)
{
    if (isWanted == isMidSide)
    {
        return;
    }
    isMidSide = isWanted;
    isBridging = isActive; // the distortion is not the same
    eq::Row<kBands>::swapMidSide(row[0], row[1], isMidSide);
    const float scale = isMidSide ? 0.5f : 1.0f;
    const Transformer one = transformer[0], other = transformer[1];
    transformer[0] = { (one.low + other.low) * scale, (one.dc + other.dc) * scale };
    transformer[1] = { (one.low - other.low) * scale, (one.dc - other.dc) * scale };
}

AUDIO_CORE_RAM void ConsoleEq::refresh(bool isAtOnce)
{
    seenVersion = version;
    const Goal& goal = goals[current];
    if (goal.isMidSide)
    {
        setMidSide(true);
    }
    for (int i = 0; i < kChannelsCount; i++)
    {
        const uint8_t bands = goal.bands[i];
        const eq::Coefs* coefs = goal.coefs[i];
        row[i].setGoals(isAtOnce,
                        [bands, coefs](int band, eq::Coefs& to)
                        {
                            to = coefs[band];
                            return (bands & (1 << band)) != 0;
                        });
        if (isAtOnce)
        {
            stage[i] = goal.stage[i];
        }
        else
        {
            if (!stage[i].isOn)
            {
                stage[i].pole = goal.stage[i].pole;
            }
            stage[i].isOn = stage[i].isOn || goal.stage[i].isOn;
        }
    }
}

AUDIO_CORE_RAM void ConsoleEq::drive(int channel, float* sound, float levelBefore)
{
    const Stage& s = stage[channel];
    float level = levelBefore;
    const float step = (s.level - levelBefore) * (1.0f / AUDIO_BLOCK_SAMPLES);
    float* const end = sound + AUDIO_BLOCK_SAMPLES;
    if (!s.isOn)
    {
        if (level != 1.0f || step != 0.0f)
        {
            do
            {
                level += step;
                *sound *= level;
            } while (++sound < end);
        }
        return;
    }

    const float in = s.in, offset = s.offset, pole = s.pole;
    const float out = 1.0f / (in * (1.0f - offset * offset));
    const float rest = bend(offset);
    float low = transformer[channel].low, dc = transformer[channel].dc;
    do
    {
        const float x = *sound;
        low += pole * (x - low);
        const float added = (bend(low * in + offset) - rest) * out - low - dc;
        dc += 0.0008f * added; // 5 Hz
        level += step;
        *sound = (x + added) * level;
    } while (++sound < end);
    transformer[channel].low = low;
    transformer[channel].dc = dc;
}

AUDIO_CORE_RAM void ConsoleEq::process(int32_t* leftSamples, int32_t* rightSamples)
{
    // The same memory is used for the numbers with a fraction.
    typedef float __attribute__((may_alias)) Sample;
    Sample* const left = (Sample*)leftSamples;
    Sample* const right = (Sample*)rightSamples;

    if (seenRestarts != restarts)
    {
        seenRestarts = restarts;
        isActive = false;
        blocksToRing = 0;
    }
    if (!isActive)
    {
        start((float)leftSamples[0], (float)rightSamples[0]);
    }
    else if (seenVersion == version && !goals[current].isMidSide && !row[0].isGliding() &&
             !row[1].isGliding())
    {
        setMidSide(false);
    }
    if (!isActive || seenVersion != version)
    {
        // Nothing was heard since the last sound, so there is nothing to glide from.
        refresh(blocksToRing == 0);
        if (blocksToRing == 0)
        {
            setMidSide(goals[current].isMidSide);
        }
        isActive = true;
    }

    int32_t any = 0;
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        const int32_t l = leftSamples[i], r = rightSamples[i];
        any |= l | r;
        const float a = (float)l, b = (float)r;
        left[i] = isMidSide ? 0.5f * (a + b) : a;
        right[i] = isMidSide ? 0.5f * (a - b) : b;
    }

    const Goal& goal = goals[current];
    bool isBusy = goal.isOn || isMidSide;
    for (int i = 0; i < kChannelsCount; i++)
    {
        float* const sound = (float*)(i == 0 ? left : right);
        const float levelBefore = stage[i].level;
        if (row[i].isGliding())
        {
            const float part = row[i].glide();
            const Stage& to = goal.stage[i];
            Stage& now = stage[i];
            if (part == 1.0f)
            {
                now.in = to.in;
                now.offset = to.offset;
                now.pole = to.pole;
                now.level = to.level;
                now.isOn = to.isOn || row[i].isGliding();
            }
            else
            {
                now.in += (to.in - now.in) * part;
                now.offset += (to.offset - now.offset) * part;
                now.pole += (to.pole - now.pole) * part;
                now.level += (to.level - now.level) * part;
            }
        }
        row[i].process(sound, sound, sound, eq::NoLevel());
        drive(i, sound, levelBefore);
        isBusy = isBusy || row[i].hasBands() || row[i].isGliding();
    }

    constexpr float kRound = 1048576.5f; // to the nearest
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        const float a = left[i], b = right[i];
        leftSamples[i] = (int32_t)((isMidSide ? a + b : a) + kRound) - (int32_t)kRound;
        rightSamples[i] = (int32_t)((isMidSide ? a - b : b) + kRound) - (int32_t)kRound;
    }

    if (isBridging)
    {
        isBridging = false;
        int32_t* const out[] = { leftSamples, rightSamples };
        for (int i = 0; i < kChannelsCount; i++)
        {
            float gap = (float)(heard[i] - out[i][0]);
            for (int k = 0; k < AUDIO_BLOCK_SAMPLES; k++)
            {
                out[i][k] += (int32_t)gap;
                gap *= 0.95f;
            }
        }
    }
    heard[kLeft] = leftSamples[AUDIO_BLOCK_SAMPLES - 1];
    heard[kRight] = rightSamples[AUDIO_BLOCK_SAMPLES - 1];

    isActive = isBusy;
    if (any)
    {
        blocksToRing = kRingBlocks;
    }
    else if (blocksToRing > 0 && --blocksToRing == 0)
    {
        isActive = false; // the next sound begins at once as it is set by then
    }
}
