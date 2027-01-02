// The pads on the screen of a Sample Editor effect: they play the preview, also while it is being made
#include "FakeTimer.h"
#include "Platform.h"
#include <algorithm>
#include <map>
#include <tuple>
#include <string>
#include <vector>
#define private public
#define protected public
#include "core/interface.h"
#include "fileManager.h"
#include "mtConfig.h"
#include "mtEffectModular.h"
#include "mtPadBoard.h"
#include "ptfx_manager.h"
#include "sampleEditor/sampleEditor.h"
#undef private
#undef protected
#include <cstdio>
#include <cstdlib>

static struct Clock { Clock() { elapsedMillis::init(&fakeTimer), elapsedMicros::init(&fakeTimer); } } clockBeforeAll __attribute__((init_priority(101)));

strMtProject mtProject;
static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static void (*pads)(uint8_t, uint8_t, int16_t);
static void (*button[256])();
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { button[b] = f; }
void InputProcessor::setPadsGlobal(void (*f)(uint8_t, uint8_t, int16_t)) { pads = f; }
void InputProcessor::clearAll() { pads = nullptr; for (auto& b : button) b = nullptr; }

struct Note { int note; uint32_t length; int source; const int16_t* address; };
static std::vector<Note> notes;
static std::vector<int> stopped;
static int cuts = 0;
void cMtPadBoard::startNoteWithoutInstrument(uint8_t note, std::vector<int16_t*> a, uint32_t length, int8_t, int16_t source, bool) { notes.push_back({ note, length, source, a[0] }); }
void cMtPadBoard::stopInstrument(int16_t source) { stopped.push_back(source); }
void cMtPadBoard::cutAllInstrument() { cuts++; }
uint8_t cMtPadBoard::getNoteFromPad(int8_t pad, bool) { return 48 + pad; }
bool PtfxManager::hasLoadedPlugin() { return true; }
void cSampleEditor::hideProgressPopup() {}

static int16_t memory[mtEffect::kChannels * EDIT_BUFF_SIZE / 1];
int16_t* externalRamEffectsBuff = memory;
int16_t* externalRamSampleMemoryBegin = memory;
uint8_t externalRamScratchBuff[4];
static int16_t source[60000];

// An effect that turns the sample over in value, and takes a while
static float msPerBlock = 1;
static int biggestBlock = 0, blocks = 0;
static float msForAny = 0; // whatever the length of the block
static int32_t process(const int16_t** in, int16_t** out, uint32_t n, uint8_t channels)
{
    static float ms = 0;
    for (int c = 0; c < channels; c++) for (uint32_t i = 0; i < n; i++) out[c][i] = -in[c][i];
    biggestBlock = std::max<int>(biggestBlock, n);
    blocks++;
    for (ms += msForAny + msPerBlock * n / 1024; ms >= 1; ms--) fakeTimer.now++;
    return n;
}
static bool isRight()
{
    for (int i = 0; i < 60000; i++) if (sampleEditorModular.processed[0].selection.addr[i] != (int16_t)-source[i]) return false;
    return true;
}
static int updates = 0;
static void finish() { for (updates = 0; sampleEditor.processingInProgress && updates < 5000; updates++) sampleEditor.update(), fakeTimer.now++; }

