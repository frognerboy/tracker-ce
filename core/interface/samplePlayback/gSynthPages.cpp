#include "core/interfacePopups.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "samplePlayback.h"
#include "synthPages.h"

// The screens of a wavetable synth: eight bars, as in Master. What they mean is in synthPages.cpp.

static cSamplePlayback* SP = &samplePlayback;

static const uint16_t framesPlaces[8][4] = {
    { 0 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 1 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 2 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 3 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 4 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 5 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 6 + 1, 31, 800 / 8 - 3, 391 },
    { (800 / 8) * 7 + 1, 31, 800 / 8 - 3, 391 },
};

void cSamplePlayback::createSynthControls()
{
    strControlProperties prop;
    synthFrameData.placesCount = 8;
    synthFrameData.startPlace = 0;
    for (int i = 0; i < 8; i++)
    {
        synthFrameData.places[i] = &framesPlaces[i][0];
    }
    prop.style = 0;
    prop.value = 0;
    prop.colors = nullptr;
    prop.data = &synthFrameData;
    synthFrame = display.createControl<cFrame>(&prop);

    for (int i = 0; i < 8; i++)
    {
        prop.data = &synthBarData[i];
        prop.colors = display.getTheme().activeBarColors;
        prop.value = 0;
        prop.x = (800 / 8) * i + 2;
        prop.y = 29;
        prop.w = 800 / 8 - 3;
        prop.h = 394;
        prop.style = controlStyleValue_0_100 | controlStyleBackground |
                     (display.getTheme().barShadow > 0 ? controlStyleGradient : 0) |
                     (display.getTheme().bottomScreenShadow > 0 ? controlStyleBottomShadow : 0);
        synthBar[i] = display.createControl<cBar>(&prop);
    }
}

void cSamplePlayback::hideSynthControls()
{
    display.setControlHide(synthFrame);
    for (hControl bar : synthBar)
    {
        display.setControlHide(bar);
    }
}

void cSamplePlayback::nextSynthPage()
{
    if (mtProject.values.lastUsedInstrument >= kSampleInstrumentsCount ||
        editorInstrument->playMode != playModeWavetable)
    {
        return;
    }
    // Shift goes back.
    constexpr int kPages = SynthPages::kPageCount + 1;
    const int step = buttons->isButtonPressed(interfaceButtonShift) ? kPages - 1 : 1;
    openSynthPage((synthPage + step) % kPages);
}

void cSamplePlayback::openSynthPage(int page)
{
    synthPage = page;
    if (page == 0)
    {
        selectedPlace = 6;
    }
    start(0);
}

void cSamplePlayback::showSynthPage()
{
    if (synthInstrument != editorInstrument)
    {
        synthInstrument = editorInstrument;
        SynthPages::resetChoice();
    }

    titleBar->show(true);
    titleBar->setTitle(SynthPages::title(synthPage - 1));
    titleBar->showCurrentInstrumentOnRightLabel();

    for (int i = 0; i < 8; i++)
    {
        display.setControlPosition(label[i], (800 / 8) * i + (800 / 16), 424);
        display.setControlSize(label[i], 800 / 8 - 6, 55);
        display.setRemoveControlStyle(label[i], controlStyleShowBitmap | controlStyleSpecialFx2);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlColors(label[i], display.getTheme().activeLabelsColors);
        display.setControlValue(label[i], 1);
        display.setControlText(label[i], SynthPages::label(synthPage - 1, i));
        display.setControlShow(label[i]);
        display.setControlShow(synthBar[i]);
        showSynthColumn(i);
    }

    display.setControlValue(bgLabel, 255);
    display.setControlShow(bgLabel);
    display.refreshControl(bgLabel);

    mtPopups.hideInfoPopup();
    showSynthFrame();
    display.synchronizeRefresh();
}

