// The console equaliser on the master: curves, distortion, middle and sides, changes while it plays,
// and its place in the mix.
#include "FakeTimer.h"
#include "console_eq.h"
#include "mixer.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

static constexpr int kBlock = AUDIO_BLOCK_SAMPLES;
static constexpr double kRate = AUDIO_SAMPLE_RATE_EXACT;
using S = ConsoleEq::Settings;
using Signal = std::vector<double>;

static double level(const Signal& x, double hz)
{
    std::complex<double> sum = 0;
    double weights = 0;
    for (size_t i = 0; i < x.size(); i++)
    {
        const double w = 0.42 - 0.5 * cos(2 * M_PI * i / x.size()) + 0.08 * cos(4 * M_PI * i / x.size());
        sum += w * x[i] * std::polar(1.0, -2 * M_PI * hz * i / kRate);
        weights += w;
    }
    return 2 * std::abs(sum) / weights;
}
static double dB(double x) { return 20 * log10(x + 1e-12); }

// Plays a sine on both sides and returns what comes out after it has settled
static std::pair<Signal, Signal> play(const S& settings, double hz, double left, double right)
{
    ConsoleEq* eq = new ConsoleEq;
    eq->set(settings);
    std::pair<Signal, Signal> out;
    for (int b = 0; b < 400; b++)
    {
        int32_t l[kBlock], r[kBlock];
        for (int i = 0; i < kBlock; i++)
        {
            const double s = 32767 * sin(2 * M_PI * hz * (b * kBlock + i) / kRate);
            l[i] = lround(left * s), r[i] = lround(right * s);
        }
        if (eq->isOn()) eq->process(l, r);
        if (b >= 200) out.first.insert(out.first.end(), l, l + kBlock), out.second.insert(out.second.end(), r, r + kBlock);
    }
    delete eq;
    return out;
}
static double gain(const S& s, double hz, double size = 0.25) { return dB(level(play(s, hz, size, size).first, hz) / size / 32767); }
static bool isNear(double a, double b, double by) { return fabs(a - b) <= by; }

static S make(int type, const std::function<void(S&)>& change)
{
    S s;
    s.type = type;
    s.isExact = true;
    change(s);
    return s;
}

struct Source : AudioStream
{
    Source() : AudioStream(0, nullptr) {}
    std::function<int16_t()> next;
    void update() override
    {
        if (!next) return;
        audio_block_t* b = allocate();
        for (int16_t& s : b->data) s = next();
        transmit(b);
        release(b);
    }
};
struct Sink : AudioStream
{
    Sink() : AudioStream(1, queue) {}
    audio_block_t* queue[1];
    std::vector<int16_t> heard;
    int empty = 0;
    void update() override
    {
        audio_block_t* b = receiveReadOnly(0);
        if (b == nullptr) { empty++; heard.insert(heard.end(), kBlock, 0); return; }
        heard.insert(heard.end(), b->data, b->data + kBlock);
        release(b);
    }
};

