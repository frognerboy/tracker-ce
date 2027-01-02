// The pages behind Tape and Wobble on the Master screen, Console on its EQ page, Style on its Reverb page,
// More on its Delay page and Bus Comp on its Limiter page. One table says which knob is where.
#include "masterParams.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "studio_reverb.h"
#include "studio_delay.h"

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
    kList,
    kInput, // of the tape, "Off" or dB
    kTapeName,
    kPlace, // of the shelves
    kLink,
    kConsoleName,
    kRatio, // of the bus compressor, and its times
    kAttack,
    kRelease,
    kLowCut,
    kColour,
    kReverbName,
    kSeconds, // of its decay
    kReverbColourName,
    kReverbLowCut,
    kReverbHighCut,
    kReverbInput,
    kDelayName,
    kRightTime,
    kFreeze, // of the delay. Not in the project
    kHalfDecibel,
    kFrequency,
    kChannels // both sides together, or the one that the knobs are for
};
struct Knob
{
    const char* name;
    TapeParameter parameter;
    Unit unit;
    bool isOfChannel = false; // the middle and the sides have one each
    const char* marks = nullptr; // around it, on the panel of the compressor
};
struct Page
{
    const char* title;
    uint8_t count;
    uint8_t next, previous; // the other page of a pair
    Knob knobs[7];
};
constexpr Knob ofChannel(const char* name, ConsoleChannelParameter parameter, Unit unit)
{
    return { name, (TapeParameter)(kConsoleChannel + parameter), unit, true };
}
constexpr Page kPages[] = {
    // In the order in which one sets the P821 plugin: how hard the tape is driven, what tape, how
    // fast, and then the sound
    { "Tape 1/3",
      7,
      cMasterParams::kTapeMoreScreen,
      0,
      { { "Input", kTapeDrive, Unit::kInput },
        { "Speed", kTapeSpeed, Unit::kList },
        { "Type", kTapeType, Unit::kTapeName },
        { "Tone", kTapeTone, Unit::kSigned },
        { "Low", kTapeLow, Unit::kSigned },
        { "High", kTapeHigh, Unit::kSigned },
        { "Output", kTapeOutput, Unit::kDecibel } } },
    { "Tape 2/3",
      7,
      cMasterParams::kWobbleScreen,
      cMasterParams::kTapeScreen,
      { { "Low Bias", kTapeLoBias, Unit::kSigned },
        { "High Bias", kTapeHiBias, Unit::kSigned },
        { "Bump", kTapeBump, Unit::kNumber },
        { "Hiss", kTapeHiss, Unit::kOnOff },
        { "Low/High", kTapeIsPre, Unit::kPlace },
        { "Link", kTapeIsFree, Unit::kLink },
        { "Dry/Wet", kTapeMix, Unit::kPercent } } },
    { "Tape 3/3 Wobble",
      5,
      0,
      cMasterParams::kTapeMoreScreen,
      { { "Wobble", kTapeWobble, Unit::kOnOff },
        { "Wow", kTapeWow, Unit::kNumber },
        { "Wow Speed", kTapeWowSpeed, Unit::kHertz },
        { "Flutter", kTapeFlutter, Unit::kNumber },
        { "Drift", kTapeDrift, Unit::kNumber } } },
    { "Console EQ 1/2",
      7,
      cMasterParams::kConsoleMoreScreen,
      0,
      { { "Console", kConsoleType, Unit::kConsoleName },
        ofChannel("Low Cut", kConsoleLowCut, Unit::kFrequency),
        ofChannel("Low", kConsoleLow, Unit::kHalfDecibel),
        ofChannel("Mid 1", kConsoleMid, Unit::kHalfDecibel),
        ofChannel("Mid 2", kConsoleMid2, Unit::kHalfDecibel),
        ofChannel("High", kConsoleHigh, Unit::kHalfDecibel),
        ofChannel("Drive", kConsoleDrive, Unit::kOnOff) } },
    { "Console EQ 2/2",
      7,
      0,
      cMasterParams::kConsoleScreen,
      { { "Edit", kConsoleSplit, Unit::kChannels },
        ofChannel("Low Freq", kConsoleLowFreq, Unit::kFrequency),
        ofChannel("Mid 1 Freq", kConsoleMidFreq, Unit::kFrequency),
        ofChannel("Mid 2 Freq", kConsoleMid2Freq, Unit::kFrequency),
        ofChannel("High Freq", kConsoleHighFreq, Unit::kFrequency),
        { "Colour", kConsoleColour, Unit::kNumber },
        { "Output", kConsoleOutput, Unit::kHalfDecibel } } },
    // In the order of the knobs of the SSL 4000 G, and two of its later versions. Drawn as a panel
    { "Bus Comp 1/2",
      7,
      cMasterParams::kCompressorMoreScreen,
      0,
      { { "Threshold", kCompThreshold, Unit::kDecibel, false, "40|30|20|10|0" },
        { "Attack", kCompAttack, Unit::kAttack, false, ".1|.3|1|3|10|30" },
        { "Ratio", kCompRatio, Unit::kRatio, false, "Off|2|4|10" },
        { "Release", kCompRelease, Unit::kRelease, false, ".1|.3|.6|1.2|A" },
        { "Make-up", kCompMakeUp, Unit::kHalfDecibel, false, "0|5|10|15" },
        { "Bass Cut", kCompLowCut, Unit::kLowCut, false, "Off|30|60|105|125|185" }, // only of what it listens to
        { "Dry/Wet", kCompMix, Unit::kPercent, false, "0|25|50|75|100" } } },
    { "Bus Comp 2/2",
      1,
      0,
      cMasterParams::kCompressorScreen,
      { { "Colour", kCompColour, Unit::kColour, false, "Off|1|3|10|30" } } },
    { "Reverb Style 1/2",
      7,
      cMasterParams::kReverbMoreScreen,
      0,
      { { "Style", kReverbType, Unit::kReverbName },
        { "Decay", kReverbDecay, Unit::kSeconds },
        { "Size", kReverbSize, Unit::kNumber },
        { "Bass", kReverbBass, Unit::kNumber },
        { "Low Cut", kReverbLowCut, Unit::kReverbLowCut },
        { "High Cut", kReverbHighCut, Unit::kReverbHighCut },
        { "Colour", kReverbColour, Unit::kReverbColourName } } },
    { "Reverb Style 2/2",
      3,
      0,
      cMasterParams::kReverbStyleScreen,
      { { "Mod Rate", kReverbModRate, Unit::kNumber },
        { "Mod Depth", kReverbModDepth, Unit::kNumber },
        { "Input", kReverbIsMono, Unit::kReverbInput } } },
    { "Delay Style 1/2",
      7,
      cMasterParams::kDelayMoreScreen,
      0,
      { { "Style", kDelayType, Unit::kDelayName },
        { "Low Cut", kDelayLowCut, Unit::kReverbLowCut },
        { "Wow", kDelayWow, Unit::kOnOff },
        { "Drive", kDelayDrive, Unit::kOnOff },
        { "Width", kDelayWidth, Unit::kPercent },
        { "Right", kDelayRight, Unit::kRightTime },
        { "Ducking", kDelayDucking, Unit::kOnOff } } },
    { "Delay Style 2/2",
      2,
      0,
      cMasterParams::kDelayStyleScreen,
      { { "To Reverb", kDelayReverb, Unit::kOnOff }, { "Freeze", kDelayType, Unit::kFreeze } } },
};
const Page& getPage(uint8_t screen)
{
    return kPages[screen - 1];
}

