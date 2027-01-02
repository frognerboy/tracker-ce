#include "pitchLfo.h"
#include "config.h"
#include "util_math.h"

void PitchLfo::begin(int number)
{
    voice = number;
    dice = 0x9e3779b9u * (number + 1);
    position = 0.382f * number - (int)(0.382f * number);
    for (float& waypoint : waypoints)
    {
        waypoint = getRandom();
    }
}

void PitchLfo::setMode(const strInstrument::strEnvBasedLfo& lfo, uint8_t loop)
{
    isRunning = loop == 1 && lfo.getFree() == lfo.kRun;
    isUsed = isRunning || (loop != 3 && lfo.shape == lfoShapeDrift);
}

void PitchLfo::startNote()
{
    if (isUsed && !isRunning)
    {
        // Drift begins in tune.
        sinceLast = 0;
        position = 0.0f;
        waypoints[0] = waypoints[1] = 0.0f;
        waypoints[2] = getRandom();
        waypoints[3] = getRandom();
    }
}

AUDIO_CORE_RAM float PitchLfo::getRandom()
{
    dice ^= dice << 13;
    dice ^= dice >> 17;
    dice ^= dice << 5;
    return (float)(int32_t)dice * (1.0f / 2147483648.0f);
}

AUDIO_CORE_RAM float PitchLfo::get(const envelopeGenerator::strEnv& times, uint8_t shape)
{
    const uint32_t passed = sinceLast;
    sinceLast = 0;
    const int period = times.attack + times.hold + times.decay + times.release; // ms
    if (period > 0)
    {
        const float speed = 1.0f + ((voice * 5) % 8 - 3.5f) * 0.015f;
        position += (float)passed * speed / (1000.0f * period);
    }
    const int whole = (int)position;
    position -= whole;
    for (int i = 0; i < whole && i < 4; i++)
    {
        waypoints[0] = waypoints[1];
        waypoints[1] = waypoints[2];
        waypoints[2] = waypoints[3];
        waypoints[3] = getRandom();
    }

    const float p = position;
    const float* const w = waypoints;
    switch (shape)
    {
        case lfoShapeReverseSaw: return (1.0f - 2.0f * p) * times.amount;
        case lfoShapeSaw: return (2.0f * p - 1.0f) * times.amount;
        case lfoShapeTriangle: return (p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p) * times.amount;
        case lfoShapeSquare: return p < 0.5f ? times.amount : -times.amount;
        case lfoShapeRandom: return w[1] * times.amount;
    }
    // Drift: a curve through the waypoints, without corners
    const float c1 = 0.5f * (w[2] - w[0]);
    const float c2 = w[0] - 2.5f * w[1] + 2.0f * w[2] - 0.5f * w[3];
    const float c3 = 0.5f * (w[3] - w[0]) + 1.5f * (w[1] - w[2]);
    return clamp<float>(((c3 * p + c2) * p + c1) * p + w[1], -1.0f, 1.0f) * times.amount;
}
