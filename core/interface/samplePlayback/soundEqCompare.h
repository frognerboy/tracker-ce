#ifndef INTERFACE_SOUNDEQCOMPARE_H_
#define INTERFACE_SOUNDEQCOMPARE_H_

#include <elapsedMillis.h>
#include "mtStructs.h"
#include "sound_eq.h"

// Before and after on the page of the Sound EQ. "Before" is the sound as it was when the page was
// opened, played as loud as it is now: louder always seems better. All of it runs in the main loop,
// on a moment of what the audio plays.
class SoundEqCompare
{
  public:
    void open(int instrument);
    void close();
    bool isOpenFor(int instrument) const { return isOpen && instrument == index; }

    void update(); // of the main loop
    void toggle();
    void showAfter(); // when something is changed
    void revert();    // puts back what it was

    bool isBeforeHeard() const { return isBefore; }
    bool isChanged() const;
    float getGain() const { return gain; }

  private:
    void listen();
    void measure();
    double loudness(const SoundEqParams& params) const;

    uint8_t index = 0;
    bool isOpen = false;
    bool isBefore = false;
    bool hasSamples = false;
    uint8_t voice = 0;
    SoundEqParams before = {};
    uint8_t volumeBefore = 0;
    SoundEqParams measured = {}; // the settings that the sums belong to
    float sumBefore = 0, sumAfter = 0;
    float gain = 1.0f;
    elapsedMillis sinceListening;
};

extern SoundEqCompare soundEqCompare;

#endif /* INTERFACE_SOUNDEQCOMPARE_H_ */
