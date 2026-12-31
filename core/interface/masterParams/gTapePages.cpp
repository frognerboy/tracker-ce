// The pages behind Tape and Wobble on the Master screen. One table says which knob is where.
#include "masterParams.h"
#include "fileManager.h"
#include "mtAudioEngine.h"

static cMasterParams* const MP = &masterParams;

namespace
{
enum class Unit : uint8_t
{
    kNumber, // as it is
    kOnOff,  // 0 is "Off"
    kSigned,
    kPercent,
    kDecibel,
    kHertz,
    kList
};
struct Knob
{
    const char* name;
    TapeParameter parameter;
    Unit unit;
};
struct Page
{
    const char* title;
    uint8_t count;
    Knob knobs[7];
};
constexpr Page kPages[] = {
    { "Master Tape",
      7,
      { { "Drive", kTapeDrive, Unit::kOnOff },
        { "Speed", kTapeSpeed, Unit::kList },
        { "Bump", kTapeBump, Unit::kNumber },
        { "Tone", kTapeTone, Unit::kSigned },
        { "Mix", kTapeMix, Unit::kPercent },
        { "Output", kTapeOutput, Unit::kDecibel },
        { "Hiss", kTapeHiss, Unit::kOnOff } } },
    { "Master Wobble",
      5,
      { { "Wobble", kTapeWobble, Unit::kOnOff },
        { "Wow", kTapeWow, Unit::kNumber },
        { "Wow Speed", kTapeWowSpeed, Unit::kHertz },
        { "Flutter", kTapeFlutter, Unit::kNumber },
        { "Drift", kTapeDrift, Unit::kNumber } } },
};
const Page& getPage(uint8_t screen)
{
    return kPages[screen == cMasterParams::kWobbleScreen ? 1 : 0];
}

const uint16_t kFrames[8][4] = {
    { 1, 31, 97, 391 },   { 101, 31, 97, 391 }, { 201, 31, 97, 391 }, { 301, 31, 97, 391 },
    { 401, 31, 97, 391 }, { 501, 31, 97, 391 }, { 601, 31, 97, 391 }, { 701, 31, 97, 391 },
};
const char* const kSpeedNames[] = { "30 ips", "15 ips", "7.5 ips", "Cassette" };
strList speedList;

void functSelectColumn(uint8_t column, uint8_t state)
{
    if (state == buttonPress)
    {
        MP->selectTapeColumn(column);
    }
}

void functBack()
{
    MP->switchToMaster();
}
} // namespace

int cMasterParams::getTapeColumns() const
{
    return getPage(tapeScreen).count;
}

void cMasterParams::switchToTapeScreen(uint8_t screen)
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    ip->clearButton(interfaceButtonShift);

    tapeScreen = screen;
    for (int i = 0; i < getTapeColumns(); i++)
    {
        ip->setButtonObj(interfaceButton0 + i, functSelectColumn);
    }
    ip->setButtonObj(interfaceButton7, buttonPress, functBack);

    keyboardManager.deactivateKeyboard();

    displayType = displayMode::masterValues;
    showTapeScreen();
}

void cMasterParams::showTapeScreen()
{
    const Page& page = getPage(tapeScreen);

    // The list for the speed is the one that says On and Off on the Delay page.
    speedList.linesCount = std::size(kSpeedNames);
    speedList.start = 0;
    speedList.length = std::size(kSpeedNames);
    speedList.data = (char**)kSpeedNames;
    for (hControl list : { delayPingpongEnableList, delaySyncEnableList, delaySyncRateList,
                           limiterSidechainList, saturationList })
    {
        if (list == delaySyncEnableList && tapeScreen == kTapeScreen)
        {
            display.setControlData(list, &speedList);
            display.setControlShow(list);
        }
        else
        {
            display.setControlHide(list);
        }
        display.refreshControl(list);
    }

    titleBar->show();
    titleBar->setTitle(page.title);

    resizeToDefaultMaster();
    resizeBarControl(displayMode::masterValues);
    display.setControlColors(barControl[3], display.getTheme().activeBarColors);

    for (uint8_t i = 0; i < 8; i++)
    {
        barData[i].value = display.getTheme().white;
        const bool isUsed = i < page.count;
        display.setControlText(label[i], isUsed ? page.knobs[i].name : i == 7 ? "Back" : " ");
        display.setControlText2(label[i], " ");
        display.setControlValue(label[i], 1);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);

        if (isUsed && page.knobs[i].unit != Unit::kList)
        {
            display.setControlShow(barControl[i]);
        }
        else
        {
            display.setControlHide(barControl[i]);
        }
        display.refreshControl(barControl[i]);

        display.setControlHide(trackNameLabel[i]);
        display.refreshControl(trackNameLabel[i]);
        display.setControlHide(trackVolumeBar[i]);
        display.refreshControl(trackVolumeBar[i]);
    }
    for (int i = 0; i < page.count; i++)
    {
        showTapeValue(i);
    }

    frameData.placesCount = page.count;
    frameData.startPlace = selectedPlaceTape[tapeScreen];
    for (int i = 0; i < 8; i++)
    {
        frameData.places[i] = &kFrames[i][0];
    }
    refreshTapeFrame();

    display.refreshControl(bgLabel);
    display.setControlValue(bgLabel, 255);

    // empty space covers
    display.setControlPosition(blankSpaceCover[0], (800 / 8) * page.count + 2, -1);
    display.setControlSize(blankSpaceCover[0], (800 / 8) * (8 - page.count) - 3, -1);
    display.setControlShow(blankSpaceCover[0]);
    display.refreshControl(blankSpaceCover[0]);
    display.setControlHide(blankSpaceCover[1]);
    display.setControlHide(blankSpaceCover[2]);

    display.synchronizeRefresh();

    lightUpPadBoard();
}

