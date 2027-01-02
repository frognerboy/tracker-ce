#include "performanceMode/songPerform.h"

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"
#include "performanceMode/performMoves.h"
#include "performanceMode/performanceEngine.h"

#include <algorithm>
#include <cr_section_macros.h>
#include <cstdio>
#include <cstring>

SongPerform songPerform;

__NOINIT(EXTERNAL_RAM) static PerformState states[SongPerform::kMaxStates];
// For each slot, 1 and up is a state
__NOINIT(EXTERNAL_RAM) static uint8_t lists[SongPerform::kLists][SONG_MAX];

//======================================================================================
int PerformState::getCount() const
{
    int count = 0;
    while (count < kMaxFx && fx[count] != 0)
    {
        count++;
    }
    return count;
}

int PerformState::find(uint8_t wanted) const
{
    for (int i = 0; i < kMaxFx && fx[i] != 0; i++)
    {
        if (fx[i] == wanted)
        {
            return i;
        }
    }
    return -1;
}

void PerformState::add(uint8_t newFx, int newValue)
{
    const int place = getCount();
    if (place < kMaxFx && newFx != 0 && newValue != 0 && find(newFx) < 0)
    {
        fx[place] = newFx;
        value[place] = std::clamp(newValue, -128, 127);
    }
}

bool PerformState::operator==(const PerformState& other) const
{
    return tracks == other.tracks && memcmp(fx, other.fx, sizeof(fx)) == 0 &&
           memcmp(value, other.value, sizeof(value)) == 0;
}

//======================================================================================
const PerformState* SongPerform::get(int slot) const
{
    const int number = isUsed && slot >= 0 && slot < SONG_MAX ? lists[kSong][slot] : 0;
    return number != 0 ? &states[number - 1] : nullptr;
}

void SongPerform::noteChange()
{
    isUsed = false;
    for (const uint8_t number : lists[kSong])
    {
        isUsed |= number != 0;
    }
    version = version + 1;
}

bool SongPerform::set(int slot, const PerformState& state)
{
    int number = 0;
    if (!state.isEmpty())
    {
        bool isInUse[kMaxStates + 1] = {};
        for (const auto& list : lists)
        {
            for (const uint8_t used : list)
            {
                isInUse[used] = true;
            }
        }
        int unused = 0;
        for (int i = 1; i <= kMaxStates && number == 0; i++)
        {
            if (!isInUse[i])
            {
                unused = unused == 0 ? i : unused;
            }
            else if (states[i - 1] == state)
            {
                number = i;
            }
        }
        if (number == 0 && unused == 0)
        {
            return false;
        }
        if (number == 0)
        {
            number = unused;
            states[number - 1] = state; // no slot has it yet
        }
    }
    lists[kSong][slot] = number;
    noteChange();
    return true;
}

void SongPerform::clear()
{
    memset(lists[kSong], 0, SONG_MAX);
    noteChange();
}

void SongPerform::insertSlot(int slot)
{
    uint8_t* const song = lists[kSong];
    memmove(song + slot + 1, song + slot, SONG_MAX - 1 - slot);
    song[slot] = 0;
    version = version + 1;
}

void SongPerform::removeSlot(int slot)
{
    uint8_t* const song = lists[kSong];
    memmove(song + slot, song + slot + 1, SONG_MAX - 1 - slot);
    song[SONG_MAX - 1] = 0;
    version = version + 1;
}

void SongPerform::remember(List list, int place, int slot, int count)
{
    memcpy(lists[list] + place, lists[kSong] + slot, count);
}

void SongPerform::bringBack(List list, int place, int slot, int count)
{
    memcpy(lists[kSong] + slot, lists[list] + place, count);
    noteChange();
}

//======================================================================================
// Only what is different, so that an effect that goes on is not interrupted
void SongPerform::change(const PerformState& from, const PerformState& to)
{
    // First what ends: the three filters are one, and ending one would end the next.
    for (int i = 0; i < PerformState::kMaxFx && from.fx[i] != 0; i++)
    {
        const uint8_t fx = from.fx[i];
        const bool isLeft = to.find(fx) < 0;
        if (performance.isGlobalFx(fx))
        {
            if (isLeft)
            {
                performance.resetGlobalFxValue(fx);
            }
            continue;
        }
        const uint16_t ending = from.tracks & (isLeft ? 0xFFFF : ~to.tracks);
        for (int track = 0; ending >> track != 0; track++)
        {
            if (ending >> track & 1)
            {
                performance.resetFxOnTrack(fx, track);
            }
        }
    }
    for (int i = 0; i < PerformState::kMaxFx && to.fx[i] != 0; i++)
    {
        const uint8_t fx = to.fx[i];
        const int before = from.find(fx);
        const bool isSame = before >= 0 && from.value[before] == to.value[i];
        if (performance.isGlobalFx(fx))
        {
            if (!isSame)
            {
                performance.loadGlobalFxValue(fx, to.value[i]);
            }
            continue;
        }
        const uint16_t starting = to.tracks & (isSame ? ~from.tracks : 0xFFFF);
        for (int track = 0; starting >> track != 0; track++)
        {
            if (starting >> track & 1)
            {
                performance.setFxOnTrack(fx, track, to.value[i]);
            }
        }
    }
}

