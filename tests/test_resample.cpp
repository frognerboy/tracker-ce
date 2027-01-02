// Resample in the pattern editor with the real sequencer, file manager and sample import. Only the
// recording itself is made up here.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#define private public
#define protected public
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtAudioEngine.h"
#include "mtAudioExport.h"
#include "ampLogarythmicValues.h"
#include "mtSequencer.h"
#include "TrackerImpl.h"
#include "patternEditor/patternEditor.h"
#include "patternEditor/resample.h"
#include "core/interfacePopups.h"
#undef private
#undef protected

static struct Clock
{
    Clock()
    {
        Timer* timer = new FakeTimer;
        elapsedMillis::init(timer);
        elapsedMicros::init(timer);
    }
} clockBeforeAll __attribute__((init_priority(101)));

strMtProject mtProject;
strMtConfig mtConfig;
int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;
static FakeFileSystem* fs;

// A platform of which only the file system is asked for
static void* getCard(void*) { return fs; }
static struct FakePlatform
{
    void* (*functions[64])(void*);
    void* (**table)(void*) = functions;
    FakePlatform()
    {
        for (auto& f : functions)
            f = getCard;
    }
} fakePlatform;
TrackerImpl* TrackerImpl::getInstance() { return (TrackerImpl*)&fakePlatform; }
Platform* TrackerImpl::getPlatform() { return (Platform*)&fakePlatform.table; }

// Keys and labels
static void (*keys[256])();
static bool isBlocked = false;
void InputProcessor::clearAll() { memset(keys, 0, sizeof keys); }
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { keys[b] = f; }
void InputProcessor::blockAllInputs() { isBlocked = true; }
void InputProcessor::unblockAllInputs() { isBlocked = false; }
static std::string top[8], bottom[8], popup;
static int starts = 0;
void cPatternEditor::showResampleLabels(const char* const t[8], const char* const b[8])
{
    for (int i = 0; i < 8; i++)
        top[i] = t[i], bottom[i] = b[i];
}
// The editor is blank memory here, so its virtual functions, of which only start() is used, get a table.
static void startEditor(void*, uint32_t) { starts++, memset(keys, 0, sizeof keys); }
static struct Table
{
    void (*functions[64])(void*, uint32_t);
    Table()
    {
        for (auto& f : functions)
            f = startEditor;
    }
} table;
void InterfacePopups::show(uint8_t, const char* line, uint8_t) { popup = line; }
void InterfacePopups::show(uint8_t, const char* line, const char*, uint8_t) { popup = line; }
static bool press(int key)
{
    if (isBlocked || keys[key] == nullptr)
        return false;
    keys[key]();
    return true;
}
static cPatternEditor& editor = patternEditor;
uint8_t isMultiSelection() { return editor.trackerPattern.selectState == 2; }

// The master
static int saturation = -1, threshold = -1, tapeSets = 0;
static bool sendMute[8];
static bool isTapeOn = false;
void audioEngine::setSaturationType(SaturationType t) { saturation = t; }
void audioEngine::setLimiterThreshold(uint16_t t) { threshold = t; }
void audioEngine::muteDelaySend(uint8_t c, uint8_t s) { sendMute[c] = s; }
bool audioEngine::isDelaySendMuted(uint8_t c) const { return sendMute[c]; }
void audioEngine::refreshTape() { isTapeOn = true; }
void Tape::set(const Settings& s) { isTapeOn = s.drive > 0; }

alignas(16) static char blankMixer[4096], blankDelay[sizeof(AudioEffectShortDelay)];
MixerAndFxs<8>* audioEngine::getMixerAndFx() { return (MixerAndFxs<8>*)blankMixer; }
static ConsoleEq console;
template<> ConsoleEq* MixerAndFxs<8>::getConsole() { return &console; }
static BusCompressor compressor;
template<> BusCompressor* MixerAndFxs<8>::getCompressor() { return &compressor; }
void audioEngine::refreshCompressor()
{
    BusCompressor::Settings s;
    s.ratio = BusCompressor::k4to1;
    compressor.set(s);
}
void audioEngine::refreshConsole(bool isExact)
{
    ConsoleEq::Settings s;
    s.type = ConsoleEq::kN;
    s.channel[0].low = 10;
    s.isExact = isExact;
    console.set(s);
}
template<> AudioEffectShortDelay* MixerAndFxs<8>::getDelay() { return (AudioEffectShortDelay*)blankDelay; }

