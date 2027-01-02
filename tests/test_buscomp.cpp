// The bus compressor on Master, against two things: what was measured on a real unit (SSL Logic FX G384
// of 1991; Thompson and Heilemann, DAFx 2026), and the circuit of the drawings 82E26 and 82E27 solved
// slowly and without tables, here.
#include "FakeTimer.h"
#define private public
#include "bus_compressor.h"
#undef private
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

static constexpr int kBlock = 128;
static constexpr double kRate = 44100;
using Settings = BusCompressor::Settings;
using Pair = std::pair<double, double>;
using Source = std::function<Pair(double)>; // of the time in seconds, 1 = full scale

// The circuit, 32 steps for each sample, in volts and amperes
class Circuit
{
  public:
    explicit Circuit(const Settings& settings)
      : s(settings)
    {
    }
    double step(double left, double right, double h)
    {
        const double loud = std::max(rectify(left), rectify(right));
        // 20 dB for each volt at the control input
        const double amps = loud * 12 / 1.8e6 * pow(10, -s.threshold / 20.0) * pow(10, -perVolt * volts / 20);
        double out, load;
        network(amps, out, load);
        const double source = std::min(out, 15.0) + kVt * log(std::max(load, 1e-7) / kIs + 1);
        // The charge through the diode and the resistor of the attack
        static const double ohms[] = { 820, 2700, 8200, 27000, 82000, 270000 };
        const double resistor = ohms[s.attack] * 1.05;
        const double forward = source - volts;
        double charge = 0;
        if (forward > -0.5)
        {
            // Newton, from above: of the voltage at the diode
            double diode = std::min(forward, 0.75);
            for (int i = 0; i < 30; i++)
            {
                const double current = kIs * (exp(diode / kVt) - 1);
                const double step = (current * resistor + diode - forward) / ((current + kIs) * resistor / kVt + 1);
                diode -= step;
                if (fabs(step) < 1e-7)
                    break;
            }
            charge = std::max(0.0, kIs * (exp(diode / kVt) - 1));
        }
        if (s.release < 4)
        {
            static const double releases[] = { 180e3, 270e3, 560e3, 1200e3 };
            volts += h / 0.564e-6 * (charge - volts / releases[s.release] - volts / 3.3e6);
        }
        else
        {
            const double current = charge - volts / 3.3e6;
            upper += h / 0.564e-6 * (current - upper / 91e3);
            lower += h / 8.16e-6 * (current - lower / 750e3);
            volts = upper + lower;
        }
        follower += h / 22.7e-6 * (volts - follower);
        return pow(10, -perVolt * follower / 20);
    }

  private:
    static constexpr double kVt = 1.84 * 0.025852, kIs = 2.5e-9, perVolt = 20 * 83.2 / 183.2;
    static double rectify(double x) { return x > 0 ? 1.028 * x : -x; }
    void network(double amps, double& out, double& load)
    {
        if (s.ratio == BusCompressor::k10to1)
        {
            out = (amps - 12 / 1.2e6) * 1e6;
            load = out / 1e6 + (out - 12) / 2.31e6 + (out - 12) / 4.17e6 + (out + 12) / 688e3;
            return;
        }
        if (s.ratio == BusCompressor::k4to1)
        {
            const double siemens = 1 / 1e6 + 1 / 510e3;
            out = (amps - 12 / 1.8e6) / siemens;
            load = out * siemens + (out - 12) / 4.17e6 + (out + 12) / 688e3;
            return;
        }
        const double siemens = 1 / 1e6 + 1 / 270e3;
        double low = -2, high = 15, corner = 0; // the corner, below 0 while the diode leads
        for (int i = 0; i < 34; i++)
        {
            corner = 0.5 * (low + high);
            const double through = 1e-6 * (exp(-corner / (1.3 * 0.025852)) - 1) * (corner < 0);
            out = (amps - 12 / 3.9e6 - through) / siemens;
            const double sum = through + (-out - corner) / 68e3 + (12 - corner) / 620e3;
            (sum > 0 ? low : high) = corner;
        }
        load = out * siemens + (out + corner) / 68e3;
    }

