// The pads on the screen of a Sample Editor effect: they play the preview, also while it is being made
#include "FakeTimer.h"
#include "Platform.h"
#include <map>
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
void cMtPadBoard::startNoteWithoutInstrument(uint8_t note, std::vector<int16_t*> a, uint32_t length, int8_t, int16_t source) { notes.push_back({ note, length, source, a[0] }); }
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
static int biggestBlock = 0;
static int32_t process(const int16_t** in, int16_t** out, uint32_t n, uint8_t channels)
{
    static float ms = 0;
    for (int c = 0; c < channels; c++) for (uint32_t i = 0; i < n; i++) out[c][i] = -in[c][i];
    biggestBlock = std::max<int>(biggestBlock, n);
    for (ms += msPerBlock * n / 1024; ms >= 1; ms--) fakeTimer.now++;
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
    CHECK(notes.size() == 2 && isRight() && e.previewState == cSampleEditor::previewStatePlay && biggestBlock == 1024);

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
