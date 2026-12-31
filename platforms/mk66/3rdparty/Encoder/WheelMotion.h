#ifndef __WHEEL_MOTION_H__
#define __WHEEL_MOTION_H__

#include <stdint.h>

// Turns the counts of the wheel into steps. Read often, so that a click is heard at once, while the
// speed that makes steps bigger is still the one of the last tenth of a second.
class WheelMotion
{
  public:
    static constexpr int kTableSize = 50;
    static constexpr uint32_t kWindowMs = 100;

    // counts: since the last call. table: steps for this many clicks in a window, nullptr = as many.
    int update(int counts, int countsPerClick, const uint16_t* table, uint32_t nowMs)
    {
        if (nowMs - lastMotionMs >= kWindowMs)
        {
            forgetSpeed();
        }
        const int clicks = countClicks(counts, countsPerClick);
        if (clicks == 0)
        {
            return 0;
        }
        lastMotionMs = nowMs;

        const int sign = clicks > 0 ? 1 : -1;
        if (sign != lastSign)
        {
            lastSign = sign;
            forgetSpeed();
        }
        history[next] = { nowMs, clicks * sign };
        next = (next + 1) % kEntries;

        int recent = 0;
        for (const Entry& entry : history)
        {
            if (nowMs - entry.time < kWindowMs)
            {
                recent += entry.clicks;
            }
        }
        recent = recent < 1 ? 1 : recent > kTableSize - 1 ? kTableSize - 1 : recent;
        speed = table != nullptr ? table[recent] : recent;

        // This call's part of the steps of the window, the fraction is kept for the next one
        rest += clicks * sign * speed * 256 / recent;
        int steps = rest / 256;
        if (steps == 10)
        {
            steps = 9; // the editors take 10 for the octave key of the Mini
        }
        rest -= steps * 256;
        return steps * sign;
    }

    // Steps in a window at the speed of the last motion
    int getSpeed() const { return speed; }

    void clear() { *this = WheelMotion(); }

  private:
    void forgetSpeed()
    {
        rest = 0;
        for (Entry& entry : history)
        {
            entry.clicks = 0;
        }
    }

    int countClicks(int counts, int countsPerClick)
    {
        if (counts == 0)
        {
            return 0;
        }
        const int sign = counts > 0 ? 1 : -1;
        if (direction == 0)
        {
            direction = sign;
        }
        if (sign == direction)
        {
            position += counts;
            back = 0;
        }
        else
        {
            // One count back can be the contacts trembling. Two are a turn the other way, and that
            // starts from where the wheel turned round.
            position += counts;
            back += counts;
            if (back > -2 && back < 2)
            {
                return 0;
            }
            position = back;
            direction = sign;
            back = 0;
        }
        const int clicks = position / countsPerClick;
        position -= clicks * countsPerClick;
        return clicks;
    }

    struct Entry
    {
        uint32_t time = 0;
        int clicks = 0;
    };
    static constexpr int kEntries = 8;
    Entry history[kEntries];
    int next = 0;
    int direction = 0, position = 0, back = 0;
    int lastSign = 0;
    int speed = 0;
    int rest = 0; // of a step, in 256ths
    uint32_t lastMotionMs = 0;
};

#endif
