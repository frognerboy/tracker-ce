#ifndef SOURCE_BUTTONSIMPL_H_
#define SOURCE_BUTTONSIMPL_H_
#include "ButtonsBaseImpl.h"

class ButtonsImpl : public ButtonsBaseImpl
{
  public:
#ifndef TRACKER_MINI
    void setFast(bool isWanted, bool isOnTrial) override { buttonsDriver.setFast(isWanted, isOnTrial); }
    bool isFastProven() override { return buttonsDriver.isFastProven(); }
#endif
    void init(int interruptPin, I2cBusController* i2cController, void (*resti2c)(void));

  private:
    static void handleInterrupt();
    static ButtonsImpl* instance;
    static const uint8_t convertToControlButtons[80];
};

#endif /* SOURCE_BUTTONSIMPL_H_ */
