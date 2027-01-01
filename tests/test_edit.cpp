// Copy, paste, undo and song arrangement with the real sequencer, file manager and song editor.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "VoiceStreamManager.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtSequencer.h"
#include "songEditor/songEditor.h"
#include <cstdio>

strMtProject mtProject;
static uint32_t& now = fakeTimer.now;

struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

using Step = Sequencer::strPattern::strTrack::strStep;
static Step& at(int track, int step) { return sequencer.getActualPattern()->track[track].step[step]; }

static void start(const char* title)
{
    printf("%s\n", title);
    now += 5000;
    newFileManager.init(new FakeFileSystem, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    newFileManager.clearUndoHistory();
    mtProject.values.lastUsedInstrument = 5;
}

static void select(int step, int track) { sequencer.setSelection(step, track, step, track); }

static void copyPaste(int fromStep, int fromTrack, int toStep, int toTrack, int elements)
{
    sequencer.setCopySelection(fromStep, fromTrack, fromStep, fromTrack);
    sequencer.copyToBuffer();
    sequencer.setPasteSelection(toStep, toTrack, toStep, toTrack);
    sequencer.pasteFromBuffer(elements);
}

static void fill(Step& s, int note, int instrument, int fx, int volume)
{
    s.note = note;
    s.instrument = instrument;
    s.fx[0].type = fx;
    s.fx[0].value = fx;
    s.volume = volume;
}

int main()
{
    elapsedMillis::init(&fakeTimer);

    start("Partial paste leaves the rest of the step (33)");
    fill(at(0, 0), 60, 3, 7, 50);
    fill(at(0, 1), 40, 9, 11, 80);
    copyPaste(0, 0, 1, 0, Sequencer::ELEMENTS_NOTES);
    CHECK(at(0, 1).note == 60 && at(0, 1).instrument == 9);
    CHECK(at(0, 1).fx[0].type == 11 && at(0, 1).volume == 80);
    copyPaste(0, 0, 1, 0, Sequencer::ELEMENTS_INSTRUMENTS);
    CHECK(at(0, 1).note == 60 && at(0, 1).instrument == 3 && at(0, 1).fx[0].type == 11);
    copyPaste(0, 0, 1, 0, Sequencer::ELEMENTS_FX1);
    CHECK(at(0, 1).fx[0].type == 7 && at(0, 1).volume == 80 && at(0, 1).note == 60);
    copyPaste(5, 0, 1, 0, Sequencer::ELEMENTS_INSTRUMENTS); // empty source
    CHECK(at(0, 1).instrument == 3);
    copyPaste(0, 0, 6, 0, Sequencer::ELEMENTS_NOTES); // empty target
    CHECK(at(0, 6).note == 60 && at(0, 6).instrument == 5 && at(0, 6).fx[0].type == 0);
    fill(at(0, 2), 40, 9, 11, 80);
    copyPaste(5, 0, 2, 0, Sequencer::ELEMENTS_ALL_NO_PREFERENCES);
    CHECK(at(0, 2).isNoteEmpty() && at(0, 2).fx[0].type == 0 && at(0, 2).volume == -1);

    start("Notes pasted to a MIDI track (37)");
    fill(at(0, 0), 60, 3, 0, 50);
    copyPaste(0, 0, 0, 8, Sequencer::ELEMENTS_ALL_NO_PREFERENCES);
    CHECK(at(8, 0).note == 60 && at(8, 0).instrument == MIDI_INSTRUMENTS_START_IDX);
    mtProject.values.lastUsedInstrument = MIDI_INSTRUMENTS_START_IDX + 4;
    sequencer.rememberMidiInstrument();
    mtProject.values.lastUsedInstrument = 5;
    sequencer.rememberMidiInstrument();
    copyPaste(0, 0, 0, 8, Sequencer::ELEMENTS_ALL_NO_PREFERENCES);
    CHECK(at(8, 0).instrument == MIDI_INSTRUMENTS_START_IDX + 4);
    copyPaste(5, 0, 1, 8, Sequencer::ELEMENTS_ALL_NO_PREFERENCES);
    CHECK(at(8, 1).isNoteEmpty() && at(8, 1).instrument == 0);

    start("One turn of the wheel is one undo step (35)");
    fill(at(0, 0), 40, 3, 0, 50);
    fill(at(0, 1), 40, 3, 0, 50);
    select(0, 0);
    for (int i = 0; i < 25; i++, now += 50)
        sequencer.changeSelectionNote(1);
    CHECK(at(0, 0).note == 65);
    now += 1500;
    sequencer.changeSelectionNote(1); // a new turn
    select(1, 0);
    sequencer.changeSelectionNote(1); // another step
    sequencer.changeSelectionVolume(5); // another kind
    newFileManager.undoPattern();
    CHECK(at(0, 1).volume == 50 && at(0, 1).note == 41);
    newFileManager.undoPattern();
    CHECK(at(0, 1).note == 40 && at(0, 0).note == 66);
    newFileManager.undoPattern();
    CHECK(at(0, 0).note == 65);
    newFileManager.undoPattern();
    CHECK(at(0, 0).note == 40);
    newFileManager.redoPattern();
    CHECK(at(0, 0).note == 65);
    select(0, 0);
    sequencer.changeSelectionNote(1); // straight after redo: its own step
    newFileManager.undoPattern();
    CHECK(at(0, 0).note == 65);

    start("Pasting pattern numbers (38)");
    uint8_t* playlist = mtProject.song.playlist;
    const uint8_t song[] = { 1, 2, 3, 1, 1, 0 };
    memcpy(playlist, song, sizeof(song));
    songEditor.songLength = songEditor.songPlayerData.songLength = 5;
    songEditor.lastSongListPos = -1;
    songEditor.copiedPatterns[0] = 2;
    songEditor.copiedPatterns[1] = 3;
    songEditor.copiedPatternsCount = 2;
    songEditor.selectedSongPosition = 3;
    songEditor.pastePatternNumbers();
    CHECK(playlist[2] == 3 && playlist[3] == 2 && playlist[4] == 3 && playlist[5] == 0);
    CHECK(songEditor.undoPastePatternNumbers());
    CHECK(!memcmp(playlist, song, sizeof(song)));
    CHECK(!songEditor.undoPastePatternNumbers());
    songEditor.selectedSongPosition = 4; // only one slot left
    songEditor.pastePatternNumbers();
    CHECK(playlist[3] == 1 && playlist[4] == 2 && playlist[5] == 0);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