// Which of the two the knobs are for, while the middle and the sides are apart
bool isEditingSides = false;
bool isMidSide()
{
    return mtProject.values.getTape(kConsoleSplit) == kConsoleMidSide;
}
int getChannels() // 0 = stereo, 1 = middle, 2 = sides
{
    return !isMidSide() ? 0 : isEditingSides ? 2 : 1;
}
TapeParameter getParameter(const Knob& knob)
{
    return (TapeParameter)(knob.parameter + (knob.isOfChannel && getChannels() == 2
                                               ? (int)kConsoleChannelParametersCount
                                               : 0));
}
int getHertz(const Knob& knob, int value)
{
    const int type = mtProject.values.getTape(kConsoleType);
    switch (knob.parameter - kConsoleChannel)
    {
        case kConsoleLowCut: return ConsoleEq::getLowCut(type, value);
        case kConsoleLowFreq: return ConsoleEq::getLow(type, value);
        case kConsoleMidFreq: return ConsoleEq::getMid(type, value);
        case kConsoleMid2Freq: return ConsoleEq::getMid2(type, value);
        default: return ConsoleEq::getHigh(type, value);
    }
}
const char* const kConsoleNames[] = { "Off", "N Type", "S Type" };
const char* const kTapeNames[] = { "456", "900" };
const char* const kPlaceNames[] = { "After", "Before" }; // the tape
const char* const kLinkNames[] = { "On", "Off" };

