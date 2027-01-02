// The pads in the Sample Loader: what they play is what is in the file, for every kind of file
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "mtPadBoard.h"
#include "mtStructs.h"
#include "sampleImporter/filePads.h"
#include "wavHeaderReader.h"
#include <cmath>
#include <cstdio>

static struct Clock { Clock() { elapsedMillis::init(&fakeTimer), elapsedMicros::init(&fakeTimer); } } clockBeforeAll __attribute__((init_priority(101)));
strMtProject mtProject;
strMtConfig mtConfig;
alignas(32) uint8_t externalRamScratchBuff[768 * 1024];

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static int opened = 0, closed = 0;
static size_t bytesRead = 0;
struct Card : FakeFileSystem
{
    std::tuple<bool, FileHandle> openFile(const char* p, FileOpenMode m, FileHandle* io) override
    {
        auto r = FakeFileSystem::openFile(p, m, io);
        opened += std::get<0>(r);
        return r;
    }
    int32_t readFile(void* b, size_t n, FileHandle h) override
    {
        const uint8_t* at = (uint8_t*)b;
        if (n > 1000 && (at < externalRamScratchBuff || at + n > externalRamScratchBuff + 320 * 1024 || (uintptr_t)at % 4)) failures++, printf("  FAIL  read to a wrong place\n");
        int32_t r = FakeFileSystem::readFile(b, n, h);
        return bytesRead += r, r;
    }
    void closeFile(FileHandle h, bool d) override { closed++, FakeFileSystem::closeFile(h, d); }
};
bool readHeader(strWavFileHeader* h, FileSystem::FileHandle f) { return readHeader(h, newFileManager.getFileSystem(), f); }

struct Note { int note, length, velocity, pad; const int16_t *left, *right; };
static std::vector<Note> notes;
static std::vector<int> stops;
void cMtPadBoard::startNoteWithoutInstrument(uint8_t n, std::vector<int16_t*> a, uint32_t l, int8_t v, int16_t s, bool) { notes.push_back({ n, (int)l, v, s, a[0], a[1] }); }
void cMtPadBoard::stopInstrument(int16_t p) { stops.push_back(p); }
uint8_t cMtPadBoard::getNoteFromPad(int8_t p, bool) { return 48 + p; }

static double wave(int side, double i) { return 12000 * sin(i * (side ? 0.031 : 0.02)) + 3000 * sin(i * 0.11); }
static void put(std::vector<uint8_t>& f, uint32_t v, int n) { for (int i = 0; i < n; i++) f.push_back(v >> 8 * i); }
static std::vector<uint8_t> wav(int frames, int channels, int bits, bool isFloat, int rate, int odd = 0)
{
    std::vector<uint8_t> f;
    const int bytes = bits / 8, size = frames * channels * bytes;
    put(f, 0x46464952, 4), put(f, 36 + odd + size, 4), put(f, 0x45564157, 4);
    put(f, 0x20746d66, 4), put(f, 16, 4), put(f, isFloat ? 3 : 1, 2), put(f, channels, 2), put(f, rate, 4), put(f, rate * channels * bytes, 4), put(f, channels * bytes, 2), put(f, bits, 2);
    if (odd) { put(f, 0x5453494c, 4), put(f, odd - 8, 4); for (int i = 8; i < odd; i++) f.push_back(0); }
    put(f, 0x61746164, 4), put(f, size, 4);
    for (int i = 0; i < frames; i++)
        for (int c = 0; c < channels; c++)
        {
            const double v = wave(c, i * 44100.0 / rate);
            if (isFloat) { float x = v / 32767; uint32_t u; memcpy(&u, &x, 4); put(f, u, 4); }
            else if (bits == 8) f.push_back(lround(v / 256) + 128);
            else put(f, (uint32_t)(int32_t)lround(v * (1 << (bits - 16))), bytes);
        }
    return f;
}

static Card card;
static FilePads pads;
static void idle(int millis) { for (int i = 0; i < millis; i++) { fakeTimer.now += 1; pads.update(true); } }
static double worst(const Note& n, int fileChannels, int until)
{
    double off = 0;
    const bool isStereo = n.left != n.right;
    for (int i = 0; i < until; i++)
    {
        const double l = wave(0, i), r = fileChannels == 2 ? wave(1, i) : l;
        off = std::max(off, fabs(n.left[i] - (isStereo ? l : (l + r) / 2)));
        if (isStereo) off = std::max(off, fabs(n.right[i] - r));
    }
    return off;
}

