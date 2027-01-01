#include "PadScanner.h"

void PadScanner::restart()
{
    for (uint8_t& rows : pressed)
    {
        rows = 0;
    }
    pressedColumns = 0;
    column = -1;
    areOthersNext = true;
    isWatching = false;
}

PadScanner::Result PadScanner::update(uint32_t nowUs)
{
    return pressedColumns == 0 ? watch(nowUs) : follow(nowUs);
}

PadScanner::Result PadScanner::watch(uint32_t nowUs)
{
    if (!isWatching)
    {
        senseUs = nowUs;
        if (port.hasInterrupt())
        {
            isWatching = true;
            watchUs = nowUs;
        }
        else if (nowUs - pollUs < kPollUs)
        {
            return kIdle;
        }
    }
    pollUs = nowUs;

    const int rows = port.readRows(kAllColumns);
    if (rows < 0)
    {
        return kFailed;
    }
    if (rows == 0)
    {
        senseUs = nowUs;
        if (isWatching && nowUs - watchUs >= kWatchUs)
        {
            isWatching = false;
            port.clearInterrupt();
        }
        return kBusy;
    }

    const int found = find(kAllColumns, nowUs);
    if (found == 0)
    {
        isWatching = true;
        watchUs = nowUs;
        return nowUs - senseUs < kSenselessUs ? kBusy : kFailed;
    }
    return found < 0 ? kFailed : kBusy;
}

PadScanner::Result PadScanner::follow(uint32_t nowUs)
{
    if (nowUs - stepUs < kStepUs)
    {
        return kIdle;
    }
    stepUs = nowUs;

    const bool areOthers = areOthersNext;
    areOthersNext = !areOthersNext;
    if (areOthers)
    {
        const uint16_t others = kAllColumns & ~pressedColumns;
        const int rows = others != 0 ? port.readRows(others) : 0;
        if (rows < 0 || (rows > 0 && find(others, nowUs) < 0))
        {
            return kFailed;
        }
    }
    else
    {
        do
        {
            column = (column + 1) % kColumns;
        } while (!(pressedColumns & (1 << column)));
        const int rows = port.readRows(1 << column);
        if (rows < 0)
        {
            return kFailed;
        }
        press(rows, column, nowUs);
        for (int row = 0; row < kRows; row++)
        {
            const int number = row * kColumns + column;
            if ((pressed[column] & (1 << row)) && nowUs - closedUs[number] >= kOpenUs)
            {
                pressed[column] &= ~(1 << row);
                port.onPad(number, false);
            }
        }
        if (pressed[column] == 0)
        {
            pressedColumns &= ~(1 << column);
        }
    }

    if (pressedColumns == 0)
    {
        // Back to waiting for any of them
        areOthersNext = true;
        isWatching = true;
        watchUs = senseUs = nowUs;
    }
    return kBusy;
}

// Presses what it finds in one of these columns. Returns how many pads, or less than 0
int PadScanner::find(uint16_t columns, uint32_t nowUs)
{
    int rows = 0;
    while (columns & (columns - 1)) // more than one is left
    {
        // The lower half of them
        uint16_t half = 0, rest = columns;
        for (int i = (__builtin_popcount(columns) + 1) / 2; i > 0; i--)
        {
            half |= rest & -rest;
            rest &= rest - 1;
        }
        rows = port.readRows(half);
        if (rows < 0)
        {
            return rows;
        }
        columns = rows != 0 ? half : rest;
    }
    if (rows == 0) // the last one is only left over so far
    {
        rows = port.readRows(columns);
    }
    if (rows > 0)
    {
        press(rows, __builtin_ctz(columns), nowUs);
        return __builtin_popcount(rows);
    }
    return rows;
}

void PadScanner::press(int rows, int inColumn, uint32_t nowUs)
{
    for (int row = 0; row < kRows; row++)
    {
        if (!(rows & (1 << row)))
        {
            continue;
        }
        const int number = row * kColumns + inColumn;
        closedUs[number] = nowUs;
        if (!(pressed[inColumn] & (1 << row)))
        {
            pressed[inColumn] |= 1 << row;
            pressedColumns |= 1 << inColumn;
            port.onPad(number, true);
        }
    }
}
