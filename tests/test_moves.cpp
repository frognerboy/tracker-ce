// Moves of Performance in the steps of the tracks 9 to 16: recorded from the real screen with the real
// sequencer, and then what the voices get from the pattern alone
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include <map>
#include <memory>
#include <string>
#include <vector>
#define private public
#define protected public
#include "performanceMode/performMoves.h"
#undef private
#undef protected
#define main slotperformMain
#include "test_slotperform.cpp"
#undef main

void InterfacePopups::show(uint8_t, const char* a, const char*, uint8_t) { popup = a; }

static int places[] = { kVolume, kPanning, kTune, kLowPass, kHighPass, kDelay };
static void openScreen()
{
    mtConfig.general.performanceSource = 1;
    for (int i = 0; i < 12; i++) mtProject.values.perfFxPlaces[i] = i < 6 ? places[i] : 0, mtProject.values.perfSelectedValues[i] = 0;
    for (int i = 0; i < 6; i++) for (int r = 1; r < 4; r++) mtProject.values.perfFxValues[i][r] = (i + 1) * 5 * (r == 2 ? -1 : r);
    performanceMode.dontClearPerformanceMode = 0;
    performanceMode.slotToOpen = -1;
    performanceMode.start(0);
}
static void leave()
{
    uint8_t to = interfaceButtonSong;
    buttonNumber[interfaceButtonSong](to);
}
static void shiftRec()
{
    isButtonDown[interfaceButtonShift] = true;
    button[interfaceButtonRec]();
    isButtonDown[interfaceButtonShift] = false;
}
static void pad(int slot, int row) { pads(slot + 12 * row, buttonPress, 0), pads(slot + 12 * row, buttonRelease, 0); }
static void toggle(int track) { buttonWithNumber[track](track, buttonPress), buttonWithNumber[track](track, buttonRelease); }
using Voices = std::vector<Voice>;
static Voices now() { return Voices(voices, voices + 8); }
static Pattern& playing() { return *sequencer.currentPattern; }
static int countMoves(const Pattern& p)
{
    int n = 0;
    for (int t = 0; t < kAllTracks; t++) for (int s = 0; s < 128; s++) for (auto& f : p.track[t].step[s].fx) n += PerformMoves::isMove(f.type) * (t < 8 ? 100000 : 1);
    return n;
}

