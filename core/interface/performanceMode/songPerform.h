#ifndef INTERFACE_PERFORMANCEMODE_SONGPERFORM_H_
#define INTERFACE_PERFORMANCEMODE_SONGPERFORM_H_

#include "mtStructs.h"

#include <elapsedMillis.h>
#include <stdint.h>

class FileSystem;

// What the Performance screen does to the tracks: which of them are on, and the effects with the values
// that are heard. Not the numbers of the rows, so that the song stays as it is when these get new values.
struct PerformState
{
    static constexpr int kMaxFx = 12;

    uint16_t tracks = 0;
    uint8_t fx[kMaxFx] = {}; // from the first place on, 0 = no more
    int8_t value[kMaxFx] = {};

    bool isEmpty() const { return fx[0] == 0; }
    int getCount() const;
    int find(uint8_t wanted) const; // its place, or -1
    void add(uint8_t newFx, int newValue);
    bool operator==(const PerformState& other) const;
};

// The settings that the slots of the song have for Performance. A state is never changed while a slot
// uses it: the slot gets another one. So the sequencer can read them at any time, slots can share one,
// and a list of numbers is enough to remember how the song was.
class SongPerform
{
  public:
    enum List : uint8_t
    {
        kSong,
        kCopied,   // with the pattern numbers of the last copy
        kReplaced, // by the last paste
        kBefore,   // the last take of the song recorder
        kLists
    };
    static constexpr int kMaxStates = 100;

    void init(FileSystem* newFileSystem) { fileSystem = newFileSystem; }

    // Null: the slot, from 0, has none.
    const PerformState* get(int slot) const;
    bool set(int slot, const PerformState& state); // false: there are too many
    void clear();

    // With interrupts off, together with the slots themselves
    void insertSlot(int slot);
    void removeSlot(int slot);

    void remember(List list, int place, int slot, int count);
    void bringBack(List list, int place, int slot, int count);

    // For the sequencer. True when the order of the steps is another one now.
    bool goTo(int slot); // -1: none
    bool hasPlayOrder() const { return isOrderChanged; }
    void letGo() { isLettingGo = true, sinceStop = 0; } // stopped: notes may still fade out
    void endNow();                                      // from the main loop
    void update();

    // Performance takes over what the song does now, or the song goes on with what Performance did.
    PerformState takeOver();
    void handOver(const PerformState& state);
    int getPlayed(uint8_t fx, int track) const; // the value that the track has from the slot, or 0

    static void change(const PerformState& from, const PerformState& to);

    // With the project. Saving does nothing when the file is up to date.
    void load();
    bool saveToWorkspace();
    bool saveToProject();
    void copyFromProject();

  private:
    void noteChange();
    void switchTo(const PerformState& state);
    size_t writeImage();
    bool readImage(size_t size);
    bool save(const char* path);

    FileSystem* fileSystem = nullptr;
    volatile uint32_t version = 1;
    uint32_t playedVersion = 0;
    int playedSlot = -1;
    uint32_t savedVersion = 0;
    PerformState played; // what the tracks have from the song
    elapsedMillis sinceStop;
    bool isUsed = false;
    bool isOrderChanged = false;
    bool isLettingGo = false;
};

extern SongPerform songPerform;

#endif /* INTERFACE_PERFORMANCEMODE_SONGPERFORM_H_ */
