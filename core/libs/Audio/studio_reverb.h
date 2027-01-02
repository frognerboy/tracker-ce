#ifndef LIBS_AUDIO_STUDIO_REVERB_H_
#define LIBS_AUDIO_STUDIO_REVERB_H_

#include "AudioStream.h"

// Plate, hall and chamber after the digital reverbs of the eighties, and a gated one.
//
// The first three are a network of four delays that feed each other, each with an allpass, a loss of treble
// and a decay of its own for the bass, and a slow vibrato. Ahead of it four allpasses for each side smear the
// sound. The gated one has no feedback: it hears the sound six times for each side over its length, and the
// same allpasses fill the space between.
//
// The external memory of the Tracker has no cache and takes about 20 cycles each time. So the long lines
// are read and written in runs of 32 samples, two at a time, and the short ones are in the internal memory.
// All is done with 16 bit samples, 12 dB below full scale. When nothing but the error of rounding goes round,
// nothing is calculated.
class StudioReverb
{
  public:
    enum Type : uint8_t { kPlate, kHall, kChamber, kGated, kTypes };
    enum Colour : uint8_t { k70s, k80s, kClean, kColours }; // 70s: half the sample rate, so half the work
    static constexpr int kLowCuts = 6, kHighCuts = 6;

    struct Settings
    {
        uint8_t type = kPlate;
        uint8_t decay = 50, size = 50;       // %
        uint8_t bass = 50;                   // % of the decay below 400 Hz, 50 = the same
        uint8_t modRate = 30, modDepth = 30; // %
        uint8_t colour = kClean;
        uint8_t lowCut = 0, highCut = 0; // 0 = off
        uint8_t damp = 50;               // % loss of treble in the tail
        uint8_t preDelay = 0;            // %, of 120 ms
        uint8_t diffusion = 75;          // %
    };

    static constexpr int kLines = 4;
    static constexpr int kPreLength = 32768, kLineLength = 8192, kTankPassLength = 4096;
    static constexpr int kExternalSamples = 2 * kPreLength + kLines * (kLineLength + kTankPassLength);

    // Before it is used. What is in the memory does not matter.
    void setMemory(int16_t* external);

    // From the main loop, at any time
    void set(const Settings& settings);

    // From the audio interrupt, one block in place. Returns false when there is nothing to hear.
    // Another type or the 70s need an empty memory: then it fades out, clears that in pieces for 80 ms, and
    // begins again.
    bool process(int16_t* left, int16_t* right);
    // While process() is not called: silent at once, and ready
    void restart();
    void leave() { isLeaving = true; } // the next block is the last one
    bool isResting() const { return quietBlocks >= kQuietBlocks && toClear == 0; }

    static void fadeIn(int16_t* block)
    {
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n++)
            block[n] = block[n] * n / AUDIO_BLOCK_SAMPLES;
    }
    static void fadeOut(int16_t* block)
    {
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n++)
            block[n] = block[n] * (AUDIO_BLOCK_SAMPLES - 1 - n) / AUDIO_BLOCK_SAMPLES;
    }

    // The time in which the sound falls by 60 dB, or the length of the gated one
    static float getSeconds(const Settings& settings);

  private:
    static constexpr int kRun = 32;
    static constexpr int kClearSamples = 4096; // in each block
    static constexpr uint32_t kQuietBlocks = 3 * (kPreLength / AUDIO_BLOCK_SAMPLES);
    static constexpr int kPasses = 4; // for each side
    static constexpr int kTaps = 6;
    static constexpr int kPassSamples = 2780;
    struct Goal
    {
        uint8_t type = kPlate;
        bool isHalf = false;
        uint16_t preDelay = kRun;
        int32_t lowCut = 0, highCut = 0; // of one-pole filters, 0 = off
        int32_t passGain = 0, tankGain = 0;
        uint16_t lengths[kLines] = {}, tankPasses[kLines] = {};
        int32_t depth = 0;   // 1/65536 of a sample
        float turnSin = 0.0f, turnCos = 1.0f;
        int32_t damp = 0, bassPole = 0;
        int32_t gains[kLines] = {}, bassGains[kLines] = {};
        uint16_t taps[2][kTaps] = {};
        int32_t out = 0;
        int32_t early = 0; // 1/256
    };
    struct Pass
    {
        uint16_t start, length, place;
    };

    void runBlock(const Goal& goal, int16_t* left, int16_t* right);
    void runTank(const Goal& goal, const int16_t* left, const int16_t* right, int32_t* outLeft, int32_t* outRight);
    void runGated(const Goal& goal, int16_t* left, int16_t* right, int32_t* outLeft, int32_t* outRight);
    void smear(const Goal& goal, int side, int16_t* data);
    const int16_t* fetch(const int16_t* line, uint32_t mask, uint32_t from, int count, uint32_t* buffer) const;
    void runTankPass(const Goal& goal, int line, int16_t* data);
    void begin();

    Goal goals[2], running;
    volatile uint8_t current = 0;
    volatile uint8_t changes = 0;
    uint8_t seenChanges = 0;
    bool isLeaving = false, isNew = false;
    int toClear = kExternalSamples; // from the end of the memory
    int16_t *pre[2] = {}, *lines[kLines] = {}, *tankPasses[kLines] = {};
    uint32_t place = 0;       // in all the long lines
    uint32_t written = 0;     // all bits that went into them in this block
    uint32_t quietBlocks = 0; // in a row
    Pass passes[2][kPasses] = {};
    int32_t cutLow[2] = {}, cutHigh[2] = {};
    int32_t dampStates[kLines] = {}, bassStates[kLines] = {};
    int32_t delays[kLines] = {}; // now, 1/65536 of a sample
    float waveSin = 0.0f, waveCos = 1.0f;
    int16_t halfIn[2][8] = {}, halfOut[2][4] = {};
    alignas(4) int16_t passMemory[kPassSamples] = {};
};

#endif /* LIBS_AUDIO_STUDIO_REVERB_H_ */
