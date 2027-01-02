#ifndef INTERFACE_SAMPLEIMPORTER_FILEPADS_H_
#define INTERFACE_SAMPLEIMPORTER_FILEPADS_H_

#include "Platform.h"
#include "elapsedMillis.h"
#include <stdint.h>

// Plays the file that the cursor is on with the pads. Its beginning is read into the memory that
// previews from the card use, a piece at a time while nothing else has to be done, so that it is there
// when a pad is hit. If it is not there yet, just enough of it is read then.
class FilePads
{
  public:
    static constexpr int kPads = 48;

    // The cursor has moved. Empty: it is not on a file. Pads that are held play the new one.
    void setFile(const char* path);
    void press(uint8_t pad);
    bool release(uint8_t pad); // false when it was not pressed here
    void releaseAll();
    // Something else is about to use the memory.
    void forget();
    // mayRead: the card and the memory are not in use for something else.
    void update(bool mayRead);

  private:
    enum State
    {
        kNothing, // or not a file that can be played
        kWaiting, // to be read
        kReading,
        kReady
    };

    bool open();
    bool readPiece();
    void finish();
    void readUpTo(uint32_t frames);
    void play(uint8_t pad);
    void addFrame(int16_t left, int16_t right);
    void store(int16_t left, int16_t right);

    char path[256] = {};
    State state = kNothing;
    elapsedMillis sinceMove;
    FileSystem::FileHandle file = nullptr;
    uint64_t heldPads = 0;

    // Of the file
    uint32_t dataStart = 0;
    uint32_t framesInFile = 0, framesRead = 0;
    uint32_t rate = 44100;
    uint8_t channels = 1, bytes = 2; // of one sample
    bool isFloat = false;
    uint32_t toRight = 0; // bytes; 0 = the sides are not apart
    int tune = 0;         // semitones

    // Of the memory
    uint32_t length = 0, ready = 0; // frames
    bool isStereo = false;

    // For another rate than 44.1 kHz
    uint64_t position = 0, step = 0; // in frames of the file, 32 bits behind the point
    uint32_t framesSeen = 0;
    int16_t around[2][4] = {};
};

#endif /* INTERFACE_SAMPLEIMPORTER_FILEPADS_H_ */
