// Sample import and short loops: how close the real code comes to an ideal sine.
#include "FakeTimer.h"
#define private public
#include "Audio.h"
#include "play_memory.h"
#undef private
#include "AudioDataUtilities.h"
#include <cmath>
#include <cstdio>
#include <vector>

strMtProject mtProject;
static audio_block_t block;
audio_block_t* AudioStream::allocate() { return &block; }

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

struct Quality
{
    double signal = 0, error = 0;
    void add(double ideal, double real) { signal += ideal * ideal; error += (ideal - real) * (ideal - real); }
    double dB() const { return 10 * log10(signal / error); }
};

static double importQuality(int rate)
{
    std::vector<int16_t> in(rate / 10), out(in.size() * 44100 / rate + 10);
    for (size_t i = 0; i < in.size(); i++)
        in[i] = lround(20000 * sin(2 * M_PI * 2000 * i / rate));
    ConversionConfig c{};
    c.sourceChannelCount = 1;
    c.sourceBitsPerSample = 16;
    c.sourceSampleRate = rate;
    c.sourceFormat = wavFormatPCM;
    c.destSampleRate = 44100;
    c.inputData = (uint8_t*)in.data();
    c.inputSize = in.size() * 2;
    c.outPtrL = out.data();
    const int n = convertAudioData(c);
    Quality q;
    for (int i = 10; i < n - 10; i++)
        q.add(20000 * sin(2 * M_PI * 2000 * i / 44100), out[i]);
    return q.dB();
}

// One cycle of cycle samples (plus the first one again) in its own loop.
// shape: 1 plays the cycle forward, -1 backward, 0 up and down.
static int loudest;
static double loopQuality(audio_block_t* (AudioPlayMemory::*update)(), int cycle, double semitones, int start, int shape)
{
    static std::vector<int16_t> guard;
    guard.assign(cycle + 1 + 2000, 30000); // outside the sample: must never be heard
    int16_t* sample = &guard[1000];
    for (int i = 0; i <= cycle; i++)
        sample[i] = lround(20000 * cos(2 * M_PI * i / cycle));

    static AudioPlayMemory* voice = new AudioPlayMemory;
    voice->enableInterpolation = 1;
    voice->currentIsStreamed = false;
    voice->voiceIndex = -1;
    voice->currentStartAddress = sample;
    voice->next = sample;
    voice->pointsInSamples = {};
    voice->length = voice->currentSampleLength = cycle + 1;
    voice->constrainsInSamples = {};
    voice->constrainsInSamples.loopPoint2 = voice->constrainsInSamples.loopLength = cycle;
    voice->constrainsInSamples.endPoint = cycle + 1;
    voice->pitchControl = pow(2, semitones / 12);
    voice->iPitchCounter = start;
    voice->fPitchCounter = 0;
    voice->granularEnvelopeTab = AudioPlayMemory::squareTab;
    voice->granularPositionRefreshFlag = 0;
    voice->loopBackwardFlag = 0;
    voice->playing = 1;

    // The phase is taken from the player before each block, so only the interpolation counts.
    Quality q;
    for (int b = 0; b < 200; b++)
    {
        double phase = voice->iPitchCounter + voice->fPitchCounter;
        (voice->*update)();
        for (int i = 0; i < 128; i++)
        {
            q.add(20000 * cos(2 * M_PI * phase / cycle), block.data[i]);
            loudest = std::max(loudest, abs(block.data[i]));
            phase += shape * voice->pitchControl;
        }
    }
    return q.dB();
}

int main()
{
    elapsedMillis::init(&fakeTimer);

    printf("Resampling on import (8)\n");
    for (int rate : { 22050, 32000, 48000, 96000 })
    {
        const double dB = importQuality(rate);
        printf("  %d Hz: %.0f dB\n", rate, dB);
        CHECK(dB > 55);
    }

    printf("Float samples above full scale (9)\n");
    float loud[] = { 0.5f, 1.05f, -1.05f, 3.0f, -100.0f, NAN, 1.0f, -1.0f };
    int16_t out[8];
    ConversionConfig c{};
    c.sourceChannelCount = 1;
    c.sourceBitsPerSample = 32;
    c.sourceSampleRate = c.destSampleRate = 44100;
    c.sourceFormat = wavFormatFloat;
    c.inputData = (uint8_t*)loud;
    c.inputSize = sizeof(loud);
    c.outPtrL = out;
    CHECK(convertAudioData(c) == 8);
    CHECK(out[0] == 16383 && out[1] == 32767 && out[2] <= -32767 && out[3] == 32767);
    CHECK(out[4] <= -32767 && out[5] == 0 && out[6] == 32767 && out[7] == -32767);

    printf("Single cycle loops (11)\n");
    struct { int cycle; double semitones; } cases[] = { { 256, 7 }, { 256, 14 }, { 168, 4 } };
    for (auto& t : cases)
    {
        const double up = loopQuality(&AudioPlayMemory::updateLoopForwardNormal, t.cycle, t.semitones, 0, 1);
        const double down = loopQuality(&AudioPlayMemory::updateLoopForwardReverse, t.cycle, t.semitones, t.cycle, -1);
        printf("  %d samples, +%.0f semitones: forward %.0f dB, reversed %.0f dB\n", t.cycle, t.semitones, up, down);
        CHECK(up > 60 && down > 60);
    }

    printf("Every loop type stays inside the sample (11)\n");
    AudioPlayMemory::initGranularShapeLookup();
    using Update = audio_block_t* (AudioPlayMemory::*)();
    const std::pair<const char*, Update> all[] = {
        { "forward", &AudioPlayMemory::updateLoopForwardNormal },
        { "forward reversed", &AudioPlayMemory::updateLoopForwardReverse },
        { "backward", &AudioPlayMemory::updateLoopBackwardNormal },
        { "backward reversed", &AudioPlayMemory::updateLoopBackwardReverse },
        { "ping-pong", &AudioPlayMemory::updateLoopPingPongNormal },
        { "ping-pong reversed", &AudioPlayMemory::updateLoopPingPongReverse },
        { "granular forward", &AudioPlayMemory::updateGranularLoopForwardNormal },
        { "granular forward reversed", &AudioPlayMemory::updateGranularLoopForwardReverse },
        { "granular backward", &AudioPlayMemory::updateGranularLoopBackwardNormal },
        { "granular backward reversed", &AudioPlayMemory::updateGranularLoopBackwardReverse },
        { "granular ping-pong", &AudioPlayMemory::updateGranularLoopPingPongNormal },
        { "granular ping-pong reversed", &AudioPlayMemory::updateGranularLoopPingPongReverse },
    };
    for (auto& [name, update] : all)
    {
        loudest = 0;
        for (int cycle : { 20, 168, 256, 700 })
            for (double semitones = -24.5; semitones < 24; semitones += 3)
                loopQuality(update, cycle, semitones, cycle / 2, 0);
        const bool inside = loudest <= 20001 && loudest > 19000;
        printf("  %s  %s\n", inside ? "ok  " : "FAIL", name);
        failures += !inside;
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
