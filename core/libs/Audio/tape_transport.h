#ifndef LIBS_AUDIO_TAPE_TRANSPORT_H_
#define LIBS_AUDIO_TAPE_TRANSPORT_H_

#include <stdint.h>

// The motor of the tape: pitch of the voices, never a delay line. A note starts exactly when the
// sequencer plays it, whatever the speed.
class TapeTransport
{
  public:
    static constexpr uint8_t kMaxWobble = 100;

    // Wow and flutter, the same for all voices
    static void setWobble(uint8_t amount);
    static void nextBlock();
    static float getWobble() { return wobble; }

    // One voice: varispeed and tape stop
    void setVarispeed(float semitones);
    void setStop(float seconds); // to come to a halt; 0 = run again
    bool isMoving() const { return speed != 1.0f || target != 1.0f || run != 1.0f || isStopping; }

    // Speed for the next block
    float next();
    // A tape gets quieter in the end when it stops.
    float getGain() const { return run < 0.25f ? run * 4.0f : 1.0f; }

  private:
    static volatile float depth;
    static float wobble;
    static float wow, flutter1, flutter2, drift;
    static uint32_t seed;

    float speed = 1.0f;
    volatile float target = 1.0f;
    float run = 1.0f; // 1 = running, 0 = stopped
    volatile float stopStep = 0.0f;
    volatile bool isStopping = false;
};

#endif /* LIBS_AUDIO_TAPE_TRANSPORT_H_ */
