// The mixer of the tracks, with the real keys, pads and the wheel: what is on the screen, what is stored in
// the project, and the mutes and solos.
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
#include "mtPadsBacklight.h"
#include "mtSequencer.h"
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
static int compressorRefreshes = 0;
void audioEngine::refreshCompressor() { compressorRefreshes++; }
static BusCompressor compressor;
template<> BusCompressor* MixerAndFxs<8>::getCompressor() { return &compressor; }

static strMtValues& values() { return mtProject.values; }
static Control& label(int i) { return controls[masterParams.label[i]]; }
static Control& bar(int i) { return controls[masterParams.barControl[i]]; }
static int frame() { return controls[masterParams.frameControl].value; }

static void turn(int by) { wheel(by); }

static void (*pads)(uint8_t, uint8_t, int16_t);
void InputProcessor::setPadsGlobal(void (*f)(uint8_t, uint8_t, int16_t)) { pads = f; }
static bool isDown[256];
bool Buttons::isButtonPressed(int n) { return isDown[n]; }
static int lights[48];
void cMtPadsBacklight::setBackLayer(uint8_t state, uint8_t light, uint8_t pad) { lights[pad] = state ? light : 0; }
void cMtPadsBacklight::clearGlobalPads(uint8_t, uint8_t, uint8_t) { memset(lights, 0, sizeof(lights)); }
static int notesOn = 0, notesOff = 0;
void Sequencer::handleNoteOn(byte, byte, signed char, int16_t) { notesOn++; }
void Sequencer::handleNoteOff(byte, byte, byte, int16_t) { notesOff++; }
static int mixRefreshes = 0;
void audioEngine::refreshTrackMix() { mixRefreshes++; }
void audioEngine::refreshSoundMutes() {}
void audioEngine::toggleSoundMute(uint8_t i) { mutedSounds[i / 32] ^= 1u << (i % 32); }
void audioEngine::toggleSoundSolo(uint8_t i) { soloSounds[i / 32] ^= 1u << (i % 32); }
void audioEngine::clearSoundMutes() { mutedSounds[0] = mutedSounds[1] = soloSounds[0] = soloSounds[1] = 0; }
static bool isEngineMuted[8];
void audioEngine::muteTrack(uint8_t t, uint8_t state) { isEngineMuted[t] = state; }

