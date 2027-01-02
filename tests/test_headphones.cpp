// The curve for the headphones, as the filters in the codec play it, and who has its only equaliser
#include "MasterEnhancer/headphoneCurve.h"
#include "MasterEnhancer/mtFiveBandsGraphicEqualizer.h"
#include "Platform.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

// b0 + b1/z + b2/zz over 1 - a1/z - a2/zz, all stored as halves
static double response(const int* c, double hz)
{
    const std::complex<double> z = std::polar(1.0, -2 * M_PI * hz / 44100);
    const double k = 1.0 / 262144;
    return 20 * log10(std::abs((c[0] * k + c[1] * k * z + c[2] * k * z * z) / (1.0 - c[3] * k * z - c[4] * k * z * z)));
}
// An analogue of it, made by another way: the published settings
static double wanted(double hz)
{
    struct { int kind; double f, q, g; } const t[] = { { 1, 64, .68, 6 }, { 0, 87, 2.2, -1.5 }, { 0, 210, .61, -3.5 }, { 0, 430, .81, 4.5 }, { 0, 2700, 1.26, -1.5 }, { 0, 5100, 1.68, 6 }, { 2, 12000, .9, 5.5 } };
    double sum = -6.4;
    for (auto& e : t)
    {
        const double A = pow(10, e.g / 40);
        const std::complex<double> s(0, tan(M_PI * hz / 44100) / tan(M_PI * e.f / 44100));
        std::complex<double> h;
        if (e.kind == 0) h = (s * s + s * A / e.q + 1.0) / (s * s + s / (A * e.q) + 1.0);
        else if (e.kind == 1) h = A * (s * s + sqrt(A) / e.q * s + A) / (A * s * s + sqrt(A) / e.q * s + 1.0);
        else h = A * (A * s * s + sqrt(A) / e.q * s + 1.0) / (s * s + sqrt(A) / e.q * s + A);
        sum += 20 * log10(std::abs(h));
    }
    return sum;
}

struct Codec : Sgtl5000
{
    std::string log;
    int type = -1;
    void init() override {}
    void setInputType(InputType) override {}
    void setHeadphoneSource(HeadphoneSource) override {}
    void setLineInLevel(int) override {}
    void setMicGain(int) override {}
    void setHeadphoneMuted(bool) override {}
    void setMasterVolume(float) override {}
    void setAutoVolumeEnabled(bool) override {}
    void configureAutoVolume(AutoVolumeParams*) override {}
    void setEnhanceBassEnabled(bool) override {}
    void configureEnhanceBass(EnhanceBassParams*) override {}
    void setEqualizerType(EqualizerType t) override { type = t; }
    void configureFiveBandEqualizer(float*) override { log += "G", type = kGraphicEqualizer; } // as the driver does
    void configureParametricFilter(int f, int*) override { log += (char)('0' + f), type = kParametricEqualizer; }
    void enableSurroundSound(bool) override {}
    void configureSurroundSound(SurroundSoundParams*) override {}
    void enableHardwareProcessor(bool) override {}
};

int main()
{
    double off = 0, loudest = -99;
    bool isStable = true, isInRange = true;
    for (int percent = 0; percent <= 100; percent += 10)
    {
        int c[HeadphoneCurve::kFilters][HeadphoneCurve::kCoefs];
        for (int i = 0; i < HeadphoneCurve::kFilters; i++)
        {
            HeadphoneCurve::makeFilter(c[i], i, percent);
            for (int v : c[i]) isInRange &= v >= -524288 && v < 524288;
            const double a1 = -c[i][3] / 262144.0, a2 = -c[i][4] / 262144.0;
            isStable &= fabs(a2) < 1 && fabs(a1) < 1 + a2;
        }
        double top = -99, at100 = 0;
        for (double hz = 15; hz < 21000; hz *= 1.01)
        {
            double sum = 0;
            for (auto& filter : c) sum += response(filter, hz), loudest = std::max(loudest, sum);
            top = std::max(top, sum);
            if (percent == 100) off = std::max(off, fabs(sum - wanted(hz)));
            if (percent == 0) at100 = std::max(at100, fabs(sum));
        }
        if (percent % 50 == 0) printf("  %3d %%: loudest place %.2f dB\n", percent, top);
        if (percent == 0) CHECK(at100 < 0.001);
    }
    printf("  off by %.2f dB at most, loudest in any place of the row %.2f dB\n", off, loudest);
    CHECK(off < 0.25);
    CHECK(loudest < 0.05);
    CHECK(isStable && isInRange);

    printf("The codec has one equaliser\n");
    float bands[5] = { 0.5f, 0, 0, 0, 3.0f };
    {
        Codec codec;
        mtFiveBandsGraphicEqualizer eq;
        eq.setHeadphoneCurve(70, bands); // Config is read before there is sound
        eq.setCodec(&codec);
        eq.enable(bands);
        CHECK(codec.log == "0123456" && codec.type == Sgtl5000::kParametricEqualizer && bands[4] == 1.0f);
    }
    Codec codec;
    mtFiveBandsGraphicEqualizer eq;
    eq.setHeadphoneCurve(0, bands);
    eq.setCodec(&codec);
    eq.enable(bands);
    CHECK(codec.log == "G" && codec.type == Sgtl5000::kGraphicEqualizer);
    codec.log.clear();
    eq.setHeadphoneCurve(70, bands);
    eq.change(bands); // another project is opened
    CHECK(codec.log == "0123456" && codec.type == Sgtl5000::kParametricEqualizer);
    codec.log.clear();
    eq.setHeadphoneCurve(40, bands);
    CHECK(codec.log == "6543210" && codec.type == Sgtl5000::kParametricEqualizer);
    codec.log.clear();
    eq.setHeadphoneCurve(0, bands);
    CHECK(codec.log == "G" && codec.type == Sgtl5000::kGraphicEqualizer);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
