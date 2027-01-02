// The pitch LFO that a note does not start again, the shape Drift, and the values that are random per note
#define private public
#include "pitchLfo.h"
#undef private
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

struct StepTimer : Timer
{
    uint32_t us = 5000000;
    uint32_t millis() override { return us / 1000; }
    uint32_t micros() override { return us; }
    void delay(int) override {}
    uint32_t clockCycles() override { return 0; }
    uint32_t clockCyclesPerUs() override { return 1; }
} timer;
static struct Clock { Clock() { elapsedMicrosAudio::init(&timer); } } clockBeforeAll __attribute__((init_priority(101)));

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); printf("  %s  %s\n", checked_ ? "ok  " : "FAIL", #x); failures += !checked_; } while (0)

static const int kBlock = 2902; // us
static envelopeGenerator::strEnv times(int period, float amount)
{
    envelopeGenerator::strEnv e = {};
    e.attack = period / 2, e.decay = period - period / 2, e.amount = amount;
    return e;
}
static strInstrument::strEnvBasedLfo lfo(int shape, int free)
{
    strInstrument::strEnvBasedLfo l = {};
    l.shape = shape;
    l.setPitchOptions(1, free);
    return l;
}
static std::vector<float> run(PitchLfo& p, const envelopeGenerator::strEnv& e, int shape, float seconds)
{
    std::vector<float> out;
    for (int i = 0; i < seconds * 1e6f / kBlock; i++) timer.us += kBlock, out.push_back(p.get(e, shape));
    return out;
}
static float biggestStep(const std::vector<float>& v)
{
    float most = 0;
    for (size_t i = 1; i < v.size(); i++) most = std::max(most, std::fabs(v[i] - v[i - 1]));
    return most;
}

int main()
{
    using Lfo = strInstrument::strEnvBasedLfo;
    PitchLfo voices[8];
    for (int i = 0; i < 8; i++) voices[i].begin(i);

    printf("When it has a time of its own\n");
    PitchLfo p;
    p.begin(2);
    int wrong = 0;
    for (int shape = 0; shape < lfoShapePitchCount; shape++)
        for (int free = 0; free < 3; free++)
            for (int loop = 0; loop < 4; loop++)
            {
                p.setMode(lfo(shape, free), loop);
                const bool wanted = (loop == 1 && free == Lfo::kRun) || (loop != 3 && shape == lfoShapeDrift);
                wrong += p.isOn() != wanted;
            }
    CHECK(wrong == 0); // the shapes of before, with Off or Speed, are as they were

    printf("Run\n");
    p.setMode(lfo(lfoShapeTriangle, Lfo::kRun), 1);
    const auto slow = times(4000, 0.5f);
    auto a = run(p, slow, lfoShapeTriangle, 1.0f);
    p.startNote();
    auto b = run(p, slow, lfoShapeTriangle, 1.0f);
    CHECK(std::fabs(b.front() - a.back()) < 0.002f); // a note does not start it again
    for (int shape = 0; shape < lfoShapePitchCount; shape++)
    {
        float low = 9, high = -9;
        for (auto& v : voices)
            for (float x : run(v, times(300, 0.5f), shape, 20)) low = std::min(low, x), high = std::max(high, x);
        printf("  shape %d: %.3f to %.3f\n", shape, low, high);
        CHECK(low >= -0.5f && high <= 0.5f && low < -0.4f && high > 0.4f);
    }
    for (int v = 0; v < 8; v++)
    {
        const auto x = run(voices[v], times(1000, 1), lfoShapeSquare, 200);
        int rises = 0;
        for (size_t i = 1; i < x.size(); i++) rises += x[i] > x[i - 1];
        printf("  voice %d: %d in 200 periods\n", v, rises);
        wrong += rises < 188 || rises > 212;
    }
    CHECK(wrong == 0);
    std::vector<float> first = run(voices[0], slow, lfoShapeDrift, 60), second = run(voices[1], slow, lfoShapeDrift, 60);
    double sum = 0, s1 = 0, s2 = 0;
    for (size_t i = 0; i < first.size(); i++) sum += first[i] * second[i], s1 += first[i] * first[i], s2 += second[i] * second[i];
    printf("  two voices alike: %.2f\n", sum / std::sqrt(s1 * s2));
    CHECK(std::fabs(sum / std::sqrt(s1 * s2)) < 0.6);

    printf("Drift\n");
    CHECK(biggestStep(first) < 0.004f); // smooth: under half a cent in a block at a range of a semitone
    p.setMode(lfo(lfoShapeDrift, Lfo::kTempo), 1);
    for (int i = 0; i < 5; i++)
    {
        timer.us += 777777;
        p.startNote();
        const auto x = run(p, slow, lfoShapeDrift, 2);
        wrong += std::fabs(x[0]) > 0.001f || std::fabs(x.back()) < 0.0001f;
    }
    CHECK(wrong == 0); // begins in tune, and moves
    timer.us += 3000000000u; // a track that was silent for long
    CHECK(std::fabs(p.get(slow, lfoShapeDrift)) <= 0.5f && p.position >= 0 && p.position < 1);
    CHECK(std::isfinite(p.get(times(0, 0.5f), lfoShapeDrift)));

    printf("Random per note, in the file\n");
    strInstrument i = defaultInstrumentParams;
    CHECK(!i.hasNoteRandom() && i.getNoteRandom(0) == 0);
    for (int n = 0; n < 200000; n++)
    {
        int steps[5];
        for (int w = 0; w < 5; w++) steps[w] = (n * 7919u >> (w * 3)) % 16, i.setNoteRandomStep(w, steps[w]);
        for (int w = 0; w < 5; w++) wrong += i.getNoteRandomStep(w) != steps[w];
    }
    CHECK(wrong == 0);
    for (int w = 0; w < 5; w++) i.setNoteRandomStep(w, 0);
    CHECK(!i.hasNoteRandom() && i.getNoteRandom(3) == 0);
    i.setNoteRandomStep(0, 5);
    i.setStreamPreferred(true);
    CHECK(i.getNoteRandom(0) == 5 && i.isStreamPreferred());
    i.setStreamPreferred(false);
    CHECK(i.getNoteRandom(0) == 5);
    strcpy(i.name, "kic");
    const bool isText = i.hasNoteRandom();
    i.setNoteRandomStep(1, 3);
    CHECK(!isText && i.getNoteRandomStep(0) == 0 && i.getNoteRandomStep(1) == 3);

    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures != 0;
}
