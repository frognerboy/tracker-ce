#include "Audio.h"
#include "play_memory.h"
#include "util_math.h"
#include "utility/dspinst.h"

#include <algorithm>
#include <cmath>

AUDIO_CORE_FLASH void AudioPlayMemory::playWavetable(uint8_t instrIdx, int8_t note)
{
    //	__disable_irq();
    AudioNoInterrupts();

    if (instrIdx > kSampleInstrumentsCount - 1)
        instrIdx = kSampleInstrumentsCount - 1;
    if (note > MAX_NOTE)
        note = MAX_NOTE;

    lastInstrIdxInPlay = currentInstrIdxInPlay;
    currentInstrIdxInPlay = instrIdx;
    currentInstrIdx = instrIdx;

    uint16_t windowSize = mtProject.instrument[instrIdx].sample.wavetable_window_size;
    const float* newWtNotes = nullptr;
    switch (windowSize)
    {
        case 32: newWtNotes = wt32Note; break;
        case 64: newWtNotes = wt64Note; break;
        case 128: newWtNotes = wt128Note; break;
        case 256: newWtNotes = wt256Note; break;
        case 512: newWtNotes = wt512Note; break;
        case 1024: newWtNotes = wt1024Note; break;
        case 2048: newWtNotes = wt2048Note; break;
        default: break;
    }

    refreshStartParameters();

    // The playhead is wrapped by one window per sample, which only holds while the pitch step is
    // shorter than the window. That is true for the window sizes that have a pitch table. With
    // any other size, 0 in particular, the playhead would leave the sample.
    if (newWtNotes == nullptr || windowSize > currentSampleLength)
    {
        AudioInterrupts();
        return;
    }

    wt_notes = newWtNotes;

    constrainCurrentTune(note);

    setStartPitch(note);

    applyFinetuneOnPitch(note);

    calculateGlidePitch(note);

    lastNote = note;

    wavetableWindowSize = windowSize;

    currentWindow = wavetableWindowForceFlag
                      ? forcedWavetableWindow
                      : mtProject.instrument[instrIdx].wavetableCurrentWindow;

    constrainsInSamples.endPoint =
      wavetableWindowSize * mtProject.instrument[instrIdx].sample.wavetableWindowNumber;
    constrainsInSamples.loopPoint1 = 0;
    constrainsInSamples.loopPoint2 = wavetableWindowSize;
    constrainsInSamples.loopLength = wavetableWindowSize;

    pointsInSamples.start = 0;

    next = currentStartAddress;
    length = currentSampleLength;
    iPitchCounter = 0;
    wavePhase2 = 0;
    wavePosition = -1.0f; // start on the wave itself, not on the way to it

    playing = 1;
    //	__enable_irq();
    AudioInterrupts();
}

namespace
{
// A window is a circle: the phase uses all 32 bits, so it wraps by itself, and the sample after the
// last one is the first one of the same window, never the start of the next wave.
inline int32_t readWave(
  const int16_t* wave, uint32_t phase, uint32_t shift, uint32_t mask, uint32_t fractionMask)
{
    const uint32_t idx = phase >> shift;
    const int32_t first = wave[idx];
    const int32_t fraction = ((phase << (32 - shift)) >> 17) & fractionMask;
    return first + (((wave[(idx + 1) & mask] - first) * fraction) >> 15);
}

struct Waves
{
    const int16_t* from;
    const int16_t* to;
    int32_t blend; // 0 = from, 32768 = to
    int32_t blendStep;
    uint32_t shift;
    uint32_t mask;
    uint32_t fractionMask; // 0: no interpolation
};

// One loop for each combination, so that a plain voice does not pay for what it does not use.
template<bool kBlend, bool kOsc2>
AUDIO_CORE_RAM void renderWaves(int16_t* out,
                                const Waves& waves,
                                uint32_t& phaseRef,
                                uint32_t step,
                                uint32_t& phase2Ref,
                                uint32_t step2,
                                int count)
{
    const int16_t* const from = waves.from;
    const int16_t* const to = waves.to;
    const uint32_t shift = waves.shift, mask = waves.mask, fractionMask = waves.fractionMask;
    int32_t blend = waves.blend;
    const int32_t blendStep = waves.blendStep;
    uint32_t phase = phaseRef, phase2 = phase2Ref;
    const int16_t* const end = out + count;

    do
    {
        int32_t value = readWave(from, phase, shift, mask, fractionMask);
        if (kOsc2)
        {
            value += readWave(from, phase2, shift, mask, fractionMask);
        }
        if (kBlend)
        {
            int32_t other = readWave(to, phase, shift, mask, fractionMask);
            if (kOsc2)
            {
                other += readWave(to, phase2, shift, mask, fractionMask);
            }
            value += ((other - value) * (blend >> 2)) >> 13;
            blend += blendStep;
        }
        if (kOsc2)
        {
            // 3 dB down each: together as loud as one of them
            value = saturate16((value * 23170) >> 15);
            phase2 += step2;
        }
        *out++ = value;
        phase += step;
    } while (out < end);

    phaseRef = phase;
    phase2Ref = phase2;
}

float osc2Ratio(uint8_t setting)
{
    switch (setting)
    {
        // A few cents off, or the two would melt into one sound
        case strInstrument::kWaveOsc2OctaveDown: return 0.5f * 1.0023f;
        case strInstrument::kWaveOsc2Fifth: return 1.4983f * 1.0023f;
        case strInstrument::kWaveOsc2OctaveUp: return 2.0f * 1.0023f;
        default: return 1.0f + setting * (0.00057779f + setting * 1.669e-7f); // 2^(cents / 1200)
    }
}
} // namespace

