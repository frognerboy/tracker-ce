#include "mtEffectWavetableSmoother.h"

#include <algorithm>
#include <cmath>

mtEffectWavetableSmoother sampleEditorWavetableSmoother;

void mtEffectWavetableSmoother::setParameter(float& value, int idx)
{
    switch (idx)
    {
        case 0: effectWavetableSmootherParams.windowsNumber = (int)value; break;
        case 1: effectWavetableSmootherParams.windowSize = (int)value; break;
        default: assert(false); break;
    }
}

bool mtEffectWavetableSmoother::startProcess()
{
    if (effectWavetableSmootherParams.windowsNumber == 0 ||
        effectWavetableSmootherParams.windowSize == 0)
    {
        return false;
    }
    for (int channel = 0; channel < kChannels; channel++)
    {
        const uint32_t sourceWindows =
          confirmed[channel].selection.length / effectWavetableSmootherParams.windowSize;
        if (sourceWindows == 0)
        {
            return false;
        }
        channelParams[channel].sourceWindowMax =
          std::min<uint32_t>(sourceWindows, effectWavetableSmootherParams.windowsNumber) - 1;
        channelParams[channel].dstAddr = processed[channel].selection.addr;
        channelParams[channel].srcAddr = confirmed[channel].selection.addr;
        channelParams[channel].processedSamples = 0;
    }

    length = effectWavetableSmootherParams.windowsNumber * effectWavetableSmootherParams.windowSize;

    state = true;
    return true;
}
int32_t mtEffectWavetableSmoother::processBlock()
{
    if (!state)
        return -1;

    const uint32_t windowSize = effectWavetableSmootherParams.windowSize;
    const uint32_t outputWindows = effectWavetableSmootherParams.windowsNumber;
    const uint32_t start = channelParams[0].processedSamples;
    const uint32_t blockLength = std::min<uint32_t>(length - start, 8192);

    for (int channel = 0; channel < kChannels; channel++)
    {
        auto& params = channelParams[channel];
        const int16_t* src = params.srcAddr;
        int16_t* dst = params.dstAddr;
        uint32_t window = UINT32_MAX;
        uint32_t first = 0, second = 0;
        float blend = 0.0f;

        for (uint32_t i = start; i < start + blockLength; i++)
        {
            if (i / windowSize != window)
            {
                // The source waves spread evenly over the output, the last one at its end
                window = i / windowSize;
                const float position =
                  outputWindows > 1
                    ? (float)window * params.sourceWindowMax / (outputWindows - 1)
                    : 0.0f;
                first = std::min<uint32_t>(position, params.sourceWindowMax);
                second = std::min<uint32_t>(first + 1, params.sourceWindowMax);
                blend = position - first;
            }
            const uint32_t offset = i - window * windowSize;
            const float a = src[first * windowSize + offset];
            const float b = src[second * windowSize + offset];
            dst[i] = (int16_t)lroundf(a + (b - a) * blend);
        }
        params.processedSamples = start + blockLength;
    }

    if (start + blockLength >= length)
    {
        state = false;
        for (int channel = 0; channel < kChannels; channel++)
        {
            processed[channel].selection.length = channelParams[channel].processedSamples;
            processed[channel].area.length =
              confirmed[channel].area.length +
              (processed[channel].selection.length - confirmed[channel].selection.length);
        }
    }

    return blockLength;
}
bool mtEffectWavetableSmoother::getProcessState()
{
    return state;
}
uint32_t mtEffectWavetableSmoother::getExpectedProcessLength()
{
    return effectWavetableSmootherParams.windowsNumber * effectWavetableSmootherParams.windowSize;
}