int main()
{
    newFileManager.init(&card, nullptr, true);
    mtConfig.general.previewVolume = 86;

    struct { int frames, channels, bits; bool isFloat; int rate, odd; double allowed; } const kinds[] = {
        { 90000, 1, 16, false, 44100, 0, 1.1 }, { 70000, 2, 16, false, 44100, 0, 1.1 }, { 60000, 2, 24, false, 44100, 0, 2.1 }, { 60000, 1, 24, false, 44100, 30, 2.1 },
        { 50000, 2, 32, false, 44100, 0, 2.1 }, { 50000, 2, 32, true, 44100, 0, 2.1 }, { 50000, 1, 8, false, 44100, 0, 130 }, { 60000, 2, 16, false, 48000, 0, 40 },
        { 90000, 2, 24, false, 96000, 0, 40 }, { 20000, 1, 16, false, 22050, 0, 80 }, { 400000, 1, 16, false, 44100, 0, 1.1 }, { 400000, 2, 16, false, 44100, 0, 1.6 }, { 300, 1, 16, false, 44100, 0, 1.1 }, { 7, 1, 16, false, 48000, 0, 9999 },
    };
    for (auto& k : kinds)
    {
        card.files["a.wav"] = wav(k.frames, k.channels, k.bits, k.isFloat, k.rate, k.odd);
        memset(externalRamScratchBuff, 0x55, sizeof(externalRamScratchBuff));
        for (bool isRested : { false, true })
        {
            notes.clear();
            pads.setFile("a.wav");
            if (isRested) idle(300);
            bytesRead = 0;
            pads.press(12);
            const size_t atOnce = bytesRead;
            idle(300);
            const int length = std::min<int64_t>((int64_t)k.frames * 44100 / k.rate, notes.empty() || notes[0].left == notes[0].right ? 155648 : 77824);
            const bool isGood = notes.size() == 1 && notes[0].note == 60 && notes[0].velocity == 50 && notes[0].length == length && worst(notes[0], k.channels, length - (k.rate != 44100 ? 2 : 0)) <= k.allowed && atOnce <= (isRested ? 0 : 33000);
            if (!isGood) printf("  %d frames, %d ch, %d bit, %d Hz: length %d, off %.1f, %zu at once\n", k.frames, k.channels, k.bits, k.rate, notes.empty() ? -1 : notes[0].length, notes.empty() ? -1 : worst(notes[0], k.channels, length - 2), atOnce);
            CHECK(isGood);
            pads.release(12);
        }
    }
    bool isUntouched = true;
    for (size_t i = 320 * 1024; i < sizeof(externalRamScratchBuff); i++) isUntouched &= externalRamScratchBuff[i] == 0x55;
    CHECK(isUntouched); // the names of the files

    printf("An instrument\n");
    for (int channels : { 1, 2 })
    {
        strInstrumentFile image{};
        auto& h = image.instrumentDataAndHeader.instrHeader;
        h.id_file[0] = 'T', h.id_file[1] = 'I', h.type = 1, h.size = sizeof(strInstrument);
        memset(h.fileStructureVersion, INSTRUMENT_FILE_VERSION, 4);
        image.instrumentDataAndHeader.instrument.sample.length = 50000;
        auto& settings = image.instrumentDataAndHeader.instrument;
        settings.endPoint = MAX_16BIT, settings.tuneResample = -12, settings.tune = 3;
        std::vector<uint8_t> f((uint8_t*)&image, (uint8_t*)&image + sizeof(image));
        for (int c = 0; c < channels; c++) for (int i = 0; i < 50000; i++) put(f, (uint16_t)(int16_t)lround(wave(c, i)), 2);
        card.files["b.pti"] = f;
        notes.clear();
        pads.setFile("b.pti");
        pads.press(0);
        idle(100);
        CHECK(notes.size() == 1 && notes[0].note == 48 - 9 && notes[0].length == 50000 && worst(notes[0], channels, 50000) < 1.1 && (notes[0].left != notes[0].right) == (channels == 2));
        pads.release(0);
    }

    printf("A pad that is held plays what the cursor goes to\n");
    card.files["long.wav"] = wav(200000, 1, 16, false, 44100);
    card.files["bad.wav"] = { 1, 2, 3 };
    notes.clear(), stops.clear();
    pads.setFile("long.wav");
    pads.press(5), pads.press(9);
    pads.setFile("a.wav");
    CHECK(notes.size() == 4 && notes[2].pad == 5 && notes[3].pad == 9 && stops.size() == 2);
    pads.setFile("bad.wav"), pads.setFile("");
    CHECK(notes.size() == 4 && stops.size() >= 4);
    pads.setFile("long.wav");
    CHECK(notes.size() == 6);
    CHECK(pads.release(5) && !pads.release(5) && pads.release(9));

    printf("Going through the list quickly reads nothing, and nothing is read while it must not be\n");
    pads.setFile("");
    bytesRead = 0;
    for (int i = 0; i < 50; i++) pads.setFile(i & 1 ? "long.wav" : "a.wav"), idle(20);
    CHECK(bytesRead == 0);
    for (int i = 0; i < 200; i++) fakeTimer.now += 1, pads.update(false);
    CHECK(bytesRead == 0);
    fakeTimer.now += 1, pads.update(true);
    CHECK(bytesRead > 0 && bytesRead <= 20000);

    printf("A high note has more of it before it starts, and a card that is pulled out gives silence\n");
    pads.forget();
    bytesRead = 0;
    pads.press(47);
    CHECK(bytesRead >= 2 * 44100 / 20 * 7);
    pads.releaseAll();
    pads.setFile("long.wav");
    pads.press(12);
    card.failReadsFrom = "long";
    idle(200);
    CHECK(notes.back().left[100] != 0 && notes.back().left[notes.back().length - 1] == 0);
    card.failReadsFrom = "";
    pads.setFile("");
    CHECK(opened == closed);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
