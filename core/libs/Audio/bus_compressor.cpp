#include "bus_compressor.h"
#include "util_math.h"
#include <cmath>

// A multiplication and an addition take two cycles here, and both in one take three.
#pragma GCC optimize("fp-contract=off")

// Volts, ohms, microamps, microfarads and seconds of the drawings 82E26 and 82E27. Two things are not
// as drawn, and both are within what the parts are allowed to be off: the capacitors are 20 % larger
// and the attack resistors 5 %, as in the unit that was measured for DAFx 2026 (Thompson, Heilemann).
namespace
{
constexpr double kRate = AUDIO_SAMPLE_RATE_EXACT;

// The diodes, I = Is (exp(V / n Vt) - 1). All voltages below are in units of n Vt.
constexpr double kDiode = 1.84 * 0.025852;       // V
constexpr double kDiodeCurrent = 2.5e-3;         // uA
constexpr double kOtherDiode = 1.3 * 0.025852;   // the one that bends 2:1
constexpr double kOtherDiodeCurrent = 1.0;

// The control inputs of the amplifiers: 20 dB for each volt, of which 83.2 of 183.2 arrives
constexpr double kDecibels = 20.0 * 83.2 / 183.2 * kDiode;
constexpr float kOctaves = (float)(kDecibels / 6.0205999);

constexpr double kAttackOhms[BusCompressor::kAttacks] = { 820, 2700, 8200, 27000, 82000, 270000 };
constexpr double kReleaseOhms[BusCompressor::kReleases - 1] = { 180e3, 270e3, 560e3, 1200e3 };
constexpr double kInputOhms = 3.3e6;
constexpr double kCapacitor = 0.47e-6 * 1.2; // farad
constexpr double kAutoCapacitor = 6.8e-6 * 1.2, kAutoOhms1 = 91e3, kAutoOhms2 = 750e3;

constexpr float kLowCutHertz[BusCompressor::kLowCuts] = { 0, 30, 60, 105, 125, 185 };

// The harmonics at full scale, each: 0.11 % together was measured on SSL's own cards with the dbx 202C,
// whose trimmers leave the second as high as the third. Later Blackmer cells have 4.5 times as much at
// 15 dB of reduction (THAT 2181, 0.004 and 0.018 %). More than kMostColour would fold the wave over.
constexpr float kColourSizes[BusCompressor::kColours] = { 0, 0.00078f, 0.00234f, 0.0078f, 0.0234f };
constexpr float kColourPerUnit = (float)(3.5 / 15.0 * kDecibels);
constexpr float kMostColour = 0.034f;
constexpr float kMostIn = 1.4f; // from here on it does not grow any more

// How much of a step is worked out with the voltage at its end: a half is the most exact, and a little
// more keeps it from swinging around the right one.
constexpr float kAhead = 0.6f;

// The meter of the original is a 1 mA movement, straight on this voltage: linear, 20 dB at its end. How it
// moves is not written down, so it does as the standard of such meters has it (ANSI C16.5): 99 % of the
// way after 300 ms, and 1 to 1.5 % too far.
constexpr float kNeedleDamping = 0.8127f;
constexpr float kNeedleTurn = (float)(13.513 * AUDIO_BLOCK_SAMPLES / kRate); // radians for each block

// The gain follows the voltage through 100 nF and 227 ohms.
constexpr float kFollow = 0.6318f;

// What the detector asks for
//
// Its current goes into a network of resistors and, at 2:1, a diode. The voltage out of it charges the
// capacitor through a second diode and the resistor of the attack. The table has the voltage, with
// the drop of the diodes, so that the charging current is omega(table - voltage of the capacitor).
constexpr int kDriveSteps = 256;
constexpr double kLimitVolts = 15.0;
struct Network
{
    double source;  // uA that it takes before anything happens
    double siemens; // uS between the output and the input of the amplifier
    double load;    // uS at the output altogether
    double offset;  // uA into the output from the supplies
};
constexpr Network kNetworks[3] = {
    { 12 / 3.9, 1 + 1 / 0.27, 0, 0 },
    { 12 / 1.8, 1 + 1 / 0.51, 1 + 1 / 0.51 + 1 / 4.17 + 1 / 0.688, 12 / 0.688 - 12 / 4.17 },
    { 12 / 1.2, 1, 1 + 1 / 2.31 + 1 / 4.17 + 1 / 0.688, 12 / 0.688 - 12 / 4.17 - 12 / 2.31 },
};
constexpr double getEnd(int ratio) // of the table, uA
{
    return kNetworks[ratio].source + kLimitVolts * kNetworks[ratio].siemens;
}

struct Drive
{
    float value[3][kDriveSteps + 1];
};
constexpr Drive makeDrive()
{
    Drive table {};
    for (int ratio = 0; ratio < 3; ratio++)
    {
        const Network& n = kNetworks[ratio];
        for (int i = 0; i <= kDriveSteps; i++)
        {
            const double in = getEnd(ratio) * i / kDriveSteps;
            double volts = (in - n.source) / n.siemens, current = volts * n.load + n.offset;
            if (ratio == 0)
            {
                // The second diode leads from the input into a corner between 68k, 68k and 620k. It
                // takes more the louder it gets. Halved until the current fits.
                constexpr double kCorner = 1 / 0.068 + 1 / 0.62;
                double least = 0, most = in;
                double corner = 0;
                for (int k = 0; k < 60; k++)
                {
                    const double through = 0.5 * (least + most);
                    volts = (in - n.source - through) / n.siemens;
                    corner = (through - volts / 0.068 + 12 / 0.62) / kCorner;
                    const double wanted = corner < 0 ? kOtherDiodeCurrent * (__builtin_exp(-corner / kOtherDiode) - 1) : 0;
                    (wanted > through ? least : most) = through;
                }
                current = volts * n.siemens + (volts + corner) / 0.068;
            }
            volts = volts > kLimitVolts ? kLimitVolts : volts;
            current = current < 0.1 ? 0.1 : current;
            // The first diode drops as much as it has to for the current out of the network.
            table.value[ratio][i] = (float)(volts / kDiode + __builtin_log(current / kDiodeCurrent + 1));
        }
    }
    return table;
}
constexpr Drive kDrive = makeDrive();

// A diode and a resistor in a row: w + ln(w) = x. Fine at first, and then hardly bent at all
constexpr int kFineSteps = 256, kCoarseSteps = 192;
constexpr float kFirst = -8.0f, kMiddle = 24.0f, kFinePerUnit = 8.0f, kCoarsePerUnit = 0.5f;
struct Omega
{
    float fine[kFineSteps + 1], coarse[kCoarseSteps + 1];
};
constexpr double solveOmega(double x)
{
    double w = x > 1 ? x : __builtin_exp(x);
    for (int i = 0; i < 20; i++)
    {
        w -= (w + __builtin_log(w) - x) * w / (w + 1);
    }
    return w;
}
constexpr Omega makeOmega()
{
    Omega table {};
    for (int i = 0; i <= kFineSteps; i++)
    {
        table.fine[i] = (float)solveOmega(kFirst + i / kFinePerUnit);
    }
    for (int i = 0; i <= kCoarseSteps; i++)
    {
        table.coarse[i] = (float)solveOmega(kMiddle + i / kCoarsePerUnit);
    }
    return table;
}
constexpr Omega kOmega = makeOmega();

__attribute__((always_inline)) inline float lookUp(const float* table, float place)
{
    const int32_t whole = (int32_t)place;
    const float at = table[whole];
    return at + (place - whole) * (table[whole + 1] - at);
}

// 2 to the power of -x, for x from 0 to 100. The voltage stops at 15 V, which is 23 here.
__attribute__((always_inline)) inline float halve(float x)
{
    const int32_t whole = (int32_t)x;
    const float part = x - whole;
    // Exact at both ends, and within 0.0004 dB in between
    const float y = 1.0f + part * (-0.6931219f + part * (0.2399075f + part * (-0.0541870f + part * 0.0074014f)));
    // memcpy itself would be a real call for each sample.
    const uint32_t bits = (uint32_t)(127 - whole) << 23;
    float scale;
    __builtin_memcpy(&scale, &bits, sizeof scale);
    return y * scale;
}
} // namespace