int main()
{
    cSampleEditor& e = sampleEditor;
    ModuleBase::ip = (InputProcessor*)calloc(1, 4096);
    ModuleBase::buttons = (Buttons*)calloc(1, 4096);
    ModuleBase::titleBar = (TitleBar*)calloc(1, 4096);
    for (int i = 0; i < 60000; i++) source[i] = rand();
    mtProject.instrument[0].isActive = 1;
    mtProject.instrument[0].volume = 50;
    mtProject.instrument[0].sample.length = 60000;
    mtProject.sampleMemory[0].address[0] = mtProject.sampleMemory[0].address[1] = source;
    mtProject.max_memory = 1 << 24;
    *e.editorInstrument = mtProject.instrument[0];
    PtfxHeader header = {};
    sampleEditorModular.operationType = mtEffect::operationTypeIdle;
    sampleEditorModular.configurePlugin(header, nullptr, 0, nullptr, nullptr, nullptr, process);
    sampleEditorModular.clearLoadedData();
    sampleEditorModular.setBaseSampleLength(60000);
    e.currentEffect = &sampleEditorModular;
    e.currentEffectIdx = editorEffectModular;
    e.screenType = cSampleEditor::effectScreen;
    const auto reset = [&] { e.currentEffect->clearProcessedData(), e.setPreviewFunction(), notes.clear(), stopped.clear(), cuts = 0; e.setCommonFunctions(); };

    printf("A pad without a preview starts one and is heard while it is made\n");
    reset();
    pads(20, buttonPress, 100);
    CHECK(e.processingInProgress && notes.empty() && pads != nullptr);
    while (notes.empty()) e.update();
    CHECK(e.processingInProgress && notes[0].note == 68 && notes[0].source == 20);
    CHECK(notes[0].length == 60000); // quick enough to be given all of it
    pads(25, buttonPress, 100);
    CHECK(notes.size() == 2 && notes[1].note == 73);
    pads(20, buttonRelease, 0);
    CHECK(stopped == std::vector<int>({ 20 }));
    finish();
    CHECK(notes.size() == 2 && isRight() && e.previewState == cSampleEditor::previewStatePlay && biggestBlock == 8192);

    printf("Short blocks for a slow effect, long ones where short ones take as much time\n");
    for (auto [any, perBlock, size] : { std::tuple(0, 40, 2048), std::tuple(0, 12, 2048), std::tuple(150, 0, 8192), std::tuple(150, 1, 8192), std::tuple(0, 0, 8192) })
    {
        msForAny = any, msPerBlock = perBlock, biggestBlock = blocks = 0;
        reset();
        button[interfaceButton6]();
        finish();
        printf("  %d + %d ms: %d blocks, up to %d\n", any, perBlock, blocks, biggestBlock);
        if (biggestBlock != size || !isRight()) failures++;
    }
    msForAny = 0, msPerBlock = 1;
    e.playingInProgress = 0;
    notes.assign(2, {});

    printf("All pads play it once it is there\n");
    for (int pad = 0; pad < 48; pad++) pads(pad, buttonPress, 100), pads(pad, buttonRelease, 0);
    bool isAll = notes.size() == 50;
    for (int pad = 0; isAll && pad < 48; pad++) isAll = notes[2 + pad].note == 48 + pad && notes[2 + pad].length == 60000 && notes[2 + pad].address == sampleEditorModular.processed[0].selection.addr;
    CHECK(isAll && !e.processingInProgress);

    printf("An effect that is slower than playing\n");
    reset();
    msPerBlock = 40;
    pads(12, buttonPress, 100);
    while (notes.empty()) e.update();
    CHECK(notes[0].length >= 8820 && notes[0].length < 12000 && e.processingInProgress);
    finish();
    CHECK(isRight());
    reset();
    msPerBlock = 12; // twice as fast: not enough for two octaves up
    pads(12, buttonPress, 100);
    while (notes.empty()) e.update();
    pads(47, buttonPress, 100);
    CHECK(notes[1].length < 60000);
    finish();

    printf("A pad that is only tapped is heard at the end, at its pitch\n");
    reset();
    msPerBlock = 1;
    pads(30, buttonPress, 100), pads(30, buttonRelease, 0);
    finish();
    CHECK(notes.size() == 1 && notes[0].note == 78 && notes[0].source == INTERFACE_BUTTON_PREVIEW && notes[0].length == 60000);
    CHECK(pads != nullptr && button[interfaceButton6] != nullptr && e.playingInProgress); // the pads go on, too

    printf("A mono sample is given to an effect that can use it with one pointer for both sides\n");
    {
        static std::vector<int> isOne;
        const auto look = [](const int16_t** in, int16_t** out, uint32_t n, uint8_t channels) -> int32_t
        {
            isOne.push_back(in[0] == in[1]);
            return process(in, out, n, channels);
        };
        const auto run = [&](uint16_t flags, int differsAt)
        {
            static int16_t other[60000];
            memcpy(other, source, sizeof(other));
            if (differsAt >= 0) other[differsAt] ^= 1;
            mtProject.sampleMemory[0].address[1] = other;
            header.flags = flags;
            sampleEditorModular.configurePlugin(header, nullptr, 0, nullptr, nullptr, nullptr, look);
            sampleEditorModular.clearLoadedData();
            reset();
            isOne.clear();
            e.playingInProgress = 0;
            button[interfaceButton6]();
            finish();
            bool isOther = true;
            for (int i = 0; i < 60000; i++) isOther &= sampleEditorModular.processed[1].selection.addr[i] == (int16_t)-other[i];
            return isOther && isRight();
        };
        CHECK(run(PTFX_FLAG_STEREO | PTFX_FLAG_MONO_ONCE, -1) && std::count(isOne.begin(), isOne.end(), 1) == (int)isOne.size());
        CHECK(run(PTFX_FLAG_STEREO, -1) && std::count(isOne.begin(), isOne.end(), 1) == 0);
        CHECK(run(PTFX_FLAG_STEREO | PTFX_FLAG_MONO_ONCE, 30000)); // the same again behind it, but not for the effect
        CHECK(isOne.front() == 1 && isOne.back() == 0 && std::is_sorted(isOne.rbegin(), isOne.rend()));
        mtProject.sampleMemory[0].address[1] = source;
        sampleEditorModular.configurePlugin(header, nullptr, 0, nullptr, nullptr, nullptr, process);
        sampleEditorModular.clearLoadedData();
    }

    printf("The Preview button as before\n");
    e.playingInProgress = 0;
    reset();
    button[interfaceButton6]();
    CHECK(e.processingInProgress && cuts == 1);
    finish();
    printf("  %d rounds of the main loop\n", updates);
    CHECK(notes.size() == 1 && notes[0].note == 60 && isRight());

    printf("While it is applied the pads are quiet, and the Play screen has the sample itself\n");
    notes.clear();
    e.applyingInProgress = 1;
    e.currentEffect->clearProcessedData();
    pads = nullptr;
    e.onPreviewPad(3, buttonPress);
    CHECK(notes.empty() && !e.currentEffect->getProcessingSelectionState());

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
