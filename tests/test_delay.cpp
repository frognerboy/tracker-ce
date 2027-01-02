// The master delay: the classic one is as it was. The others repeat at the right time, hold, duck, glide, die away,
// and change from one to another without a click.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <algorithm>
#define private public
#define protected public
#include "Audio.h"
#include "mtSequencer.h"
#include "effect_shortDelay.h"
// The classic one by itself, as it is on the other models
#undef HAS_STUDIO_DELAY
#undef LIBS_AUDIO_EFFECT_SHORTDELAY_H_
#define ONLY_CLASSIC_DELAY
#define AudioEffectShortDelay OnlyClassicDelay
#define tempoSyncRatesShortDelay onlyClassicRates
#define MAX_SHORT_DELAY_VOICES onlyClassicVoices
#define MAX_SHORT_DELAY_TIME onlyClassicTime
#define MAX_DELAYLINE_LENGTH onlyClassicLength
#include "../core/libs/Audio/effect_shortDelay.cpp"
#undef AudioEffectShortDelay
#undef MAX_SHORT_DELAY_VOICES
#undef MAX_SHORT_DELAY_TIME
#undef MAX_DELAYLINE_LENGTH
#undef private
#undef protected

int16_t externalRamDelayBuff[3 * 262144 + 2000];

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

struct Wire : AudioStream
{
    audio_block_t* queue[4];
    Wire() : AudioStream(4, queue) {}
    void update() override {}
    void send(const int16_t* data)
    {
        audio_block_t* block = allocate();
        memcpy(block->data, data, sizeof(block->data));
        transmit(block);
        release(block);
    }
};
static AudioEffectShortDelay* effect;
static OnlyClassicDelay* reference;
static Wire *source, *sink;
static constexpr int kN = AUDIO_BLOCK_SAMPLES;
static int16_t out[4][kN]; // left, right, and the same of the reference
static bool isSent, hasReference = true;
static void play(const int16_t* in)
{
    if (in)
        source->send(in);
    effect->update();
    if (hasReference)
        reference->update();
    else if (audio_block_t* rest = reference->receiveReadOnly(0))
        AudioStream::release(rest);
    isSent = false;
    for (int i = 0; i < 4; i++)
    {
        memset(out[i], 0, sizeof(out[i]));
        if (audio_block_t* block = sink->receiveReadOnly(i ^ 1)) // output 0 is the right side
        {
            memcpy(out[i], block->data, sizeof(out[i]));
            AudioStream::release(block);
            isSent = isSent || i < 2;
        }
    }
}
static int16_t noise[kN], tone[kN];
static void makeNoise(int level)
{
    for (auto& x : noise)
        x = rand() % (2 * level + 1) - level;
}
static void makeTone(double hertz = 110)
{
    static double phase = 0;
    for (auto& x : tone)
        x = (int16_t)(8000 * sin(phase += 2 * M_PI * hertz / 44100));
}
static int biggestStep = 0;
static void watch()
{
    static int last[2] = {};
    for (int side = 0; side < 2; side++)
        for (int x : out[side])
        {
            biggestStep = std::max(biggestStep, abs(x - last[side]));
            last[side] = x;
        }
}
// What comes back of a short burst: the level of each side over time, in blocks
static std::vector<double> levels[2];
static void burst(int blocks, int length = 4)
{
    effect->clear();
    for (auto& side : levels)
        side.clear();
    srand(5);
    for (int b = 0; b < blocks; b++)
    {
        makeNoise(8000);
        play(b < length ? noise : nullptr);
        for (int side = 0; side < 2; side++)
        {
            double sum = 0;
            for (int x : out[side])
                sum += x * x;
            levels[side].push_back(sqrt(sum / kN));
        }
    }
}
static double at(int side, double ms) // the loudest about there
{
    const int b = (int)(ms * 44.1 / kN);
    double most = 0;
    for (int i = std::max(0, b); i < b + 5 && i < (int)levels[side].size(); i++)
        most = std::max(most, levels[side][i]);
    return most;
}
static StudioDelay::Settings settings(int style)
{
    StudioDelay::Settings s;
    s.style = style;
    return s;
}

