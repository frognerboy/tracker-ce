#include "tape_transport.h"
#include "AudioStream.h"

#include <cmath>

namespace
{
constexpr float kBlockSeconds = AUDIO_BLOCK_SAMPLES / 44100.0f;
constexpr float kTwoPi = 6.2831853f;
constexpr float kStartSeconds = 0.25f; // to come up to speed after a stop

void advance(float& phase, float hz)
{
    phase += kTwoPi * hz * kBlockSeconds;
    if (phase > kTwoPi)
    {
        phase -= kTwoPi;
    }
}
} // namespace

TapeTransport::Depths TapeTransport::goals[2];
volatile uint8_t TapeTransport::current = 0;
TapeTransport::Depths TapeTransport::now;
float TapeTransport::wobble = 1.0f;
float TapeTransport::wowPhase = 0.0f;
float TapeTransport::flutterPhase1 = 0.0f;
float TapeTransport::flutterPhase2 = 0.0f;
float TapeTransport::random[2][2] = {};
uint32_t TapeTransport::seed = 1;
volatile float TapeTransport::recordHz = 0.0f;
float TapeTransport::recordPhase = 0.0f;
float TapeTransport::recordCurve = 0.0f;
bool TapeTransport::isRecordOn = false;

float TapeTransport::getWowHz(uint8_t speed)
{
    // 0.07 Hz to 4.4 Hz, 0.55 Hz in the middle
    return 0.55f * powf(8.0f, ((speed < 100 ? speed : 100) - 50) * 0.02f);
}

void TapeTransport::setWobble(const Wobble& settings)
{
    const auto part = [](uint8_t value) { return (value < 100 ? value : 100) * 0.01f; };
    const float x = part(settings.amount);
    const float amount = x * x; // fine at the bottom, seasick at the top

    Depths& next = goals[current ^ 1];
    next.wow = amount * 0.014f * part(settings.wow); // 0.7 % each way in the middle
    next.wowHz = getWowHz(settings.wowSpeed);
    next.flutter = amount * 0.003f * part(settings.flutter);
    next.drift = amount * 0.0025f * part(settings.drift);
    next.uneven = 0.6f * part(settings.drift);
    next.isOn = amount > 0.0f;
    asm volatile("" ::: "memory");
    current = current ^ 1;
}

AUDIO_CORE_RAM void TapeTransport::nextBlock()
{
    if (isRecordOn)
    {
        turnRecord();
    }
    const Depths& goal = goals[current];
    if (!goal.isOn && now.wow + now.flutter + now.drift < 1e-6f)
    {
        now = Depths();
        wobble = 1.0f;
        return;
    }
    const auto approach = [](float& x, float to) { x += 0.05f * (to - x); };
    approach(now.wow, goal.wow);
    approach(now.wowHz, goal.wowHz);
    approach(now.flutter, goal.flutter);
    approach(now.drift, goal.drift);
    approach(now.uneven, goal.uneven);

    // Two slow random curves of about 1 on average, below 1 Hz
    float curves[2];
    for (int i = 0; i < 2; i++)
    {
        seed = seed * 1664525u + 1013904223u;
        const float noise = (float)(int32_t)seed * (1.0f / 2147483648.0f);
        random[i][0] += 0.01f * (noise - random[i][0]);
        random[i][1] += 0.02f * (random[i][0] - random[i][1]);
        const float curve = 30.0f * random[i][1];
        curves[i] = curve > 2.0f ? 2.0f : curve < -2.0f ? -2.0f : curve;
    }

    advance(wowPhase, now.wowHz * (1.0f + 0.5f * now.uneven * curves[1]));
    advance(flutterPhase1, 6.1f);
    advance(flutterPhase2, 9.7f);
    const float wow = now.wow * sinf(wowPhase);
    const float flutter = now.flutter * (1.0f + 0.5f * now.uneven * curves[0]) *
                          (sinf(flutterPhase1) + 0.53f * sinf(flutterPhase2));
    wobble = 1.0f + wow + flutter + now.drift * curves[0];
}

void TapeTransport::setVarispeed(float semitones)
{
    target = powf(2.0f, semitones / 12.0f);
}

void TapeTransport::setRecord(int setting)
{
    static constexpr float kTurns[] = { 100.0f / 180.0f, 45.0f / 60.0f, 78.0f / 60.0f }; // in a second
    static constexpr float kDepths[] = { 0.0046f, 0.0128f, 0.035f }; // 8, 22 and 60 cents each way
    if (setting < 1 || setting > 9)
    {
        recordGoal = 0.0f;
        return;
    }
    recordHz = kTurns[(setting - 1) / 3];
    recordGoal = kDepths[(setting - 1) % 3];
}

AUDIO_CORE_RAM void TapeTransport::turnRecord()
{
    isRecordOn = false;
    advance(recordPhase, recordHz);
    // Mostly the hole, and some of the warp, which has more than one wave around the record
    recordCurve = 0.9f * (sinf(recordPhase) + 0.3f * sinf(2.0f * recordPhase) +
                          0.12f * sinf(3.0f * recordPhase));
}

void TapeTransport::setStop(float seconds)
{
    if (seconds > 0.0f)
    {
        stopStep = kBlockSeconds / seconds;
        isStopping = true;
    }
    else
    {
        isStopping = false;
    }
}

AUDIO_CORE_RAM float TapeTransport::next()
{
    const float goal = target;
    const float gap = goal - speed;
    speed = (gap < 0.0005f && gap > -0.0005f) ? goal : speed + 0.25f * gap;

    if (isStopping)
    {
        run = run > stopStep ? run - stopStep : 0.0f;
    }
    else if (run < 1.0f)
    {
        run += kBlockSeconds / kStartSeconds;
        run = run < 1.0f ? run : 1.0f;
    }
    // Not quite still: the voices expect to move
    const float moving = run > 0.002f ? run : 0.002f;
    const float goalDepth = recordGoal;
    if (goalDepth == 0.0f && recordDepth == 0.0f)
    {
        return speed * moving;
    }
    isRecordOn = true;
    recordDepth += 0.03f * (goalDepth - recordDepth);
    if (goalDepth == 0.0f && recordDepth < 1e-5f)
    {
        recordDepth = 0.0f;
    }
    return speed * moving * (1.0f + recordDepth * recordCurve);
}
