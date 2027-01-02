#ifndef PADSCANNER_H_
#define PADSCANNER_H_

#include <stdint.h>

// Finds out which pads are pressed, by itself. The keypad chip can do that, too, but it looks only
// every 25 ms and wants to see a pad twice, so a quick tap can be over before it has counted.
//
// While nothing is pressed all columns are low, and any pad that closes pulls its row low at once. Then
// a few more readings with fewer columns tell which one it is. A pad is pressed as soon as it has been
// found, and released when it has been open for a while: while a contact bounces, or is only just
// touched, it stays pressed.
class PadScanner
{
  public:
    static constexpr int kRows = 8, kColumns = 10;
    static constexpr uint16_t kAllColumns = (1 << kColumns) - 1;
    static constexpr uint32_t kOpenUs = 40000; // until a pad counts as released

    class Port
    {
      public:
        // With these columns low and the others open: the rows that are low, or less than 0 if the
        // chip does not answer
        virtual int readRows(uint16_t columns) = 0;
        virtual bool hasInterrupt() = 0;
        virtual void clearInterrupt() = 0;
        virtual void onPad(uint8_t number, bool isPressed) = 0; // row * kColumns + column
    };
    enum Result
    {
        kIdle,
        kBusy,  // has talked to the chip
        kFailed // it does not answer, or does not make sense
    };

    explicit PadScanner(Port& newPort)
      : port(newPort)
    {
    }
    void setColumns(uint16_t newColumns) { columns = newColumns; } // the others are left alone
    void restart(); // and forgets what was pressed
    Result update(uint32_t nowUs);

  private:
    static constexpr uint32_t kPollUs = 20000;    // without an interrupt
    static constexpr uint32_t kWatchUs = 5000;    // how long a contact may take to close for good
    static constexpr uint32_t kStepUs = 3000;     // between two readings while a pad is pressed
    static constexpr uint32_t kSenselessUs = 300000; // a row is low and no column is to blame

    Result watch(uint32_t nowUs);
    Result follow(uint32_t nowUs);
    int find(uint16_t among, uint32_t nowUs);
    void press(int rows, int column, uint32_t nowUs);

    Port& port;
    uint16_t columns = kAllColumns;
    uint8_t pressed[kColumns] = {}; // rows
    uint16_t pressedColumns = 0;
    uint32_t closedUs[kRows * kColumns];
    uint32_t pollUs = 0, watchUs = 0, stepUs = 0, senseUs = 0;
    int8_t column = -1;      // the last one with a pressed pad that was looked at
    bool areOthersNext = true; // all without one, every other time, so a new pad is not kept waiting
    bool isWatching = false;
};

#endif