    const Settings s;
    double volts = 0, upper = 0, lower = 0, follower = 0;
};

// The gain at each sample: a little of a steady tone would do, but both channels are known.
static std::vector<double> getGains(const Settings& settings, const Source& source, double seconds)
{
    BusCompressor compressor;
    compressor.set(settings);
    compressor.restart();
    std::vector<double> gains;
    for (int i = 0; i < seconds * kRate; i += kBlock)
    {
        int32_t left[kBlock], right[kBlock], before[kBlock];
        for (int n = 0; n < kBlock; n++)
        {
            const Pair x = source((i + n) / kRate);
            before[n] = left[n] = lround(32767 * x.first);
            right[n] = lround(32767 * x.second);
        }
        compressor.process(left, right);
        for (int n = 0; n < kBlock; n++)
            gains.push_back(abs(before[n]) > 300 ? (double)left[n] / before[n] : 0); // else unknown
    }
    return gains;
}
static double dB(double x) { return 20 * log10(x); }

// The difference in dB between the two: on average, and the most
static std::pair<double, double> compare(const Settings& settings, const Source& source, double seconds)
{
    const std::vector<double> gains = getGains(settings, source, seconds);
    Circuit circuit(settings);
    constexpr int kSteps = 32;
    double sum = 0, most = 0;
    int count = 0;
    for (size_t i = 0; i < gains.size(); i++)
    {
        double gain = 1;
        for (int k = 0; k < kSteps; k++)
        {
            const Pair x = source(i / kRate); // held, as the samples are
            gain = circuit.step(x.first, x.second, 1 / kRate / kSteps);
        }
        if (gains[i] > 0)
        {
            const double off = dB(gains[i]) - dB(gain);
            sum += off * off, most = std::max(most, fabs(off)), count++;
        }
    }
    return { sqrt(sum / count), most };
}

static Settings make(int ratio, int attack, int release, int threshold)
{
    Settings s;
    s.ratio = ratio, s.attack = attack, s.release = release, s.threshold = threshold;
    return s;
}
static Source tone(double hz, double level)
{
    const double size = pow(10, level / 20);
    return [=](double t) { const double x = size * sin(2 * M_PI * hz * t); return Pair(x, x); };
}
static double reductionOf(const Settings& s, double level)
{
    const auto gains = getGains(s, tone(1000, level), 1.5);
    double sum = 0;
    int count = 0;
    for (size_t i = gains.size() - 4410; i < gains.size(); i++)
        if (gains[i] > 0)
            sum += dB(gains[i]), count++;
    return -sum / count;
}

