// Slots of the song with settings for Performance: what the voices get, when, and what is saved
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
#include "mtConfig.h"
#include "mtSequencer.h"
#include "core/interface.h"
#include "core/interfacePopups.h"
#include "performanceMode/performanceMode.h"
#include "performanceMode/performanceEngine.h"
#include "performanceMode/performanceFx.h"
#include "performanceMode/songPerform.h"
#include "songEditor/songEditor.h"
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

// The numbers of the effects in files, which never change
enum { kVolume = 1, kPanning, kTune, kLowPass, kHighPass, kBandPass, kDelay, kReverb, kStutter = 17, kPlayMode, kLength };

// What the voices of the sample tracks have got
using Voice = std::map<int, int>;
static Voice voices[8];
static int calls = 0;
static int lastType = 0;
static Voice& of(playerEngine* p) { calls++; return voices[((char*)p - (char*)instrumentPlayer) / sizeof(playerEngine)]; }
void playerEngine::changeVolumePerformanceMode(int8_t v) { of(this)[kVolume] = v; }
void playerEngine::endVolumePerformanceMode() { of(this).erase(kVolume); }
void playerEngine::changePanningPerformanceMode(int8_t v) { of(this)[kPanning] = v; }
void playerEngine::endPanningPerformanceMode() { of(this).erase(kPanning); }
void playerEngine::changeTunePerformanceMode(int8_t v) { of(this)[kTune] = v; }
void playerEngine::endTunePerformanceMode() { of(this).erase(kTune); }
void playerEngine::changeDelaySendPerformanceMode(int8_t v) { of(this)[kDelay] = v; }
void playerEngine::endDelaySendPerformanceMode() { of(this).erase(kDelay); }
void playerEngine::changeFilterTypePerformanceMode(uint8_t t) { lastType = t; }
void playerEngine::changeCutoffPerformanceMode(int8_t v) { Voice& o = of(this); for (int f : { 4, 5, 6 }) o.erase(f); o[kLowPass + lastType - 1] = v; }
void playerEngine::endCutoffPerformanceMode() { Voice& o = of(this); for (int f : { 4, 5, 6 }) o.erase(f); }

static InputProcessor* input = (InputProcessor*)calloc(1, 4096);
static void (*buttonWithNumber[256])(uint8_t, uint8_t);
static void (*button[256])();
static void (*buttonNumber[256])(uint8_t);
static void (*pads)(uint8_t, uint8_t, int16_t);
static void (*wheel)(int16_t, uint8_t);
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { button[b] = f; }
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)(uint8_t)) { buttonNumber[b] = f; }
void InputProcessor::setButtonObj(uint8_t b, void (*f)(uint8_t, uint8_t)) { buttonWithNumber[b] = f; }
void InputProcessor::setPotObj(uint8_t, void (*f)(int16_t, uint8_t), bool) { wheel = f; }
void InputProcessor::setPadsGlobal(void (*f)(uint8_t, uint8_t, int16_t)) { pads = f; }
bool isButtonDown[256];
bool Buttons::isButtonPressed(int n) { return isButtonDown[n]; }
static std::string popup;
void InterfacePopups::show(uint8_t, const char* a, uint8_t) { popup = a; }

// The screens change as in the firmware
static void changeScreen(uint8_t event, void* from, void* to, void*)
{
    if (event != eventSwitchModule) return;
    if (from == &performanceMode) performanceMode.stop();
    if (*(uint8_t*)to == interfaceButtonPerformance) performanceMode.start(0);
}

using Pattern = Sequencer::strPattern;
static FakeFileSystem* fs;
constexpr int kPatterns = 5;
static Pattern patterns[kPatterns + 1];

static void start()
{
    for (Voice& v : voices) v.clear();
    fs = new FakeFileSystem;
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    sequencer.player = {};
    sequencer.player.onGlobalStep = sequencer.player.onPatternOrSelectionEnd = sequencer.player.onSongEnd = nullCallback;
    sequencer.played = {};
    newFileManager.songToPlay = nullptr;
    songPerform.played = {};
    songPerform.isLettingGo = false;
    songPerform.load();
    mtProject.values.maxTracksMode = 3;
    mtProject.values.clearSongParts();
    memset(mtProject.song.playlist, 0, SONG_MAX);
    for (int n = 1; n <= kPatterns; n++)
    {
        Pattern& p = patterns[n];
        sequencer.clearPattern(&p);
        p.track[0].length = 4 + rand() % 28;
        sequencer.updateTrackLengths(&p);
        for (int t = 0; t < kAllTracks; t++)
            for (int s = 0; s <= p.track[0].length; s++)
                p.track[t].step[s].note = s, p.track[t].step[s].instrument = n;
        if (n == 3) Sequencer::setOwnTrackLength(&p, 2, 3);
        newFileManager.writeSongPattern(n, &p);
    }
    newFileManager.clearChangeFlags();
    newFileManager.loadWorkspacePatternNow(1), sequencer.switchRamPatternsNow();
}

