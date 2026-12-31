#ifndef LIBS_AUDIO_WAVE_SYNTH_H_
#define LIBS_AUDIO_WAVE_SYNTH_H_

#include "waveSynthParams.h"

#include <stdint.h>

// Seconds of a stage or a fade for its setting of 0-100, and the speed of the LFO
float waveSynthSeconds(uint8_t setting);
float waveSynthHz(uint8_t setting);

// The movements of one wavetable voice. Worked out once a block; no memory, no delay.
class WaveSynthMotion
{
  public:
    // The sequencer can call these while a block is being worked out. They take effect in the next.
    void noteOn()
    {
        isOffWaiting = false;
        isOnWaiting = true;
    }
    void noteOff() { isOffWaiting = true; }

    bool nextBlock(const WaveSynthParams& params); // true: a new note starts with this one

    float getEnvelope() const { return envelope; } // 0-1
    float getLfo() const { return lfo * fade; }    // -1-1
    float getDip() const { return dip; }           // 1 at the start of a note, then towards 0

  private:
    void start(const WaveSynthParams& params);
    void release(const WaveSynthParams& params);
    void advanceEnvelope(const WaveSynthParams& params);
    void enter(const WaveSynthParams& params, int newStage);

    volatile bool isOnWaiting = false, isOffWaiting = false;
    float envelope = 0, target = 0, step = 0;
    int stage = 0;
    int blocksLeft = 0;
    bool isReleased = false, isHolding = false;

    float lfoPhase = 0, lfo = 0, lfoFrom = 0, lfoTo = 0, lfoSpeed = 1, fade = 1, dip = 0;
};

// The attack from another sample: played once, then faded out
class WaveSynthTransient
{
  public:
    struct Source
    {
        const int16_t* data;
        uint32_t length;
    };
    void start(const WaveSynthParams& params, uint32_t length);
    void stop() { isPlaying = false; }
    bool isOn() const { return isPlaying; }

    // Adds a block to the sound. step: samples of the source for each one of the output
    void addTo(int16_t* sound, const WaveSynthParams& params, Source source, float step);
    // The wave comes in under it: 0-32768 at the start and at the end of this block
    void nextWaveGain(const WaveSynthParams& params, int32_t& from, int32_t& to);

  private:
    uint32_t position = 0;
    uint32_t fraction = 0; // of 2^32
    float gain = 1, waveGain = 1;
    int blocksToFade = 0; // -1: at the end of the sample
    bool isPlaying = false;
};

// Triangle, square and saw without the harsh tones of simple ones
void renderBasicWave(int16_t* out, WaveSynthParams::Shape shape, uint32_t& phase, uint32_t step);

uint32_t waveSynthRandom();

#endif /* LIBS_AUDIO_WAVE_SYNTH_H_ */
