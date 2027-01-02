// The mixer of the tracks: panning, sends and ducking on its bars, and the mutes of sounds on the pads
#include "masterParams.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "mtPadsBacklight.h"
#include "mtSequencer.h"

bool cMasterParams::isAnyTrackEdited() const
{
    for (bool isEdited : trackIsEdited)
    {
        if (isEdited)
        {
            return true;
        }
    }
    return false;
}

TapeParameter cMasterParams::getTrackParameter(uint8_t track) const
{
    static constexpr uint8_t kFirst[kMixerLayersCount] = { 0, kTrackPan, kTrackDelay, kTrackReverb, kTrackDuck };
    return (TapeParameter)(kFirst[mixerLayer] + track);
}

void cMasterParams::changeMixerLayer(int direction)
{
    if (editTrackNameMode)
    {
        return;
    }
    mixerLayer = clamp<int>(mixerLayer + direction, 0, kMixerLayersCount - 1);
    showMixerTitle();
    for (int track = 0; track < getProjectActiveSampleTracks(); track++)
    {
        showTrackVolumeBar(track);
    }
}

void cMasterParams::showMixerTitle()
{
    static constexpr const char* kNames[kMixerLayersCount] = { "Volume", "Pan", "Delay Send", "Reverb Send", "Ducking" };
    const int length = snprintf(tapeTitle, sizeof(tapeTitle), "Mixer 2/3  %s", kNames[mixerLayer]);
    if (mixerLayer == kDuckLayer)
    {
        snprintf(tapeTitle + length, sizeof(tapeTitle) - length, " %d ms", mtProject.values.getTape(kDuckRelease) * 10);
    }
    titleBar->setTitle(tapeTitle);
}

int cMasterParams::writeTrackParameter(char* text, uint8_t track) const
{
    const int value = mtProject.values.getTape(getTrackParameter(track));
    switch (mixerLayer)
    {
        case kPanLayer:
            value == 0 ? strcpy(text, "Center") : strcpy(text + sprintf(text, "%d ", abs(value)), value < 0 ? "L" : "R");
            return value + 50;
        case kDuckLayer:
            if (value <= 0)
            {
                strcpy(text, value < 0 ? "Trigger" : "Off");
                return 0;
            }
            sprintf(text, "%d%%", value);
            return value;
        default: sprintf(text, value > 0 ? "+%d" : "%d", value); return (value + 100) / 2;
    }
}

void cMasterParams::setTrackParameter(uint8_t track, int value)
{
    mtProject.values.setTape(getTrackParameter(track), value);
    engine.refreshTrackMix();
    newFileManager.setProjectStructChanged();
    showTrackVolumeBar(track);
}

void cMasterParams::changeEditedTracks(int value)
{
    for (int track = 0; track < getProjectActiveSampleTracks(); track++)
    {
        if (!trackIsEdited[track])
        {
            continue;
        }
        ignoreMuteRelease[track] = true;
        if (mixerLayer == kVolumeLayer)
        {
            changeTrackVolume(value, track);
        }
        else
        {
            setTrackParameter(track, mtProject.values.getTape(getTrackParameter(track)) + value);
        }
    }
}

void cMasterParams::setDefaultOfTrack(uint8_t track)
{
    mixerLayer == kVolumeLayer ? setDefaultTrackVolume(track) : setTrackParameter(track, 0);
}

void cMasterParams::changeDuckRelease(int value)
{
    mtProject.values.setTape(kDuckRelease, mtProject.values.getTape(kDuckRelease) + value);
    engine.refreshTrackMix();
    newFileManager.setProjectStructChanged();
    showMixerTitle();
}

// ---------------------------------------------------------------- the sounds on the pads

bool cMasterParams::isChoosingSounds() const
{
    return displayType == displayMode::mixer && !editTrackNameMode &&
           (buttons->isButtonPressed(interfaceButtonShift) || buttons->isButtonPressed(interfaceButtonCopy));
}

void cMasterParams::toggleSound(uint8_t pad)
{
    if (pad >= kSampleInstrumentsCount || mtProject.instrument[pad].isActive != 1)
    {
        return;
    }
    const bool isCopy = buttons->isButtonPressed(interfaceButtonCopy);
    isCopy ? engine.toggleSoundSolo(pad) : engine.toggleSoundMute(pad);
    snprintf(tapeTitle,
             sizeof(tapeTitle),
             "%s: %.16s",
             engine.isSoundSoloed(pad)   ? "Solo"
             : engine.isSoundSilent(pad) ? "Muted"
                                         : "On",
             mtProject.instrument[pad].sample.file_name);
    titleBar->setTitle(tapeTitle);
    showSounds();
}

// Of the pattern and of what sounds now: bright while it sounds, dim when silent, and a muted one blinks.
void cMasterParams::showSounds()
{
    if (!isChoosingSounds())
    {
        areSoundsShown = false;
        lightUpPadBoard();
        if (displayType == displayMode::mixer && !editTrackNameMode)
        {
            showMixerTitle();
        }
        return;
    }
    areSoundsShown = true;

    uint64_t used = 0, sounding = 0;
    const Sequencer::strPattern* const pattern = sequencer.getPatternToUI();
    for (int track = 0; track < kSampleTracks; track++)
    {
        for (int i = 0; i <= pattern->track[track].length && i <= Sequencer::MAXSTEP; i++)
        {
            const auto& step = pattern->track[track].step[i];
            if (step.note >= 0 && step.instrument < kSampleInstrumentsCount)
            {
                used |= 1ull << step.instrument;
            }
        }
        const uint8_t instrument = instrumentPlayer[track].getInstrument();
        if (instrumentPlayer[track].isSounding() && instrument < kSampleInstrumentsCount)
        {
            sounding |= 1ull << instrument;
        }
    }
    static uint8_t calls = 0; // one each 50 ms
    const bool isBlinkOn = ++calls % 10 < 5;
    for (int pad = 0; pad < kSampleInstrumentsCount; pad++)
    {
        uint8_t light = 0;
        if (engine.isSoundSilent(pad))
        {
            // All but the soloed ones, or those that were muted, in the pattern or not
            const bool isShown = engine.hasSoundSolo() ? (used >> pad & 1) != 0 : isBlinkOn;
            light = isShown ? mtConfig.values.padsLightBackDim : 0;
        }
        else if (sounding >> pad & 1)
        {
            light = mtConfig.values.padsLightFront;
        }
        else if ((used >> pad & 1) || engine.isSoundSoloed(pad))
        {
            light = mtConfig.values.padsLightBack;
        }
        padsBacklight.setBackLayer(light != 0, light, pad);
    }
}