void SongPerform::switchTo(const PerformState& state)
{
    change(played, state);
    played = state;
    isOrderChanged = performance.hasPlayOrder(state);
    isLettingGo = false;
}

bool SongPerform::goTo(int slot)
{
    if ((slot == playedSlot && version == playedVersion) || (!isUsed && played.isEmpty()))
    {
        isLettingGo = false;
        return false;
    }
    playedSlot = slot;
    playedVersion = version;

    const PerformState* const state = get(slot);
    const bool wasOrderChanged = isOrderChanged;
    switchTo(state != nullptr ? *state : PerformState());
    return wasOrderChanged || isOrderChanged;
}

void SongPerform::endNow()
{
    if (isLettingGo)
    {
        DISABLE_GLOBAL_INTERRUPTS();
        goTo(-1);
        performMoves.end();
        isLettingGo = false;
        ENABLE_GLOBAL_INTERRUPTS();
    }
}

void SongPerform::update()
{
    constexpr uint32_t kFadeOutMs = 2000;
    if (isLettingGo && sinceStop > kFadeOutMs)
    {
        endNow();
    }
}

PerformState SongPerform::takeOver()
{
    const PerformState state = played;
    played = {};
    isOrderChanged = false;
    isLettingGo = false;
    playedVersion = version - 1; // whatever comes next is new
    return state;
}

int SongPerform::getPlayed(uint8_t fx, int track) const
{
    const int place = played.tracks >> track & 1 ? played.find(fx) : -1;
    return place >= 0 ? played.value[place] : 0;
}

void SongPerform::handOver(const PerformState& state)
{
    played = state;
    isOrderChanged = performance.hasPlayOrder(state);
    playedVersion = version - 1;
}

//======================================================================================
// The file, next to the patterns. It has the song that it belongs to: another firmware may have moved
// the slots, and settings must not turn up at a slot that is not theirs.
struct SongPerformFile
{
    static constexpr uint16_t kVersion = 1;
    struct Header
    {
        char id[4];
        uint16_t version;
        uint16_t statesCount;
        uint32_t size; // of everything
        uint32_t sum;
        uint8_t playlist[SONG_MAX];
        uint8_t stateOfSlot[SONG_MAX];
        uint8_t reserved[2];
    } header;
    PerformState states[SongPerform::kMaxStates];
};
static_assert(sizeof(PerformState) == 26 && sizeof(SongPerformFile::Header) == 528);

// Between the steps of other work on files nothing is in this buffer.
extern uint8_t externalRamFileManagerSrcBuff[READ_WRITE_BUFOR_SIZE];
static SongPerformFile& image = *(SongPerformFile*)externalRamFileManagerSrcBuff;
static_assert(sizeof(SongPerformFile) <= READ_WRITE_BUFOR_SIZE);

// The slots that the file in the workspace is for
__NOINIT(EXTERNAL_RAM) static uint8_t savedPlaylist[SONG_MAX];

static uint32_t getSum()
{
    uint32_t sum = 1;
    for (size_t i = offsetof(SongPerformFile::Header, playlist); i < image.header.size; i++)
    {
        sum = sum * 31 + ((const uint8_t*)&image)[i];
    }
    return sum;
}

size_t SongPerform::writeImage()
{
    SongPerformFile::Header& header = image.header;
    memset(&header, 0, sizeof(header));
    memcpy(header.id, "SPFX", 4);
    header.version = SongPerformFile::kVersion;
    memcpy(header.playlist, mtProject.song.playlist, SONG_MAX);

    uint8_t newNumbers[kMaxStates + 1] = {};
    for (int slot = 0; slot < SONG_MAX && mtProject.song.playlist[slot] != 0; slot++)
    {
        const int number = lists[kSong][slot];
        if (number != 0 && newNumbers[number] == 0)
        {
            PerformState& state = image.states[header.statesCount];
            state = states[number - 1];
            for (uint8_t& fx : state.fx)
            {
                fx = performance.getFileNumber(fx);
            }
            newNumbers[number] = ++header.statesCount;
        }
        header.stateOfSlot[slot] = newNumbers[number];
    }
    header.size = sizeof(header) + header.statesCount * sizeof(PerformState);
    header.sum = getSum();
    return header.size;
}