int main()
{
    printf("How much it turns down a tone of 1 kHz at full scale, with the threshold of the measured unit\n");
    {
        // The unit: 14.5, 16.3 and 16.7 dB. Its threshold is at -22.2 dB.
        const double measured[] = { 14.5, 16.3, 16.7 };
        for (int ratio = 1; ratio <= 3; ratio++)
        {
            const double mine = reductionOf(make(ratio, 1, 0, -22), 0);
            printf("  %.1f dB, measured %.1f\n", mine, measured[ratio - 1]);
            CHECK(fabs(mine - measured[ratio - 1]) < 0.5);
        }
    }

    printf("Ratios: dB more in for 1 dB more out, from 10 to 20 dB over the threshold\n");
    {
        const double wanted[] = { 2.1, 4, 9 }; // as measured
        for (int ratio = 1; ratio <= 3; ratio++)
        {
            const Settings s = make(ratio, 1, 0, -30);
            const double slope = 10 / (10 - reductionOf(s, -10) + reductionOf(s, -20));
            printf("  %.2f\n", slope);
            CHECK(slope > 0.85 * wanted[ratio - 1] && slope < 1.25 * wanted[ratio - 1]);
        }
        CHECK(reductionOf(make(2, 1, 0, -20), -24) < 0.05 && reductionOf(make(2, 1, 0, -20), -14) > 2);
    }

    printf("Against the circuit solved slowly: average and biggest difference in dB\n");
    {
        // Drums, a bass and a chord that gets louder
        const Source song = [](double t) {
            const double beat = fmod(t, 0.5), hat = fmod(t, 0.125);
            const double kick = 0.9 * exp(-beat * 12) * sin(2 * M_PI * (50 * beat + 3 * (1 - exp(-beat * 40))));
            const double tick = 0.4 * exp(-hat * 60) * sin(2 * M_PI * 7111 * t) * sin(2 * M_PI * 4127 * t);
            const double chord = (t < 0.4 ? 0.1 : 0.3) * (sin(2 * M_PI * 220 * t) + 0.7 * sin(2 * M_PI * 331 * t));
            return Pair(kick + tick + chord, kick + 0.5 * tick + 0.8 * chord);
        };
        double worstAverage = 0, worst = 0;
        for (int ratio = 1; ratio <= 3; ratio++)
            for (int release = 0; release < 5; release++)
            {
                printf("  ratio %d, release %d:", ratio, release);
                for (int attack = 0; attack < 6; attack++)
                {
                    if (release % 4 != 0 && attack % 3 != 1)
                        continue; // all of them with the shortest and Auto
                    const auto off = compare(make(ratio, attack, release, -20), song, 0.8);
                    printf("  %.2f %.1f", off.first, off.second);
                    worstAverage = std::max(worstAverage, off.first);
                    worst = std::max(worst, off.second);
                }
                printf("\n");
            }
        printf("  %.3f dB at most on average, and %.2f for a moment\n", worstAverage, worst);
        CHECK(worstAverage < 0.03 && worst < 0.8);
    }

    printf("Release: until 63 %% of it is over\n");
    {
        // 180k, 270k, 560k and 1M2 with 0.56 uF, and the input of the next amplifier
        const double wanted[] = { 0.096, 0.141, 0.270, 0.496 };
        for (int release = 0; release < 4; release++)
        {
            BusCompressor c;
            c.set(make(2, 1, release, -20));
            c.restart();
            int32_t l[kBlock], r[kBlock];
            for (int b = 0; b < 700; b++)
            {
                for (int n = 0; n < kBlock; n++)
                    l[n] = r[n] = b < 345 ? lround(30000 * sin(2 * M_PI * 1000 * (b * kBlock + n) / kRate)) : 0;
                if (b == 345)
                    break;
                c.process(l, r);
            }
            c.getReduction();
            const auto now = [&] {
                for (int n = 0; n < kBlock; n++)
                    l[n] = r[n] = 100;
                c.getReduction();
                c.process(l, r);
                return c.getReduction();
            };
            const double start = now();
            int blocks = 0;
            while (now() > start * exp(-1) && blocks < 1000)
                blocks++;
            const double seconds = blocks * kBlock / kRate;
            printf("  %.3f s, expected %.3f\n", seconds, wanted[release]);
            CHECK(fabs(seconds / wanted[release] - 1) < 0.05);

            // The same in silence, where it is not worked out for each sample
            BusCompressor a = c, b = c;
            for (int k = 0; k < 50; k++)
            {
                a.rest();
                for (int n = 0; n < kBlock; n++)
                    l[n] = r[n] = 0;
                b.process(l, r);
            }
            CHECK(fabs(a.gain - b.gain) < 1e-3);
        }
    }

    printf("Both sides alike, also when only one is loud\n");
    {
        BusCompressor c;
        c.set(make(2, 3, 1, -20));
        c.restart();
        double most = 0, side = 0;
        for (int b = 0; b < 300; b++)
        {
            int32_t l[kBlock], r[kBlock];
            for (int n = 0; n < kBlock; n++)
                l[n] = lround(25000 * sin(0.1 * (b * kBlock + n))), r[n] = 10000;
            const int32_t first = l[20];
            c.process(l, r);
            if (abs(first) > 5000)
                most = std::max(most, fabs((double)l[20] / first - r[20] / 10000.0));
            side = r[20] / 10000.0;
        }
        printf("  the quiet side is turned down to %.2f\n", side);
        CHECK(most < 0.001 && side < 0.5);
    }

    printf("Low cut of the detector: less of the bass drum\n");
    {
        double before = 99;
        for (int cut = 0; cut < BusCompressor::kLowCuts; cut++)
        {
            Settings s = make(2, 3, 1, -20);
            s.lowCut = cut;
            const auto gains = getGains(s, tone(50, -6), 1);
            double least = 1;
            for (size_t i = gains.size() / 2; i < gains.size(); i++)
                if (gains[i] > 0)
                    least = std::min(least, gains[i]);
            printf("  %d: %.1f dB\n", cut, dB(least));
            CHECK(-dB(least) < before);
            before = -dB(least);
        }
    }

    printf("The meter\n");
    {
        // A step: 99 % after 300 ms, and 1 to 1.5 % too far, up and down (ANSI C16.5)
        BusCompressor c;
        for (double to : { 1.0, 0.0 })
        {
            const double from = 1.0 - to;
            double far = 0, arrived = -1;
            for (int b = 0; b < 700; b++)
            {
                c.moveNeedle(to);
                const double way = (c.needle - from) / (to - from);
                far = std::max(far, way);
                if (way >= 0.99 && arrived < 0)
                    arrived = (b + 1) * kBlock / kRate;
            }
            printf("  99 %% after %.0f ms, %.2f %% too far\n", 1000 * arrived, 100 * (far - 1));
            CHECK(arrived > 0.27 && arrived < 0.33 && far > 1.01 && far < 1.015 && fabs(c.needle - to) < 1e-3);
        }
        // On a tone it shows what the tone is turned down by.
        for (int level : { -18, -10, 0 })
        {
            BusCompressor d;
            d.set(make(2, 3, 1, -20));
            d.restart();
            double sum = 0;
            int count = 0;
            for (int b = 0; b < 1400; b++)
            {
                int32_t l[kBlock], r[kBlock], before[kBlock];
                for (int n = 0; n < kBlock; n++)
                    before[n] = l[n] = r[n] = lround(32767 * pow(10, level / 20.0) * sin(2 * M_PI * 1000 * (b * kBlock + n) / kRate));
                d.process(l, r);
                for (int n = 0; n < kBlock && b >= 1000; n++)
                    if (abs(before[n]) > 300)
                        sum -= dB((double)l[n] / before[n]), count++;
            }
            printf("  %d dB in: the needle %.2f, measured %.2f\n", level, 20 * d.getNeedle(), sum / count);
            CHECK(fabs(20 * d.getNeedle() - sum / count) < 0.05);
        }
        // As a VU meter: 0 for a tone of -14 dB, before and after
        for (int meter : { BusCompressor::kInputMeter, BusCompressor::kOutputMeter })
            for (int level : { -24, -14, -11, 20 })
            {
                BusCompressor d;
                Settings s = make(2, 3, 1, 0);
                s.makeUp = 12; // +6 dB
                d.set(s);
                d.restart();
                d.setMeter(meter);
                for (int b = 0; b < 1000; b++)
                {
                    int32_t l[kBlock], r[kBlock];
                    for (int n = 0; n < kBlock; n++)
                        l[n] = r[n] = lround(32768 * pow(10, level / 20.0) * sin(2 * M_PI * 1000 * (b * kBlock + n) / kRate));
                    d.process(l, r);
                }
                const double vu = 20 * log10(d.getNeedle()) + 3, wanted = level + 14 + (meter == BusCompressor::kOutputMeter ? 6 : 0);
                printf("  meter %d, %d dB in: %.2f VU\n", meter, level, vu);
                CHECK(wanted > 5 ? vu > 5 && vu < 5.5 : fabs(vu - wanted) < 0.1);
                for (int b = 0; b < 1000; b++)
                    d.rest();
                CHECK(fabs(d.getNeedle()) < 1e-3);
            }
    }

    printf("Make-up and Mix\n");
    {
        Settings s = make(2, 3, 1, 0);
        s.makeUp = 12;
        const double up = -reductionOf(s, -20);
        printf("  %+.2f dB\n", up);
        CHECK(fabs(up - 6) < 0.02);
        s = make(3, 3, 1, -30);
        s.mix = 0;
        CHECK(fabs(reductionOf(s, -6)) < 0.001);
        const double whole = pow(10, -reductionOf(make(3, 3, 1, -30), -6) / 20);
        s.mix = 50;
        CHECK(fabs(pow(10, -reductionOf(s, -6) / 20) - 0.5 * (1 + whole)) < 0.003);
    }

    printf("Colour: the harmonics of 1 kHz, in %% of the tone\n");
    {
        // 5 s of a tone; the last one is measured
        const auto measure = [](Settings s, double hz, double level, std::vector<double> at) {
            BusCompressor c;
            c.set(s);
            c.restart();
            const double size = 32767 * pow(10, level / 20);
            std::vector<double> sum(2 * at.size() + 1);
            for (int b = 0; b < 1723; b++)
            {
                int32_t l[kBlock], r[kBlock];
                for (int n = 0; n < kBlock; n++)
                    l[n] = lround(size * sin(2 * M_PI * hz * (b * kBlock + n) / kRate)), r[n] = -l[n];
                c.process(l, r);
                if (b < 1378)
                    continue;
                for (int n = 0; n < kBlock; n++)
                {
                    const double t = (b * kBlock + n) / kRate, window = 1 - cos(2 * M_PI * ((b - 1378) * kBlock + n) / (345.0 * kBlock));
                    for (size_t i = 0; i < at.size(); i++)
                        sum[2 * i] += window * l[n] * sin(2 * M_PI * at[i] * t), sum[2 * i + 1] += window * l[n] * cos(2 * M_PI * at[i] * t);
                    sum.back() += window * l[n];
                }
            }
            std::vector<double> sizes;
            for (size_t i = 0; i < at.size(); i++)
                sizes.push_back(hypot(sum[2 * i], sum[2 * i + 1]) * 2 / (345.0 * kBlock));
            sizes.push_back(sum.back() / (345.0 * kBlock));
            return sizes;
        };
        for (int colour = 0; colour < BusCompressor::kColours; colour++)
            for (int level : { -20, -10, -1 })
            {
                // Slow and without reduction, and then with 4:1 at -20 dB
                Settings s = make(2, 5, 3, 0);
                s.colour = colour;
                const auto a = measure(s, 1000, level, { 1000, 2000, 3000 });
                s.threshold = -20;
                const auto b = measure(s, 1000, level, { 1000, 2000, 3000 });
                printf("  %d, %3d dB: %.3f %.3f, at %4.1f dB of reduction %.3f %.3f, direct current %.1f\n", colour, level, 100 * a[1] / a[0], 100 * a[2] / a[0],
                       20 * log10(32767 * pow(10, level / 20.0) / b[0]), 100 * b[1] / b[0], 100 * b[2] / b[0], a[3]);
                CHECK(fabs(a[3]) < 2);
                if (colour == 1 && level == -1)
                {
                    const double all = 100 * hypot(a[1], a[2]) / a[0];
                    CHECK(all > 0.09 && all < 0.12 && fabs(a[1] / a[2] - 1) < 0.25);
                }
            }
        Settings s = make(2, 5, 3, 0);
        s.colour = 4;
        const auto folded = measure(s, 12000, -1, { 12000, 36000 - 44100 });
        printf("  x30, 12 kHz: folded down %.2f %%\n", 100 * folded[1] / folded[0]);
        CHECK(folded[1] / folded[0] < 0.015);
        // What it does to the reduction
        double most = 0;
        for (int ratio = 1; ratio <= 3; ratio++)
            for (int level = -30; level <= 0; level += 5)
            {
                Settings with = make(ratio, 3, 1, -20), without = with;
                with.colour = 1;
                most = std::max(most, fabs(reductionOf(with, level) - reductionOf(without, level)));
            }
        printf("  it changes the reduction by %.3f dB at most\n", most);
        CHECK(most < 0.1);
        // All dry: as it came in
        s = make(3, 3, 1, -30), s.colour = 4, s.mix = 0;
        const auto dry = measure(s, 1000, -1, { 1000, 2000, 3000 });
        CHECK(dry[1] / dry[0] < 1e-5 && dry[2] / dry[0] < 1e-5);
    }

    printf("On, off and turned while it plays: the biggest step, a clean tone has 114\n");
    {
        const struct
        {
            const char* name;
            std::function<void(Settings&, int)> change;
        } knobs[] = {
            { "on and off", [](Settings& s, int i) { s.ratio = i % 2 ? 2 : 0; } },
            { "ratio", [](Settings& s, int i) { s.ratio = 1 + i % 3; } },
            { "threshold", [](Settings& s, int i) { s.threshold = i % 2 ? 0 : -40; } },
            { "attack", [](Settings& s, int i) { s.attack = i % 6; } },
            { "release", [](Settings& s, int i) { s.release = i % 5; } },
            { "make-up", [](Settings& s, int i) { s.makeUp = i % 2 ? 12 : 0; } },
            { "low cut", [](Settings& s, int i) { s.lowCut = i % 6; } },
            { "mix", [](Settings& s, int i) { s.mix = i % 2 ? 100 : 0; } },
            { "colour", [](Settings& s, int i) { s.colour = i % 2 ? 4 : 0; } },
        };
        for (const auto& knob : knobs)
        {
            BusCompressor c;
            int last = 0, jump = 0;
            for (int b = 0; b < 900; b++)
            {
                if (b % 17 == 0)
                {
                    Settings s = make(2, 3, 1, -20);
                    knob.change(s, b / 17);
                    c.set(s);
                }
                int32_t l[kBlock], r[kBlock];
                for (int n = 0; n < kBlock; n++)
                    l[n] = r[n] = lround(8000 * sin(2 * M_PI * 100 * (b * kBlock + n) / kRate));
                c.process(l, r);
                for (int32_t x : l)
                {
                    jump = std::max(jump, abs(x - last));
                    last = x;
                }
            }
            printf("  %s: %d\n", knob.name, jump);
            CHECK(jump < 600);
        }
    }

    printf("Off, silence and the ends\n");
    {
        BusCompressor c;
        CHECK(!c.isOn());
        c.set(make(2, 3, 1, -20));
        CHECK(c.isOn());
        int32_t l[kBlock], r[kBlock];
        const auto play = [&](int size) {
            for (int n = 0; n < kBlock; n++)
                l[n] = size * (n % 2 ? 1 : -1), r[n] = -l[n];
            c.process(l, r);
        };
        for (int b = 0; b < 100; b++)
            play(20000);
        CHECK(abs(l[5]) < 15000);
        c.set({});
        for (int b = 0; b < 200; b++)
            play(20000);
        CHECK(!c.isOn() && l[5] == 20000 && r[5] == -20000);
        // Ten times over full scale and at every end: nothing that is not a number
        bool isSound = true;
        for (int i = 0; i < 3 * 6 * 5 * 2; i++)
        {
            Settings s = make(1 + i % 3, i / 3 % 6, i / 18 % 5, i / 90 ? -40 : 0);
            s.makeUp = 30, s.lowCut = i % 6, s.colour = i % 5;
            c.set(s);
            for (int b = 0; b < 40; b++)
            {
                play(b % 9 == 8 ? 0 : b % 2 ? 680000 : 1);
                isSound = isSound && c.volts1 + c.volts2 >= 0 && c.volts1 + c.volts2 < 320 && abs(l[7]) < 5000000;
            }
            for (int b = 0; b < 3; b++)
                c.rest();
        }
        CHECK(isSound);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
