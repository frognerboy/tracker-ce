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

volatile float TapeTransport::depth = 0.0f;
float TapeTransport::wobble = 1.0f;
float TapeTransport::wow = 0.0f;
float TapeTransport::flutter1 = 0.0f;
float TapeTransport::flutter2 = 0.0f;
float TapeTransport::drift = 0.0f;
uint32_t TapeTransport::seed = 1;

void TapeTransport::setWobble(uint8_t amount)
{
    const float x = (amount < kMaxWobble ? amount : kMaxWobble) / (float)kMaxWobble;
    depth = x * x; // fine at the bottom, seasick at the top
}

AUDIO_CORE_RAM void TapeTransport::nextBlock()
{
    const float amount = depth;
    if (amount == 0.0f)
    {
        wobble = 1.0f;
        return;
    }
    advance(wow, 0.55f);
    advance(flutter1, 6.1f);
    advance(flutter2, 9.7f);
    seed = seed * 1664525u + 1013904223u;
    drift += 0.01f * ((float)(int32_t)seed * (1.0f / 2147483648.0f) - drift);

    // At most some 20 cents each way
    wobble = 1.0f + amount * (0.007f * sinf(wow) + 0.0015f * sinf(flutter1) +
                              0.0008f * sinf(flutter2) + 0.03f * drift);
}

void TapeTransport::setVarispeed(float semitones)
{
    target = powf(2.0f, semitones / 12.0f);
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
    return speed * moving;
}
