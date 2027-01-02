#ifndef AUDIOENGINE_TEMPOSYNCRATEVALUES_H_
#define AUDIOENGINE_TEMPOSYNCRATEVALUES_H_
#include "mtStructs.h"
const float tempoSyncRatesAmp[ENVELOPE_SPEED_AMP_COUNT] = {
    24,       16,    12,       8,      6,        4,        3,        2,
    1.5,      1,     0.75,     0.5,    0.375,    0.333333, 0.25,     0.1875,
    0.166667, 0.125, 0.083333, 0.0625, 0.041667, 0.03125,  0.020833, 0.015625
};

// Speeds of an LFO that does not follow the tempo, as many as there are in tempoSyncRatesOthers
const float freeLfoRatesHz[ENVELOPE_SPEED_OTHER_COUNT] = {
    0.05f, 0.07f, 0.1f, 0.15f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f, 1.2f, 1.5f, 2.0f,
    2.5f,  3.0f,  3.5f, 4.0f,  4.5f, 5.0f, 5.5f, 6.0f, 7.0f, 8.0f, 10.0f, 12.0f, 15.0f, 20.0f
};

const float tempoSyncRatesOthers[ENVELOPE_SPEED_OTHER_COUNT] = {
    128,    96,       64,    48,       32,     24,       16,      12,       8,        6,
    4,      3,        2,     1.5,      1,      0.75,     0.5,     0.375,    0.333333, 0.25,
    0.1875, 0.166667, 0.125, 0.083333, 0.0625, 0.041667, 0.03125, 0.020833, 0.015625
};

#endif /* AUDIOENGINE_TEMPOSYNCRATEVALUES_H_ */
