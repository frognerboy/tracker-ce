#include "mtFiveBandsGraphicEqualizer.h"
#include "Platform.h"
#include "headphoneCurve.h"
#include "mtAudioEngine.h"

void mtFiveBandsGraphicEqualizer::setCodec(Sgtl5000* codec)
{
    mtFiveBandsGraphicEqualizer::codec = codec;
}

void mtFiveBandsGraphicEqualizer::enable(float* bandAdjustments)
{
    if (headphoneCurve != 0)
    {
        constrainParams(bandAdjustments);
        loadHeadphoneCurve(0);
        return;
    }
    codec->setEqualizerType(Sgtl5000::EqualizerType::kGraphicEqualizer);
    change(bandAdjustments);
}

void mtFiveBandsGraphicEqualizer::setHeadphoneCurve(uint8_t percent, float* bandAdjustments)
{
    const uint8_t percentBefore = headphoneCurve;
    headphoneCurve = percent > 100 ? 100 : percent;
    if (codec == nullptr || headphoneCurve == percentBefore)
    {
        return; // or it is done when the codec is there
    }
    if (headphoneCurve != 0)
    {
        loadHeadphoneCurve(percentBefore);
    }
    else
    {
        enable(bandAdjustments);
    }
}

void mtFiveBandsGraphicEqualizer::loadHeadphoneCurve(uint8_t percentBefore)
{
    // The first filter takes the level down, so it is the first when more is wanted, and else the last.
    const bool isMore = headphoneCurve >= percentBefore;
    for (int i = 0; i < HeadphoneCurve::kFilters; i++)
    {
        const int filter = isMore ? i : HeadphoneCurve::kFilters - 1 - i;
        int coefs[HeadphoneCurve::kCoefs];
        HeadphoneCurve::makeFilter(coefs, filter, headphoneCurve);
        codec->configureParametricFilter(filter, coefs);
    }
    codec->setEqualizerType(Sgtl5000::EqualizerType::kParametricEqualizer);
}

void mtFiveBandsGraphicEqualizer::change(float* bandAdjustments)
{
    constrainParams(bandAdjustments);
    if (headphoneCurve != 0)
    {
        return; // this would switch over to them
    }
    codec->configureFiveBandEqualizer(bandAdjustments);
}

void mtFiveBandsGraphicEqualizer::disable()
{
    codec->setEqualizerType(Sgtl5000::EqualizerType::kFlatFrequency);
}

void mtFiveBandsGraphicEqualizer::constrainParams(float* bandAdjustments)
{
    for (uint8_t i = 0; i < BANDS_NUMBER; i++)
    {
        if (bandAdjustments[i] > BAND_ADJUSTMENT_MAX)
            bandAdjustments[i] = BAND_ADJUSTMENT_MAX;
        else if (bandAdjustments[i] < BAND_ADJUSTMENT_MIN)
            bandAdjustments[i] = BAND_ADJUSTMENT_MIN;
    }
}
