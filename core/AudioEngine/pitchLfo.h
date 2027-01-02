#ifndef AUDIOENGINE_PITCHLFO_H_
#define AUDIOENGINE_PITCHLFO_H_

#include "mtStructs.h"
#include <elapsedMillis.h>

// The pitch LFO when a note does not start it again, and the shape Drift: they keep a time of their own.
// Every voice has another speed, and another place in the movement, as in an instrument that has an
// oscillator for each voice. There is one in every voice, so it is kept small.
class PitchLfo
{
  public:
    void begin(int voice);
    void setMode(const strInstrument::strEnvBasedLfo& lfo, uint8_t loop);
    bool isOn() const { return isUsed; }
    void startNote();
    // With the amount, as that of envelopeGenerator. times: made from the speed of the LFO
    float get(const envelopeGenerator::strEnv& times, uint8_t shape);

  private:
    float getRandom(); // -1 to 1

    uint32_t dice = 1;
    float position = 0.0f; // 0 to 1
    float waypoints[4] = {};
    elapsedMicrosAudio sinceLast = 0;
    uint8_t voice = 0;
    bool isUsed = false, isRunning = false;
};

#endif /* AUDIOENGINE_PITCHLFO_H_ */
