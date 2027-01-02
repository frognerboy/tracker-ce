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
    if (noteOffsets.window != 0)
    {
        setWavetableWindow(currentWindow);
    }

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
    startSynth();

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

Waves makeWaves(uint32_t windowSize, bool isInterpolated)
{
    Waves wave = {};
    wave.mask = windowSize - 1;
    wave.shift = 32 - __builtin_ctz(windowSize);
    wave.fractionMask = isInterpolated ? 0x7fff : 0;
    return wave;
}

// The wave or the two waves for one block. follow: 0 = jump, 1 = be there at the end of the block
void aimWaves(Waves& wave,
              float& position,
              float target,
              float follow,
              const int16_t* table,
              uint32_t windowSize,
              int32_t lastWindow)
{
    if (follow == 0.0f || position < 0.0f)
    {
        const int32_t nearest = (int32_t)(target + 0.5f);
        position = nearest;
        wave.from = table + nearest * windowSize;
        return;
    }

    // One block blends two waves only: when it would go past the next wave it stops there, and the
    // next block goes on from it.
    const float start = position > lastWindow ? (float)lastWindow : position;
    float end = start + (target - start) * follow;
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
    position = end;
}
} // namespace

AUDIO_CORE_FLASH void AudioPlayMemory::startSynth()
{
    isSynthVoice = mtProject.instrument[currentInstrIdx].isSynth();
    if (isSynthVoice)
    {
        motion.noteOn();
    }
}

AUDIO_CORE_FLASH WaveSynthTransient::Source AudioPlayMemory::getTransientSource(int number) const
{
    const int index = number - 1;
    if (index < 0 || index >= kSampleInstrumentsCount || index == currentInstrIdx ||
        !mtProject.instrument[index].isActive)
    {
        return { nullptr, 0 };
    }
    const strSampleMemory& memory = mtProject.sampleMemory[index];
    // Only the beginning of a streamed one is in memory.
    const uint32_t frames =
      memory.isStreamed ? memory.preCacheFrames : mtProject.instrument[index].sample.length;
    const int side = channel < strSampleMemory::kCount && memory.address[channel] ? channel : 0;
    return { memory.address[side], frames };
}

