#include "sampleImporter/filePads.h"

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "instrumentFileValidation.h"
#include "mtAudioEngine.h"
#include "mtAudioUtil.h"
#include "mtPadBoard.h"
#include "mtStructs.h"
#include "util_math.h"
#include "util_string.h"
#include "wavHeaderReader.h"

#include <algorithm>
#include <cmath>
#include <cstring>

extern uint8_t externalRamScratchBuff[];

namespace
{
// Of the 320 KB for previews from the card. The names of the files are behind them.
constexpr uint32_t kPiece = 16 * 1024; // takes the card about 2 ms
constexpr uint32_t kMemory = 320 * 1024 - kPiece;
constexpr uint32_t kFrames = kMemory / sizeof(int16_t); // 3.5 s, or half of it in stereo
constexpr uint32_t kRestMillis = 60;
constexpr uint64_t kOne = 1ull << 32;

int16_t* memory(int side) { return (int16_t*)externalRamScratchBuff + side * (kFrames / 2); }
uint8_t* piece() { return externalRamScratchBuff + kMemory; }

int16_t getSample(const uint8_t* at, int bytes, bool isFloat)
{
    if (isFloat)
    {
        float value;
        memcpy(&value, at, sizeof(value));
        return value >= 1.0f ? INT16_MAX : value > -1.0f ? (int16_t)(value * INT16_MAX) : -INT16_MAX;
    }
    if (bytes == 1)
    {
        return (int16_t)((at[0] - 128) * 256);
    }
    return (int16_t)(at[bytes - 2] | at[bytes - 1] << 8); // the upper 16 bits
}
} // namespace

void FilePads::setFile(const char* newPath)
{
    const uint64_t held = heldPads;
    forget();
    strncpy(path, newPath, sizeof(path) - 1);
    state = path[0] != '\0' ? kWaiting : kNothing;
    sinceMove = 0;
    for (int pad = 0; pad < kPads; pad++)
    {
        if (held >> pad & 1)
        {
            press(pad);
        }
    }
}

void FilePads::press(uint8_t pad)
{
    if (pad >= kPads)
    {
        return;
    }
    release(pad);
    heldPads |= 1ull << pad;
    if (state == kWaiting && !open())
    {
        state = kNothing;
    }
    if (state == kReading || state == kReady)
    {
        play(pad);
    }
}

bool FilePads::release(uint8_t pad)
{
    if (pad >= kPads || !(heldPads >> pad & 1))
    {
        return false;
    }
    heldPads &= ~(1ull << pad);
    mtPadBoard.stopInstrument(pad);
    return true;
}

void FilePads::releaseAll()
{
    for (int pad = 0; pad < kPads; pad++)
    {
        release(pad);
    }
}

void FilePads::forget()
{
    releaseAll();
    finish();
    if (state != kNothing)
    {
        state = kWaiting;
    }
    sinceMove = 0;
}

void FilePads::update(bool mayRead)
{
    if (!mayRead)
    {
        return;
    }
    if (state == kReading)
    {
        readPiece();
    }
    else if (state == kWaiting && sinceMove > kRestMillis && !open())
    {
        state = kNothing;
    }
}

void FilePads::play(uint8_t pad)
{
    const int note = clamp<int>(mtPadBoard.getNoteFromPad(pad) + tune, MIN_NOTE, MAX_NOTE);
    // The card is faster than any note, but the first piece and some more has to be there.
    readUpTo((uint32_t)(44100 * 0.05f * exp2f(std::max(note - 60, 0) / 12.0f)));
    if (length == 0)
    {
        return;
    }
    // As loud as with the Preview button: there 86 is 0 dB, here it is 50.
    const int volume = mtConfig.general.previewVolume;
    const int velocity = volume == 0 ? 0 : std::max(50 + (volume - 86) * 7 / 8, 1);
    std::vector<int16_t*> addresses = { memory(0), isStereo ? memory(1) : memory(0) };
    mtPadBoard.startNoteWithoutInstrument(
      note, addresses, length, velocity, pad, true);

    // That has changed them, and a song may be playing.
    engine.setLimiterAttack(mtProject.values.limiterAttack);
    engine.setLimiterRelease(mtProject.values.limiterRelease);
    engine.setLimiterThreshold(mtProject.values.limiterThreshold);
    engine.setLimiterSidechain(mtProject.values.limiterSidechain);
}

void FilePads::readUpTo(uint32_t frames)
{
    while (state == kReading && ready < std::min(frames, length) && readPiece())
    {
    }
}