AUDIO_CORE_FLASH audio_block_t* AudioPlayMemory::updateWavetable()
{
    if (playing != 1 || wavetableWindowSize == 0)
    {
        return nullptr;
    }
    audio_block_t* block = allocate();
    if (!block)
    {
        return nullptr;
    }

    const strInstrument& instrument = mtProject.instrument[currentInstrIdx];
    const uint32_t windowSize = wavetableWindowSize;
    const uint32_t windows = length / windowSize;
    const int32_t lastWindow = windows > 0 ? windows - 1 : 0;
    const int32_t target = std::min<int32_t>(currentWindow, lastWindow);
    const int16_t* const table = (const int16_t*)next;

    Waves wave = {};
    wave.mask = windowSize - 1;
    wave.shift = 32 - __builtin_ctz(windowSize);
    wave.fractionMask = enableInterpolation ? 0x7fff : 0;
    if (!instrument.isWaveSmooth() || wavePosition < 0.0f)
    {
        wavePosition = target;
        wave.from = table + target * windowSize;
    }
    else
    {
        // Follow the position within some 30 ms. One block blends two waves only: when it would
        // go past the next wave it stops there, and the next block goes on from it.
        constexpr float kFollow = 0.1f;
        const float start = wavePosition > lastWindow ? (float)lastWindow : wavePosition;
        float end = start + (target - start) * kFollow;
        if (fabsf(target - end) < 0.004f)
        {
            end = target;
        }
        int32_t lower = (int32_t)start;
        int32_t upper = lower + 1;
        if (start == (float)lower)
        {
            // On a wave: free to go to any other
            if (fabsf(end - start) > 1.0f)
            {
                end = (float)(int32_t)(end + 0.5f);
                upper = (int32_t)end;
            }
            else if (end < start)
            {
                upper = lower - 1;
            }
        }
        else if (end > upper)
        {
            end = upper;
        }
        else if (end < lower)
        {
            end = lower;
        }
        upper = clamp<int32_t>(upper, 0, lastWindow);

        wave.from = table + lower * windowSize;
        if (upper != lower)
        {
            const float span = (float)(upper - lower);
            wave.to = table + upper * windowSize;
            wave.blend = (int32_t)((start - lower) / span * 32768.0f);
            wave.blendStep =
              ((int32_t)((end - lower) / span * 32768.0f) - wave.blend) / AUDIO_BLOCK_SAMPLES;
        }
        wavePosition = end;
    }

    const float toPhase = (float)(1u << wave.shift);
    uint32_t phase = ((uint32_t)iPitchCounter << wave.shift) + (uint32_t)(fPitchCounter * toPhase);
    uint32_t step = (uint32_t)(pitchControl * toPhase);

    const uint8_t osc2 = instrument.getWaveOsc2();
    const float ratio2 = osc2 ? osc2Ratio(osc2) : 0.0f;
    uint32_t phase2 = wavePhase2;
    uint32_t step2 = (uint32_t)(int64_t)(pitchControl * ratio2 * toPhase);

    const auto render = (wave.to != nullptr)
                          ? (osc2 ? renderWaves<true, true> : renderWaves<true, false>)
                          : (osc2 ? renderWaves<false, true> : renderWaves<false, false>);
    int16_t* out = block->data;
    int remaining = AUDIO_BLOCK_SAMPLES;

    // A glide changes the pitch with every sample
    while (remaining > 0 && constrainsInSamples.pitchSmoothing &&
           pitchSmoothingControlCounter <= constrainsInSamples.pitchSmoothing)
    {
        pitchControl += pitchSmoothingControl;
        if (pitchControl > wt_notes[MAX_NOTE - 1])
        {
            pitchControl = wt_notes[MAX_NOTE - 1];
            pitchSmoothingControlCounter = constrainsInSamples.pitchSmoothing;
        }
        else if (pitchControl < wt_notes[MIN_NOTE])
        {
            pitchControl = wt_notes[MIN_NOTE];
            pitchSmoothingControlCounter = constrainsInSamples.pitchSmoothing;
        }
        pitchSmoothingControlCounter++;
        step = (uint32_t)(pitchControl * toPhase);
        step2 = (uint32_t)(int64_t)(pitchControl * ratio2 * toPhase);

        render(out++, wave, phase, step, phase2, step2, 1);
        wave.blend += wave.blendStep;
        remaining--;
    }
    if (remaining > 0)
    {
        render(out, wave, phase, step, phase2, step2, remaining);
    }

    iPitchCounter = phase >> wave.shift;
    fPitchCounter = (float)(phase & ((1u << wave.shift) - 1)) / toPhase;
    wavePhase2 = phase2;
    waveTablePosition = windowSize * target;
    next = currentStartAddress + pointsInSamples.start;

    return block;
}
