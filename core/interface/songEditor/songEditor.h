#ifndef INTERFACE_SONGEDITOR_H_
#define INTERFACE_SONGEDITOR_H_

#include "core/modulesBase.h"

#include "mtStructs.h"

typedef enum
{
    iconPlay,
    iconLoop,
    iconPerformance,
} icon_t;

typedef enum
{
    playerUp,
    playerDown,
    playerLeft,
    playerRight,
    playerHome,
} player_direction_t;

typedef enum
{
    selDirNone = 0x00U,
    selDirLeft = 0x01U,
    selDirRight = 0x02U,
    selDirUp = 0x04U,
    selDirDown = 0x08U,

} select_direction_t;

class cSongEditor : public ModuleBase
{

  public:
    virtual void update();
    virtual void start(uint32_t options);
    virtual void stop();

    virtual void initDisplayControls();
    virtual void destroyDisplayControls() {}

    cSongEditor() {}
    virtual ~cSongEditor() {}

    void showDefaultScreen();

    void activateLabelsBorder();

    void showTempoValue();
    void refreshTempoField();
    void refreshAddSlotLabel(bool isButtonPressed);

    localList_t patternsList;

    strFrameData frameData;
    strLabelData doubleArrowRed;
    strLabelData labelDataRed;

    hControl label[8] = { -1 };
    hControl barControl = -1;
    hControl songPlayerControl = -1;

    hControl frameControl = -1;
    hControl bgLabel;

    uint8_t lastSelectedPlace = 1;
    uint8_t selectedPlace = 0;

    void setDefaultScreenFunct();

    void changeSongPositionSelection(int16_t value);
    void goToSongTop();
    void changeSelectedPlayListPattern(int value);

    void readSong();

    void changeGlobalTempo(float value);
    void setDefaultGlobalTempo();

    //--------------------------------------------------------------

    void refreshButtonsLabels();

    uint8_t playButtonsState;

    //--------------------------------------------------------------
    // patterns
    void refreshPatternsList(const uint8_t* patterns = mtProject.song.playlist);
    void cleanPatternsListResources();

    // For the song recorder: another list than the song, and the keys under the screen
    void showList(const uint8_t* patterns, int count, int position);
    void showRecorderLabels(const char* const top[8], const char* const bottom[8]);

    //--------------------------------------------------------------
    // Which steps of its pattern a slot plays (fSongPart.cpp)
    static SongPart getPart(int slot); // all of it, when there is none
    static bool setPart(int slot, const SongPart& part); // false: there are too many
    char* addPartToName(int slot, char* name);
    bool isPartScreen = false;
    void openPartScreen();
    void closePartScreen();
    void showPartScreen();
    void setPartScreenFunct();
    void updatePartScreen();
    void selectPartPlace(int place); // 0 = the first step, 1 = the last one
    void changePart(int value);
    void changePartSlot(int value);
    void playWholePattern();
    void writePart(int slot, char* text, size_t size); // empty: all of it
    void openPerform(); // for the settings of this slot
    void clearPerform();
    void forgetUndo(); // of the slots
    bool isPartKeyShown() const;
    void showPartKey();
    int partPlace = 0;
    int partLastStep = 0; // of the pattern
    int partSlot = -1, partPattern = 0; // what is on the screen
    uint8_t editModeBeforePart = 0;
    char partText[4][12] = {};

    uint16_t songLength = 1;
    uint8_t selectedSongPosition = 0;

    //--------------------------------------------------------------
    //  global params
    char globalTempoVal[10];
    char patternLengthVal[6];

    //--------------------------------------------------------------

    void showIcon(icon_t iconType, uint8_t position);
    void hideIcon();
    void handleEntryIcon();
    //--------------------------------------------------------------

    void switchToNewPattern();

    uint8_t exitOnButtonRelease;
    bool pressedSongButton = false;

    player_data_t songPlayerData;
    uint32_t* patternBitmask;

    void refreshSongPlayerControl();
    void refreshSongPlayerSelectedSlot();
    void startSongPlayer();
    void stopSongPlayer();
    void refreshSongPlayer(uint8_t source);
    void onMaxTracksChanged(uint8_t maxTracks);

    void stopPlayingSelection();

    void walkOnSongPlayer(player_direction_t dir);
    void selectSpecificTrack(uint8_t track, uint8_t songPosition);
    void selectSongPosition(uint8_t songPosition);

    elapsedMillis songPlayerRefreshTimer;

    song_selection_t copyCurrentData;
    uint8_t isSomethingCopied = 0;

    // The pattern numbers of the last copy, and what the last paste of them replaced.
    uint8_t copiedPatterns[SONG_MAX];
    uint8_t copiedPatternsCount = 0;
    uint8_t replacedPatterns[SONG_MAX];
    uint8_t replacedPatternsStart = 0;
    uint8_t replacedPatternsCount = 0;
    void setSongPatterns(uint8_t start,
                         const uint8_t* patterns,
                         const SongPart* parts,
                         uint8_t count);
    void pastePatternNumbers();
    bool undoPastePatternNumbers();
    uint8_t isCopyingInProgress = 0;
    uint8_t copyElementMax;
    uint8_t currentCopyElement;
    uint8_t currSelDirection;
    uint8_t currSelDirection2;

    uint8_t isBusy = 0;

    uint8_t isDeletingInProgress = 0;
    uint8_t deleteElementMax;
    uint8_t currentDeleteElement;

    void tapTempo_tap();
    void tapTempo_update();
    void tapTempo_end();
    bool tapTempo_still_going();
    void tapTempo_set(float value);

    // GREEN/RED EDIT MODE
    uint8_t editMode;
    void refreshEditMode();
    int16_t lastSongListPos = -1;
    void lightUpPadBoard();

  private:
    uint8_t tapTempoCount = 0;
    char tapText[12] = { 0 };
    bool tapTempoActive = 0;
    float tapTempoSum = 0.0;
    elapsedMillis tapTempoTimer = 0;

    char** patternNames = nullptr;
    static constexpr char kEmptyPatternNameText[2] = "";
};

extern cSongEditor songEditor;

void cbkSongPlaybackModeToggle(void);

#endif /* INTERFACE_SONGEDITOR_H_ */
