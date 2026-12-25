#ifndef SOURCE_MTAUDIOUTIL_H_
#define SOURCE_MTAUDIOUTIL_H_

// Interpolates signal, with given t position in range <0, 1>
// if t == 0 returns x1
// if t == 1 returns x2
static inline int16_t interpolateCubic(int16_t x0, int16_t x1, int16_t x2, int16_t x3, float t)
{
    // Catmull-Rom: the slope at x1 is half the distance from x0 to x2
    const float a = 0.5f * (3 * (x1 - x2) + x3 - x0);
    const float b = 0.5f * (2 * x0 - 5 * x1 + 4 * x2 - x3);
    const float c = 0.5f * (x2 - x0);
    const int32_t out = x1 + (int32_t)(t * (c + t * (b + t * a)));

    return out > INT16_MAX ? INT16_MAX : (out < INT16_MIN ? INT16_MIN : out);
}

#endif