static PerformState make(uint16_t tracks, std::vector<std::pair<int, int>> fx)
{
    PerformState s;
    s.tracks = tracks;
    for (auto [f, v] : fx) s.add(f, v);
    return s;
}
static PerformState randomState()
{
    PerformState s;
    if (rand() % 4 == 0) return s;
    s.tracks = rand();
    for (int f : { kVolume, kPanning, kTune, kDelay }) if (rand() % 2) s.add(f, rand() % 90 / 2 - 22);
    if (rand() % 2) s.add(kLowPass + rand() % 3, 1 + rand() % 100);
    if (rand() % 3 == 0) s.add(kPlayMode, 1); // backward
    if (rand() % 3 == 0) s.add(kLength, 3 + rand() % 2); // 4 or 8 steps
    if (rand() % 3 == 0) s.add(kStutter, 1 + rand() % 15);
    return s;
}
static bool isTold = true;
static bool isHeard(const PerformState& s)
{
    bool is = true;
    for (int t = 0; t < 8; t++)
    {
        Voice want;
        for (int i = 0; i < s.getCount(); i++)
            if (s.tracks >> t & 1 && s.fx[i] <= kReverb) want[s.fx[i]] = s.value[i];
        if (voices[t] != want && isTold)
        {
            printf("   track %d:", t);
            for (auto [f, v] : voices[t]) printf(" %d=%d", f, v);
            printf(" instead of");
            for (auto [f, v] : want) printf(" %d=%d", f, v);
            printf("\n");
        }
        is &= voices[t] == want;
    }
    for (int t = 0; t < kAllTracks; t++)
    {
        const auto want = [&](int f) { const int i = s.find(f); return i >= 0 && s.tracks >> t & 1 ? s.value[i] : 0; };
        is &= sequencer.player.track[t].performancePlayMode == want(kPlayMode) &&
              sequencer.player.track[t].performanceStepRepeater == want(kStutter) &&
              sequencer.player.track[t].performanceMidiVolumeFx.value == want(kVolume);
    }
    const int i = s.find(kLength);
    if (!is && isTold) for (int t = 0; t < kAllTracks; t++) printf("   %d/%d/%d", sequencer.player.track[t].performancePlayMode, sequencer.player.track[t].performanceStepRepeater, sequencer.player.track[t].performanceMidiVolumeFx.value);
    if (isTold && !is) printf("  length %d\n", sequencer.player.performance.patternLength), isTold = false;
    const int got = std::max<int>(sequencer.player.performance.patternLength, -1), length = i < 0 ? -1 : (2 << (s.value[i] - 2)) - 1;
    if (isTold && got != length) printf("  length %d, not %d\n", sequencer.player.performance.patternLength, length), isTold = false;
    return is && got == length;
}
static void moveOn()
{
    const uint8_t next = newFileManager.getNextSongPattern();
    if (sequencer.isSongMode() && !sequencer.canReuseCurrentPattern(next) && !newFileManager.isPatternReadyOrLoading(next))
        sequencer.loadNextPattern(next);
    for (int i = 0; i < 4; i++) newFileManager.update();
    fakeTimer.now += 100;
    sequencer.player.onGlobalStep();
    for (int t = 0; t < kAllTracks; t++) sequencer.switchRowStep(t);
}
static void setSong(const std::vector<int>& song)
{
    memset(mtProject.song.playlist, 0, SONG_MAX);
    for (size_t i = 0; i < song.size(); i++) mtProject.song.playlist[i] = song[i];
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

    printf("Songs of random slots: the voices and the steps, from the first step of each slot on\n");
    bool isRight = true, isOrder = true;
    for (int round = 0; round < 400; round++)
    {
        srand(round);
        start();
        std::vector<int> song(1 + rand() % 8);
        std::vector<PerformState> state(song.size());
        std::vector<int> first(song.size()), last(song.size());
        for (size_t i = 0; i < song.size(); i++)
        {
            song[i] = 1 + rand() % kPatterns;
            state[i] = i && rand() % 4 == 0 ? state[i - 1] : randomState();
            last[i] = patterns[song[i]].track[0].length;
            if (last[i] > 9 && rand() % 3 == 0) first[i] = 2, last[i] = 8, mtProject.values.setSongPart(i, 2, 8);
            songPerform.set(i, state[i]);
            const int l = state[i].find(kLength);
            if (l >= 0) last[i] = std::min(last[i], first[i] + (2 << (state[i].value[l] - 2)) - 1);
        }
        setSong(song);
        sequencer.playSongFromPosition(0);
        for (int n = 0; n < 3; n++)
            for (size_t i = 0; i < song.size(); i++)
                for (int s = first[i]; s <= last[i]; s++)
                {
                    const bool here = isHeard(state[i]) && mtProject.song.playlistPos == i;
                    bool steps = sequencer.player.track[kAllTracks - 1].actual_pos_absolute == s;
                    for (int t = 0; t < kAllTracks; t++)
                    {
                        const int pos = sequencer.player.track[t].actual_pos;
                        const bool isBack = state[i].tracks >> t & 1 && state[i].find(kPlayMode) >= 0;
                        if (t == 2 && song[i] == 3) continue; // with a length of its own
                        steps &= pos == (isBack ? last[i] - (s - first[i]) : s);
                    }
                    if ((!here && isRight) || (!steps && isOrder))
                        printf("  round %d, pass %d, slot %zu (pattern %d), step %d: %s\n", round, n, i, song[i], s, here ? "order" : "voices"), printf("   at slot %d\n", mtProject.song.playlistPos);
                    isRight &= here;
                    isOrder &= steps;
                    moveOn();
                }
        sequencer.stop();
        songPerform.endNow();
        isRight &= isHeard({});
    }
    CHECK(isRight);
    CHECK(isOrder);

    printf("Nothing is done when nothing changes\n");
    srand(3);
    start();
    setSong({ 1, 2, 4 });
    calls = 0;
    sequencer.playSongFromPosition(0);
    for (int i = 0; i < 300; i++) moveOn();
    CHECK(calls == 0);
    sequencer.stop();
    const PerformState warm = make(0x0F, { { kLowPass, -40 }, { kVolume, 10 } });
    for (int i = 0; i < 3; i++) songPerform.set(i, warm);
    sequencer.playSongFromPosition(0);
    CHECK(isHeard(warm));
    calls = 0;
    for (int i = 0; i < 300; i++) moveOn();
    CHECK(calls == 0 && isHeard(warm));

    printf("Stop, and what comes after it\n");
    sequencer.stop();
    CHECK(isHeard(warm)); // while the notes fade out
    sequencer.playSongFromPosition(1);
    fakeTimer.now += 5000;
    sequencer.update();
    CHECK(isHeard(warm));
    sequencer.stop();
    fakeTimer.now += 2100;
    sequencer.update();
    CHECK(isHeard({}));
    sequencer.playSongFromPosition(0);
    sequencer.stop();
    sequencer.playPattern();
    CHECK(isHeard({})); // the Pattern screen plays what is there
    sequencer.stop();
    sequencer.playSongFromPosition(0);
    sequencer.stop();
    performance.turnOff(); // the Song screen does it
    CHECK(isHeard(warm));
    sequencer.playSongFromPosition(0);
    CHECK(isHeard(warm));
    sequencer.startPlayedLog(new Sequencer::PlayedEvent[10], 10); // the song recorder
    moveOn();
    CHECK(isHeard({}));
    sequencer.stopPlayedLog();
    sequencer.stop();

    printf("Performance during the song\n");
    start();
    setSong({ 1, 2, 4 });
    const PerformState thin = make(0x3, { { kHighPass, 33 } });
    songPerform.set(0, warm), songPerform.set(1, thin);
    mtConfig.general.performanceSource = 1;
    for (int i = 0; i < 12; i++) mtProject.values.perfFxPlaces[i] = i + 1;
    mtProject.values.perfFxValues[3][2] = -40; // low-pass
    sequencer.playSongFromPosition(0);
    moveOn();
    calls = 0;
    performanceMode.start(0);
    CHECK(calls == 0 && isHeard(warm) && performance.getState().tracks == 0x0F); // no gap
    CHECK(performance.getSelectedRow(3) == 2 && performance.getSelectedRow(0) == 4);
    while (mtProject.song.playlistPos != 1) moveOn();
    CHECK(calls == 0 && isHeard(warm)); // the hands are in charge
    uint8_t to = interfaceButtonSong;
    buttonNumber[interfaceButtonSong](to);
    moveOn();
    CHECK(isHeard(warm)); // until the pattern ends
    while (mtProject.song.playlistPos != 2) moveOn();
    CHECK(isHeard({}) && !sequencer.isPerformanceMode());
    while (mtProject.song.playlistPos != 0) moveOn();
    CHECK(isHeard(warm)); // and the song goes on with its own, from the first step

    printf("The settings of a slot, from the Song screen\n");
    mtProject.values.perfFxValues[6][1] = 50; // delay send
    while (mtProject.song.playlistPos != 1) moveOn();
    songEditor.selectedSongPosition = 1;
    songEditor.songLength = 3;
    calls = 0;
    songEditor.openPerform();
    CHECK(performanceMode.songSlot == 1 && calls == 0 && isHeard(thin));
    for (int i = 0; i < 100; i++) moveOn();
    CHECK(!sequencer.isSongMode() && mtProject.song.playlistPos == 1); // it stays there
    pads(6 + 12, buttonPress, 0), pads(6 + 12, buttonRelease, 0);
    buttonWithNumber[5](5, buttonPress), buttonWithNumber[5](5, buttonRelease);
    fakeTimer.now += 100;
    newFileManager.clearChangeFlags();
    performanceMode.update();
    const PerformState more = *songPerform.get(1);
    CHECK(more == make(0x23, { { kHighPass, 33 }, { kDelay, 50 } }) && isHeard(more));
    CHECK(newFileManager.changesFlags.project);
    calls = 0;
    buttonNumber[interfaceButtonSong](to);
    CHECK(calls == 0 && isHeard(more) && !sequencer.isPerformanceMode() && performanceMode.dontClearPerformanceMode == 0);
    for (int i = 0; i < 100; i++) moveOn();
    CHECK(calls == 0 && isHeard(more) && mtProject.song.playlistPos == 1);
    sequencer.continueSong(1);
    while (mtProject.song.playlistPos != 0) moveOn();
    CHECK(isHeard(warm));
    sequencer.stop(), songPerform.endNow();
    printf("  with the song stopped\n");
    songEditor.selectedSongPosition = 2;
    songEditor.openPerform();
    CHECK(mtProject.values.actualPattern == 4 && isHeard({}));
    pads(6 + 12, buttonPress, 0), pads(6 + 12, buttonRelease, 0);
    buttonWithNumber[0](0, buttonPress), buttonWithNumber[0](0, buttonRelease);
    button[interfaceButtonPlay]();
    CHECK(sequencer.isPlay() && mtProject.song.playlistPos == 2 && isHeard(make(1, { { kDelay, 50 } })));
    button[interfaceButtonPlay]();
    buttonNumber[interfaceButtonSong](to);
    CHECK(isHeard({}) && !sequencer.isPerformanceMode() && *songPerform.get(2) == make(1, { { kDelay, 50 } }));
    performanceMode.start(0);
    CHECK(performanceMode.songSlot == -1 && performance.getState().isEmpty());
    buttonNumber[interfaceButtonSong](to);
    songEditor.partLastStep = 31;
    songEditor.clearPerform();
    CHECK(songPerform.get(2) == nullptr);

    printf("The effects to choose from\n");
    const auto step = [&](int from, int by) { performance.slotToFx[0] = from; performance.changeSlotFx(0, by); return cPerformEngine::getFileNumber(performance.slotToFx[0]); };
    const int last = performance.getFxCount() - 1;
    CHECK(!strcmp(performance.fxList[last]->name, "Sample vinyl rpm") && !strcmp(performance.fxList[last - 2]->name, "Sample varispeed"));
    CHECK(step(last - 1, -1) == cPerformEngine::getFileNumber(last - 3) && step(last - 3, 1) == 101 && step(last - 1, 1) == 102 && step(last, 1) == 0 && step(0, -1) == 102); // without Varispeed
    performance.slotToFx[0] = last - 2;
    CHECK(!strcmp(performance.getSlotFxName(0), "Sample varispeed")); // in a project that has it
    performance.slotToFx[0] = 1;

    printf("Slots come, go and are copied\n");
    bool isList = true;
    for (int round = 0; round < 100; round++)
    {
        srand(round);
        songPerform.clear();
        std::vector<PerformState> all(1 + rand() % 200), copied, replaced;
        int replacedAt = 0;
        for (int i = 0; i < 300; i++)
        {
            const int slot = rand() % all.size();
            switch (rand() % 6)
            {
                case 0: if (all.size() < 250) all.insert(all.begin() + slot, PerformState()), songPerform.insertSlot(slot); break;
                case 1: if (all.size() > 1) all.erase(all.begin() + slot), songPerform.removeSlot(slot); break;
                case 2: copied.assign(all.begin() + slot, all.begin() + std::min<int>(all.size(), slot + 9)), songPerform.remember(SongPerform::kCopied, 0, slot, copied.size()); break;
                case 3:
                {
                    const int n = std::min<int>(copied.size(), all.size() - slot);
                    replaced.assign(all.begin() + slot, all.begin() + slot + n), replacedAt = slot;
                    songPerform.remember(SongPerform::kReplaced, 0, slot, n), songPerform.bringBack(SongPerform::kCopied, 0, slot, n);
                    std::copy(copied.begin(), copied.begin() + n, all.begin() + slot);
                    if (rand() % 2) std::copy(replaced.begin(), replaced.end(), all.begin() + slot), songPerform.bringBack(SongPerform::kReplaced, 0, slot, n);
                    break;
                }
                default: { const PerformState s = randomState(); if (songPerform.set(slot, s)) all[slot] = s.isEmpty() ? PerformState() : s; }
            }
            for (size_t s = 0; s < all.size() + 3 && s < SONG_MAX; s++)
            {
                const PerformState* const got = songPerform.get(s);
                isList &= (got != nullptr ? *got : PerformState()) == (s < all.size() ? all[s] : PerformState());
            }
        }
    }
    CHECK(isList);
    start();
    int room = 0;
    while (room < SONG_MAX && songPerform.set(room, make(1, { { kTune, room % 48 + 1 }, { kPanning, room / 48 + 1 } }))) room++;
    CHECK(room == SongPerform::kMaxStates);
    CHECK(!songPerform.set(200, warm) && songPerform.set(200, *songPerform.get(7)) && songPerform.set(0, {}) && songPerform.set(200, warm));

    printf("The project\n");
    const auto run = [] {
        for (int i = 0; i < 5000 && newFileManager.getStatus() != fmIdle && newFileManager.getStatus() < fmLoadEnd; i++)
            fakeTimer.now += 1, newFileManager.update();
        const bool isDone = newFileManager.getStatus() < fmError;
        newFileManager.clearStatus();
        return isDone;
    };
    const auto save = [&](const char* name) {
        char path[255] = "Projects", n[64];
        strcpy(n, name);
        newFileManager.saveProject(path, n);
        return run();
    };
    const auto open = [&](const char* name) {
        char path[255] = "Projects", n[64];
        strcpy(n, name);
        newFileManager.openProject(path, n);
        run();
    };
    start();
    setSong({ 1, 2, 4, 2 });
    newFileManager.setProjectStructChanged();
    CHECK(save("Plain") && !fs->exists("Projects/Plain/patterns/songPerform") && !fs->exists(cWorkspaceSongPerformFilePath));
    songPerform.set(0, warm), songPerform.set(3, thin);
    CHECK(save("Warm") && fs->exists("Projects/Warm/patterns/songPerform"));
    printf("  %zu bytes\n", fs->files["Projects/Warm/patterns/songPerform"].size());
    open("Plain");
    CHECK(mtProject.song.playlist[2] == 4 && songPerform.get(0) == nullptr && songPerform.get(3) == nullptr);
    open("Warm");
    CHECK(mtProject.song.playlist[2] == 4 && *songPerform.get(0) == warm && songPerform.get(1) == nullptr && *songPerform.get(3) == thin);
    songPerform.load(); // switched off and on
    CHECK(*songPerform.get(0) == warm && *songPerform.get(3) == thin);
    auto& file = fs->files[cWorkspaceSongPerformFilePath];
    const auto good = file;
    mtProject.song.playlist[3] = 1; // by another firmware
    songPerform.load();
    CHECK(*songPerform.get(0) == warm && songPerform.get(3) == nullptr);
    mtProject.song.playlist[3] = 2;
    bool isSafe = true;
    for (size_t i = 0; i < good.size(); i++)
    {
        file = good;
        file[i] ^= 1 << rand() % 8;
        songPerform.load();
        isSafe &= songPerform.get(0) == nullptr;
        file.resize(i);
        songPerform.load();
        isSafe &= songPerform.get(0) == nullptr;
    }
    CHECK(isSafe);
    file = good;
    songPerform.load();
    mtProject.song.playlist[3] = 5; // the pattern of a slot, which keeps its settings
    newFileManager.setProjectStructChanged();
    newFileManager.saveProjectToWorkspace();
    for (int i = 0; i < 300; i++) newFileManager.update();
    songPerform.load();
    CHECK(*songPerform.get(3) == thin);
    fs->failWritesTo = "songPerform";
    songPerform.set(1, warm);
    CHECK(!save("Warm"));
    fs->failWritesTo = "";
    CHECK(save("Warm"));
    songPerform.clear();
    CHECK(save("Warm") && !fs->exists("Projects/Warm/patterns/songPerform") && !fs->exists(cWorkspaceSongPerformFilePath));

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