void cMasterParams::showTapeValue(int column)
{
    const Knob& knob = getPage(tapeScreen).knobs[column];
    const int value = mtProject.values.getTape(knob.parameter);
    char* text = tapeVal[column];

    switch (knob.unit)
    {
        case Unit::kList:
            display.setControlValue(delaySyncEnableList, value);
            display.refreshControl(delaySyncEnableList);
            display.setControlText2(label[column], kSpeedNames[value]);
            display.refreshControl(label[column]);
            return;
        case Unit::kOnOff:
            if (value == 0)
            {
                strcpy(text, "Off");
                break;
            }
            [[fallthrough]];
        case Unit::kNumber: sprintf(text, "%d", value); break;
        case Unit::kSigned: sprintf(text, value > 0 ? "+%d" : "%d", value); break;
        case Unit::kPercent: sprintf(text, "%d%%", value); break;
        case Unit::kDecibel: sprintf(text, value > 0 ? "+%d dB" : "%d dB", value); break;
        case Unit::kHertz:
        {
            const int hundredths = (int)(TapeTransport::getWowHz(value) * 100.0f + 0.5f);
            sprintf(text, "%d.%02d Hz", hundredths / 100, hundredths % 100);
            break;
        }
    }

    const TapeRange& range = kTapeRanges[knob.parameter];
    display.setControlValue(barControl[column], (value - range.min) * 100 / (range.max - range.min));
    display.refreshControl(barControl[column]);
    display.setControlText2(label[column], text);
    display.refreshControl(label[column]);
}

void cMasterParams::refreshTapeFrame()
{
    display.setControlValue(frameControl, selectedPlaceTape[tapeScreen]);
    display.setControlShow(frameControl);
    display.refreshControl(frameControl);
}

static void setValue(TapeParameter parameter, int value)
{
    mtProject.values.setTape(parameter, value);
    engine.refreshTape();
    newFileManager.setProjectStructChanged();
}

void cMasterParams::changeTapeValue(int value, bool isWheel)
{
    const int column = selectedPlaceTape[tapeScreen];
    const Knob& knob = getPage(tapeScreen).knobs[column];
    if (knob.unit == Unit::kList)
    {
        // Up is the line above, and the wheel does as in the other lists.
        const bool isInverted = !isWheel || interfaceGlobals.invertValForList;
        value = isInverted ? -value : value;
    }
    setValue(knob.parameter, mtProject.values.getTape(knob.parameter) + value);
    showTapeValue(column);
}

void cMasterParams::setDefaultTapeValue()
{
    const int column = selectedPlaceTape[tapeScreen];
    const TapeParameter parameter = getPage(tapeScreen).knobs[column].parameter;
    setValue(parameter, kTapeRanges[parameter].standard);
    showTapeValue(column);
}

void cMasterParams::selectTapeColumn(uint8_t column)
{
    const Knob& knob = getPage(tapeScreen).knobs[column];
    if (column == selectedPlaceTape[tapeScreen] && knob.unit == Unit::kList)
    {
        // Pressed again: the next line, as in the other lists
        const int value = mtProject.values.getTape(knob.parameter);
        setValue(knob.parameter, value < kTapeRanges[knob.parameter].max ? value + 1 : 0);
        showTapeValue(column);
    }
    selectedPlaceTape[tapeScreen] = column;
    refreshTapeFrame();
}
