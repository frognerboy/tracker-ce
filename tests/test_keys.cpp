// The driver of the buttons with the scan of the chip, and a TCA8418 made up here from its data sheet:
// ten events, an interrupt that cannot be cleared while there are any, and 25 ms between two looks.
#include "Keys.h"
#include "core_pins.h"
#include "i2cBusController.h"
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { const bool isFine = (x); printf("  %s  %s\n", isFine ? "ok  " : "FAIL", #x); failures += !isFine; } while (0)

static uint32_t now = 0; // us
static Keys keys;
static bool isEdgeLost = false;
struct Chip : I2cBusController
{
    bool closed[80] = {}, seen[80] = {};
    std::deque<uint8_t> events;
    bool isLow = false;
    uint32_t backAt = 0, looksAt = 0;
    int lost = 0, errors = 0; // errors: so many transfers go wrong
    std::vector<uint8_t> sent;
    uint8_t reg = 0;
    // As plain inputs and outputs, for the fast way
    uint8_t regs[64] = {};
    bool isLatched = false, isOtherPinUsed = false, areRowsBroken = false;
    uint8_t lowRows() const
    {
        uint8_t rows = 0;
        const int low = regs[GPIO_DIR1 + 1] | regs[GPIO_DIR1 + 2] << 8;
        for (int i = 0; i < 80; i++) if (closed[i] && (low >> i % 10 & 1) && !areRowsBroken) rows |= 1 << i / 10;
        return rows;
    }
    bool isScanning() const { return regs[KP_GPIO1] != 0; }

    void edge() { if (!isEdgeLost) keys.keyInt = 1; }
    void pass(uint32_t us)
    {
        for (uint32_t i = 0; i < us; i += 10)
        {
            now += 10;
            if (!isScanning()) { isLatched |= regs[GPIO_INT_EN1] && lowRows(); continue; }
            if (now >= looksAt)
            {
                looksAt = now + 25000;
                for (int i = 0; i < 80; i++)
                    if (closed[i] != seen[i])
                    {
                        seen[i] = closed[i];
                        if (events.size() == 10)
                            events.pop_front(), lost++;
                        events.push_back((closed[i] ? 0x80 : 0) | (i + 1));
                        if (!isLow && !backAt)
                            isLow = true, edge();
                    }
            }
            if (backAt && now >= backAt)
            {
                backAt = 0;
                if (!events.empty())
                    isLow = true, edge();
            }
        }
    }
    void init() override {}
    void setTimeout(uint32_t) override {}
    bool isBusIdle() override { return true; }
    bool startTransmission(uint8_t) override { sent.clear(); return true; }
    void sendByte(uint8_t b) override { sent.push_back(b); }
    OperationResult finishTransmission(bool, int*) override
    {
        pass(70);
        if (errors > 0)
            return errors--, kError;
        reg = sent[0];
        for (size_t i = 1; i < sent.size(); i++) regs[reg + i - 1] = sent[i];
        isOtherPinUsed |= regs[GPIO_DIR1 + 2] & 2; // the tenth column is not one of the buttons'
        if (!isScanning()) { if (reg == INT_STAT && sent.size() > 1) isLatched = lowRows() != 0; return kOK; }
        if (reg == INT_STAT && sent.size() > 1 && (sent[1] & 1) && isLow)
            isLow = false, backAt = now + 50;
        return kOK;
    }
    OperationResult sendTransmission(bool) override { return kOK; }
    OperationResult request(uint8_t, size_t) override
    {
        pass(70);
        return kOK;
    }
    uint8_t read() override
    {
        if (reg == GPIO_DAT_STAT1)
            return ~lowRows();
        if (reg == CFG)
            return Keys::KE_IEN | Keys::INT_CFG | Keys::AI;
        if (reg == KEY_LCK_EC)
            return events.size();
        if (reg != KEY_EVENT_A || events.empty())
            return 0;
        const uint8_t e = events.front();
        events.pop_front();
        return e;
    }
    bool isDataToReceive() override { return true; }
    void unblockBus() override {}
};
static Chip chip;
uint32_t millis() { return now / 1000; }
uint32_t micros() { return now; }
int digitalRead(int) { return (chip.isScanning() ? chip.isLow : chip.isLatched) ? LOW : HIGH; }

static int pushes[48], releases[48], strange = 0;
static uint32_t slowUs = 0; // what follows a press takes this long
static void run(uint32_t us, uint32_t loopUs = 1000)
{
    for (uint32_t end = now + us; now < end; chip.pass(loopUs))
        keys.update();
}
static bool areAll(int count)
{
    for (int i = 0; i < 8; i++)
        if (pushes[i] != count || releases[i] != count)
            return false;
    return true;
}

int main()
{
    static uint8_t table[80];
    for (int i = 0; i < 80; i++)
        table[i] = i >= 70 && i < 78 ? 77 - i : i < 5 ? 8 + i : 255; // as in the Tracker
    keys.setOnPush([](uint8_t n) { n < 48 ? (void)pushes[n]++ : (void)strange++; chip.pass(slowUs); });
    keys.setOnRelease([](uint8_t n) { n < 48 ? (void)releases[n]++ : (void)strange++; });
    keys.setOnHold([](uint8_t) {});
    keys.begin(255, 511, Keys::KE_IEN | Keys::INT_CFG, &chip, table, nullptr);
    keys.enableInterrupt(1, nullptr);

    printf("All eight at the same time, and let go together\n");
    for (int i = 70; i < 78; i++)
        chip.closed[i] = true;
    run(60000);
    bool isEach = true;
    for (int i = 0; i < 8; i++)
        isEach = isEach && pushes[i] == 1 && releases[i] == 0 && keys.isButtonPressed(i);
    CHECK(isEach);
    for (int i = 70; i < 78; i++)
        chip.closed[i] = false;
    run(60000);
    CHECK(areAll(1) && chip.lost == 0 && chip.events.empty() && !chip.isLow);

    printf("Rolls over them at any speed, with slow answers and lost edges\n");
    int count = 1;
    bool isRight = true;
    for (int k = 0; k < 400; k++)
    {
        srand(k);
        slowUs = k % 3 * 700;
        std::vector<std::pair<uint32_t, int>> plan;
        for (int i = 0; i < 8; i++)
        {
            const uint32_t from = rand() % 60000;
            plan.push_back({ from, 70 + i });
            plan.push_back({ from + 45000 + rand() % 100000, 70 + i });
        }
        const uint32_t start = now;
        for (; now - start < 300000; chip.pass(500 + rand() % 3000))
        {
            isEdgeLost = k % 4 == 3 && rand() % 3 == 0;
            for (auto& p : plan)
                if (p.first && now - start >= p.first)
                    chip.closed[p.second] = !chip.closed[p.second], p.first = 0;
            keys.update();
        }
        isEdgeLost = false;
        run(50000);
        isRight = isRight && areAll(++count);
    }
    CHECK(isRight && chip.lost == 0);

    printf("A disturbed line, and buttons that are not there\n");
    chip.closed[72] = true;
    run(26000, 200);
    chip.errors = 3;
    run(60000);
    chip.closed[72] = false;
    run(60000);
    CHECK(!keys.isButtonPressed(5) && !chip.isLow && chip.events.empty());
    chip.closed[40] = true;
    run(60000);
    chip.closed[40] = false;
    run(60000);
    CHECK(strange == 0 && chip.events.empty());

    printf("The fast way: on trial, then for good\n");
    const auto clear = [] { for (int i = 0; i < 48; i++) pushes[i] = releases[i] = 0; };
    const auto tap = [](int i, uint32_t us) { chip.closed[i] = true, run(us, 300), chip.closed[i] = false, run(100000, 300); };
    clear();
    keys.setFast(true, true);
    run(5000);
    CHECK(!chip.isScanning());
    run(12000000);
    CHECK(!keys.isFastProven());
    CHECK(chip.isScanning()); // nobody has pressed anything
    tap(70, 60000);
    CHECK(pushes[7] == 1 && releases[7] == 1 && !chip.isScanning());
    int missed = 0;
    for (int i = 0; i < 40; i++) tap(70 + i % 8, 6000); // far too quick for the scan of the chip
    for (int i = 0; i < 8; i++) missed += pushes[i] != 5 + (i == 7) || releases[i] != pushes[i];
    CHECK(missed == 0 && !chip.isOtherPinUsed && keys.isFastProven());
    run(30000000);
    CHECK(!chip.isScanning());
    chip.closed[0] = chip.closed[70] = chip.closed[77] = true;
    run(100000, 300);
    CHECK(keys.isButtonPressed(8) && keys.isButtonPressed(7) && keys.isButtonPressed(0));
    chip.closed[0] = chip.closed[70] = chip.closed[77] = false;
    run(100000, 300);

    printf("The fast way finds nothing: the usual one is back after a while, and stays\n");
    keys.setFast(false);
    run(100000);
    clear();
    chip.areRowsBroken = true;
    keys.setFast(true, true);
    int answered = 0;
    for (int i = 0; i < 60; i++)
    {
        const int before = pushes[7];
        tap(70, 60000), run(840000);
        answered += pushes[7] > before;
    }
    printf("  %d of 60 presses in a minute\n", answered);
    CHECK(answered >= 28 && chip.isScanning() && releases[7] == pushes[7]);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
