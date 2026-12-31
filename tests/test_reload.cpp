// Samples after the Sample Editor: only the ones it changed or wrote over are read from the card
// again, and memory is the same as if all of them had been.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "VoiceStreamManager.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtSequencer.h"
#include <cstdio>
#include <random>

strMtProject mtProject;
int16_t externalRamSampleMemory[SAMPLE_MEMORY_SIZE / 2];
int16_t* externalRamEffectsBuff = externalRamSampleMemory + EDIT_BUFF_OFFSET / 2;
int16_t* externalRamSampleMemoryBegin = externalRamSampleMemory;

struct CountingFileSystem : FakeFileSystem
{
    size_t bytesRead = 0;
    int32_t readFile(void* buf, size_t n, FileHandle h) override
    {
        const int32_t result = FakeFileSystem::readFile(buf, n, h);
        bytesRead += result > 0 ? result : 0;
        return result;
    }
};
static CountingFileSystem* fs;

struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); if (!ok || isLoud) printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)
static bool isLoud = true;
static std::mt19937 dice(1);
static int random(int a, int b) { return std::uniform_int_distribution<int>(a, b)(dice); }

static void run()
{
    for (int i = 0; i < 100000 && newFileManager.getCurrentOperation() != fmNoOperation; i++)
        newFileManager.update();
    newFileManager.clearStatus();
}

struct Slot
{
    bool isActive = false, isStereo = false;
    int length = 0, seed = 0;
};
static Slot slots[kSampleInstrumentsCount];
static int16_t value(int seed, int channel, int i) { return seed * 7919 + channel * 101 + i * 31; }

static void start()
{
    fs = new CountingFileSystem;
    memset((void*)&mtProject, 0, sizeof(mtProject));
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    mtProject.max_memory = SAMPLE_MEMORY_SIZE;
}

// Puts the samples of slots[] into memory and on the card
static void fill()
{
    int16_t* address = externalRamSampleMemory;
    for (int s = 0; s < kSampleInstrumentsCount; s++)
    {
        const Slot& slot = slots[s];
        auto& instrument = mtProject.instrument[s];
        instrument.isActive = slot.isActive;
        if (!slot.isActive)
            continue;
        snprintf(instrument.sample.file_name, 20, "sample %d", s);
        instrument.sample.type = mtSampleTypeWaveFile;
        instrument.sample.address = address;
        instrument.sample.length = slot.length;
        instrument.volume = 50;
        auto& memory = mtProject.sampleMemory[s];
        memory.isStreamed = false;
        memory.ramFrames = memory.preCacheFrames = slot.length;
        memory.address[0] = address;
        memory.address[1] = slot.isStereo ? address + slot.length : address;
        for (int c = 0; c <= slot.isStereo; c++)
            for (int i = 0; i < slot.length; i++)
                *address++ = value(slot.seed, c, i);
        newFileManager.setInstrumentStructChanged(s);
        newFileManager.saveInstrumentStructToWorkspace(s);
        while (!newFileManager.saveSampleDataToWorkspace(s))
            ;
    }
    newFileManager.reloadSamplesFromWorkspace();
    run();
}

static bool isAllRight()
{
    uint32_t used = 0;
    const int16_t* address = externalRamSampleMemory;
    for (int s = 0; s < kSampleInstrumentsCount; s++)
    {
        const Slot& slot = slots[s];
        const auto& instrument = mtProject.instrument[s];
        const auto& memory = mtProject.sampleMemory[s];
        if (instrument.isActive != slot.isActive)
            return printf("  slot %d is active: %d\n", s, instrument.isActive), false;
        if (!slot.isActive)
            continue;
        if (instrument.sample.length != (uint32_t)slot.length || memory.ramFrames != (uint32_t)slot.length ||
            instrument.sample.address != address || memory.address[0] != address ||
            memory.address[1] != address + (slot.isStereo ? slot.length : 0) ||
            newFileManager.isInstrumentStereo(s) != slot.isStereo)
            return printf("  slot %d is not in its place\n", s), false;
        for (int c = 0; c <= slot.isStereo; c++)
            for (int i = 0; i < slot.length; i++)
                if (*address++ != value(slot.seed, c, i))
                    return printf("  slot %d has other sound at %d\n", s, i), false;
        used += slot.length * (slot.isStereo ? 4 : 2);
    }
    if (mtProject.used_memory != used)
        return printf("  used %u instead of %u\n", mtProject.used_memory, used), false;
    return true;
}

// What the editor does with its memory
static void writeOver(int instrument)
{
    newFileManager.markSampleMemoryOverwritten(externalRamEffectsBuff, 2 * EDIT_BUFF_SIZE);
    if (instrument >= 0 && mtProject.instrument[instrument].sample.address + slots[instrument].length > externalRamEffectsBuff)
    {
        newFileManager.markSampleMemoryOverwritten(externalRamSampleMemory, slots[instrument].length);
        memset(externalRamSampleMemory, 0x55, slots[instrument].length * 2);
    }
    memset(externalRamEffectsBuff, 0x55, 2 * EDIT_BUFF_SIZE * sizeof(int16_t));
}