bool FilePads::open()
{
    FileSystem* fs = newFileManager.getFileSystem();
    const auto [isOpen, handle] = fs->openFile(path, FileSystem::FileOpenMode::kRead);
    if (!isOpen)
    {
        return false;
    }
    file = handle;

    bool isGood = false;
    if (hasFileExtension(path, "wav"))
    {
        strWavFileHeader header{};
        if (readHeader(&header, file))
        {
            dataStart = fs->getFileSize(file) - fs->getFileAvailable(file);
            channels = header.numChannels;
            bytes = header.bitsPerSample / 8;
            rate = header.sampleRate;
            isFloat = header.AudioFormat == wavFormatFloat;
            toRight = 0;
            tune = 0;
            isGood = (channels == 1 || channels == 2) && rate >= 4000 && rate <= 192000 &&
                     (isFloat ? bytes == 4
                              : header.AudioFormat == wavFormatPCM && bytes >= 1 && bytes <= 4);
            if (isGood)
            {
                framesInFile = std::min<uint32_t>(header.subchunk2Size, fs->getFileAvailable(file)) /
                               (channels * bytes);
            }
        }
    }
    else if (hasFileExtension(path, "pti"))
    {
        strInstrumentFile image{};
        const uint32_t size = fs->getFileSize(file);
        const int32_t read = fs->readFile(&image, sizeof(image), file);
        InstrumentFileValidation::Result result;
        if (read > 0 && InstrumentFileValidation::validate((const uint8_t*)&image,
                                                           read,
                                                           size,
                                                           sizeof(strInstrument),
                                                           INSTRUMENT_FILE_VERSION,
                                                           result))
        {
            const uint32_t samples = (size - std::min(size, result.dataOffset)) / sizeof(int16_t);
            const strInstrument& instrument = image.instrumentDataAndHeader.instrument;
            framesInFile = instrument.sample.length;
            channels = framesInFile != 0 && samples == framesInFile * 2 ? 2 : 1;
            framesInFile = std::min(framesInFile, samples / channels);
            dataStart = result.dataOffset;
            toRight = channels == 2 ? framesInFile * sizeof(int16_t) : 0;
            tune = instrument.tune + instrument.tuneResample;
            bytes = 2;
            rate = 44100;
            isFloat = false;
            isGood = true;
            if (instrument.playMode <= playModePingpong && instrument.startPoint < instrument.endPoint)
            {
                const uint32_t start = (uint64_t)framesInFile * instrument.startPoint / MAX_16BIT;
                framesInFile = (uint64_t)framesInFile * instrument.endPoint / MAX_16BIT - start;
                dataStart += start * sizeof(int16_t);
            }
        }
    }

    const uint64_t wanted = (uint64_t)framesInFile * 44100 / std::max<uint32_t>(rate, 1);
    if (!isGood || wanted == 0)
    {
        fs->closeFile(file);
        return false;
    }
    // What is too long for stereo is played as the middle of both sides, for twice the time.
    isStereo = channels == 2 && wanted <= kFrames / 2;
    length = std::min<uint64_t>(wanted, kFrames);
    framesRead = ready = framesSeen = 0;
    position = 0;
    step = rate * kOne / 44100;
    state = kReading;
    readPiece();
    return true;
}

// False at the end
bool FilePads::readPiece()
{
    FileSystem* fs = newFileManager.getFileSystem();
    const bool isPlanar = toRight != 0;
    const uint32_t frameSize = isPlanar ? bytes : bytes * channels;
    const uint32_t room = isPlanar ? kPiece / 2 : kPiece;
    // Up to where a sector ends, from there on the card is fastest
    const uint32_t from = dataStart + framesRead * frameSize;
    uint32_t count = std::min((room - from % 512) / frameSize, framesInFile - framesRead);

    uint8_t* const data = piece();
    const uint8_t* right = data + (isPlanar ? kPiece / 2 : bytes * (channels - 1));
    bool isRead = count > 0;
    for (int side = 0; isRead && side < (isPlanar ? 2 : 1); side++)
    {
        isRead = fs->seekFile(from + side * toRight, file) &&
                 fs->readFile(data + side * (kPiece / 2), count * frameSize, file) ==
                   (int32_t)(count * frameSize);
    }
    if (!isRead)
    {
        // The end, or the card is gone: silence from here on
        for (uint32_t i = ready; i < length; i++)
        {
            memory(0)[i] = 0;
            if (isStereo)
            {
                memory(1)[i] = 0;
            }
        }
        ready = length;
        finish();
        state = kReady;
        return false;
    }

    const uint8_t* left = data;
    for (uint32_t i = 0; i < count && ready < length; i++)
    {
        const int16_t l = getSample(left, bytes, isFloat);
        addFrame(l, channels == 2 ? getSample(right, bytes, isFloat) : l);
        left += frameSize;
        right += frameSize;
    }
    framesRead += count;
    if (framesRead == framesInFile)
    {
        for (int i = 0; i < 2 && step != kOne; i++)
        {
            addFrame(around[0][3], around[1][3]);
        }
    }
    if (ready == length)
    {
        finish();
        state = kReady;
    }
    return state == kReading;
}

void FilePads::finish()
{
    if (state == kReading)
    {
        newFileManager.getFileSystem()->closeFile(file);
    }
}

void FilePads::store(int16_t left, int16_t right)
{
    if (ready < length)
    {
        if (isStereo)
        {
            memory(0)[ready] = left;
            memory(1)[ready] = right;
        }
        else
        {
            memory(0)[ready] = (left + right) >> 1;
        }
        ready++;
    }
}

void FilePads::addFrame(int16_t left, int16_t right)
{
    if (step == kOne)
    {
        store(left, right);
        return;
    }
    for (int i = 0; i < 4; i++)
    {
        const bool isNew = i == 3 || framesSeen == 0;
        around[0][i] = isNew ? left : around[0][i + 1];
        around[1][i] = isNew ? right : around[1][i + 1];
    }
    framesSeen++;
    // around[][1] is frame framesSeen - 3 now.
    while (framesSeen >= 3 && position >> 32 == framesSeen - 3 && ready < length)
    {
        const float part = (float)(uint32_t)position * (1.0f / 4294967296.0f);
        store(interpolateCubic(around[0][0], around[0][1], around[0][2], around[0][3], part),
              interpolateCubic(around[1][0], around[1][1], around[1][2], around[1][3], part));
        position += step;
    }
}