// Shift goes through its function as well.
static void shift(bool isPressed)
{
    isDown[interfaceButtonShift] = isPressed;
    withState[interfaceButtonShift](isPressed ? buttonPress : buttonRelease);
}
static void hold(int track, bool isPressed)
{
    withNumber[interfaceButton0 + track](track, isPressed ? buttonPress : buttonRelease);
}
static void touch(int pad) { pads(pad, buttonPress, 100), pads(pad, buttonRelease, 0); }
static std::string mutes()
{
    std::string s;
    for (int i = 0; i < 8; i++)
    {
        s += values().trackMute[i] ? 'x' : '-';
        if (isEngineMuted[i] != (values().trackMute[i] != 0))
            s += '!';
    }
    return s;
}
static std::string &volumeText(int i) { return label(i).text; }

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
    m.displayType = cMasterParams::displayMode::masterValues;
    m.setMasterScreenFunct();

    for (auto& b : m.trackVolumeBar)
        controls[b].value = -1;
    static InputProcessor* const pressed = input;
    (void)pressed;
    m.buttons = (Buttons*)calloc(1, 4096);
    memset((void*)&values(), 0, sizeof(strMtValues));
    values().maxTracksMode = kMaxTracks16;
    memset(values().trackVolume, 100, 8);
    engine.clearSoundMutes();
    mtConfig.values.padsLightBack = 10, mtConfig.values.padsLightFront = 31, mtConfig.values.padsLightBackDim = 5;
    for (int i = 0; i < 48; i++)
    {
        mtProject.instrument[i].isActive = i < 40;
        sprintf(mtProject.instrument[i].sample.file_name, "Sound%d", i + 1);
    }
    static Sequencer::strPattern pattern;
    sequencer.currentPattern = &pattern;
    for (auto& track : pattern.track)
    {
        track.length = 127;
        for (auto& step : track.step)
            step.note = -1;
    }
    pattern.track[0].step[0] = { 60, 3 };
    pattern.track[7].step[127] = { 60, 20 }; // the very last one
    pattern.track[2].step[5] = { 60, 50 };   // a synth or MIDI
    pattern.track[1].step[9] = { 60, 7 };

    for (playerEngine& voice : instrumentPlayer) // silent ones
        voice.playMemPtr.push_back((AudioPlayMemory*)calloc(1, sizeof(AudioPlayMemory)));
    m.start(2 << 8);
    const auto volumeBar = [&](int i) { return controls[m.trackVolumeBar[i]].value; };

    printf("Solo and mute of tracks\n");
    {
        CHECK(title == "Mixer 2/3  Volume" && volumeText(0) == "6.00 dB" && volumeBar(0) == 100);
        press(interfaceButton2);
        press(interfaceButton5);
        CHECK(mutes() == "--x--x--" && label(2).text2 == "Unmute");
        shift(true);
        CHECK(label(0).text2 == "Solo");
        press(interfaceButton0);
        CHECK(mutes() == "-xxxxxxx" && label(0).text2 == "Unsolo");
        press(interfaceButton2); // a second one
        CHECK(mutes() == "-x-xxxxx");
        shift(false);
        CHECK(label(0).text2 == "Mute" && label(1).text2 == "Unmute");
        press(interfaceButton1); // what the screen says: it can be heard as well
        CHECK(mutes() == "---xxxxx");
        press(interfaceButton1);
        press(interfaceButton2);
        CHECK(mutes() == "-xxxxxxx");
        press(interfaceButton0); // the last one: as it was
        CHECK(mutes() == "--x--x--");
        press(interfaceButton2);
        CHECK(mutes() == "-----x--");
        shift(true);
        press(interfaceButton3);
        shift(false);
        values().trackMute[6] = 0, engine.muteTrack(6, 0); // from another page in the meantime
        shift(true);
        press(interfaceButton4); // a new one, which remembers that
        CHECK(mutes() == "xxxx-xxx");
        press(interfaceButton4);
        CHECK(mutes() == "xxx-xx-x");
        shift(false);
        for (int i = 0; i < 8; i++)
            values().trackMute[i] = 0, engine.muteTrack(i, 0);
    }

    printf("Panning, sends and ducking on the bars\n");
    {
        hold(1, true);
        turn(-3);
        hold(1, false);
        CHECK(values().trackVolume[1] == 97 && mutes() == "--------"); // a turn is not a mute
        press(interfaceButtonRight);
        CHECK(title == "Mixer 2/3  Pan" && volumeText(0) == "Center" && volumeBar(0) == 50);
        hold(1, true), hold(4, true);
        turn(-20);
        press(interfaceButtonUp);
        hold(1, false), hold(4, false);
        CHECK(volumeText(1) == "19 L" && volumeText(4) == "19 L" && volumeBar(1) == 31 && values().getTape((TapeParameter)(kTrackPan + 4)) == -19);
        CHECK(values().trackVolume[1] == 97 && mixRefreshes == 4 && mutes() == "--------");
        hold(1, true);
        turn(120);
        CHECK(volumeText(1) == "50 R" && volumeBar(1) == 100);
        press(interfaceButtonDelete);
        hold(1, false);
        CHECK(volumeText(1) == "Center" && volumeText(4) == "19 L" && mutes() == "--------");
        press(interfaceButtonRight);
        hold(7, true);
        turn(30);
        hold(7, false);
        CHECK(title == "Mixer 2/3  Delay Send" && volumeText(7) == "+30" && volumeBar(7) == 65 && volumeText(4) == "0");
        press(interfaceButtonRight);
        hold(7, true);
        turn(-130);
        hold(7, false);
        CHECK(title == "Mixer 2/3  Reverb Send" && volumeText(7) == "-100" && volumeBar(7) == 0);
        press(interfaceButtonRight);
        press(interfaceButtonRight); // the end
        CHECK(title == "Mixer 2/3  Ducking 250 ms" && volumeText(0) == "Off");
        hold(0, true);
        turn(-4);
        CHECK(volumeText(0) == "Trigger" && volumeBar(0) == 0);
        turn(41);
        CHECK(volumeText(0) == "40%" && volumeBar(0) == 40);
        hold(0, false);
        turn(5); // without a track
        CHECK(title == "Mixer 2/3  Ducking 300 ms" && values().getTape(kDuckRelease) == 30);
        turn(-90);
        CHECK(title == "Mixer 2/3  Ducking 50 ms");
        for (int i = 0; i < 6; i++)
            press(interfaceButtonLeft);
        turn(5);
        CHECK(title == "Mixer 2/3  Volume" && volumeText(1) != "50 R" && values().trackVolume[0] == 100 && values().getTape(kDuckRelease) == 5);
        press(interfaceButton0); // the mute is there on all of them
        CHECK(mutes() == "x-------");
        press(interfaceButton0);
        size_t longest = 0;
        for (int layer = 0; layer < 5; layer++)
        {
            for (int i = 0; i < 260; i++)
            {
                hold(3, true);
                press(i < 130 ? interfaceButtonUp : interfaceButtonDown);
                hold(3, false);
                longest = std::max(longest, volumeText(3).size());
                if (volumeBar(3) < 0 || volumeBar(3) > 100)
                    CHECK(!"the bar is within its frame");
            }
            press(interfaceButtonRight);
        }
        CHECK(longest < sizeof(m.mixerVolumeLabel[0]));
        for (int i = 0; i < 5; i++)
            press(interfaceButtonLeft);
    }

    printf("Sounds on the pads\n");
    {
        touch(5);
        CHECK(notesOn == 1 && notesOff == 1); // as ever
        shift(true);
        m.showSounds();
        CHECK(lights[3] == 10 && lights[7] == 10 && lights[20] == 10 && lights[0] == 0 && lights[39] == 0);
        touch(3);
        CHECK(title == "Muted: Sound4" && engine.isSoundSilent(3) && !engine.isSoundSilent(7) && notesOn == 1 && notesOff == 1);
        bool wasDark = false, wasLit = false;
        for (int i = 0; i < 20; i++)
        {
            m.showSounds();
            wasDark |= lights[3] == 0, wasLit |= lights[3] == 5;
        }
        CHECK(wasDark && wasLit && lights[7] == 10); // it blinks
        touch(45); // an empty one
        CHECK(!engine.isSoundSilent(45));
        pads(9, buttonPress, 100); // the keys may be let go in any order
        shift(false);
        m.showSounds();
        CHECK(title == "Mixer 2/3  Volume" && !m.areSoundsShown && lights[3] == 0 && lights[7] == 0);
        pads(9, buttonRelease, 0);
        CHECK(notesOn == 1 && notesOff == 1 && engine.isSoundSilent(9));
        pads(11, buttonPress, 100); // and the other way round: the note ends
        shift(true);
        pads(11, buttonRelease, 0);
        CHECK(notesOn == 2 && notesOff == 2 && !engine.isSoundSilent(11));
        shift(false);

        isDown[interfaceButtonCopy] = true;
        touch(7);
        CHECK(title == "Solo: Sound8" && engine.isSoundSilent(20) && !engine.isSoundSilent(7));
        touch(20);
        m.showSounds();
        CHECK(lights[7] == 10 && lights[20] == 10 && lights[3] == 5 && lights[1] == 0);
        touch(7), touch(20);
        CHECK(title == "On: Sound21" && engine.isSoundSilent(3) && !engine.hasSoundSolo()); // the mutes are left
        isDown[interfaceButtonCopy] = false;
        press(interfaceButtonDelete);
        CHECK(engine.isSoundSilent(3)); // not without Shift
        shift(true);
        press(interfaceButtonDelete);
        CHECK(!engine.isSoundSilent(3) && !engine.isSoundSilent(9) && title == "All sounds on");
        shift(false);
        m.switchToMaster();
        isDown[interfaceButtonShift] = true;
        touch(3);
        CHECK(!engine.isSoundSilent(3) && notesOn == 3); // only in the mixer
        isDown[interfaceButtonShift] = false;
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
