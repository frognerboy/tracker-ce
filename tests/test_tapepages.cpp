// The Tape, Wobble and Console pages of Master, with the real keys and the wheel: what is on the screen, what
// is stored in the project and what reaches the sound.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#define private public
#define protected public
#include "FakeTimer.h"
#include "fileManager.h"
#include "masterParams/masterParams.h"
#include "mtAudioEngine.h"
#undef private
#undef protected

// The screen has clocks among its global objects, so there has to be one before them.
static struct Clock
{
    Clock()
    {
        Timer* timer = new FakeTimer;
        elapsedMillis::init(timer);
        elapsedMicros::init(timer);
    }
} clockBeforeAll __attribute__((init_priority(101)));

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

// A display that remembers
struct Control
{
    std::string text, text2;
    int value = 0, x = -1;
    bool isShown = false;
    void* data = nullptr;
};
static std::map<int, Control> controls;
static std::string title;
void cDisplay::setControlText(hControl c, const char* t) { controls[c].text = t; }
void cDisplay::setControlText2(hControl c, const char* t) { controls[c].text2 = t; }
void cDisplay::setControlValue(hControl c, int v) { controls[c].value = v; }
void cDisplay::setControlShow(hControl c) { controls[c].isShown = true; }
void cDisplay::setControlHide(hControl c) { controls[c].isShown = false; }
void cDisplay::setControlData(hControl c, void* d) { controls[c].data = d; }
void cDisplay::setControlPosition(hControl c, int16_t x, int16_t) { controls[c].x = x; }
void TitleBar::setTitle(const char* t) { title = t; }

// Keys
static void (*plain[256])();
static void (*withState[256])(uint8_t);
static void (*withNumber[256])(uint8_t, uint8_t);
static void (*wheel)(int16_t);
static void forget(int key) { plain[key] = nullptr, withState[key] = nullptr, withNumber[key] = nullptr; }
void InputProcessor::clearButton(uint8_t b) { forget(b); }
void InputProcessor::clearButtonsRange(uint8_t a, uint8_t b) { for (int i = a; i <= b; i++) forget(i); }
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { forget(b), plain[b] = f; }
void InputProcessor::setButtonObj(uint8_t b, void (*f)(uint8_t)) { forget(b), withState[b] = f; }
void InputProcessor::setButtonObj(uint8_t b, void (*f)(uint8_t, uint8_t)) { forget(b), withNumber[b] = f; }
void InputProcessor::setPotObj(uint8_t, void (*f)(int16_t), bool) { wheel = f; }
static bool press(int key)
{
    const bool isUsed = plain[key] || withState[key] || withNumber[key];
    for (int state : { buttonPress, buttonRelease })
    {
        if (plain[key] && state == buttonPress)
            plain[key]();
        else if (withState[key])
            withState[key](state);
        else if (withNumber[key])
            withNumber[key](key - interfaceButton0, state);
    }
    return isUsed;
}

// The meters of the mixer: no sound
float audioEngine::getDelayRMS(uint8_t) { return -1; }
float audioEngine::getReverbRMS(uint8_t) { return -1; }
float audioEngine::getLineInRMS(uint8_t) { return -1; }
float audioEngine::getDryMixRMS(uint8_t) { return -1; }
float playerEngine::getRMSValue() { return -1; }

static int refreshes = 0;
void audioEngine::refreshTape() { refreshes++; }
static int consoleRefreshes = 0;
void audioEngine::refreshConsole(bool) { consoleRefreshes++; }
static int delayRefreshes = 0;
void audioEngine::refreshDelayStyle() { delayRefreshes++; }
static AudioEffectShortDelay delayEffect;
template<> AudioEffectShortDelay* MixerAndFxs<8>::getDelay() { return &delayEffect; }
static int reverbRefreshes = 0;
void audioEngine::refreshReverb() { reverbRefreshes++; }
static int compressorRefreshes = 0;
void audioEngine::refreshCompressor() { compressorRefreshes++; }
static BusCompressor compressor;
template<> BusCompressor* MixerAndFxs<8>::getCompressor() { return &compressor; }