static void edit(int s, const Slot& after)
{
    writeOver(s);
    int16_t* left = externalRamEffectsBuff + EDIT_BUFF_SIZE / 2;
    int16_t* right = left + EDIT_BUFF_SIZE;
    for (int i = 0; i < after.length; i++)
        left[i] = value(after.seed, 0, i), right[i] = value(after.seed, 1, i);
    slots[s] = after;
    const bool isStarted = newFileManager.importSampleFromSampleEditor(left, after.isStereo ? right : left, after.length, s);
    if (!isStarted)
        CHECK(!"the save starts");
    run();
    if (!newFileManager.reloadEditedSamples())
        CHECK(!"the reload starts");
    run();
}

static void randomSlots(int count, int longest)
{
    uint32_t used = 0;
    for (int s = 0; s < kSampleInstrumentsCount; s++)
    {
        Slot& slot = slots[s];
        slot = { random(1, kSampleInstrumentsCount) <= count, random(0, 2) == 0, random(1, longest), s + 1 };
        const uint32_t size = slot.length * (slot.isStereo ? 4 : 2);
        if (slot.isActive && used + size > SAMPLE_MEMORY_SIZE)
            slot.isActive = false;
        used += slot.isActive ? size : 0;
    }
}

int main()
{
    elapsedMillis::init(&fakeTimer);

    printf("A small project: 10 samples of a second\n");
    start();
    for (int s = 0; s < 10; s++)
        slots[s] = { true, false, 44100, s + 1 };
    fill();
    CHECK(isAllRight());
    fs->bytesRead = 0;
    edit(3, { true, false, 30000, 77 });
    CHECK(isAllRight());
    printf("  read %d KB\n", (int)fs->bytesRead / 1024);
    CHECK(fs->bytesRead < 70000);
    fs->bytesRead = 0;
    newFileManager.reloadSamplesFromWorkspace();
    run();
    printf("  all of them are %d KB\n", (int)fs->bytesRead / 1024);
    CHECK(isAllRight());

    printf("Preview without Apply, in a project of 9 MB\n");
    start();
    for (int s = 0; s < kSampleInstrumentsCount; s++)
        slots[s] = { true, false, 95000, s + 1 };
    fill();
    CHECK(isAllRight());
    writeOver(40);
    CHECK(newFileManager.isSampleMemoryOverwritten());
    mtProject.instrument[45].cutOff = 0.25f; // turned just now, autosave has not had it yet
    newFileManager.setInstrumentStructChanged(45);
    fs->bytesRead = 0;
    CHECK(newFileManager.reloadOverwrittenSamples());
    run();
    CHECK(isAllRight() && !newFileManager.isSampleMemoryOverwritten());
    CHECK(mtProject.instrument[45].cutOff == 0.25f);
    printf("  read %d KB\n", (int)fs->bytesRead / 1024);

    printf("A sample in an empty slot, and one that is gone from the card\n");
    start();
    for (int s = 0; s < kSampleInstrumentsCount; s++)
        slots[s] = { s % 2 == 0, s % 4 == 0, 120000, s + 1 };
    fill();
    edit(5, { true, true, 20000, 99 });
    CHECK(isAllRight());
    writeOver(-1);
    int gone = -1;
    for (int s = 0; s < kSampleInstrumentsCount; s++)
        if (slots[s].isActive && mtProject.instrument[s].sample.address > externalRamEffectsBuff && gone < 0)
            gone = s;
    char path[255];
    snprintf(path, sizeof path, cWorkspaceInstrumentFileFormatNew, gone + 1);
    CHECK(gone >= 0 && fs->remove(path));
    slots[gone] = {};
    newFileManager.reloadOverwrittenSamples();
    run();
    CHECK(isAllRight()); // without a gap

    printf("400 edits in random projects\n");
    isLoud = false;
    uint64_t read = 0, all = 0;
    for (int project = 0; project < 40; project++)
    {
        start();
        randomSlots(random(1, 48), project % 4 == 0 ? 2000 : project % 4 == 1 ? 40000 : 250000);
        fill();
        CHECK(isAllRight());
        for (int e = 0; e < 10; e++)
        {
            const int s = random(0, kSampleInstrumentsCount - 1);
            uint32_t others = 0;
            for (int i = 0; i < kSampleInstrumentsCount; i++)
                others += i != s && slots[i].isActive ? slots[i].length * (slots[i].isStereo ? 4 : 2) : 0;
            Slot after = { true, random(0, 1) == 1, random(1, 250000), random(100, 9999) };
            if (random(0, 3) == 0 && slots[s].isActive)
                after.length = slots[s].length, after.isStereo = slots[s].isStereo;
            fs->bytesRead = 0;
            if (others + after.length * (after.isStereo ? 4 : 2) > SAMPLE_MEMORY_SIZE || random(0, 4) == 0)
            {
                writeOver(slots[s].isActive ? s : -1);
                newFileManager.reloadOverwrittenSamples();
                run();
            }
            else
            {
                edit(s, after);
            }
            read += fs->bytesRead, all += mtProject.used_memory;
            CHECK(isAllRight());
        }
        fs->files.clear();
    }
    printf("  %d%% of what a full reload reads\n", (int)(read * 100 / all));

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
