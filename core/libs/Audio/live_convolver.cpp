#include "live_convolver.h"
#include "config.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// On the Cortex-M4 a multiply and an add take less time than the combined instruction.
#pragma GCC optimize("O3", "fp-contract=off")

namespace
{
constexpr int kLargest = 512; // real samples
float twiddles[kLargest * 3 / 4 + 1][2];
float work[2][kLargest + 2];

void initTwiddles()
{
    for (int i = 0; i <= kLargest * 3 / 4; i++)
    {
        twiddles[i][0] = cosf(2.0f * 3.14159265f * i / kLargest);
        twiddles[i][1] = -sinf(2.0f * 3.14159265f * i / kLargest);
    }
}

// Complex, radix 4, sizes 64 and 256. The result is in the buffer that is returned.
AUDIO_CORE_RAM float* transform(float* from, float* to, int size, bool inverse)
{
    const float sign = inverse ? -1.0f : 1.0f;
    const int twiddleStep = kLargest / size;
    int stride = 1;
    for (int length = size; length > 1; length /= 4)
    {
        const int quarter = length / 4;
        for (int p = 0; p < quarter; p++)
        {
            const int t = p * stride * twiddleStep;
            const float c1 = twiddles[t][0], s1 = twiddles[t][1] * sign;
            const float c2 = twiddles[2 * t][0], s2 = twiddles[2 * t][1] * sign;
            const float c3 = twiddles[3 * t][0], s3 = twiddles[3 * t][1] * sign;
            const float* a = from + 2 * stride * p;
            const float* b = a + 2 * stride * quarter;
            const float* c = b + 2 * stride * quarter;
            const float* d = c + 2 * stride * quarter;
            float* y = to + 2 * stride * 4 * p;
            float* y1 = y + 2 * stride;
            float* y2 = y1 + 2 * stride;
            float* y3 = y2 + 2 * stride;
            for (int q = 0; q < stride; q++)
            {
                const float acr = a[0] + c[0], aci = a[1] + c[1];
                const float amr = a[0] - c[0], ami = a[1] - c[1];
                const float bdr = b[0] + d[0], bdi = b[1] + d[1];
                const float bmr = (b[1] - d[1]) * sign, bmi = (d[0] - b[0]) * sign;
                a += 2, b += 2, c += 2, d += 2;
                y[0] = acr + bdr;
                y[1] = aci + bdi;
                y += 2;
                float re = amr + bmr, im = ami + bmi;
                y1[0] = re * c1 - im * s1;
                y1[1] = re * s1 + im * c1;
                y1 += 2;
                re = acr - bdr, im = aci - bdi;
                y2[0] = re * c2 - im * s2;
                y2[1] = re * s2 + im * c2;
                y2 += 2;
                re = amr - bmr, im = ami - bmi;
                y3[0] = re * c3 - im * s3;
                y3[1] = re * s3 + im * c3;
                y3 += 2;
            }
        }
        stride *= 4;
        std::swap(from, to);
    }
    return from;
}

// size real samples in work[0] -> size / 2 + 1 bins
AUDIO_CORE_RAM float* forward(int size)
{
    const int half = size / 2;
    float* z = transform(work[0], work[1], half, false);
    const int step = kLargest / size;
    const float re0 = z[0], im0 = z[1];
    z[0] = re0 + im0;
    z[1] = 0.0f;
    z[2 * half] = re0 - im0;
    z[2 * half + 1] = 0.0f;
    float *a = z + 2, *b = z + 2 * half - 2;
    for (int k = 1; k <= half / 2; k++, a += 2, b -= 2)
    {
        const float c = twiddles[k * step][0], s = twiddles[k * step][1];
        const float er = 0.5f * (a[0] + b[0]), ei = 0.5f * (a[1] - b[1]);
        const float dr = 0.5f * (a[1] + b[1]), di = 0.5f * (b[0] - a[0]);
        const float tr = dr * c - di * s, ti = dr * s + di * c;
        a[0] = er + tr;
        a[1] = ei + ti;
        b[0] = er - tr;
        b[1] = ti - ei;
    }
    return z;
}

// size / 2 + 1 bins in work[0] -> size real samples, times size / 2
AUDIO_CORE_RAM float* backward(int size)
{
    const int half = size / 2;
    float* z = work[0];
    const int step = kLargest / size;
    const float first = z[0], last = z[2 * half];
    z[0] = 0.5f * (first + last);
    z[1] = 0.5f * (first - last);
    float *a = z + 2, *b = z + 2 * half - 2;
    for (int k = 1; k <= half / 2; k++, a += 2, b -= 2)
    {
        const float c = twiddles[k * step][0], s = -twiddles[k * step][1];
        const float er = 0.5f * (a[0] + b[0]), ei = 0.5f * (a[1] - b[1]);
        const float tr = 0.5f * (a[0] - b[0]), ti = 0.5f * (a[1] + b[1]);
        const float dr = tr * c - ti * s, di = tr * s + ti * c;
        a[0] = er - di;
        a[1] = ei + dr;
        b[0] = er + di;
        b[1] = dr - ei;
    }
    return transform(work[0], work[1], half, true);
}

inline int32_t dualRe(int32_t sum, uint32_t x, uint32_t h)
{
#if defined(__arm__)
    asm("smlsd %0, %1, %2, %0" : "+r"(sum) : "r"(x), "r"(h));
    return sum;
#else
    return sum + (int16_t)x * (int16_t)h - (int16_t)(x >> 16) * (int16_t)(h >> 16);
#endif
}

inline int32_t dualIm(int32_t sum, uint32_t x, uint32_t h)
{
#if defined(__arm__)
    asm("smladx %0, %1, %2, %0" : "+r"(sum) : "r"(x), "r"(h));
    return sum;
#else
    return sum + (int16_t)x * (int16_t)(h >> 16) + (int16_t)(x >> 16) * (int16_t)h;
#endif
}

// For each bin, the sum over all parts: newest input with the first part, and so on
AUDIO_CORE_RAM void multiply(const int16_t (*input)[2],
                             int inputStride,
                             const int16_t (*response)[2],
                             int responseStride,
                             int parts,
                             int bins,
                             const float* gains,
                             float* out)
{
    for (int bin = 0; bin < bins; bin++)
    {
        const uint32_t* x = (const uint32_t*)input;
        const uint32_t* h = (const uint32_t*)response;
        int32_t re = 0, im = 0;
        for (int i = parts; i > 0; i -= 4)
        {
            uint32_t x0 = x[0], h0 = h[0];
            re = dualRe(re, x0, h0), im = dualIm(im, x0, h0);
            x0 = x[1], h0 = h[1];
            re = dualRe(re, x0, h0), im = dualIm(im, x0, h0);
            x0 = x[2], h0 = h[2];
            re = dualRe(re, x0, h0), im = dualIm(im, x0, h0);
            x0 = x[3], h0 = h[3];
            re = dualRe(re, x0, h0), im = dualIm(im, x0, h0);
            x += 4, h += 4;
        }
        const float gain = *gains++;
        *out++ = re * gain;
        *out++ = im * gain;
        input += inputStride;
        response += responseStride;
    }
}

inline int16_t toShort(float value)
{
    value += value >= 0.0f ? 0.5f : -0.5f;
    return (int16_t)(value > 32767.0f ? 32767.0f : value < -32767.0f ? -32767.0f : value);
}

// Half-band filter of two allpass chains, as in tape.cpp
constexpr float kA0 = 0.0798664f, kA1 = 0.5453536f, kB0 = 0.2838293f, kB1 = 0.8344119f;

inline float halve(float first, float second, float* s)
{
    const float b = kB0 * (first - s[1]) + s[0];
    s[2] = kB1 * (b - s[2]) + s[1];
    s[0] = first;
    s[1] = b;
    const float a = kA0 * (second - s[4]) + s[3];
    s[5] = kA1 * (a - s[5]) + s[4];
    s[3] = second;
    s[4] = a;
    return 0.5f * (s[2] + s[5]);
}

// A full-scale tone uses half of the 16 bits
constexpr float kInputScale = 32767.0f / 2.0f / 32768.0f;
} // namespace