// The recording
static bool isWide = false, isSilentTake = false, isFailing = false;
static int seconds = 1, recordings = 0;
static float recordedGain = 0;
static bool wasRingingOut = false;
static std::string recordedName;
bool cFileManager::exportSoundRenderSelection(char* name)
{
    recordings++;
    recordedName = name;
    recordedGain = exporter.resampling.gain;
    wasRingingOut = exporter.resampling.isRingingOut;
    const int frames = seconds * 44100;
    std::vector<uint8_t> file(44 + frames * 4);
    strWavFileHeader head{};
    head.chunkId = 0x46464952, head.waveId = 0x45564157, head.subchunk1Id = 0x20746d66, head.subchunk1Size = 16;
    head.AudioFormat = 1, head.numChannels = 2, head.sampleRate = 44100, head.bitsPerSample = 16;
    head.byteRate = 44100 * 4, head.blockAlign = 4, head.subchunk2Id = 0x61746164, head.subchunk2Size = frames * 4;
    head.chunkSize = frames * 4 + 36;
    memcpy(file.data(), &head, 44);
    int16_t* data = (int16_t*)(file.data() + 44);
    exporter.resampling.frames = isFailing ? 0 : frames;
    exporter.resampling.peak = isSilentTake ? 0 : 12000;
    exporter.resampling.isStereo = isWide;
    for (int i = 0; i < frames; i++)
        data[2 * i] = i % 12000, data[2 * i + 1] = isWide ? -(i % 12000) : i % 12000;
    fs->files[std::string("Export/") + getCurrentProjectName() + "/Selection/" + name + ".wav"] = file;
    status = fmExportSoundEnd;
    return true;
}
static std::string takePath() { return std::string("Export/") + newFileManager.getCurrentProjectName() + "/Selection/" + recordedName + ".wav"; }

static void run()
{
    for (int i = 0; i < 100000; i++)
    {
        newFileManager.update();
        const bool isMine = resample.handleStatus(newFileManager.getStatus());
        if (!isMine && newFileManager.getCurrentOperation() == fmNoOperation)
            break;
    }
}

using Step = Sequencer::strPattern::strTrack::strStep;
static Step& at(int track, int step) { return sequencer.getActualPattern()->track[track].step[step]; }

static void start(const char* title)
{
    printf("%s\n", title);
    *(void**)&patternEditor = table.functions;
    fs = new FakeFileSystem;
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    memset((void*)&mtProject.instrument, 0, sizeof mtProject.instrument);
    newFileManager.createNewProjectInWorkspace();
    newFileManager.clearUndoHistory();
    mtProject.max_memory = SAMPLE_MEMORY_SIZE;
    mtProject.used_memory = 0;
    for (auto& v : mtProject.values.trackVolume)
        v = 86;
    mtProject.values.dryMixVolume = 86;
    mtProject.values.isHeadroomEnabled = 0;
    mtProject.values.saturationType = 2;
    mtProject.values.limiterThreshold = 20000;
    auto& p = editor.trackerPattern;
    p.selectState = 1, p.selectColumn = 0;
    p.actualTrack = 2, p.actualStep = 5, p.patternLength = sequencer.getPatternLength();

    // One instrument in slot 1, notes on track 3
    auto& bass = mtProject.instrument[1];
    newFileManager.setDefaultActiveInstrument(&bass);
    bass.isActive = 1;
    strcpy(bass.sample.file_name, "bass");
    bass.sample.address = externalRamSampleMemory;
    bass.sample.length = 1000;
    bass.reverbSend = 30;
    mtProject.sampleMemory[1].address[0] = mtProject.sampleMemory[1].address[1] = externalRamSampleMemory;
    mtProject.sampleMemory[1].ramFrames = 1000;
    mtProject.used_memory = 2000;
    for (int s = 0; s < 32; s += 4)
    {
        at(2, s).note = 40 + s;
        at(2, s).instrument = 1;
        at(2, s).volume = 70;
        at(2, s).fx[0].type = Sequencer::strFxConsts::FX_TYPE_TEMPO;
        at(2, s).fx[0].value = 60;
        at(2, s).fx[1].type = Sequencer::strFxConsts::FX_TYPE_ROLL;
    }
    at(3, 0).note = 50, at(3, 0).instrument = 1;
    ModuleBase::ip = (InputProcessor*)calloc(1, 4096);
    isBlocked = false, isWide = false, isSilentTake = false, isFailing = false, seconds = 1, popup = "", starts = 0;
    memset(sendMute, 0, sizeof sendMute);
}

