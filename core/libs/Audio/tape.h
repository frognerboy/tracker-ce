#ifndef LIBS_AUDIO_TAPE_H_
#define LIBS_AUDIO_TAPE_H_

#include "mtStructs.h"
#include "stdint.h"

// One channel of analog tape for the master: record equaliser, magnetic hysteresis at twice the
// sample rate, playback equaliser and the low bump of the playback head. The Tape Machine effect
// for the Sample Editor is the more exact version of the same model.
// It adds no delay to the sound, and takes no time while its amount is 0.
class Tape
{
  public:
    static constexpr uint8_t kMaxAmount = 100;

    // 0 = off. From the open sound of a fast tape to one that is pushed hard. Takes effect within
    // 0.15 s, so that turning the knob does not click.
    void setAmount(uint8_t amount) { target = amount < kMaxAmount ? amount : kMaxAmount; }
    bool isOn() const { return target != 0 || amount != 0; }

    void process(int16_t* dst, const int32_t* src);

    // After the input stops the bump still has something to say.
    bool isRinging() const { return isOn() && state.blocksToRing > 0; }

  private:
    static constexpr int kRingBlocks = 60; // 0.17 s

    struct Machine
    {
        float drive; // full scale to field, includes 1 / 32768
        // Back to 1.5 dB below what went in, which leaves room for the bump. Includes 32768
        float makeup;
        float emphasisA, emphasisGain, deemphasisScale;
        float top;
        float bumpG, bumpD, bumpGain;
    };
    static const Machine kMachines[4]; // at 0, 1/3, 2/3 and all of the amount

    struct State
    {
        float upA[3] = {}, upB[3] = {}; // half-band filters
        float downA[3] = {}, downB[3] = {};
        float emphasis = 0, deemphasis = 0, top = 0;
        float bump1 = 0, bump2 = 0;
        float field = 0, irreversible = 0;
        int blocksToRing = 0;
    } state;

    void moveTo(uint8_t newAmount);

    Machine machine = {};
    uint8_t amount = 0; // what is heard now
    volatile uint8_t target = 0;
};

#endif /* LIBS_AUDIO_TAPE_H_ */