// The level of the input as the tape sees it: -12 to +10 dB
void writeTapeInput(char* text, int value)
{
    if (value == 0)
    {
        strcpy(text, "Off");
        return;
    }
    const int tenths = value < 50 ? ((value - 50) * 24 - 5) / 10 : (value - 50) * 2;
    sprintf(text, "%s%d.%d dB", tenths < 0 ? "-" : tenths > 0 ? "+" : "", abs(tenths) / 10, abs(tenths) % 10);
}
const char* const kRatioNames[] = { "Off", "2:1", "4:1", "10:1" };
const char* const kAttackNames[] = { "0.1 ms", "0.3 ms", "1 ms", "3 ms", "10 ms", "30 ms" };
const char* const kReleaseNames[] = { "0.1 s", "0.3 s", "0.6 s", "1.2 s", "Auto" };
const char* const kLowCutNames[] = { "Off", "30 Hz", "60 Hz", "105 Hz", "125 Hz", "185 Hz" };
const char* const kColourNames[] = { "Off", "SSL", "SSL x3", "SSL x10", "SSL x30" };
const char* const kReverbNames[] = { "Classic", "Plate", "Hall", "Chamber", "Gated" };
const char* const kReverbColourNames[] = { "1970s", "1980s", "Clean" };
const char* const kReverbLowCutNames[] = { "Off", "60 Hz", "120 Hz", "200 Hz", "350 Hz", "600 Hz" };
const char* const kReverbHighCutNames[] = { "Off", "12 kHz", "8 kHz", "6 kHz", "4 kHz", "2.5 kHz" };
const char* const kReverbInputNames[] = { "Stereo", "Mono" };
const char* const kDelayNames[] = { "Classic", "Digital", "Tape", "Bucket" };
const char* const kRightNames[] = { "x 1/4", "x 1/3", "x 1/2", "x 3/4", "Same", "x 4/3", "x 3/2", "x 2", "x 3" };
const char* const kOffOnNames[] = { "Off", "On" };
static_assert(std::size(kDelayNames) == 1 + StudioDelay::kStyles);
static_assert(std::size(kRightNames) == StudioDelay::kRights);
static_assert(std::size(kReverbLowCutNames) == StudioDelay::kLowCuts); // the same ones
static_assert(std::size(kReverbNames) == 1 + StudioReverb::kTypes);
static_assert(std::size(kReverbColourNames) == StudioReverb::kColours);
static_assert(std::size(kReverbLowCutNames) == StudioReverb::kLowCuts);
static_assert(std::size(kReverbHighCutNames) == StudioReverb::kHighCuts);
static_assert(std::size(kAttackNames) == BusCompressor::kAttacks);
static_assert(std::size(kReleaseNames) == BusCompressor::kReleases);
static_assert(std::size(kLowCutNames) == BusCompressor::kLowCuts);
static_assert(std::size(kColourNames) == BusCompressor::kColours);

