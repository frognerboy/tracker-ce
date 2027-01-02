#include "core/interfacePopups.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "samplePlayback.h"
#include "soundEqCompare.h"
#include "synthPages.h"

// The screens of a wavetable synth and the Sound EQ: eight bars, as in Master. What they mean is in synthPages.cpp.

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

// Page 0 is the usual screen. A synth has all pages, another instrument only the Sound EQ.
bool cSamplePlayback::hasSynthPage(int page) const
{
    if (mtProject.values.lastUsedInstrument >= kSampleInstrumentsCount || editorInstrument == nullptr)
    {
        return page == 0;
    }
    return page == 0 || page == kEqPage || editorInstrument->playMode == playModeWavetable;
}

// "Sample Playback 1/2": there is more when the button of this screen is pressed again, as on Master.
void cSamplePlayback::showPageTitle(const char* title)
{
    static char text[40];
    int count = 0, current = 0;
    for (int page = 0; page <= SynthPages::kPageCount; page++)
    {
        if (hasSynthPage(page))
        {
            count++;
            current = page == synthPage ? count : current;
        }
    }
    if (count < 2 || current == 0)
    {
        titleBar->setTitle(title);
        return;
    }
    snprintf(text, sizeof(text), "%s %d/%d", title, current, count);
    titleBar->setTitle(text);
}

void cSamplePlayback::nextSynthPage()
{
    // Shift goes back.
    constexpr int kPages = SynthPages::kPageCount + 1;
    const int step = buttons->isButtonPressed(interfaceButtonShift) ? kPages - 1 : 1;
    int page = synthPage;
    do
    {
        page = (page + step) % kPages;
    } while (!hasSynthPage(page));
    if (page != synthPage)
    {
        openSynthPage(page);
    }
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
    if (synthPage != kEqPage)
    {
        soundEqCompare.close();
    }
    else if (!soundEqCompare.isOpenFor(mtProject.values.lastUsedInstrument))
    {
        soundEqCompare.open(mtProject.values.lastUsedInstrument);
    }

    titleBar->show(true);
    showPageTitle(SynthPages::title(synthPage - 1));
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
    SynthPages::View view = SynthPages::show(*editorInstrument, synthPage - 1, column);
    if (isCompareColumn(column))
    {
        strcpy(view.text, soundEqCompare.isBeforeHeard() ? "Before" : "After");
        view.bar = soundEqCompare.isBeforeHeard() ? 0 : 100;
    }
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
    return SP->isSynthPageOpen() && SP->hasSynthPage(SP->synthPage) && SP->editorInstrument->isActive;
}

void cSamplePlayback::changeSynth(int delta)
{
    if (!hasSynth())
    {
        return;
    }
    const int page = synthPage - 1;
    if (synthPage == kEqPage)
    {
        if (isCompareColumn(synthColumn)) // the wheel to the left is before, to the right after
        {
            if (soundEqCompare.isBeforeHeard() != (delta < 0))
            {
                toggleEqCompare();
            }
            return;
        }
        soundEqCompare.showAfter(); // what is turned should be heard
        showSynthColumn(SynthPages::kCompareColumn);
    }
    const uint32_t refresh = SynthPages::change(*editorInstrument, page, synthColumn, delta);
    if (!SynthPages::isPreset(page, synthColumn)) // choosing one changes nothing yet
    {
        applySynthChange(refresh);
    }
    showSynthColumn(synthColumn);
}

void cSamplePlayback::toggleEqCompare()
{
    soundEqCompare.toggle();
    showSynthColumn(SynthPages::kCompareColumn);
}

// To the next sound without leaving the page
void cSamplePlayback::stepInstrument(int direction)
{
    int index = mtProject.values.lastUsedInstrument;
    do
    {
        index += direction;
        if (index < 0 || index >= kSampleInstrumentsCount)
        {
            return;
        }
    } while (!mtProject.instrument[index].isActive);
    mtProject.values.lastUsedInstrument = index;
    start(0);
}

void cSamplePlayback::moveSynthSelection(int direction)
{
    if (!hasSynth())
    {
        return;
    }
    if (synthPage == kEqPage && buttons->isButtonPressed(interfaceButtonShift))
    {
        stepInstrument(direction);
        return;
    }
    const int column = synthColumn + direction;
    if (column >= 0 && column < 8)
    {
        synthColumn = column;
        showSynthFrame();
    }
    else if (column < 0 && synthPage > 1 && hasSynthPage(synthPage - 1))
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
    if (SP->isCompareColumn(column))
    {
        SP->toggleEqCompare(); // with one press: it is for the ears
    }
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
    if (SP->isCompareColumn(SP->synthColumn))
    {
        soundEqCompare.revert();
        SP->showSynthPage();
        return;
    }
    if (SP->synthPage == cSamplePlayback::kEqPage)
    {
        soundEqCompare.showAfter();
        SP->showSynthColumn(SynthPages::kCompareColumn);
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
    if (synthPage == kEqPage)
    {
        ip->clearButton(interfaceButtonInsert); // it would add a slice that cannot be seen
    }
}
