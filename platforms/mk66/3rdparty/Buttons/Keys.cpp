#include "Keys.h"
#include "core_pins.h"
#include "cserial.h"
#include "i2cBusController.h"
#include <string.h>

const uint16_t Keys::holdTimeStepDiff[Keys::holdTimeStepsCount] = { 0, 100, 190, 235, 255, 270 };

void Keys::begin(uint8_t rows,
                 uint16_t cols,
                 uint8_t config,
                 I2cBusController* i2cBusController,
                 uint8_t* table,
                 void (*resetFunc)(void))
{
    resetTransmissionFunc = resetFunc;
    convertTable = table;
    this->rows = rows;
    this->cols = cols;
    this->config = config;

    this->i2cBusController = i2cBusController;
    setupKeys(rows, cols, config, false);
}

void Keys::setupKeys(uint8_t rows, uint16_t cols, uint8_t config, bool ignoreErrors)
{
    writeByte(KP_GPIO1, rows, ignoreErrors);
    writeByte(KP_GPIO2, (0xff & cols), ignoreErrors);
    writeByte(KP_GPIO3, (0x03 & (cols >> 8)), ignoreErrors);

    currentConfig = config | AI;
    writeByte(CFG, currentConfig, ignoreErrors);
    writeByte(INT_STAT, 0x0F, ignoreErrors); // clear interrupt
}

uint8_t Keys::getRowMask(int rowIdx)
{
    return 1 << rowIdx;
}

uint16_t Keys::getColumnMask(int columnIdx)
{
    return 1 << columnIdx;
}

void Keys::writeByte(uint8_t reg, uint8_t data, bool ignoreError)
{
    if (!i2cBusController->startTransmission(0x34))
        return;
    i2cBusController->sendByte(reg);
    i2cBusController->sendByte(data);
    I2cBusController::OperationResult status = i2cBusController->finishTransmission();

    if (!ignoreError && status == I2cBusController::OperationResult::kError)
    {
        refreshConfig();
    }
}

bool Keys::readByte(uint8_t reg, uint8_t* data, bool ignoreError)
{
    if (!i2cBusController->startTransmission(0x34))
        return false;
    i2cBusController->sendByte(reg);
    I2cBusController::OperationResult status = i2cBusController->finishTransmission();

    if (!ignoreError && status == I2cBusController::OperationResult::kError)
    {
        refreshConfig();
    }

    status = i2cBusController->request(0x34, 0x01);
    if (!ignoreError && status == I2cBusController::OperationResult::kError)
    {
        refreshConfig();
    }

    *data = i2cBusController->read();

    return true;
}

void Keys::enableInterrupt(uint8_t pin, void (*selfCheckFunction)(void))
{
    intPin = pin;
    pinMode(pin, INPUT_PULLUP);
    attachInterrupt(pin, selfCheckFunction, FALLING);
}

void Keys::disableInterrupt()
{
    detachInterrupt(intPin);
}

uint8_t Keys::getKeyEvent()
{
    uint8_t event = 0;
    if (!readByte(KEY_EVENT_A, &event))
        return 0;
    return (event);
}

void Keys::press(uint8_t button)
{
    holdTimeMs[button] = millis();
    holdFactor[button] = 0;
    onPush(button);
    buttonPush[button] = 1;
}

void Keys::letGo(uint8_t button)
{
    onRelease(button);
    buttonPush[button] = 0;
}

void Keys::releaseAll()
{
    for (int button = 0; button < BUTTON_MAX; button++)
    {
        if (buttonPush[button])
        {
            letGo(button);
        }
    }
}

bool Keys::writeBytes(uint8_t reg, const uint8_t* data, int count)
{
    if (!i2cBusController->startTransmission(0x34))
        return false;
    i2cBusController->sendByte(reg);
    for (int i = 0; i < count; i++)
    {
        i2cBusController->sendByte(data[i]);
    }
    return i2cBusController->finishTransmission() == I2cBusController::OperationResult::kOK;
}

// The columns are outputs that are low, or inputs. None is ever high, so two pads in a row cannot make
// a short circuit.
bool Keys::setupFast()
{
    constexpr uint8_t kConfig = AI | GPI_IEN;
    constexpr uint8_t kNone[3] = { 0, 0, 0 }, kRowsOnly[3] = { 0xff, 0, 0 };
    const uint8_t directions[3] = { 0, (uint8_t)(cols & 0xff), (uint8_t)(cols >> 8) };
    lowColumns = cols;
    currentConfig = kConfig;
    scanner.setColumns(cols);
    scanner.restart();
    bool isRight = writeBytes(CFG, &kConfig, 1);
    isRight = isRight && writeBytes(GPIO_DAT_OUT1, kNone, 3);
    isRight = isRight && writeBytes(KP_GPIO1, kNone, 3);
    isRight = isRight && writeBytes(GPIO_INT_LVL1, kNone, 3);
    isRight = isRight && writeBytes(DEBOUNCE_DIS1, kRowsOnly, 3);
    isRight = isRight && writeBytes(GPIO_DIR1, directions, 3);
    isRight = isRight && writeBytes(GPIO_INT_EN1, kRowsOnly, 3);
    clearInterrupt();
    return isRight;
}

void Keys::setFast(bool isWanted, bool isOnTrial)
{
    isFastWanted = isWanted;
    isWaitingForTrial = false;
    trialsLeft = isWanted && isOnTrial ? kTrials : 0;
}

