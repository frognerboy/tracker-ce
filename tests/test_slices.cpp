// Auto-slice: a sample that is streamed gets the same slices as one in memory, and nothing else is touched
#include "FakeTimer.h"
#include "VoiceStreamManager.h"
#include "mtSliceDetector.h"
#include "mtSliceManager.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static struct Clock { Clock() { elapsedMillis::init(&fakeTimer), elapsedMicros::init(&fakeTimer); } } clockBeforeAll __attribute__((init_priority(101)));
strMtProject mtProject;
static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static std::vector<int16_t> sample;
static uint32_t biggestRead = 0;
static bool isInPlace = true;
bool VoiceStreamManager::readInstrumentFramesBlocking(int instrument, int, uint32_t from, uint32_t count, int16_t* to)
{
    biggestRead = std::max(biggestRead, count);
    isInPlace &= instrument == 5 && (char*)to >= (char*)measureBuffer && (char*)(to + count) <= (char*)measureBuffer + sizeof(measureBuffer);
    for (uint32_t i = 0; i < count; i++) to[i] = from + i < sample.size() ? sample[from + i] : 0;
    return true;
}

static std::vector<int> slice()
{
    strInstrument& instrument = mtProject.instrument[5];
    instrument.sliceNumber = 0;
    mtSliceManager manager;
    manager.autoSlice(&instrument);
    for (int i = 0; i < 100000 && sliceDetector.getState(); i++) sliceDetector.update();
    return std::vector<int>(instrument.slices, instrument.slices + instrument.sliceNumber);
}

int main()
{
    bool isSame = true;
    int found = 0;
    for (int round = 0; round < 60; round++)
    {
        srand(round);
        const int length = 20000 + rand() % 600000;
        sample.assign(length + 20000, 0); // what was read behind the end is silence here
        for (int at = rand() % 9000; at < length; at += 12000 + rand() % 50000)
            for (int i = 0, level = 4000 + rand() % 28000; at + i < length && i < 20000; i++)
                sample[at + i] += (rand() % 2 ? level : -level) * exp(-i / 3000.0) / 2;
        mtProject.instrument[5].sample.length = length;
        mtProject.instrument[5].sample.address = sample.data();
        mtProject.sampleMemory[5].isStreamed = false;
        const auto inMemory = slice();
        mtProject.instrument[5].sample.address = nullptr;
        mtProject.sampleMemory[5].isStreamed = true;
        const auto fromCard = slice();
        isSame &= inMemory == fromCard;
        found += inMemory.size();
    }
    printf("  %d slices in 60 samples, %u samples read at once at most\n", found, biggestRead);
    CHECK(isSame && found > 200);
    CHECK(isInPlace && biggestRead == 4096);

    printf("Longer than the work area of the Sample Editor\n");
    sample.assign(EDIT_BUFF_SIZE + 2000000, 0);
    const int hits[] = { 30000, 1000000, (int)EDIT_BUFF_SIZE + 1000000 };
    for (int at : hits) for (int i = 0; i < 20000; i++) sample[at + i] = (rand() % 2 ? 12000 : -12000) * exp(-i / 4000.0);
    mtProject.instrument[5].sample.length = sample.size();
    const auto slices = slice();
    bool isThere = slices.size() >= 3;
    for (int at : hits)
    {
        bool isNear = false;
        for (int s : slices) isNear |= fabs(s / 65535.0 * sample.size() - at) < 3000;
        isThere &= isNear;
    }
    CHECK(isThere);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
