#include "patternEditor/resample.h"
#include "patternEditor/patternEditor.h"

#include "ampLogarythmicValues.h"
#include "core/interfacePopups.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "mtAudioExport.h"

#include <algorithm>
#include <cr_section_macros.h>
#include <cstdio>
#include <cstring>

// Not among the initialised data: that shares the lower half of the memory, which is nearly full.
Resample resample;
static cPatternEditor* const PTE = &patternEditor;

using Step = Sequencer::strPattern::strTrack::strStep;
__NOINIT(EXTERNAL_RAM) static Step originalSteps[kSampleTracks][128];
static_assert(Sequencer::MAXSTEP + 1 == 128);

static constexpr int kRecordedNote = 60; // plays a sample as it was recorded

extern void sendSelection();
extern uint8_t isMultiSelection();

static void functSound() { resample.changeSound(1); }
static void functSoundWheel(int16_t value) { resample.changeSound(value > 0 ? 1 : -1); }
static void functTail() { resample.changeTail(); }
static void functRecord() { resample.record(); }
static void functOriginal() { resample.compare(false); }
static void functNew() { resample.compare(true); }
static void functCompany() { resample.changeCompany(); }
static void functPlay() { resample.togglePlay(); }
static void functKeep() { resample.keep(); }
static void functCancel() { resample.cancel(); }
static void functRedo() { resample.redo(); }

Step& Resample::at(int track, int step)
{
    return sequencer.getActualPattern()->track[track].step[step];
}

void Resample::matchLevel(int track, uint8_t& volume, float& gain)
{
    float onTheWay = mixAmpLogValues[mtProject.values.trackVolume[track]] *
                     mixAmpLogValues[mtProject.values.dryMixVolume];
    if (mtProject.values.isHeadroomEnabled)
    {
        onTheWay *= 0.70795f; // -3 dB
    }
    // The lowest volume that needs no gain in the recording, so that it cannot clip
    volume = 1;
    while (volume < 100 && ampLogValues[volume] * onTheWay < 0.999f)
    {
        volume++;
    }
    const float level = ampLogValues[volume] * onTheWay;
    gain = level > 0.0f ? 1.0f / level : 1.0f;
    if (gain > 0.998f && gain < 1.002f)
    {
        gain = 1.0f;
    }
}

void Resample::makeName(const char* original, int number, char* name)
{
    int length = strnlen(original, SAMPLE_NAME_SIZE - 1);
    // A recording of a recording: bass_R01 becomes bass_R02
    if (length > 4 && original[length - 4] == '_' && original[length - 3] == 'R')
    {
        length -= 4;
    }
    length = std::min<int>(length, SAMPLE_NAME_SIZE - 1 - 4);
    if (length == 0)
    {
        original = "track";
        length = 5;
    }
    snprintf(name, SAMPLE_NAME_SIZE, "%.*s_R%02d", length, original, number % 100);
}

void Resample::open()
{
    auto& p = PTE->trackerPattern;
    if (stage != kOff)
    {
        return;
    }
    if (!sequencer.isStop())
    {
        sequencer.stop();
    }
    if (!isMultiSelection())
    {
        // Nothing selected: the whole track
        p.selectStartStep = 0;
        p.selectEndStep = p.patternLength - 1;
        p.selectStartTrack = p.selectEndTrack = p.actualTrack;
        p.selectColumn = 0;
        p.selectState = 2;
    }
    firstStep = std::min<int>(p.selectStartStep, p.selectEndStep);
    lastStep = std::max<int>(p.selectStartStep, p.selectEndStep);
    if (p.selectColumn)
    {
        firstStep = 0;
        lastStep = sequencer.getPatternLength() - 1;
    }
    firstTrack = std::min<int>(p.selectStartTrack, p.selectEndTrack);
    lastTrack = std::max<int>(p.selectStartTrack, p.selectEndTrack);
    lastStep = std::min(lastStep, kSteps - 1);

    slot = -1;
    for (int i = 0; i < kSampleInstrumentsCount && slot < 0; i++)
    {
        slot = mtProject.instrument[i].isActive ? -1 : i;
    }
    source = -1;
    for (int track = firstTrack; track <= lastTrack && track < kSampleTracks; track++)
    {
        for (int step = firstStep; step <= lastStep && source < 0; step++)
        {
            if (at(track, step).note >= 0 && at(track, step).instrument < kSampleInstrumentsCount)
            {
                source = at(track, step).instrument;
            }
        }
    }

    const char* problem = lastTrack >= kSampleTracks ? "Only sample tracks can be recorded"
                          : slot < 0                 ? "There is no free instrument"
                          : source < 0               ? "There are no notes to record"
                                                     : nullptr;
    if (problem != nullptr)
    {
        mtPopups.show(0, problem, 3);
        PTE->start(0);
        return;
    }

    // What is in memory now is on the card, too. Nothing that is tried out from here on may get there.
    newFileManager.saveWorkspacePatternNow(mtProject.values.actualPattern);
    if (newFileManager.isPatternStructChanged(mtProject.values.actualPattern))
    {
        PTE->start(0);
        return;
    }

    saveSteps();
    clockIn = mtConfig.midi.clkIn;
    stage = kChoose;
    show();
}