// For the knobs that have a name for each value: these, or nothing
const char* const* getNames(Unit unit)
{
    switch (unit)
    {
        case Unit::kTapeName: return kTapeNames;
        case Unit::kPlace: return kPlaceNames;
        case Unit::kLink: return kLinkNames;
        case Unit::kConsoleName: return kConsoleNames;
        case Unit::kRatio: return kRatioNames;
        case Unit::kAttack: return kAttackNames;
        case Unit::kRelease: return kReleaseNames;
        case Unit::kLowCut: return kLowCutNames;
        case Unit::kColour: return kColourNames;
        case Unit::kReverbName: return kReverbNames;
        case Unit::kReverbColourName: return kReverbColourNames;
        case Unit::kReverbLowCut: return kReverbLowCutNames;
        case Unit::kReverbHighCut: return kReverbHighCutNames;
        case Unit::kReverbInput: return kReverbInputNames;
        case Unit::kDelayName: return kDelayNames;
        case Unit::kRightTime: return kRightNames;
        default: return nullptr;
    }
}
// The same number is another time in another style.
void writeSeconds(char* text, int decay)
{
    const int type = mtProject.values.getTape(kReverbType);
    if (type == 0)
    {
        sprintf(text, "%d", decay);
        return;
    }
    StudioReverb::Settings settings;
    settings.type = type - 1;
    settings.decay = decay;
    const int hundredths = (int)(StudioReverb::getSeconds(settings) * 100.0f + 0.5f);
    hundredths < 1000 ? sprintf(text, "%d.%02d s", hundredths / 100, hundredths % 100)
                      : sprintf(text, "%d.%d s", hundredths / 100, hundredths % 100 / 10);
}
bool isFrozen()
{
#ifdef HAS_STUDIO_DELAY
    return engine.getMixerAndFx()->getDelay()->isFrozen();
#else
    return false;
#endif
}
void setFreeze(bool isOn)
{
#ifdef HAS_STUDIO_DELAY
    engine.getMixerAndFx()->getDelay()->setFreeze(isOn); // nothing in the classic one
#endif
}
const char* const kChannelNames[] = { "Stereo", "Middle", "Sides" };

const uint16_t kFrames[8][4] = {
    { 1, 31, 97, 391 },   { 101, 31, 97, 391 }, { 201, 31, 97, 391 }, { 301, 31, 97, 391 },
    { 401, 31, 97, 391 }, { 501, 31, 97, 391 }, { 601, 31, 97, 391 }, { 701, 31, 97, 391 },
};
// Around the knobs of the panel
const uint16_t kPanelFrames[8][4] = {
    { 1, 270, 97, 152 },   { 101, 270, 97, 152 }, { 201, 270, 97, 152 }, { 301, 270, 97, 152 },
    { 401, 270, 97, 152 }, { 501, 270, 97, 152 }, { 601, 270, 97, 152 }, { 701, 270, 97, 152 },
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

// More goes through the pages. With Shift the same key goes straight back to Master.
void showMoreKey(bool isShift)
{
    const bool isMore = getPage(MP->tapeScreen).next != 0 && !isShift;
    display.setControlText(MP->label[7], isMore ? "More" : "Back");
    display.refreshControl(MP->label[7]);
}

void functShift(uint8_t state)
{
    if (MP->getTapeColumns() == 7 && state != buttonHold)
    {
        showMoreKey(state == buttonPress);
    }
}

void functBack()
{
    const uint8_t next = getPage(MP->tapeScreen).next;
    if (next != 0 && !MP->buttons->isButtonPressed(interfaceButtonShift))
    {
        MP->switchToTapeScreen(next);
    }
    else
    {
        MP->switchToMaster();
    }
}
} // namespace

void cMasterParams::showTape()
{
    const int input = mtProject.values.getTape(kTapeDrive);
    writeTapeInput(tapeVal[6], input);

    display.setControlValue(barControl[6], input);
    display.refreshControl(barControl[6]);

    display.setControlText2(label[6], tapeVal[6]);
    display.refreshControl(label[6]);
}

const char* cMasterParams::getDelayName() const
{
    return kDelayNames[mtProject.values.getTape(kDelayType)];
}

const char* cMasterParams::getReverbName() const
{
    return kReverbNames[mtProject.values.getTape(kReverbType)];
}

