#include "synthPages.h"
#include "util_math.h"
#include "wave_synth.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace SynthPages
{
namespace
{
constexpr int kStages = WaveSynthParams::kStages;
constexpr float kTimeStep = 1.0867f; // one setting of a stage of the wave envelope

const char* const kTitles[kPageCount] = { "Synth 1/7 Quick Edit",    "Synth 2/7 Waves",
                                          "Synth 3/7 Wave Levels",   "Synth 4/7 Wave Times",
                                          "Synth 5/7 Wave Envelope", "Synth 6/7 LFO",
                                          "Synth 7/7 Transient",
                                          "Sound EQ" };

const char* const kLabels[kPageCount][kColumns] = {
    { "Sound", "Attack", "Decay", "Sustain", "Release", "Cutoff", "Resonance", "Filter Env" },
    { "Wave 1", "Wave 2", "Osc 2", "Start 1", "Start 2", "Level 1", "Level 2", "Noise" },
    { "Level 1", "Level 2", "Level 3", "Level 4", "Level 5", "Level 6", "Level 7", "Level 8" },
    { "Time 1", "Time 2", "Time 3", "Time 4", "Time 5", "Time 6", "Time 7", "Time 8" },
    { "Shape", "Key Off", "Loop", "Amount 1", "Amount 2", "Speed", "Smooth", "Reso Dip" },
    { "Rate", "Shape", "Symmetry", "Humanize", "Fade In", "Pitch", "Wave", "Osc 2 Dip" },
    { "Sample", "Level", "Length", "Fade Out", "Wave In", "Start", "Tune", "" },
    { "Low Cut", "Low", "Mid", "Mid Freq", "High", "High Cut", "Volume", "Compare" }
};

struct EnvelopeShape
{
    const char* name;
    uint8_t time[kStages], level[kStages];
    uint8_t keyOff, loop;
};
const EnvelopeShape kShapes[] = {
    { "ADSR", { 20, 60, 50 }, { 100, 50, 0 }, 2, 0 },
    { "Inverse", { 0, 20, 60, 50 }, { 100, 0, 50, 100 }, 3, 0 },
    { "Slow Rise", { 85, 50 }, { 100, 0 }, 1, 0 },
    { "Slow Fall", { 0, 85, 40 }, { 100, 0, 0 }, 2, 0 },
    { "Wah", { 38, 42, 40, 45, 40 }, { 100, 25, 70, 35, 0 }, 4, 0 },
    { "Slap", { 0, 25, 0, 40, 40 }, { 100, 0, 70, 20, 0 }, 4, 0 },
    { "Wah Loop", { 45, 45, 40 }, { 100, 0, 0 }, 2, 1 },
    { "Steps", { 0, 45, 0, 45, 0, 45, 0, 45 }, { 20, 20, 80, 80, 45, 45, 100, 100 }, 8, 1 },
    { "Long Loop", { 75, 80, 70, 78, 60 }, { 70, 20, 100, 0, 0 }, 4, 1 },
    { "Rolling", { 0, 48, 45, 62, 66, 50 }, { 43, 2, 40, 97, 13, 0 }, 5, 0 },
    { "Echo Tail", { 0, 50, 0, 46, 0, 46 }, { 100, 30, 80, 0, 80, 0 }, 2, 4 },
};

struct Sound
{
    const char* name;
    uint16_t attack, decay;
    uint8_t sustain;
    uint16_t release;
    uint8_t cutoff, resonance; // %
    uint16_t filterAttack, filterDecay;
    uint8_t filterSustain, filterAmount, dip;
    uint8_t osc2, level1, level2;
    uint8_t shape1, shape2, start1, start2;
    uint8_t envelope; // of kShapes
    int8_t amount1, amount2;
    uint8_t lfoPitch;
    int8_t lfoWave, osc2Dip;
    bool isSmooth;
};
using P = WaveSynthParams;
// The wave positions stay as they are: they belong to the wavetable. "Off" comes before these.
const Sound kSounds[] = {
    { "Init", 0, 0, 100, 150, 100, 0, 0, 0, 100, 0, 0, 0, 100, 0, P::kTable, P::kTable, 1, 1, 0, 0, 0, 0, 0, 0, true },
    { "Pluck", 0, 500, 0, 300, 45, 25, 0, 260, 0, 50, 0, 7, 70, 60, P::kTable, P::kTable, 1, 33, 3, 60, 40, 0, 0, 0, true },
    { "Bass", 0, 400, 70, 90, 30, 30, 0, 280, 15, 45, 0, 51, 75, 60, P::kTable, P::kSquare, 1, 1, 3, 40, 0, 0, 0, 0, true },
    { "Brass", 60, 200, 75, 180, 32, 25, 80, 300, 60, 45, 60, 9, 80, 55, P::kSaw, P::kSaw, 0, 54, 0, 0, 0, 0, 0, -45, true },
    { "Strings", 450, 0, 100, 700, 60, 10, 0, 0, 100, 0, 0, 13, 70, 70, P::kTable, P::kSaw, 0, 0, 2, 30, 0, 18, 8, 0, true },
    { "Pad", 900, 0, 100, 1500, 60, 20, 0, 0, 100, 0, 0, 10, 70, 70, P::kTable, P::kTable, 0, 0, 8, 90, -60, 14, 0, 0, true },
    { "Bells", 0, 2200, 0, 1300, 85, 15, 0, 0, 100, 0, 0, 53, 80, 45, P::kTable, P::kTable, 1, 1, 3, 80, 50, 0, 0, 0, true },
    { "Organ", 0, 0, 100, 60, 90, 10, 0, 0, 100, 0, 0, 4, 70, 70, P::kTable, P::kTable, 1, 1, 0, 0, 0, 14, 0, 0, true },
    { "Sweep", 20, 0, 100, 500, 55, 45, 1200, 2500, 40, 40, 50, 8, 75, 65, P::kTable, P::kTable, 0, 0, 2, 100, 100, 0, 0, 0, true },
    { "Rhythm", 0, 0, 100, 120, 80, 20, 0, 0, 100, 0, 0, 6, 75, 60, P::kTable, P::kTable, 1, 1, 7, 100, 70, 0, 0, 0, false },
    { "Glass", 0, 0, 100, 1200, 90, 10, 0, 0, 100, 0, 0, 7, 70, 65, P::kTable, P::kTable, 0, 1, 9, 100, 80, 12, 0, 0, true },
    { "Echo", 0, 300, 60, 6000, 85, 15, 0, 0, 100, 0, 0, 8, 75, 60, P::kTable, P::kTable, 0, 0, 10, 100, 100, 0, 0, 0, true },
};
constexpr int kShapeCount = sizeof(kShapes) / sizeof(kShapes[0]);
constexpr int kSoundCount = sizeof(kSounds) / sizeof(kSounds[0]) + 1;

const char* const kBasicWaves[] = { "", "Triangle", "Square", "Saw" };
const char* const kLfoShapes[] = { "Sine", "Triangle", "Pulse", "Random" };

int chosenSound = -1, chosenShape = -1; // -1: nothing chosen yet

// What the pages start from: the sound as it is, with nothing added.
WaveSynthParams initial(const strInstrument& instrument)
{
    WaveSynthParams synth;
    synth.setDefault();
    synth.wave2 = instrument.wavetableCurrentWindow > 255 ? 255 : instrument.wavetableCurrentWindow;
    if (instrument.getWaveOsc2() != 0)
    {
        synth.level1 = synth.level2 = 71;
    }
    return synth;
}

WaveSynthParams& prepare(strInstrument& instrument)
{
    WaveSynthParams& synth = instrument.synthStorage();
    if (!instrument.isSynth())
    {
        constexpr int kRoom = MAX_SLICE_NUMBER - strInstrument::kSynthSlices;
        if (instrument.sliceNumber > kRoom)
        {
            instrument.sliceNumber = kRoom;
        }
        synth = initial(instrument);
    }
    return synth;
}

int waveCount(const strInstrument& instrument)
{
    return clamp<int>(instrument.sample.wavetableWindowNumber, 1, 256);
}

void change(uint8_t& value, int delta, int low, int high)
{
    value = clamp<int>(value + delta, low, high);
}
void change(int8_t& value, int delta) { value = clamp<int>(value + delta, -100, 100); }

uint16_t scaleMs(uint16_t ms, int delta, int max)
{
    float value = ms;
    if (delta > 0 && value < 5.0f)
    {
        value = 5.0f;
        delta--;
    }
    value *= powf(kTimeStep, delta);
    if (value < 4.7f)
    {
        return 0;
    }
    int result = (int)clamp<float>(value + 0.5f, 0.0f, (float)max);
    if (result == ms && result < max) // short ones would never move
    {
        result += delta > 0 ? 1 : delta < 0 ? -1 : 0;
    }
    return result < 5 ? 0 : result;
}

int msBar(int ms) { return ms < 5 ? 0 : clamp<int>((int)(log2f(ms / 5.0f) * 9.12f), 1, 100); }

void printSeconds(char* to, float seconds)
{
    if (seconds < 0.9995f)
    {
        snprintf(to, sizeof(View::text), "%dms", (int)(seconds * 1000.0f + 0.5f));
    }
    else
    {
        const int tenths = (int)(seconds * 10.0f + 0.5f);
        snprintf(to, sizeof(View::text), "%d.%ds", tenths / 10, tenths % 10);
    }
}

// Moves a wave through the table and on to the basic ones
void changeWave(uint8_t& shape, int& position, int count, int delta)
{
    int at = shape == P::kTable ? position : count + shape - 1;
    at = clamp<int>(at + delta, 0, count + P::kShapeCount - 2);
    if (at < count)
    {
        shape = P::kTable;
        position = at;
    }
    else
    {
        shape = at - count + 1;
    }
}

View showWave(uint8_t shape, int position, int count)
{
    View view = {};
    if (shape == P::kTable)
    {
        snprintf(view.text, sizeof(view.text), "%d", position);
        view.bar = count > 1 ? clamp<int>(position * 100 / (count - 1), 0, 100) : 0;
    }
    else
    {
        snprintf(view.text, sizeof(view.text), "%s", kBasicWaves[shape]);
        view.bar = 100;
    }
    return view;
}

constexpr uint32_t kAll = WT_POS_SEND_MASK | CUTOFF_MASK | RESONANCE_MASK;

// A sound does not say which sample comes first, so that choice stays.
void keepTransient(WaveSynthParams& synth, const WaveSynthParams& before)
{
    synth.transient = before.transient;
    synth.transientLevel = before.transientLevel;
    synth.transientLength = before.transientLength;
    synth.transientFade = before.transientFade;
    synth.waveFadeIn = before.waveFadeIn;
    synth.transientStart = before.transientStart;
    synth.transientTune = before.transientTune;
}

uint32_t loadSound(strInstrument& instrument, int index)
{
    if (index == 0)
    {
        prepare(instrument).setOff();
        return kAll;
    }
    const Sound& sound = kSounds[index - 1];
    WaveSynthParams& synth = prepare(instrument);
    const WaveSynthParams before = synth;
    synth.setDefault();
    synth.wave2 = before.wave2;
    synth.level1 = sound.level1;
    synth.level2 = sound.level2;
    synth.shape1 = sound.shape1;
    synth.shape2 = sound.shape2;
    synth.start1 = sound.start1;
    synth.start2 = sound.start2;
    synth.amount1 = sound.amount1;
    synth.amount2 = sound.amount2;
    synth.lfoPitch = sound.lfoPitch;
    synth.lfoWave = sound.lfoWave;
    synth.osc2Dip = sound.osc2Dip;
    synth.resonanceDip = sound.dip;
    keepTransient(synth, before);
    const EnvelopeShape& shape = kShapes[sound.envelope];
    memcpy(synth.time, shape.time, sizeof(synth.time));
    memcpy(synth.level, shape.level, sizeof(synth.level));
    synth.keyOff = shape.keyOff;
    synth.loop = shape.loop;

    instrument.setWaveOsc2(sound.osc2);
    instrument.setWaveSmooth(sound.isSmooth);

    auto& amp = instrument.envelope[envAmp];
    amp.delay = amp.hold = 0;
    amp.amount = 1.0f;
    amp.loop = 0;
    amp.enable = 1;
    amp.attack = sound.attack;
    amp.decay = sound.decay;
    amp.sustain = sound.sustain * 0.01f;
    amp.release = sound.release;

    auto& filter = instrument.envelope[envCutoff];
    filter.delay = filter.hold = 0;
    filter.amount = sound.filterAmount * 0.01f;
    filter.loop = 0;
    filter.enable = sound.filterAmount != 0;
    filter.attack = sound.filterAttack;
    filter.decay = sound.filterDecay;
    filter.sustain = sound.filterSustain * 0.01f;
    filter.release = sound.release;

    instrument.setAutomationDestEnabled(autoDestWtPos, false); // the new envelope does this
    instrument.cutOff = sound.cutoff * 0.01f;
    instrument.resonance = sound.resonance * 0.01f * RESONANCE_MAX;
    instrument.filterType = lowPass24;
    instrument.filterEnable = 1;
    return kAll;
}

uint32_t changeQuick(strInstrument& instrument, int column, int delta)
{
    auto& amp = instrument.envelope[envAmp];
    auto& filter = instrument.envelope[envCutoff];
    const bool hasFilterEnvelope = filter.enable && filter.loop == 0;
    switch (column)
    {
        case 0:
            chosenSound = clamp<int>(
              (chosenSound < 0 ? (instrument.isSynth() ? 1 : 0) : chosenSound) + delta, 0, kSoundCount - 1);
            return 0;
        // All envelopes together, so that the balance between them stays
        case 1:
        case 2:
        case 4:
        {
            const auto field = column == 1   ? &envelopeGenerator::strEnv::attack
                               : column == 2 ? &envelopeGenerator::strEnv::decay
                                             : &envelopeGenerator::strEnv::release;
            const int max = column == 1 ? ATTACK_MAX : column == 2 ? DECAY_MAX : RELEASE_MAX;
            amp.*field = scaleMs(amp.*field, delta, max);
            if (hasFilterEnvelope)
            {
                filter.*field = scaleMs(filter.*field, delta, max);
            }
            if (instrument.isSynth())
            {
                WaveSynthParams& synth = instrument.synthStorage();
                const int first = column == 1 ? 0 : column == 2 ? 1 : synth.keyOff;
                const int end = column == 1 ? 1 : column == 2 ? synth.keyOff : kStages;
                for (int i = first; i < end; i++)
                {
                    if (synth.time[i] != 0) // a jump stays a jump
                    {
                        change(synth.time[i], delta, 1, 100);
                    }
                }
            }
            return 0;
        }
        case 3:
            amp.sustain = clamp<int>((int)(amp.sustain * 100.0f + 0.5f) + delta, 0, 100) * 0.01f;
            if (hasFilterEnvelope)
            {
                filter.sustain =
                  clamp<int>((int)(filter.sustain * 100.0f + 0.5f) + delta, 0, 100) * 0.01f;
            }
            return 0;
        case 5:
            instrument.cutOff =
              clamp<int>((int)(instrument.cutOff * 100.0f + 0.5f) + delta, 0, 100) * 0.01f;
            if (!instrument.filterEnable && instrument.cutOff < 1.0f)
            {
                instrument.filterType = lowPass24;
                instrument.filterEnable = 1;
            }
            return CUTOFF_MASK;
        case 6:
            instrument.resonance =
              clamp<int>((int)(instrument.resonance / RESONANCE_MAX * 100.0f + 0.5f) + delta, 0, 100) *
              0.01f * RESONANCE_MAX;
            return RESONANCE_MASK;
        default:
        {
            const int before = filter.enable ? (int)(filter.amount * 100.0f + 0.5f) : 0;
            const int amount = clamp<int>(before + delta, 0, 100);
            filter.amount = amount * 0.01f;
            filter.enable = amount != 0;
            if (before == 0 && amount != 0)
            {
                filter.loop = 0;
            }
            return CUTOFF_MASK;
        }
    }
}

uint32_t changeEq(strInstrument& instrument, int column, int delta)
{
    if (column == 6)
    {
        change(instrument.volume, delta, 0, 100);
        return VOLUME_MASK;
    }
    using E = SoundEqParams;
    SoundEqParams eq = instrument.getSoundEq();
    const auto turn = [delta](auto& value, int by, int low, int high)
    { value = clamp<int>(value + delta * by, low, high); };
    switch (column)
    {
        case 0: turn(eq.lowCut, 1, 0, E::kLowCutMax); break;
        case 1: turn(eq.low, 1, -E::kGainMax, E::kGainMax); break;
        case 2: turn(eq.mid, 1, -E::kGainMax, E::kGainMax); break;
        case 3: turn(eq.midFreq, 1, E::kMidFreqMin, E::kMidFreqMax); break;
        case 4: turn(eq.high, 1, -E::kGainMax, E::kGainMax); break;
        case 5: turn(eq.highCut, -1, 0, E::kHighCutMax); break; // all the way up is open
        default: return 0;
    }
    instrument.setSoundEq(eq);
    return SOUND_EQ_MASK;
}

View showEq(const strInstrument& instrument, int column)
{
    using E = SoundEqParams;
    const SoundEqParams eq = instrument.getSoundEq();
    View view = {};
    const auto frequency = [&view](int steps) // from 20 Hz
    {
        const int hz = (int)(20.0f * exp2f((float)steps / E::kStepsPerOctave) + 0.5f);
        if (hz < 1000)
        {
            snprintf(view.text, sizeof(view.text), "%d Hz", hz < 200 ? hz : (hz + 5) / 10 * 10);
        }
        else
        {
            snprintf(view.text, sizeof(view.text), "%d.%d kHz", hz / 1000, hz % 1000 / 100);
        }
    };
    const auto halves = [&view](int value) // of a dB
    {
        const int size = value < 0 ? -value : value;
        snprintf(view.text,
                 sizeof(view.text),
                 "%s%d.%d dB",
                 value < 0 ? "-" : value > 0 ? "+" : "",
                 size / 2,
                 size % 2 * 5);
        view.bar = (value + E::kGainMax) * 100 / (2 * E::kGainMax);
    };
    switch (column)
    {
        case 0:
            eq.lowCut == 0 ? (void)strcpy(view.text, "Off") : frequency(eq.lowCut - 1);
            view.bar = eq.lowCut * 100 / E::kLowCutMax;
            break;
        case 1: halves(eq.low); break;
        case 2: halves(eq.mid); break;
        case 3:
            frequency(56 + eq.midFreq);
            view.bar = (eq.midFreq - E::kMidFreqMin) * 100 / (E::kMidFreqMax - E::kMidFreqMin);
            break;
        case 4: halves(eq.high); break;
        case 5:
            eq.highCut == 0 ? (void)strcpy(view.text, "Off") : frequency(99 - eq.highCut);
            view.bar = 100 - eq.highCut * 100 / E::kHighCutMax;
            break;
        case 6:
            snprintf(view.text, sizeof(view.text), "%d", instrument.volume);
            view.bar = clamp<int>(instrument.volume, 0, 100);
            break;
        default: // the comparison is not something of the instrument, see SoundEqCompare
            strcpy(view.text, "After");
            view.bar = 100;
            break;
    }
    return view;
}

View showQuick(const strInstrument& instrument, int column)
{
    View view = {};
    const auto& amp = instrument.envelope[envAmp];
    const auto& filter = instrument.envelope[envCutoff];
    const auto percent = [&view](float value)
    {
        view.bar = clamp<int>((int)(value * 100.0f + 0.5f), 0, 100);
        snprintf(view.text, sizeof(view.text), "%d", view.bar);
    };
    switch (column)
    {
        case 0:
            snprintf(view.text,
                     sizeof(view.text),
                     "%s",
                     chosenSound > 0    ? kSounds[chosenSound - 1].name
                     : chosenSound == 0 ? "Off"
                     : instrument.isSynth() ? "On"
                                            : "Off");
            view.bar = chosenSound < 0 ? 0 : chosenSound * 100 / (kSoundCount - 1);
            break;
        case 1:
        case 2:
        case 4:
        {
            const int ms = column == 1 ? amp.attack : column == 2 ? amp.decay : amp.release;
            printSeconds(view.text, ms * 0.001f);
            view.bar = msBar(ms);
            break;
        }
        case 3: percent(amp.sustain); break;
        case 5:
            percent(instrument.filterEnable ? instrument.cutOff : 1.0f);
            break;
        case 6: percent(instrument.resonance / RESONANCE_MAX); break;
        default: percent(filter.enable ? filter.amount : 0.0f); break;
    }
    return view;
}
} // namespace

const char* title(int page) { return kTitles[page]; }
const char* label(int page, int column) { return kLabels[page][column]; }
int soundCount() { return kSoundCount; }
int shapeCount() { return kShapeCount; }
void resetChoice() { chosenSound = chosenShape = -1; }
bool isPreset(int page, int column)
{
    return column == 0 && (page == kQuickEdit || page == kEnvelope);
}

uint32_t loadPreset(strInstrument& instrument, int page, int column)
{
    if (!isPreset(page, column))
    {
        return 0;
    }
    if (page == kQuickEdit)
    {
        return chosenSound < 0 ? 0 : loadSound(instrument, chosenSound);
    }
    if (chosenShape >= 0)
    {
        WaveSynthParams& synth = prepare(instrument);
        const EnvelopeShape& shape = kShapes[chosenShape];
        memcpy(synth.time, shape.time, sizeof(synth.time));
        memcpy(synth.level, shape.level, sizeof(synth.level));
        synth.keyOff = shape.keyOff;
        synth.loop = shape.loop;
        if (synth.amount1 == 0 && synth.amount2 == 0)
        {
            synth.amount1 = synth.amount2 = 100; // or nothing would be heard of it
        }
    }
    return 0;
}

uint32_t change(strInstrument& instrument, int page, int column, int delta)
{
    if (delta == 0 || kLabels[page][column][0] == 0)
    {
        return 0;
    }
    const int one = delta > 0 ? 1 : -1;
    if (page == kEq)
    {
        return changeEq(instrument, column, delta);
    }
    if (page == kQuickEdit)
    {
        return changeQuick(instrument, column, column == 0 ? one : delta);
    }
    if (page == kEnvelope && column == 0)
    {
        chosenShape = clamp<int>(chosenShape + one, 0, kShapeCount - 1);
        return 0;
    }
    if (page == kEnvelope && column == 6)
    {
        instrument.setWaveSmooth(delta > 0);
        return 0;
    }

    WaveSynthParams& synth = prepare(instrument);
    const int count = waveCount(instrument);
    switch (page)
    {
        case kWaves:
            switch (column)
            {
                case 0:
                {
                    int position = clamp<int>(instrument.wavetableCurrentWindow, 0, count - 1);
                    changeWave(synth.shape1, position, count, delta);
                    instrument.wavetableCurrentWindow = position;
                    return WT_POS_SEND_MASK;
                }
                case 1:
                {
                    int position = clamp<int>(synth.wave2, 0, count - 1);
                    changeWave(synth.shape2, position, count, delta);
                    synth.wave2 = position;
                    break;
                }
                case 2:
                    instrument.setWaveOsc2(
                      clamp<int>(instrument.getWaveOsc2() + delta, 0, strInstrument::kWaveOsc2Max));
                    break;
                case 3: change(synth.start1, delta, 0, 128); break;
                case 4: change(synth.start2, delta, 0, 128); break;
                case 5: change(synth.level1, delta, 0, 100); break;
                case 6: change(synth.level2, delta, 0, 100); break;
                default: change(synth.noise, delta, 0, 100); break;
            }
            break;
        case kLevels: change(synth.level[column], delta, 0, 100); break;
        case kTimes: change(synth.time[column], delta, 0, 100); break;
        case kEnvelope:
            switch (column)
            {
                case 1: change(synth.keyOff, one, 1, kStages); break;
                case 2: change(synth.loop, one, 0, kStages); break;
                case 3: change(synth.amount1, delta); break;
                case 4: change(synth.amount2, delta); break;
                case 5: // the other way round: more speed is less time
                    for (uint8_t& time : synth.time)
                    {
                        if (time != 0)
                        {
                            change(time, -delta, 1, 100);
                        }
                    }
                    break;
                default: change(synth.resonanceDip, delta, 0, 100); return CUTOFF_MASK | RESONANCE_MASK;
            }
            break;
        case kTransient:
            switch (column)
            {
                case 0: change(synth.transient, one, 0, kSampleInstrumentsCount); break;
                case 1: change(synth.transientLevel, delta, 0, 100); break;
                case 2: change(synth.transientLength, delta, 0, 100); break;
                case 3: change(synth.transientFade, delta, 0, 100); break;
                case 4: change(synth.waveFadeIn, delta, 0, 100); break;
                case 5: change(synth.transientStart, delta, 0, 99); break;
                case 6: synth.transientTune = clamp<int>(synth.transientTune + one, -24, 24); break;
                default: break;
            }
            break;
        default:
            switch (column)
            {
                case 0: change(synth.lfoRate, delta, 0, 100); break;
                case 1: change(synth.lfoShape, one, 0, P::kLfoShapeCount - 1); break;
                case 2: change(synth.lfoSymmetry, delta); break;
                case 3: change(synth.lfoHumanize, delta, 0, 100); break;
                case 4: change(synth.lfoFade, delta, 0, 100); break;
                case 5: change(synth.lfoPitch, delta, 0, 100); break;
                case 6: change(synth.lfoWave, delta); break;
                default: change(synth.osc2Dip, delta); break;
            }
            break;
    }
    return 0;
}

uint32_t setDefault(strInstrument& instrument, int page, int column)
{
    if (kLabels[page][column][0] == 0)
    {
        return 0;
    }
    if (isPreset(page, column))
    {
        resetChoice();
        return 0;
    }
    if (page == kEq)
    {
        SoundEqParams eq = instrument.getSoundEq();
        switch (column)
        {
            case 0: eq.lowCut = 0; break;
            case 1: eq.low = 0; break;
            case 2: eq.mid = 0; break;
            case 3: eq.midFreq = 0; break;
            case 4: eq.high = 0; break;
            case 5: eq.highCut = 0; break;
            case 6: instrument.volume = defaultInstrumentParams.volume; return VOLUME_MASK;
            default: return 0;
        }
        instrument.setSoundEq(eq);
        return SOUND_EQ_MASK;
    }
    if (page == kQuickEdit)
    {
        // Attack, decay and release start from nothing, the rest is open.
        static const int kGoal[kColumns] = { 0, -1000, -1000, 100, -1000, 100, -100, -100 };
        return changeQuick(instrument, column, kGoal[column]);
    }
    if (page == kEnvelope && column == 6)
    {
        instrument.setWaveSmooth(false);
        return 0;
    }

    WaveSynthParams& synth = prepare(instrument);
    WaveSynthParams plain;
    plain.setDefault();
    switch (page)
    {
        case kWaves:
            switch (column)
            {
                case 0:
                    synth.shape1 = 0;
                    instrument.wavetableCurrentWindow = 0;
                    return WT_POS_SEND_MASK;
                case 1: synth.shape2 = synth.wave2 = 0; break;
                case 2: instrument.setWaveOsc2(0); break;
                case 3: synth.start1 = plain.start1; break;
                case 4: synth.start2 = plain.start2; break;
                case 5: synth.level1 = plain.level1; break;
                case 6: synth.level2 = plain.level2; break;
                default: synth.noise = 0; break;
            }
            break;
        case kLevels: synth.level[column] = 0; break;
        case kTimes: synth.time[column] = 0; break;
        case kEnvelope:
            switch (column)
            {
                case 1: synth.keyOff = plain.keyOff; break;
                case 2: synth.loop = 0; break;
                case 3: synth.amount1 = 0; break;
                case 4: synth.amount2 = 0; break;
                case 5: break; // no normal speed
                default: synth.resonanceDip = 0; return CUTOFF_MASK | RESONANCE_MASK;
            }
            break;
        case kTransient:
            switch (column)
            {
                case 0: synth.transient = 0; break;
                case 1: synth.transientLevel = plain.transientLevel; break;
                case 2: synth.transientLength = 0; break;
                case 3: synth.transientFade = plain.transientFade; break;
                case 4: synth.waveFadeIn = 0; break;
                case 5: synth.transientStart = 0; break;
                case 6: synth.transientTune = 0; break;
                default: break;
            }
            break;
        default:
            switch (column)
            {
                case 0: synth.lfoRate = plain.lfoRate; break;
                case 1: synth.lfoShape = 0; break;
                case 2: synth.lfoSymmetry = 0; break;
                case 3: synth.lfoHumanize = 0; break;
                case 4: synth.lfoFade = 0; break;
                case 5: synth.lfoPitch = 0; break;
                case 6: synth.lfoWave = 0; break;
                default: synth.osc2Dip = 0; break;
            }
            break;
    }
    return 0;
}

View show(const strInstrument& instrument, int page, int column)
{
    if (page == kEq)
    {
        return showEq(instrument, column);
    }
    if (page == kQuickEdit)
    {
        return showQuick(instrument, column);
    }

    const WaveSynthParams synth =
      instrument.isSynth() ? instrument.synthStorage() : initial(instrument);
    View view = {};
    const auto number = [&view](int value)
    {
        view.bar = value;
        snprintf(view.text, sizeof(view.text), "%d", value);
    };
    const auto bothWays = [&view](int value)
    {
        view.bar = (value + 100) / 2;
        snprintf(view.text, sizeof(view.text), "%+d", value);
    };
    const auto text = [&view](const char* value) { snprintf(view.text, sizeof(view.text), "%s", value); };
    const auto time = [&view](uint8_t setting)
    {
        view.bar = setting;
        printSeconds(view.text, waveSynthSeconds(setting));
    };
    const auto start = [&](uint8_t value)
    {
        value == 0 ? text("Free") : number(value);
        view.bar = value * 100 / 128;
    };

    switch (page)
    {
        case kWaves:
            switch (column)
            {
                case 0:
                    return showWave(synth.shape1, instrument.wavetableCurrentWindow, waveCount(instrument));
                case 1: return showWave(synth.shape2, synth.wave2, waveCount(instrument));
                case 2:
                {
                    const int osc2 = instrument.getWaveOsc2();
                    view.bar = osc2 * 100 / strInstrument::kWaveOsc2Max;
                    if (osc2 == strInstrument::kWaveOsc2OctaveDown) text("Octave -");
                    else if (osc2 == strInstrument::kWaveOsc2Fifth) text("Fifth");
                    else if (osc2 == strInstrument::kWaveOsc2OctaveUp) text("Octave +");
                    else snprintf(view.text, sizeof(view.text), "%+d ct", osc2);
                    break;
                }
                case 3: start(synth.start1); break;
                case 4: start(synth.start2); break;
                case 5: number(synth.level1); break;
                case 6: number(synth.level2); break;
                default: number(synth.noise); break;
            }
            break;
        case kLevels: number(synth.level[column]); break;
        case kTimes: time(synth.time[column]); break;
        case kEnvelope:
            switch (column)
            {
                case 0:
                    text(chosenShape < 0 ? "Choose" : kShapes[chosenShape].name);
                    view.bar = chosenShape < 0 ? 0 : chosenShape * 100 / (kShapeCount - 1);
                    break;
                case 1:
                    snprintf(view.text, sizeof(view.text), "After %d", synth.keyOff);
                    view.bar = synth.keyOff * 100 / kStages;
                    break;
                case 2:
                    if (synth.loop == 0) text("Off");
                    else if (synth.loop < synth.keyOff)
                        snprintf(view.text, sizeof(view.text), "%d to %d", synth.loop, synth.keyOff);
                    else if (synth.loop == synth.keyOff) text("-");
                    else // after the key is let go
                        snprintf(view.text, sizeof(view.text), "%d-%d end", synth.keyOff + 1, synth.loop);
                    view.bar = synth.loop * 100 / kStages;
                    break;
                case 3: bothWays(synth.amount1); break;
                case 4: bothWays(synth.amount2); break;
                case 5:
                {
                    // How long the stages take up to the key off
                    float sum = 0.0f;
                    for (int i = 0; i < synth.keyOff; i++)
                    {
                        sum += waveSynthSeconds(synth.time[i]);
                    }
                    printSeconds(view.text, sum);
                    view.bar = 100 - msBar((int)(sum * 1000.0f));
                    break;
                }
                case 6:
                    text(instrument.isWaveSmooth() ? "On" : "Off");
                    view.bar = instrument.isWaveSmooth() ? 100 : 0;
                    break;
                default: number(synth.resonanceDip); break;
            }
            break;
        case kTransient:
            switch (column)
            {
                case 0:
                    if (synth.transient == 0) text("Off");
                    else snprintf(view.text, sizeof(view.text), "Instr %d", synth.transient);
                    view.bar = synth.transient * 100 / kSampleInstrumentsCount;
                    break;
                case 1: number(synth.transientLevel); break;
                case 2:
                    time(synth.transientLength);
                    if (synth.transientLength == 0) text("Full");
                    break;
                case 3: time(synth.transientFade); break;
                case 4: time(synth.waveFadeIn); break;
                case 5:
                    view.bar = synth.transientStart;
                    snprintf(view.text, sizeof(view.text), "%d%%", synth.transientStart);
                    break;
                case 6:
                    view.bar = (synth.transientTune + 24) * 100 / 48;
                    snprintf(view.text, sizeof(view.text), "%+d", synth.transientTune);
                    break;
                default: break;
            }
            break;
        default:
            switch (column)
            {
                case 0:
                    view.bar = synth.lfoRate;
                {
                    const int hundredths = (int)(waveSynthHz(synth.lfoRate) * 100.0f + 0.5f);
                    snprintf(view.text, sizeof(view.text), "%d.%02dHz", hundredths / 100, hundredths % 100);
                    break;
                }
                case 1:
                    text(kLfoShapes[synth.lfoShape]);
                    view.bar = synth.lfoShape * 100 / (P::kLfoShapeCount - 1);
                    break;
                case 2: bothWays(synth.lfoSymmetry); break;
                case 3: number(synth.lfoHumanize); break;
                case 4: time(synth.lfoFade); break;
                case 5: number(synth.lfoPitch); break;
                case 6: bothWays(synth.lfoWave); break;
                default: bothWays(synth.osc2Dip); break;
            }
            break;
    }
    return view;
}
} // namespace SynthPages
