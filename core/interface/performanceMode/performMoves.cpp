#include "performanceMode/performMoves.h"

#include "core/interfacePopups.h"
#include "fileManager.h"
#include "performanceMode/performanceEngine.h"

#include <cr_section_macros.h>
#include <cstring>

PerformMoves performMoves;

// For each effect, the tracks on which a move lasts
static constexpr int kMaxFx = 48;
#ifdef PLATFORM_IMX
__NOINIT(EXTERNAL_RAM) // the other memory is full
#endif
static uint8_t lasting[kMaxFx];

void PerformMoves::init()
{
    memset(lasting, 0, sizeof(lasting));
}

const char* PerformMoves::getName(uint8_t type)
{
    return performance.getFxName(performance.fromFileNumber(type - kFirstType));
}

int PerformMoves::find(const Step& step, uint8_t type)
{
    return step.fx[0].type == type ? 0 : step.fx[1].type == type ? 1 : -1;
}

static uint8_t getType(uint8_t fx)
{
    return PerformMoves::kFirstType + cPerformEngine::getFileNumber(fx);
}

//======================================================================================
// What is played by hand comes first. 0: what the slot of the song has for the track is back.
AUDIO_CORE_FLASH void PerformMoves::set(uint8_t fx, int track, int value)
{
    const bool isByHand = sequencer.isPerformanceMode() && performance.isHeld(fx, track);
    const uint8_t bit = 1 << track;
    if (value == 0)
    {
        const bool wasLasting = lasting[fx] & bit;
        lasting[fx] &= ~bit;
        if (!wasLasting || isByHand)
        {
            return;
        }
        for (int other = 1; other < performance.getFxCount() && value == 0; other++)
        {
            if (other == fx || performance.isReplacing(fx, other))
            {
                value = songPerform.getPlayed(other, track);
                if (value != 0)
                {
                    fx = other;
                }
            }
        }
        if (value == 0)
        {
            performance.resetFxOnTrack(fx, track);
            return;
        }
    }
    else
    {
        if (isByHand)
        {
            return;
        }
        for (int other = 1; other < performance.getFxCount(); other++)
        {
            if (performance.isReplacing(fx, other))
            {
                lasting[other] &= ~bit;
            }
        }
        lasting[fx] |= bit;
    }
    performance.setFxOnTrack(fx, track, value);
}

AUDIO_CORE_FLASH void PerformMoves::play(bool isBeginning)
{
    for (int track = 0; track < kSampleTracks; track++)
    {
        const int row = kSampleTracks + track;
        const auto& playerRow = sequencer.player.track[row];
        const bool isOn = row < getProjectMaxTracks() && playerRow.isActive &&
                          !mtProject.values.midiTrackMute[track];
        const Step& step = sequencer.getActualPattern()->track[row].step[playerRow.actual_pos];
        for (int fx = 1; isBeginning && fx < performance.getFxCount(); fx++)
        {
            if ((lasting[fx] >> track & 1) && (!isOn || find(step, getType(fx)) < 0))
            {
                set(fx, track, 0);
            }
        }
        for (int i = 0; isOn && i < Sequencer::kStepFxSlots; i++)
        {
            const auto& move = step.fx[i];
            const uint8_t fx =
              isMove(move.type) ? performance.fromFileNumber(move.type - kFirstType) : 0;
            if (fx != 0 && performance.canBeMove(fx))
            {
                set(fx, track, performance.limitValue(fx, move.value - kOff));
            }
        }
    }
}

void PerformMoves::end()
{
    for (int fx = 1; fx < performance.getFxCount(); fx++)
    {
        for (int track = 0; track < kSampleTracks; track++)
        {
            set(fx, track, 0);
        }
    }
}

//======================================================================================
void PerformMoves::startRecording()
{
    const char* const problem =
      getProjectMaxTracks() < kAllTracks         ? "Moves need 16 tracks"
      : sequencer.isSongMode()                   ? "Play a pattern, not the song"
      : sequencer.isPerformancePatternChanged()  ? "All tracks must be of one pattern"
                                                 : nullptr;
    if (problem != nullptr)
    {
        mtPopups.show(0, problem, 3);
        return;
    }
    newFileManager.storePatternUndoRevision(cFileManager::undoMergeNever);
    isArmed = true;
    hasMoves = isFull = false;
    pattern = mtProject.values.actualPattern;
    lastStep = -1;
    before = {};
}

// Written to the card at once: Performance may load the pattern again when it ends.
void PerformMoves::stopRecording()
{
    if (!isArmed)
    {
        return;
    }
    isArmed = false;
    newFileManager.saveWorkspacePatternNow(pattern);
    mtPopups.show(0,
                  isFull      ? "Not all moves had room"
                  : hasMoves  ? "Moves are in tracks 9-16"
                              : "No moves recorded",
                  3);
}