void BusCompressor::set(const Settings& settings)
{
    const uint8_t next = current ^ 1;
    Goal& goal = goals[next];
    goal = goals[current]; // while it fades out it goes on as it was
    goal.isOn = settings.ratio != kOff;
    if (goal.isOn)
    {
        const int ratio = clamp<int>(settings.ratio, k2to1, k10to1) - 1;
        goal.drive = kDrive.value[ratio];
        goal.perMicroamp = (float)(kDriveSteps / getEnd(ratio));
        goal.level = (float)(kNetworks[1].source / 32768.0) * powf(10.0f, -0.05f * settings.threshold);
        goal.pole = 1.0f - expf(-6.2831853f * kLowCutHertz[clamp<int>(settings.lowCut, 0, kLowCuts - 1)] / (float)kRate);

        const double attack = kAttackOhms[clamp<int>(settings.attack, 0, kAttacks - 1)] * 1.05;
        // What each capacitor does in one sample, for a current of n Vt / attack
        const int release = clamp<int>(settings.release, 0, kReleases - 1);
        const bool isAuto = release == kReleases - 1;
        goal.isAuto = isAuto;
        goal.colour = clamp<int>(settings.colour, 0, kColours - 1);
        const double ohms1 = isAuto ? kAutoOhms1 : 1 / (1 / kReleaseOhms[release] + 1 / kInputOhms);
        const double step1 = 1 / (kRate * kCapacitor), step2 = 1 / (kRate * kAutoCapacitor);
        const double keep1 = 1 / (1 + step1 / ohms1), keep2 = isAuto ? 1 / (1 + step2 / kAutoOhms2) : 0;
        const double charge1 = step1 / attack * keep1, charge2 = isAuto ? step2 / attack * keep2 : 0;
        goal.resistance = logf((float)(kDiodeCurrent * 1e-6 * attack / kDiode));
        goal.keep1 = (float)keep1;
        goal.keep2 = (float)keep2;
        goal.leak1 = isAuto ? (float)(step1 / kInputOhms) : 0.0f;
        goal.leak2 = isAuto ? (float)(step2 / kInputOhms) : 0.0f;
        goal.charge = (float)(charge1 + charge2);
        goal.share1 = (float)(charge1 / (charge1 + charge2));
        goal.share2 = (float)(charge2 / (charge1 + charge2));
        goal.rest1 = powf(goal.keep1 - goal.leak1, AUDIO_BLOCK_SAMPLES);
        goal.rest2 = isAuto ? expf((float)(-AUDIO_BLOCK_SAMPLES * step2 * (1 / kAutoOhms2 + 1 / kInputOhms))) : 0.0f;

        const float mix = clamp<int>(settings.mix, 0, 100) * 0.01f;
        goal.dry = 1.0f - mix;
        goal.wet = mix * powf(10.0f, 0.025f * settings.makeUp);
    }
    else
    {
        goal.dry = 1.0f;
        goal.wet = 0.0f;
    }
    // The audio interrupt may come at any time from here on.
    asm volatile("" ::: "memory");
    current = next;
}