int main()
{
    printf("Curves\n");
    for (int type : { ConsoleEq::kN, ConsoleEq::kS })
    {
        const auto low = make(type, [](S& s) { s.channel[0].low = 24; });
        const auto mid = make(type, [](S& s) { s.channel[0].mid = -20; });
        const auto high = make(type, [](S& s) { s.channel[0].high = 24; });
        const auto cut = make(type, [](S& s) { s.channel[0].lowCut = 3; });
        printf("  type %d, low +12:", type);
        for (int hz : { 30, 60, 110, 200, 400, 800, 1600 }) printf("  %d Hz %+.1f", hz, gain(low, hz));
        printf("\n  high +12:");
        for (int hz : { 1000, 2000, 4000, 8000, 12000, 16000, 20000 }) printf("  %d Hz %+.1f", hz, gain(high, hz));
        printf("\n");
        CHECK(isNear(gain(low, 25), 12, 1.0) && isNear(gain(low, 5000), 0, 0.2));
        CHECK(isNear(gain(high, 20000), 12, 1.2) && isNear(gain(high, 200), 0, 0.2));
        const int hz = ConsoleEq::getMid(type, 1);
        CHECK(isNear(gain(mid, hz), -10, 0.1) && isNear(gain(mid, hz * 12), 0, 0.4));
        const int corner = ConsoleEq::getLowCut(type, 3);
        CHECK(isNear(gain(cut, corner), -3, 0.2) && isNear(gain(cut, corner / 2.0), -18, 0.4) && isNear(gain(cut, corner * 10), 0, 0.1));
    }

    printf("Drive\n");
    const auto driven = [](int type, int drive, int colour) {
        return make(type, [=](S& s) { s.channel[0].drive = drive; s.colour = colour; });
    };
    double loss = 0;
    for (int drive : { 1, 25, 50, 75, 100 })
        for (int colour : { 0, 50, 100 })
        {
            const Signal x = play(driven(ConsoleEq::kS, drive, colour), 200, 0.25, 0.25).first;
            const double one = level(x, 200);
            const double second = 100 * level(x, 400) / one, third = 100 * level(x, 600) / one;
            double mean = 0;
            for (double s : x) mean += s / x.size();
            printf("  drive %3d colour %3d: %+.2f dB, second %.2f %%, third %.2f %%\n", drive, colour, dB(one / 32767 / 0.25), second, third);
            loss = std::max(loss, fabs(dB(one / 32767 / 0.25)));
            if (drive == 50 && colour == 100) CHECK(isNear(third, 0.5, 0.1) && second < 0.02);
            if (drive == 50 && colour == 0) CHECK(second > 2 * third && second > 1);
            if (fabs(mean) > 30) { printf("  offset %g\n", mean); failures++; }
        }
    CHECK(loss < 3);
    // The transformer is about the low end.
    const auto third = [&](int type, double hz) {
        const Signal x = play(driven(type, 75, 100), hz, 0.25, 0.25).first;
        return level(x, 3 * hz) / level(x, hz);
    };
    CHECK(third(ConsoleEq::kN, 3000) < 0.2 * third(ConsoleEq::kN, 60) && third(ConsoleEq::kS, 3000) > 0.6 * third(ConsoleEq::kS, 60));
    // What folds back from above the top
    {
        const Signal x = play(driven(ConsoleEq::kS, 75, 100), 11000, 0.25, 0.25).first;
        const double alias = dB(level(x, kRate - 33000) / level(x, 11000));
        printf("  11 kHz folds back to 11.1 kHz at %.0f dB\n", alias);
        CHECK(alias < -45);
    }

    printf("Middle and sides\n");
    {
        S s = make(ConsoleEq::kN, [](S& s) { s.isMidSide = true; s.channel[1].high = 20; s.channel[1].drive = 60; });
        const auto mono = play(s, 5000, 0.25, 0.25), wide = play(s, 5000, 0.25, -0.25);
        CHECK(isNear(dB(level(mono.first, 5000) / 8191.75), 0, 0.01) && dB(level(wide.first, 5000) / 8191.75) > 3);
        CHECK(isNear(dB(level(wide.first, 5000) / level(wide.second, 5000)), 0, 0.01));
        // The same on both is as stereo.
        const auto both = [](S& s) { for (auto& c : s.channel) c.low = 10, c.mid2 = -7, c.lowCut = 1; };
        S a = make(ConsoleEq::kN, both), b = a;
        b.isMidSide = true;
        const auto x = play(a, 300, 0.3, 0.1), y = play(b, 300, 0.3, 0.1);
        double worst = 0;
        for (size_t i = 0; i < x.first.size(); i++)
            worst = std::max({ worst, fabs(x.first[i] - y.first[i]), fabs(x.second[i] - y.second[i]) });
        printf("  stereo or apart with the same settings: %g apart at most\n", worst);
        CHECK(worst <= 1);
    }
    {
        S s = make(ConsoleEq::kN, [](S& s) { s.channel[0].low = 20; });
        CHECK(play(s, 100, 0.25, 0.25).first == play(s, 100, 0.25, 0.25).second);
        s.isExact = false;
        const auto x = play(s, 100, 0.25, 0.25);
        const double apart = dB(level(x.first, 100) / level(x.second, 100));
        printf("  two channels of the console: %.2f dB apart\n", apart);
        CHECK(fabs(apart) > 0.02 && fabs(apart) < 0.3);
    }

    printf("Off costs nothing, flat too\n");
    {
        ConsoleEq eq;
        CHECK(!eq.isOn());
        S s;
        s.type = ConsoleEq::kN;
        eq.set(s);
        CHECK(!eq.isOn());
        s.channel[0].high = 1;
        eq.set(s);
        CHECK(eq.isOn());
        int32_t l[kBlock], r[kBlock];
        const auto fill = [&] { for (int i = 0; i < kBlock; i++) l[i] = r[i] = 5000 * sin(i * 0.05); };
        for (int i = 0; i < 5; i++) fill(), eq.process(l, r);
        eq.set({});
        int blocks = 0;
        while (eq.isOn() && blocks < 100) fill(), eq.process(l, r), blocks++;
        printf("  off after %d blocks\n", blocks);
        CHECK(blocks <= 11);
        fill();
        int32_t copy[kBlock];
        memcpy(copy, l, sizeof(l));
    }

    printf("Any change while it plays\n");
    {
        double worst = 0;
        bool isFinite = true;
        srand(5);
        const auto any = [] {
            S s;
            s.type = rand() % 3;
            s.colour = rand() % 101;
            s.output = rand() % 13 - 6;
            s.isMidSide = rand() % 2;
            for (auto& c : s.channel)
            {
                const auto g = [] { return rand() % 2 ? 0 : rand() % 41 - 20; };
                c = { (uint8_t)(rand() % 3), (int8_t)g(), (int8_t)g(), (int8_t)g(), (int8_t)g(), (uint8_t)(rand() % 4),
                      (uint8_t)(rand() % 6), (uint8_t)(rand() % 6), (uint8_t)(rand() % 3), (uint8_t)(rand() % 2 ? 0 : rand() % 101) };
            }
            return s;
        };
        ConsoleEq eq;
        double before[2][2] = {};
        for (int b = 0; b < 30000; b++)
        {
            if (b % 40 == 0) eq.set(any());
            if (b % 977 == 0) eq.set({});
            int32_t x[2][kBlock];
            for (int i = 0; i < kBlock; i++)
                for (int c = 0; c < 2; c++)
                    x[c][i] = lround(3000 * sin(2 * M_PI * 60 * (b * kBlock + i) / kRate + c));
            if (eq.isOn()) eq.process(x[0], x[1]);
            for (int c = 0; c < 2; c++)
                for (int i = 0; i < kBlock; i++)
                {
                    isFinite = isFinite && abs(x[c][i]) < 200000;
                    if (b > 0 || i > 2) worst = std::max(worst, fabs(x[c][i] - 2 * before[c][0] + before[c][1]));
                    before[c][1] = before[c][0], before[c][0] = x[c][i];
                }
        }
        printf("  largest corner %.0f of a wave of 3000\n", worst);
        CHECK(isFinite && worst < 600);
        // Loud nonsense, then silence
        for (int b = 0; b < 3000; b++)
        {
            if (b % 7 == 0) eq.set(any());
            int32_t l[kBlock], r[kBlock];
            for (int i = 0; i < kBlock; i++) l[i] = rand() % 200001 - 100000, r[i] = rand() % 200001 - 100000;
            if (eq.isOn()) eq.process(l, r);
        }
        S s = any();
        s.type = ConsoleEq::kN;
        s.channel[0].drive = 100;
        s.colour = 0;
        eq.set(s);
        int blocks = 0, last = 0;
        while ((eq.isRinging() || blocks == 0) && blocks < 1000)
        {
            int32_t l[kBlock] = {}, r[kBlock] = {};
            eq.process(l, r);
            last = std::max(abs(l[kBlock - 1]), abs(r[kBlock - 1]));
            blocks++;
        }
        printf("  silent after %d blocks, the last sample is %d\n", blocks, last);
        CHECK(blocks <= 101 && last <= 12);
    }

    printf("In the mix, with the tape after it\n");
    {
        static audio_block_t memory[20];
        AudioStream::initialize_memory(memory, 20);
        static Source sources[4];
        static AudioMixer<4> mixers[2];
        static Tape tapes[2];
        static ConsoleLink link;
        static Sink sinks[2];
        std::vector<AudioConnection*> wires;
        for (int c = 0; c < 2; c++)
        {
            mixers[c].setTape(&tapes[c], c == 0);
            mixers[c].setConsole(&link, c == 0);
            wires.push_back(new AudioConnection(&sources[c], 0, &mixers[c], 0));
            wires.push_back(new AudioConnection(&sources[2 + c], 0, &mixers[c], 2));
            wires.push_back(new AudioConnection(&mixers[c], 0, &sinks[c], 0));
        }
        int at[4] = {};
        const auto start = [&](int which, double hz, double size) {
            at[which] = 0;
            sources[which].next = [&, which, hz, size] { return (int16_t)lround(size * sin(2 * M_PI * hz * at[which]++ / kRate)); };
        };
        const auto run = [&](int blocks) {
            for (auto& s : sinks) s.heard.clear(), s.empty = 0;
            for (int i = 0; i < blocks; i++) AudioStream::update_all();
        };
        start(0, 200, 8000), start(1, 200, 8000), start(2, 1000, 3000), start(3, 1000, 1500);
        run(50);
        const auto plain = std::pair(sinks[0].heard, sinks[1].heard);
        for (int i = 0; i < 4; i++) at[i] = 0;
        S s = make(ConsoleEq::kS, [](S& s) { s.output = 6; });
        link.console.set(s);
        link.console.restart();
        run(50);
        int worst = 0;
        for (size_t i = 0; i < plain.first.size(); i++)
            worst = std::max({ worst, abs(sinks[0].heard[i] - (int)lround(plain.first[i] * 1.41254)),
                               abs(sinks[1].heard[i] - (int)lround(plain.second[i] * 1.41254)) });
        printf("  output +3 dB: %d apart at most\n", worst);
        CHECK(worst <= 2);

        // One side silent, both silent, tail, nothing left in memory
        sources[0].next = sources[2].next = nullptr;
        run(20);
        CHECK(sinks[1].empty == 0 && abs(sinks[1].heard[1000]) + abs(sinks[1].heard[1040]) > 100);
        sources[1].next = sources[3].next = nullptr;
        run(150);
        CHECK(sinks[0].empty > 40 && sinks[0].empty == sinks[1].empty && AudioStream::memory_used == 0);
        Tape::Settings tape;
        tape.drive = 60;
        Tape::set(tape);
        start(0, 200, 8000), start(1, 200, 8000);
        run(100);
        CHECK(sinks[0].empty == 0 && sinks[1].empty == 0);
        // Off while it plays: the mix goes the usual way again
        link.console.set({});
        run(30);
        CHECK(!link.console.isOn() && sinks[0].empty == 0);
        sources[0].next = sources[1].next = nullptr;
        run(400);
        CHECK(sinks[0].empty > 200 && AudioStream::memory_used == 0);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
