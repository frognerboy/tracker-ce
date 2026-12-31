#ifndef INTERFACE_SYNTHPAGES_H_
#define INTERFACE_SYNTHPAGES_H_

#include "mtStructs.h"

// What the pages of a wavetable synth show and change, apart from the drawing.
namespace SynthPages
{
enum Page
{
    kQuickEdit,
    kWaves,
    kLevels,
    kTimes,
    kEnvelope,
    kLfo,
    kTransient,
    kPageCount
};
constexpr int kColumns = 8;

const char* title(int page);
const char* label(int page, int column);

struct View
{
    char text[12];
    int bar; // 0-100
};
View show(const strInstrument& instrument, int page, int column);

// These return the parts to send to the voices again, as for setRefreshBit.
uint32_t change(strInstrument& instrument, int page, int column, int delta);
uint32_t setDefault(strInstrument& instrument, int page, int column);

// Sounds and shapes are chosen first and loaded with a second press, so that turning the knob does
// not overwrite anything.
bool isPreset(int page, int column);
uint32_t loadPreset(strInstrument& instrument, int page, int column);
void resetChoice(); // when another instrument is shown
int soundCount();
int shapeCount();
} // namespace SynthPages

#endif /* INTERFACE_SYNTHPAGES_H_ */
