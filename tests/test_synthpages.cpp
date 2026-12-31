// The pages of the wavetable synth: what they show, change and load.
#include "FakeTimer.h"
#include "samplePlayback/synthPages.h"
#include "wave_synth.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace SynthPages;

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

static strInstrument fresh()
{
    strInstrument i = defaultInstrumentParams;
    i.isActive = 1;
    i.playMode = playModeWavetable;
    i.sample.wavetable_window_size = 256;
    i.sample.wavetableWindowNumber = 64;
    i.sample.length = 16384;
    return i;
}

static bool isSane(const strInstrument& i)
{
    WaveSynthParams copy = i.synthStorage();
    copy.limit();
    const bool synthOk = !i.isSynth() || memcmp(&copy, &i.synthStorage(), sizeof copy) == 0;
    const auto& a = i.envelope[envAmp];
    const auto& f = i.envelope[envCutoff];
    return synthOk && i.wavetableCurrentWindow < 64 && i.cutOff >= 0 && i.cutOff <= 1 && i.resonance >= 0 &&
           i.resonance <= RESONANCE_MAX + 1e-4 && a.attack <= ATTACK_MAX && a.decay <= DECAY_MAX &&
           a.release <= RELEASE_MAX && a.sustain >= 0 && a.sustain <= 1 && f.amount >= 0 && f.amount <= 1;
}