void Resample::show()
{
    static const char* const kSounds[kSoundsCount] = { "Dry", "Tape", "Reverb+Delay", "Full Master" };

    auto* ip = PTE->ip;
    ip->clearAll();

    const char* top[8] = { "", "", "", "", "", "", "", "" };
    const char* bottom[8] = { "", "", "", "", "", "", "", "" };
    int selected = -1;
    if (stage == kChoose)
    {
        top[0] = "Sound";
        bottom[0] = kSounds[sound];
        top[1] = "Tail";
        bottom[1] = isRingingOut ? "Ring out" : "Cut";
        top[6] = "Cancel";
        top[7] = "Record";
        ip->setButtonObj(interfaceButton0, buttonPress, functSound);
        ip->setButtonObj(interfaceButton1, buttonPress, functTail);
        ip->setButtonObj(interfaceButton6, buttonPress, functCancel);
        ip->setButtonObj(interfaceButton7, buttonPress, functRecord);
        ip->setPotObj(interfacePot0, functSoundWheel);
    }
    else if (stage == kCompare)
    {
        top[0] = "Original";
        top[1] = "New";
        top[2] = "Listen";
        bottom[2] = isInMix ? "In the mix" : "Alone";
        top[5] = "Redo";
        top[6] = "Cancel";
        top[7] = "Keep";
        selected = isNew ? 1 : 0;
        bottom[selected] = "playing";
        ip->setButtonObj(interfaceButton0, buttonPress, functOriginal);
        ip->setButtonObj(interfaceButton1, buttonPress, functNew);
        ip->setButtonObj(interfaceButton2, buttonPress, functCompany);
        ip->setButtonObj(interfaceButton5, buttonPress, functRedo);
        ip->setButtonObj(interfaceButton6, buttonPress, functCancel);
        ip->setButtonObj(interfaceButton7, buttonPress, functKeep);
        ip->setButtonObj(interfaceButtonPlay, buttonPress, functPlay);
    }
    PTE->showResampleLabels(top, bottom);
}

void Resample::changeSound(int step)
{
    sound = (Sound)((sound + step + kSoundsCount) % kSoundsCount);
    show();
}

void Resample::changeTail()
{
    isRingingOut = !isRingingOut;
    show();
}

void Resample::changeCompany()
{
    isInMix = !isInMix;
    play();
    show();
}