float BusCompressor::getReduction() const
{
    return average * (float)kDecibels;
}

// It rectifies, and its own weight makes the average. Only while the screen shows it
void BusCompressor::measure(const int32_t* left, const int32_t* right)
{
    // Of the average of a tone (2 / pi of its peak) at -14 dB full scale, and +3 dB to the end
    constexpr float kEnd = 32768.0f * 0.1995262f * 0.6366198f * 1.4125375f;
    int32_t sum = 0;
    const int32_t* const end = left + AUDIO_BLOCK_SAMPLES;
    do
    {
        sum += (abs(*left) + abs(*right++)) >> 4; // room for 24 dB over full scale
    } while (++left < end);
    moveNeedle(sum * (16.0f / (2 * AUDIO_BLOCK_SAMPLES) / kEnd));
}

AUDIO_CORE_RAM void BusCompressor::moveNeedle(float to)
{
    constexpr float kStop = 1.3f; // what it is turned with has an end as well
    to = to < kStop ? to : kStop;
    needleSpeed += kNeedleTurn * (kNeedleTurn * (to - needle) - 2.0f * kNeedleDamping * needleSpeed);
    needle = needle + needleSpeed;
}

AUDIO_CORE_RAM void BusCompressor::rest()
{
    if (!isActive)
    {
        return;
    }
    const Goal& goal = goals[current];
    volts1 *= goal.rest1;
    volts2 *= goal.rest2;
    gain = halve(kOctaves * (volts1 + volts2));
    audioGain = gain;
    average = volts1 + volts2;
    moveNeedle(meter == kReductionMeter ? average * (float)(kDecibels / kMostDecibels) : 0.0f);
    low[0] = low[1] = 0.0f;
    previous[0] = previous[1] = offset[0] = offset[1] = 0.0f;
    level = goal.level;
    dry = goal.dry;
    wet = goal.wet;
    isActive = goal.isOn;
}

