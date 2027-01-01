// The eight buttons below the screen in Performance mode, with the real code of the screen: when a track
// goes on or off, also with many at once, and what happens when a button is held for another pattern.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#define private public
#define protected public
#include "FakeTimer.h"
#include "Platform.h"
#include "core/interface.h"
#include "mtConfig.h"
#include "mtSequencer.h"
#include "performanceMode/performanceMode.h"
#include "performanceMode/performanceEngine.h"
#undef private
#undef protected

static struct Clock
{
    FakeTimer* timer = new FakeTimer;
    Clock()
    {
        elapsedMillis::init(timer);
        elapsedMicros::init(timer);
    }
} clockBeforeAll __attribute__((init_priority(101)));

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

static void (*withNumber[256])(uint8_t, uint8_t);
static void (*plain[256])();
static void (*wheel)(int16_t, uint8_t);
void InputProcessor::setButtonObj(uint8_t b, uint8_t, void (*f)()) { plain[b] = f; }
void InputProcessor::setButtonObj(uint8_t b, void (*f)(uint8_t, uint8_t)) { withNumber[b] = f; }
void InputProcessor::setPotObj(uint8_t, void (*f)(int16_t, uint8_t), bool) { wheel = f; }

static bool isOn[16];
static int toggles = 0, now = 0, later = 0, wheelOfEffects = 0;
void cPerformEngine::toggleTrackState(uint8_t track) { isOn[track] = !isOn[track], toggles++; }
PerformState cPerformEngine::getState() const { return {}; }
PerformState cPerformEngine::showState(const PerformState&) { return {}; }
bool PerformState::operator==(const PerformState&) const { return true; }
PerformState Sequencer::takeOverSong() { return {}; }
void Sequencer::setTrackToLoadNow(uint8_t, uint8_t) { now++; }
void Sequencer::setTrackToLoadOnSwitch(uint8_t, uint8_t) { later++; }

bool isSampleTrack(int track) { return track < 8; }

static bool down[256];
bool Buttons::isButtonPressed(int n) { return down[n]; }
// As the driver does it
static void press(int n) { if (withNumber[n]) withNumber[n](n, buttonPress); down[n] = true; }
static void release(int n) { if (withNumber[n]) withNumber[n](n, buttonRelease); down[n] = false; }
static bool areAll(bool state, int from = 0, int to = 8)
{
    for (int i = from; i < to; i++)
        if (isOn[i] != state)
            return false;
    return true;
}

int main()
{
    static Buttons buttons;
    ModuleBase::buttons = &buttons;
    ModuleBase::ip = (InputProcessor*)calloc(1, 4096);
    mtProject.values.maxTracksMode = 3; // 16 tracks
    cPerformanceMode& m = performanceMode;
    m.start(0);

    printf("On press\n");
    mtConfig.general.performButtons = kPerformOnPress;
    press(2);
    CHECK(isOn[2] && toggles == 1 && m.refreshTrackState == 1);
    release(2);
    CHECK(isOn[2] && toggles == 1);
    press(2);
    CHECK(!isOn[2]);
    release(2);
    CHECK(!isOn[2] && toggles == 2);

    printf("All eight at once, and let go in another order\n");
    for (int i = 0; i < 8; i++)
        press(i);
    CHECK(areAll(true));
    for (int i : { 3, 7, 0, 5, 1, 2, 6, 4 })
        release(i);
    CHECK(areAll(true) && toggles == 10);
    for (int i = 0; i < 8; i++)
        press(i), release(i);
    CHECK(areAll(false));

    printf("Held, and the wheel turned: another pattern, and the track stays as it was\n");
    for (bool before : { false, true })
    {
        isOn[4] = before;
        now = 0;
        mtProject.perfTracksPatterns[4] = 10;
        press(4);
        wheel(1, 1);
        CHECK(isOn[4] == before && now == 1 && mtProject.perfTracksPatterns[4] == 11);
        wheel(1, 1);
        CHECK(isOn[4] == before && now == 2);
        release(4);
        CHECK(isOn[4] == before);
        press(4), release(4);
        CHECK(isOn[4] != before);
        // At the end of the pattern, with Left and Right
        isOn[4] = before, later = 0;
        press(4);
        plain[interfaceButtonRight]();
        plain[interfaceButtonRight]();
        release(4);
        CHECK(isOn[4] == before && later == 1);
    }
    isOn[4] = false;

    printf("Mute with Shift, and another page while one is held\n");
    toggles = 0;
    down[interfaceButtonShift] = true;
    press(1);
    release(1);
    down[interfaceButtonShift] = false;
    CHECK(toggles == 0 && mtProject.values.trackMute[1]);
    press(1);
    plain[interfaceButtonPerformance]();
    wheel(1, 1);
    release(1);
    CHECK(isOn[1] && !isOn[9] && toggles == 1);
    press(1);
    CHECK(isOn[9]);
    release(1);
    plain[interfaceButtonPerformance]();
    press(1), release(1);
    CHECK(!isOn[1]);

    printf("On release, as before\n");
    mtConfig.general.performButtons = kPerformOnRelease;
    memset(isOn, 0, sizeof isOn);
    press(6);
    CHECK(!isOn[6]);
    release(6);
    CHECK(isOn[6]);
    press(6);
    wheel(1, 1);
    release(6);
    CHECK(isOn[6]);

    printf("Any order of it all: on press and on release come to the same\n");
    {
        bool isSame = true;
        for (int run = 0; run < 3000; run++)
        {
            bool result[2][8];
            for (int way : { kPerformOnPress, kPerformOnRelease })
            {
                srand(run);
                mtConfig.general.performButtons = way;
                memset(isOn, 0, sizeof isOn);
                for (int i = 0; i < 40; i++)
                {
                    const int n = rand() % 10;
                    if (n < 8)
                        down[n] ? release(n) : press(n);
                    else if (n == 8)
                        wheel(1, 1);
                    else
                        plain[interfaceButtonLeft]();
                }
                for (int i = 0; i < 8; i++)
                    if (down[i])
                        release(i);
                memcpy(result[way], isOn, 8);
            }
            isSame = isSame && memcmp(result[0], result[1], 8) == 0;
        }
        CHECK(isSame);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