// Only what is wanted in the recording stays on
void Resample::setMaster(bool isRecording)
{
    const bool hasTape = !isRecording || sound == kTape || sound == kAll;
    const bool hasSends = !isRecording || sound == kEffects || sound == kAll;
    const bool hasLimiter = !isRecording || sound == kAll;

    if (hasTape)
    {
        engine.setSaturationType((SaturationType)mtProject.values.saturationType);
        engine.refreshTape();
    }
    else
    {
        engine.setSaturationType(SaturationType::kHardClip);
        Tape::set({});
        TapeTransport::setWobble({});
    }
    Tape::restart();

    ConsoleEq* const console = engine.getMixerAndFx()->getConsole();
    if (hasLimiter) // everything on Master
    {
        // A mono sound stays mono, and takes half the memory.
        engine.refreshConsole(isRecording);
    }
    else
    {
        console->set({});
    }
    console->restart();

    BusCompressor* const compressor = engine.getMixerAndFx()->getCompressor();
    if (hasLimiter)
    {
        engine.refreshCompressor();
    }
    else
    {
        compressor->set({});
    }
    compressor->restart();

    engine.resetLimiter();
    engine.setLimiterThreshold(hasLimiter ? mtProject.values.limiterThreshold : LIMITER_THRESHOLD_MAX);
    engine.setLimiterSidechain(hasLimiter ? mtProject.values.limiterSidechain : 0);

    static uint8_t delayMutes[kSampleTracks], reverbMutes[kSampleTracks];
    for (int track = 0; track < kSampleTracks; track++)
    {
        if (isRecording)
        {
            delayMutes[track] = engine.isDelaySendMuted(track);
            reverbMutes[track] = engine.isReverbSendMuted(track);
        }
        engine.muteDelaySend(track, hasSends ? delayMutes[track] : 1);
        engine.muteReverbSend(track, hasSends ? reverbMutes[track] : 1);
    }
}

void Resample::record()
{
    FileSystem* fileSystem = newFileManager.getFileSystem();
    char path[255];
    int number = 0;
    do
    {
        number++;
        makeName(mtProject.instrument[source].sample.file_name, number, name);
        snprintf(path,
                 sizeof(path),
                 "Export/%s/Selection/%s.wav",
                 newFileManager.getCurrentProjectName(),
                 name);
    } while (number < 99 && fileSystem->exists(path));

    mtAudioExport::Resampling settings;
    settings.isOn = true;
    settings.isRingingOut = isRingingOut;
    matchLevel(firstTrack, volume, settings.gain);

    mtConfig.midi.clkIn = 0;
    setMaster(true);
    exporter.setResampling(settings);
    if (newFileManager.exportSoundRenderSelection(name))
    {
        stage = kRecord;
        PTE->ip->blockAllInputs();
    }
    else
    {
        exporter.setResampling({});
        setMaster(false);
        mtConfig.midi.clkIn = clockIn;
    }
}

bool Resample::handleStatus(uint8_t status)
{
    if (stage == kOff || status < fmLoadEnd)
    {
        return false;
    }
    newFileManager.clearStatus();

    if (stage == kRecord)
    {
        const mtAudioExport::Resampling result = exporter.getResampling();
        exporter.setResampling({}); // Render Selection is as before
        setMaster(false);

        const char* problem = nullptr;
        if (status != fmExportSoundEnd || result.frames == 0)
        {
            problem = "Recording failed";
        }
        else if (result.peak < 8)
        {
            problem = "Nothing was heard. Is the track muted?";
        }
        else
        {
            char folder[255];
            snprintf(folder,
                     sizeof(folder),
                     "Export/%s/Selection",
                     newFileManager.getCurrentProjectName());
            if (newFileManager.importSampleToProject(folder, name, slot, result.isStereo))
            {
                stage = kLoad;
                return true;
            }
            problem = result.frames > EDIT_BUFF_SIZE / 2 ? "This is too long for a sample"
                                                         : "There is not enough sample memory";
        }
        mtPopups.show(0, problem, 3);
        finish();
        return true;
    }

    if (stage == kLoad)
    {
        PTE->ip->unblockAllInputs();
        if (status != fmImportSamplesEnd || !mtProject.instrument[slot].isActive)
        {
            finish();
            return true;
        }
        strInstrument& instrument = mtProject.instrument[slot];
        instrument.volume = volume;
        if (sound == kDry || sound == kTape)
        {
            instrument.delaySend = mtProject.instrument[source].delaySend;
            instrument.reverbSend = mtProject.instrument[source].reverbSend;
        }
        newFileManager.setInstrumentStructChanged(slot);
        interfaceGlobals.refreshFileExplorer = true;
        stage = kCompare;
        compare(true);
        return true;
    }

    if (stage == kRemove && isRedoing && status == fmDeleteInstrumentsEnd)
    {
        isRedoing = false;
        PTE->ip->unblockAllInputs();
        PTE->refreshPattern();
        stage = kChoose;
        show();
        return true;
    }
    finish();
    return true;
}

