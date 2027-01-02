// The song recorder: what was played from the pads, with swaps on any step, is what the song plays.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include <map>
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
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

using Fx = Sequencer::strFxConsts;
using Pattern = Sequencer::strPattern;
static FakeFileSystem* fs;

// Screen and keys
static std::string top[8], bottom[8], popup;
static std::vector<int> list;
static int position;
static int starts;
// The editor is blank memory here; of its virtual functions only start() is used.
static void startEditor(void*, uint32_t) { starts++; }
static struct Table
{
    void (*functions[64])(void*, uint32_t);
    Table() { for (auto& f : functions) f = startEditor; }
} table;
void cSongEditor::showList(const uint8_t* p, int count, int at) { list.assign(p, p + count), position = at; }
void cSongEditor::showRecorderLabels(const char* const t[8], const char* const b[8])
{
    for (int i = 0; i < 8; i++) top[i] = t[i], bottom[i] = b[i];
}
void InterfacePopups::show(uint8_t, const char* a, uint8_t) { popup = a; }
void InterfacePopups::show(uint8_t, const char* a, const char* b, uint8_t) { popup = std::string(a) + " " + b; }
static void (*keys[256])();
static void (*pads)(uint8_t, uint8_t, int16_t);
void InputProcessor::clearAll() { memset(keys, 0, sizeof(keys)), pads = nullptr; }
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { keys[b] = f; }
void InputProcessor::setPadsGlobal(void (*f)(uint8_t, uint8_t, int16_t)) { pads = f; }
static bool press(int key) { if (!keys[key]) return false; keys[key](); return true; }
static void pad(int pattern) { pads(pattern - 1, buttonPress, 100); }

static void fill(int number, int steps, int kind)
{
    static Pattern p;
    sequencer.clearPattern(&p);
    p.track[0].length = steps - 1;
    sequencer.updateTrackLengths(&p);
    for (int t = 0; t < kAllTracks; t++)
        for (int s = 0; s < steps; s++)
            if (rand() % 3 == 0)
            {
                p.track[t].step[s].note = rand() % 100;
                p.track[t].step[s].instrument = number;
            }
    if (kind & 1) Sequencer::setOwnTrackLength(&p, 3, 5), Sequencer::setOwnTrackLength(&p, 0, 7);
    if (kind & 2) p.track[2].step[steps - 3].fx[0] = { Fx::FX_TYPE_BREAK_PATTERN, 0 };
    if (kind & 4) p.track[5].step[steps / 2].fx[1] = { Fx::FX_TYPE_TEMPO, 90 };
    if (kind & 8) // moves of Performance
        for (int t = 8; t < 16; t++) for (int s = 0; s < steps; s++) if (rand() % 5 == 0) p.track[t].step[s].fx[0] = { (uint8_t)(65 + rand() % 2), (uint8_t)(rand() % 3 ? 100 + rand() % 50 : 128) };
    newFileManager.writeSongPattern(number, &p);
}

static void start(const char* title)
{
    if (title[0]) printf("%s\n", title);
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
    mtProject.values.actualPattern = 1;
    memset(mtProject.song.playlist, 0, SONG_MAX);
    mtProject.song.playlist[0] = 1;
    mtProject.song.playlistPos = 0;
    newFileManager.songToPlay = nullptr;
    songRecorder.stage = SongRecorder::kOff;
    songRecorder.hasUndo = false;
    popup.clear();
    mtConfig.metronome.timeSignatureNumerator = mtConfig.metronome.timeSignatureDenominator = 3; // 16 steps
}
static void load(int number) { newFileManager.loadWorkspacePatternNow(number), sequencer.switchRamPatternsNow(); }

