// The pads read the fast way, with a keypad chip, contacts that bounce, and fingers, all made up here.
#include "PadScanner.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

struct Event
{
    uint32_t us;
    int pad;
    bool isPressed;
};

// 0.4 MHz on the wires: 95 us to set the columns and 105 us to read the rows
class Chip : public PadScanner::Port
{
  public:
    std::function<bool(int pad, uint32_t us)> isClosed = [](int, uint32_t) { return false; };
    uint32_t now = 0xFFF00000; // goes round during the test
    uint32_t start = now;
    bool isLatched = false, isDead = false, isSenseless = false;
    uint16_t low = PadScanner::kAllColumns;
    uint32_t usUsed = 0;
    std::vector<Event> events;

    int getRows()
    {
        int rows = 0;
        for (int pad = 0; pad < 80; pad++)
            if ((low & (1 << pad % 10)) && isClosed(pad, now - start))
                rows |= 1 << pad / 10;
        return rows;
    }
    void pass(uint32_t us)
    {
        for (uint32_t i = 0; i < us; i += 50)
        {
            now += std::min<uint32_t>(50, us - i);
            isLatched = isLatched || getRows() != 0;
        }
    }
    int readRows(uint16_t columns) override
    {
        const uint32_t before = now;
        if (columns != low)
        {
            low = columns;
            pass(95);
        }
        pass(105);
        usUsed += now - before;
        if (isDead)
            return -1;
        if (isSenseless)
            return columns == PadScanner::kAllColumns ? 1 : 0;
        return getRows();
    }
    bool hasInterrupt() override { return isLatched; }
    void clearInterrupt() override { pass(200), isLatched = getRows() != 0; }
    void onPad(uint8_t pad, bool isPressed) override { events.push_back({ now - start, pad, isPressed }); }
};

// The main loop: every 1 ms, and now and then it is busy with the lights for 4 ms
static PadScanner::Result run(Chip& chip, PadScanner& scanner, uint32_t us)
{
    PadScanner::Result result = PadScanner::kIdle;
    const uint32_t start = chip.now;
    for (int i = 0; chip.now - start < us; i++)
    {
        result = scanner.update(chip.now);
        if (result == PadScanner::kFailed)
            return result;
        chip.pass(i % 30 == 29 ? 4000 : 1000);
    }
    return result;
}
static int getRandom(int from, int to) { return from + rand() % (to - from + 1); }

// What the chip does by itself: two looks, 25 ms apart
static bool isSeenByChip(uint32_t from, uint32_t length, uint32_t phase)
{
    const uint32_t first = (from + 24999 - phase) / 25000 * 25000 + phase;
    return first + 15000 <= from + length;
}