const char* cMasterParams::getCompressorName() const
{
    return kRatioNames[mtProject.values.getTape(kCompRatio)];
}

void cMasterParams::changeMeter(int direction)
{
    panelData.meter = clamp<int>(panelData.meter + direction, 0, BusCompressor::kMetersCount - 1);
    engine.getMixerAndFx()->getCompressor()->setMeter(panelData.meter);
    display.refreshControl(knobPanel);
    showReduction(true);
}

// The needle of the panel, and its number on the last key
void cMasterParams::showReduction(bool isAlways)
{
    const BusCompressor* const compressor = engine.getMixerAndFx()->getCompressor();
    // Once it is off nothing moves the needle any more, so it falls back here.
    needle = compressor->isOn() ? std::max(0.0f, compressor->getNeedle()) : needle * 0.75f;
    const int position = (int)(needle * cMeterNeedle::kEnd + 0.5f);
    if (position == shownNeedle && !isAlways)
    {
        return;
    }
    shownNeedle = position;
    display.setControlValue(meterNeedle, position);
    display.refreshControl(meterNeedle);

    const bool isVu = panelData.meter != BusCompressor::kReductionMeter;
    const float value = isVu ? 20.0f * log10f(needle + 1e-6f) + BusCompressor::kMostVu : -needle * BusCompressor::kMostDecibels;
    const int tenths = (int)lroundf(fabsf(value) * 10.0f);
    if (isVu && value < -20.0f)
    {
        strcpy(tapeVal[7], "- VU");
    }
    else
    {
        sprintf(tapeVal[7], "%c%d.%d %s", isVu && value >= 0.0f ? '+' : '-', tenths / 10, tenths % 10, isVu ? "VU" : "dB");
    }
    display.setControlText2(label[7], tapeVal[7]);
    display.refreshControl(label[7]);
}

const char* cMasterParams::getConsoleName() const
{
    return kConsoleNames[mtProject.values.getTape(kConsoleType)];
}

int cMasterParams::getTapeColumns() const
{
    return getPage(tapeScreen).count;
}

void cMasterParams::switchToTapeScreen(uint8_t screen)
{
    ip->clearButtonsRange(interfaceButton0, interfaceButton7);
    ip->clearButton(interfaceButtonShift);

    isDelayScreen = false;
    isReverbScreen = false;
    isEqualizerScreen = false;
    isLimiterScreen = false;
    tapeScreen = screen;
    for (int i = 0; i < getTapeColumns(); i++)
    {
        ip->setButtonObj(interfaceButton0 + i, functSelectColumn);
    }
    ip->setButtonObj(interfaceButton7, buttonPress, functBack);
    ip->setButtonObj(interfaceButtonShift, functShift);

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
    showTapeTitle();

    resizeToDefaultMaster();
    resizeBarControl(displayMode::masterValues);
    display.setControlColors(barControl[3], display.getTheme().activeBarColors);

    for (uint8_t i = 0; i < 8; i++)
    {
        barData[i].value = display.getTheme().white;
        const bool isUsed = i < page.count;
        display.setControlText(label[i], isUsed ? page.knobs[i].name : page.next != 0 ? "More" : "Back");
        display.setControlText2(label[i], " ");
        display.setControlValue(label[i], 1);
        display.setControlStyle2(label[i],
                                 controlStyleCenterX | controlStyleCenterY | controlStyleFont2);
        display.setControlShow(label[i]);
        display.refreshControl(label[i]);

        if (isUsed && page.knobs[i].unit != Unit::kList && !isPanelScreen())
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
        frameData.places[i] = isPanelScreen() ? &kPanelFrames[i][0] : &kFrames[i][0];
    }
    refreshTapeFrame();

    display.refreshControl(bgLabel);
    display.setControlValue(bgLabel, 255);

    // empty space covers
    display.setControlPosition(blankSpaceCover[0], (800 / 8) * page.count + 2, -1);
    display.setControlSize(blankSpaceCover[0], (800 / 8) * (8 - page.count) - 3, -1);
    if (isPanelScreen())
    {
        display.setControlHide(blankSpaceCover[0]);
        panelData.count = page.count;
        for (hControl control : { knobPanel, meterNeedle })
        {
            display.setControlShow(control);
            display.refreshControl(control);
        }
        needle = 0.0f;
        engine.getMixerAndFx()->getCompressor()->setMeter(panelData.meter);
        showReduction(true);
    }
    else
    {
        display.setControlShow(blankSpaceCover[0]);
    }
    display.refreshControl(blankSpaceCover[0]);
    display.setControlHide(blankSpaceCover[1]);
    display.setControlHide(blankSpaceCover[2]);

    display.synchronizeRefresh();

    lightUpPadBoard();
}

