#ifndef LIBS_AUDIO_BUS_COMPRESSOR_H_
#define LIBS_AUDIO_BUS_COMPRESSOR_H_

#include "AudioStream.h"

// The stereo bus compressor of an SSL 4000 G console, for the master.
//
// It is a model of the circuit on its cards 82E26 and 82E27, with the values of the service manual: the
// louder side of the two drives one voltage on a timing capacitor, and that voltage turns both sides
// down alike, and the signal of its own detector as well (so it looks at what comes out, not at what
// goes in). The ratios, the soft bend of 2:1, the times that depend on how hard it works, the two
// capacitors of Auto and the second harmonic of the uneven rectifier all follow from that.
//
// Colour is what the amplifiers (dbx 202C) add: a second and a third harmonic that grow with the level
// and with how much they turn down.
//
// It adds no delay, and takes no time while it is off.
class BusCompressor
{
  public:
    enum Ratio : uint8_t { kOff, k2to1, k4to1, k10to1 };
    static constexpr int kAttacks = 6;   // 0.1, 0.3, 1, 3, 10 and 30 ms
    static constexpr int kReleases = 5;  // 0.1, 0.3, 0.6 and 1.2 s, and Auto
    static constexpr int kColours = 5;   // Off, as measured, and 3, 10 and 30 times that
    static constexpr int kLowCuts = 6;   // Off, 30, 60, 105, 125 and 185 Hz

    struct Settings
    {
        uint8_t ratio = kOff;
        uint8_t attack = 4;
        uint8_t release = 4;
        int8_t threshold = 0; // dB full scale of a peak, at 4:1. As in the circuit 2:1 starts 7 dB
                              // lower and 10:1 4 dB higher.
        uint8_t makeUp = 0;   // half dB
        uint8_t lowCut = 0;   // of what the detector hears
        uint8_t mix = 100;    // %
        uint8_t colour = 0;
    };

    // From the main loop. Levels glide there within 30 ms.
    void set(const Settings& settings);
    // Forgets what it has heard, and is at once as it is set
    void restart() { restarts = restarts + 1; }

    // For the audio: once a block, either of them
    bool isOn() const { return goals[current].isOn || isActive; }
    void process(int32_t* left, int32_t* right); // of any level
    void rest();                                 // a block of silence

    // For the screen, in dB: what the control voltage of the amplifiers asks for, as an average of the last
    // block
    float getReduction() const;

    // And a moving-coil meter, on that voltage or as a VU meter on both sides together. 1 is the end of its
    // scale: 20 dB of reduction, or +3 VU. A tone of -14 dB full scale is 0 VU.
    enum Meter : uint8_t { kInputMeter, kReductionMeter, kOutputMeter, kMetersCount };
    static constexpr float kMostDecibels = 20.0f, kMostVu = 3.0f;
    void setMeter(uint8_t newMeter) { meter = newMeter; }
    float getNeedle() const { return needle; }

  private:
    struct Goal
    {
        bool isOn = false;
        bool isAuto = false;
        uint8_t colour = 0;
        const float* drive = nullptr; // the table of the ratio
        float perMicroamp = 1.0f;     // places in that table
        float level = 0.0f;           // from a sample to the current in the detector, in microamps
        float pole = 0.0f;            // of the low cut
        float resistance = 0.0f;      // of the attack, as a logarithm
        // Of the two capacitors: what is left of them after a sample, and how much they are charged
        float keep1 = 1.0f, keep2 = 1.0f, leak1 = 0.0f, leak2 = 0.0f;
        float charge = 0.0f, share1 = 1.0f, share2 = 0.0f;
        float rest1 = 1.0f, rest2 = 1.0f; // after a block
        float dry = 1.0f, wet = 0.0f;
    };

    template<bool hasLowCut, bool isAuto>
    void compress(const Goal& goal, int32_t* left, int32_t* right);
    void addColour(const Goal& goal, int32_t* left, int32_t* right);

    // Written by the main loop, always the one that is not in use, and then switched over
    Goal goals[2];
    volatile uint8_t current = 0;
    volatile uint8_t restarts = 0;
    uint8_t seenRestarts = 0;

    bool isActive = false;
    float volts1 = 0.0f, volts2 = 0.0f; // of the capacitors, in units of the diode
    float gain = 1.0f;                  // that goes with them
    float audioGain = 1.0f;             // a little later
    float low[2] = {};
    float level = 0.0f, dry = 1.0f, wet = 0.0f;
    float colour = 0.0f; // the size of each harmonic at full scale
    float previous[2] = {}, offset[2] = {};
    void moveNeedle(float to);
    void measure(const int32_t* left, const int32_t* right);
    volatile uint8_t meter = kReductionMeter;
    volatile float average = 0.0f; // of the voltage, in the same units
    volatile float needle = 0.0f;
    float needleSpeed = 0.0f;
};

#endif /* LIBS_AUDIO_BUS_COMPRESSOR_H_ */