void LiveConvolver::init(Spectra* newMemory)
{
    memory = newMemory;
    initTwiddles();
    parts = 0;
    clear();
}

AUDIO_CORE_RAM void LiveConvolver::clear()
{
    memset(inputDown, 0, sizeof(inputDown));
    memset(outputUp, 0, sizeof(outputUp));
    memset(previous, 0, sizeof(previous));
    memset(lateBuffer, 0, sizeof(lateBuffer));
    memset(lateOut, 0, sizeof(lateOut));
    memset(memory->earlyInput, 0, sizeof(memory->earlyInput));
    memset(memory->lateInput, 0, sizeof(memory->lateInput));
    memset(memory->lateSum, 0, sizeof(memory->lateSum));
    earlyPosition = latePosition = phase = outIndex = blocksToIdle = 0;
}

void LiveConvolver::beginResponse()
{
    memset(memory->response, 0, sizeof(memory->response));
    memset(responseDown, 0, sizeof(responseDown));
    responseCount = 0;
}

void LiveConvolver::addToResponse(const int16_t* samples, int count, int stride)
{
    for (int i = 0; i + 1 < count && responseCount < kMaxTaps; i += 2)
    {
        memory->response[responseCount++] =
          halve(samples[i * stride], samples[(i + 1) * stride], responseDown);
    }
}