int main()
{
    static audio_block_t blocks[64];
    AudioStream::initialize_memory(blocks, 64);
    source = new Wire;
    effect = new AudioEffectShortDelay;
    reference = new OnlyClassicDelay;
    sink = new Wire;
    new AudioConnection(source, 0, effect, 0);
    new AudioConnection(source, 0, reference, 0);
    for (int i = 0; i < 2; i++)
    {
        new AudioConnection(effect, i, sink, i);
        new AudioConnection(reference, i, sink, i + 2);
    }
    static std::vector<int16_t> memory(3 * 262144 + 2000), other(3 * 262144);
    for (int i = 0; i < 1000; i++)
        memory[i] = memory[memory.size() - 1 - i] = 12345;
    const auto isMemoryRight = [&] {
        for (int i = 0; i < 1000; i++)
            if (memory[i] != 12345 || memory[memory.size() - 1 - i] != 12345)
                return false;
        return true;
    };
    effect->setBuffer(memory.data() + 1000);
    reference->setBuffer(other.data());
    const auto setAll = [&](float time, float feedback, bool isPingpong, float filter) {
        effect->setTime(time), reference->setTime(time);
        effect->setFeedback(feedback), reference->setFeedback(feedback);
        effect->setPingpongEnable(isPingpong), reference->setPingpongEnable(isPingpong);
        effect->setFilterFrequency(filter), reference->setFilterFrequency(filter);
    };

    printf("The classic one is as it was\n");
    {
        bool isSame = true;
        for (int b = 0; b < 20000; b++)
        {
            if (b % 400 == 0)
                setAll(1 + rand() % 900, rand() % 100 * 0.01f, rand() % 2, 100 + rand() % 19900);
            makeNoise(12000);
            play(b % 3000 < 1500 ? noise : nullptr);
            isSame = isSame && !memcmp(out[0], out[2], sizeof(out[0])) && !memcmp(out[1], out[3], sizeof(out[0]));
        }
        CHECK(isSame);
    }
    hasReference = false;

    printf("Repeats\n");
    for (int style = 0; style < 3; style++)
    {
        setAll(200, 0.5f, false, 20000);
        effect->setStudio(settings(style));
        burst(700);
        printf("  style %d: %.0f, %.0f, %.0f, %.0f; between %.1f\n", style, at(0, 200), at(0, 400), at(0, 600), at(0, 800), at(0, 300));
        CHECK(effect->isStudio && at(0, 200) > 1500 && at(0, 300) < 5 && at(0, 100) == 0);
        const double ratio = at(0, 400) / at(0, 200);
        CHECK(ratio > 0.25 && ratio < 0.53 && at(0, 200) == at(1, 200));
        StudioDelay::Settings s = settings(style); // each side its own time
        s.right = 6;
        effect->setStudio(s);
        burst(700);
        CHECK(at(0, 200) > 1500 && at(1, 200) < 5 && at(1, 300) > 1500 && at(0, 300) < 5 && at(0, 400) > 400 && at(1, 600) > 400);
        effect->setPingpongEnable(true);
        effect->setStudio(settings(style));
        burst(700);
        CHECK(at(0, 200) > 1500 && at(1, 200) < 5 && at(1, 400) > 400 && at(0, 400) < 5 && at(0, 600) > 100);
        s = settings(style);
        s.width = 0;
        effect->setStudio(s);
        burst(200);
        CHECK(at(0, 200) > 700 && at(0, 200) == at(1, 200));
        effect->setPingpongEnable(false);
    }
    setAll(0.5f, 0.5f, false, 20000); // shorter than it can
    effect->setStudio(settings(0));
    burst(100);
    CHECK(at(0, 0) > 1000);
    setAll(3500, 0.5f, false, 20000); // and longer
    StudioDelay::Settings longest = settings(0);
    longest.right = 8;
    effect->setStudio(longest);
    burst(2200);
    CHECK(at(0, 3500) > 1500 && at(1, 3500) < 5 && at(1, (262144 - 1024) / 44.1) > 1500);

    printf("Freeze\n");
    for (int style = 0; style < 3; style++)
    {
        setAll(250, 0.6f, false, 6000);
        StudioDelay::Settings s = settings(style);
        s.wow = 40;
        s.drive = 50;
        s.right = 5;
        effect->setStudio(s);
        for (int b = 0; b < 400; b++)
            makeNoise(6000), play(noise);
        effect->setFreeze(true);
        for (int b = 0; b < 100; b++)
            makeNoise(6000), play(noise);
        const auto loudness = [&] {
            double sum = 0;
            for (int b = 0; b < 344; b++) // as many repeats of each side
            {
                play(nullptr);
                for (int i = 0; i < kN; i++)
                    sum += out[0][i] * out[0][i] + out[1][i] * out[1][i];
            }
            return 10 * log10(sum + 1);
        };
        const double first = loudness();
        for (int i = 0; i < 20; i++)
            loudness();
        const double last = loudness();
        const float before = effect->studio.sides[0].delay;
        effect->setTime(600); // not while it is held
        loudness();
        printf("  style %d: %.2f dB, after 20 s %.2f dB\n", style, first, last);
        CHECK(fabs(first - last) < 0.3 && first > 60 && effect->studio.sides[0].delay == before);
        effect->setFreeze(false);
        for (int i = 0; i < 20; i++)
            loudness();
        CHECK(effect->isSilent() && !isSent);
        effect->setFreeze(true);
        effect->clear();
        CHECK(!effect->isFrozen());
    }

    printf("Without a click\n");
    {
        setAll(180, 0.5f, false, 20000);
        effect->setClassic();
        for (int b = 0; b < 600; b++)
            makeTone(), play(tone), watch();
        for (int style : { 0, 1, 2, -1, 1, -1, 2, 0, -1 })
        {
            style < 0 ? effect->setClassic() : effect->setStudio(settings(style));
            biggestStep = 0;
            for (int b = 0; b < 600; b++)
                makeTone(), play(tone), watch();
            printf("  to style %d: %d\n", style, biggestStep);
            CHECK(biggestStep < 420 && isSent && effect->isStudio == (style >= 0));
        }
        for (int style = 0; style < 3; style++)
        {
            effect->setStudio(settings(style));
            for (int b = 0; b < 600; b++)
                makeTone(), play(tone), watch();
            biggestStep = 0;
            for (int b = 0; b < 3000; b++)
            {
                if (b % 37 == 0)
                    setAll(60 + rand() % 400, rand() % 80 * 0.01f, rand() % 2, 20000);
                if (b % 91 == 0)
                    effect->setFreeze(rand() % 3 == 0);
                if (b % 53 == 0)
                {
                    StudioDelay::Settings s = settings(style);
                    s.width = rand() % 101, s.right = rand() % 9, s.ducking = rand() % 101;
                    effect->setStudio(s);
                }
                makeTone(), play(tone), watch();
            }
            printf("  turning the knobs of style %d: %d\n", style, biggestStep);
            CHECK(biggestStep < 1500);
            effect->setFreeze(false);
        }
    }

    printf("Ducking\n");
    {
        setAll(300, 0.0f, false, 20000);
        StudioDelay::Settings s = settings(0);
        s.ducking = 100;
        effect->setStudio(s);
        effect->clear();
        int during = 0, after = 0;
        for (int b = 0; b < 500; b++)
        {
            makeTone(440);
            play(b < 250 ? tone : nullptr);
            for (int x : out[0])
            {
                if (b > 150 && b < 250)
                    during = std::max(during, abs(x));
                if (b > 310)
                    after = std::max(after, abs(x));
            }
        }
        printf("  %d while it plays, %d after it\n", during, after);
        CHECK(during < 200);
        CHECK(after > 4500);
    }

    printf("Any settings, as loud as can be\n");
    {
        bool isRight = true;
        int loudest = 0;
        for (int run = 0; run < 500; run++)
        {
            StudioDelay::Settings s;
            const auto any = [](int most) { return (uint8_t)(rand() % 3 == 0 ? most : rand() % (most + 1)); };
            s.style = any(2), s.lowCut = any(5), s.wow = any(100), s.drive = any(100), s.width = any(100), s.right = any(8), s.ducking = any(100);
            rand() % 9 == 0 ? effect->setClassic() : effect->setStudio(s);
            effect->setFreeze(rand() % 6 == 0);
            setAll(rand() % 2 ? rand() % 3501 : rand() % 30, any(100) * 0.01f, rand() % 2, 100 + rand() % 19901);
            for (int b = 0; b < 200; b++)
            {
                makeNoise(b % 100 < 50 ? 32767 : 1);
                play(noise);
                for (int i = 0; i < kN; i++)
                    loudest = std::max(loudest, abs(out[0][i]));
            }
            isRight = isRight && isMemoryRight();
        }
        printf("  loudest %d\n", loudest);
        CHECK(isRight && loudest > 10000);
        for (int style = 0; style < 3; style++)
        {
            setAll(100, 0.99f, style == 1, 20000);
            StudioDelay::Settings s = settings(style);
            s.drive = 100;
            effect->setStudio(s);
            effect->setFreeze(false);
            for (int b = 0; b < 300; b++)
                makeNoise(8000), play(noise);
            int count = 0;
            while (!effect->isSilent() && count < 60000)
                play(nullptr), count++;
            printf("  feedback 99%%, style %d: silent after %.1f s\n", style, count * kN / 44100.0);
            play(nullptr);
            CHECK(!isSent && count < 60000);
        }
    }
    CHECK(AudioStream::memory_used == 0);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
