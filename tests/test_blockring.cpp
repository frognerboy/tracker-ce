// The audio output with blocks made ahead: a processor that is busy for longer now and then, and an
// output that does not wait. Everything in microseconds of a clock made up here.
#include "BlockRing.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { const bool isFine = (x); printf("  %s  %s\n", isFine ? "ok  " : "FAIL", #x); failures += !isFine; } while (0)

static constexpr int kBlockUs = 2902;
struct Outcome
{
    int late;        // heard, as the ring counts them
    int heardWrong;  // blocks that were not complete when the output began with them
    int skipped;     // blocks that were made and never heard, or heard twice
    int mostAhead;   // from making one to hearing it, in us
    double isFree;   // share of the time for the buttons and the screen
};

// As the interrupt does it. costOf: how long block n takes
static Outcome play(int ahead, int blocks, const std::function<int(int)>& costOf, std::function<void(BlockRing&, int)> onBlock = nullptr)
{
    BlockRing ring;
    ring.setAhead(ahead);
    std::vector<int> content(BlockRing::kBlocks, -1), readyAt(BlockRing::kBlocks, 0);
    std::vector<std::pair<int, int>> heard; // block, when it was ready
    long now = 0, busy = 0;
    int made = 0, seen = 0;
    int pause = 0;
    std::vector<int> startedAt;
    Outcome o {};
    const auto advance = [&](long to) {
        // The output goes on meanwhile: what it finds at the beginning of each block is what one hears.
        for (; (long)(seen + 1) * kBlockUs <= to; seen++)
            heard.push_back({ content[(seen + 1) % BlockRing::kBlocks], 0 });
        now = to;
    };
    const auto playing = [&] { return (int)(now / kBlockUs % BlockRing::kBlocks); };
    for (int n = 1; n < blocks; n++)
    {
        if ((long)n * kBlockUs > now)
            advance((long)n * kBlockUs);
        else if ((long)(n + 1) * kBlockUs <= now)
            continue; // this interrupt came while the last one was still at work
        if (pause > 0)
        {
            pause--;
            continue;
        }
        if (onBlock)
            onBlock(ring, n);
        for (int i = 0;; i++)
        {
            ring.onPlaying(playing());
            if (!ring.isWanted())
                break;
            if (i >= BlockRing::kMostAtOnce && ring.isLate())
            {
                pause = 2;
                break;
            }
            const long begin = now;
            const int cost = costOf(made);
            advance(now + cost);
            busy += cost;
            ring.onPlaying(playing());
            content[ring.onMade()] = made;
            startedAt.push_back(begin);
            made++;
        }
    }
    o.late = ring.getLate();
    for (size_t i = 8; i < heard.size(); i++)
    {
        const bool isNext = heard[i].first == heard[i - 1].first + 1;
        o.heardWrong += !isNext;
        if (isNext)
            o.mostAhead = std::max<long>(o.mostAhead, (long)(i + 1) * kBlockUs - startedAt[heard[i].first]);
    }
    o.isFree = 1 - (double)busy / now;
    return o;
}

int main()
{
    const int aheads[] = { 1, 2, 3, 5 };
    printf("An easy load: in order, and as far ahead as asked for\n");
    for (int ahead : aheads)
    {
        const Outcome o = play(ahead, 3000, [](int) { return 1800; });
        printf("  %d ahead: %.1f ms from making it to hearing it\n", ahead, o.mostAhead / 1000.0);
        CHECK(o.late == 0 && o.heardWrong == 0 && abs(o.mostAhead - ahead * kBlockUs) < 50);
    }

    printf("80 %% on average, and three blocks at 115 %% with every step\n");
    for (int ahead : aheads)
    {
        const Outcome o = play(ahead, 20000, [](int n) { return n % 43 / 3 == 7 ? 3337 : 2280; });
        printf("  %d ahead: %d late\n", ahead, o.late);
        CHECK(ahead == 1 ? o.late > 300 : o.late == 0 && o.heardWrong == 0);
    }

    printf("One that takes as long as three blocks, now and then\n");
    for (int ahead : aheads)
    {
        const Outcome o = play(ahead, 20000, [](int n) { return n % 200 == 7 ? 8500 : 1700; });
        printf("  %d ahead: %d late\n", ahead, o.late);
        CHECK(ahead < 3 ? o.late > 50 : o.late == 0 && o.heardWrong == 0);
    }

    printf("Any load at random: what the ring counts is what one hears\n");
    {
        bool isRight = true;
        for (int run = 0; run < 400; run++)
        {
            srand(run);
            const int ahead = aheads[run % 4], base = 1500 + rand() % 1300, more = rand() % 6000;
            const Outcome o = play(ahead, 3000, [&](int n) { return n < 20 ? 1500 : base + (rand() % 40 == 0 ? more : rand() % 200); });
            isRight = isRight && (o.late == 0) == (o.heardWrong == 0);
        }
        CHECK(isRight);
    }

    printf("Longer and shorter while it plays\n");
    {
        // Longer: a few more are made at once, and nothing is missing. Shorter: it waits until it is there
        const Outcome o = play(1, 4000, [](int) { return 1200; }, [&](BlockRing& ring, int n) {
            if (n % 100 == 0)
                ring.setAhead(aheads[n / 100 * 7 % 4]);
        });
        CHECK(o.late == 0 && o.heardWrong == 0);
    }

    printf("Too much for the processor\n");
    for (int ahead : aheads)
    {
        // It cannot sound right, but it has to go on, and be right again as soon as it can
        const Outcome o = play(ahead, 6000, [](int n) { return n < 1500 ? 3600 : 1500; });
        const Outcome forever = play(ahead, 3000, [](int) { return 3600; });
        printf("  %d ahead: %d late of 1500, %.0f %% of the time is left when it never ends\n", ahead, o.late, 100 * forever.isFree);
        CHECK(o.late > 0 && o.heardWrong < 2000 && forever.isFree > 0.03);
    }

    BlockRing ring;
    ring.setAhead(99);
    ring.onPlaying(1);
    int count = 0;
    while (ring.isWanted() && count < 100)
        ring.onMade(), count++;
    CHECK(count == BlockRing::kMaxAhead);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