struct Heard
{
    Sequencer::strPattern::strTrack::strStep step[kAllTracks];
    uint8_t lasting[kAllTracks][3];
    float tempo;
    bool operator==(const Heard& other) const { return !memcmp(step, other.step, sizeof(step)) && !memcmp(lasting, other.lasting, sizeof(lasting)) && tempo == other.tempo; }
};
// Plays one step as the audio does, with the effects that matter here, and goes on to the next one
static bool isBeginning = true;
static Heard playStep()
{
    Heard heard;
    static uint8_t lasting[kAllTracks][3];
    if (isBeginning) memset(lasting, 128, sizeof(lasting));
    for (int t = 0; t < kAllTracks; t++)
    {
        heard.step[t] = sequencer.currentPattern->track[t].step[sequencer.player.track[t].actual_pos];
        for (auto& fx : heard.step[t].fx)
        {
            if (fx.type == Fx::FX_TYPE_BREAK_PATTERN) sequencer.player.breakPattern = 1, fx = {};
            if (fx.type >= 65 && fx.type <= 67) lasting[t][fx.type - 65] = fx.value, fx = {};
            if (fx.type == 0) fx = {};
            if (fx.type == Fx::FX_TYPE_TEMPO) sequencer.player.tempoFx.isActive = 1, sequencer.player.tempoFx.tempo = fx.value, fx = {};
        }
    }
    heard.tempo = sequencer.player.tempoFx.isActive ? sequencer.player.tempoFx.tempo : 0;
    memcpy(heard.lasting, lasting, sizeof(lasting));
    for (int t = 0; t < kAllTracks; t++) sequencer.switchRowStep(t);
    isBeginning = sequencer.player.endOfPattern;
    return heard;
}
static void mainLoop(int times = 4)
{
    for (int i = 0; i < times; i++) newFileManager.update();
    fakeTimer.now += 100;
    songRecorder.update();
}

static bool hasEnded;
static std::vector<Heard> listenTo(int steps)
{
    std::vector<Heard> heard;
    hasEnded = false;
    sequencer.setOnSongEnd([] { hasEnded = true; });
    for (int i = 0; i < steps && sequencer.isPlay() && !hasEnded; i++)
    {
        const uint8_t next = newFileManager.getNextSongPattern();
        if (!sequencer.canReuseCurrentPattern(next) && !newFileManager.isPatternReadyOrLoading(next))
            sequencer.loadNextPattern(next);
        mainLoop();
        heard.push_back(playStep());
    }
    return heard;
}
static int patternsUsed()
{
    int used = 0;
    for (int i = 0; i < PATTERN_INDEX_MAX; i++) used += mtProject.values.allPatternsBitmask[i] || mtProject.values.allPatternsBitmaskMidi[i];
    return used;
}

