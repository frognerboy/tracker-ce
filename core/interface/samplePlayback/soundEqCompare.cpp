#include "soundEqCompare.h"
#include "fileManager.h"
#include "mtAudioEngine.h"

#include <cmath>

SoundEqCompare soundEqCompare;

static constexpr uint32_t kListenEveryMs = 100;

static strInstrument& instrumentAt(int index) { return mtProject.instrument[index]; }

static void refreshVoices(uint32_t mask)
{
    for (int i = 0; i < audioEngine::kVoices; i++)
    {
        instrumentPlayer[i].setRefreshBit(mask);
    }
}

void SoundEqCompare::open(int instrument)
{
    close();
    index = instrument;
    before = instrumentAt(index).getSoundEq();
    volumeBefore = instrumentAt(index).volume;
    measured = before;
    hasSamples = false;
    sumBefore = sumAfter = 0;
    gain = 1.0f;
    isOpen = true;
}

void SoundEqCompare::close()
{
    if (!isOpen)
    {
        return;
    }
    showAfter();
    SoundEqListener::stop();
    isOpen = false;
}

bool SoundEqCompare::isChanged() const
{
    const strInstrument& instrument = instrumentAt(index);
    return !(instrument.getSoundEq() == before) || instrument.volume != volumeBefore;
}

void SoundEqCompare::showAfter()
{
    if (isBefore)
    {
        isBefore = false;
        engine.setEqAudition(false);
    }
}

void SoundEqCompare::toggle()
{
    if (!isOpen)
    {
        return;
    }
    if (isBefore)
    {
        showAfter();
        return;
    }
    measure();
    isBefore = true;
    engine.setEqAudition(true, index, before, gain);
}

void SoundEqCompare::revert()
{
    if (!isOpen)
    {
        return;
    }
    showAfter();
    instrumentAt(index).setSoundEq(before);
    instrumentAt(index).volume = volumeBefore;
    refreshVoices(SOUND_EQ_MASK | VOLUME_MASK);
    newFileManager.setInstrumentStructChanged(index);
}

void SoundEqCompare::update()
{
    if (!isOpen || instrumentAt(index).getSoundEq() == before)
    {
        return;
    }
    if (SoundEqListener::isDone())
    {
        hasSamples = true;
        // What was heard longer ago counts less.
        sumBefore = 0.9f * sumBefore + loudness(before);
        sumAfter = 0.9f * sumAfter + loudness(measured);
        SoundEqListener::stop();
        const float gainBefore = gain;
        measure();
        if (isBefore && fabsf(gain - gainBefore) > 0.02f * gainBefore)
        {
            engine.setEqAudition(true, index, before, gain);
        }
    }
    listen();
}

void SoundEqCompare::listen()
{
    if (sinceListening < kListenEveryMs)
    {
        return;
    }
    sinceListening = 0;
    // Another track each time, if more of them play it
    for (int i = 0; i < audioEngine::kVoices; i++)
    {
        voice = (voice + 1) % audioEngine::kVoices;
        const SoundEq* eq = instrumentPlayer[voice].getEqOf(index);
        if (eq != nullptr)
        {
            SoundEqListener::start(eq);
            return;
        }
    }
}

void SoundEqCompare::measure()
{
    const SoundEqParams after = instrumentAt(index).getSoundEq();
    if (!(after == measured))
    {
        measured = after;
        // The last moment that was heard, until there is a new one
        sumBefore = hasSamples ? loudness(before) : 0.0f;
        sumAfter = hasSamples ? loudness(after) : 0.0f;
    }
    if (sumBefore > 1.0f && sumAfter > 1.0f)
    {
        gain = clamp<float>(sqrtf(sumAfter / sumBefore), 0.25f, 4.0f);
    }
}

// Weighted as the ear does it, after ITU-R BS.1770
double SoundEqCompare::loudness(const SoundEqParams& params) const
{
    constexpr int kQuarter = 16384; // room for a boost
    SoundEq eq;
    eq.set(params, true);
    const int16_t* samples = SoundEqListener::getSamples();
    int16_t block[AUDIO_BLOCK_SAMPLES];
    float s1 = 0, s2 = 0, h1 = 0, h2 = 0, sum = 0;
    for (int at = 0; at < SoundEqListener::kSamples; at += AUDIO_BLOCK_SAMPLES)
    {
        eq.process(block, samples + at, kQuarter, kQuarter);
        for (const int16_t sample : block)
        {
            const float x = sample + 1.69065929f * s1 - 0.73248077f * s2;
            const float shelf = 1.53512486f * x - 2.69169619f * s1 + 1.19839281f * s2;
            s2 = s1;
            s1 = x;
            const float y = shelf + 1.99004745f * h1 - 0.99007225f * h2;
            const float heard = y - 2.0f * h1 + h2;
            h2 = h1;
            h1 = y;
            sum += heard * heard;
        }
    }
    return sum / SoundEqListener::kSamples;
}
