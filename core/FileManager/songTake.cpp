#include "songTake.h"
#include "fileManager.h"
#include "fileTransfer.h"
#include "performanceMode/performMoves.h"

#include <algorithm>
#include <cr_section_macros.h>

extern Sequencer::strPattern songTrackCopy[2];
extern uint8_t externalRamFileManagerSrcBuff[];
extern uint8_t externalRamFileManagerBuffL[];
static_assert(READ_WRITE_BUFOR_SIZE >= sizeof(Sequencer::strPattern));

__NOINIT(EXTERNAL_RAM) static uint64_t madeHashes[SONG_MAX];

using Pattern = Sequencer::strPattern;
using Fx = Sequencer::strFxConsts;
static constexpr int kSteps = Sequencer::MAXSTEP + 1;
static Pattern& target = songTrackCopy[1];

static uint64_t hashOf(const Pattern& pattern)
{
    uint64_t hash = 14695981039346656037ull;
    const uint8_t* bytes = (const uint8_t*)pattern.track;
    for (size_t i = 0; i < sizeof(pattern.track); i++)
    {
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
    return hash;
}

bool SongTake::isMade(uint8_t pattern) const
{
    return std::find(made, made + madeCount, pattern) != made + madeCount;
}

// The last few stay in memory: one often goes back and forth between the same ones.
const Pattern* SongTake::read(uint8_t pattern)
{
    Pattern* const buffers[] = { &songTrackCopy[0],
                                 (Pattern*)externalRamFileManagerSrcBuff,
                                 (Pattern*)externalRamFileManagerBuffL };
    for (int i = 0; i < 3; i++)
    {
        if (cached[i] == pattern)
        {
            return buffers[i];
        }
    }
    const int i = nextCache;
    nextCache = (nextCache + 1) % 3;
    newFileManager.readSongPattern(pattern, buffers[i]);
    cached[i] = pattern;
    return buffers[i];
}

void SongTake::addSlot(uint8_t pattern)
{
    if (count >= SONG_MAX)
    {
        isSongFull = true;
        return;
    }
    slots[count++] = pattern;
}

int SongTake::findFreePattern(const Event* events, int eventsCount) const
{
    const uint8_t* const song = mtProject.song.playlist;
    for (int pattern = PATTERN_INDEX_MIN; pattern <= PATTERN_INDEX_MAX; pattern++)
    {
        if (mtProject.values.allPatternsBitmask[pattern - 1] != 0 ||
            mtProject.values.allPatternsBitmaskMidi[pattern - 1] != 0 ||
            pattern == mtProject.values.actualPattern || isMade(pattern) ||
            std::find(song, song + SONG_MAX, pattern) != song + SONG_MAX ||
            std::any_of(events, events + eventsCount, [pattern](const Event& event)
                        { return event.pattern == pattern; }))
        {
            continue;
        }
        const char* name = newFileManager.getPatternsMetadata()->getPatternName(pattern);
        if (name == nullptr || name[0] == 0)
        {
            return pattern;
        }
    }
    return 0;
}

void SongTake::append(const Pattern* from, int step, bool isBeginning)
{
    if (length == kSteps && !flush())
    {
        return;
    }
    // They do not last when a pattern begins again: in one pattern with what came before they are ended.
    // And a pass of more than 128 steps goes on in the next pattern with those that it had.
    Step::strFx moves[kSampleTracks][2] = {};
    if (isBeginning ? length > 0 : length == 0)
    {
        findMoves(moves, isBeginning ? length : kSteps);
    }
    if (length == 0)
    {
        sequencer.clearPattern(&target);
        hasTempo = tempo != 0;
    }
    const uint8_t tempoBefore = tempo;
    const bool isContinued = length == 0 && tempo != 0;
    for (int track = 0; track < kAllTracks; track++)
    {
        auto& to = target.track[track].step[length];
        to = from->track[track].step[step % (Sequencer::getTrackLastStep(from, track) + 1)];
        for (auto& fx : to.fx)
        {
            if (fx.type == Fx::FX_TYPE_TEMPO)
            {
                hasTempo = true;
                tempo = fx.value;
            }
            if (fx.type == Fx::FX_TYPE_BREAK_PATTERN)
            {
                fx = {}; // it has done its work: what comes next follows here
            }
        }
    }
    if (isContinued)
    {
        // A pass of more than 128 steps: the tempo that it had goes on in the next pattern.
        for (auto& track : target.track)
        {
            auto& fx = track.step[0].fx;
            const int slot = fx[0].type == 0 ? 0 : fx[1].type == 0 ? 1 : -1;
            if (slot >= 0)
            {
                fx[slot].type = Fx::FX_TYPE_TEMPO;
                fx[slot].value = tempoBefore;
                break;
            }
        }
    }
    addMoves(moves, isBeginning);
    length++;
}

// The moves of Performance that last at the end of what has been collected, two for each track
void SongTake::findMoves(Step::strFx (&moves)[kSampleTracks][2], int steps) const
{
    memset(moves, 0, sizeof(moves));
    for (int track = 0; track < kSampleTracks; track++)
    {
        uint32_t seen[8] = {};
        int count = 0;
        for (int i = 2 * steps - 1; i >= 0 && count < 2; i--)
        {
            const auto& last = target.track[kSampleTracks + track].step[i / 2].fx[i % 2];
            const bool isNew = !(seen[last.type / 32] >> last.type % 32 & 1);
            seen[last.type / 32] |= 1u << last.type % 32;
            if (isNew && PerformMoves::isMove(last.type) && last.value != PerformMoves::kOff)
            {
                moves[track][count++] = last;
            }
        }
    }
}

void SongTake::addMoves(const Step::strFx (&moves)[kSampleTracks][2], bool isEnding)
{
    for (int track = 0; track < kSampleTracks; track++)
    {
        Step& step = target.track[kSampleTracks + track].step[length];
        for (const auto& move : moves[track])
        {
            const int slot = PerformMoves::find(step, 0);
            if (move.type != 0 && slot >= 0 && PerformMoves::find(step, move.type) < 0)
            {
                step.fx[slot].type = move.type;
                step.fx[slot].value = isEnding ? PerformMoves::kOff : move.value;
            }
        }
    }
}

// Writes what has been collected, or finds that it is there already
bool SongTake::flush()
{
    if (length == 0)
    {
        return !isStopped();
    }
    if (isStopped() || count >= SONG_MAX)
    {
        isSongFull = isSongFull || count >= SONG_MAX;
        length = 0;
        return false;
    }
    target.track[0].length = length - 1;
    sequencer.updateTrackLengths(&target);
    length = 0;

    const uint64_t hash = hashOf(target);
    for (int i = 0; i < madeCount; i++)
    {
        if (madeHashes[i] == hash)
        {
            addSlot(made[i]);
            return true;
        }
    }
    const int pattern = findFreePattern(allEvents, allCount);
    if (pattern == 0)
    {
        isOutOfPatterns = true;
        return false;
    }
    madeHashes[madeCount] = hash;
    made[madeCount++] = pattern;
    if (!newFileManager.writeSongPattern(pattern, &target))
    {
        isCardFailing = true;
        return false;
    }
    addSlot(pattern);
    return true;
}

void SongTake::build(const Event* events,
                     int eventsCount,
                     int stepsOfLast,
                     void (*onProgress)(int percent))
{
    forget();
    isSongFull = isOutOfPatterns = isCardFailing = false;
    allEvents = events;
    allCount = eventsCount;
    length = 0;
    hasTempo = false;
    tempo = 0;
    std::fill(cached, cached + 3, 0);

    for (int first = 0; first < eventsCount && !isStopped();)
    {
        // One pass: up to the next one that begins
        int end = first + 1;
        while (end < eventsCount && events[end].at != 0)
        {
            end++;
        }
        // A pass begins with step 0; "from" says something about the one before it there.
        const auto startOf = [events, first](int i) { return i == first ? 0 : events[i].from; };
        const Event& lastPart = events[end - 1];
        const int startOfLast = startOf(end - 1);
        int stepsOfPart = end < eventsCount ? events[end].from : stepsOfLast; // where it ended
        int steps = 0;
        for (int i = first; i < end - 1; i++)
        {
            steps += events[i + 1].at - startOf(i);
        }
        if (end == eventsCount)
        {
            const int all = read(lastPart.pattern)->track[0].length + 1;
            const int heard = steps + stepsOfPart - startOfLast;
            const bool isFirst = count == 0 && length == 0;
            if (!isFirst && 2 * heard <= steps + all - startOfLast)
            {
                break;
            }
            stepsOfPart = all;
        }
        steps += stepsOfPart - startOfLast;

        if (end - first == 1)
        {
            flush();
            if (!isStopped())
            {
                addSlot(lastPart.pattern);
            }
        }
        else
        {
            if (length + steps > kSteps)
            {
                flush(); // so that a pass is in one pattern
            }
            tempo = 0;
            for (int i = first; i < end && !isStopped(); i++)
            {
                const Pattern* const from = read(events[i].pattern);
                const int partEnd = i + 1 < end ? events[i + 1].at : stepsOfPart;
                for (int step = startOf(i); step < partEnd && !isStopped(); step++)
                {
                    append(from, step, i == first && step == 0);
                }
            }
            tempo = 0;
            if (hasTempo)
            {
                flush(); // the next pattern begins with the tempo of the project
            }
        }
        first = end;
        if (onProgress != nullptr)
        {
            onProgress(first * 100 / eventsCount);
        }
    }
    flush();
}

void SongTake::removeMade()
{
    for (int i = 0; i < madeCount; i++)
    {
        newFileManager.removeSongPattern(made[i]);
    }
    madeCount = 0;
}