int main()
{
    elapsedMillis::init(&fakeTimer);
    elapsedMicros::init(&fakeTimer);
    static InputProcessor* const input = (InputProcessor*)calloc(1, 4096);
    ModuleBase::ip = input;
    static TitleBar* const bar = (TitleBar*)calloc(1, 4096);
    ModuleBase::titleBar = bar;
    *(void**)&songEditor = &table;

    start("A swap lands on the next step, at the same place in the bar");
    fill(1, 32, 0), fill(2, 32, 0), fill(3, 16, 1);
    load(1);
    songRecorder.open();
    CHECK(songRecorder.getStage() == SongRecorder::kReady && top[7] == "Start" && bottom[0] == "Now" && bottom[1] == "1-48");
    pad(1);
    mainLoop();
    CHECK(sequencer.isPlay() && songRecorder.getStage() == SongRecorder::kRecording && top[7] == "Done");
    for (int i = 0; i < 5; i++) playStep();
    pad(2);
    CHECK(mtProject.values.actualPattern == 1);
    playStep(); // not loaded yet
    CHECK(mtProject.values.actualPattern == 1);
    mainLoop();
    playStep();
    CHECK(mtProject.values.actualPattern == 2 && sequencer.player.track[4].actual_pos == 7);
    for (int i = 7; i < 26; i++) playStep();
    pad(3), mainLoop(), playStep();
    CHECK(mtProject.values.actualPattern == 3 && sequencer.player.track[4].actual_pos == 27 % 16 &&
          sequencer.player.track[3].actual_pos == 11 % 5 && sequencer.player.track[0].actual_pos == 11 % 7);
    press(interfaceButton0);
    CHECK(bottom[0] == "Next bar");
    for (int i = 11; i < 16; i++) playStep();
    pad(1), mainLoop();
    CHECK(sequencer.getLaunchedPattern() == 1);
    for (int i = 0; i < 15; i++) playStep();
    CHECK(mtProject.values.actualPattern == 3);
    playStep();
    CHECK(mtProject.values.actualPattern == 1 && sequencer.player.track[4].actual_pos == 0);
    playStep(), pad(2), mainLoop();
    for (int i = 1; i < 16; i++) playStep();
    CHECK(mtProject.values.actualPattern == 2 && sequencer.player.track[4].actual_pos == 16);
    press(interfaceButton0);
    CHECK(bottom[0] == "End");
    pad(1), mainLoop();
    for (int i = 16; i < 31; i++) playStep();
    CHECK(mtProject.values.actualPattern == 2);
    playStep();
    CHECK(mtProject.values.actualPattern == 1 && sequencer.player.track[4].actual_pos == 0);
    pad(2), pad(1); // changed one's mind
    CHECK(sequencer.getLaunchedPattern() == 0);
    press(interfaceButton0);
    press(interfaceButton6);
    CHECK(songRecorder.getStage() == SongRecorder::kOff && !sequencer.isPlay() && patternsUsed() == 3);

    printf("Wild swapping comes back step by step\n");
    int most = 0, steps = 0;
    bool isAllRight = true;
    for (int round = 0; round < 600; round++)
    {
        srand(round);
        static const int lengths[] = { 16, 32, 64, 12, 128, 7, 24, 1 };
        start("");
        for (int i = 1; i <= 8; i++)
        {
            const int steps = lengths[(i + round) % (round % 3 ? 3 : 8)];
            fill(i, steps, ((i + round) % 3 == 0 && steps >= 12 ? round % 8 : 0) | (round % 4 == 1 ? 8 : 0));
        }
        load(1);
        songRecorder.open();
        songRecorder.swap = 0;
        press(interfaceButton7);
        std::vector<Heard> live;
        isBeginning = true;
        const int often = 2 + rand() % 30, length = 300 + rand() % 900;
        for (int i = 0; i < length; i++)
        {
            if (rand() % often == 0) pad(1 + rand() % 8);
            if (rand() % 100 == 0) press(interfaceButton0);
            mainLoop(rand() % 4);
            live.push_back(playStep());
        }
        press(interfaceButton7);
        const SongTake& take = songRecorder.take;
        const bool isReview = songRecorder.getStage() == SongRecorder::kReview && (popup.empty() || take.isSongFull);
        press(interfaceButton0);
        isBeginning = true;
        const auto song = listenTo(length);
        const int inSong = song.size();
        size_t same = 0;
        while (same < song.size() && song[same] == live[same]) same++;
        // Only the last pass may be missing, when less than half of it was heard.
        const bool isRight = isReview && same == inSong && (hasEnded || inSong == length) && (inSong > length - 100 || take.isSongFull);
        if (!isRight)
        {
            printf("  round %d: %d steps live, %d in the song, the same up to %d, %d slots, %d new, review %d %s\n",
                    round, length, inSong, (int)same, take.count, take.madeCount, isReview, popup.c_str());
            isAllRight = false;
            if (getenv("SHOW"))
            {
                for (int i = 0; i < 40; i++) printf("(%d %d %d) ", sequencer.played.events[i].pattern, sequencer.played.events[i].at, sequencer.played.events[i].from);
                printf("\nslots ");
                static Pattern p;
                for (int i = 0; i < take.count && i < 30; i++) newFileManager.readSongPattern(take.slots[i], &p), printf("%d:%d ", take.slots[i], p.track[0].length + 1);
                printf("\n");
                for (size_t k = same; k < same + 4 && k < song.size(); k++)
                    for (int t = 0; t < kAllTracks; t++)
                        if (memcmp(&live[k].step[t], &song[k].step[t], 8) || live[k].tempo != song[k].tempo)
                            printf("step %zu track %d: note %d instr %d fx %d/%d, tempo %g; song %d instr %d fx %d/%d tempo %g\n", k, t, live[k].step[t].note, live[k].step[t].instrument, live[k].step[t].fx[0].type, live[k].step[t].fx[1].type, live[k].tempo, song[k].step[t].note, song[k].step[t].instrument, song[k].step[t].fx[0].type, song[k].step[t].fx[1].type, song[k].tempo);
                exit(0);
            }
            if (round > 5) break;
        }
        most = std::max(most, take.madeCount), steps += length;
        press(interfaceButton0);
        press(interfaceButton7);
        isAllRight = isAllRight && patternsUsed() == 8 && mtProject.song.playlist[0] == 1 && mtProject.song.playlist[1] == 0;
    }
    printf("  %d steps in 600 takes, at most %d new patterns in one\n  %s\n", steps, most, isAllRight ? "ok" : "FAIL");
    failures += !isAllRight;

    start("Keep, Undo, Add, Redo and Cancel");
    for (int i = 1; i <= 3; i++) fill(i, 32, 0);
    mtProject.song.playlist[0] = 3, mtProject.song.playlist[1] = 2, mtProject.song.playlist[2] = 3;
    const std::vector<int> before = { 3, 2, 3 };
    const auto song = [] {
        std::vector<int> all;
        for (int i = 0; i < SONG_MAX && mtProject.song.playlist[i]; i++) all.push_back(mtProject.song.playlist[i]);
        return all;
    };
    const auto takeSome = [] {
        pad(1), mainLoop();
        for (int i = 0; i < 10; i++) playStep();
        pad(2), mainLoop();
        for (int i = 10; i < 32; i++) playStep(), mainLoop();
        for (int i = 0; i < 40; i++) playStep(), mainLoop();
        press(interfaceButtonPlay);
    };
    load(1);
    songRecorder.open();
    takeSome();
    printf("  %d slots: %d %d\n", songRecorder.take.count, songRecorder.take.slots[0], songRecorder.take.slots[1]);
    CHECK(top[0] == "Listen" && (list == std::vector<int>{ 4, 2 }) && patternsUsed() == 4 && song() == before);
    press(interfaceButton0);
    CHECK(top[0] == "Stop" && sequencer.isPlay() && sequencer.isSongMode() && mtProject.values.actualPattern == 4 && song() == before);
    listenTo(40);
    CHECK(mtProject.values.actualPattern == 2 && song() == before);
    press(interfaceButton3);
    CHECK((song() == std::vector<int>{ 4, 2 }) && !sequencer.isPlay() && songRecorder.getStage() == SongRecorder::kOff &&
          newFileManager.songToPlay == nullptr && songEditor.editMode == 1 && newFileManager.changesFlags.project);
    CHECK(songRecorder.undo() && song() == before && patternsUsed() == 3 && !songRecorder.undo());

    songRecorder.open();
    takeSome();
    press(interfaceButton6); // once more
    CHECK(songRecorder.getStage() == SongRecorder::kReady && patternsUsed() == 3);
    takeSome();
    press(interfaceButton4);
    CHECK((song() == std::vector<int>{ 3, 2, 3, 4, 2 }) && patternsUsed() == 4);
    load(4); // the new one is in memory
    CHECK(songRecorder.undo() && song() == before && patternsUsed() == 3 && mtProject.values.actualPattern == 3);

    printf("While the song plays, the pattern that plays counts from its beginning\n");
    sequencer.playSongFromPosition(0);
    for (int i = 0; i < 9; i++) playStep();
    songRecorder.open();
    CHECK(songRecorder.getStage() == SongRecorder::kRecording);
    for (int i = 9; i < 50; i++)
    {
        const uint8_t next = newFileManager.getNextSongPattern();
        if (!newFileManager.isPatternReadyOrLoading(next)) sequencer.loadNextPattern(next);
        mainLoop(), playStep();
    }
    pad(1), mainLoop(), playStep(); // instead of what the song wanted next
    CHECK(mtProject.values.actualPattern == 1 && !sequencer.isSongMode());
    for (int i = 0; i < 13; i++) playStep(), mainLoop();
    press(interfaceButton7);
    CHECK((list == std::vector<int>{ 3, 4 }));
    press(interfaceButton7);
    CHECK(song() == before && patternsUsed() == 3);

    printf("What can go wrong\n");
    songRecorder.open();
    press(interfaceButton7), press(interfaceButton7); // started and stopped at once
    CHECK(songRecorder.take.count == 1);
    press(interfaceButton7);
    for (int i = 0; i < PATTERN_INDEX_MAX; i++) if (i != 200) mtProject.values.allPatternsBitmask[i] = 1;
    songRecorder.open();
    pad(1), mainLoop();
    for (int i = 0; i < 400; i++)
    {
        if (i % 7 == 3) pad(1 + i % 3);
        mainLoop(), playStep();
    }
    press(interfaceButton7);
    CHECK(popup == "No free patterns left. The end is missing." && songRecorder.take.count >= 1 && songRecorder.take.made[0] == 201);
    press(interfaceButton7);
    CHECK(song() == before && mtProject.values.allPatternsBitmask[200] == 0);
    mtProject.song.playlist[0] = 1;
    memset(mtProject.song.playlist, 2, SONG_MAX);
    songRecorder.open();
    pad(1), mainLoop();
    for (int i = 0; i < 40; i++) playStep(), mainLoop();
    press(interfaceButton7);
    press(interfaceButton4);
    CHECK(popup == "The song has no room for it" && songRecorder.getStage() == SongRecorder::kReview);
    press(interfaceButton7);
    sequencer.player.performanceMode = 1;
    sequencer.playPattern();
    songRecorder.open();
    CHECK(songRecorder.getStage() == SongRecorder::kOff && popup == "Leave Performance first");

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
