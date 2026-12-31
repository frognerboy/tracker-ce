// Wavetable voices, the 24 dB filter and wide pitch modulation.
#include "FakeTimer.h"
#define private public
#define protected public
#include "Audio.h"
#include "filter_variable.h"
#include "play_memory.h"
#undef private
#undef protected
#include <cmath>
#include <cstdio>
#include <new>
#include <vector>

strMtProject mtProject;
static audio_block_t block;
audio_block_t* AudioStream::allocate() { return &block; }

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

static std::vector<int16_t> table;
static strInstrument& ins = mtProject.instrument[0];
alignas(16) static char memory[sizeof(AudioPlayMemory) + 16];

// Waves that differ a lot from one to the next: one sine each, turned a bit further every time
static double waveAt(int wave, double phase) { return 20000 * sin(2 * M_PI * phase + wave * 0.8); }

static AudioPlayMemory& voice(int size, int waves, double hz)
{
    table.assign(size * waves + 1, 30000);
    for (int w = 0; w < waves; w++)
        for (int i = 0; i < size; i++)
            table[w * size + i] = lround(waveAt(w, (double)i / size));
    memset(memory, 0, sizeof memory);
    auto& v = *(AudioPlayMemory*)memory;
    v.playing = 1;
    v.next = v.currentStartAddress = table.data();
    v.length = size * waves;
    v.wavetableWindowSize = size;
    v.wt_notes = AudioPlayMemory::wt2048Note;
    v.pitchControl = size * hz / 44100;
    v.enableInterpolation = true;
    v.wavePosition = -1;
    ins.playMode = playModeWavetable;
    return v;
}

static double quality(int size, int wave, double hz)
{
    auto& v = voice(size, 64, hz);
    v.currentWindow = wave;
    double signal = 0, error = 0, phase = 0;
    for (int b = 0; b < 100; b++)
    {
        v.updateWavetable();
        for (int16_t s : block.data)
        {
            const double ideal = waveAt(wave, phase);
            signal += ideal * ideal;
            error += (ideal - s) * (ideal - s);
            phase += (float)v.pitchControl / size;
        }
    }
    return 10 * log10(signal / error);
}

// Largest jump from one sample to the next while the position moves
static int biggestStep(bool smooth, int from, int to)
{
    ins.playbackFlags = 0;
    ins.setWaveSmooth(smooth);
    auto& v = voice(2048, 64, 55);
    v.currentWindow = from;
    int last = 0, biggest = 0;
    for (int b = 0; b < 400; b++)
    {
        if (b == 50)
            v.currentWindow = to;
        v.updateWavetable();
        for (int16_t s : block.data)
        {
            if (b || last)
                biggest = std::max(biggest, abs(s - last));
            last = s;
        }
    }
    CHECK(fabs(v.wavePosition - to) < 0.01);
    ins.playbackFlags = 0;
    return biggest;
}

static double filterGain(AudioFilterStateVariable& f, uint8_t type, double hz, float cutoff, float q, int amp = 3000)
{
    f.setType(type);
    f.setCutoff(cutoff);
    f.resonance(q);
    double in = 0, out = 0, re = 0, im = 0;
    int16_t x[128], y[128];
    for (int b = 0; b < 700; b++)
    {
        for (int i = 0; i < 128; i++)
            x[i] = lround(amp * sin(2 * M_PI * hz * (b * 128 + i) / 44100));
        f.update_fixed(x, y, 128);
        if (b >= 300)
            for (int i = 0; i < 128; i++)
            {
                const double a = 2 * M_PI * hz * (b * 128 + i) / 44100;
                re += y[i] * cos(a), im += y[i] * sin(a), in += 1;
            }
    }
    out = 2 * sqrt(re * re + im * im) / in;
    return 20 * log10(out / amp + 1e-9);
}