void Keys::changeWay()
{
    releaseAll();
    isFast = isFastWanted;
    failures = 0;
    trialMs = millis();
    if (isFast)
    {
        if (!setupFast())
        {
            failures++;
        }
        return;
    }
    constexpr uint8_t kNone[3] = { 0, 0, 0 };
    writeBytes(GPIO_INT_EN1, kNone, 3);
    writeBytes(GPIO_DIR1, kNone, 3);
    writeBytes(DEBOUNCE_DIS1, kNone, 3);
    clearInterrupt();
    setupKeys(rows, cols, config, true);
    keyInt = 1; // in case something is waiting
}

int Keys::readRows(uint16_t columns)
{
    if (columns != lowColumns)
    {
        const uint8_t directions[2] = { (uint8_t)(columns & 0xff), (uint8_t)(columns >> 8) };
        if (!writeBytes(GPIO_DIR1 + 1, directions, 2))
            return -1;
        lowColumns = columns;
    }
    if (!writeBytes(GPIO_DAT_STAT1, nullptr, 0) ||
        i2cBusController->request(0x34, 1) != I2cBusController::OperationResult::kOK)
        return -1;
    return (uint8_t)~i2cBusController->read() & rows;
}

bool Keys::hasInterrupt()
{
    return digitalRead(intPin) == LOW;
}

void Keys::clearInterrupt()
{
    // The rows have to be read before the interrupt goes.
    constexpr uint8_t kAllInterrupts = 0x1F;
    if (writeBytes(GPIO_INT_STAT1, nullptr, 0))
    {
        i2cBusController->request(0x34, 1);
        i2cBusController->read();
    }
    writeBytes(INT_STAT, &kAllInterrupts, 1);
}

void Keys::onPad(uint8_t number, bool isPressed)
{
    const uint8_t button = convertTable[number];
    failures = 0; // it works
    if (button < BUTTON_MAX)
    {
        trialsLeft = 0;
        isProven = true;
        isPressed ? press(button) : letGo(button);
    }
}

uint8_t Keys::updateFast()
{
    if (trialsLeft > 0 && millis() - trialMs >= kTrialMs)
    {
        isWaitingForTrial = --trialsLeft > 0;
        isFastWanted = false;
        changeWay();
        return 1;
    }
    const PadScanner::Result result = scanner.update(micros());
    if (result == PadScanner::kFailed)
    {
        releaseAll();
        if (++failures >= 20)
        {
            // Not on this unit: back to the scan of the chip
            isFastWanted = false;
            changeWay();
            return 1;
        }
        if (resetTransmissionFunc != nullptr)
            resetTransmissionFunc();
        setupFast();
    }
    return result != PadScanner::kIdle;
}

// Everything that waits, until there is nothing more: several buttons at once come as several events,
// and some of them may come while the first are read.
void Keys::readEvents()
{
    constexpr int kMostEvents = 20; // the chip keeps 10
    keyInt = 0;
    lastReadMs = millis();
    for (int i = 0; i < kMostEvents; i++)
    {
        const uint8_t event = getKeyEvent();
        if (event == 0)
        {
            break;
        }
        const uint8_t number = event & 0x7F;
        const uint8_t button = number >= 1 && number <= kMaxRowsCount * kMaxColumnsCount ? convertTable[number - 1] : BUTTON_MAX;
        if (button < BUTTON_MAX)
        {
            (event & 0x80) ? press(button) : letGo(button);
            if (isWaitingForTrial && memchr(buttonPush, 1, BUTTON_MAX) == nullptr)
            {
                isWaitingForTrial = false;
                isFastWanted = true; // from the next update on
            }
        }
    }
    writeByte(INT_STAT, 0x1F); // if there is more by now the chip calls again
}

uint8_t Keys::update()
{
    uint8_t result = 0;
    if (isFast != isFastWanted)
    {
        changeWay();
    }
    // keyInt = 1; // debug i2c errors
    if (isFast)
    {
        result = updateFast();
    }
    // The chip keeps the line low as long as it has something, should the edge be missed.
    else if (keyInt || (hasInterrupt() && millis() - lastReadMs >= kRetryMs))
    {
        result = 1;
        readEvents();
    }

    for (uint8_t i = 0; i < BUTTON_MAX; i++)
    {
        if (buttonPush[i] &&
            ((millis() - holdTimeMs[i]) > (holdTime - holdTimeStepDiff[holdFactor[i]])))
        {
            if (holdFactor[i] < holdTimeStepsCount - 1)
                holdFactor[i]++;

            holdTimeMs[i] = millis();
            onHold(i);
        }
    }

    return result;
}

void Keys::setOnPush(void (*funct)(uint8_t))
{
    onPush = funct;
}
void Keys::setOnRelease(void (*funct)(uint8_t))
{
    onRelease = funct;
}
void Keys::setOnHold(void (*funct)(uint8_t))
{
    onHold = funct;
}

uint8_t Keys::isButtonPressed(uint8_t n)
{
    return buttonPush[n];
}

void Keys::refreshConfig()
{
    if (resetTransmissionFunc != nullptr)
        resetTransmissionFunc();

    uint8_t cfg = 0;
    readByte(CFG, &cfg, true);
    //	cppserial_print_val(cfg);
    //	cppserial_print(" - ");
    //	cppserial_print_val(currentConfig);

    if (cfg != currentConfig)
    {
        releaseAll();

        setupKeys(rows, cols, config, true);

        //		 cppserial_print(" setup keys ");
    }
    //
    //	cppserial_println("");
}
