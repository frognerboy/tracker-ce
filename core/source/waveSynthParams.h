#ifndef WAVESYNTHPARAMS_H_
#define WAVESYNTHPARAMS_H_

#include <stdint.h>

// What a wavetable instrument has beyond position, window and Osc 2: a second wave, an envelope of
// eight stages, an LFO of its own. It lies in the upper half of the slice table, which a wavetable
// does not use, so the size of the instrument file stays the same. Bytes only.
struct WaveSynthParams
{
    static constexpr int kStages = 8;
    static constexpr uint8_t kMagic0 = 'W', kMagic1 = 1;

    enum Shape : uint8_t
    {
        kTable, // the wave at the position
        kTriangle,
        kSquare,
        kSaw,
        kShapeCount
    };
    enum LfoShape : uint8_t
    {
        kLfoSine,
        kLfoTriangle,
        kLfoPulse,
        kLfoRandom,
        kLfoShapeCount
    };

    uint8_t magic[2];
    uint8_t shape1, shape2;
    uint8_t wave2;          // position of the second oscillator
    uint8_t start1, start2; // 0 = anywhere, 1-128 = place in the wave
    uint8_t level1, level2, noise; // 0-100
    uint8_t time[kStages], level[kStages]; // 0-100
    uint8_t keyOff;         // 1-8: the last stage while the note is held
    uint8_t loop;           // 0 = off, 1-8. After keyOff it repeats the release
    int8_t amount1, amount2; // -100-100: envelope to the position of each wave
    uint8_t resonanceDip;   // 0-100: less resonance while the filter envelope opens
    uint8_t lfoRate, lfoShape;
    int8_t lfoSymmetry; // -100-100
    uint8_t lfoHumanize, lfoFade, lfoPitch;
    int8_t lfoWave;
    int8_t osc2Dip; // -100-100: where the pitch of oscillator 2 starts
    // Another instrument that is heard first, as the attack of the sound
    uint8_t transient;      // 0 = none, or the number of the instrument from 1
    uint8_t transientLevel; // 0-100
    uint8_t transientLength, transientFade; // as the times above; length 0 = to the end
    uint8_t waveFadeIn;     // time
    uint8_t transientStart; // 0-99 % of the sample
    int8_t transientTune;   // -24-24
    uint8_t reserved[2];

    bool isOn() const { return magic[0] == kMagic0 && magic[1] == kMagic1; }
    void setOff() { magic[0] = magic[1] = 0; }

    void setDefault()
    {
        *this = {};
        magic[0] = kMagic0;
        magic[1] = kMagic1;
        start1 = start2 = 1;
        level1 = 100;
        const uint8_t times[kStages] = { 30, 60, 50, 0, 0, 0, 0, 0 };
        for (int i = 0; i < kStages; i++)
        {
            time[i] = times[i];
        }
        level[0] = 100;
        level[1] = 50;
        keyOff = 2;
        lfoRate = 77; // 5 Hz
        transientLevel = 80;
        transientFade = 30;
    }

    // A file can hold anything.
    void limit()
    {
        const auto top = [](uint8_t& value, uint8_t max) { value = value > max ? max : value; };
        const auto both = [](int8_t& value)
        { value = value > 100 ? 100 : value < -100 ? -100 : value; };
        top(shape1, kShapeCount - 1);
        top(shape2, kShapeCount - 1);
        top(start1, 128);
        top(start2, 128);
        top(level1, 100);
        top(level2, 100);
        top(noise, 100);
        for (int i = 0; i < kStages; i++)
        {
            top(time[i], 100);
            top(level[i], 100);
        }
        top(keyOff, kStages);
        keyOff = keyOff == 0 ? 1 : keyOff;
        top(loop, kStages);
        both(amount1);
        both(amount2);
        top(resonanceDip, 100);
        top(lfoRate, 100);
        top(lfoShape, kLfoShapeCount - 1);
        both(lfoSymmetry);
        top(lfoHumanize, 100);
        top(lfoFade, 100);
        top(lfoPitch, 100);
        both(lfoWave);
        both(osc2Dip);
        top(transientLevel, 100);
        top(transientLength, 100);
        top(transientFade, 100);
        top(waveFadeIn, 100);
        top(transientStart, 99);
        transientTune = transientTune > 24 ? 24 : transientTune < -24 ? -24 : transientTune;
    }
};
static_assert(sizeof(WaveSynthParams) == 48);

#endif /* WAVESYNTHPARAMS_H_ */
