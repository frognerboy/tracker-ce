#ifndef EFFECTOR_MTEFFECTWAVETABLESMOOTHER_H_
#define EFFECTOR_MTEFFECTWAVETABLESMOOTHER_H_
#include "mtEffect.h"

struct strEffectWavetableSmootherParams
{
    int windowSize;
    int windowsNumber;
};

class mtEffectWavetableSmoother : public mtEffect
{
  public:
    virtual void setParameter(float& value, int idx) override;
    virtual bool startProcess() override;
    virtual int32_t processBlock() override;
    virtual bool getProcessState() override;
    virtual uint32_t getExpectedProcessLength() override;

  private:
    struct ChannelParams
    {
        int16_t* dstAddr;
        int16_t* srcAddr;
        uint32_t sourceWindowMax;  // maksymalny numer okienka zrodlowego
        uint32_t processedSamples = 0;
    };

    ChannelParams channelParams[kChannels];

    strEffectWavetableSmootherParams effectWavetableSmootherParams;

    uint32_t length;

    bool state = false;
};

extern mtEffectWavetableSmoother sampleEditorWavetableSmoother;

#endif /* EFFECTOR_MTEFFECTWAVETABLESMOOTHER_H_ */
