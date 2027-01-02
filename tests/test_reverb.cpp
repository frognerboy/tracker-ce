// The master reverb: the classic one is as it was, and the others decay, stay in their memory, fall silent, and
// change from one to another without a click.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define private public
#define protected public
#include "effect_polyverb.h"
#undef private
#undef protected

uint16_t externalRamReverbBuff[16384];

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

struct Wire : AudioStream // what goes in, and what comes out
{
    audio_block_t* queue[2];
    Wire() : AudioStream(2, queue) {}
    void update() override {}
    void send(const int16_t* data, int output)
    {
        audio_block_t* block = allocate();
        memcpy(block->data, data, sizeof(block->data));
        transmit(block, output);
        release(block);
    }
};
static AudioEffectPolyverb* effect;
static Wire *source, *sink;
static int16_t out[2][AUDIO_BLOCK_SAMPLES];
static bool isSent; // something came out

static void play(const int16_t* left, const int16_t* right)
{
    if (left)
    {
        source->send(left, 0);
        source->send(left, 1);
    }
    if (right)
        source->send(right, 2);
    effect->update();
    isSent = false;
    for (int side = 0; side < 2; side++)
    {
        memset(out[side], 0, sizeof(out[side]));
        if (audio_block_t* block = sink->receiveReadOnly(side))
        {
            memcpy(out[side], block->data, sizeof(out[side]));
            AudioStream::release(block);
            isSent = true;
        }
    }
}
static int16_t noise[AUDIO_BLOCK_SAMPLES], other[AUDIO_BLOCK_SAMPLES], tone[AUDIO_BLOCK_SAMPLES];
static void makeNoise(int level)
{
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
    {
        noise[i] = rand() % (2 * level + 1) - level;
        other[i] = rand() % (2 * level + 1) - level;
    }
}
static void makeTone()
{
    static double phase = 0;
    for (auto& x : tone)
        x = (int16_t)(8000 * sin(phase += 2 * M_PI * 110 / 44100));
}
static double level(int blocks) // dB, of what comes out of silence
{
    double sum = 0;
    for (int b = 0; b < blocks; b++)
    {
        play(nullptr, nullptr);
        for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
            sum += (double)out[0][i] * out[0][i] + (double)out[1][i] * out[1][i];
    }
    return 10 * log10(sum / (blocks * 2 * AUDIO_BLOCK_SAMPLES) / 32768 / 32768 + 1e-12);
}
static StudioReverb::Settings settings(int type, int decay = 50)
{
    StudioReverb::Settings s;
    s.type = type;
    s.decay = decay;
    return s;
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

int main()
{
    static audio_block_t blocks[64];
    AudioStream::initialize_memory(blocks, 64);
    source = new Wire;
    effect = new AudioEffectPolyverb;
    sink = new Wire;
    for (int i = 0; i < 5; i++) // the last two are the delay
        new AudioConnection(source, i, effect, i);
    for (int i = 0; i < 2; i++)
        new AudioConnection(effect, i, sink, i);
    StudioReverb& studio = effect->studio;
    // Around its memory nothing may be written, and what is in there at the start must not be heard.
    static std::vector<int16_t> memory(StudioReverb::kExternalSamples + 2000);
    for (auto& x : memory)
        x = rand();
    for (int i = 0; i < 1000; i++)
        memory[i] = memory[memory.size() - 1 - i] = 12345;
    studio.setMemory(memory.data() + 1000);
    const auto isMemoryRight = [&] {
        for (int i = 0; i < 1000; i++)
            if (memory[i] != 12345 || memory[memory.size() - 1 - i] != 12345)
                return false;
        return true;
    };

    printf("The classic one is as it was\n");
    {
        static uint16_t buffers[2][16384];
        static Reverb reference;
        reference.Init(buffers[0], buffers[1]);
        const auto init = [](Reverb& reverb) {
            reverb.Reset();
            reverb.SetInputGain(0.1f);
        };
        init(reference);
        effect->reset();
        effect->setTime(0.7f);
        effect->setDamp(0.2f);
        effect->SetPredelayLength(0.3f);
        effect->SetDiffusion(0.5f);
        effect->unblockUpdate();
        memcpy((void*)&reference, (void*)&effect->reverb, sizeof(reference)); // all its settings
        reference.engine_.buffer_ = buffers[0];
        reference.engine_.buffer2_ = buffers[1];
        bool isSame = true;
        for (int b = 0; b < 2000; b++)
        {
            makeNoise(9000);
            int16_t left[AUDIO_BLOCK_SAMPLES], right[AUDIO_BLOCK_SAMPLES];
            memcpy(left, noise, sizeof(left));
            memcpy(right, noise, sizeof(left));
            reference.Process(left, right, AUDIO_BLOCK_SAMPLES);
            source->send(other, 3); // without a send
            source->send(other, 4);
            play(noise, other); // the third input is not for it
            isSame = isSame && !memcmp(left, out[0], sizeof(left)) && !memcmp(right, out[1], sizeof(left));
        }
        CHECK(isSame && isSent);
    }

    printf("It changes without a click, from one to another and back\n");
    {
        makeTone();
        for (int b = 0; b < 300; b++)
            makeTone(), play(tone, tone), watch();
        int worst = 0;
        for (int style : { -1, 0, 1, 3, 2, -1, -1, 3, 0, -1, 2, -1 })
        {
            biggestStep = 0;
            style < 0 ? effect->setClassic() : effect->setStudio(settings(style, 60), true);
            for (int b = 0; b < 700; b++)
            {
                makeTone();
                play(tone, tone);
                watch();
            }
            worst = std::max(worst, biggestStep);
            CHECK(isSent && effect->isStudio == (style >= 0));
        }
        printf("  biggest step %d\n", worst); // the tone itself has 125 from sample to sample, at 8000
        CHECK(worst < 400);
        // Quickly through all of them
        biggestStep = 0;
        for (int b = 0; b < 3000; b++)
        {
            if (b % 7 == 0)
                rand() % 5 == 0 ? effect->setClassic() : effect->setStudio(settings(rand() % 4, rand() % 101), rand() % 2);
            makeTone();
            play(tone, tone);
            watch();
        }
        CHECK(biggestStep < 400 && isMemoryRight());
    }

    printf("Decay\n");
    for (int style = 0; style < 3; style++)
        for (int decay : { 20, 50 })
        {
            const StudioReverb::Settings s = settings(style, decay);
            effect->setStudio(s, true);
            for (int b = 0; b < 1500; b++)
                makeNoise(8000), play(noise, other);
            level(20);
            const float seconds = StudioReverb::getSeconds(s);
            const int half = (int)(seconds / 3 * 44100 / 128); // 20 dB
            const double first = level(half / 2), second = level(half - half / 2), third = level(half / 2);
            printf("  style %d, %.2f s: %.1f dB, then %.1f dB\n", style, seconds, first, third);
            CHECK(fabs(first - third - 20) < 5 && first < -5);
        }
    effect->setStudio(settings(StudioReverb::kGated, 50), true);
    for (int b = 0; b < 600; b++)
        makeNoise(8000), play(noise, other);
    level(4);
    level((int)(0.4 * 44100 / 128));
    const double gate = level(30);
    printf("  after the gate %.1f dB\n", gate);
    CHECK(gate < -85);

    printf("Silence\n");
    for (int style = 0; style < 4; style++)
    {
        effect->setStudio(settings(style, 30), true);
        for (int b = 0; b < 400; b++)
            makeNoise(8000), play(noise, other);
        int count = 0;
        while (!studio.isResting() && count < 20000)
            play(nullptr, nullptr), count++;
        play(nullptr, nullptr);
        printf("  style %d rests after %.1f s\n", style, count * 128 / 44100.0);
        CHECK(studio.isResting() && !isSent);
        effect->setStudio(settings((style + 1) % 4, 30), true); // empty already, so at once
        for (int b = 0; b < 40; b++)
            makeNoise(8000), play(noise, other);
        CHECK(isSent && studio.running.type == (style + 1) % 4);
        effect->setClassic();
        play(noise, other);
        play(nullptr, nullptr);
        effect->setStudio(settings(style), true); // nothing of before is heard
        double before = -200;
        for (int b = 0; b < 100; b++)
            before = std::max(before, level(1));
        CHECK(before < -50);
    }

    printf("Cleared for an export\n");
    {
        effect->setStudio(settings(1), true);
        for (int b = 0; b < 400; b++)
            makeNoise(8000), play(noise, other);
        effect->reset();
        play(nullptr, nullptr);
        CHECK(!isSent && studio.isResting());
        for (int b = 0; b < 30; b++)
            makeNoise(8000), play(noise, other);
        const double now = level(1);
        printf("  after 90 ms %.1f dB\n", now);
        CHECK(isSent && now > -50); // and there at once
    }

    printf("The delay goes in as well\n");
    for (int style : { -1, 0 })
    {
        style < 0 ? effect->setClassic() : effect->setStudio(settings(style, 30), true);
        for (float gain : { 0.0f, 0.5f })
        {
            effect->setDelaySend(gain);
            effect->reset();
            for (int b = 0; b < 200; b++)
            {
                makeNoise(8000);
                source->send(other, 3); // the right side
                play(nullptr, nullptr);
            }
            double sides[2] = {};
            for (int side = 0; side < 2; side++)
                for (int x : out[side])
                    sides[side] += x * x / 128.0;
            printf("  send %.1f: %.0f %.0f\n", gain, sqrt(sides[0]), sqrt(sides[1]));
            CHECK(gain == 0.0f ? !isSent : sides[0] > 10000 && sides[1] > 10000);
        }
    }
    effect->setDelaySend(0.0f);

    printf("Any settings, as loud as can be\n");
    {
        bool isRight = true;
        int loudest = 0;
        for (int run = 0; run < 400; run++)
        {
            StudioReverb::Settings s;
            const auto any = [](int most) { return (uint8_t)(rand() % 3 == 0 ? most : rand() % (most + 1)); };
            s.type = any(3), s.decay = any(100), s.size = any(100), s.bass = any(100), s.modRate = any(100), s.modDepth = any(100);
            s.colour = any(2), s.lowCut = any(5), s.highCut = any(5), s.damp = any(100), s.preDelay = any(100), s.diffusion = any(100);
            effect->setStudio(s, rand() % 2);
            for (int b = 0; b < 250; b++)
            {
                makeNoise(b % 100 < 50 ? 32767 : 1);
                if (run % 4 == 0)
                    for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
                        noise[i] = other[i] = (b * AUDIO_BLOCK_SAMPLES + i) / 200 % 2 ? 32767 : -32768;
                play(noise, other);
                for (int i = 0; i < AUDIO_BLOCK_SAMPLES; i++)
                    loudest = std::max(loudest, abs(out[0][i]));
            }
            isRight = isRight && isMemoryRight();
        }
        printf("  loudest %d\n", loudest);
        // Whatever it was, it dies away.
        effect->setStudio(settings(0, 20), true);
        level(3000);
        CHECK(isRight && !isSent);
    }
    CHECK(AudioStream::memory_used == 0);

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
