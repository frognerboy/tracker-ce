#ifndef LIBS_AUDIO_TAPE_TRANSPORT_H_
#define LIBS_AUDIO_TAPE_TRANSPORT_H_

#include <stdint.h>

// The motor of the tape: pitch of the voices, never a delay line. A note starts exactly when the
// sequencer plays it, whatever the speed.
class TapeTransport
{
  public:
    // Wow and flutter, the same for all voices. 0-100 each, 50 = as in a tape recorder.
    struct Wobble
    {
        uint8_t amount = 0; // of all of it: 25 = a studio machine, 50 = a cassette deck
        uint8_t wow = 50;
        uint8_t wowSpeed = 50;
        uint8_t flutter = 50;
        uint8_t drift = 50; // slow and never the same, also in the wow and the flutter
    };
    static void setWobble(const Wobble& settings);
    static float getWowHz(uint8_t speed);
    static void nextBlock();
    static float getWobble() { return wobble; }

    // One voice: varispeed, a record and tape stop
    void setVarispeed(float semitones);
    // A record that is warped and has its hole beside the middle: the pitch goes up and down once in each
    // turn. 0 = off, 1-3 = more and more of it at 33 1/3, 4-6 at 45 and 7-9 at 78 turns a minute.
    void setRecord(int setting);
    void setStop(float seconds); // to come to a halt; 0 = run again
    bool isMoving() const { return speed != 1.0f || target != 1.0f || run != 1.0f || isStopping ||
                                    recordGoal != 0.0f || recordDepth != 0.0f; }

    // Speed for the next block
    float next();
    // A tape gets quieter in the end when it stops.
    float getGain() const { return run < 0.25f ? run * 4.0f : 1.0f; }

  private:
    // One set is in use while the main loop writes the other.
    struct Depths
    {
        float wow = 0.0f, wowHz = 0.55f, flutter = 0.0f, drift = 0.0f, uneven = 0.0f;
        bool isOn = false;
    };
    static Depths goals[2];
    static volatile uint8_t current;
    static Depths now;

    static float wobble;
    static float wowPhase, flutterPhase1, flutterPhase2;
    static float random[2][2];
    static uint32_t seed;

    // There is one turntable for all voices, so they go up and down together.
    static void turnRecord();
    static volatile float recordHz;
    static float recordPhase, recordCurve;
    static bool isRecordOn; // some voice has asked for it since the last block
    volatile float recordGoal = 0.0f;
    float recordDepth = 0.0f;

    float speed = 1.0f;
    volatile float target = 1.0f;
    float run = 1.0f; // 1 = running, 0 = stopped
    volatile float stopStep = 0.0f;
    volatile bool isStopping = false;
};

#endif /* LIBS_AUDIO_TAPE_TRANSPORT_H_ */