int main()
{
    printf("Taps of every length on every pad, with contacts that bounce for up to 4 ms\n");
    for (int ms : { 8, 10, 15, 20, 30, 60, 200 })
    {
        int seen = 0, doubles = 0, others = 0, byChip = 0, count = 0;
        uint32_t latest = 0;
        for (int k = 0; k < 400; k++)
        {
            Chip chip;
            PadScanner scanner(chip);
            scanner.restart();
            const int pad = k % 80;
            const uint32_t from = getRandom(30000, 90000), length = ms * 1000;
            // Open and closed in turn for a while at both ends
            std::vector<uint32_t> edges;
            for (uint32_t end : { from, from + length })
                for (uint32_t at = end, limit = end + std::min(4000u, length / 4); at < limit; at += getRandom(100, 900))
                    edges.push_back(at);
            chip.isClosed = [&](int p, uint32_t us) {
                if (p != pad || us < from)
                    return false;
                bool isIn = us < from + length;
                for (uint32_t at : edges)
                    if (us >= at && us < at + 120)
                        isIn = !isIn;
                return isIn;
            };
            run(chip, scanner, from + length + 120000);
            int presses = 0;
            for (const Event& e : chip.events)
            {
                others += e.pad != pad;
                if (e.isPressed && presses++ == 0)
                    latest = std::max(latest, e.us - from);
            }
            count++;
            seen += presses > 0;
            doubles += presses > 1;
            others += chip.events.size() % 2;
            byChip += isSeenByChip(from, length, getRandom(0, 24999));
        }
        printf("  %3d ms: %3d%% (the chip by itself about %d%%), %d twice, %.1f ms at most\n", ms, 100 * seen / count, 100 * byChip / count, doubles, latest / 1000.0);
        CHECK(seen == count && doubles == 0 && others == 0 && latest < 12000);
    }

    printf("Only just touched: the contact comes and goes for a second\n");
    {
        int presses = 0;
        for (int k = 0; k < 50; k++)
        {
            Chip chip;
            PadScanner scanner(chip);
            std::vector<std::pair<uint32_t, uint32_t>> gaps;
            for (uint32_t at = 60000; at < 1000000; at = gaps.back().second + getRandom(8000, 60000))
                gaps.push_back({ at, at + getRandom(200, 25000) });
            chip.isClosed = [&](int p, uint32_t us) {
                if (p != 33 || us < 50000 || us > 1000000)
                    return false;
                for (const auto& gap : gaps)
                    if (us >= gap.first && us < gap.second)
                        return false;
                return true;
            };
            run(chip, scanner, 1200000);
            for (const Event& e : chip.events)
                presses += e.isPressed;
        }
        printf("  %d presses in 50\n", presses);
        CHECK(presses == 50);
    }

    printf("The same pad as fast as it goes: 12 times a second\n");
    {
        Chip chip;
        PadScanner scanner(chip);
        chip.isClosed = [](int p, uint32_t us) { return p == 7 && us > 50000 && us % 83000 < 20000; };
        run(chip, scanner, 50000 + 83000 * 24);
        int presses = 0;
        for (const Event& e : chip.events)
            presses += e.isPressed;
        printf("  %d of 24\n", presses);
        CHECK(presses == 24);
    }

    printf("Chords and runs: two to four fingers, each pad once, in order, and none that is not there\n");
    {
        bool isExact = true;
        uint32_t latest = 0;
        for (int k = 0; k < 600; k++)
        {
            Chip chip;
            PadScanner scanner(chip);
            const int fingers = getRandom(2, 4);
            std::set<int> pads;
            while ((int)pads.size() < fingers)
                pads.insert(rand() % 80);
            std::vector<std::pair<uint32_t, uint32_t>> times(80, { 0, 0 });
            for (int pad : pads)
            {
                const uint32_t from = getRandom(50000, 50000 + (k % 2 ? 5000 : 200000));
                times[pad] = { from, from + getRandom(30000, 150000) };
            }
            chip.isClosed = [&](int p, uint32_t us) { return us >= times[p].first && us < times[p].second; };
            run(chip, scanner, 600000);
            std::vector<int> presses(80), releases(80);
            for (const Event& e : chip.events)
            {
                (e.isPressed ? presses : releases)[e.pad]++;
                if (e.isPressed && times[e.pad].first != 0)
                    latest = std::max(latest, e.us - times[e.pad].first);
            }
            for (int pad = 0; pad < 80; pad++)
                isExact = isExact && presses[pad] == (int)pads.count(pad) && releases[pad] == presses[pad];
        }
        printf("  found within %.1f ms\n", latest / 1000.0);
        CHECK(isExact);
        CHECK(latest < 27000); // the fourth finger, in a column where another one is
    }

    printf("How long it keeps the main loop\n");
    {
        Chip chip;
        PadScanner scanner(chip);
        run(chip, scanner, 1000000);
        printf("  nothing pressed: %.2f%%\n", chip.usUsed / 10000.0);
        CHECK(chip.usUsed < 10000);
        chip.isClosed = [](int p, uint32_t) { return p == 12; };
        run(chip, scanner, 100000);
        chip.usUsed = 0;
        run(chip, scanner, 1000000);
        printf("  one held: %.1f%%\n", chip.usUsed / 10000.0);
        CHECK(chip.usUsed < 80000 && chip.events.size() == 1);
    }

    printf("A chip that does not answer, or makes no sense\n");
    {
        Chip dead, senseless;
        dead.isDead = senseless.isSenseless = true;
        PadScanner one(dead), two(senseless);
        CHECK(run(dead, one, 1000000) == PadScanner::kFailed);
        CHECK(run(senseless, two, 1000000) == PadScanner::kFailed && senseless.events.empty());
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
