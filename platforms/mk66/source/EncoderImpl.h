#ifndef SOURCE_ENCODERIMPL_H_
#define SOURCE_ENCODERIMPL_H_
#include "Encoder.h"
#include "Platform.h"

class EncoderImpl : Encoder
{
  public:
    virtual void setAcceleration(int acceleration) override;
    virtual void setResolution(int resolution) override;
    virtual int getSpeed() const override;

    void init();
    void update();

  private:
    uint32_t encTimer = 0;
    cEncoder encoderDriver;
};

#endif /* SOURCE_ENCODERIMPL_H_ */
