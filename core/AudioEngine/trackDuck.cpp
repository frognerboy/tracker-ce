#include "trackDuck.h"

void TrackDuck::set(const int8_t* newAmounts, int releaseMs)
{
    step = AUDIO_BLOCK_SAMPLES * 1000.0f / (AUDIO_SAMPLE_RATE_EXACT * (releaseMs > 0 ? releaseMs : 1));
    for (int track = 0; track < kTracks; track++)
    {
        amounts[track] = newAmounts[track];
    }
    isChanged = true;
}

AUDIO_CORE_RAM void TrackDuck::update()
{
    if (isHit)
    {
        isHit = false;
        left = 1.0f;
    }
    else if (left > 0.0f)
    {
        left = left > step ? left - step : 0.0f;
    }
    else if (!isChanged)
    {
        return;
    }
    isChanged = false;

    // Slow at both ends: it stays down for a moment, and comes back without a corner.
    const float part = left * left * (3.0f - 2.0f * left) * 0.01f;
    for (int track = 0; track < kTracks; track++)
    {
        const int amount = amounts[track];
        const float gain = amount > 0 ? 1.0f - part * amount : 1.0f;
        gains[track] = gain;
        setMixers(track, gain);
    }
}
