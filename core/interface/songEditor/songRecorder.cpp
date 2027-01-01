#include "songEditor/songRecorder.h"
#include "songEditor/songEditor.h"

#include "core/interfacePopups.h"
#include "fileManager.h"
#include "performanceMode/songPerform.h"
#include "mtConfig.h"
#include "mtPadsBacklight.h"

#include <algorithm>
#include <cr_section_macros.h>
#include <cstdio>
#include <cstring>

SongRecorder songRecorder;

// The mark and the parts behind it, as they were with songBefore
__NOINIT(EXTERNAL_RAM) static uint8_t partsBefore[sizeof(strMtValues::songPartsMark) +
                                                  sizeof(strMtValues::songParts)];
static cSongEditor* const SE = &songEditor;

__NOINIT(EXTERNAL_RAM) static SongTake::Event events[SongTake::kMaxEvents];

static void functPad(uint8_t pad, uint8_t state, int16_t) { songRecorder.onPad(pad, state); }
static void functSwap() { songRecorder.changeSwap(1); }
static void functSwapWheel(int16_t value) { songRecorder.changeSwap(value > 0 ? 1 : -1); }
static void functPadRange() { songRecorder.changePads(); }
static void functStartOrStop() { songRecorder.startOrStop(); }
static void functListen() { songRecorder.listen(); }
static void functReplace() { songRecorder.keep(false); }
static void functAdd() { songRecorder.keep(true); }
static void functRedo() { songRecorder.redo(); }
static void functCancel() { songRecorder.cancel(); }

void SongRecorder::open()
{
    if (stage != kOff)
    {
        return;
    }
    const auto state = sequencer.getSeqState();
    if (state == Sequencer::SEQ_STATE_PLAY_PERFORMANCE)
    {
        mtPopups.show(0, "Leave Performance first", 3);
        return;
    }
    if (state == Sequencer::SEQ_STATE_PLAY_SELECTION)
    {
        sequencer.stop();
    }
    // Other patterns take the place of this one in memory.
    newFileManager.saveWorkspacePatternNow(mtProject.values.actualPattern);
    if (newFileManager.isPatternStructChanged(mtProject.values.actualPattern))
    {
        return;
    }

    hasUndo = false;
    take.forget();
    seenEvents = 0;
    shownCount = 0;
    seenPattern = seenLaunch = 0;
    sequencer.startPlayedLog(events, SongTake::kMaxEvents);
    stage = sequencer.isPlay() ? kRecording : kReady;
    show();
}

void SongRecorder::show()
{
    static const char* const kSwaps[] = { "Now", "Next bar", "End" };
    static char padRange[12];

    auto* ip = SE->ip;
    ip->clearAll();

    const char* top[8] = { "", "", "", "", "", "", "", "" };
    const char* bottom[8] = { "", "", "", "", "", "", "", "" };
    if (stage == kReview)
    {
        top[0] = isListening ? "Stop" : "Listen";
        top[3] = "Replace";
        bottom[3] = "Song";
        top[4] = "Add to";
        bottom[4] = "Song";
        top[6] = "Redo";
        top[7] = "Cancel";
        ip->setButtonObj(interfaceButton0, buttonPress, functListen);
        ip->setButtonObj(interfaceButton3, buttonPress, functReplace);
        ip->setButtonObj(interfaceButton4, buttonPress, functAdd);
        ip->setButtonObj(interfaceButton6, buttonPress, functRedo);
        ip->setButtonObj(interfaceButton7, buttonPress, functCancel);
        ip->setButtonObj(interfaceButtonPlay, buttonPress, functListen);
        SE->titleBar->setTitle("The take");
    }
    else
    {
        const bool isReady = stage == kReady;
        snprintf(padRange,
                 sizeof(padRange),
                 mtConfig.general.numberingMode == NumberingMode::kHexadecimal ? "%02X-%02X" : "%d-%d",
                 firstPad + 1,
                 std::min<int>(firstPad + interfacePadsCount, PATTERN_INDEX_MAX));
        top[0] = "Swap";
        bottom[0] = kSwaps[swap];
        top[1] = "Pads";
        bottom[1] = padRange;
        top[6] = "Cancel";
        top[7] = isReady ? "Start" : "Done";
        ip->setButtonObj(interfaceButton0, buttonPress, functSwap);
        ip->setButtonObj(interfaceButton1, buttonPress, functPadRange);
        ip->setButtonObj(interfaceButton6, buttonPress, functCancel);
        ip->setButtonObj(interfaceButton7, buttonPress, functStartOrStop);
        ip->setButtonObj(interfaceButtonPlay, buttonPress, functStartOrStop);
        ip->setPotObj(interfacePot0, functSwapWheel);
        ip->setPadsGlobal(functPad);
        SE->titleBar->setTitle(isReady ? "Press a pad to start" : "Recording the song");
    }
    SE->showRecorderLabels(top, bottom);
    showSong();
    lightUpPads();
}

