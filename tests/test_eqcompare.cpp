// Before and after on the page of the Sound EQ: both are equally loud, and nothing stays behind.
#include "FakeTimer.h"
#include "fileManager.h"
#include "mtAudioEngine.h"
#include "samplePlayback/soundEqCompare.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

struct { bool isOn; int instrument; SoundEqParams params; float gain; } heard;
void audioEngine::setEqAudition(bool isOn, uint8_t instrument, const SoundEqParams& params, float gain)
{
    heard = { isOn, instrument, params, gain };
}
static SoundEq voices[8];
static int playingVoice = -1;
const SoundEq* playerEngine::getEqOf(uint8_t instrument)
{
    static int asked = 0;
    const int voice = asked++ % 8;
    return instrument == 5 && voice == playingVoice ? &voices[voice] : nullptr;
}
static uint32_t refreshed = 0;
void playerEngine::setRefreshBit(uint32_t mask) { refreshed |= mask; }
static int savedInstrument = -1;
void cFileManager::setInstrumentStructChanged(uint8_t index) { savedInstrument = index; }

// Pink-like noise with a bass line
static float noise(int i)
{
    static float slow = 0;
    slow = 0.97f * slow + (rand() % 2001 - 1000) * 0.3f;
    return slow + 3000 * sinf(i * 6.2831853f * 80 / 44100);
}

static void playFor(int ms)
{
    static int at = 0;
    for (int t = 0; t < ms; t += 3)
    {
        fakeTimer.now += 3;
        int16_t block[AUDIO_BLOCK_SAMPLES];
        for (int16_t& s : block) s = lrintf(noise(at++));
        if (playingVoice >= 0 && SoundEqListener::isListeningTo(&voices[playingVoice])) SoundEqListener::hear(block);
        soundEqCompare.update();
    }
}

static double rms(const SoundEqParams& params, float gain)
{
    SoundEq eq;
    eq.set(params, true, gain);
    srand(1);
    double sum = 0;
    for (int b = 0; b < 400; b++)
    {
        int16_t block[AUDIO_BLOCK_SAMPLES];
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++) block[i] = lrintf(noise(b * AUDIO_BLOCK_SAMPLES + i));
        eq.process(block, block, 65536, 65536);
        for (int16_t s : block) sum += (double)s * s;
    }
    return 10 * log10(sum / (400 * AUDIO_BLOCK_SAMPLES));
}

int main()
{
    elapsedMillis::init(&fakeTimer);
    elapsedMicros::init(&fakeTimer);
    strInstrument& i = mtProject.instrument[5];
    i = defaultInstrumentParams;
    i.isActive = 1;

    printf("Nothing changed: no work, no gain\n");
    playingVoice = 3;
    soundEqCompare.open(5);
    playFor(1000);
    CHECK(!soundEqCompare.isChanged() && !SoundEqListener::isListeningTo(&voices[3]) && !SoundEqListener::isDone());
    soundEqCompare.toggle();
    CHECK(heard.isOn && heard.instrument == 5 && heard.params == SoundEqParams{} && heard.gain == 1.0f);
    soundEqCompare.toggle();
    CHECK(!heard.isOn && !soundEqCompare.isBeforeHeard());

    printf("A broad boost makes the sound before louder, too\n");
    for (const SoundEqParams& eq : { SoundEqParams{ .low = 12, .mid = 12, .high = 12 }, SoundEqParams{ .low = -16, .mid = -10 },
                                     SoundEqParams{ .lowCut = 30, .highCut = 30 } })
    {
        i.setSoundEq(eq);
        playFor(3000);
        soundEqCompare.toggle();
        const double before = rms({}, heard.gain), after = rms(eq, 1.0f);
        printf("  gain %.2f, before %.1f dB, after %.1f dB\n", heard.gain, before, after);
        CHECK(heard.isOn && fabs(before - after) < 3.0);
        const float gain = heard.gain;
        playFor(3000);
        CHECK(fabs(heard.gain / gain - 1) < 0.15); // it does not wander while one listens
        soundEqCompare.showAfter();
        CHECK(!heard.isOn);
    }

    printf("Turned after the song has stopped, the last moment counts\n");
    playingVoice = -1;
    i.setSoundEq({ .low = 20, .mid = 20, .high = 20 });
    playFor(300);
    soundEqCompare.toggle();
    printf("  gain %.2f\n", heard.gain);
    CHECK(heard.gain > 1.4f);

    printf("Delete on Compare puts it back\n");
    i.volume = 70;
    refreshed = 0;
    soundEqCompare.revert();
    CHECK(!heard.isOn && i.getSoundEq() == SoundEqParams{} && i.volume == 50 && savedInstrument == 5 &&
          refreshed == (SOUND_EQ_MASK | VOLUME_MASK) && !soundEqCompare.isChanged());

    printf("Leaving the page while Before is heard\n");
    i.setSoundEq({ .high = 4 });
    playingVoice = 0;
    playFor(500);
    soundEqCompare.toggle();
    CHECK(heard.isOn);
    soundEqCompare.close();
    CHECK(!heard.isOn && i.getSoundEq() == SoundEqParams{ .high = 4 } && !SoundEqListener::isListeningTo(&voices[0]));
    playFor(500);
    soundEqCompare.toggle();
    CHECK(!heard.isOn && !SoundEqListener::isListeningTo(&voices[0]));
    soundEqCompare.open(5);
    CHECK(!soundEqCompare.isChanged());

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