void cSamplePlayback::showSynthColumn(int column)
{
    const SynthPages::View view = SynthPages::show(*editorInstrument, synthPage - 1, column);
    strcpy(synthText[column], view.text);
    display.setControlText2(label[column], synthText[column]);
    display.refreshControl(label[column]);
    display.setControlValue(synthBar[column], view.bar);
    display.refreshControl(synthBar[column]);
}

void cSamplePlayback::showSynthFrame()
{
    display.setControlValue(synthFrame, synthColumn);
    display.setControlShow(synthFrame);
    display.refreshControl(synthFrame);
}

void cSamplePlayback::applySynthChange(uint32_t refresh)
{
    if (refresh != 0)
    {
        for (uint8_t i = 0; i < 8; i++)
        {
            instrumentPlayer[i].setRefreshBit(refresh);
        }
    }
    newFileManager.setInstrumentStructChanged(mtProject.values.lastUsedInstrument);
}

// With a MIDI instrument chosen the keys of this screen can still be set.
static bool hasSynth()
{
    return mtProject.values.lastUsedInstrument < kSampleInstrumentsCount && SP->isSynthPageOpen() &&
           SP->editorInstrument != nullptr && SP->editorInstrument->playMode == playModeWavetable;
}

void cSamplePlayback::changeSynth(int delta)
{
    if (!hasSynth())
    {
        return;
    }
    const int page = synthPage - 1;
    const uint32_t refresh = SynthPages::change(*editorInstrument, page, synthColumn, delta);
    if (!SynthPages::isPreset(page, synthColumn)) // choosing one changes nothing yet
    {
        applySynthChange(refresh);
    }
    showSynthColumn(synthColumn);
}

void cSamplePlayback::moveSynthSelection(int direction)
{
    if (!hasSynth())
    {
        return;
    }
    const int column = synthColumn + direction;
    if (column >= 0 && column < 8)
    {
        synthColumn = column;
        showSynthFrame();
    }
    else if (column < 0 && synthPage > 1)
    {
        synthColumn = 7;
        openSynthPage(synthPage - 1);
    }
    else if (column > 7 && synthPage < SynthPages::kPageCount)
    {
        synthColumn = 0;
        openSynthPage(synthPage + 1);
    }
}

static void functSynthColumn(uint8_t button)
{
    if (!hasSynth())
    {
        return;
    }
    const int column = button - interfaceButton0;
    const int page = SP->synthPage - 1;
    if (column == SP->synthColumn && SynthPages::isPreset(page, column))
    {
        SP->applySynthChange(SynthPages::loadPreset(*SP->editorInstrument, page, column));
        SP->showSynthPage();
        return;
    }
    SP->synthColumn = column;
    SP->showSynthFrame();
}

static void functSynthDefault()
{
    if (!hasSynth())
    {
        return;
    }
    SP->applySynthChange(
      SynthPages::setDefault(*SP->editorInstrument, SP->synthPage - 1, SP->synthColumn));
    SP->showSynthColumn(SP->synthColumn);
}

static void functSynthEncoder(int16_t value) { SP->changeSynth(value); }
static void functSynthLeft() { SP->moveSynthSelection(-1); }
static void functSynthRight() { SP->moveSynthSelection(1); }
static void functSynthUp() { SP->changeSynth(1); }
static void functSynthDown() { SP->changeSynth(-1); }

void cSamplePlayback::setSynthFunct()
{
    for (int i = interfaceButton0; i <= interfaceButton7; i++)
    {
        ip->setButtonObj(i, buttonPress, functSynthColumn);
    }
    ip->setButtonObj(interfaceButtonLeft, buttonPress, functSynthLeft);
    ip->setButtonObj(interfaceButtonRight, buttonPress, functSynthRight);
    ip->setButtonObj(interfaceButtonUp, buttonPress, functSynthUp);
    ip->setButtonObj(interfaceButtonDown, buttonPress, functSynthDown);
    ip->setButtonObj(interfaceButtonDelete, buttonPress, functSynthDefault);
    ip->setPotObj(interfacePot0, functSynthEncoder);
}
