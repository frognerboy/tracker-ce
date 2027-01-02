#ifndef SOUNDEQPARAMS_H_
#define SOUNDEQPARAMS_H_

#include <stdint.h>

// The equaliser of an instrument. All 0 is flat, which is what older files have.
struct SoundEqParams
{
    static constexpr int kGainMax = 24;       // half dB
    static constexpr int kStepsPerOctave = 10; // of frequency, from 20 Hz
    static constexpr int kLowCutMax = 60;     // 0 = off, 1 = 20 Hz to 60 = 1.2 kHz
    static constexpr int kHighCutMax = 50;    // 0 = off, 1 = 17.8 kHz to 50 = 600 Hz
    static constexpr int kMidFreqMin = -23, kMidFreqMax = 30; // 0 = 1 kHz, 200 Hz to 8 kHz

    uint8_t lowCut;
    int8_t low;
    int8_t mid;
    int8_t midFreq;
    int8_t high;
    uint8_t highCut;

    bool isFlat() const
    {
        return lowCut == 0 && low == 0 && mid == 0 && high == 0 && highCut == 0;
    }
    bool isValid() const
    {
        const auto isGain = [](int value) { return value >= -kGainMax && value <= kGainMax; };
        return lowCut <= kLowCutMax && highCut <= kHighCutMax && isGain(low) && isGain(mid) &&
               isGain(high) && midFreq >= kMidFreqMin && midFreq <= kMidFreqMax;
    }
    // Kept beside it in the file, so that other bytes are not taken for an equaliser
    uint8_t check() const
    {
        const uint8_t sum = (uint8_t)(lowCut * 3 + low * 5 + mid * 7 + midFreq * 11 + high * 13 +
                                      highCut * 17);
        return isFlat() && midFreq == 0 ? 0 : (uint8_t)(sum ^ 0xE5);
    }
    bool operator==(const SoundEqParams&) const = default;
};
static_assert(sizeof(SoundEqParams) == 6);

#endif /* SOUNDEQPARAMS_H_ */