AUDIO_CORE_FLASH void AudioPlayMemory::renderSynth(int16_t* out)
{
    const strInstrument& instrument = mtProject.instrument[currentInstrIdx];
    const WaveSynthParams& synth = instrument.synthStorage();
    const uint32_t windowSize = wavetableWindowSize;
    const uint32_t windows = length / windowSize;
    const int32_t lastWindow = windows > 0 ? windows - 1 : 0;
    const int16_t* const table = (const int16_t*)next;

    if (motion.nextBlock(synth))
    {
        const auto place = [](uint8_t start)
        { return start == 0 ? waveSynthRandom() : (uint32_t)(start - 1) << 25; };
        synthPhase1 = place(synth.start1);
        synthPhase2 = place(synth.start2);
        wavePosition = wavePosition2 = -1.0f;
        transient.start(synth, getTransientSource(synth.transient).length);
    }

    // A glide moves on by the block here.
    holdInterrupts();
    const uint32_t glideEnd = constrainsInSamples.pitchSmoothing;
    if (glideEnd != 0 && pitchSmoothingControlCounter <= glideEnd)
    {
        const uint32_t steps =
          std::min<uint32_t>(glideEnd + 1 - pitchSmoothingControlCounter, AUDIO_BLOCK_SAMPLES);
        pitchControl = clamp<float>(pitchControl + steps * pitchSmoothingControl,
                                    wt_notes[MIN_NOTE],
                                    wt_notes[MAX_NOTE - 1]);
        pitchSmoothingControlCounter += steps;
    }
    const float notePitch = pitchControl;
    allowInterrupts();

    const float lfo = motion.getLfo();
    float cycles = notePitch / windowSize; // of the wave in one sample
    if (synth.lfoPitch != 0)
    {
        const float depth = synth.lfoPitch * 0.01f;
        cycles *= exp2f(lfo * depth * depth); // up to an octave
    }
    const uint8_t osc2 = instrument.getWaveOsc2();
    float cycles2 = cycles * (osc2 ? osc2Ratio(osc2) : 1.0f);
    if (synth.osc2Dip != 0)
    {
        cycles2 *= exp2f(motion.getDip() * synth.osc2Dip * (0.01f * 4.0f / 12.0f));
    }
    const auto toStep = [](float value)
    { return (uint32_t)((value < 0.49f ? value : 0.49f) * 4294967296.0f); };

    // Whatever moves the position of the instrument moves both waves.
    const float moved = (int32_t)currentWindow - (int32_t)instrument.wavetableCurrentWindow +
                        lfo * synth.lfoWave * 0.01f * lastWindow;
    const float sweep = motion.getEnvelope() * 0.01f * lastWindow;
    const float target1 = clamp<float>(
      instrument.wavetableCurrentWindow + moved + sweep * synth.amount1, 0.0f, (float)lastWindow);
    const float target2 =
      clamp<float>(synth.wave2 + moved + sweep * synth.amount2, 0.0f, (float)lastWindow);

    const auto oscillator = [&](int16_t* to,
                                uint8_t shape,
                                float& position,
                                float target,
                                uint32_t& phase,
                                uint32_t step)
    {
        if (shape != WaveSynthParams::kTable)
        {
            renderBasicWave(to, (WaveSynthParams::Shape)shape, phase, step);
            return;
        }
        Waves wave = makeWaves(windowSize, enableInterpolation);
        aimWaves(wave,
                 position,
                 target,
                 instrument.isWaveSmooth() ? 0.6f : 0.0f,
                 table,
                 windowSize,
                 lastWindow);
        uint32_t unused = 0;
        (wave.to != nullptr ? renderWaves<true, false> : renderWaves<false, false>)(
          to, wave, phase, step, unused, 0, AUDIO_BLOCK_SAMPLES);
    };

    int16_t second[AUDIO_BLOCK_SAMPLES];
    if (synth.level1 != 0)
    {
        oscillator(out, synth.shape1, wavePosition, target1, synthPhase1, toStep(cycles));
    }
    else
    {
        synthPhase1 += toStep(cycles) * AUDIO_BLOCK_SAMPLES;
    }
    if (synth.level2 != 0)
    {
        oscillator(second, synth.shape2, wavePosition2, target2, synthPhase2, toStep(cycles2));
    }

    const int32_t gain1 = synth.level1 * 32768 / 100;
    const int32_t gain2 = synth.level2 * 32768 / 100;
    const int32_t gainNoise = synth.noise * 9000 / 100;
    if (gain2 != 0 || gainNoise != 0 || synth.level1 != 100)
    {
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
        {
            int32_t sum = gain1 != 0 ? (out[i] * gain1) >> 15 : 0;
            if (gain2 != 0)
            {
                sum += (second[i] * gain2) >> 15;
            }
            if (gainNoise != 0)
            {
                sum += ((int32_t)waveSynthRandom() >> 16) * gainNoise >> 15;
            }
            out[i] = saturate16(sum);
        }
    }

    int32_t waveFrom, waveTo;
    transient.nextWaveGain(synth, waveFrom, waveTo);
    if (waveFrom != 32768)
    {
        const int32_t gainStep = (waveTo - waveFrom) / AUDIO_BLOCK_SAMPLES;
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++, waveFrom += gainStep)
        {
            out[i] = (out[i] * waveFrom) >> 15;
        }
    }
    if (transient.isOn())
    {
        // C5 plays a sample at its own speed, and it is tuned as its instrument is.
        const WaveSynthTransient::Source source = getTransientSource(synth.transient);
        float speed = notePitch / windowSize * (44100.0f / 523.2511f);
        if (source.data != nullptr)
        {
            const strInstrument& other = mtProject.instrument[synth.transient - 1];
            speed *= exp2f((other.tune + other.tuneResample + other.fineTune * 0.01f + synth.transientTune) / 12.0f);
        }
        transient.addTo(out, synth, source, speed);
    }
    waveTablePosition = windowSize * (uint32_t)target1;
}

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

    if (isSynthVoice && instrument.isSynth())
    {
        renderSynth(block->data);
        next = currentStartAddress + pointsInSamples.start;
        return block;
    }

    Waves wave = makeWaves(windowSize, enableInterpolation);
    // Some 30 ms from wave to wave
    aimWaves(wave, wavePosition, target, instrument.isWaveSmooth() ? 0.1f : 0.0f, table, windowSize, lastWindow);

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