void LiveConvolver::loadParts(
  const float* taps, int size, int count, int16_t (*bins)[2], float inputScale, float* gains)
{
    // Twice: the first time for the largest sum that the parts of a bin can come to, which has to
    // fit 32 bits together with the input.
    memset(gains, 0, (size + 1) * sizeof(float));
    for (const bool isStoring : { false, true })
    {
        for (int part = 0; part < count; part++)
        {
            memcpy(work[0], taps + part * size, size * sizeof(float));
            memset(work[0] + size, 0, size * sizeof(float));
            const float* spectrum = forward(2 * size);
            for (int bin = 0; bin <= size; bin++)
            {
                const float re = spectrum[2 * bin], im = spectrum[2 * bin + 1];
                if (isStoring)
                {
                    bins[bin * count + part][0] = toShort(re * gains[bin]);
                    bins[bin * count + part][1] = toShort(im * gains[bin]);
                }
                else
                {
                    gains[bin] += fabsf(re) + fabsf(im);
                }
            }
        }
        for (int bin = 0; bin <= size; bin++)
        {
            // First the scale, then what undoes it, the one of the input and the transform's size
            gains[bin] = isStoring ? 1.0f / (gains[bin] * inputScale * size)
                                   : 32000.0f / std::max(1e-6f, gains[bin]);
        }
    }
}

void LiveConvolver::endResponse()
{
    float* taps = memory->response;

    // Fade a longer one out at the end
    constexpr int kFade = kMaxTaps / 4;
    for (int i = 0; responseCount >= kMaxTaps && i < kFade; i++)
    {
        const float gain = (float)(kFade - i) / kFade;
        taps[kMaxTaps - kFade + i] *= gain * gain;
    }

    // As loud whatever was loaded: a short noise burst comes out with the energy it went in with
    float energy = 1e-9f;
    for (int i = 0; i < kMaxTaps; i++)
    {
        energy += taps[i] * taps[i];
    }
    const float level = 1.0f / sqrtf(energy);
    for (int i = 0; i < kMaxTaps; i++)
    {
        taps[i] *= level;
    }

    parts = 0;
    for (int part = 0; part < kLateParts; part++)
    {
        const float* piece = taps + kEarlyParts * kHop + part * kLateHop;
        if (std::any_of(piece, piece + kLateHop, [](float x) { return fabsf(x) > 1e-6f; }))
        {
            parts = (part + 4) & ~3; // multiply() takes four at a time
        }
    }

    loadParts(taps,
              kHop,
              kEarlyParts,
              memory->earlyResponse[0],
              kInputScale / kHop,
              memory->earlyGain);
    loadParts(taps + kEarlyParts * kHop,
              kLateHop,
              kLateParts,
              memory->lateResponse[0],
              kInputScale / kLateHop,
              memory->lateGain);
    clear();
}