// A step has two places for effects. If both are taken, one of the next steps will do.
void PerformMoves::write(int track, int step, uint8_t fx, int value, bool isAfterOn)
{
    auto& to = sequencer.getActualPattern()->track[kSampleTracks + track];
    const int lastStep = Sequencer::getTrackLastStep(sequencer.getActualPattern(), kSampleTracks + track);
    const uint8_t type = getType(fx);
    for (int i = 0; i < 4 && step + i <= lastStep; i++)
    {
        Step& s = to.step[step + i];
        int slot = find(s, type);
        // On and off within one step: it would not be heard at all.
        if (isAfterOn && slot >= 0 && s.fx[slot].value != kOff)
        {
            continue;
        }
        for (int j = 0; j < 2 && slot < 0; j++)
        {
            const uint8_t there = s.fx[j].type;
            const bool isReplaced =
              isMove(there) &&
              performance.isReplacing(fx, performance.fromFileNumber(there - kFirstType));
            slot = there == 0 || isReplaced ? j : -1;
        }
        if (slot >= 0)
        {
            s.fx[slot].value = value + kOff;
            s.fx[slot].type = type;
            newFileManager.setActualPatternStructChanged();
            hasMoves = true;
            return;
        }
    }
    isFull = true;
}

void PerformMoves::record(const PerformState& state, int track, int step, bool isNewStep)
{
    Step& s = sequencer.getActualPattern()->track[kSampleTracks + track].step[step];
    const bool wasOn = before.tracks >> track & 1, isOn = state.tracks >> track & 1;
    for (int i = 0; i < state.getCount(); i++)
    {
        const uint8_t fx = state.fx[i];
        if (!isOn || !performance.canBeMove(fx))
        {
            continue;
        }
        const int place = wasOn ? before.find(fx) : -1;
        const bool isChanged = place < 0 || before.value[place] != state.value[i];
        if (isNewStep)
        {
            // What was recorded there before gives way to what is held now.
            for (auto& move : s.fx)
            {
                const int old =
                  isMove(move.type) ? performance.fromFileNumber(move.type - kFirstType) : 0;
                if (old == fx || (old != 0 && performance.isReplacing(fx, old)))
                {
                    move.type = 0;
                    move.value = 0;
                    newFileManager.setActualPatternStructChanged();
                }
            }
        }
        if (isChanged || (isNewStep && step == 0)) // the beginning ends what lasts
        {
            write(track, step, fx, state.value[i]);
        }
    }
    for (int i = 0; wasOn && i < before.getCount(); i++)
    {
        const uint8_t fx = before.fx[i];
        bool isReplaced = false;
        for (int j = 0; isOn && j < state.getCount(); j++)
        {
            isReplaced |= state.fx[j] == fx || performance.isReplacing(state.fx[j], fx);
        }
        if (!isReplaced && performance.canBeMove(fx))
        {
            write(track, step, fx, 0, !isNewStep);
        }
    }
}

void PerformMoves::update()
{
    if (!isArmed)
    {
        return;
    }
    if (!sequencer.isPlay())
    {
        if (lastStep >= 0)
        {
            stopRecording();
        }
        return;
    }
    if (pattern != mtProject.values.actualPattern || sequencer.isSongMode() ||
        sequencer.isPerformancePatternChanged())
    {
        if (pattern == mtProject.values.actualPattern && !sequencer.isPerformancePatternChanged())
        {
            stopRecording();
        }
        isArmed = false; // what plays now must not be written over the pattern
        return;
    }
    const PerformState state = performance.getState();
    const int step = sequencer.getNearestStep();
    const int length = sequencer.getPatternLength();
    // The screen may have kept the main loop busy for some steps.
    for (int i = 0; i < 16 && lastStep >= 0 && lastStep != step && (lastStep + 1) % length != step; i++)
    {
        lastStep = (lastStep + 1) % length;
        recordAll(before, lastStep, true);
    }
    if (step != lastStep || !(state == before))
    {
        recordAll(state, step, step != lastStep);
        lastStep = step;
        before = state;
    }
}

bool PerformMoves::isLasting(uint8_t fx, int track) const
{
    for (int other = 1; track < kSampleTracks && other < performance.getFxCount(); other++)
    {
        if ((lasting[other] >> track & 1) && (other == fx || performance.isReplacing(fx, other)))
        {
            return true;
        }
    }
    return false;
}

void PerformMoves::onEndedByHand(uint8_t fx)
{
    for (int track = 0; track < kSampleTracks; track++)
    {
        if (!isLasting(fx, track) || performance.getTrackState(track) == 0)
        {
            continue;
        }
        for (int other = 1; other < performance.getFxCount(); other++)
        {
            if (!(lasting[other] >> track & 1) || (other != fx && !performance.isReplacing(fx, other)))
            {
                continue;
            }
            DISABLE_GLOBAL_INTERRUPTS();
            lasting[other] &= ~(1 << track);
            ENABLE_GLOBAL_INTERRUPTS();
            if (isArmed && lastStep >= 0)
            {
                const int last =
                  Sequencer::getTrackLastStep(sequencer.getActualPattern(), kSampleTracks + track);
                write(track, sequencer.getNearestStep() % (last + 1), other, 0);
            }
        }
    }
}

void PerformMoves::recordAll(const PerformState& state, int step, bool isNewStep)
{
    for (int track = 0; track < kSampleTracks; track++)
    {
        const int last = Sequencer::getTrackLastStep(sequencer.getActualPattern(), kSampleTracks + track);
        record(state, track, step % (last + 1), isNewStep);
    }
}