bool SongPerform::readImage(size_t size)
{
    const SongPerformFile::Header& header = image.header;
    if (size < sizeof(header) || memcmp(header.id, "SPFX", 4) != 0 ||
        header.version != SongPerformFile::kVersion || header.statesCount > kMaxStates ||
        header.size != sizeof(header) + header.statesCount * sizeof(PerformState) ||
        header.size > size || header.sum != getSum())
    {
        return false;
    }
    for (int i = 0; i < header.statesCount; i++)
    {
        // Effects that this model does not have are left out.
        PerformState& state = states[i];
        state = {};
        state.tracks = image.states[i].tracks;
        for (int place = 0; place < PerformState::kMaxFx; place++)
        {
            const uint8_t fx = performance.fromFileNumber(image.states[i].fx[place]);
            state.add(fx, performance.limitValue(fx, image.states[i].value[place]));
        }
    }
    for (int slot = 0; slot < SONG_MAX; slot++)
    {
        const int number = header.stateOfSlot[slot];
        const bool isValid = number <= header.statesCount && mtProject.song.playlist[slot] != 0 &&
                             header.playlist[slot] == mtProject.song.playlist[slot];
        lists[kSong][slot] = isValid && number != 0 && !states[number - 1].isEmpty() ? number : 0;
    }
    return true;
}

static bool writeFile(const char* path, size_t size)
{
    uint8_t status;
    do
    {
        status = fileTransfer.saveMemoryToFile((uint8_t*)&image, path, size);
    } while (status == fileTransferInProgress);
    return status == fileTransferEnd;
}

static size_t readFile(FileSystem* fileSystem, const char* path)
{
    const size_t size = fileSystem->exists(path) ? fileSystem->getFileSize(path) : 0;
    const bool isRead = size > 0 && size <= sizeof(image) &&
                        fileTransfer.loadFileToMemory(
                          path, (uint8_t*)&image, sizeof(image), fileWholeOnce) == fileTransferEnd;
    return isRead ? size : 0;
}

static void writeProjectPath(char* path, size_t size)
{
    snprintf(path,
             size,
             cProjectsSongPerformFileFormat,
             newFileManager.getCurrentProjectPath(),
             newFileManager.getCurrentProjectName());
}

void SongPerform::load()
{
    memset(lists, 0, sizeof(lists));
    memset(&image.header, 0, sizeof(image.header));
    readImage(readFile(fileSystem, cWorkspaceSongPerformFilePath));
    memcpy(savedPlaylist, image.header.playlist, SONG_MAX);
    noteChange();
    savedVersion = version;
}

// A song without settings has no file.
bool SongPerform::save(const char* path)
{
    if (!isUsed)
    {
        return !fileSystem->exists(path) || fileSystem->remove(path);
    }
    return writeFile(path, writeImage());
}

// The song is saved with the project, and its slots may have changed without the settings.
bool SongPerform::saveToWorkspace()
{
    if (savedVersion != version ||
        (isUsed && memcmp(savedPlaylist, mtProject.song.playlist, SONG_MAX) != 0))
    {
        const uint32_t newVersion = version;
        if (!save(cWorkspaceSongPerformFilePath))
        {
            return false;
        }
        savedVersion = newVersion;
        memcpy(savedPlaylist, mtProject.song.playlist, SONG_MAX);
    }
    return true;
}

bool SongPerform::saveToProject()
{
    char path[PATCH_SIZE];
    writeProjectPath(path, sizeof(path));
    return save(path);
}

// Before the project itself is loaded from the workspace
void SongPerform::copyFromProject()
{
    char path[PATCH_SIZE];
    writeProjectPath(path, sizeof(path));
    const size_t size = readFile(fileSystem, path);
    if (size != 0)
    {
        writeFile(cWorkspaceSongPerformFilePath, size);
    }
    else if (fileSystem->exists(cWorkspaceSongPerformFilePath))
    {
        fileSystem->remove(cWorkspaceSongPerformFilePath);
    }
}
