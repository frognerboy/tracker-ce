#ifndef __KEYS_H__
#define __KEYS_H__

#include "PadScanner.h"
#include <stdint.h>

//-------- CONFIG --------------------------
constexpr uint8_t BUTTON_MAX = 48;

typedef uint8_t tca8418_reg_t;

static constexpr tca8418_reg_t CFG = 0x01;
static constexpr tca8418_reg_t INT_STAT = 0x02;
static constexpr tca8418_reg_t KEY_LCK_EC = 0x03;
static constexpr tca8418_reg_t KEY_EVENT_A = 0x04;
static constexpr tca8418_reg_t GPIO_INT_STAT1 = 0x11;
static constexpr tca8418_reg_t GPIO_DAT_STAT1 = 0x14;
static constexpr tca8418_reg_t GPIO_DAT_OUT1 = 0x17;
static constexpr tca8418_reg_t GPIO_INT_EN1 = 0x1A;
static constexpr tca8418_reg_t GPIO_DIR1 = 0x23;
static constexpr tca8418_reg_t GPIO_INT_LVL1 = 0x26;
static constexpr tca8418_reg_t DEBOUNCE_DIS1 = 0x29;
static constexpr tca8418_reg_t KP_GPIO1 = 0x1D;
static constexpr tca8418_reg_t KP_GPIO2 = 0x1E;
static constexpr tca8418_reg_t KP_GPIO3 = 0x1F;

class I2cBusController;

class Keys : private PadScanner::Port
{
  public:
    enum CfgRegisterFieldMasks
    {
        KE_IEN = 0x01,
        GPI_IEN = 0x02,
        K_LCK_IEN = 0x04,
        OVR_FLOW_IEN = 0x08,
        INT_CFG = 0x10,
        OVR_FLOW_M = 0x20,
        GPI_E_CFG = 0x40,
        AI = 0x80
    };

    void begin(uint8_t rows,
               uint16_t cols,
               uint8_t config,
               I2cBusController* i2cController,
               uint8_t* table,
               void (*resetFunc)(void));
    void setupKeys(uint8_t rows, uint16_t cols, uint8_t config, bool ignoreErrors);

    void enableInterrupt(uint8_t pin, void (*selfCheckFunction)(void));
    void disableInterrupt();

    static uint8_t getRowMask(int rowIdx);
    static uint16_t getColumnMask(int columnIdx);

    void setHoldTime(uint16_t time_ms) { holdTime = time_ms; };

    // Instead of the scan of the chip, which misses quick taps: see PadScanner. From the next update on
    // isOnTrial: this way has to prove itself. If none of the buttons has been found within a while, the
    // usual one comes back, as somebody may be pressing them in vain. The next button begins another try.
    void setFast(bool isWanted, bool isOnTrial = false);
    bool isFastProven() const { return isProven; }

    uint8_t update();

    void setOnPush(void (*funct)(uint8_t));
    void setOnRelease(void (*funct)(uint8_t));
    void setOnHold(void (*funct)(uint8_t));

    uint8_t isButtonPressed(uint8_t n);
    inline uint8_t isButtonHold(uint8_t n) { return buttonPush[n] && holdFactor[n] > 0; }

    volatile uint8_t keyInt = 0;

  private:
    I2cBusController* i2cBusController;

    static constexpr int kI2cTimeout = 100;
    static constexpr int kMaxRowsCount = 8;
    static constexpr int kMaxColumnsCount = 10;
    static constexpr uint8_t holdTimeStepsCount = 6;
    static const uint16_t
      holdTimeStepDiff[holdTimeStepsCount]; // progressing key hold values differences

    void (*onPush)(uint8_t);
    void (*onRelease)(uint8_t);
    void (*onHold)(uint8_t);
    void (*resetTransmissionFunc)(void) = nullptr;

    uint8_t currentConfig = 0;
    uint8_t buttonPush[BUTTON_MAX] = { 0 };
    uint32_t holdTimeMs[BUTTON_MAX];
    uint8_t holdFactor[BUTTON_MAX] = { 0 };

    // The fast way
    int readRows(uint16_t columns) override;
    bool hasInterrupt() override;
    void clearInterrupt() override;
    void onPad(uint8_t number, bool isPressed) override;
    void changeWay();
    bool setupFast();
    uint8_t updateFast();
    void releaseAll();
    bool writeBytes(uint8_t reg, const uint8_t* data, int count);
    PadScanner scanner { *this };
    bool isFastWanted = false, isFast = false;
    uint8_t failures = 0;
    static constexpr uint32_t kTrialMs = 10000;
    static constexpr uint8_t kTrials = 3;
    uint8_t trialsLeft = 0; // 0: it is not on trial
    bool isWaitingForTrial = false, isProven = false;
    uint32_t trialMs = 0;
    uint16_t lowColumns = 0;

    void press(uint8_t button);
    void letGo(uint8_t button);
    static constexpr uint32_t kRetryMs = 5;
    uint32_t lastReadMs = 0;
    void readEvents();
    uint8_t getKeyEvent();

    void writeByte(uint8_t reg, uint8_t data, bool ignoreError = false);
    bool readByte(uint8_t reg, uint8_t* data, bool ignoreError = false);

    void refreshConfig();

    uint8_t intPin;
    uint8_t* convertTable;
    uint8_t rows;
    uint16_t cols;
    uint8_t config;

    uint16_t holdTime = 333;
};

#endif