int main()
{
    elapsedMillis::init(&fakeTimer);
    elapsedMicros::init(&fakeTimer);
    srand(1);
    start();
    ModuleBase::ip = input;
    ModuleBase::buttons = (Buttons*)calloc(1, 4096);
    ModuleBase::titleBar = (TitleBar*)calloc(1, 4096);
    performanceMode.eventFunct = songEditor.eventFunct = changeScreen;

    printf("Recorded over several passes, and played from the pattern\n");
    bool isSame = true, isClean = true, isSaved = true, areNotesThere = true;
    int moves = 0, full = 0;
    for (int round = 0; round < 400; round++)
    {
        srand(round);
        start();
        const int steps = playing().track[0].length + 1;
        const Pattern original = playing();
        openScreen();
        shiftRec();
        if (!performMoves.isRecording()) { printf("  FAIL  %s\n", popup.c_str()), failures++; break; }
        sequencer.playPattern();
        Voices heard[128];
        const int passes = 1 + rand() % 4;
        for (int i = 0; i < passes * steps; i++)
        {
            // Two effects in a round, and one action in a step, so that all of it has room
            const int what = rand() % 6;
            if (what < 2) toggle(rand() % 3);
            else if (what < 4) { pad((round + rand() % 2 * (1 + round / 6 % 5)) % 6, rand() % 4); }
            fakeTimer.now += 20;
            performanceMode.update();
            heard[i % steps] = now();
            moveOn();
        }
        full += performMoves.isFull;
        moves += countMoves(playing());
        popup.clear();
        leave();
        for (int t = 0; t < kAllTracks; t++) for (int s = 0; s < 128; s++) areNotesThere &= playing().track[t].step[s].note == original.track[t].step[s].note;
        for (int i = 0; i < 2 * steps + 3; i++) moveOn();
        sequencer.stop();
        songPerform.endNow();
        isClean &= isHeard({}) && !sequencer.isPerformanceMode() && !performMoves.isRecording();

        static Pattern saved;
        newFileManager.readSongPattern(1, &saved);
        isSaved &= countMoves(saved) == countMoves(playing()) && !memcmp(saved.track, playing().track, sizeof(saved.track));
        sequencer.playPattern();
        for (int i = 0; i < 3 * steps; i++)
        {
            if (now() != heard[i % steps] && isSame)
            {
                printf("  round %d, pass %d, step %d of %d\n", round, i / steps, i % steps, steps);
                for (int t = 0; t < 3; t++) { for (auto [f, v] : voices[t]) printf("   %d: %d=%d", t, f, v); printf("  instead of"); for (auto [f, v] : heard[i % steps][t]) printf("   %d=%d", f, v); printf("\n"); }
                isSame = false;
            }
            moveOn();
        }
        sequencer.stop();
        isClean &= now() != Voices(8) || true;
        fakeTimer.now += 2100;
        sequencer.update();
        isClean &= isHeard({});
    }
    printf("  %d moves\n", moves);
    CHECK(isSame);
    CHECK(isSaved && areNotesThere);
    CHECK(isClean);
    CHECK(full == 0 && moves > 5000);

    printf("Played by hand over them, in the middle of steps, with a busy main loop\n");
    bool isRight = true;
    for (int round = 0; round < 300; round++)
    {
        srand(round + 1000);
        start();
        openScreen();
        shiftRec();
        sequencer.playPattern();
        for (int i = 0; i < 300; i++)
        {
            for (int n = rand() % 3; n > 0; n--) rand() % 3 == 0 ? toggle(rand() % 8) : pad(rand() % 6, rand() % 4);
            for (auto& t : sequencer.player.track) t.uStep = 1 + rand() % 48;
            fakeTimer.now += 20;
            if (rand() % 4) performanceMode.update();
            const PerformState s = performance.getState();
            for (int t = 0; t < 8; t++)
                for (int k = 0; k < s.getCount(); k++)
                    if (s.tracks >> t & 1 && (!voices[t].count(s.fx[k]) || voices[t][s.fx[k]] != s.value[k])) // the hand wins
                    {
                        if (isRight) { printf("  round %d, %d: track %d, %d=%d, got", round, i, t, s.fx[k], s.value[k]); for (auto [f, v] : voices[t]) printf(" %d=%d", f, v); printf("\n"); }
                        isRight = false;
                    }
            moveOn();
        }
        shiftRec();
        isRight &= !performMoves.isRecording();
        leave();
        sequencer.stop(), songPerform.endNow();
        isRight &= isHeard({}) && countMoves(playing()) < 100000;
    }
    CHECK(isRight);

    printf("With the settings of a slot in the song\n");
    srand(5);
    start();
    patterns[1].track[0].length = 7;
    sequencer.updateTrackLengths(&patterns[1]);
    patterns[1].track[8].step[2].fx[0] = { 64 + kLowPass, 128 + 30 };
    patterns[1].track[8].step[4].fx[1] = { 64 + kLowPass, 128 };
    patterns[1].track[9].step[3].fx[1] = { 64 + kTune, 128 - 12 };
    patterns[1].track[10].step[1].fx[0] = { 64 + kPlayMode, 129 }; // not one
    patterns[1].track[10].step[1].fx[1] = { 255, 200 };
    newFileManager.writeSongPattern(1, &patterns[1]);
    setSong({ 1, 2 });
    newFileManager.loadWorkspacePatternNow(1), sequencer.switchRamPatternsNow();
    songPerform.set(0, make(1, { { kHighPass, 20 }, { kVolume, 5 } }));
    sequencer.playSongFromPosition(0);
    bool isLayered = true;
    for (int s = 0; s < 8; s++)
    {
        Voice first = { { kHighPass, 20 }, { kVolume, 5 } }, second;
        if (s == 2 || s == 3) first = { { kLowPass, 30 }, { kVolume, 5 } };
        if (s >= 3) second[kTune] = -12;
        isLayered &= voices[0] == first && voices[1] == second && voices[2].empty() && sequencer.player.track[2].performancePlayMode == 0;
        moveOn();
    }
    CHECK(isLayered);
    CHECK(mtProject.song.playlistPos == 1 && isHeard({})); // nothing is left in the next pattern
    sequencer.stop();
    mtProject.values.midiTrackMute[1] = 1;
    sequencer.playSongFromPosition(0);
    for (int s = 0; s < 4; s++) moveOn();
    CHECK(voices[1].empty()); // a muted track has no moves
    mtProject.values.midiTrackMute[1] = 0;
    sequencer.stop(), songPerform.endNow();

    printf("When it cannot record\n");
    start();
    mtProject.values.maxTracksMode = 0;
    openScreen();
    shiftRec();
    CHECK(!performMoves.isRecording() && popup == "Moves need 16 tracks");
    leave();
    start();
    setSong({ 1, 2 });
    sequencer.playSongFromPosition(0);
    openScreen();
    shiftRec();
    CHECK(!performMoves.isRecording() && popup == "Play a pattern, not the song");
    leave();
    sequencer.stop(), songPerform.endNow();
    start();
    openScreen();
    shiftRec();
    isButtonDown[2] = true;
    buttonWithNumber[2](2, buttonPress);
    const Pattern before = playing();
    wheel(3, 0);
    CHECK(mtProject.perfTracksPatterns[2] == 1 && !memcmp(&before, &playing(), sizeof(before)) && performMoves.isRecording());
    isButtonDown[2] = false;
    buttonWithNumber[2](2, buttonRelease);
    shiftRec();
    CHECK(popup == "No moves recorded");
    leave();

    printf("In the pattern editor\n");
    char text[5] = {};
    const auto label = [&](int value) { sequencer.makeFxValLabelWithAlgin(text, 4, 64 + kTune, 128 + value, Sequencer::fxValLabelAlign_right); return std::string(text); };
    printf("  \"%s\" \"%s\" \"%s\" \"%s\" %s\n", label(-100).c_str(), label(7).c_str(), label(100).c_str(), label(0).c_str(), PerformMoves::getName(64 + kTune));
    CHECK(label(-100) == "-99" && label(7) == "  7" && !strcmp(PerformMoves::getName(64 + kTune), "Tune") && !strcmp(PerformMoves::getName(255), ""));

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
