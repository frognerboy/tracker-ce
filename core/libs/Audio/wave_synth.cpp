#include "wave_synth.h"
#include "AudioStream.h"

#include "util_math.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kBlockSeconds = AUDIO_BLOCK_SAMPLES / 44100.0f;
constexpr float kBasicLevel = 13000.0f; // as loud as a usual wavetable

float randomSigned() { return (int32_t)waveSynthRandom() * (1.0f / 2147483648.0f); }

// Rounds the corner of a jump of 2 at phase 0
inline float corner(float t, float dt)
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
} // namespace

AUDIO_CORE_RAM uint32_t waveSynthRandom()
{
    static uint32_t seed = 0x2545f491;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

// 0, then 5 ms to 20 s
float waveSynthSeconds(uint8_t setting)
{
    return setting == 0 ? 0.0f : 0.005f * exp2f(setting * 0.12f);
}

// 0.05 to 20 Hz
float waveSynthHz(uint8_t setting) { return 0.05f * exp2f(setting * 0.08644f); }

void WaveSynthMotion::enter(const WaveSynthParams& params, int newStage)
{
    stage = newStage;
    target = params.level[stage] * 0.01f;
    blocksLeft = (int)(waveSynthSeconds(params.time[stage]) / kBlockSeconds + 0.5f);
    step = blocksLeft > 0 ? (target - envelope) / blocksLeft : 0.0f;
}

void WaveSynthMotion::start(const WaveSynthParams& params)
{
    envelope = 0.0f;
    isReleased = isHolding = false;
    enter(params, 0);

    lfoPhase = 0.0f;
    lfoFrom = 0.0f;
    lfoTo = randomSigned();
    lfoSpeed = 1.0f;
    fade = params.lfoFade == 0 ? 1.0f : 0.0f;
    dip = 1.0f;
}

void WaveSynthMotion::release(const WaveSynthParams& params)
{
    if (isReleased)
    {
        return;
    }
    isReleased = true;
    isHolding = params.keyOff >= WaveSynthParams::kStages; // nothing after it
    if (!isHolding)
    {
        enter(params, params.keyOff);
    }
}

void WaveSynthMotion::advanceEnvelope(const WaveSynthParams& params)
{
    if (isHolding)
    {
        if (!isReleased)
        {
            envelope = params.level[stage] * 0.01f; // can be set while the note is held
        }
        return;
    }
    if (blocksLeft > 0)
    {
        envelope += step;
        blocksLeft--;
    }
    // Stages without a time are passed at once, but a loop of nothing else must come to an end.
    for (int i = 0; i < WaveSynthParams::kStages && blocksLeft == 0 && !isHolding; i++)
    {
        envelope = target;
        const int last = params.keyOff - 1;
        const int loop = params.loop - 1;
        int next = stage + 1;
        if (!isReleased && stage >= last)
        {
            if (loop < 0 || loop >= last)
            {
                isHolding = true;
                return;
            }
            next = loop;
        }
        else if (isReleased && loop > last && stage >= loop)
        {
            next = last + 1;
        }
        else if (stage >= WaveSynthParams::kStages - 1)
        {
            isHolding = true;
            return;
        }
        enter(params, next);
    }
}

bool WaveSynthMotion::nextBlock(const WaveSynthParams& params)
{
    const bool isNew = isOnWaiting;
    if (isNew)
    {
        isOnWaiting = false;
        start(params);
    }
    if (isOffWaiting)
    {
        isOffWaiting = false;
        release(params);
    }
    advanceEnvelope(params);

    dip = dip > 0.001f ? dip * 0.955f : 0.0f; // 60 ms
    if (params.lfoPitch == 0 && params.lfoWave == 0)
    {
        return isNew;
    }

    if (fade < 1.0f)
    {
        const float seconds = waveSynthSeconds(params.lfoFade);
        fade += seconds > 0.0f ? kBlockSeconds / seconds : 1.0f;
        fade = fade < 1.0f ? fade : 1.0f;
    }
    lfoPhase += waveSynthHz(params.lfoRate) * lfoSpeed * kBlockSeconds;
    if (lfoPhase >= 1.0f)
    {
        lfoPhase -= 1.0f;
        lfoSpeed = 1.0f + params.lfoHumanize * 0.006f * randomSigned();
        lfoFrom = lfoTo;
        lfoTo = randomSigned();
    }

    // Symmetry moves the middle of the cycle
    const float middle = 0.5f + params.lfoSymmetry * 0.0045f;
    const float half =
      lfoPhase < middle ? 0.5f * lfoPhase / middle : 0.5f + 0.5f * (lfoPhase - middle) / (1.0f - middle);
    switch (params.lfoShape)
    {
        case WaveSynthParams::kLfoSine: lfo = sinf(6.2831853f * half); break;
        case WaveSynthParams::kLfoTriangle:
            lfo = half < 0.5f ? 4.0f * half - 1.0f : 3.0f - 4.0f * half;
            break;
        case WaveSynthParams::kLfoPulse: lfo = half < 0.5f ? 1.0f : -1.0f; break;
        default: lfo = lfoFrom; break;
    }
    return isNew;
}

void WaveSynthTransient::start(const WaveSynthParams& params, uint32_t length)
{
    position = (uint32_t)((uint64_t)length * params.transientStart / 100);
    fraction = 0;
    gain = 1.0f;
    blocksToFade = params.transientLength == 0
                     ? -1
                     : (int)(waveSynthSeconds(params.transientLength) / kBlockSeconds + 0.5f);
    waveGain = params.waveFadeIn == 0 ? 1.0f : 0.0f;
    isPlaying = length > 1;
    if (!isPlaying)
    {
        waveGain = 1.0f; // nothing to wait for
    }
}

void WaveSynthTransient::nextWaveGain(const WaveSynthParams& params, int32_t& from, int32_t& to)
{
    from = (int32_t)(waveGain * 32768.0f);
    if (waveGain < 1.0f)
    {
        const float seconds = waveSynthSeconds(params.waveFadeIn);
        waveGain = seconds > 0.0f ? std::min(1.0f, waveGain + kBlockSeconds / seconds) : 1.0f;
    }
    to = (int32_t)(waveGain * 32768.0f);
}

void WaveSynthTransient::addTo(int16_t* sound,
                               const WaveSynthParams& params,
                               Source source,
                               float step)
{
    if (!isPlaying)
    {
        return;
    }
    // The other instrument can be changed or removed at any time.
    if (source.data == nullptr || source.length < 2 || position >= source.length - 1)
    {
        isPlaying = false;
        return;
    }

    const float before = gain;
    if (blocksToFade > 0)
    {
        blocksToFade--;
    }
    else if (blocksToFade == 0)
    {
        const float seconds = waveSynthSeconds(params.transientFade);
        gain = seconds > kBlockSeconds ? gain - kBlockSeconds / seconds : 0.0f;
        gain = gain > 0.0f ? gain : 0.0f;
    }

    const float level = params.transientLevel * 0.01f * 32768.0f;
    int32_t scale = (int32_t)(before * level);
    const int32_t scaleStep = ((int32_t)(gain * level) - scale) / AUDIO_BLOCK_SAMPLES;
    step = clamp<float>(step, 0.0f, 32.0f);
    const uint32_t whole = (uint32_t)step;
    const uint32_t part = (uint32_t)((step - whole) * 4294967040.0f);
    const uint32_t last = source.length - 1; // the one after it is read as well
    const int16_t* const data = source.data;

    for (int i = 0; i < AUDIO_BLOCK_SAMPLES && position < last; i++)
    {
        const int32_t a = data[position];
        const int32_t value = a + (((data[position + 1] - a) * (int32_t)(fraction >> 17)) >> 15);
        sound[i] = clamp<int32_t>(sound[i] + ((value * scale) >> 15), INT16_MIN, INT16_MAX);
        scale += scaleStep;
        const uint32_t next = fraction + part;
        position += whole + (next < fraction ? 1 : 0);
        fraction = next;
    }
    if (gain == 0.0f || position >= last)
    {
        isPlaying = false;
    }
}

void renderBasicWave(int16_t* out, WaveSynthParams::Shape shape, uint32_t& phase, uint32_t step)
{
    constexpr float kToUnit = 1.0f / 4294967296.0f;
    const float dt = step * kToUnit;
    uint32_t p = phase;
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        const float t = p * kToUnit;
        float value;
        if (shape == WaveSynthParams::kTriangle)
        {
            value = 1.7f * (t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t);
        }
        else if (shape == WaveSynthParams::kSquare)
        {
            const float t2 = (p + 0x80000000u) * kToUnit;
            value = 0.7f * ((t < 0.5f ? 1.0f : -1.0f) + corner(t, dt) - corner(t2, dt));
        }
        else
        {
            value = 2.0f * t - 1.0f - corner(t, dt);
        }
        out[i] = (int16_t)(value * kBasicLevel);
        p += step;
    }
    phase = p;
}
