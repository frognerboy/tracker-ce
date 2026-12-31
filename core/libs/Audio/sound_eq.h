#ifndef LIBS_AUDIO_SOUND_EQ_H_
#define LIBS_AUDIO_SOUND_EQ_H_

#include "AudioStream.h"
#include "soundEqParams.h"

// The equaliser of one channel of a voice: low cut and high cut (12 dB per octave), a low shelf at
// 120 Hz, a bell and a high shelf at 7 kHz.
//
// The filters stand in a row and share what they remember: the output of one is the input of the
// next. A flat one is left out and costs nothing, and going from one sound or setting to another
// makes no click, as the memory holds what was heard and not something of the filter.
class SoundEq
{
  public:
    static constexpr int kBands = 5;

    // Can be called from any interrupt or the main loop. Changes glide within 25 ms unless isJump.
    // gain makes up for a difference in loudness, when two settings are compared.
    void set(const SoundEqParams& params, bool isJump, float gain = 1.0f);

    // True when process() has something to do.
    bool isOn() const { return changes != seenChanges || isActive; }

    // Applies the gain of the voice too, in 1 / 65536, so that a boost of a quiet sound has room.
    // src can be the same as dst, or null for silence.
    void process(int16_t* dst, const int16_t* src, int32_t gainFrom, int32_t gainTo);

    // After the sound the filters ring for a moment.
    bool isRinging() const;
    void clear();

    struct Coefs
    {
        float b0, b1, b2, a1, a2;
    };
    static void design(const SoundEqParams& params, int band, Coefs& to);

  private:
    static bool isBandFlat(const SoundEqParams& params, int band);
    void refresh();
    void glide();

    struct Memory
    {
        float last, before;
    };
    struct Level;
    static void store(float& to, float value, Level& level);
    static void store(int16_t& to, float value, Level& level);
    template<typename From, typename To>
    static Memory run(
      const From* from, To* to, const Coefs& coefs, const Memory* row, Level& voiceLevel);

    Memory memory[kBands + 1] = {};
    Coefs coefs[kBands];
    Coefs goals[kBands];
    float gain = 1.0f, gainGoal = 1.0f;
    uint8_t bandsOn = 0;  // bits
    uint8_t bandsFlat = 0; // on their way to flat
    uint8_t blocksToGlide = 0;
    bool isActive = false;

    SoundEqParams wanted = {};
    float wantedGain = 1.0f;
    bool isWantedAtOnce = false;
    volatile uint8_t changes = 0;
    uint8_t seenChanges = 0;
};

// Copies a moment of what goes into one equaliser, so that the main loop can compare settings
// without taking time from the audio.
class SoundEqListener
{
  public:
    static constexpr int kSamples = 8 * AUDIO_BLOCK_SAMPLES;

    static void start(const SoundEq* eq)
    {
        stop();
        listeningTo = eq;
    }
    static void stop()
    {
        listeningTo = nullptr;
        heard = 0;
    }
    static bool isDone() { return listeningTo == nullptr && heard == kSamples; }
    static const int16_t* getSamples() { return samples; }

    // For the audio
    static bool isListeningTo(const SoundEq* eq) { return listeningTo == eq; }
    static void hear(const int16_t* block);

  private:
    static const SoundEq* volatile listeningTo;
    static volatile int heard;
    static int16_t samples[kSamples];
};

#endif /* LIBS_AUDIO_SOUND_EQ_H_ */
