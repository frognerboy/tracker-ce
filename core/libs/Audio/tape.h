#ifndef LIBS_AUDIO_TAPE_H_
#define LIBS_AUDIO_TAPE_H_

#include "AudioStream.h"
#include "stdint.h"

// One channel of analog tape for the master: record equaliser, magnetic hysteresis at twice the
// sample rate, playback equaliser, the losses and the low bump of the heads, and hiss. The Tape
// Machine effect for the Sample Editor is the more exact version of the same model.
//
// The figures behind it: 1 kHz at 2 dB below full scale has 3 % of third harmonic with Drive at 50
// and 15 ips, as Ampex 456 at +6 has in the manual of the UAD ATR-102. The low end follows what Jack
// Endino measured on studio machines, and moves with the speed of the tape. The record equaliser
// has the time constants of AES (30 ips, 17.5 us), IEC (15 ips, 35 us), NAB (7.5 ips, 50 us) and
// chrome cassettes (70 us).
//
// It adds no delay to the sound, and takes no time while its drive is 0.
class Tape
{
  public:
    enum Speed : uint8_t { k30ips, k15ips, k7ips, kCassette, kSpeedsCount };

    enum Type : uint8_t { k456, k900 };

    struct Settings
    {
        uint8_t type = k456;
        int8_t loBias = 0;   // -10 to 10: more fills the lows, and more so the more it is driven
        int8_t hiBias = 0;   // -10 to 10: more is brighter and bends earlier
        int8_t low = 0;      // shelves of the electronics, -10 to 10 for 7 dB either way:
        int8_t high = 0;     // below 250 Hz and above 1.5 kHz
        bool isPre = false;  // the shelves are before the tape and drive it
        bool isLinked = true; // the level stays as it is when it is driven harder
        uint8_t drive = 0;   // 0-100, 0 = no tape at all, 50 = as in the manual
        uint8_t speed = k15ips;
        uint8_t bump = 50;   // 0-100, 0 = level, 50 = like the machine
        int8_t tone = 0;     // -50 dark to 50 bright
        uint8_t mix = 100;   // %
        int8_t output = 0;   // dB
        uint8_t hiss = 0;    // 0-100, 0 = none, 50 = like the machine
    };

    // For all channels. Not from an interrupt. The sound glides to them within 0.3 s.
    static void set(const Settings& settings);

    // Forgets what it has heard and how it was set before, without a fade
    static void restart() { restarts = restarts + 1; }

    bool isOn() const { return goals[current].isOn || isActive; }
    void process(int16_t* dst, const int32_t* src);
    // After the input stops the bump still has something to say, and the hiss goes on for a while.
    bool isRinging() const { return isActive && blocksToRing > 0; }

  private:
    static constexpr int kRingBlocks = 100;         // 0.3 s
    static constexpr int kHissBlocks = 5 * 345;     // 5 s
    static constexpr int kHissFadeBlocks = 345;     // the last of them
    static constexpr int kGlideBlocks = 100;
    static constexpr float kFadeStep = 1.0f / 16.0f;

    struct Machine
    {
        float drive = 1.0f; // full scale to field, includes 1 / 32768
        float level = 1.0f; // of a quiet sound, before / after
        float emphasis = 0.0f;
        float bias = 0.0f;              // leaves some second harmonic
        float wet = 0.0f, dry = 1.0f;   // of what is on the tape
        float topA = 1.0f, topB = 0.0f; // losses of the heads
        float lowG = 0.01f, lowR = 1.4f, bump = 0.0f, lowCut = 0.0f;
        float toneA = 0.1f, toneHigh = 1.0f, toneLow = 0.0f;
        float preLow = 0.0f, preHigh = 0.0f; // shelves, as the share to add
        float postLow = 0.0f, postHigh = 0.0f, postDeep = 0.0f;
        float hiss = 0.0f;
        bool isOn = false;
    };
    static Machine makeMachine(const Settings& settings);

    // Written by the main loop, always the one that is not in use, and then switched over.
    static Machine goals[2];
    static volatile uint8_t current;
    static volatile uint32_t version;
    static volatile uint32_t restarts;

    struct State
    {
        float before = 0;               // of the record equaliser
        float upA[3] = {}, upB[3] = {}; // half-band filters
        float field = 0, irreversible = 0;
        float downA[3] = {}, downB[3] = {};
        float deemphasis = 0, top = 0, topBefore = 0, dc = 0;
        float low1 = 0, low2 = 0, tone = 0;
        float preLow = 0, preHigh = 0;
        float postLow = 0, postHigh = 0, postDeep = 0;
    } state;

    void rest();
    void glide();
    void addHiss(float* sound, float level);

    Machine machine;
    bool isActive = false;
    float fade = 0.0f; // between the plain sound and the tape, when it is switched on or off
    int blocksToRing = 0;
    int blocksToGlide = 0;
    uint32_t seenVersion = 0;
    uint32_t seenRestarts = 0;
    uint32_t seed = (uint32_t)(uintptr_t)this * 2654435761u + 1; // each side has its own hiss
    float hissBefore = 0;
};

#endif /* LIBS_AUDIO_TAPE_H_ */
