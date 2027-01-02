#include "headphoneCurve.h"

#include <cmath>

namespace
{
enum Shape
{
    kBell,
    kLowShelf,
    kHighShelf
};

struct Filter
{
    Shape shape;
    double cosine, alpha; // of the frequency, and its sine / 2Q
    float gain;           // dB
};

// The one that takes the level down is the first.
constexpr Filter kCurve[HeadphoneCurve::kFilters] = {
    { kHighShelf, -0.138467619245374, 0.550203867497132, 5.5f }, // 12000 Hz, Q 0.9
    { kBell, 0.999552432283503, 0.024520873909343, -3.5f },      // 210 Hz, Q 0.61
    { kBell, 0.999923178018180, 0.002817064129753, -1.5f },      // 87 Hz, Q 2.2
    { kBell, 0.926916757346022, 0.148915478126736, -1.5f },      // 2700 Hz, Q 1.26
    { kBell, 0.747419595255035, 0.197723892115192, 6.0f },       // 5100 Hz, Q 1.68
    { kBell, 0.998123910163862, 0.037794013089287, 4.5f },       // 430 Hz, Q 0.81
    { kLowShelf, 0.999958427178467, 0.006704653314152, 6.0f },   // 64 Hz, Q 0.68
};
// dB: a little more than the highest place, which is not quite in proportion to the percentage
constexpr float kLevel = -6.2f, kSpare = -0.2f;

int toInt(double value) { return (int)(value < 0.0 ? value - 0.5 : value + 0.5); }
} // namespace

void HeadphoneCurve::makeFilter(int* coefs, int filter, int percent)
{
    const Filter& f = kCurve[filter];
    const float part = percent * 0.01f;
    const double a = powf(10.0f, f.gain * part / 40.0f);
    const double c = f.cosine;
    double b0, b1, b2, a0, a1, a2, atZero = 1.0; // the gain at 0 Hz

    // After Robert Bristow-Johnson's Audio EQ Cookbook
    if (f.shape == kBell)
    {
        b0 = 1.0 + f.alpha * a;
        b1 = a1 = -2.0 * c;
        b2 = 1.0 - f.alpha * a;
        a0 = 1.0 + f.alpha / a;
        a2 = 1.0 - f.alpha / a;
    }
    else
    {
        const double s = f.shape == kLowShelf ? 1.0 : -1.0;
        const double plus = a + 1.0, minus = (a - 1.0) * s;
        const double root = 2.0 * powf(10.0f, f.gain * part / 80.0f) * f.alpha;
        b0 = a * (plus - minus * c + root);
        b1 = 2.0 * a * (minus - plus * c);
        b2 = a * (plus - minus * c - root);
        a0 = plus + minus * c + root;
        a1 = -2.0 * (minus + plus * c);
        a2 = plus + minus * c - root;
        if (f.shape == kLowShelf)
        {
            atZero = a * a;
        }
    }
    if (filter == 0)
    {
        const double level = percent == 0 ? 1.0f : powf(10.0f, (kLevel * part + kSpare) / 20.0f);
        b0 *= level;
        b1 *= level;
        b2 *= level;
        atZero *= level;
    }

    const double scale = 262144.0 / a0;
    coefs[0] = toInt(b0 * scale);
    coefs[2] = toInt(b2 * scale);
    coefs[3] = toInt(-a1 * scale);
    coefs[4] = toInt(-a2 * scale);
    // For low frequencies the sum is a small difference of large numbers: what rounding did to one side
    // is made up for on the other, or the lows would be too loud or too quiet by up to 1 dB.
    coefs[1] = toInt(atZero * (262144 - coefs[3] - coefs[4])) - coefs[0] - coefs[2];
}
