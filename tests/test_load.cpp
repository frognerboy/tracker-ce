// What the Sample Loader makes of a file: the sound of the preview, or the settings of the instrument file
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtAudioEngine.h"
#include "mtStructs.h"
#include <cmath>
#include <cstdio>

static struct Clock { Clock() { elapsedMillis::init(&fakeTimer), elapsedMicros::init(&fakeTimer); } } clockBeforeAll __attribute__((init_priority(101)));
strMtProject mtProject;
strMtConfig mtConfig;
int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];
int16_t* externalRamEffectsBuff = externalRamSampleMemory + EDIT_BUFF_OFFSET / 2;
int16_t* externalRamSampleMemoryBegin = externalRamSampleMemory;
struct FakeCrc : CrcCalculator { uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; } } crc;
static FakeFileSystem card;
bool readHeader(strWavFileHeader* h, FileSystem::FileHandle f) { return readHeader(h, &card, f); }

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static void put(std::vector<uint8_t>& f, uint32_t v, int n) { for (int i = 0; i < n; i++) f.push_back(v >> 8 * i); }
static int value(int i, int c) { return (i * 37 + c * 5000) % 20000 - 10000; }
static std::vector<uint8_t> wav(int frames, int channels)
{
    std::vector<uint8_t> f;
    const int size = frames * channels * 2;
    put(f, 0x46464952, 4), put(f, 36 + size, 4), put(f, 0x45564157, 4), put(f, 0x20746d66, 4), put(f, 16, 4), put(f, 1, 2), put(f, channels, 2), put(f, 44100, 4), put(f, 88200 * channels, 4), put(f, channels * 2, 2), put(f, 16, 2), put(f, 0x61746164, 4), put(f, size, 4);
    for (int i = 0; i < frames; i++) for (int c = 0; c < channels; c++) put(f, value(i, c), 2);
    return f;
}
static bool load(const char* file, bool isLofi = false)
{
    char name[32];
    strcpy(name, file);
    static char* names[1];
    names[0] = name;
    const bool isStarted = newFileManager.importSamplesToProject("Samples", names, 0, 0, 3, 0, MAX_16BIT, isLofi, FileManagerOperation::SampleLoadMode::kRam);
    for (int i = 0; i < 100000 && newFileManager.getCurrentOperation() != fmNoOperation; i++) newFileManager.update();
    newFileManager.clearStatus();
    return isStarted;
}
static void spoil(strInstrument& i)
{
    i.playMode = playModeWavetable, i.sample.type = mtSampleTypeWavetable, i.sample.wavetable_window_size = 256, i.filterEnable = 1, i.cutOff = 0.2f;
    i.startPoint = 9000, i.endPoint = 20000, i.tune = 7, i.volume = 20, i.overdrive = 30, i.envelope[envAmp].attack = 2000, i.sliceNumber = 4;
}

int main()
{
    memset((void*)&mtProject, 0, sizeof(mtProject));
    newFileManager.init(&card, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    mtProject.max_memory = SAMPLE_MEMORY_SIZE / 2;
    for (auto& s : mtProject.sampleMemory) s.address[0] = s.address[1] = externalRamSampleMemory;
    card.files["Samples/mono.wav"] = wav(30000, 1);
    card.files["Samples/wide.wav"] = wav(20000, 2);
    strInstrument& i = mtProject.instrument[3];

    printf("In an empty place, and in the place of an instrument\n");
    CHECK(load("mono.wav") && i.isActive && i.sample.length == 30000);
    const strInstrument fresh = i;
    spoil(i);
    CHECK(load("mono.wav") && memcmp(&i, &fresh, sizeof(i)) == 0);
    bool isSame = true;
    for (int n = 0; n < 30000; n++) isSame &= i.sample.address[n] == value(n, 0);
    CHECK(isSame);
    spoil(i);
    CHECK(load("wide.wav") && i.playMode == fresh.playMode && newFileManager.isInstrumentStereo(3) && i.sample.length == 20000);
    isSame = true;
    for (int n = 0; n < 20000; n++) isSame &= mtProject.sampleMemory[3].address[0][n] == value(n, 0) && mtProject.sampleMemory[3].address[1][n] == value(n, 1);
    CHECK(isSame);

    printf("Keep settings\n");
    mtConfig.general.loadOverSound = kLoadKeepsSettings;
    spoil(i);
    CHECK(load("mono.wav") && i.playMode == playModeWavetable && i.cutOff == 0.2f && i.tune == 7 && i.startPoint == 9000 && i.volume == 20);

    printf("After Lo-Fi a sample is at its own pitch again\n");
    for (int keep : { 0, 1 })
    {
        mtConfig.general.loadOverSound = keep;
        load("mono.wav", true);
        const bool isHalf = i.tuneResample == -12 && i.sample.length == 15000;
        load("mono.wav");
        CHECK(isHalf && i.tuneResample == 0 && i.sample.length == 30000);
    }

    printf("An instrument file has its own settings, whatever is there\n");
    strInstrumentFile image{};
    strInstrument saved = fresh;
    spoil(saved);
    saved.sample.length = 8192;
    auto& h = image.instrumentDataAndHeader.instrHeader;
    h.id_file[0] = 'T', h.id_file[1] = 'I', h.type = 1, h.size = sizeof(strInstrument);
    memset(h.fileStructureVersion, INSTRUMENT_FILE_VERSION, 4);
    image.instrumentDataAndHeader.instrument = saved;
    std::vector<uint8_t> f((uint8_t*)&image, (uint8_t*)&image + sizeof(image));
    for (int n = 0; n < 8192; n++) put(f, value(n, 0), 2);
    card.files["Samples/ppg.pti"] = f;
    for (int keep : { 0, 1 })
    {
        mtConfig.general.loadOverSound = keep;
        load("mono.wav");
        CHECK(load("ppg.pti") && i.playMode == playModeWavetable && i.sample.wavetable_window_size == 256 && i.filterEnable && i.cutOff == 0.2f && i.tune == 7 && i.startPoint == 9000 && i.envelope[envAmp].attack == 2000 && i.volume == 20 && i.sample.length == 8192);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