void Resample::saveSteps()
{
    for (int track = firstTrack; track <= lastTrack; track++)
    {
        for (int step = firstStep; step <= lastStep; step++)
        {
            originalSteps[track][step] = at(track, step);
        }
    }
    isNew = false;
}

void Resample::writeSteps(bool isNew)
{
    using Fx = Sequencer::strFxConsts;
    for (int track = firstTrack; track <= lastTrack; track++)
    {
        for (int step = firstStep; step <= lastStep; step++)
        {
            Step& to = at(track, step);
            to = originalSteps[track][step];
            if (!isNew)
            {
                continue;
            }
            to.note = Sequencer::STEP_NOTE_EMPTY;
            to.instrument = 0;
            to.volume = Sequencer::STEP_VELO_DEFAULT;
            to.micromove = -1;
            for (auto& fx : to.fx)
            {
                // These are for the whole pattern, the others are in the recording.
                if (fx.type != Fx::FX_TYPE_TEMPO && fx.type != Fx::FX_TYPE_SWING &&
                    fx.type != Fx::FX_TYPE_BREAK_PATTERN)
                {
                    fx.type = 0;
                    fx.value = 0;
                }
            }
        }
    }
    if (isNew)
    {
        at(firstTrack, firstStep).note = kRecordedNote;
        at(firstTrack, firstStep).instrument = slot;
    }
    this->isNew = isNew;
}

void Resample::play()
{
    sequencer.stop();
    sequencer.setSelection(firstStep,
                           isInMix ? 0 : firstTrack,
                           lastStep,
                           isInMix ? getProjectMaxTracks() - 1 : lastTrack);
    sequencer.playSelection(true);
}

void Resample::compare(bool isNew)
{
    if (stage != kCompare)
    {
        return;
    }
    sequencer.stop(); // the steps are read by the audio interrupt
    writeSteps(isNew);
    play();
    PTE->refreshPattern();
    show();
}

void Resample::togglePlay()
{
    if (sequencer.isStop())
    {
        play();
    }
    else
    {
        sequencer.stop();
    }
}

void Resample::keep()
{
    sequencer.stop();
    writeSteps(false);
    sequencer.setSelection(firstStep, firstTrack, lastStep, lastTrack);
    newFileManager.storePatternUndoRevision();
    writeSteps(true);
    newFileManager.setActualPatternStructChanged();
    mtProject.values.lastUsedInstrument = slot;

    if (sound == kAll && (mtProject.values.getTape(kConsoleType) != ConsoleEq::kOff ||
                          mtProject.values.getTape(kCompRatio) != BusCompressor::kOff))
    {
        mtPopups.show(0, "Master is in the sample now.", "Its effects still add their own.", 4);
    }
    else if ((sound == kTape || sound == kAll) && mtProject.values.getTape(kTapeDrive) > 0)
    {
        mtPopups.show(0, "The tape is in the sample now.", "Tape on Master still adds its own.", 4);
    }
    finish();
}

void Resample::cancel()
{
    if (stage == kCompare)
    {
        sequencer.stop();
        writeSteps(false);

        char path[255];
        snprintf(path,
                 sizeof(path),
                 "Export/%s/Selection/%s.wav",
                 newFileManager.getCurrentProjectName(),
                 name);
        newFileManager.getFileSystem()->remove(path);
        if (newFileManager.deleteInstruments(slot, slot))
        {
            PTE->ip->blockAllInputs();
            stage = kRemove;
            return;
        }
    }
    finish();
}

void Resample::redo()
{
    isRedoing = true;
    cancel();
}

void Resample::finish()
{
    isRedoing = false;
    if (stage == kCompare || stage == kRecord || stage == kLoad)
    {
        sequencer.stop();
    }
    mtConfig.midi.clkIn = clockIn;
    stage = kOff;
    PTE->ip->unblockAllInputs();
    PTE->start(0);
}

void Resample::abort()
{
    if (stage == kOff)
    {
        return;
    }
    if (stage == kRecord)
    {
        exporter.setResampling({});
        setMaster(false);
    }
    sequencer.stop();
    writeSteps(false);
    mtConfig.midi.clkIn = clockIn;
    stage = kOff;
}
