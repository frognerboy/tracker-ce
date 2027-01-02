#ifndef FILEMANAGER_SONGTAKE_H_
#define FILEMANAGER_SONGTAKE_H_

#include "mtSequencer.h"

// Makes a list for the song of what was played. A pattern that was heard from its beginning to its
// end is a slot of its own. What was put together by going from one pattern to another on the way is
// written into new patterns, as many bars in each as there is room for.
//
// In a new pattern every track is written out in full, so shorter tracks sound as they did.
class SongTake
{
  public:
    static constexpr int kMaxEvents = 1200;
    using Event = Sequencer::PlayedEvent;

    // Reads and writes patterns in the workspace. Only while nothing plays. stepsOfLast: how far the
    // last pass came; it counts when more than half of it was heard.
    void build(const Event* events, int count, int stepsOfLast, void (*onProgress)(int percent));
    // Takes the new patterns out of the project again.
    void removeMade();
    void forget() { count = madeCount = 0; }

    bool isMade(uint8_t pattern) const;

    uint8_t slots[SONG_MAX];
    int count = 0;
    uint8_t made[SONG_MAX];
    int madeCount = 0;
    // Why the end of what was played is missing
    bool isSongFull = false, isOutOfPatterns = false, isCardFailing = false;

  private:
    const Sequencer::strPattern* read(uint8_t pattern);
    void append(const Sequencer::strPattern* from, int step, bool isBeginning);
    using Step = Sequencer::strPattern::strTrack::strStep;
    void findMoves(Step::strFx (&moves)[kSampleTracks][2], int steps) const;
    void addMoves(const Step::strFx (&moves)[kSampleTracks][2], bool isEnding);
    bool flush();
    void addSlot(uint8_t pattern);
    int findFreePattern(const Event* events, int count) const;
    bool isStopped() const { return isSongFull || isOutOfPatterns || isCardFailing; }

    const Event* allEvents = nullptr;
    int allCount = 0;
    int length = 0; // of the new pattern so far
    bool hasTempo = false;
    uint8_t tempo = 0; // of an effect earlier in this pass
    uint8_t cached[3];
    uint8_t nextCache = 0;
};

#endif /* FILEMANAGER_SONGTAKE_H_ */
