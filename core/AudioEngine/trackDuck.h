#ifndef AUDIOENGINE_TRACKDUCK_H_
#define AUDIOENGINE_TRACKDUCK_H_

#include "AudioStream.h"

// Turns tracks down when a track that is a trigger plays a note, and lets them come back.
//
// It only sets the gains that the mixer of the tracks has anyway, once a block and while it works, so it
// costs next to nothing. It has to be updated after the voices and before that mixer: then both hear of a
// note in the same block. The mixer glides from one gain to the next.
class TrackDuck : public AudioStream
{
  public:
    static constexpr int kTracks = 8;
    static constexpr int kTrigger = -1; // as an amount

    TrackDuck()
      : AudioStream(0, nullptr)
    {
        active = true; // although it is connected to nothing
    }

    // From the main loop. amounts: for each track kTrigger, or 0 to 100 %
    void set(const int8_t* amounts, int releaseMs);
    // From a note of a track, in the main loop or the interrupt of the sequencer
    void onNote(int track)
    {
        if (amounts[track] == kTrigger)
        {
            isHit = true;
        }
    }
    float getGain(int track) const { return gains[track]; }

    void update() override;

  protected:
    virtual void setMixers(int track, float gain) = 0;

  private:
    int8_t amounts[kTracks] = {};
    volatile bool isHit = false;
    volatile bool isChanged = false;
    float left = 0.0f; // 1 at the note, 0 when all is as it was
    float step = 1.0f; // for each block
    float gains[kTracks] = { 1, 1, 1, 1, 1, 1, 1, 1 };
};

#endif /* AUDIOENGINE_TRACKDUCK_H_ */
