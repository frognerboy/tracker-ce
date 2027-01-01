// Tracks shorter than the pattern, played by the real sequencer.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include <map>
#include <string>
#define private public
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtSequencer.h"
#undef private
#include <cstdio>

strMtProject mtProject;

struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

static FakeFileSystem* fs;
static Sequencer::strPattern* pattern;
static int patternEnds;
static void countPatternEnd() { patternEnds++; }

static void start(const char* title, int steps)
{
    printf("%s\n", title);
    fs = new FakeFileSystem;
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    sequencer.player.performanceMode = 0;
    sequencer.player.isPlay = 0;
    sequencer.player.selectionMode = sequencer.player.selectionModeLooped = 0;
    sequencer.player.onPatternOrSelectionEnd = countPatternEnd;
    patternEnds = 0;
    pattern = sequencer.getActualPattern();
    sequencer.clearPattern(pattern);
    pattern->track[0].length = steps - 1;
    sequencer.updateTrackLengths(pattern);
}

static int pos(int track) { return sequencer.player.track[track].actual_pos; }

static void step(int count = 1)
{
    while (count--)
        for (int track = 0; track < kAllTracks; track++)
            sequencer.switchRowStep(track);
}

int main()
{
    elapsedMillis::init(&fakeTimer);

    start("Without own lengths every track follows the pattern", 16);
    pattern->track[9].length = 31; // what older firmware left on MIDI tracks
    sequencer.playPattern();
    bool together = true;
    for (int i = 1; i < 100; i++)
    {
        step();
        for (int track = 0; track < kAllTracks; track++)
            together &= pos(track) == i % 16;
    }
    CHECK(together);
    CHECK(patternEnds == 6);

    for (int shortTrack : { 0, 3, kAllTracks - 1 })
    {
        char title[60];
        sprintf(title, "Track %d repeats every 12 steps in a pattern of 16", shortTrack + 1);
        start(title, 16);
        Sequencer::setOwnTrackLength(pattern, shortTrack, 12);
        sequencer.playPattern();
        bool own = true, others = true, position = true;
        for (int i = 1; i < 100; i++)
        {
            step();
            own &= pos(shortTrack) == i % 12;
            position &= sequencer.getActualPos() == i % 16;
            for (int track = 0; track < kAllTracks; track++)
                others &= track == shortTrack || pos(track) == i % 16;
        }
        CHECK(own);
        CHECK(others);
        CHECK(position);
        CHECK(patternEnds == 6);
    }

    start("Starting in the middle, and a break", 16);
    Sequencer::setOwnTrackLength(pattern, 3, 5);
    sequencer.playPattern(12);
    CHECK(pos(0) == 12 && pos(3) == 2);
    sequencer.player.breakPattern = 1;
    step();
    CHECK(pos(0) == 0 && pos(3) == 0 && patternEnds == 1);

    start("Entering Performance mode", 16);
    Sequencer::setOwnTrackLength(pattern, 0, 6);
    Sequencer::setOwnTrackLength(pattern, 3, 12);
    sequencer.enterPerformanceMode();
    CHECK(sequencer.player.performance.trackLength[0] == 5);
    CHECK(sequencer.player.performance.trackLength[3] == 11);
    CHECK(sequencer.player.performance.trackLength[kAllTracks - 1] == 15);

    start("Changing the length of the pattern", 16);
    Sequencer::setOwnTrackLength(pattern, 3, 12);
    Sequencer::setOwnTrackLength(pattern, 0, 6);
    CHECK(sequencer.duplicatePattern());
    CHECK(pattern->track[0].length == 31 && pattern->track[9].length == 31);
    CHECK(Sequencer::getTrackLastStep(pattern, 3) == 11 && Sequencer::getTrackLastStep(pattern, 0) == 5);
    CHECK(sequencer.expandPattern());
    CHECK(pattern->track[0].length == 63 && Sequencer::getTrackLastStep(pattern, 3) == 23);
    CHECK(Sequencer::getTrackLastStep(pattern, 0) == 11);
    CHECK(sequencer.shrinkPattern());
    CHECK(pattern->track[0].length == 31 && Sequencer::getTrackLastStep(pattern, 3) == 11);
    pattern->track[0].length = 7; // shorter than the track
    sequencer.updateTrackLengths(pattern);
    CHECK(Sequencer::getTrackLastStep(pattern, 3) == 7);
    pattern->track[0].length = 31;
    CHECK(Sequencer::getTrackLastStep(pattern, 3) == 11);
    Sequencer::setOwnTrackLength(pattern, 3, 0);
    CHECK(Sequencer::getTrackLastStep(pattern, 3) == 31);

    start("Saving, loading and copying tracks in the song", 16);
    Sequencer::setOwnTrackLength(pattern, 3, 12);
    pattern->track[3].step[0].note = 60;
    newFileManager.setActualPatternStructChanged();
    newFileManager.saveWorkspacePatternNow(1);
    CHECK(!newFileManager.isPatternStructChanged(1));
    char workspace[] = "Workspace";
    newFileManager.copySongTracks(workspace, 1, 2, 3, 5, 1);
    static Sequencer::strPattern loaded;
    CHECK(newFileManager.readPatternFile("Workspace/patterns/pattern_02.mtp", &loaded));
    CHECK(Sequencer::getTrackLastStep(&loaded, 5) == 11 && loaded.track[5].step[0].note == 60);
    CHECK(!Sequencer::hasOwnTrackLength(&loaded, 3));
    newFileManager.deleteTracks(workspace, 2, 5, 1);
    CHECK(newFileManager.readPatternFile("Workspace/patterns/pattern_02.mtp", &loaded));
    CHECK(Sequencer::getTrackLastStep(&loaded, 5) == 15);
    CHECK(newFileManager.readPatternFile("Workspace/patterns/pattern_01.mtp", &loaded));
    CHECK(Sequencer::getTrackLastStep(&loaded, 3) == 11);

    const auto setLength = [](int choice) { sequencer.setPerformancePatternLengthFromFxVal(choice); };
    const auto setPlayMode = [](int mode) {
        for (auto& track : sequencer.player.track)
            track.performancePlayMode = mode;
    };
    for (int choice = 1; choice <= 8; choice++)
        for (int from : { 1, 2, 7, 15 })
        {
            const int length = 1 << (choice - 1), steps = std::min(length, 16);
            bool isRight = true;
            for (bool isBackward : { false, true })
            {
                char title[90];
                sprintf(title, "Performance: length %d after %d steps%s", length, from, isBackward ? ", backward" : "");
                start(title, 16);
                Sequencer::setOwnTrackLength(pattern, 3, 12);
                sequencer.enterPerformanceMode();
                setPlayMode(isBackward ? Sequencer::PLAYMODE_BACKWARD : Sequencer::PLAYMODE_FORWARD);
                sequencer.playPattern();
                step(from);
                setLength(choice);
                int at = from;
                for (int i = 0; i < 70; i++)
                {
                    const int ends = patternEnds;
                    step();
                    at = at + 1 < steps ? at + 1 : 0;
                    for (int track : { 0, 7, kAllTracks - 1 })
                        // Backward it began at the first step and goes on from the last
                        isRight &= pos(track) == (isBackward ? steps == 16 ? (16 - (from + 1 + i) % 16) % 16 : steps - 1 - at : at);
                    isRight &= patternEnds - ends == (at == 0);
                    // The shorter one keeps its own length, and goes with the others when that is longer
                    isRight &= pos(3) < std::min(steps, 12) && (steps >= 12 || pos(3) == pos(0));
                }
                setLength(0);
                // All of the pattern again
                int highest = 0, highestShort = 0;
                for (int i = 0; i < 40; i++)
                {
                    step();
                    highest = std::max(highest, pos(0)), highestShort = std::max(highestShort, pos(3));
                }
                isRight &= highest == 15 && highestShort == 11;
            }
            CHECK(isRight);
        }
    setPlayMode(Sequencer::PLAYMODE_FORWARD);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
