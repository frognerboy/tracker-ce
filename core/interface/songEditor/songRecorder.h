#ifndef INTERFACE_SONGRECORDER_H_
#define INTERFACE_SONGRECORDER_H_

#include "songTake.h"

// Plays patterns from the pads on the Song screen and makes a song of it. The song of the project
// stays as it is until the take is kept.
class SongRecorder
{
  public:
    enum Stage : uint8_t
    {
        kOff,
        kReady, // nothing plays yet
        kRecording,
        kReview
    };
    Stage getStage() const { return stage; }

    void open();
    void update();
    void close(); // the screen goes away

    void onPad(uint8_t pad, uint8_t state);
    void changeSwap(int step);
    void changePads();
    void startOrStop();
    void listen();
    void keep(bool isAdded); // behind the song, or in its place
    void redo();
    void cancel();

    // The song as it was before the last take that was kept
    bool undo();
    void forgetUndo() { hasUndo = false; }

  private:
    void show();
    void showSong();
    void lightUpPads();
    void finishTake();
    void stopPlaying();
    bool goToPattern(uint8_t pattern);
    void leaveMadePatterns();
    void leave();

    SongTake take;
    uint8_t shown[SONG_MAX];
    int shownCount = 0;
    int seenEvents = 0;
    uint8_t songBefore[SONG_MAX];
    bool hasUndo = false;
    bool isBlinkOn = false;
    bool isListening = false;
    Stage stage = kOff;
    uint8_t swap = 0; // Sequencer::LaunchAt
    uint8_t firstPad = 0; // the pattern of the first pad, from 0
    uint8_t seenPattern = 0, seenLaunch = 0;
    elapsedMillis sinceRefresh;
};

extern SongRecorder songRecorder;

#endif /* INTERFACE_SONGRECORDER_H_ */