int main()
{
    start("The whole track, dry, and Keep");
    const auto before = *sequencer.getActualPattern();
    resample.open();
    CHECK(resample.getStage() == Resample::kChoose && top[7] == "Record" && bottom[0] == "Dry" && bottom[1] == "Cut");
    CHECK(editor.trackerPattern.selectState == 2 && editor.trackerPattern.selectStartTrack == 2);
    sendMute[6] = true;
    press(interfaceButton7);
    CHECK(resample.getStage() == Resample::kRecord && recordedName == "bass_R01" && isBlocked);
    CHECK(saturation == 0 && threshold == 32767 && !isTapeOn && sendMute[2] && !console.isOn() && !compressor.isOn());
    CHECK(recordedGain == 1.0f);
    run();
    CHECK(saturation == 2 && threshold == 20000 && isTapeOn && !sendMute[2] && sendMute[6] && console.isOn() && compressor.isOn());
    CHECK(!exporter.getResampling().isOn);
    CHECK(resample.getStage() == Resample::kCompare && !isBlocked);
    auto& made = mtProject.instrument[0];
    CHECK(made.isActive && made.sample.length == 44100 && !newFileManager.isInstrumentStereo(0));
    CHECK(externalRamSampleMemory[44] == 44 && made.volume == 50 && made.reverbSend == 30);
    CHECK(strcmp(made.sample.file_name, "bass_R01") == 0);
    CHECK(sequencer.isPlay() && bottom[1] == "playing" && bottom[2] == "Alone");
    CHECK(at(2, 0).note == 60 && at(2, 0).instrument == 0 && at(2, 4).note == -1 && at(2, 0).volume == -1);
    CHECK(at(2, 4).fx[0].type == Sequencer::strFxConsts::FX_TYPE_TEMPO && at(2, 4).fx[1].type == 0);
    CHECK(at(3, 0).note == 50);
    press(interfaceButton0);
    CHECK(memcmp(&before.track, &sequencer.getActualPattern()->track, sizeof before.track) == 0 && bottom[0] == "playing");
    CHECK(!newFileManager.isPatternStructChanged(mtProject.values.actualPattern));
    press(interfaceButton1);
    press(interfaceButton2);
    CHECK(bottom[2] == "In the mix" && sequencer.selection.firstTrack == 0 && sequencer.selection.lastTrack == 15);
    press(interfaceButtonPlay);
    CHECK(sequencer.isStop());
    press(interfaceButtonPlay);
    CHECK(sequencer.isPlay());
    press(interfaceButton7);
    CHECK(resample.getStage() == Resample::kOff && sequencer.isStop() && starts == 1);
    CHECK(at(2, 0).note == 60 && newFileManager.isPatternStructChanged(mtProject.values.actualPattern));
    CHECK(mtProject.values.lastUsedInstrument == 0 && fs->files.count(takePath()) == 1);
    newFileManager.undoPattern();
    CHECK(memcmp(&before.track, &sequencer.getActualPattern()->track, sizeof before.track) == 0);

    start("Four steps with effects, wide, Redo, then Cancel");
    const auto original = *sequencer.getActualPattern();
    auto& p = editor.trackerPattern;
    p.selectState = 2, p.selectStartStep = 11, p.selectEndStep = 8, p.selectStartTrack = p.selectEndTrack = 2; // upwards
    isWide = true;
    resample.open();
    while (bottom[0] != "Reverb+Delay")
        press(interfaceButton0);
    press(interfaceButton1);
    CHECK(bottom[1] == "Ring out");
    press(interfaceButton7);
    CHECK(wasRingingOut && saturation == 0 && !sendMute[2]);
    run();
    CHECK(newFileManager.isInstrumentStereo(0) && mtProject.instrument[0].reverbSend == 0);
    CHECK(at(2, 8).note == 60 && at(2, 4).note == 44 && at(2, 12).note == 52);
    const std::string first = takePath();
    press(interfaceButton5);
    run();
    CHECK(resample.getStage() == Resample::kChoose && !mtProject.instrument[0].isActive && fs->files.count(first) == 0);
    CHECK(memcmp(&original.track, &sequencer.getActualPattern()->track, sizeof original.track) == 0);
    press(interfaceButton7);
    run();
    CHECK(resample.getStage() == Resample::kCompare);
    press(interfaceButton6);
    run();
    CHECK(resample.getStage() == Resample::kOff && !mtProject.instrument[0].isActive && !isBlocked);
    CHECK(memcmp(&original.track, &sequencer.getActualPattern()->track, sizeof original.track) == 0);
    CHECK(mtProject.used_memory == 2000 && mtProject.instrument[1].sample.address == externalRamSampleMemory);
    CHECK(!newFileManager.isPatternStructChanged(mtProject.values.actualPattern));

    start("What can go wrong");
    p.actualTrack = 5;
    resample.open();
    CHECK(popup == "There are no notes to record" && resample.getStage() == Resample::kOff);
    p.selectState = 1, p.actualTrack = 9;
    resample.open();
    CHECK(popup == "Only sample tracks can be recorded" && resample.getStage() == Resample::kOff);
    const auto untouched = *sequencer.getActualPattern();
    const auto attempt = [&]() {
        popup = "";
        p.selectState = 1, p.actualTrack = 2;
        resample.open();
        press(interfaceButton7);
        run();
        return resample.getStage() == Resample::kOff && !isBlocked && !mtProject.instrument[0].isActive &&
               memcmp(&untouched.track, &sequencer.getActualPattern()->track, sizeof untouched.track) == 0;
    };
    isSilentTake = true;
    CHECK(attempt() && popup == "Nothing was heard. Is the track muted?");
    isSilentTake = false, isFailing = true;
    CHECK(attempt() && popup == "Recording failed");
    isFailing = false, seconds = 23;
    CHECK(attempt() && popup == "This is too long for a sample");
    seconds = 1;
    mtProject.instrument[1].sample.length = mtProject.sampleMemory[1].ramFrames = SAMPLE_MEMORY_SIZE / 2 - 20000;
    mtProject.used_memory = SAMPLE_MEMORY_SIZE - 40000;
    CHECK(attempt() && popup == "There is not enough sample memory");
    for (auto& i : mtProject.instrument)
        i.isActive = 1;
    popup = "", p.selectState = 1, p.actualTrack = 2;
    resample.open();
    CHECK(popup == "There is no free instrument");

    start("The screen goes away while comparing");
    const auto left = *sequencer.getActualPattern();
    mtConfig.midi.clkIn = 1;
    resample.open();
    press(interfaceButton7);
    run();
    CHECK(at(2, 0).note == 60 && mtConfig.midi.clkIn == 0);
    resample.abort();
    CHECK(memcmp(&left.track, &sequencer.getActualPattern()->track, sizeof left.track) == 0);
    CHECK(resample.getStage() == Resample::kOff && mtConfig.midi.clkIn == 1);

    printf("As loud as before, at any track volume\n");
    {
        double worst = 0;
        int loudest = 0;
        for (int track = 0; track <= 100; track++)
            for (int dry : { 60, 86, 100 })
                for (int headroom = 0; headroom < 2; headroom++)
                {
                    mtProject.values.trackVolume[0] = track, mtProject.values.dryMixVolume = dry;
                    mtProject.values.isHeadroomEnabled = headroom;
                    uint8_t volume;
                    float gain;
                    Resample::matchLevel(0, volume, gain);
                    const double way = mixAmpLogValues[track] * mixAmpLogValues[dry] * (headroom ? 0.70795 : 1);
                    if (way > 0)
                        worst = fmax(worst, fabs(20 * log10(gain * ampLogValues[volume] * way)));
                    if (track > 60 && dry >= 86)
                        loudest = std::max<int>(loudest, gain > 1);
                }
        printf("  off by %.3f dB at most\n", worst);
        CHECK(worst < 0.03 && loudest == 0);
    }
    printf("What is measured in the recording, and when its tail is over\n");
    {
        int16_t block[2 * AUDIO_BLOCK_SAMPLES];
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
            block[2 * i] = block[2 * i + 1] = i * 100;
        exporter.resampling = {};
        exporter.resampling.gain = 0.5f;
        exporter.measure(block);
        CHECK(exporter.resampling.frames == 128 && exporter.resampling.peak == 6350 && !exporter.resampling.isStereo);
        CHECK(block[2] == 50 && block[255] == 6350);
        block[7]++;
        exporter.resampling.gain = 100.0f;
        exporter.measure(block);
        CHECK(exporter.resampling.isStereo && exporter.resampling.peak == 32767);

        const auto blocksUntilOver = [](int silentFrom) {
            exporter.consecutiveEmptyBuffers = 0;
            for (exporter.buffersAfterStop = 1; exporter.buffersAfterStop < 10000; exporter.buffersAfterStop++)
                if (exporter.isTailOver(exporter.buffersAfterStop >= silentFrom))
                    return exporter.buffersAfterStop;
            return -1;
        };
        exporter.resampling.isRingingOut = false;
        CHECK(blocksUntilOver(1) == 1);
        exporter.resampling.isRingingOut = true;
        printf("  a tail of 1 s takes %d blocks, one without end %d\n", blocksUntilOver(344), blocksUntilOver(100000));
        CHECK(blocksUntilOver(344) > 344 && blocksUntilOver(344) < 600 && blocksUntilOver(100000) == 3440);
        exporter.resampling = {};
    }

    char name[SAMPLE_NAME_SIZE];
    Resample::makeName("kick_R04", 7, name);
    CHECK(strcmp(name, "kick_R07") == 0);
    Resample::makeName("a very long name of a sample 123", 2, name);
    CHECK(strlen(name) == 30 && strcmp(name + 26, "_R02") == 0);
    Resample::makeName("", 1, name);
    CHECK(strcmp(name, "track_R01") == 0);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
