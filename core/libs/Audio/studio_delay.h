#ifndef LIBS_AUDIO_STUDIO_DELAY_H_
#define LIBS_AUDIO_STUDIO_DELAY_H_

#include "AudioStream.h"

// The other styles of the master delay: digital, tape and bucket brigade. Two lines, each with its own time.
//
// What comes back goes through a low cut, the filter of the delay, the treble that the medium loses, and its
// saturation, and only then into the line again: every repeat is darker and softer than the one before. The
// saturation leaves quiet sounds as they are, so the feedback cannot run away.
//
// The external memory of the Tracker has no cache, so the lines are read and written in runs of 32 samples, two at
// a time. What was in the lines at the start is never read, so nothing has to be emptied.
class StudioDelay
{
  public:
    enum Style : uint8_t { kDigital, kTape, kBucketBrigade, kStyles };
    static constexpr int kLineLength = 262144;
    static constexpr int kLowCuts = 6;
    static constexpr int kRights = 9;

    struct Settings
    {
        uint8_t style = kDigital;
        uint8_t lowCut = 0; // 0 = off
        uint8_t wow = 0, drive = 0, width = 100; // %
        uint8_t right = 4;   // the time of the right side, as a part of the left one: see getRight()
        uint8_t ducking = 0; // %, by what goes in
    };
    struct Loop // what both kinds of delay have
    {
        uint32_t time = 0; // samples
        float feedback = 0.0f;
        bool isPingpong = false;
    };

    // Before it is used: two lines, one after the other
    void setMemory(int16_t* memory);

    // From the main loop, at any time
    void set(const Settings& settings);
    void setFilter(float hertz);
    void setFreeze(bool isOn) { isFreezing = isOn; }
    bool isFrozen() const { return isFreezing; }

    // While process() is not called: silent, with nothing in the lines
    void restart();

    // From the audio interrupt: one block. Returns false when there is nothing to hear.
    bool process(const int16_t* in, int16_t* left, int16_t* right, const Loop& loop);
    bool isResting() const { return isQuiet; }

    static float getRight(int right);

  private:
    static constexpr int kRun = 32;
    static constexpr int kLeast = 40; // samples of delay
    struct Goal
    {
        uint8_t style = kDigital;
        float lowCut = 0.0f;
        float drive = 0.0f, undrive = 0.0f, makeUp = 1.0f; // of the saturation, 0 = none
        float wow = 0.0f, flutter = 0.0f;                  // samples
        float turns[2][2] = {};                            // sine and cosine of each step of their waves
        float mid = 1.0f, side = 0.0f;
        float right = 1.0f;
        float ducking = 0.0f;
    };
    struct Ramp // from one block to the next
    {
        float now = 0.0f, step = 0.0f, end = 0.0f;
        void begin(float to)
        {
            end = to;
            step = (to - now) * (1.0f / AUDIO_BLOCK_SAMPLES);
        }
    };
    struct Side
    {
        int16_t* line = nullptr;
        float delay = 0.0f; // now, without the wow
        float wow = 0.0f;
        float low = 0.0f, high = 0.0f, tone = 0.0f, tone2 = 0.0f;
    };

    void read(const int16_t* line, float from, float to, float* out) const;
    template<bool isSteady, bool hasTone2, bool hasDrive>
    void write(Side& side, const float* own, const float* other, const float* in, float tone);

    Goal goals[2];
    volatile uint8_t current = 0;
    volatile float filter = 1.0f;
    volatile bool isFreezing = false;
    Side sides[2];
    uint32_t place = 0;
    uint32_t valid = 0; // samples back from there that were written
    uint32_t quietSamples = 0;
    bool isQuiet = true;
    uint32_t written = 0; // all bits
    uint8_t toFadeIn = 2; // blocks
    float waves[2][2] = { { 0.0f, 1.0f }, { 0.0f, 1.0f } };
    float calm = 0.0f; // 1 = no wow, while it is frozen
    float envelope = 0.0f;
    Ramp inputs[2], cross, feedback, frozen, mid, side, output;
};

#endif /* LIBS_AUDIO_STUDIO_DELAY_H_ */