template<bool hasLowCut, bool isAuto>
__attribute__((always_inline)) inline void BusCompressor::compress(const Goal& goal, int32_t* left, int32_t* right)
{
    // Levels glide from block to block.
    constexpr float kPart = 0.3f, kClose = 1e-4f;
    const auto getStep = [](float now, float to)
    {
        const float way = to - now;
        return (fabsf(way) < kClose * (fabsf(to) + 0.01f) ? way : kPart * way) * (1.0f / AUDIO_BLOCK_SAMPLES);
    };
    const float levelStep = getStep(level, goal.level);
    const float dryStep = getStep(dry, goal.dry), wetStep = getStep(wet, goal.wet);
    float levelNow = level, dryNow = dry, wetNow = wet;

    const float* const table = goal.drive;
    const float perMicroamp = goal.perMicroamp, resistance = goal.resistance, pole = goal.pole;
    const float keep1 = goal.keep1, keep2 = goal.keep2, leak1 = goal.leak1, leak2 = goal.leak2;
    const float charge = goal.charge, share1 = goal.share1, share2 = goal.share2;
    float v1 = volts1, v2 = volts2, g = gain, out = audioGain;
    float lowLeft = low[0], lowRight = low[1], sum = 0.0f;

    int32_t* const end = left + AUDIO_BLOCK_SAMPLES;
    do
    {
        int32_t a = *left, b = *right;
        const float l = (float)a, r = (float)b;

        // The louder side, with the gain that it has already
        if constexpr (hasLowCut)
        {
            lowLeft += pole * (l - lowLeft);
            lowRight += pole * (r - lowRight);
            a = (int32_t)(l - lowLeft);
            b = (int32_t)(r - lowRight);
        }
        // One half of the wave is rectified 2.8 % louder.
        a = a > 0 ? a + (a >> 5) - (a >> 8) : -a;
        b = b > 0 ? b + (b >> 5) - (b >> 8) : -b;
        const float current = (float)(a > b ? a : b) * levelNow * g;
        levelNow += levelStep;

        const float v = isAuto ? v1 + v2 : v1;
        const float place = current * perMicroamp;
        float drive = table[kDriveSteps], slope = 0.0f;
        if (place < (float)kDriveSteps)
        {
            const int32_t whole = (int32_t)place;
            slope = table[whole + 1] - table[whole];
            drive = table[whole] + (place - whole) * slope;
        }
        const float x = drive + resistance - v;
        const float kept1 = isAuto ? keep1 * v1 - leak1 * v : keep1 * v1;
        const float kept2 = isAuto ? keep2 * v2 - leak2 * v : 0.0f;
        if (x > kFirst)
        {
            // The charge holds back as it rises: the capacitor does, and so does the detector, which
            // hears the lower gain.
            const float back = kAhead + slope * place * (kAhead * 0.6931472f * kOctaves);
            float w;
            if (x < kMiddle)
            {
                w = lookUp(kOmega.fine, (x - kFirst) * kFinePerUnit);
            }
            else
            {
                const float far = (x - kMiddle) * kCoarsePerUnit;
                w = far < (float)kCoarseSteps ? lookUp(kOmega.coarse, far) : kOmega.coarse[kCoarseSteps];
            }
            const float kept = isAuto ? kept1 + kept2 : kept1, one = 1.0f + w, pull = charge * w;
            const float added = pull * (one + back * (v - kept)) / (one + back * pull);
            if constexpr (isAuto)
            {
                v1 = kept1 + share1 * added;
                v2 = kept2 + share2 * added;
            }
            else
            {
                v1 = kept1 + added;
            }
        }
        else
        {
            v1 = kept1;
            if constexpr (isAuto)
            {
                v2 = kept2;
            }
        }
        const float now = isAuto ? v1 + v2 : v1;
        g = halve(kOctaves * now);
        out += kFollow * (g - out);
        sum += now;

        dryNow += dryStep;
        wetNow += wetStep;
        const float both = dryNow + wetNow * out;
        *left = (int32_t)(l * both);
        *right++ = (int32_t)(r * both);
    } while (++left < end);

    volts1 = v1;
    volts2 = v2;
    gain = g;
    audioGain = out;
    low[0] = lowLeft;
    low[1] = lowRight;
    average = sum * (1.0f / AUDIO_BLOCK_SAMPLES);
    level = levelNow;
    dry = dryNow;
    wet = wetNow;
}

