// A slot of the song can play a part of its pattern, from one step to another.

#include "songEditor/songEditor.h"
#include "songEditor/songRecorder.h"

#include "performanceMode/performanceMode.h"
#include "performanceMode/songPerform.h"

#include "core/interfacePopups.h"
#include "fileManager.h"
#include "mtConfig.h"
#include "mtSequencer.h"

#include <algorithm>
#include <cr_section_macros.h>
#include <cstdio>
#include <cstring>

static cSongEditor* const SE = &songEditor;

static int getFirstNumber()
{
    return mtConfig.general.numberingMode == NumberingMode::kDecimalWithStepsFrom1 ? 1 : 0;
}

static void writeStep(char* text, size_t size, int step)
{
    snprintf(text,
             size,
             mtConfig.general.numberingMode == NumberingMode::kHexadecimal ? "%02X" : "%d",
             step + getFirstNumber());
}

SongPart cSongEditor::getPart(int slot)
{
    const SongPart* const part = mtProject.values.getSongPart(slot);
    return part != nullptr ? *part : SongPart{ 0, 0, SongPart::kToEnd };
}

bool cSongEditor::setPart(int slot, const SongPart& part)
{
    DISABLE_GLOBAL_INTERRUPTS();
    const bool isSet = mtProject.values.setSongPart(slot, part.first, part.last);
    ENABLE_GLOBAL_INTERRUPTS();
    return isSet;
}

void cSongEditor::writePart(int slot, char* text, size_t size)
{
    text[0] = 0;
    const SongPart* const part = mtProject.values.getSongPart(slot);
    if (part == nullptr)
    {
        return;
    }
    char first[6], last[6] = "end";
    writeStep(first, sizeof(first), part->first);
    if (part->last != SongPart::kToEnd)
    {
        writeStep(last, sizeof(last), part->last);
    }
    snprintf(text, size, "%s-%s", first, last);
}

// In the list, in front of the name: "16-31 FX Verse"
char* cSongEditor::addPartToName(int slot, char* name)
{
    // For the slots that are on the screen, twelve at most
    constexpr int kTexts = 32;
    __NOINIT(EXTERNAL_RAM) static char texts[kTexts][16 + PATTERN_NAME_LENGTH + 1];
    if (abs(slot - selectedSongPosition) >= kTexts / 2)
    {
        return name;
    }

    char steps[12];
    writePart(slot, steps, sizeof(steps));
    const bool isPerformed = songPerform.get(slot) != nullptr;
    if (steps[0] == 0 && !isPerformed)
    {
        return name;
    }
    char* const text = texts[slot % kTexts];
    snprintf(text,
             sizeof(texts[0]),
             "%s%s%s%s",
             steps,
             steps[0] != 0 ? " " : "",
             isPerformed ? "FX " : "",
             name);
    return text;
}

// The last key is for it while Shift is held, but not while Shift is for the tempo.
bool cSongEditor::isPartKeyShown() const
{
    return !isPartScreen && songRecorder.getStage() == SongRecorder::kOff && selectedPlace != 2 &&
           buttons->isButtonPressed(interfaceButtonShift);
}

void cSongEditor::showPartKey()
{
    writePart(selectedSongPosition, partText[2], sizeof(partText[2]));
    display.setControlText(label[7], "Steps");
    display.setControlText2(label[7], partText[2][0] != 0 ? partText[2] : "All");
    display.refreshControl(label[7]);
}

static void functStart() { SE->selectPartPlace(0); }
static void functEnd() { SE->selectPartPlace(1); }
static void functWhole() { SE->playWholePattern(); }
static void functPerform() { SE->openPerform(); }
static void functNoPerform() { SE->clearPerform(); }
static void functBack() { SE->closePartScreen(); }
static void functWheel(int16_t value) { SE->changePart(value); }
static void functSlotUp() { SE->changePartSlot(-1); }
static void functSlotDown() { SE->changePartSlot(1); }

void cSongEditor::openPartScreen()
{
    if (isBusy || isPartScreen)
    {
        return;
    }
    tapTempo_end();
    editModeBeforePart = editMode;
    editMode = 1; // the list stays at this slot while the song goes on
    selectedPlace = 1;
    isPartScreen = true;
    partPlace = 0;
    partSlot = -1;
    setPartScreenFunct();
    activateLabelsBorder();
    updatePartScreen();
}

void cSongEditor::closePartScreen()
{
    isPartScreen = false;
    editMode = editModeBeforePart;
    setDefaultScreenFunct();
    refreshEditMode();
    showDefaultScreen();
    refreshAddSlotLabel(buttons->isButtonPressed(interfaceButtonShift));
}