void cMasterParams::showTapeTitle()
{
    const Page& page = getPage(tapeScreen);
    const bool isConsole = tapeScreen == kConsoleScreen || tapeScreen == kConsoleMoreScreen;
    if (isConsole && getChannels() != 0)
    {
        snprintf(tapeTitle, sizeof(tapeTitle), "%s   %s", page.title, kChannelNames[getChannels()]);
        titleBar->setTitle(tapeTitle);
        return;
    }
    titleBar->setTitle(page.title);
}

void cMasterParams::showTapeValue(int column)
{
    const Knob& knob = getPage(tapeScreen).knobs[column];
    int value = mtProject.values.getTape(getParameter(knob));
    char* text = tapeVal[column];
    const TapeRange& range = kTapeRanges[knob.parameter];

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
        case Unit::kInput: writeTapeInput(text, value); break;
        case Unit::kTapeName:
        case Unit::kPlace:
        case Unit::kLink:
        case Unit::kConsoleName:
        case Unit::kRatio:
        case Unit::kAttack:
        case Unit::kRelease:
        case Unit::kLowCut:
        case Unit::kColour:
        case Unit::kReverbName:
        case Unit::kReverbColourName:
        case Unit::kReverbLowCut:
        case Unit::kReverbHighCut:
        case Unit::kReverbInput:
        case Unit::kDelayName:
        case Unit::kRightTime: strcpy(text, getNames(knob.unit)[value]); break;
        case Unit::kSeconds: writeSeconds(text, value); break;
        case Unit::kChannels:
            value = getChannels();
            strcpy(text, kChannelNames[value]);
            break;
        case Unit::kFreeze:
            value = isFrozen() ? range.max : 0;
            strcpy(text, kOffOnNames[isFrozen()]);
            break;
        case Unit::kHalfDecibel:
            sprintf(text,
                    "%s%d.%d dB",
                    value < 0 ? "-" : value > 0 ? "+" : "",
                    abs(value) / 2,
                    abs(value) % 2 * 5);
            break;
        case Unit::kFrequency:
        {
            const int hertz = getHertz(knob, value);
            if (hertz == 0) // of the low cut
            {
                strcpy(text, "Off");
            }
            else if (hertz < 1000)
            {
                sprintf(text, "%d Hz", hertz);
            }
            else
            {
                sprintf(text, hertz < 10000 ? "%d.%d kHz" : "%d kHz", hertz / 1000, hertz % 1000 / 100);
            }
            break;
        }
    }

    const int position = (value - range.min) * 100 / (range.max - range.min);
    if (knob.marks != nullptr)
    {
        panelData.knobs[column] = { (uint8_t)position, knob.marks };
        panelData.isLit = mtProject.values.getTape(kCompRatio) != BusCompressor::kOff;
        display.refreshControl(knobPanel);
    }
    display.setControlValue(barControl[column], position);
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
    if (parameter >= kDelayType)
    {
        engine.refreshDelayStyle();
    }
    else if (parameter >= kReverbType)
    {
        engine.refreshReverb();
    }
    else if (parameter >= kCompRatio)
    {
        engine.refreshCompressor();
    }
    else if (parameter < kConsoleType || parameter >= kTapeLoBias)
    {
        engine.refreshTape();
    }
    else
    {
        engine.refreshConsole();
    }
    newFileManager.setProjectStructChanged();
}