// Ahead of the compressor, so the amplifier of the detector has it too, as in the circuit. What is dry
// stays clean: there is less of it here by the share of the dry.
void BusCompressor::addColour(const Goal& goal, int32_t* left, int32_t* right)
{
    float size = kColourSizes[goal.colour] * (1.0f + kColourPerUnit * (volts1 + volts2));
    size = size < kMostColour ? size : kMostColour;
    const float part = wet * audioGain;
    size *= part / (dry + part + 1e-9f);
    if (size == 0.0f && colour < 1e-7f)
    {
        colour = 0.0f;
        return;
    }
    const float step = 0.3f * (size - colour) * (1.0f / AUDIO_BLOCK_SAMPLES);

    int32_t* const sides[2] = { left, right };
    for (int side = 0; side < 2; side++)
    {
        float now = colour * 32768.0f, before = previous[side], mean = offset[side];
        int32_t* data = sides[side];
        int32_t* const end = data + AUDIO_BLOCK_SAMPLES;
        do
        {
            // Of the middle of two samples: the highest, which would fold down, make less of it.
            const float in = (float)*data * (1.0f / 65536.0f);
            float x = in + before;
            before = in;
            x = x > kMostIn ? kMostIn : x < -kMostIn ? -kMostIn : x;
            const float square = x * x;
            mean += 0.0007f * (square - mean); // 5 Hz: no direct current
            now += step * 32768.0f;
            *data += (int32_t)(now * (2.0f * (square - mean) - 4.0f * square * x));
        } while (++data < end);
        previous[side] = before;
        offset[side] = mean;
    }
    colour += step * AUDIO_BLOCK_SAMPLES;
}

AUDIO_CORE_RAM void BusCompressor::process(int32_t* left, int32_t* right)
{
    const Goal& goal = goals[current];
    bool isAtOnce = false;
    if (seenRestarts != restarts)
    {
        seenRestarts = restarts;
        isActive = false;
        isAtOnce = true;
    }
    if (!isActive)
    {
        if (!goal.isOn)
        {
            return;
        }
        isActive = true;
        volts1 = volts2 = 0.0f;
        needle = needleSpeed = 0.0f;
        gain = audioGain = 1.0f;
        low[0] = low[1] = 0.0f;
        previous[0] = previous[1] = offset[0] = offset[1] = colour = 0.0f;
        level = goal.level;
        dry = isAtOnce ? goal.dry : 1.0f;
        wet = isAtOnce ? goal.wet : 0.0f;
    }

    const uint8_t shown = meter;
    if (shown == kInputMeter)
    {
        measure(left, right);
    }
    addColour(goal, left, right);
    if (goal.pole != 0.0f)
    {
        goal.isAuto ? compress<true, true>(goal, left, right) : compress<true, false>(goal, left, right);
    }
    else
    {
        low[0] = low[1] = 0.0f;
        goal.isAuto ? compress<false, true>(goal, left, right) : compress<false, false>(goal, left, right);
    }
    if (shown == kOutputMeter)
    {
        measure(left, right);
    }
    else if (shown == kReductionMeter)
    {
        moveNeedle(average * (float)(kDecibels / kMostDecibels));
    }
    if (fabsf(goal.dry - dry) < 1e-5f && fabsf(goal.wet - wet) < 1e-5f)
    {
        dry = goal.dry;
        wet = goal.wet;
        isActive = goal.isOn;
    }
}