// One of four equal shares of the work for the long pieces
AUDIO_CORE_RAM void LiveConvolver::lateWork()
{
    constexpr int kBins = kLateHop + 1;
    constexpr int kFirstBins = kBins / 2;
    switch (phase)
    {
        case 0:
        {
            memcpy(work[0], lateBuffer, sizeof(lateBuffer));
            memcpy(lateBuffer, lateBuffer + kLateHop, kLateHop * sizeof(float));
            const float* spectrum = forward(2 * kLateHop);
            latePosition = latePosition == 0 ? kLateParts - 1 : latePosition - 1;
            const float scale = kInputScale / kLateHop;
            for (int bin = 0; bin < kBins; bin++)
            {
                int16_t(*x)[2] = memory->lateInput[bin];
                x[latePosition][0] = x[latePosition + kLateParts][0] =
                  toShort(spectrum[2 * bin] * scale);
                x[latePosition][1] = x[latePosition + kLateParts][1] =
                  toShort(spectrum[2 * bin + 1] * scale);
            }
            break;
        }
        case 1:
            multiply(&memory->lateInput[0][latePosition],
                     2 * kLateParts,
                     memory->lateResponse[0],
                     kLateParts,
                     parts,
                     kFirstBins,
                     memory->lateGain,
                     memory->lateSum);
            break;
        case 2:
            multiply(&memory->lateInput[kFirstBins][latePosition],
                     2 * kLateParts,
                     memory->lateResponse[kFirstBins],
                     kLateParts,
                     parts,
                     kBins - kFirstBins,
                     memory->lateGain + kFirstBins,
                     memory->lateSum + 2 * kFirstBins);
            break;
        case 3:
        {
            memcpy(work[0], memory->lateSum, sizeof(memory->lateSum));
            const float* samples = backward(2 * kLateHop) + kLateHop;
            float* out = lateOut[1 - outIndex];
            memcpy(out, samples, kLateHop * sizeof(float));
            break;
        }
    }
}

AUDIO_CORE_RAM void LiveConvolver::process(const int16_t* in, float* out)
{
    constexpr int kTailBlocks = kMaxTaps / kHop + 12;

    float half[kHop];
    int32_t any = 0;
    for (int i = 0; i < kHop; i++)
    {
        any |= in[2 * i] | in[2 * i + 1];
        half[i] = halve(in[2 * i], in[2 * i + 1], inputDown);
    }
    if (any)
    {
        blocksToIdle = kTailBlocks;
    }
    else if (blocksToIdle > 0 && --blocksToIdle == 0)
    {
        clear();
    }
    if (blocksToIdle == 0)
    {
        memset(out, 0, kBlock * sizeof(float));
        return;
    }

    // The long pieces: what was collected until now is worked on during the next four blocks,
    // and is heard in the four after that.
    lateWork();
    memcpy(lateBuffer + kLateHop + phase * kHop, half, sizeof(half));

    // The short ones: heard in this very block
    memcpy(work[0], previous, sizeof(previous));
    memcpy(work[0] + kHop, half, sizeof(half));
    memcpy(previous, half, sizeof(half));
    const float* spectrum = forward(2 * kHop);
    earlyPosition = earlyPosition == 0 ? kEarlyParts - 1 : earlyPosition - 1;
    const float scale = kInputScale / kHop;
    for (int bin = 0; bin <= kHop; bin++)
    {
        int16_t(*x)[2] = memory->earlyInput[bin];
        x[earlyPosition][0] = x[earlyPosition + kEarlyParts][0] =
          toShort(spectrum[2 * bin] * scale);
        x[earlyPosition][1] = x[earlyPosition + kEarlyParts][1] =
          toShort(spectrum[2 * bin + 1] * scale);
    }
    multiply(&memory->earlyInput[0][earlyPosition],
             2 * kEarlyParts,
             memory->earlyResponse[0],
             kEarlyParts,
             kEarlyParts,
             kHop + 1,
             memory->earlyGain,
             work[0]);
    const float* early = backward(2 * kHop) + kHop;
    const float* late = lateOut[outIndex] + phase * kHop;

    float* s = outputUp;
    for (int i = 0; i < kHop; i++)
    {
        const float x = early[i] + late[i];
        const float a = kA0 * (x - s[1]) + s[0];
        s[2] = kA1 * (a - s[2]) + s[1];
        s[0] = x;
        s[1] = a;
        const float b = kB0 * (x - s[4]) + s[3];
        s[5] = kB1 * (b - s[5]) + s[4];
        s[3] = x;
        s[4] = b;
        *out++ = s[2];
        *out++ = s[5];
    }

    if (++phase == 4)
    {
        phase = 0;
        outIndex = 1 - outIndex;
    }
}
