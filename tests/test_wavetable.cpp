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

    printf("Wave synth\n");
    {
        const auto synthVoice = [&]() -> AudioPlayMemory&
        {
            auto& v = voice(256, 64, 110);
            new (&v.motion) WaveSynthMotion;
            ins.sample.wavetableWindowNumber = 64;
            ins.synthStorage().setDefault();
            ins.wavetableCurrentWindow = 0;
            ins.setWaveOsc2(0);
            ins.setWaveSmooth(true);
            v.wt_notes = AudioPlayMemory::wt256Note;
            v.startSynth();
            return v;
        };
        auto& v = synthVoice();
        WaveSynthParams& s = ins.synthStorage();
        CHECK(ins.isSynth() && v.isSynthVoice);
        ins.sliceNumber = 30;
        CHECK(!ins.isSynth());
        ins.sliceNumber = 0;

        // Bare, it is the same as the plain voice
        double worst = 0, phase = 0;
        for (int b = 0; b < 50; b++)
        {
            v.updateWavetable();
            for (int16_t x : block.data)
            {
                worst = fmax(worst, fabs(x - waveAt(0, phase)));
                phase = fmod(phase + 110 / 44100., 1);
            }
        }
        printf("  biggest error %.1f\n", worst);
        CHECK(worst < 12);

        // Envelope: levels and times
        WaveSynthMotion m;
        const auto seconds = [](double x) { return (int)(x * 44100 / 128); };
        s.time[0] = 50, s.time[1] = 60, s.time[2] = 40;
        s.level[0] = 100, s.level[1] = 30, s.level[2] = 0;
        m.noteOn();
        for (int i = 0; i < seconds(waveSynthSeconds(50)) + 1; i++)
            m.nextBlock(s);
        CHECK(fabs(m.getEnvelope() - 1) < 0.02);
        for (int i = 0; i < seconds(waveSynthSeconds(60)) + 400; i++)
            m.nextBlock(s);
        CHECK(fabs(m.getEnvelope() - 0.3) < 1e-6);
        m.noteOff();
        for (int i = 0; i < seconds(waveSynthSeconds(40)) + 3; i++)
            m.nextBlock(s);
        CHECK(m.getEnvelope() == 0);

        // Loop while held, then the release
        const auto range = [&](int blocks)
        {
            double low = 9, high = -9;
            for (int i = 0; i < blocks; i++)
                m.nextBlock(s), low = fmin(low, m.getEnvelope()), high = fmax(high, m.getEnvelope());
            return high - low;
        };
        s.keyOff = 3, s.loop = 2, s.level[2] = 90, s.time[1] = s.time[2] = 30, s.level[3] = 10, s.time[3] = 20;
        m.noteOn();
        range(1000);
        CHECK(range(1000) > 0.55);
        m.noteOff();
        range(200);
        CHECK(range(100) == 0 && m.getEnvelope() == 0); // stages 5-8 are at 0 without a time
        // Loop after the release
        s.keyOff = 2, s.loop = 4, s.level[2] = 80, s.time[2] = 25, s.level[3] = 0, s.time[3] = 25;
        m.noteOn();
        range(500);
        CHECK(range(200) == 0);
        m.noteOff();
        range(100);
        CHECK(range(500) > 0.7);
        // Nothing but zeros must not hang
        for (int k = 1; k <= 8; k++)
            for (int l = 0; l <= 8; l++)
            {
                memset(s.time, 0, 8), s.keyOff = k, s.loop = l;
                m.noteOn(), range(20), m.noteOff(), range(20);
            }
        CHECK(true);

        // A sweep has no jumps, and stays within the table
        synthVoice();
        s.amount1 = 100, s.time[0] = 60, s.level[1] = 0, s.time[1] = 55;
        int last = 0, jump = 0;
        double top = 0;
        for (int b = 0; b < 1500; b++)
        {
            v.updateWavetable();
            top = fmax(top, v.wavePosition);
            for (int16_t x : block.data)
                jump = b ? std::max(jump, abs(x - last)) : 0, last = x;
        }
        printf("  sweep: highest wave %.1f, biggest step %d (a still wave has 313)\n", top, jump);
        CHECK(top > 62.5 && top <= 63 && jump < 1200);

        // Basic waves: level, pitch, and what is not a harmonic
        for (int shape : { 1, 2, 3 })
        {
            uint32_t p = 0;
            std::vector<double> y;
            const double hz = 44100. / 1024 * 41;
            for (int b = 0; b < 16; b++)
            {
                int16_t o[128];
                renderBasicWave(o, (WaveSynthParams::Shape)shape, p, (uint32_t)(hz / 44100 * 4294967296.));
                y.insert(y.end(), o, o + 128);
            }
            double all = 0, harmonic = 0;
            for (int k = 1; k < 512; k++)
            {
                double re = 0, im = 0;
                for (int i = 0; i < 1024; i++)
                    re += y[i + 512] * cos(2 * M_PI * k * i / 1024), im += y[i + 512] * sin(2 * M_PI * k * i / 1024);
                all += re * re + im * im;
                if (k % 41 == 0)
                    harmonic += re * re + im * im;
            }
            printf("  shape %d at %.0f Hz: loudness %.0f, other tones %.0f dB\n", shape, hz, sqrt(all * 2) / 1024, 10 * log10((all - harmonic) / harmonic + 1e-12));
            CHECK((all - harmonic) / harmonic < 0.003);
        }

        // A transient first, then the wave
        {
            static std::vector<int16_t> hit(8000);
            for (int i = 0; i < 8000; i++)
                hit[i] = lround(12000 * sin(2 * M_PI * i / 100));
            strInstrument& other = mtProject.instrument[4];
            other = defaultInstrumentParams;
            other.isActive = 1;
            other.sample.length = 8000;
            mtProject.sampleMemory[4].address[0] = hit.data();
            const auto run = [&](int blocks)
            {
                std::vector<double> y;
                for (int b = 0; b < blocks; b++)
                {
                    v.updateWavetable();
                    y.insert(y.end(), block.data, block.data + 128);
                }
                return y;
            };
            const auto loud = [](const std::vector<double>& y, int from, int count)
            {
                double sum = 0;
                for (int i = from; i < from + count; i++)
                    sum += y[i] * y[i];
                return sqrt(sum / count);
            };
            // C5, so at its own speed; the wave is off
            synthVoice();
            v.pitchControl = 256 * 523.2511 / 44100;
            s.level1 = 0, s.transient = 5, s.transientLevel = 100;
            auto y = run(80);
            double off = 0;
            for (int i = 0; i < 7990; i++)
                off = fmax(off, fabs(y[i] - hit[i]));
            printf("  transient alone: biggest error %.0f\n", off);
            CHECK(off < 40 && loud(y, 8100, 1000) == 0 && !v.transient.isOn());
            // An octave up it is twice as short
            synthVoice();
            v.pitchControl = 2 * 256 * 523.2511 / 44100;
            s.level1 = 0, s.transient = 5;
            y = run(80);
            CHECK(loud(y, 3500, 400) > 1000 && loud(y, 4100, 1000) == 0);
            // Fades out while the wave comes in
            synthVoice();
            v.pitchControl = 256 * 110. / 44100;
            s.transient = 5, s.transientLevel = 100, s.transientLength = 20, s.transientFade = 25, s.waveFadeIn = 45;
            y = run(200);
            int biggest = 0;
            for (size_t i = 1; i < y.size(); i++)
                biggest = std::max(biggest, (int)fabs(y[i] - y[i - 1]));
            printf("  start %.0f, end %.0f, biggest step %d\n", loud(y, 0, 1000), loud(y, 20000, 5000), biggest);
            CHECK(loud(y, 0, 1000) > 5000 && fabs(loud(y, 20000, 5000) - 14142) < 200 && biggest < 700);
            // The other instrument disappears or gets shorter in the middle of it
            synthVoice();
            s.transient = 5;
            run(3);
            other.isActive = 0;
            run(3);
            CHECK(!v.transient.isOn());
            other.isActive = 1;
            synthVoice();
            s.transient = 5;
            run(5);
            other.sample.length = 20;
            run(3);
            CHECK(!v.transient.isOn());
            for (int number : { 1, 6, 49, 255 }) // itself, an empty one, and none at all
            {
                synthVoice();
                s.transient = number;
                run(2);
                CHECK(!v.transient.isOn());
            }
            other.sample.length = 8000;
        }

        // Everything at once, wild settings, never outside the table
        srand(1);
        for (int run = 0; run < 400; run++)
        {
            synthVoice();
            for (int i = 2; i < 48; i++)
                ((uint8_t*)&s)[i] = rand();
            s.limit();
            ins.setWaveOsc2(rand() % 54);
            ins.setWaveSmooth(rand() & 1);
            for (int b = 0; b < 40; b++)
            {
                v.currentWindow = rand() % 64;
                if (b == 20)
                    v.motion.noteOff();
                v.updateWavetable();
                if (!(v.wavePosition <= 63 && v.wavePosition2 <= 63))
                    failures++;
            }
        }
        ins.synthStorage().setOff();
        CHECK(!ins.isSynth());
        ins.setWaveOsc2(0);
        ins.setWaveSmooth(false);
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

    printf("Every cutoff and filter: no swinging by itself, and silence after the sound\n");
    {
        bool isQuiet = true, isLimited = true;
        for (uint8_t type : { 0, 1, 2, 3 })
            for (float q : { 0.7f, 2.0f, 5.0f })
                for (int step = 0; step < AudioFilterStateVariable::kFrequencyLookupSize; step += step < 440 ? 20 : 1)
                {
                    AudioFilterStateVariable f;
                    f.filterType = type;
                    f.resonance(q);
                    f.setCutoff((step + 0.5f) / (AudioFilterStateVariable::kFrequencyLookupSize - 1));
                    int16_t x[128], y[128];
                    int loudest = 0;
                    for (int b = 0; b < 500; b++)
                    {
                        for (int i = 0; i < 128; i++)
                            x[i] = b < 200 ? 2000 - (b * 128 + i) % 200 * 20 : 0;
                        f.update_fixed(x, y, 128);
                        for (int16_t s : y)
                            loudest = std::max(loudest, abs(s));
                    }
                    isLimited = isLimited && loudest < 20000;
                    for (int16_t s : y)
                        isQuiet = isQuiet && abs(s) <= 4; // the rounding of the last bits goes round
                }
        CHECK(isLimited);
        CHECK(isQuiet);
    }

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
