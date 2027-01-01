// Slots of the song that play only a part of their pattern
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include <map>
#include <memory>
#include <string>
#include <vector>
#define private public
#define protected public
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtSequencer.h"
#include "core/interfacePopups.h"
#include "songEditor/songEditor.h"
#include "songEditor/songRecorder.h"
#undef private
#undef protected
#include <cstdio>
#include <cstdlib>

strMtProject mtProject;
struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

using Fx = Sequencer::strFxConsts;
using Pattern = Sequencer::strPattern;
static FakeFileSystem* fs;
static std::string popup;
void InterfacePopups::show(uint8_t, const char* a, uint8_t) { popup = a; }
void InterfacePopups::show(uint8_t, const char* a, const char* b, uint8_t) { popup = std::string(a) + " " + b; }

constexpr int kPatterns = 6;
static Pattern patterns[kPatterns + 1];
struct Slot { int pattern, first, last; };

static void start()
{
    fs = new FakeFileSystem;
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    sequencer.player = {};
    sequencer.played = {};
    newFileManager.songToPlay = nullptr;
    memset(mtProject.song.playlist, 0, SONG_MAX);
    for (int n = 1; n <= kPatterns; n++)
    {
        Pattern& p = patterns[n];
        sequencer.clearPattern(&p);
        const int steps = n == 1 ? 128 : 1 + rand() % 64;
        p.track[0].length = steps - 1;
        sequencer.updateTrackLengths(&p);
        for (int t = 0; t < kAllTracks; t++)
            for (int s = 0; s < steps; s++)
                p.track[t].step[s].note = rand() % 100, p.track[t].step[s].instrument = n;
        if (n % 2 && steps > 20) Sequencer::setOwnTrackLength(&p, 3, 5), Sequencer::setOwnTrackLength(&p, 0, 17);
        if (n == 4) Sequencer::setOwnTrackLength(&p, kAllTracks - 1, 1 + steps / 2);
        if (n == 5) p.track[2].step[steps / 2].fx[0] = { Fx::FX_TYPE_BREAK_PATTERN, 0 };
        newFileManager.writeSongPattern(n, &p);
    }
    newFileManager.clearChangeFlags();
    newFileManager.loadWorkspacePatternNow(1), sequencer.switchRamPatternsNow();
}
static void setSong(const std::vector<Slot>& song)
{
    memset(mtProject.song.playlist, 0, SONG_MAX);
    mtProject.values.clearSongParts();
    for (size_t i = 0; i < song.size(); i++)
    {
        mtProject.song.playlist[i] = song[i].pattern;
        mtProject.values.setSongPart(i, song[i].first, song[i].last);
    }
}

using Heard = std::vector<std::pair<int, int>>; // note and instrument of each track
static Heard playStep()
{
    Heard heard;
    for (int t = 0; t < kAllTracks; t++)
    {
        const auto& step = sequencer.currentPattern->track[t].step[sequencer.player.track[t].actual_pos];
        heard.push_back({ step.note, step.instrument });
        if (step.fx[0].type == Fx::FX_TYPE_BREAK_PATTERN) sequencer.player.breakPattern = 1;
    }
    for (int t = 0; t < kAllTracks; t++) sequencer.switchRowStep(t);
    return heard;
}
static std::vector<Heard> listenTo(size_t steps)
{
    std::vector<Heard> heard;
    while (heard.size() < steps && sequencer.isPlay())
    {
        const uint8_t next = newFileManager.getNextSongPattern();
        if (sequencer.isSongMode() && !sequencer.canReuseCurrentPattern(next) && !newFileManager.isPatternReadyOrLoading(next))
            sequencer.loadNextPattern(next);
        for (int i = 0; i < 4; i++) newFileManager.update();
        fakeTimer.now += 100;
        heard.push_back(playStep());
    }
    return heard;
}
// What a slot should sound like
static void addSlot(std::vector<Heard>& all, const Slot& slot)
{
    const Pattern& p = patterns[slot.pattern];
    const int end = p.track[0].length;
    const bool isPart = slot.first <= end && slot.last >= slot.first;
    bool isBroken = false;
    for (int s = isPart ? slot.first : 0; s <= (isPart ? std::min(slot.last, end) : end) && !isBroken; s++)
    {
        Heard heard;
        for (int t = 0; t < kAllTracks; t++)
        {
            const auto& step = p.track[t].step[s % (Sequencer::getTrackLastStep(&p, t) + 1)];
            heard.push_back({ step.note, step.instrument });
            isBroken |= step.fx[0].type == Fx::FX_TYPE_BREAK_PATTERN;
        }
        all.push_back(heard);
    }
}
static std::vector<Heard> expected(const std::vector<Slot>& song, size_t steps, size_t from = 0)
{
    std::vector<Heard> all;
    for (size_t i = from; all.size() < steps; i = (i + 1) % song.size()) addSlot(all, song[i]);
    all.resize(steps);
    return all;
}
static Slot randomSlot()
{
    Slot slot = { 1 + rand() % kPatterns, 0, SongPart::kToEnd };
    const int steps = patterns[slot.pattern].track[0].length + 1;
    if (rand() % 4)
    {
        slot.first = rand() % (steps + 3); // now and then behind the end
        if (rand() % 3) slot.last = slot.first + rand() % 20;
    }
    return slot;
}

