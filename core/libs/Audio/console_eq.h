#ifndef LIBS_AUDIO_CONSOLE_EQ_H_
#define LIBS_AUDIO_CONSOLE_EQ_H_

#include "AudioStream.h"
#include "eq_row.h"

// The equaliser and output stage of a mixing console, for the master. It works on both channels at
// once, so it can treat the middle and the sides apart, their distortion included.
//
// N: broad and coloured, with the frequencies of the Neve 1084 and shelves that dip a little on the
// other side of their corner. The drive is that of a transformer: mostly the low end.
// S: narrower and more exact, after the equalisers of the SSL 4000. The drive reaches further up.
//
// It adds no delay, and takes no time while it is off.
class ConsoleEq
{
  public:
    enum Type : uint8_t { kOff, kN, kS };
    enum Channels { kLeft, kRight, kChannelsCount };
    static constexpr int kGainMax = 32; // half dB
    static constexpr int kLowCuts = 5, kLows = 4, kMids = 6, kHighs = 3;

    struct Channel
    {
        uint8_t lowCut = 0; // 0 = off
        int8_t low = 0, mid = 0, mid2 = 0, high = 0;
        uint8_t lowFreq = 2, midFreq = 1, mid2Freq = 3, highFreq = 1;
        uint8_t drive = 0; // 0-100, 0 = clean
    };
    struct Settings
    {
        uint8_t type = kOff;
        uint8_t colour = 50; // 0 = second harmonic to 100 = third
        int8_t output = 0;   // half dB
        bool isMidSide = false; // channel[0] is the middle and [1] the sides, else both use [0]
        bool isExact = false;   // without the small differences between the two channels
        Channel channel[2];
    };

    // In Hz, for the screen
    static int getLowCut(int type, int index); // index from 1
    static int getLow(int type, int index);
    static int getMid(int type, int index);
    static int getMid2(int type, int index);
    static int getHigh(int type, int index);

    // From the main loop. The sound glides there within 25 ms.
    void set(const Settings& settings);
    // Forgets what it has heard, and is at once as it is set
    void restart() { restarts = restarts + 1; }

    // For the audio: the same answer for both channels of a block
    bool isOn() const { return goals[current].isOn || isActive; }
    // Of any level: what goes over 16 bit is left to what comes after.
    void process(int32_t* left, int32_t* right);
    bool isRinging() const { return isActive && blocksToRing > 0; }

  private:
    static constexpr int kBands = 6;
    static constexpr int kRingBlocks = 100; // 0.3 s

    // The output stage: y = x - low + curve(low * in + offset) / in, so that the highs above pole
    // go around it
    struct Stage
    {
        float in = kNoDrive;
        float offset = 0.0f; // brings the second harmonic
        float pole = 0.5f;
        float level = 1.0f;
        bool isOn = false;
    };
    static constexpr float kNoDrive = 0.2f / 32768.0f;

    struct Goal
    {
        bool isOn = false;
        bool isMidSide = false;
        uint8_t bands[kChannelsCount] = {}; // bits of those that are not flat
        eq::Coefs coefs[kChannelsCount][kBands];
        Stage stage[kChannelsCount];
    };
    static void makeBands(const Settings& settings, const Channel& channel, bool isOther, int index, Goal& goal);
    static Stage makeStage(const Settings& settings, int drive);

    struct Transformer
    {
        float low = 0.0f, dc = 0.0f;
    };
    void start(float left, float right);
    void refresh(bool isAtOnce);
    void setMidSide(bool isWanted);
    void drive(int channel, float* sound, float levelBefore);

    // Written by the main loop, always the one that is not in use, and then switched over
    Goal goals[2];
    volatile uint8_t current = 0;
    volatile uint32_t version = 0;
    volatile uint32_t restarts = 0;
    uint32_t seenVersion = 0, seenRestarts = 0;

    eq::Row<kBands> row[kChannelsCount];
    Stage stage[kChannelsCount];
    Transformer transformer[kChannelsCount];
    int32_t heard[kChannelsCount] = {}; // the last sample
    bool isBridging = false;            // from there to a sound that is not quite the same
    bool isMidSide = false;
    bool isActive = false;
    int blocksToRing = 0;
};

#endif /* LIBS_AUDIO_CONSOLE_EQ_H_ */
