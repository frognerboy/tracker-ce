#ifndef INTERFACE_PATTERNEDITOR_RESAMPLE_H_
#define INTERFACE_PATTERNEDITOR_RESAMPLE_H_

#include "mtSequencer.h"
#include "mtStructs.h"

// Records the selected steps of a track, puts the recording into a free instrument and lets it be
// compared with the original before anything is kept. Until Keep the pattern on the card and the
// undo history know nothing of it.
class Resample
{
  public:
    enum Sound : uint8_t
    {
        kDry,     // the instrument with its own settings; its sends stay sends
        kTape,    // with Saturation, Tape and Wobble
        kEffects, // with Reverb and Delay
        kAll,     // with everything that is on Master
        kSoundsCount
    };
    enum Stage : uint8_t
    {
        kOff,
        kChoose,
        kRecord,
        kLoad,
        kCompare,
        kRemove
    };

    void open();
    // File operations that belong to it. true: this one did.
    bool handleStatus(uint8_t status);
    // The screen goes away while it is open: everything as it was
    void abort();
    Stage getStage() const { return stage; }

    void changeSound(int step);
    void changeTail();
    void changeCompany();
    void record();
    void compare(bool isNew);
    void togglePlay();
    void keep();
    void cancel();
    void redo(); // the same steps with other settings

    // The volume for the instrument, and what the recording is multiplied by, so that it comes back as
    // loud as it was recorded on this track
    static void matchLevel(int track, uint8_t& volume, float& gain);
    static void makeName(const char* original, int number, char* name);

  private:
    static constexpr int kSteps = 128;

    Sequencer::strPattern::strTrack::strStep& at(int track, int step);
    void setMaster(bool isRecording);
    void saveSteps();
    void writeSteps(bool isNew);
    void play();
    void finish();
    void show();

    Stage stage = kOff;
    Sound sound = kDry;
    bool isRingingOut = false;
    bool isRedoing = false;
    bool isNew = false;   // what the pattern in memory is now
    bool isInMix = false; // the other tracks are heard, too, while comparing
    uint8_t clockIn = 0;
    int slot = 0, source = 0;
    int firstStep = 0, lastStep = 0, firstTrack = 0, lastTrack = 0;
    uint8_t volume = 0;
    char name[SAMPLE_NAME_SIZE] = "";
};

extern Resample resample;

#endif
