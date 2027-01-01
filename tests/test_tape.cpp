// The live tape on the master: harmonics, response, loudness, hiss and changes while it plays.
// What it is checked against is in tape.h.
#include "FakeTimer.h"
#include "tape.h"
#include "tape_build9.h"
#include "tape_transport.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

static int failures = 0;
#define CHECK(x) \
    do { bool isRight = (x); printf("  %s  %s\n", isRight ? "ok  " : "FAIL", #x); failures += !isRight; } while (0)

static constexpr int kBlock = 128, kLength = 44100;
using Settings = Tape::Settings;

static Settings machine(int speed, int drive = 50)
{
    Settings s;
    s.speed = speed;
    s.drive = drive;
    return s;
}

static std::vector<double> play(const Settings& settings, double hz, double dB)
{
    Tape tape;
    Tape::set(settings);
    std::vector<double> out;
    int32_t in[kBlock];
    int16_t block[kBlock];
    for (int i = 0; i < 2 * kLength; i += kBlock)
    {
        for (int n = 0; n < kBlock; n++)
            in[n] = lround(32767 * pow(10, dB / 20) * sin(2 * M_PI * hz * (i + n) / 44100));
        tape.process(block, in);
        for (int16_t s : block)
            out.push_back(s / 32767.0);
    }
    out.resize(2 * kLength);
    return { out.begin() + kLength, out.end() };
}

// Level of one whole frequency over one second
static double level(const std::vector<double>& x, double hz)
{
    double re = 0, im = 0;
    for (int i = 0; i < kLength; i++)
    {
        re += x[i] * cos(2 * M_PI * hz * i / 44100);
        im += x[i] * sin(2 * M_PI * hz * i / 44100);
    }
    return 2 * sqrt(re * re + im * im) / kLength;
}
static double dB(double x) { return 20 * log10(x + 1e-9); }
static double gain(const Settings& s, double hz, double in) { return dB(level(play(s, hz, in), hz)) - in; }
static double mean(const std::vector<double>& x)
{
    double sum = 0;
    for (double s : x)
        sum += s;
    return sum / x.size();
}

// The biggest step from one sample to the next while something changes 20 times a second
static int biggestStep(std::function<void(int)> change)
{
    Tape tape;
    int32_t in[kBlock];
    int16_t out[kBlock];
    int last = 0, jump = 0;
    for (int b = 0; b < 900; b++)
    {
        if (b % 17 == 0)
            change(b / 17);
        for (int n = 0; n < kBlock; n++)
            in[n] = lround(8000 * sin(2 * M_PI * 100 * (b * kBlock + n) / 44100));
        tape.process(out, in);
        for (int16_t s : out)
        {
            if (b > 20)
                jump = std::max(jump, abs(s - last));
            last = s;
        }
    }
    return jump;
}

int main()
{
    const char* names[] = { "30 ips", "15 ips", "7.5 ips", "cassette" };
    double thirds[4], tops[4];
    for (int speed = 0; speed < 4; speed++)
    {
        const Settings s = machine(speed);
        printf("%s\n  harmonics of 1 kHz, 2nd and 3rd: ", names[speed]);
        double second = 0, third = 0, quiet = 0;
        for (double in : { -20, -12, -6, -2, 0 })
        {
            const auto y = play(s, 1000, in);
            const double one = level(y, 1000);
            const double h2 = 100 * level(y, 2000) / one, h3 = 100 * level(y, 3000) / one;
            printf("%+.0f dB: %.2f%% %.2f%%  ", in, h2, h3);
            if (in == -12)
                quiet = h3;
            if (in == -2)
            {
                second = h2, third = h3;
                printf("(average %.5f) ", mean(y));
                CHECK(fabs(mean(y)) < 0.0005);
            }
        }
        thirds[speed] = third;
        CHECK(second > 0.2 && second < third);
        if (speed == Tape::k15ips)
        {
            // 456 at +6: 3 % is 10 dB over the reference level, which is 12 dB below full scale
            CHECK(third > 2.6 && third < 3.5);
            CHECK(quiet > 0.2 && quiet < 0.45);
        }

        printf("  response at -30 dB  ");
        const double middle = gain(s, 1000, -30);
        for (double hz : { 20, 30, 40, 50, 60, 80, 100, 150, 300, 5000, 10000, 13000, 15000, 18000 })
            printf("%.0f: %+.1f  ", hz, gain(s, hz, -30) - middle);
        printf("\n");
        const auto response = [&](double hz) { return gain(s, hz, -30) - middle; };
        if (speed == Tape::k30ips)
        {
            // Endino, Studer A80: +1.5 dB at 100 Hz, -2.5 dB at 40 Hz
            CHECK(fabs(response(100) - 1.5) < 0.4 && fabs(response(40) + 2.5) < 0.5);
            CHECK(response(18000) > -2.5);
        }
        if (speed == Tape::k15ips)
        {
            CHECK(fabs(response(50) - 2) < 0.4 && fabs(response(30)) < 1);
            CHECK(response(15000) > -3.2 && response(5000) > -0.6);
        }
        if (speed == Tape::k7ips)
        {
            CHECK(response(27) > 1.2 && response(14) > -3);
            CHECK(fabs(response(13000) + 3) < 0.7);
        }
        if (speed == Tape::kCassette)
        {
            CHECK(response(75) > 1.2 && fabs(response(10500) + 3) < 0.7);
        }

        // How much a loud high tone is held back
        tops[speed] = gain(s, 10000, -2) - gain(s, 10000, -30);
        const auto y = play(s, 6000, -8);
        double worst = -200;
        for (int hz = 100; hz < 20000; hz += 100)
            if (hz % 6000)
                worst = fmax(worst, dB(level(y, hz)) - dB(level(y, 6000)));
        printf("  10 kHz at -2 dB gives way by %.1f dB, false tones at 6 kHz %.0f dB\n", tops[speed], worst);
        CHECK(worst < -50);

        printf("  loudness  ");
        bool isEven = true;
        for (int drive : { 1, 10, 25, 50, 60, 75, 90, 100 })
        {
            const double g = gain(machine(speed, drive), 1000, -9);
            printf("%d: %+.1f  ", drive, g);
            isEven = isEven && g > -2.1 && g < -0.9;
        }
        printf("\n");
        CHECK(isEven);
    }
    CHECK(thirds[0] < thirds[1] && thirds[1] < thirds[2] && thirds[2] < thirds[3]);
    CHECK(tops[0] > tops[1] && tops[1] > tops[2] && tops[2] > tops[3]);

    printf("Mix\n");
    {
        double worst = 0, noTape = 0;
        for (int speed = 0; speed < 4; speed++)
            for (double hz : { 25, 50, 100, 1000, 3000, 6000, 9000, 12000, 15000, 18000, 20000 })
            {
                Settings s = machine(speed);
                const double wet = gain(s, hz, -30);
                s.mix = 0;
                const double dry = gain(s, hz, -30);
                s.mix = 50;
                const double half = gain(s, hz, -30);
                // Without a common delay there would be holes far below both.
                worst = fmax(worst, fmax(fmin(wet, dry) - half, half - fmax(wet, dry)));
                if (hz < 19000)
                    noTape = fmax(noTape, fabs(dry));
            }
        printf("  half way is outside the two by %.2f dB at most, 0 %% by %.2f dB\n", worst, noTape);
        CHECK(worst < 0.5 && noTape < 0.3);
        Settings s = machine(Tape::k15ips, 100);
        s.mix = 0;
        CHECK(level(play(s, 1000, -2), 3000) < 1e-4);
    }

    printf("Bump, Tone and Output\n");
    {
        Settings s = machine(Tape::k15ips);
        s.bump = 0;
        printf("  bump at 0:   30 Hz %+.1f, 50 Hz %+.1f\n", gain(s, 30, -30) - gain(s, 1000, -30), gain(s, 50, -30) - gain(s, 1000, -30));
        CHECK(fabs(gain(s, 30, -30) - gain(s, 1000, -30)) < 0.3 && fabs(gain(s, 50, -30) - gain(s, 1000, -30)) < 0.3);
        CHECK(fabs(mean(play(s, 100, -2))) < 0.0005);
        for (int speed = 0; speed < 4; speed++)
        {
            Settings most = machine(speed);
            most.bump = 100;
            double top = -99;
            for (double hz = 20; hz < 200; hz += 5)
                top = fmax(top, gain(most, hz, -30) - gain(most, 1000, -30));
            printf("  bump at 100, %s: %+.1f dB\n", names[speed], top);
            CHECK(top > 3 && top < 7);
        }
        s = machine(Tape::k15ips);
        const double low = gain(s, 100, -30), high = gain(s, 8000, -30), middle = gain(s, 1000, -30);
        s.tone = 50;
        printf("  tone at +50: %+.1f, %+.1f, %+.1f dB at 100, 1000 and 8000 Hz\n", gain(s, 100, -30) - low, gain(s, 1000, -30) - middle, gain(s, 8000, -30) - high);
        CHECK(fabs(gain(s, 1000, -30) - middle) < 0.5);
        CHECK(gain(s, 100, -30) - low < -3 && gain(s, 8000, -30) - high > 4.5);
        s.tone = -50;
        printf("  tone at -50: %+.1f, %+.1f, %+.1f dB\n", gain(s, 100, -30) - low, gain(s, 1000, -30) - middle, gain(s, 8000, -30) - high);
        CHECK(gain(s, 100, -30) - low > 3 && gain(s, 8000, -30) - high < -4.5);
        s = machine(Tape::k15ips);
        s.output = -12;
        CHECK(fabs(gain(s, 1000, -9) - gain(machine(Tape::k15ips), 1000, -9) + 12) < 0.05);
        s.output = 12;
        double peak = 0;
        for (double x : play(s, 100, 0))
            peak = fmax(peak, fabs(x));
        CHECK(peak > 0.99 && peak <= 1.0001); // stops at full scale and does not fold over
    }

    printf("The sound of a project from build 9\n");
    {
        int furthest = 0;
        for (int i = 0; i < kBuild9Cases; i++)
        {
            Tape tape;
            Settings s;
            setBuild9Case(s, i);
            Tape::set(s);
            int16_t now[kBuild9Samples];
            playBuild9Case(tape, i, now);
            for (int k = 0; k < kBuild9Samples; k++)
                furthest = std::max(furthest, abs(now[k] - kBuild9Sound[i][k]));
        }
        printf("  biggest difference %d\n", furthest);
        CHECK(furthest <= 1); // the last bit, for other compilers
    }

    printf("Type, bias, shelves and link\n");
    {
        const Settings start = machine(Tape::k15ips);
        const auto difference = [&](const Settings& s, double hz) { return gain(s, hz, -24) - gain(start, hz, -24); };
        const auto third = [&](const Settings& s) {
            const auto y = play(s, 1000, -6);
            return level(y, 3000) / level(y, 1000);
        };
        Settings s = start;
        s.type = Tape::k900;
        printf("  900: %.2f of the third harmonic\n", third(s) / third(start));
        CHECK(third(s) < 0.7 * third(start) && fabs(difference(s, 1000)) < 0.3);
        for (bool isPre : { false, true })
            for (int by : { -10, 10 })
            {
                s = start;
                s.isPre = isPre;
                s.low = by;
                CHECK(fabs(difference(s, 60) - 0.7 * by) < 1 && fabs(difference(s, 5000)) < 0.6);
                s.low = 0;
                s.high = by;
                CHECK(fabs(difference(s, 10000) - 0.7 * by) < 1.5 && fabs(difference(s, 100)) < 0.3);
            }
        s = start;
        s.low = 10;
        const auto thirdOfBass = [](const Settings& s) {
            const auto y = play(s, 100, -12);
            return level(y, 300) / level(y, 100);
        };
        const double after = thirdOfBass(s);
        s.isPre = true;
        printf("  more low before the tape: %.1f times the harmonics of after\n", thirdOfBass(s) / after);
        CHECK(thirdOfBass(s) > 2 * after);
        s = start;
        s.loBias = 10;
        const double driven = difference(s, 40);
        CHECK(driven > 2 && driven < 4 && fabs(difference(s, 1000)) < 0.3);
        s.drive = 1;
        Settings quiet = start;
        quiet.drive = 1;
        CHECK(gain(s, 40, -24) - gain(quiet, 40, -24) < 1.2);
        s = start;
        s.hiBias = 10;
        CHECK(difference(s, 10000) > 1.5 && third(s) > third(start));
        s.hiBias = -10;
        CHECK(difference(s, 10000) < -0.5 && third(s) < third(start));
        s = machine(Tape::k15ips, 75);
        const double linked = gain(s, 1000, -24);
        s.isLinked = false;
        CHECK(fabs(gain(s, 1000, -24) - linked - 5) < 0.05);
    }

    printf("Hiss\n");
    {
        double last = -200;
        for (int speed = 0; speed < 4; speed++)
        {
            Settings s = machine(speed);
            s.hiss = 50;
            Tape left, right;
            Tape::set(s);
            int32_t in[kBlock] = { 1 };
            int16_t a[kBlock], b[kBlock];
            double power = 0, both = 0;
            int count = 0;
            for (int i = 0; i < 700; i++, in[0] = 0)
            {
                left.process(a, in);
                right.process(b, in);
                if (i > 50)
                    for (int n = 0; n < kBlock; n++, count++)
                        power += a[n] * a[n], both += a[n] * b[n];
            }
            const double rms = 10 * log10(power / count) - 20 * log10(32768 / sqrt(2));
            printf("  %s: %.0f dB, left and right %.2f alike\n", names[speed], rms, both / power);
            CHECK(rms > last + 2 && fabs(both / power) < 0.05);
            last = rms;
            int blocks = 700;
            while (left.isRinging() && blocks < 5000)
                left.process(a, in), blocks++;
            printf("  gone %.1f s after the sound, the last block between %d and %d\n", blocks * 128 / 44100.0, a[0], a[127]);
            CHECK(blocks > 1300 && blocks < 2000 && abs(a[127]) <= 1);
        }
    }

    printf("Silence\n");
    {
        Tape tape;
        Tape::set(machine(Tape::k7ips));
        int32_t in[kBlock] = {};
        int16_t out[kBlock];
        bool isSilent = true;
        for (int b = 0; b < 200; b++)
        {
            tape.process(out, in);
            for (int16_t s : out)
                isSilent = isSilent && s == 0;
        }
        CHECK(isSilent && !tape.isRinging());
        for (int32_t& s : in)
            s = 20000;
        tape.process(out, in);
        CHECK(tape.isRinging());
        for (int32_t& s : in)
            s = 0;
        int blocks = 0, before = 0;
        while (tape.isRinging() && blocks < 1000)
        {
            before = out[127];
            tape.process(out, in);
            blocks++;
        }
        printf("  rings for %d blocks, last sample %d\n", blocks, before);
        CHECK(blocks <= 100 && abs(before) <= 1);
        // New settings in the silence are there from the first sample on.
        Tape::set(machine(Tape::k15ips, 100));
        in[0] = 1000;
        tape.process(out, in);
        CHECK(tape.isOn());
        Tape::set(machine(Tape::k15ips, 0));
        for (int b = 0; b < 100; b++)
            tape.process(out, in);
        CHECK(!tape.isOn() && !tape.isRinging() && out[0] == 1000);
    }

    printf("Changes while it plays: biggest step, a clean tone has 114\n");
    {
        const Settings start = machine(Tape::k15ips);
        const struct
        {
            const char* name;
            std::function<void(Settings&, int)> change;
        } knobs[] = {
            { "drive", [](Settings& s, int i) { s.drive = i % 2 ? 100 : 1; } },
            { "on and off", [](Settings& s, int i) { s.drive = i % 2 ? 60 : 0; } },
            { "speed", [](Settings& s, int i) { s.speed = i % 4; } },
            { "bump", [](Settings& s, int i) { s.bump = i % 2 ? 100 : 0; } },
            { "tone", [](Settings& s, int i) { s.tone = i % 2 ? 50 : -50; } },
            { "mix", [](Settings& s, int i) { s.mix = i % 2 ? 100 : 0; } },
            { "output", [](Settings& s, int i) { s.output = i % 2 ? 6 : -12; } },
            { "low", [](Settings& s, int i) { s.low = i % 2 ? 10 : -10; } },
            { "high before", [](Settings& s, int i) { s.high = i % 2 ? 10 : -10, s.isPre = true; } },
            { "before and after", [](Settings& s, int i) { s.low = 10, s.isPre = i % 2; } },
            { "low bias", [](Settings& s, int i) { s.loBias = i % 2 ? 10 : -10; } },
            { "high bias", [](Settings& s, int i) { s.hiBias = i % 2 ? 10 : -10; } },
            { "link", [](Settings& s, int i) { s.drive = 30, s.isLinked = i % 2; } },
        };
        for (const auto& knob : knobs)
        {
            const int step = biggestStep([&](int i) {
                Settings s = start;
                knob.change(s, i);
                Tape::set(s);
            });
            printf("  %s: %d\n", knob.name, step);
            CHECK(step < 900);
        }
    }

    printf("Wobble\n");
    {
        using Wobble = TapeTransport::Wobble;
        struct Result { double low = 9, high = 0, average = 0, rms = 0, step = 0; std::vector<double> cents; };
        const auto measure = [](const Wobble& wobble) {
            TapeTransport::setWobble(wobble);
            for (int b = 0; b < 1000; b++)
                TapeTransport::nextBlock();
            Result r;
            double before = 0;
            const int blocks = 200 * 344;
            for (int b = 0; b < blocks; b++)
            {
                TapeTransport::nextBlock();
                const double w = TapeTransport::getWobble(), cents = 1200 * log2(w);
                r.low = fmin(r.low, w), r.high = fmax(r.high, w), r.average += cents / blocks;
                r.rms += (w - 1) * (w - 1) / blocks;
                if (b > 0)
                    r.step = fmax(r.step, fabs(cents - before));
                before = cents;
                r.cents.push_back(cents);
            }
            r.rms = 100 * sqrt(r.rms);
            return r;
        };
        // How strong one speed is among all of them, in cents
        const auto at = [](const Result& r, double hz) {
            double re = 0, im = 0;
            for (size_t b = 0; b < r.cents.size(); b++)
            {
                re += r.cents[b] * cos(2 * M_PI * hz * b * 128 / 44100);
                im += r.cents[b] * sin(2 * M_PI * hz * b * 128 / 44100);
            }
            return 2 * sqrt(re * re + im * im) / r.cents.size();
        };

        measure({ 0 });
        CHECK(TapeTransport::getWobble() == 1.0f);
        for (int amount : { 10, 25, 50, 75, 100 })
        {
            const Result r = measure({ (uint8_t)amount });
            printf("  %d: %.3f%% rms, %+.1f to %+.1f cents, average %+.2f\n", amount, r.rms, 1200 * log2(r.low), 1200 * log2(r.high), r.average);
            CHECK(fabs(r.average) < 0.6);
            if (amount == 25)
                CHECK(r.rms > 0.02 && r.rms < 0.06); // a studio machine: 0.04 to 0.06 %
            if (amount == 50)
                CHECK(r.rms > 0.1 && r.rms < 0.25); // a cassette deck
            if (amount == 100)
                CHECK(r.high > 1.008 && r.high < 1.03 && r.low > 0.97);
        }
        Result r = measure({ 100, 100, 50, 0, 0 }); // only wow
        printf("  only wow: %.1f cents at 0.55 Hz, %.2f at 6.1 Hz\n", at(r, 0.55), at(r, 6.1));
        CHECK(at(r, 0.55) > 20 && at(r, 6.1) < 0.1);
        r = measure({ 100, 0, 50, 100, 0 }); // only flutter
        printf("  only flutter: %.2f cents at 0.55 Hz, %.1f at 6.1 Hz\n", at(r, 0.55), at(r, 6.1));
        CHECK(at(r, 6.1) > 4 && at(r, 0.55) < 0.1);
        r = measure({ 100, 100, 100, 0, 0 });
        printf("  fastest wow: %.2f cents from block to block\n", r.step);
        CHECK(at(r, 4.4) > 20 && r.step < 3);
        r = measure({ 100, 0, 50, 0, 0 });
        CHECK(r.high - r.low < 1e-6);
        r = measure({ 100, 100, 100, 100, 100 }); // all of it
        printf("  all of it: %+.0f to %+.0f cents\n", 1200 * log2(r.low), 1200 * log2(r.high));
        CHECK(r.low > 0.93 && r.high < 1.07);

        // A knob in motion: the pitch follows without jumps
        double step = 0, before = TapeTransport::getWobble();
        for (int b = 0; b < 4000; b++)
        {
            if (b % 10 == 0)
                TapeTransport::setWobble({ (uint8_t)(b / 10 % 2 ? 100 : 0), 100, (uint8_t)(b / 10 % 100), 100, 100 });
            TapeTransport::nextBlock();
            const double now = TapeTransport::getWobble();
            step = fmax(step, fabs(1200 * log2(now / before)));
            before = now;
        }
        printf("  biggest step while the knobs jump: %.1f cents\n", step);
        CHECK(step < 8);
        TapeTransport::setWobble({ 0 });
        for (int b = 0; b < 400; b++)
            TapeTransport::nextBlock();
        CHECK(TapeTransport::getWobble() == 1.0f);
    }

    printf("Switched on and off, with the shelves before the tape\n");
    {
        Tape tape;
        Tape::Settings settings;
        settings.isPre = true, settings.low = 6, settings.high = 4;
        int32_t sound[AUDIO_BLOCK_SAMPLES];
        int16_t out[AUDIO_BLOCK_SAMPLES];
        int peak = 0, n = 0;
        for (int b = 0; b < 2000; b++)
        {
            settings.drive = b / 50 % 2 ? 50 : 0;
            if (b % 50 == 0) Tape::set(settings);
            for (int32_t& x : sound) x = 3000 * sin(2 * M_PI * 220 * n++ / 44100);
            tape.process(out, sound);
            for (int x : out) peak = std::max(peak, abs(x));
        }
        printf("  3000 goes in, %d comes out\n", peak);
        CHECK(peak < 4500);
    }

    printf("Varispeed and tape stop\n");
    {
        TapeTransport voice;
        CHECK(!voice.isMoving());
        voice.setVarispeed(-12);
        for (int b = 0; b < 60; b++)
            voice.next();
        CHECK(fabs(voice.next() - 0.5) < 1e-4);
        voice.setVarispeed(0);
        for (int b = 0; b < 60; b++)
            voice.next();
        CHECK(!voice.isMoving());
        voice.setStop(0.6f);
        int count = 0;
        while (voice.next() > 0.003f && count < 2000)
            count++;
        printf("  stops after %.2f s\n", count * 128 / 44100.0);
        CHECK(fabs(count * 128 / 44100.0 - 0.6) < 0.02 && voice.getGain() == 0);
        voice.setStop(0);
        for (int b = 0; b < 100; b++)
            voice.next();
        CHECK(!voice.isMoving() && voice.getGain() == 1);
    }

    printf("A record\n");
    {
        TapeTransport voice, other;
        const double turns[] = { 33.333, 45, 78 }, sizes[] = { 8, 22, 60 };
        for (int setting = 1; setting <= 9; setting++)
        {
            voice.setRecord(setting);
            double low = 0, high = 0, step = 0, before = 0, average = 0;
            std::vector<double> cents;
            for (int b = 0; b < 12000; b++)
            {
                TapeTransport::nextBlock();
                const double c = 1200 * log2(voice.next());
                if (b > 500) low = std::min(low, c), high = std::max(high, c), step = std::max(step, fabs(c - before)), cents.push_back(c);
                before = c;
            }
            // How often it goes round: like itself after one turn, and not after half of one
            const int turn = lround(60 / turns[(setting - 1) / 3] * 44100 / 128);
            double same = 0, half = 0, all = 0;
            for (size_t i = 0; i + turn < cents.size(); i++) same += cents[i] * cents[i + turn], half += cents[i] * cents[i + turn / 2], all += cents[i] * cents[i];
            const int whole = cents.size() / turn * turn;
            for (int i = 0; i < whole; i++) average += cents[i] / whole;
            printf("  %d: %.1f to +%.1f cents, %.2f from block to block\n", setting, low, high, step);
            const double size = sizes[(setting - 1) % 3];
            if (same < 0.95 * all || half > 0 || high < 0.75 * size || high > 1.3 * size || -low < 0.75 * size || -low > 1.3 * size || fabs(average) > 1) failures++, printf("  FAIL\n");
        }
        other.setRecord(9);
        for (int b = 0; b < 1000; b++) TapeTransport::nextBlock(), voice.next(), other.next();
        TapeTransport::nextBlock();
        CHECK(fabs(voice.next() - other.next()) < 1e-6); // together, whenever they began
        voice.setRecord(0), other.setRecord(0);
        double step = 0, before = voice.next();
        for (int b = 0; b < 1000; b++)
        {
            TapeTransport::nextBlock();
            const double now = voice.next();
            other.next();
            step = std::max(step, fabs(1200 * log2(now / before))), before = now;
        }
        CHECK(step < 3 && !voice.isMoving() && voice.next() == 1.0f);
        voice.setRecord(99), voice.setRecord(-3);
        CHECK(!voice.isMoving());
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
