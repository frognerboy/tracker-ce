// The mixer of the tracks with the real voices and the real mixer: panning, sends, ducking, and the sounds
// that are muted or soloed. A voice plays a steady tone, and the test looks at the gains and at what comes out.
#include "FakeTimer.h"
#include <vector>
#include <map>
#include <string>
#define private public
#define protected public
#include "mtAudioEngine.h"
#include "mtSequencer.h"
#include "mtStructs.h"
#undef private
#undef protected
#include <cmath>
#include <cstdio>

static struct Clock
{
    Clock()
    {
        Timer* timer = new FakeTimer;
        elapsedMillis::init(timer);
        elapsedMicros::init(timer);
    }
} clockBeforeAll __attribute__((init_priority(101)));

static int failures = 0;
#define CHECK(x) \
    do { bool passed = (x); printf("  %s  %s\n", passed ? "ok  " : "FAIL", #x); failures += !passed; } while (0)

static bool isPlaying = true;
bool Sequencer::isPlay() { return isPlaying; }

static strMtValues& values() { return mtProject.values; }
static auto& mixers() { return engine.getMixerAndFx()->tracksAndSynthMixer; }
static void setTrack(int parameter, int track, int value)
{
    values().setTape((TapeParameter)(parameter + track), value);
    engine.refreshTrackMix();
}

// What goes from the mixer to the next one
struct Probe : AudioStream
{
    audio_block_t* queue[2];
    Probe() : AudioStream(2, queue) {}
    void update() override {}
};

// One block: each voice of `tones` gets its level as a steady signal, and goes the way it does on the Tracker.
static int out[2][AUDIO_BLOCK_SAMPLES]; // of the mixer of the tracks
static std::vector<int> tones = std::vector<int>(8);
static Probe* probe;
static void playBlock()
{
    for (int i = 0; i < 8; i++)
    {
        playerEngine& voice = instrumentPlayer[i];
        voice.update();
        AudioVoice& chain = voice.audioVoice;
        if (tones[i] != 0)
        {
            audio_block_t* block = AudioStream::allocate();
            for (auto& x : block->data)
                x = tones[i];
            chain.amplifier[0].inputQueueArray[0] = block;
        }
        chain.amplifier[0].update();
        chain.stereoMirror.update();
        for (int side = 0; side < 2; side++)
        {
            chain.panningAmplifier[side].update();
            if (audio_block_t* block = chain.rms[side].receiveReadOnly())
                AudioStream::release(block);
        }
    }
    engine.getMixerAndFx()->getDuck()->update();
    for (int side = 0; side < 2; side++)
    {
        mixers()[side].update();
        audio_block_t* block = probe->receiveReadOnly(side);
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n++)
            out[side][n] = block ? block->data[n] : 0;
        if (block)
            AudioStream::release(block);
        // The others that listen to it
        AudioMixer<MixerAndFxs<8>::kTrackAndSendsMixerInputs>& next = engine.getMixerAndFx()->tracksAndSendsMixer[side];
        if (audio_block_t* rest = next.receiveReadOnly(0))
            AudioStream::release(rest);
        if (audio_block_t* rest = engine.getMixerAndFx()->dryMixRMS[side].receiveReadOnly(0))
            AudioStream::release(rest);
    }
}
static void playBlocks(int count)
{
    while (count--)
        playBlock();
}
static int level(int side = 0) { return out[side][AUDIO_BLOCK_SAMPLES - 1]; }
static int biggestStep = 0; // of the left side, from sample to sample
static void playAndWatch(int blocks)
{
    static int last = 0;
    last = level();
    biggestStep = 0;
    while (blocks--)
    {
        playBlock();
        for (int x : out[0])
        {
            biggestStep = std::max(biggestStep, abs(x - last));
            last = x;
        }
    }
}
static float delaySend(int track) { return instrumentPlayer[track].preDelayMixer->multiplier[track] / 65536.0f; }
static float reverbSend(int track) { return instrumentPlayer[track].prePolyverbMixer->multiplier[track] / 65536.0f; }

static void note(int track, int instrument)
{
    instrumentPlayer[track].noteOn(instrument, 60, -1, 0, 0, 0, 0);
    instrumentPlayer[track].playMemPtr[0]->playing = 1;
}

int main()
{
    static audio_block_t blocks[64];
    AudioStream::initialize_memory(blocks, 64);
    memset((void*)&mtProject, 0, sizeof(mtProject));
    for (int i = 0; i < 8; i++)
        values().trackVolume[i] = 100;
    values().dryMixVolume = values().delayVolume = values().reverbVolume = 100;
    values().maxTracksMode = kMaxTracks16;
    for (int i = 0; i < kSampleInstrumentsCount; i++)
    {
        mtProject.instrument[i].isActive = 1;
        mtProject.instrument[i].volume = 100;
        mtProject.instrument[i].panning = 50;
        mtProject.instrument[i].delaySend = 40;
        mtProject.instrument[i].reverbSend = 30;
        mtProject.sampleMemory[i].isStereo = false;
    }
    for (playerEngine& voice : instrumentPlayer)
    {
        voice.preDelayMixer = engine.getMixerAndFx()->getPreFxMixer(MixerAndFxs<8>::kDelay);
        voice.prePolyverbMixer = engine.getMixerAndFx()->getPreFxMixer(MixerAndFxs<8>::kReverb);
    }
    probe = new Probe;
    for (int side = 0; side < 2; side++)
        new AudioConnection(&mixers()[side], 0, probe, side);
    engine.refreshTrackMix();
    engine.clearSoundMutes();
    tones[0] = tones[1] = 0;

    printf("An old project: nothing is changed\n");
    tones[1] = 20;
    note(1, 5);
    playBlocks(3);
    printf("  the gain of all volumes at their highest: %.1f\n", level() / 20.0);
    tones[1] = 240000 / level(); // so that it is far from overloading
    playBlocks(3);
    const int whole = level();
    const float delay = delaySend(1), reverb = reverbSend(1);
    printf("  %d, delay %.3f, reverb %.3f\n", whole, delay, reverb);
    CHECK(whole > 1000 && level(1) == whole && delay > 0 && reverb > 0);
    CHECK(mixers()[0].multiplier[1] == 65536 && mixers()[1].multiplier[1] == 65536);
    TrackDuck& duck = *engine.getMixerAndFx()->getDuck();

    printf("Panning of a track, on top of the one of the sound\n");
    setTrack(kTrackPan, 1, 25);
    playBlocks(3);
    printf("  %d %d\n", level(0), level(1));
    CHECK(level(1) == whole && abs(level(0) - whole / 2) < 3);
    setTrack(kTrackPan, 1, -50);
    playBlocks(3);
    CHECK(level(0) == whole && level(1) == 0);
    mtProject.instrument[5].panning = 75; // and both together
    setTrack(kTrackPan, 1, -25);
    note(1, 5);
    playBlocks(3);
    CHECK(level(0) == whole && level(1) == whole);
    mtProject.instrument[5].panning = 50;
    setTrack(kTrackPan, 1, 0);

    printf("Sends of a track\n");
    setTrack(kTrackDelay, 1, 20);
    setTrack(kTrackReverb, 1, -30);
    playBlocks(3);
    printf("  delay %.3f, reverb %.3f\n", delaySend(1), reverbSend(1));
    CHECK(delaySend(1) > delay && reverbSend(1) == 0);
    setTrack(kTrackDelay, 1, -100);
    playBlocks(3);
    CHECK(delaySend(1) == 0);
    setTrack(kTrackDelay, 1, 100);
    playBlocks(3);
    const float most = delaySend(1);
    mtProject.instrument[5].delaySend = 100; // as much as a sound can have
    engine.refreshTrackMix();
    playBlocks(3);
    CHECK(most == delaySend(1));
    mtProject.instrument[5].delaySend = 40;
    values().trackMute[1] = 1;
    engine.muteTrack(1, 1);
    playBlocks(3);
    CHECK(level() == 0 && delaySend(1) == 0 && reverbSend(1) == 0); // a muted one has none, whatever it adds
    values().trackMute[1] = 0;
    engine.muteTrack(1, 0);
    setTrack(kTrackDelay, 1, 0);
    setTrack(kTrackReverb, 1, 0);
    playBlocks(3);
    CHECK(level() == whole && fabs(delaySend(1) - delay) < 1e-4 && fabs(reverbSend(1) - reverb) < 1e-4);

    printf("The input of the reverb\n");
    {
        auto& left = engine.getMixerAndFx()->preFxMixer[MixerAndFxs<8>::kReverb];
        auto& right = *engine.getMixerAndFx()->getReverbRight();
        const auto gain = [](auto& mixer, int i) { return mixer.multiplier[i] / 65536.0f; };
        const auto is = [&](float l, float l2, float r, float r2) {
            printf("  %.3f %.3f  %.3f %.3f\n", gain(left, 1), gain(left, 11), gain(right, 1), gain(right, 11));
            return fabsf(gain(left, 1) - l) < 1e-4f && fabsf(gain(left, 11) - l2) < 1e-4f && fabsf(gain(right, 1) - r) < 1e-4f && fabsf(gain(right, 11) - r2) < 1e-4f;
        };
        setTrack(kTrackPan, 1, 25);
        playBlocks(3);
        CHECK(is(reverb, 0, 0, 0)); // the classic one: mono, without the panning
        values().setTape(kReverbType, 1);
        engine.refreshReverb();
        playBlocks(3);
        CHECK(is(reverb / 2, 0, reverb, 0));
        setTrack(kTrackPan, 1, -25); // it follows the panning
        playBlocks(3);
        CHECK(is(reverb, 0, reverb / 2, 0));
        setTrack(kTrackPan, 1, 0);
        instrumentPlayer[1].voiceIsStereo = true;
        engine.refreshTrackMix();
        playBlocks(3);
        CHECK(is(reverb, 0, 0, reverb)); // each side to its own
        values().setTape(kReverbIsMono, 1);
        engine.refreshReverb();
        playBlocks(3);
        CHECK(is(reverb / 2, reverb / 2, 0, 0));
        instrumentPlayer[1].voiceIsStereo = false;
        values().lineInVolume = values().lineInReverbSend = 100;
        engine.prePolyverbMixer = &left;
        engine.refreshLineInStreamReverbSend();
        const float line = gain(left, 8);
        CHECK(line > 0 && gain(left, 9) == line && gain(right, 8) == 0 && gain(right, 9) == 0);
        values().setTape(kReverbIsMono, 0);
        engine.refreshReverb();
        CHECK(fabsf(gain(left, 8) - 2 * line) < 1e-4f && gain(left, 9) == 0 && gain(right, 8) == 0 && fabsf(gain(right, 9) - 2 * line) < 1e-4f);
        note(1, 5);
        instrumentPlayer[1].playMemPtr[0]->playing = 0;
        note(1, 5); // from silence
        playBlocks(3);
        CHECK(is(reverb, 0, reverb, 0));
        values().setTape(kReverbType, 0); // and back
        engine.refreshReverb();
        playBlocks(3);
        CHECK(is(reverb, 0, 0, 0) && gain(left, 9) == line && gain(right, 9) == 0);
    }

    printf("Ducking\n");
    note(0, 2);
    playBlocks(3);
    CHECK(level() == whole); // no trigger
    setTrack(kTrackDuck, 1, 100);
    note(0, 2);
    playBlocks(3);
    CHECK(level() == whole); // still none
    setTrack(kTrackDuck, 0, -1);
    playBlocks(3);
    CHECK(level() == whole);
    note(0, 2);
    playAndWatch(1);
    printf("  after one block %d, biggest step %d\n", level(), biggestStep);
    CHECK(level() <= whole / 100 && biggestStep <= whole / 100); // the last step of the way is in the next one
    int blocksDown = 0, before = -1;
    bool isRising = true;
    biggestStep = 0;
    while (level() < whole && blocksDown < 500)
    {
        before = level();
        const int step = biggestStep;
        playAndWatch(1);
        biggestStep = std::max(step, biggestStep);
        isRising = isRising && (level() >= before || blocksDown == 0); // the end of the way down
        blocksDown++;
    }
    const double ms = blocksDown * 128 / 44.1;
    printf("  back after %.0f ms, biggest step %d\n", ms, biggestStep);
    CHECK(fabs(ms - 250) < 6); CHECK(isRising); CHECK(biggestStep < whole / 100);
    CHECK(mixers()[0].multiplier[1] == 65536 && mixers()[0].multiplier[0] == 65536 && duck.left == 0);

    setTrack(kTrackDuck, 1, 50);
    note(0, 2);
    playBlock();
    CHECK(abs(level() - whole / 2) < whole / 100);
    playBlocks(20);
    note(1, 5); // the ducked track plays a note meanwhile, and stays down
    instrumentPlayer[1].playMemPtr[0]->playing = 0;
    const float now = duck.getGain(1);
    note(1, 5);
    CHECK(now < 0.99f && fabs(mixers()[0].multiplier[1] / 65536.0f - now) < 0.001f);
    note(0, 2); // and again before it is over
    playBlock();
    CHECK(fabs(duck.getGain(1) - 0.5f) < 0.001f);
    setTrack(kTrackDuck, 1, 0); // switched off in the middle
    playBlocks(3);
    CHECK(level() == whole);
    setTrack(kTrackDuck, 1, 100);
    playBlocks(200);
    values().trackMute[0] = 1; // a trigger that is muted does not duck
    engine.muteTrack(0, 1);
    note(0, 2);
    playBlocks(3);
    CHECK(level() == whole);
    values().trackMute[0] = 0;
    engine.muteTrack(0, 0);
    setTrack(kTrackDuck, 1, 0);
    setTrack(kTrackDuck, 0, 0);

    printf("Mute of a sound\n");
    note(0, 2);
    engine.toggleSoundMute(5);
    playAndWatch(1);
    printf("  silent after one block: %d, biggest step %d\n", level(), biggestStep);
    CHECK(level() <= whole / 100 && biggestStep <= whole / 100); // the last step of the way is in the next one
    playBlocks(2);
    CHECK(delaySend(1) == 0 && reverbSend(1) == 0 && delaySend(0) > 0);
    tones[0] = tones[1] / 2;
    playBlocks(3);
    const int other = level();
    CHECK(other > 500); // the sound on track 1 is as it was
    note(0, 5); // the muted one on another track
    playBlocks(3);
    CHECK(level() == 0);
    note(0, 47);
    playBlocks(3);
    CHECK(level() == other);
    tones[0] = 0;
    values().trackMute[1] = 1; // with the mute of the track as well, in any order
    engine.muteTrack(1, 1);
    engine.toggleSoundMute(5);
    playBlocks(3);
    CHECK(level() == 0);
    values().trackMute[1] = 0;
    engine.muteTrack(1, 0);
    playBlocks(3);
    CHECK(level() == whole); // comes back at once, in the middle of the note
    engine.toggleSoundMute(5);
    engine.forceDelaySend = 1; // the delay alone, for an export
    engine.refreshDelayVolume();
    playBlocks(3);
    CHECK(delaySend(1) == 0);
    engine.forceDelaySend = 0;
    isPlaying = false; // without the sequencer it can be heard
    note(1, 5);
    playBlocks(3);
    CHECK(level() == whole);
    isPlaying = true;

    printf("Solo of sounds\n");
    note(1, 5);
    engine.toggleSoundSolo(5); // it is muted as well: the solo counts
    playBlocks(3);
    CHECK(level() == whole && engine.hasSoundSolo() && engine.isSoundSilent(2) && !engine.isSoundSilent(5));
    CHECK(!engine.isSoundSilent(48) && !engine.isSoundSilent(200)); // synths and MIDI are not among them
    engine.toggleSoundSolo(40);
    CHECK(!engine.isSoundSilent(40) && !engine.isSoundSilent(5) && engine.isSoundSilent(8));
    engine.toggleSoundSolo(5);
    playBlocks(3);
    CHECK(level() == 0 && !engine.isSoundSilent(40));
    engine.toggleSoundSolo(40);
    playBlocks(3);
    CHECK(!engine.hasSoundSolo() && engine.isSoundSilent(5) && !engine.isSoundSilent(8) && level() == 0); // the mutes are back
    engine.clearSoundMutes();
    playBlocks(3);
    CHECK(level() == whole);

    printf("  blocks in use at the end: %d\n", AudioStream::memory_used);
    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