static void setChannels(int channels)
{
    auto& values = mtProject.values;
    channels = clamp<int>(channels, 0, 2);
    if (channels == 0)
    {
        if (isMidSide())
        {
            setValue(kConsoleSplit, kConsoleStereoAgain);
        }
        return;
    }
    isEditingSides = channels == 2;
    if (isMidSide())
    {
        return;
    }
    if (values.getTape(kConsoleSplit) == kConsoleStereo)
    {
        // The first time: the sides start as the middle, so nothing changes yet.
        for (int i = 0; i < kConsoleChannelParametersCount; i++)
        {
            values.setTape((TapeParameter)(kConsoleSide + i),
                           values.getTape((TapeParameter)(kConsoleChannel + i)));
        }
    }
    setValue(kConsoleSplit, kConsoleMidSide);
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
    if (knob.unit == Unit::kChannels)
    {
        setChannels(getChannels() + (value > 0 ? 1 : -1));
        showAllTapeValues();
        return;
    }
    if (knob.unit == Unit::kFreeze)
    {
        setFreeze(value > 0);
        showTapeValue(column);
        return;
    }
    const TapeRange& range = kTapeRanges[knob.parameter];
    // A few names or frequencies: one at a time
    if (knob.unit != Unit::kList && (range.max - range.min <= 5 || getNames(knob.unit) != nullptr) && value != 0)
    {
        value = value > 0 ? 1 : -1;
    }
    const TapeParameter parameter = getParameter(knob);
    setValue(parameter, mtProject.values.getTape(parameter) + value);
    showChangedTapeValue(column);
}

void cMasterParams::setDefaultTapeValue()
{
    const int column = selectedPlaceTape[tapeScreen];
    const Knob& knob = getPage(tapeScreen).knobs[column];
    if (knob.unit == Unit::kChannels)
    {
        setChannels(0);
        showAllTapeValues();
        return;
    }
    if (knob.unit == Unit::kFreeze)
    {
        setFreeze(false);
        showTapeValue(column);
        return;
    }
    const TapeParameter parameter = getParameter(knob);
    setValue(parameter, kTapeRanges[parameter].standard);
    showChangedTapeValue(column);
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
    else if (column == selectedPlaceTape[tapeScreen] && knob.unit == Unit::kFreeze)
    {
        setFreeze(!isFrozen());
        showTapeValue(column);
    }
    else if (column == selectedPlaceTape[tapeScreen] &&
             (getNames(knob.unit) != nullptr || knob.unit == Unit::kChannels))
    {
        const bool isChannels = knob.unit == Unit::kChannels;
        const int value = isChannels ? getChannels() : mtProject.values.getTape(knob.parameter);
        const int last = isChannels ? 2 : kTapeRanges[knob.parameter].max;
        const int next = value < last ? value + 1 : 0;
        isChannels ? setChannels(next) : setValue(knob.parameter, next);
        showAllTapeValues();
    }
    selectedPlaceTape[tapeScreen] = column;
    refreshTapeFrame();
}

void cMasterParams::showAllTapeValues()
{
    showTapeTitle();
    for (int i = 0; i < getTapeColumns(); i++)
    {
        showTapeValue(i);
    }
}

void cMasterParams::showChangedTapeValue(int column)
{
    const Unit unit = getPage(tapeScreen).knobs[column].unit;
    if (unit == Unit::kConsoleName || unit == Unit::kReverbName)
    {
        showAllTapeValues(); // the other one has other frequencies, or times
        return;
    }
    showTapeValue(column);
}

// Goes on to the other page of the pair at the end
void cMasterParams::moveTapeColumn(int direction)
{
    const Page& page = getPage(tapeScreen);
    const int column = selectedPlaceTape[tapeScreen] + direction;
    const uint8_t other = column < 0 ? page.previous : column >= page.count ? page.next : 0;
    if (other != 0)
    {
        selectedPlaceTape[other] = column < 0 ? getPage(other).count - 1 : 0;
        switchToTapeScreen(other);
        return;
    }
    selectedPlaceTape[tapeScreen] = clamp<int>(column, 0, page.count - 1);
    refreshTapeFrame();
}
