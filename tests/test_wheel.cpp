// The wheel of the original Tracker: every click counts once and at once, and turning it faster
// makes the same steps as when it was read ten times a second.
#include "../platforms/mk66/3rdparty/Encoder/WheelMotion.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

static const uint16_t kTable[50] = { 0, 1, 2, 6, 12, 20, 30, 45, 60, 80, 100, 100, 100, 100, 100, 100, 100,
    100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100,
    100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100 };

int main()
{
    printf("One click at a time\n");
    {
        WheelMotion wheel;
        uint32_t now = 1000;
        int sum = 0, calls = 0;
        bool isAtOnce = true;
        for (int i = 0; i < 100; i++)
        {
            for (int c = 0; c < 4; c++)
            {
                const int steps = wheel.update(1, 4, kTable, now += 15);
                sum += steps, calls += steps != 0;
                isAtOnce = isAtOnce && (steps == 1) == (c == 3);
            }
            now += 200;
        }
        CHECK(sum == 100 && calls == 100 && isAtOnce);
        for (int i = 0; i < 100; i++, now += 200)
            sum += wheel.update(-4, 4, kTable, now);
        CHECK(sum == 0);
    }

    printf("Trembling contacts\n");
    {
        WheelMotion wheel;
        uint32_t now = 1000;
        int sum = 0;
        for (int i = 0; i < 1000; i++) // at rest
            sum += wheel.update(i % 2 ? 1 : -1, 4, kTable, now += 15);
        CHECK(sum == 0);
        for (int i = 0; i < 100; i++) // one count back in the middle of each click
        {
            sum += wheel.update(2, 4, kTable, now += 15);
            sum += wheel.update(-1, 4, kTable, now += 15);
            sum += wheel.update(3, 4, kTable, now += 15);
            now += 200;
        }
        printf("  100 clicks gave %d\n", sum);
        CHECK(sum == 100);
    }

    printf("Turning round\n");
    {
        WheelMotion wheel;
        uint32_t now = 1000;
        CHECK(wheel.update(4, 4, kTable, now += 15) == 1);
        CHECK(wheel.update(-4, 4, kTable, now += 15) == -1);
        CHECK(wheel.update(4, 4, kTable, now += 15) == 1);
        wheel.update(3, 4, kTable, now += 15); // nearly a click, then back
        CHECK(wheel.update(-4, 4, kTable, now += 15) == -1);
    }

    printf("Steps in a second at a steady speed, before and now\n");
    for (int perSecond : { 10, 20, 30, 40, 50, 60, 80, 100, 150, 200 })
    {
        WheelMotion wheel;
        int steps = 0, sent = 0;
        double position = 0;
        bool isTen = false;
        for (uint32_t now = 1000; now < 3000; now += 15)
        {
            position += perSecond * 4 * 0.015;
            const int counts = (int)position - sent;
            sent += counts;
            const int s = wheel.update(counts, 4, kTable, now);
            isTen = isTen || abs(s) == 10;
            if (now >= 2000)
                steps += s;
        }
        const int before = kTable[perSecond / 10 > 49 ? 49 : perSecond / 10] * 10;
        printf("  %d clicks: %d, %d\n", perSecond, before, steps);
        CHECK(steps > before * 0.7 && steps < before * 1.4 && !isTen);
    }

    printf("After the screen was busy for a while\n");
    {
        WheelMotion wheel;
        CHECK(wheel.update(5 * 4, 4, kTable, 5000) == 20);
        CHECK(wheel.update(4, 4, kTable, 9000) == 1);
        CHECK(wheel.update(400 * 4, 4, kTable, 0xFFFFFFF0u) > 0);
        CHECK(wheel.update(4, 4, kTable, 5) >= 1); // the clock starts again at 0
        CHECK(wheel.update(4, 4, kTable, 5000) == 1);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