static strMtValues& values() { return mtProject.values; }
static Control& label(int i) { return controls[masterParams.label[i]]; }
static Control& bar(int i) { return controls[masterParams.barControl[i]]; }
static int frame() { return controls[masterParams.frameControl].value; }

static void turn(int by) { wheel(by); }
static bool isDown[256];
bool Buttons::isButtonPressed(int n) { return isDown[n]; }

int main()
{
    // The objects are blank memory here. Give the controls their numbers.
    static uint32_t theme[4096];
    display.theme = (decltype(display.theme))theme;
    static InputProcessor* const input = (InputProcessor*)calloc(1, 4096);
    ModuleBase::ip = input;
    static TitleBar* const bars = (TitleBar*)calloc(1, 4096);
    ModuleBase::titleBar = bars;
    cMasterParams& m = masterParams;
    int next = 1;
    for (int i = 0; i < 8; i++)
    {
        m.label[i] = next++;
        m.barControl[i] = next++;
        m.trackNameLabel[i] = next++;
        m.trackVolumeBar[i] = next++;
    }
    m.frameControl = next++;
    m.bgLabel = next++;
    m.delayPingpongEnableList = next++;
    m.delaySyncEnableList = next++;
    m.delaySyncRateList = next++;
    m.limiterSidechainList = next++;
    m.saturationList = next++;
    for (auto& cover : m.blankSpaceCover)
        cover = next++;
    m.knobPanel = next++;
    m.meterNeedle = next++;
    m.displayType = cMasterParams::displayMode::masterValues;
    m.setMasterScreenFunct();

    printf("A project from before the tape\n");
    memset((void*)&values(), 0, sizeof(strMtValues));
    for (int i = 0; i < kTapeParametersCount; i++)
        if (values().getTape((TapeParameter)i) != kTapeRanges[i].standard)
            CHECK(!"has the defaults");
    values().midiInstrument[0].reserved[0] = 33; // from build 6 to 8
    values().midiInstrument[0].reserved[1] = 20;
    CHECK(values().getTape(kTapeDrive) == 33 && values().getTape(kTapeWobble) == 20);

    printf("What is stored comes back, and nothing else changes\n");
    {
        bool isRight = true;
        for (int i = 0; i < kTapeParametersCount; i++)
            for (int v = -300; v <= 300; v++)
            {
                strMtValues before = values(), after = values();
                after.setTape((TapeParameter)i, v);
                isRight = isRight && after.getTape((TapeParameter)i) == std::clamp<int>(v, kTapeRanges[i].min, kTapeRanges[i].max);
                int bytes = 0;
                for (size_t b = 0; b < sizeof before; b++)
                    bytes += ((uint8_t*)&before)[b] != ((uint8_t*)&after)[b];
                isRight = isRight && bytes <= 1;
                for (int k = 0; k < kTapeParametersCount; k++)
                    isRight = isRight && (k == i || after.getTape((TapeParameter)k) == before.getTape((TapeParameter)k));
            }
        CHECK(isRight);
    }

    printf("Master\n");
    m.switchToMaster();
    CHECK(label(6).text == "Tape" && label(6).text2 == "-4.1 dB" && bar(6).value == 33);
    CHECK(label(7).text == "Wobble" && label(7).text2 == "20");
    press(interfaceButton6);
    CHECK(title == "Master 1/3   Press Tape again for more" && m.selectedPlace == 6);
    press(interfaceButtonRight);
    CHECK(title == "Master 1/3   Press Wobble again for more");
    press(interfaceButtonLeft);
    press(interfaceButtonLeft);
    CHECK(title == "Master 1/3");
    press(interfaceButtonRight);
    turn(5);
    CHECK(values().getTape(kTapeDrive) == 38 && label(6).text2 == "-2.9 dB" && refreshes == 1);

    printf("Tape page: the same key again\n");
    press(interfaceButton6);
    CHECK(title == "Tape 1/3" && frame() == 0);
    for (int i = 0; i < 8; i++)
        printf("  %s: %s, bar %d%s\n", label(i).text.c_str(), label(i).text2.c_str(), bar(i).value, bar(i).isShown ? "" : " hidden");
    CHECK(label(0).text == "Input" && label(0).text2 == "-2.9 dB" && label(1).text2 == "15 ips" && label(2).text2 == "456" && label(3).text2 == "0");
    CHECK(label(4).text2 == "0" && label(5).text2 == "0" && label(6).text2 == "0 dB" && label(7).text == "More");
    CHECK(bar(3).value == 50 && bar(6).value == 50 && !bar(1).isShown && !bar(7).isShown);
    Control& list = controls[m.delaySyncEnableList];
    CHECK(list.isShown && ((strList*)list.data)->length == 4 && list.value == 1);
    CHECK(controls[m.blankSpaceCover[0]].x == 702);

    turn(-100);
    CHECK(label(0).text2 == "Off" && values().getTape(kTapeDrive) == 0);
    turn(1);
    CHECK(label(0).text2 == "-11.8 dB");
    turn(200);
    CHECK(label(0).text2 == "+10.0 dB");
    turn(-50);
    CHECK(label(0).text2 == "0.0 dB" && values().getTape(kTapeDrive) == 50);
    press(interfaceButton1);
    CHECK(frame() == 1 && label(1).text2 == "15 ips"); // only selected
    press(interfaceButton1);
    CHECK(label(1).text2 == "7.5 ips" && list.value == 2);
    press(interfaceButton1);
    press(interfaceButton1);
    CHECK(label(1).text2 == "30 ips");
    turn(1);
    CHECK(label(1).text2 == "15 ips");
    turn(9);
    CHECK(label(1).text2 == "Cassette");
    press(interfaceButtonUp);
    CHECK(label(1).text2 == "7.5 ips");
    press(interfaceButtonDown);
    CHECK(label(1).text2 == "Cassette");
    press(interfaceButtonDelete);
    CHECK(label(1).text2 == "15 ips");
    for (int i = 0; i < 5; i++)
        press(interfaceButtonRight);
    CHECK(frame() == 6 && title == "Tape 1/3");
    press(interfaceButtonRight);
    CHECK(frame() == 0 && title == "Tape 2/3");
    press(interfaceButtonLeft);
    CHECK(frame() == 6 && title == "Tape 1/3");
    turn(3);
    CHECK(label(6).text2 == "+3 dB");
    turn(-30);
    CHECK(label(6).text2 == "-12 dB" && bar(6).value == 0);
    press(interfaceButtonDelete);
    CHECK(label(6).text2 == "0 dB");
    press(interfaceButton2);
    press(interfaceButton2);
    CHECK(label(2).text2 == "900" && values().getTape(kTapeType) == 1);
    turn(-4);
    CHECK(label(2).text2 == "456");
    press(interfaceButton4);
    turn(40);
    CHECK(label(4).text2 == "+10" && values().getTape(kTapeLow) == 10);
    press(interfaceButtonDelete);
    press(interfaceButton3);
    turn(12);
    CHECK(label(3).text2 == "+12" && bar(3).value == 62);

    printf("Back, and the lists of the other pages are as they were\n");
    withState[interfaceButtonShift](buttonPress);
    CHECK(label(7).text == "Back"); // straight to Master
    withState[interfaceButtonShift](buttonRelease);
    CHECK(label(7).text == "More");
    press(interfaceButton7);
    CHECK(title == "Tape 2/3" && !list.isShown);
    for (int i = 0; i < 8; i++)
        printf("  %s: %s, bar %d%s\n", label(i).text.c_str(), label(i).text2.c_str(), bar(i).value, bar(i).isShown ? "" : " hidden");
    CHECK(label(0).text2 == "0" && label(1).text2 == "0" && label(2).text2 == "50" && label(3).text2 == "Off" &&
          label(4).text2 == "After" && label(5).text2 == "On" && label(6).text2 == "100%" && label(7).text == "More");
    {
        const int before = refreshes, consoles = consoleRefreshes;
        press(interfaceButton0);
        turn(4);
        press(interfaceButton1);
        turn(-25);
        press(interfaceButton4);
        press(interfaceButton4);
        press(interfaceButton5);
        press(interfaceButton5);
        CHECK(label(0).text2 == "+4" && label(1).text2 == "-10" && label(4).text2 == "Before" && label(5).text2 == "Off");
        CHECK(refreshes == before + 4 && consoleRefreshes == consoles);
        for (int i : { 0, 1, 4, 5 })
        {
            press(interfaceButton0 + i);
            if (i == 4 || i == 5) // the press went on to the next
                CHECK(label(i).text2 != "");
            press(interfaceButtonDelete);
        }
    }
    press(interfaceButton7);
    CHECK(title == "Tape 3/3 Wobble");
    press(interfaceButton7);
    CHECK(title.find("Master 1") == 0 && m.tapeScreen == 0 && label(6).text2 == "0.0 dB" && !list.isShown && m.selectedPlace == 6);
    m.switchToDelayScreen();
    CHECK(list.data == &m.syncEnableData && list.isShown);
    m.switchToMaster();

    printf("Wobble page\n");
    press(interfaceButton7);
    press(interfaceButton7);
    CHECK(title == "Tape 3/3 Wobble");
    for (int i = 0; i < 8; i++)
        printf("  %s: %s, bar %d%s\n", label(i).text.c_str(), label(i).text2.c_str(), bar(i).value, bar(i).isShown ? "" : " hidden");
    CHECK(label(0).text2 == "20" && label(1).text2 == "50" && label(2).text2 == "0.55 Hz" && label(7).text == "Back");
    CHECK(!list.isShown && bar(1).isShown && !bar(7).isShown && controls[m.blankSpaceCover[0]].x == 502);
    press(interfaceButton2);
    turn(100);
    CHECK(label(2).text2 == "4.40 Hz");
    turn(-100);
    CHECK(label(2).text2 == "0.07 Hz");

    printf("The Master key goes on to the mixer and comes back here\n");
    m.switchScreen();
    CHECK(m.displayType == cMasterParams::displayMode::mixer);
    m.switchScreen();
    m.switchScreen();
    CHECK(title == "Tape 3/3 Wobble" && frame() == 2);

    printf("Console\n");
    {
        m.switchToMaster();
        press(interfaceButton4);
        CHECK(title == "Master EQ" && label(6).text == "Console" && label(6).text2 == "Off");
        press(interfaceButton6);
        CHECK(title == "Console EQ 1/2" && !m.isEqualizerScreen && frame() == 0 && label(0).text2 == "Off");
        const int tapes = refreshes;
        turn(7); // one at a time
        CHECK(label(0).text2 == "N Type" && consoleRefreshes == 1 && refreshes == tapes);
        press(interfaceButton1);
        turn(1);
        CHECK(label(1).text2 == "45 Hz");
        press(interfaceButton2);
        turn(5);
        CHECK(label(2).text2 == "+2.5 dB");
        CHECK(values().getTape((TapeParameter)(kConsoleChannel + kConsoleLow)) == 5);
        press(interfaceButton6);
        turn(40);
        press(interfaceButton7);
        CHECK(title == "Console EQ 2/2" && label(0).text2 == "Stereo" && label(7).text == "Back");
        for (int i = 0; i < 8; i++)
            printf("  %s: %s, bar %d\n", label(i).text.c_str(), label(i).text2.c_str(), bar(i).value);
        CHECK(label(1).text2 == "110 Hz" && label(2).text2 == "700 Hz" && label(3).text2 == "3.2 kHz" && label(4).text2 == "12 kHz");
        press(interfaceButton4);
        turn(1);
        CHECK(label(4).text2 == "16 kHz");

        // Apart: the sides start as the middle
        press(interfaceButton0);
        press(interfaceButton0);
        CHECK(title == "Console EQ 2/2   Middle" && values().getTape(kConsoleSplit) == kConsoleMidSide);
        bool isSame = true;
        for (int i = 0; i < kConsoleChannelParametersCount; i++)
            isSame = isSame && values().getTape((TapeParameter)(kConsoleSide + i)) == values().getTape((TapeParameter)(kConsoleChannel + i));
        CHECK(isSame);
        press(interfaceButton0);
        CHECK(title == "Console EQ 2/2   Sides");
        press(interfaceButtonLeft);
        CHECK(title == "Console EQ 1/2   Sides" && frame() == 6 && label(6).text2 == "40");
        turn(-10);
        press(interfaceButton2);
        turn(-15);
        CHECK(label(2).text2 == "-5.0 dB" && values().getTape((TapeParameter)(kConsoleSide + kConsoleLow)) == -10 &&
              values().getTape((TapeParameter)(kConsoleChannel + kConsoleLow)) == 5 &&
              values().getTape((TapeParameter)(kConsoleSide + kConsoleDrive)) == 30);
        // Together and apart again: nothing is lost
        press(interfaceButton7);
        press(interfaceButton0);
        CHECK(title == "Console EQ 2/2" && values().getTape(kConsoleSplit) == kConsoleStereoAgain);
        press(interfaceButton0);
        press(interfaceButton0);
        CHECK(title == "Console EQ 2/2   Sides" && values().getTape((TapeParameter)(kConsoleSide + kConsoleLow)) == -10);
        press(interfaceButtonDelete);
        CHECK(title == "Console EQ 2/2");

        // The other console has other frequencies
        press(interfaceButtonLeft);
        press(interfaceButton0);
        press(interfaceButton0);
        CHECK(label(0).text2 == "S Type" && label(1).text2 == "30 Hz");
        m.switchScreen();
        m.switchScreen();
        m.switchScreen();
        CHECK(title == "Console EQ 1/2");
        press(interfaceButton7);
        press(interfaceButton7);
        CHECK(title.find("Master 1") == 0);
        press(interfaceButton4);
        CHECK(label(6).text2 == "S Type");
    }

    printf("Bus compressor\n");
    {
        const int tapes = refreshes, consoles = consoleRefreshes;
        m.switchToMaster();
        press(interfaceButton3);
        CHECK(title == "Master Limiter" && label(6).text == "Bus Comp" && label(6).text2 == "Off");
        press(interfaceButton6);
        CHECK(title == "Bus Comp 1/2" && !m.isLimiterScreen && frame() == 0);
        for (int i = 0; i < 8; i++)
            printf("  %s: %s, bar %d%s\n", label(i).text.c_str(), label(i).text2.c_str(), bar(i).value, bar(i).isShown ? "" : " hidden");
        CHECK(label(0).text2 == "-12 dB" && label(1).text2 == "10 ms" && label(2).text2 == "Off" && label(3).text2 == "Auto");
        const auto& panel = m.panelData;
        CHECK(panel.count == 7 && !panel.isLit && panel.knobs[0].position == 70 && panel.knobs[1].position == 80 && panel.knobs[2].position == 0 && panel.knobs[6].position == 100);
        CHECK(label(4).text2 == "0.0 dB" && label(5).text2 == "Off" && label(6).text2 == "100%" && label(7).text == "More" && label(7).text2 == "-0.0 dB");
        CHECK(controls[m.knobPanel].isShown && controls[m.meterNeedle].isShown && !bar(0).isShown && !bar(7).isShown && !controls[m.blankSpaceCover[0]].isShown);
        press(interfaceButton2);
        turn(9); // one at a time
        press(interfaceButton2);
        CHECK(label(2).text2 == "4:1" && values().getTape(kCompRatio) == 2 && panel.isLit && panel.knobs[2].position == 66);
        press(interfaceButton0);
        turn(-5);
        CHECK(label(0).text2 == "-17 dB" && panel.knobs[0].position == 57);
        press(interfaceButton4);
        turn(5);
        CHECK(label(4).text2 == "+2.5 dB" && compressorRefreshes == 4 && refreshes == tapes && consoleRefreshes == consoles);
        // The meter
        const auto needle = [&] { return controls[m.meterNeedle].value; };
        compressor.goals[compressor.current].isOn = true;
        compressor.needle = 0.16f;
        m.showReduction(false);
        CHECK(label(7).text2 == "-3.2 dB" && needle() == 160 && panel.meter == 1 && compressor.meter == 1);
        isDown[interfaceButtonShift] = true;
        press(interfaceButtonRight);
        press(interfaceButtonRight); // the end
        compressor.needle = 0.7943f;
        m.showReduction(false);
        CHECK(panel.meter == 2 && compressor.meter == 2 && label(7).text2 == "+1.0 VU" && frame() == 4);
        press(interfaceButtonLeft);
        press(interfaceButtonLeft);
        press(interfaceButtonLeft);
        compressor.needle = 0.5f;
        m.showReduction(false);
        CHECK(panel.meter == 0 && compressor.meter == 0 && label(7).text2 == "-3.0 VU");
        compressor.needle = 0.01f;
        m.showReduction(false);
        CHECK(label(7).text2 == "- VU");
        press(interfaceButtonRight);
        isDown[interfaceButtonShift] = false;
        compressor.needle = 0.16f;
        m.showReduction(false);
        compressor.goals[compressor.current].isOn = false; // it falls back
        m.showReduction(false);
        CHECK(label(7).text2 == "-2.4 dB" && needle() == 120);
        for (int i = 0; i < 40; i++)
            m.showReduction(false);
        CHECK(label(7).text2 == "-0.0 dB" && needle() == 0);
        press(interfaceButton7);
        CHECK(title == "Bus Comp 2/2" && panel.count == 1 && panel.isLit && controls[m.knobPanel].isShown && label(0).text == "Colour" && label(0).text2 == "Off" && label(7).text == "Back" && !bar(7).isShown);
        turn(9);
        CHECK(label(0).text2 == "SSL" && values().getTape(kCompColour) == 1 && compressorRefreshes == 5);
        press(interfaceButton7);
        CHECK(title.find("Master 1") == 0 && !controls[m.knobPanel].isShown && !controls[m.meterNeedle].isShown);
        press(interfaceButton6);
        press(interfaceButton6);
        CHECK(title == "Tape 1/3" && !controls[m.knobPanel].isShown && !bar(7).isShown && controls[m.blankSpaceCover[0]].isShown);
    }

    printf("Styles of the reverb\n");
    {
        m.switchToMaster();
        press(interfaceButton1);
        CHECK(title == "Master Reverb" && label(5).text == "Style" && label(5).text2 == "Classic" && bar(5).isShown == false);
        press(interfaceButton5);
        CHECK(title == "Reverb Style 1/2" && label(0).text2 == "Classic" && label(1).text2 == "50" && label(6).text2 == "1980s" && label(7).text == "More" && !m.isReverbScreen);
        const int before = reverbRefreshes;
        turn(3);
        CHECK(label(0).text2 == "Plate" && label(1).text2 == "1.90 s" && reverbRefreshes == before + 1 && values().getTape(kReverbType) == 1);
        turn(1);
        CHECK(label(0).text2 == "Hall" && label(1).text2 == "4.90 s");
        press(interfaceButton1);
        turn(50);
        CHECK(label(1).text2 == "40.0 s");
        press(interfaceButtonDelete);
        press(interfaceButton7);
        CHECK(title == "Reverb Style 2/2" && label(2).text2 == "Stereo" && label(7).text == "Back");
        press(interfaceButton7);
        CHECK(title.find("Master 1") == 0);
        press(interfaceButton1);
        CHECK(label(5).text2 == "Hall");
        press(interfaceButton1); // the other knobs are for both
        turn(1);
        CHECK(reverbRefreshes > before + 3);
        press(interfaceButton5);
        press(interfaceButton0);
        press(interfaceButtonDelete);
        CHECK(label(0).text2 == "Classic");
    }

    printf("Styles of the delay\n");
    {
        m.switchToMaster();
        press(interfaceButton2);
        CHECK(title == "Master Delay" && label(7).text == "More" && label(7).text2 == "Classic" && label(5).text == "Filter");
        isDown[interfaceButtonShift] = true;
        withState[interfaceButtonShift](buttonPress);
        CHECK(label(7).text == "Back");
        press(interfaceButton7);
        CHECK(title.find("Master 1") == 0);
        isDown[interfaceButtonShift] = false;
        press(interfaceButton2);
        press(interfaceButton7);
        CHECK(title == "Delay Style 1/2" && !m.isDelayScreen && label(0).text2 == "Classic" && label(5).text2 == "Same" && label(4).text2 == "100%");
        turn(5);
        turn(5);
        CHECK(label(0).text2 == "Tape" && delayRefreshes == 2);
        press(interfaceButton5);
        turn(9); // one at a time
        CHECK(label(5).text2 == "x 4/3");
        press(interfaceButton7);
        CHECK(title == "Delay Style 2/2" && label(0).text2 == "Off" && label(1).text2 == "Off");
        press(interfaceButton1);
        delayEffect.setStudio({});
        turn(1);
        CHECK(label(1).text2 == "On" && bar(1).value == 100 && delayEffect.isFrozen());
        press(interfaceButton1);
        CHECK(label(1).text2 == "Off" && !delayEffect.isFrozen() && values().getTape(kDelayType) == 2);
        press(interfaceButton1);
        press(interfaceButtonDelete);
        CHECK(label(1).text2 == "Off" && !delayEffect.isFrozen() && values().getTape(kDelayType) == 2);
        press(interfaceButton7);
        press(interfaceButton2);
        CHECK(label(7).text2 == "Tape" && label(5).text == "High Cut");
        press(interfaceButton7);
        press(interfaceButtonDelete);
        press(interfaceButton0);
        press(interfaceButtonDelete);
    }

    printf("Every knob on all pages, up and down, and back to its default\n");
    {
        bool isRight = true;
        size_t longest = 0;
        for (int screen : { cMasterParams::kTapeScreen, cMasterParams::kTapeMoreScreen, cMasterParams::kWobbleScreen, cMasterParams::kConsoleScreen,
                             cMasterParams::kConsoleMoreScreen, cMasterParams::kCompressorScreen, cMasterParams::kCompressorMoreScreen, cMasterParams::kReverbStyleScreen, cMasterParams::kReverbMoreScreen, cMasterParams::kDelayStyleScreen, cMasterParams::kDelayMoreScreen })
        {
            m.switchToMaster();
            m.switchToTapeScreen(screen);
            for (int c = 0; c < m.getTapeColumns(); c++)
            {
                press(interfaceButton0 + c);
                for (int i = 0; i < 260; i++)
                {
                    press(i < 130 ? interfaceButtonUp : interfaceButtonDown);
                    longest = std::max({ longest, label(c).text.size(), label(c).text2.size() });
                    isRight = isRight && bar(c).value >= 0 && bar(c).value <= 100 && !label(c).text2.empty();
                }
                press(interfaceButtonDelete);
            }
        }
        for (int i = 0; i < kTapeParametersCount; i++)
            isRight = isRight && (values().getTape((TapeParameter)i) == kTapeRanges[i].standard || (i >= kConsoleSide && i < kTapeLoBias) || i == kConsoleSplit);
        printf("  the longest text has %d letters\n", (int)longest);
        CHECK(isRight && longest <= 10);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