void cSongEditor::setPartScreenFunct()
{
    // The first two keys play and stop, as on the usual screen.
    ip->clearButtonsRange(interfaceButton2, interfaceButton7);
    ip->setButtonObj(interfaceButton2, buttonPress, functStart);
    ip->setButtonObj(interfaceButton3, buttonPress, functEnd);
    ip->setButtonObj(interfaceButton4, buttonPress, functWhole);
    ip->setButtonObj(interfaceButton5, buttonPress, functPerform);
    ip->setButtonObj(interfaceButton6, buttonPress, functNoPerform);
    ip->setButtonObj(interfaceButton7, buttonPress, functBack);
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functStart);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functEnd);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functSlotUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functSlotDown);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functWhole);
    ip->setPotObj(interfacePot0, functWheel); // in bigger steps with Shift
    ip->clearButton(interfaceButtonRec);
    ip->clearButton(interfaceButtonCopy);
    ip->clearButton(interfaceButtonInsert);
    ip->clearButton(interfaceButtonShift);
}

// Another slot, or another pattern in it
void cSongEditor::updatePartScreen()
{
    const uint8_t pattern = mtProject.song.playlist[selectedSongPosition];
    if (partSlot == selectedSongPosition && partPattern == pattern)
    {
        return;
    }
    partSlot = selectedSongPosition;
    partPattern = pattern;
    partLastStep = newFileManager.getLastStepOfPattern(pattern);
    showPartScreen();
}

void cSongEditor::showPartScreen()
{
    const SongPart part = getPart(selectedSongPosition);
    writeStep(partText[0], sizeof(partText[0]), part.first);
    writeStep(partText[1], sizeof(partText[1]), std::min<int>(part.last, partLastStep));

    const PerformState* const perform = songPerform.get(selectedSongPosition);
    snprintf(partText[3],
             sizeof(partText[3]),
             perform != nullptr ? "%d FX" : "Off",
             perform != nullptr ? perform->getCount() : 0);

    const char* const top[8] = { "",       "",       "Start", "End",
                                 "Whole", "Perform", perform != nullptr ? "Clear" : "", "Back" };
    const char* const bottom[8] = { "",        "",          partText[0],
                                    partText[1], "Pattern", partText[3],
                                    perform != nullptr ? "Perform" : "", "" };
    showRecorderLabels(top, bottom);
    display.setControlColors(label[partPlace == 0 ? 3 : 2],
                             display.getTheme().inactiveButtonLabelsColors);
    display.refreshControl(label[2]);
    display.refreshControl(label[3]);
    titleBar->setTitle("Song   What this slot plays");
    refreshButtonsLabels();
    refreshPatternsList();
    refreshSongPlayerSelectedSlot();
}

void cSongEditor::selectPartPlace(int place)
{
    partPlace = place;
    showPartScreen();
}

void cSongEditor::changePart(int value)
{
    SongPart part = getPart(selectedSongPosition);
    const int steps = std::min<int>(SongPart::kMinSteps, partLastStep + 1);
    int first = std::min<int>(part.first, partLastStep + 1 - steps);
    int last = std::min<int>(part.last, partLastStep);
    if (partPlace == 0)
    {
        first = std::clamp(first + value, 0, std::max(last + 1 - steps, 0));
    }
    else
    {
        last = std::clamp(last + value, std::min(first + steps - 1, partLastStep), partLastStep);
    }
    part.first = first;
    part.last = last == partLastStep ? SongPart::kToEnd : last;
    if (!setPart(selectedSongPosition, part))
    {
        mtPopups.show(0, "No room for more parts in this song", 3);
        return;
    }
    forgetUndo();
    newFileManager.setProjectStructChanged();
    showPartScreen();
}

void cSongEditor::changePartSlot(int value)
{
    changeSongPositionSelection(value);
    updatePartScreen();
}

void cSongEditor::playWholePattern()
{
    setPart(selectedSongPosition, { 0, 0, SongPart::kToEnd });
    forgetUndo();
    newFileManager.setProjectStructChanged();
    showPartScreen();
}

void cSongEditor::forgetUndo()
{
    songRecorder.forgetUndo();
    replacedPatternsCount = 0;
}

void cSongEditor::openPerform()
{
    if (sequencer.isPerformanceMode())
    {
        mtPopups.show(0, "Leave Performance first", 3);
        return;
    }
    if (!sequencer.isPlay())
    {
        newFileManager.setSongPos(selectedSongPosition);
        switchToNewPattern(); // Play is for this slot there
    }
    uint8_t button = interfaceButtonPerformance;
    performanceMode.openForSlot(selectedSongPosition);
    eventFunct(eventSwitchModule, this, &button, 0);
    performanceMode.openForSlot(-1); // in case that the screen did not change
}

void cSongEditor::clearPerform()
{
    if (songPerform.get(selectedSongPosition) == nullptr)
    {
        return;
    }
    songPerform.set(selectedSongPosition, PerformState());
    forgetUndo();
    newFileManager.setProjectStructChanged();
    showPartScreen();
}