void SongRecorder::showSong()
{
    if (stage == kReview)
    {
        shownCount = take.count;
        memcpy(shown, take.slots, take.count);
    }
    else if (shownCount == 0)
    {
        shown[shownCount++] = mtProject.values.actualPattern;
    }
    SE->showList(shown,
                 shownCount,
                 isListening ? std::min<int>(mtProject.song.playlistPos, shownCount - 1)
                 : stage == kReview ? 0
                                    : shownCount - 1);
}

void SongRecorder::lightUpPads()
{
    padsBacklight.clearGlobalPads(1, 1, 0);
    if (stage == kReview)
    {
        return;
    }
    for (int pad = 0; pad < interfacePadsCount && firstPad + pad < PATTERN_INDEX_MAX; pad++)
    {
        const int pattern = firstPad + pad + 1;
        const bool isPlaying = pattern == mtProject.values.actualPattern;
        const bool isNext = pattern == sequencer.getLaunchedPattern();
        const bool isUsed = mtProject.values.allPatternsBitmask[pattern - 1] != 0 ||
                            mtProject.values.allPatternsBitmaskMidi[pattern - 1] != 0;
        if (isPlaying || (isNext && isBlinkOn))
        {
            padsBacklight.setBackLayer(1, mtConfig.values.padsLightFront, pad);
        }
        else if (isUsed || isNext)
        {
            padsBacklight.setBackLayer(1, mtConfig.values.padsLightBack, pad);
        }
    }
}

void SongRecorder::update()
{
    if (stage == kOff)
    {
        return;
    }
    if (stage == kReady && sequencer.isPlay())
    {
        stage = kRecording;
        show();
    }
    if (stage == kRecording && !sequencer.isPlay())
    {
        finishTake(); // stopped by the clock of another machine, too
        return;
    }
    if (stage == kReview)
    {
        if (isListening && !sequencer.isPlay())
        {
            stopPlaying();
            show();
        }
        else if (isListening && sinceRefresh > 100)
        {
            sinceRefresh = 0;
            showSong();
        }
        return;
    }

    bool isNew = false;
    const int count = sequencer.getPlayedCount();
    for (; seenEvents < count; seenEvents++)
    {
        const SongTake::Event& event = events[seenEvents];
        // One line for each time that a pattern came up
        if (event.at != 0 && shownCount > 0 && shown[shownCount - 1] == event.pattern)
        {
            continue;
        }
        if (seenEvents == 0)
        {
            shownCount = 0;
        }
        if (shownCount == SONG_MAX)
        {
            // Only what is on the screen: the take itself is made at the end.
            memmove(shown, shown + 1, SONG_MAX - 1);
            shownCount--;
        }
        shown[shownCount++] = event.pattern;
        isNew = true;
    }
    if (count >= SongTake::kMaxEvents)
    {
        mtPopups.show(0, "The take is full", 3);
        finishTake();
        return;
    }
    if (isNew)
    {
        showSong();
    }

    const uint8_t pattern = mtProject.values.actualPattern;
    const uint8_t next = sequencer.getLaunchedPattern();
    const bool isBlinking = next != 0 && sinceRefresh > 120;
    if (pattern != seenPattern || next != seenLaunch || isBlinking)
    {
        isBlinkOn = isBlinking ? !isBlinkOn : true;
        sinceRefresh = 0;
        seenPattern = pattern;
        seenLaunch = next;
        lightUpPads();
    }
}

bool SongRecorder::goToPattern(uint8_t pattern)
{
    if (pattern == mtProject.values.actualPattern)
    {
        return true;
    }
    newFileManager.saveWorkspacePatternNow(mtProject.values.actualPattern);
    if (newFileManager.isPatternStructChanged(mtProject.values.actualPattern))
    {
        return false; // not saved: another one would take its place
    }
    newFileManager.loadWorkspacePatternNow(pattern);
    DISABLE_GLOBAL_INTERRUPTS();
    sequencer.switchRamPatternsNow();
    ENABLE_GLOBAL_INTERRUPTS();
    return true;
}

void SongRecorder::onPad(uint8_t pad, uint8_t state)
{
    if (state != buttonPress || firstPad + pad >= PATTERN_INDEX_MAX)
    {
        return;
    }
    const uint8_t pattern = firstPad + pad + 1;
    if (stage == kReady && !sequencer.isPlay())
    {
        if (goToPattern(pattern))
        {
            sequencer.playPattern();
        }
    }
    else if (stage == kReady || stage == kRecording)
    {
        sequencer.launchPattern(pattern, (Sequencer::LaunchAt)swap);
    }
}

void SongRecorder::changeSwap(int step)
{
    swap = (swap + step + 3) % 3;
    show();
}

void SongRecorder::changePads()
{
    firstPad = firstPad + interfacePadsCount < PATTERN_INDEX_MAX ? firstPad + interfacePadsCount : 0;
    show();
}

void SongRecorder::startOrStop()
{
    if (stage == kReady && !sequencer.isPlay())
    {
        sequencer.playPattern();
        return;
    }
    finishTake();
}

