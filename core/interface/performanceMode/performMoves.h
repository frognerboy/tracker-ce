#ifndef INTERFACE_PERFORMANCEMODE_PERFORMMOVES_H_
#define INTERFACE_PERFORMANCEMODE_PERFORMMOVES_H_

#include "mtSequencer.h"
#include "performanceMode/songPerform.h"

// What Performance does to the tracks 1 to 8, written into the steps of the tracks 9 to 16: what is in
// track 9 works on track 1, and so on. A move is a step effect with a type from kFirstType on, which
// older firmware does nothing with. It lasts until the next move of the same effect, or until the pattern
// begins again.
class PerformMoves
{
  public:
    using Pattern = Sequencer::strPattern;
    using Step = Pattern::strTrack::strStep;
    static constexpr uint8_t kFirstType = 64; // and the number that the effect has in files
    static constexpr uint8_t kOff = 128;      // the value 0
    static bool isMove(uint8_t type) { return type >= kFirstType; }
    static const char* getName(uint8_t type);
    static int find(const Step& step, uint8_t type); // the slot, or -1

    // For the sequencer, once all tracks are at a step and before it is played
    void init();
    void play(bool isBeginning);
    void end(); // all that still lasts

    // From the main loop
    bool isRecording() const { return isArmed; }
    void startRecording(); // says why if it cannot
    void stopRecording();
    void update();
    bool isLasting(uint8_t fx, int track) const; // or one that it cannot be on with
    void onEndedByHand(uint8_t fx); // on the tracks that are on, whether it was a move or not

  private:
    void set(uint8_t fx, int track, int value);
    void recordAll(const PerformState& state, int step, bool isNewStep);
    void record(const PerformState& state, int track, int step, bool isNewStep);
    void write(int track, int step, uint8_t fx, int value, bool isAfterOn = false);

    bool isArmed = false, hasMoves = false, isFull = false;
    uint8_t pattern = 0;
    int16_t lastStep = -1;
    PerformState before;
};

extern PerformMoves performMoves;

#endif /* INTERFACE_PERFORMANCEMODE_PERFORMMOVES_H_ */