int main()
{
    AudioPlayMemory::initNotesLookup(false);
    AudioFilterStateVariable::initCutoffLookup();

    printf("A wave never runs into the next one\n");
    for (int size : { 128, 2048 })
        for (int wave : { 3, 63 })
            for (double hz : { 55., 220., 880. })
            {
                const double dB = quality(size, wave, hz);
                printf("  size %d, wave %d, %.0f Hz: %.0f dB\n", size, wave, hz, dB);
                CHECK(dB > (size == 128 ? 50 : 70));
            }

    printf("Moving through the table\n");
    const int stepped = biggestStep(false, 10, 14), smooth = biggestStep(true, 10, 14), far = biggestStep(true, 60, 2);
    printf("  biggest jump: stepped %d, smooth %d, smooth over 58 waves %d\n", stepped, smooth, far);
    CHECK(smooth < 1500 && far < 1500 && stepped > 4 * smooth);

    printf("Second oscillator\n");
    for (int setting : { 7, 50, 51, 52, 53 })
    {
        ins.playbackFlags = 0;
        ins.setWaveOsc2(setting);
        CHECK(ins.getWaveOsc2() == setting && !ins.isWaveSmooth() && !ins.isSlicePlayThru());
        auto& v = voice(2048, 4, 220);
        for (int b = 0; b < 1000; b++)
            v.updateWavetable();
        const double turns = 1000 * 128 * v.pitchControl / 2048;
        const double interval = setting <= 50 ? pow(2, setting / 1200.) : setting == 51 ? .5 : setting == 52 ? 1.4983 : 2;
        double expected = turns * interval * (setting > 50 ? 1.0023 : 1);
        expected -= floor(expected);
        const double got = v.wavePhase2 / 4294967296.;
        const double off = fabs(expected - got);
        CHECK(std::min(off, 1 - off) < 0.03);
    }
    ins.playbackFlags = 0;

    printf("Fine tune: as before up to a semitone, and on to an octave\n");
    {
        auto& v = voice(2048, 4, 220);
        v.currentPlayMode = playModeSingleShot;
        v.pitchControl = AudioPlayMemory::notes[60];
        for (int cents : { 0, 37, 100, -37, -100, 1200, -1200, 250 })
        {
            v.setFineTune(cents, 60);
            const double real = 1200 * log2(v.pitchControl / AudioPlayMemory::notes[60]);
            printf("  %+d cents: %+.1f\n", cents, real);
            CHECK(fabs(real - cents) < 1);
        }
        v.setFineTune(0, 60);
        CHECK(fabs(v.pitchControl / AudioPlayMemory::notes[60] - 1) < 1e-4);
    }

    printf("Varispeed and tape stop in a voice\n");
    {
        auto& v = voice(2048, 4, 220);
        v.currentPlayMode = playModeWavetable;
        v.envelope.state = 99;
        v.transport.setStop(0);
        const float normal = v.pitchControl;
        const auto advance = [&](int blocks)
        {
            double moved = 0;
            for (int b = 0; b < blocks; b++)
            {
                const double before = v.iPitchCounter + v.fPitchCounter;
                v.AudioPlayMemory::update();
                double step = v.iPitchCounter + v.fPitchCounter - before;
                while (step < 0)
                    step += 2048;
                moved += step;
            }
            return moved / blocks;
        };
        new (&v.transport) TapeTransport;
        advance(10);
        CHECK(v.pitchControl == normal);
        v.transport.setVarispeed(-12);
        advance(60);
        const double expected = fmod(128 * normal * 0.5, 2048);
        CHECK(fabs(advance(50) - expected) < 0.5 && v.pitchControl == normal);
        v.transport.setVarispeed(0);
        v.transport.setStop(0.3f);
        advance(150);
        int loudest = 0;
        for (int16_t s : block.data)
            loudest = std::max(loudest, abs(s));
        CHECK(loudest == 0 && v.pitchControl == normal);
        // A glide of an octave ends where it should, also when the tape stands still.
        v.constrainsInSamples.pitchSmoothing = 4410;
        v.pitchSmoothingControlCounter = 0;
        v.pitchSmoothingControl = normal / 4411;
        advance(60);
        CHECK(fabs(v.pitchControl / normal - 2) < 1e-3);
        v.constrainsInSamples.pitchSmoothing = 0;
        v.pitchControl = normal;
        v.transport.setStop(0);
        advance(150);
        CHECK(!v.transport.isMoving() && v.pitchControl == normal);
    }

    printf("LFO options and sustain point share a byte\n");
    {
        strInstrument::strEnvBasedLfo lfo = {};
        CHECK(lfo.getPitchRange() == 1 && !lfo.isFreeSpeed() && lfo.getSustainPoint() == 0);
        lfo.wtSust = 99;
        CHECK(lfo.getPitchRange() == 1 && !lfo.isFreeSpeed() && lfo.getSustainPoint() == 99);
        lfo.setPitchOptions(12, true);
        CHECK(lfo.getPitchRange() == 12 && lfo.isFreeSpeed() && lfo.getSustainPoint() == 0);
    }

    printf("24 dB low-pass, cutoff near 1 kHz\n");
    {
        static AudioFilterStateVariable f;
        const float cutoff = 283.f / 477;
        const double lp2 = filterGain(f, 0, 4000, cutoff, 0.7), pass2 = filterGain(f, 0, 100, cutoff, 0.7);
        const double lp4 = filterGain(f, 3, 4000, cutoff, 0.7), pass4 = filterGain(f, 3, 100, cutoff, 0.7);
        const double peak = filterGain(f, 3, 1000, cutoff, 5.0);
        printf("  at 4 kHz: old %.1f dB, new %.1f dB; at 100 Hz: %.1f and %.1f; resonance peak %.1f dB\n", lp2, lp4, pass2, pass4, peak);
        CHECK(lp4 < lp2 - 20 && fabs(pass4) < 1 && peak > 6);
        // Fast sweeps at full resonance stay stable
        int16_t x[128], y[128];
        int loudest = 0;
        for (int b = 0; b < 4000; b++)
        {
            f.setCutoff((b * 37 % 100) / 99.f);
            for (int i = 0; i < 128; i++)
                x[i] = (b * 128 + i) % 200 < 100 ? 8000 : -8000;
            f.update_fixed(x, y, 128);
        }
        for (int b = 0; b < 2000; b++)
        {
            memset(x, 0, sizeof x);
            f.update_fixed(x, y, 128);
        }
        for (int16_t s : y)
            loudest = std::max(loudest, abs(s));
        CHECK(loudest <= 2);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