static void showProgress(int percent)
{
    static int shownPercent = 0;
    if (percent < shownPercent || percent >= shownPercent + 5)
    {
        shownPercent = percent;
        mtPopups.changePopupProgress(percent);
        display.processDisplayUpdateImmediate();
    }
}

void SongRecorder::finishTake()
{
    if (sequencer.isPlay())
    {
        sequencer.stop();
    }
    sequencer.stopPlayedLog();

    mtPopups.showProgressPopup("Making the song");
    take.build(events, sequencer.getPlayedCount(), sequencer.getPlayedSteps(), showProgress);
    mtPopups.hideProgressPopup();

    if (take.count == 0)
    {
        take.removeMade();
        mtPopups.show(0, "Nothing was recorded", 3);
        leave();
        return;
    }
    const char* problem = take.isSongFull        ? "The song is full. The end is missing."
                          : take.isOutOfPatterns ? "No free patterns left. The end is missing."
                          : take.isCardFailing   ? "Not all could be written to the card."
                                                 : nullptr;
    if (problem != nullptr)
    {
        mtPopups.show(0, problem, 4);
    }
    stage = kReview;
    show();
}

void SongRecorder::stopPlaying()
{
    if (sequencer.isPlay())
    {
        sequencer.stop();
    }
    newFileManager.setSongToPlay(nullptr);
    isListening = false;
}

void SongRecorder::listen()
{
    if (isListening)
    {
        stopPlaying();
    }
    else
    {
        if (take.count < SONG_MAX)
        {
            take.slots[take.count] = 0;
        }
        newFileManager.setSongToPlay(take.slots);
        sequencer.playSongFromPosition(0);
        isListening = sequencer.isPlay();
        if (!isListening)
        {
            newFileManager.setSongToPlay(nullptr);
        }
    }
    show();
}

void SongRecorder::keep(bool isAdded)
{
    int length = 0;
    while (isAdded && length < SONG_MAX && mtProject.song.playlist[length] != 0)
    {
        length++;
    }
    if (length + take.count > SONG_MAX)
    {
        mtPopups.show(0, "The song has no room for it", 3);
        return;
    }
    stopPlaying();

    memcpy(songBefore, mtProject.song.playlist, SONG_MAX);
    memcpy(partsBefore, mtProject.values.songPartsMark, sizeof(partsBefore));
    songPerform.remember(SongPerform::kBefore, 0, 0, SONG_MAX);
    if (!isAdded)
    {
        mtProject.values.clearSongParts(); // nothing plays now
        songPerform.clear();
    }
    memset(mtProject.song.playlist + length, 0, SONG_MAX - length);
    memcpy(mtProject.song.playlist + length, take.slots, take.count);
    newFileManager.setSongPos(length);
    newFileManager.setProjectStructChanged();

    SE->selectedSongPosition = length;
    SE->editMode = 1; // Undo is there
    leave();
    hasUndo = true;
    mtPopups.show(0, isAdded ? "Added to the song" : "This is the song now", "Undo brings the old one back.", 3);
}

// The patterns that are about to go must not be the one in memory.
void SongRecorder::leaveMadePatterns()
{
    if (take.isMade(mtProject.values.actualPattern))
    {
        const uint8_t* const song = hasUndo ? songBefore : mtProject.song.playlist;
        goToPattern(song[0] != 0 && !take.isMade(song[0]) ? song[0] : 1);
    }
}

void SongRecorder::redo()
{
    stopPlaying();
    leaveMadePatterns();
    take.removeMade();
    stage = kOff;
    open();
    if (stage == kOff)
    {
        leave();
    }
}

void SongRecorder::cancel()
{
    stopPlaying();
    sequencer.stopPlayedLog();
    leaveMadePatterns();
    take.removeMade();
    take.forget();
    leave();
}

bool SongRecorder::undo()
{
    if (!hasUndo)
    {
        return false;
    }
    if (sequencer.isPlay())
    {
        sequencer.stop();
    }
    leaveMadePatterns();
    hasUndo = false;
    memcpy(mtProject.song.playlist, songBefore, SONG_MAX);
    memcpy(mtProject.values.songPartsMark, partsBefore, sizeof(partsBefore));
    songPerform.bringBack(SongPerform::kBefore, 0, 0, SONG_MAX);
    newFileManager.setSongPos(0);
    take.removeMade();
    take.forget();
    newFileManager.setProjectStructChanged();
    SE->selectedSongPosition = 0;
    SE->start(0);
    return true;
}

// Back to the usual Song screen
void SongRecorder::leave()
{
    stage = kOff;
    newFileManager.setSongToPlay(nullptr);
    SE->ip->clearAll();
    padsBacklight.clearGlobalPads(1, 1, 0);
    SE->start(0);
}

// Something else takes the screen, such as a project that is being loaded.
void SongRecorder::close()
{
    hasUndo = false;
    if (stage == kOff)
    {
        return;
    }
    stopPlaying();
    sequencer.stopPlayedLog();
    stage = kOff;
}
