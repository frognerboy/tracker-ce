#ifndef LIBS_AUDIO_LIVE_CONVOLVER_H_
#define LIBS_AUDIO_LIVE_CONVOLVER_H_

#include <stdint.h>

// Plays a sound through a short recorded reverb while it runs: mono, up to about 10 kHz, a quarter
// of a second. Made for the MK66, where every microsecond counts:
//  - it works at half the sample rate
//  - the first 23 ms use short pieces, so the reverb starts at once; the rest uses longer ones,
//    and their work is spread over the four blocks they last
//  - spectra are 16-bit and lie in the order in which they are read
class LiveConvolver
{
  public:
    static constexpr int kBlock = 128;                // at the full rate
    static constexpr int kHop = kBlock / 2;           // at half the rate
    static constexpr int kEarlyParts = 8;             // of kHop samples
    static constexpr int kLateHop = 4 * kHop;
    static constexpr int kLateParts = 20;             // of kLateHop samples
    static constexpr int kMaxTaps = kEarlyParts * kHop + kLateParts * kLateHop; // 0.255 s
    static constexpr int kFullRateTaps = 2 * kMaxTaps;

    // Large and only used in order: may be slow memory
    struct Spectra
    {
        int16_t earlyResponse[kHop + 1][kEarlyParts][2];
        int16_t earlyInput[kHop + 1][2 * kEarlyParts][2]; // twice, so that any run is in one piece
        int16_t lateResponse[kLateHop + 1][kLateParts][2];
        int16_t lateInput[kLateHop + 1][2 * kLateParts][2];
        float lateSum[2 * (kLateHop + 1)];
        // Every bin of a response uses the 16 bits in full. This takes the scale out again
        float earlyGain[kHop + 1];
        float lateGain[kLateHop + 1];
        float response[kMaxTaps]; // while a response is loaded
    };

    void init(Spectra* memory);

    // Not while process() may run. Takes mono samples at the full rate.
    void beginResponse();
    void addToResponse(const int16_t* samples, int count, int stride);
    void endResponse();

    // Adds nothing of the dry sound. False once the tail has ended and the input is silent.
    void process(const int16_t* in, float* out);
    bool isIdle() const { return blocksToIdle == 0; }
    void clear();

  private:
    void loadParts(
      const float* taps, int size, int count, int16_t (*bins)[2], float inputScale, float* gains);
    void lateWork();

    Spectra* memory = nullptr;
    int parts = 0; // late parts in use
    float inputDown[6] = {}, outputUp[6] = {};
    float previous[kHop] = {};
    float lateBuffer[2 * kLateHop] = {}; // last two pieces of input
    float lateOut[2][kLateHop] = {};
    int earlyPosition = 0, latePosition = 0;
    int phase = 0;     // block within a long piece
    int outIndex = 0;  // the lateOut that is playing
    int blocksToIdle = 0;
    int responseCount = 0;
    float responseDown[6] = {};
};

#endif /* LIBS_AUDIO_LIVE_CONVOLVER_H_ */