int main()
{
    printf("Looking at the pages changes nothing\n");
    {
        strInstrument i = fresh(), before = i;
        size_t longest = 0;
        for (int p = 0; p < kPageCount; p++)
            for (int c = 0; c < kColumns; c++)
            {
                const View v = show(i, p, c);
                CHECK(v.bar >= 0 && v.bar <= 100 && (v.text[0] != 0) == (label(p, c)[0] != 0));
                longest = std::max(longest, strlen(label(p, c)));
            }
        CHECK(memcmp(&i, &before, sizeof i) == 0 && longest <= 10);
    }

    printf("The first change starts from the sound as it was\n");
    {
        strInstrument i = fresh();
        i.wavetableCurrentWindow = 20;
        i.setWaveOsc2(7);
        i.sliceNumber = 40;
        change(i, kEnvelope, 3, 5);
        CHECK(i.isSynth() && i.synthStorage().amount1 == 5 && i.synthStorage().wave2 == 20);
        CHECK(i.synthStorage().level1 == 71 && i.synthStorage().level2 == 71 && i.getWaveOsc2() == 7);
        CHECK(i.sliceNumber == 24);
    }

    printf("Waves go through the table and on to the basic ones\n");
    {
        strInstrument i = fresh();
        CHECK(change(i, kWaves, 0, 63) == WT_POS_SEND_MASK && i.wavetableCurrentWindow == 63);
        change(i, kWaves, 0, 1);
        CHECK(!strcmp(show(i, kWaves, 0).text, "Triangle"));
        change(i, kWaves, 0, 10);
        CHECK(!strcmp(show(i, kWaves, 0).text, "Saw"));
        change(i, kWaves, 0, -3);
        CHECK(!strcmp(show(i, kWaves, 0).text, "63"));
    }

    printf("Quick Edit keeps the envelopes in proportion\n");
    {
        strInstrument i = fresh();
        i.envelope[envAmp].decay = 400;
        i.envelope[envCutoff].enable = 1;
        i.envelope[envCutoff].decay = 100;
        change(i, kEnvelope, 3, 100);
        const int before = i.synthStorage().time[1];
        change(i, kQuickEdit, 2, 8);
        const float a = i.envelope[envAmp].decay / 400.f, f = i.envelope[envCutoff].decay / 100.f;
        const float w = waveSynthSeconds(i.synthStorage().time[1]) / waveSynthSeconds(before);
        printf("  %.2f %.2f %.2f\n", a, f, w);
        CHECK(fabs(a / f - 1) < 0.02 && fabs(a / w - 1) < 0.02);
        for (int n = 0; n < 200; n++)
            change(i, kQuickEdit, 2, -1);
        CHECK(i.envelope[envAmp].decay == 0);
        change(i, kQuickEdit, 2, 1);
        CHECK(i.envelope[envAmp].decay == 5);
    }

    printf("Presets\n");
    {
        strInstrument i = fresh(), before = i;
        CHECK(isPreset(kQuickEdit, 0) && isPreset(kEnvelope, 0) && !isPreset(kWaves, 0));
        change(i, kQuickEdit, 0, 1);
        change(i, kEnvelope, 0, 1);
        CHECK(memcmp(&i, &before, sizeof i) == 0); // choosing is not loading
        resetChoice();
        loadPreset(i, kQuickEdit, 0);
        CHECK(memcmp(&i, &before, sizeof i) == 0); // nothing chosen, nothing loaded
        for (int n = 0; n < soundCount() + 2; n++)
        {
            change(i, kQuickEdit, 0, 1);
            loadPreset(i, kQuickEdit, 0);
            const auto& s = i.synthStorage();
            const bool ok = isSane(i) && i.isSynth() && s.level1 > 0 && i.filterEnable;
            printf("  %-8s %s\n", show(i, kQuickEdit, 0).text, ok ? "ok" : "FAIL");
            failures += !ok;
        }
        for (int n = 0; n < shapeCount(); n++)
        {
            change(i, kEnvelope, 0, 1);
            loadPreset(i, kEnvelope, 0);
            const bool ok = isSane(i) && (i.synthStorage().amount1 != 0 || i.synthStorage().amount2 != 0);
            printf("  %-9s key off %d loop %s\n", show(i, kEnvelope, 0).text, i.synthStorage().keyOff, show(i, kEnvelope, 2).text);
            failures += !ok;
        }
        for (int n = 0; n < 30; n++)
            change(i, kQuickEdit, 0, -1);
        CHECK(!strcmp(show(i, kQuickEdit, 0).text, "Off"));
        loadPreset(i, kQuickEdit, 0);
        CHECK(!i.isSynth());
    }

    printf("The transient stays when another sound is loaded\n");
    {
        strInstrument i = fresh();
        change(i, kTransient, 0, 20);
        change(i, kTransient, 0, 1);
        change(i, kTransient, 2, 40);
        CHECK(!strcmp(show(i, kTransient, 0).text, "Instr 2"));
        resetChoice();
        change(i, kQuickEdit, 0, 1);
        loadPreset(i, kQuickEdit, 0);
        CHECK(i.synthStorage().transient == 2 && i.synthStorage().transientLength == 40);
    }

    printf("Sound EQ\n");
    {
        strInstrument i = defaultInstrumentParams, before = i;
        CHECK(!strcmp(show(i, kEq, 0).text, "Off") && !strcmp(show(i, kEq, 1).text, "0.0 dB") &&
              !strcmp(show(i, kEq, 3).text, "970 Hz") && !strcmp(show(i, kEq, 5).text, "Off") &&
              show(i, kEq, 5).bar == 100 && show(i, kEq, 1).bar == 50);
        CHECK(change(i, kEq, 0, 11) == SOUND_EQ_MASK && !strcmp(show(i, kEq, 0).text, "40 Hz"));
        change(i, kEq, 1, -7);
        change(i, kEq, 2, 100);
        change(i, kEq, 3, 100);
        change(i, kEq, 5, -1);
        CHECK(change(i, kEq, 6, 3) == VOLUME_MASK && i.volume == 53);
        for (int c = 0; c < kColumns; c++) printf("  %s: %s\n", label(kEq, c), show(i, kEq, c).text);
        CHECK(!strcmp(show(i, kEq, 1).text, "-3.5 dB") && !strcmp(show(i, kEq, 2).text, "+12.0 dB") &&
              !strcmp(show(i, kEq, 3).text, "7.7 kHz") && !strcmp(show(i, kEq, 5).text, "17.8 kHz"));
        const SoundEqParams eq = i.getSoundEq();
        CHECK(eq.lowCut == 11 && eq.low == -7 && eq.mid == 24 && eq.midFreq == 30 && eq.highCut == 1);
        for (int c = 0; c < kColumns; c++) setDefault(i, kEq, c);
        CHECK(memcmp(&i, &before, sizeof i) == 0);
    }

    printf("Anything can be turned\n");
    {
        strInstrument i = fresh();
        srand(3);
        bool ok = true;
        for (int n = 0; n < 200000 && ok; n++)
        {
            const int p = rand() % kPageCount, c = rand() % kColumns;
            if (rand() % 50 == 0)
                loadPreset(i, p, c);
            else if (rand() % 30 == 0)
                setDefault(i, p, c);
            else
                change(i, p, c, rand() % 41 - 20);
            const View v = show(i, p, c);
            ok = isSane(i) && v.bar >= 0 && v.bar <= 100 && memchr(v.text, 0, sizeof v.text);
            if (!ok)
                printf("  page %d column %d: %s %d\n", p, c, v.text, v.bar);
        }
        CHECK(ok);
    }

    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures != 0;
}
