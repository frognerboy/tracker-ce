#ifndef LIBS_AUDIO_TAPE_H_
#define LIBS_AUDIO_TAPE_H_

#include "mtStructs.h"
#include "stdint.h"

// One channel of analog tape for the master: record equaliser, magnetic hysteresis at twice the
// sample rate, playback equaliser and the low bump of the playback head. The Tape Machine effect
// for the Sample Editor is the more exact version of the same model.
class Tape
{
  public:
    static bool isTape(SaturationType type)
    {
        return type >= SaturationType::kTapeLight && type <= SaturationType::kTapeHeavy;
    }

    void process(int16_t* dst, const int32_t* src, SaturationType type);
    void reset() { *this = Tape(); }

    // After the input stops the bump still has something to say.
    bool isRinging() const { return blocksToRing > 0; }

  private:
    static constexpr int kRingBlocks = 60; // 0.17 s

    float upA[3] = {}, upB[3] = {}; // half-band filters
    float downA[3] = {}, downB[3] = {};
    float emphasis = 0, deemphasis = 0, top = 0;
    float bump1 = 0, bump2 = 0;
    float field = 0, irreversible = 0;
    int blocksToRing = 0;
};

#endif /* LIBS_AUDIO_TAPE_H_ */