int main()
{
    elapsedMillis::init(&fakeTimer);
    elapsedMicros::init(&fakeTimer);

    printf("Songs of random parts, with shorter tracks, breaks and the same pattern twice\n");
    bool isSame = true, isFromTheMiddle = true;
    for (int round = 0; round < 300; round++)
    {
        srand(round);
        start();
        std::vector<Slot> song;
        for (int i = 1 + rand() % 12; i--;) song.push_back(randomSlot());
        setSong(song);
        sequencer.playSongFromPosition(0);
        const auto heard = listenTo(600), wanted = expected(song, 600);
        if (heard != wanted && isSame)
        {
            size_t i = 0;
            while (i < heard.size() && heard[i] == wanted[i]) i++;
            printf("  round %d, step %zu of %zu, slot %d\n", round, i, heard.size(), mtProject.song.playlistPos);
            for (int t = 0; i < heard.size() && t < kAllTracks; t++)
                printf("   track %d: %d/%d, %d/%d\n", t, heard[i][t].first, heard[i][t].second, wanted[i][t].first, wanted[i][t].second);
            for (auto& slot : song) printf("   %d/%d: %d-%d\n", slot.pattern, patterns[slot.pattern].track[0].length + 1, slot.first, slot.last);
        }
        isSame &= heard == wanted;
        sequencer.stop();
        const int from = rand() % song.size();
        sequencer.playSongFromPosition(from);
        isFromTheMiddle &= listenTo(200) == expected(song, 200, from);
        sequencer.stop();
    }
    CHECK(isSame);
    CHECK(isFromTheMiddle);

    printf("One slot over and over, and on with the song\n");
    srand(1);
    start();
    const std::vector<Slot> song = { { 1, 16, 31 }, { 1, 100, 255 }, { 1, 0, 3 } };
    setSong(song);
    mtProject.song.playlistPos = 1;
    sequencer.playSongSlot();
    CHECK(!sequencer.isSongMode() && listenTo(100) == expected({ song[1] }, 100));
    sequencer.stop();
    sequencer.playSongFromPosition(0);
    listenTo(5);
    sequencer.loopCurrentPattern(0);
    listenTo(11);
    CHECK(listenTo(50) == expected({ song[0] }, 50));
    sequencer.continueSong(0);
    listenTo(14);
    CHECK(listenTo(100) == expected(song, 100, 1));
    sequencer.stop();
    sequencer.playPattern();
    CHECK(listenTo(128) == expected({ { 1, 0, 255 } }, 128)); // the Pattern screen plays all of it

    printf("Changes while it plays\n");
    sequencer.stop();
    sequencer.playSongFromPosition(0);
    listenTo(8);
    mtProject.values.setSongPart(0, 16, 19); // already behind it
    CHECK((listenTo(1).size() == 1 && mtProject.song.playlistPos == 1));
    sequencer.stop();
    mtProject.values.setSongPart(0, 16, 19);
    sequencer.playSongFromPosition(0);
    mtProject.values.setSongPart(0, 16, 23);
    listenTo(7);
    CHECK(mtProject.song.playlistPos == 0);
    listenTo(1);
    CHECK(mtProject.song.playlistPos == 1);

    printf("The clock of another machine\n");
    sequencer.stop();
    setSong(song);
    mtProject.song.playlistPos = 0;
    sequencer.handleMidiInStart(false, true);
    CHECK(sequencer.isSongMode() && sequencer.getActualPos() == 16 && listenTo(60) == expected(song, 60));
    sequencer.stop();
    mtProject.song.playlistPos = 0;
    sequencer.hasPendingSongPosition = true;
    sequencer.pendingSongPositionBeats = 21;
    sequencer.handleMidiInStart(true, true);
    CHECK(sequencer.getActualPos() == 16 + 5 % 16);

    printf("Performance mode during the song\n");
    bool isRight = true;
    for (int mode : { Sequencer::PLAYMODE_FORWARD, Sequencer::PLAYMODE_BACKWARD, Sequencer::PLAYMODE_RANDOM })
        for (int length : { -1, 3, 200 })
        {
            sequencer.stop();
            setSong({ { 1, 16, 31 } });
            sequencer.enterPerformanceMode();
            sequencer.player.performance.patternLength = length;
            sequencer.player.track[1].performancePlayMode = mode;
            sequencer.playSongFromPosition(0);
            const int steps = length == 3 ? 4 : 16;
            for (int i = 0; i < 100; i++)
            {
                const int s = i % steps, pos = sequencer.player.track[1].actual_pos;
                if (i >= steps) // the first round begins as Performance mode always has
                {
                    const bool isHere = sequencer.player.track[2].actual_pos == 16 + s &&
                      (mode == Sequencer::PLAYMODE_FORWARD ? pos == 16 + s : mode == Sequencer::PLAYMODE_BACKWARD ? pos == 15 + steps - s : pos >= 16 && pos < 16 + steps);
                    if (!isHere) printf("  mode %d length %d step %d: %d %d\n", mode, length, i, pos, sequencer.player.track[2].actual_pos);
                    isRight &= isHere;
                }
                playStep();
            }
            sequencer.exitPerformanceMode();
        }
    CHECK(isRight);
    sequencer.stop();
    sequencer.player.track[1].performancePlayMode = Sequencer::PLAYMODE_FORWARD;

    printf("The list of the parts, while slots come and go\n");
    bool isList = true;
    for (int round = 0; round < 200; round++)
    {
        srand(round);
        mtProject.values.clearSongParts();
        std::vector<std::pair<int, int>> all(1 + rand() % 60, { 0, 255 });
        for (int i = 0; i < 300; i++)
        {
            const int slot = rand() % all.size();
            switch (rand() % 4)
            {
                case 0:
                    if (all.size() < 90) all.insert(all.begin() + slot, { 0, 255 }), mtProject.values.insertSongPart(slot);
                    break;
                case 1:
                    if (all.size() > 1) all.erase(all.begin() + slot), mtProject.values.removeSongPart(slot);
                    break;
                default:
                    all[slot] = { rand() % 3 * 16, rand() % 2 ? 255 : 63 };
                    isList &= mtProject.values.setSongPart(slot, all[slot].first, all[slot].second);
            }
            for (size_t s = 0; s < all.size() + 3; s++)
            {
                const std::pair<int, int> want = s < all.size() ? all[s] : std::pair<int, int>(0, 255);
                const SongPart part = cSongEditor::getPart(s);
                isList &= part.first == want.first && part.last == want.second;
            }
        }
    }
    CHECK(isList);
    mtProject.values.clearSongParts();
    int room = 0;
    while (mtProject.values.setSongPart(room, 1, 20)) room++;
    CHECK(room == 100 && mtProject.values.setSongPart(99, 2, 30) && mtProject.values.getSongPart(99)->first == 2);
    mtProject.values.insertSongPart(0);
    CHECK(mtProject.values.getSongPart(0) == nullptr && mtProject.values.getSongPart(100)->first == 2);
    mtProject.values.clearSongParts();
    mtProject.values.setSongPart(254, 1, 20);
    mtProject.values.insertSongPart(3); // the last slot falls off
    CHECK(mtProject.values.getSongPart(254) == nullptr && mtProject.values.getSongPart(0) == nullptr);

    printf("What old projects have there\n");
    memset(mtProject.values.songPartsMark, 1, 303);
    CHECK(mtProject.values.getSongPart(0) == nullptr);
    mtProject.values.insertSongPart(0), mtProject.values.removeSongPart(0);
    CHECK(mtProject.values.getSongPart(0) == nullptr && mtProject.values.setSongPart(4, 8, 15));
    for (int i = 0; i < 10; i++) if ((mtProject.values.getSongPart(i) != nullptr) != (i == 4)) failures++;

    printf("The keys on the Song screen\n");
    srand(1);
    start();
    setSong({ { 1, 0, 255 }, { 2, 0, 255 } });
    static InputProcessor* const input = (InputProcessor*)calloc(1, 4096);
    ModuleBase::ip = input;
    static TitleBar* const bar = (TitleBar*)calloc(1, 4096);
    ModuleBase::titleBar = bar;
    songEditor.songLength = 2;
    songEditor.selectedSongPosition = 0;
    songEditor.partLastStep = 127;
    songEditor.partPlace = 0;
    const auto is = [](int first, int last) { const SongPart part = cSongEditor::getPart(0); return part.first == first && part.last == last; };
    songEditor.changePart(16);
    CHECK(is(16, 255) && newFileManager.changesFlags.project);
    songEditor.partPlace = 1;
    songEditor.changePart(-96);
    CHECK(is(16, 31));
    songEditor.changePart(-100);
    CHECK(is(16, 19)); // four steps at least
    songEditor.partPlace = 0;
    songEditor.changePart(5);
    CHECK(is(16, 19));
    char text[12];
    mtConfig.general.numberingMode = NumberingMode::kHexadecimal;
    songEditor.writePart(0, text, sizeof(text));
    CHECK(!strcmp(text, "10-13") && !strcmp(songEditor.addPartToName(0, (char*)"Verse"), "10-13 Verse"));
    mtConfig.general.numberingMode = NumberingMode::kDecimalWithStepsFrom1;
    songEditor.writePart(0, text, sizeof(text));
    CHECK(!strcmp(text, "17-20"));
    songEditor.partPlace = 1;
    songEditor.changePart(500);
    songEditor.writePart(0, text, sizeof(text));
    CHECK(is(16, 255) && !strcmp(text, "17-end"));
    songEditor.partLastStep = 1; // a pattern of two steps
    songEditor.partPlace = 0;
    songEditor.changePart(1);
    CHECK(is(0, 255));
    songEditor.playWholePattern();
    CHECK(mtProject.values.getSongPart(0) == nullptr);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
