#ifndef AUDIOENGINE_MASTERENHANCER_HEADPHONECURVE_H_
#define AUDIOENGINE_MASTERENHANCER_HEADPHONECURVE_H_

// Brings the Sennheiser HD 25 close to the Harman over-ear target of 2018, with the seven filters of
// the parametric equaliser in the codec. Fitted to the mean of the measurements of oratory1990 (HD25-1
// II) and crinacle (HD 25 Plus and Aluminium) as in the AutoEq project: what is left is 0.3 dB.
namespace HeadphoneCurve
{
constexpr int kFilters = 7;
constexpr int kCoefs = 5; // b0, b1, b2, -a1, -a2, each half of its value in 20 bits with a sign

// percent: of the whole curve. In no place of the row of filters it is louder than without them, so
// that nothing is clipped.
void makeFilter(int* coefs, int filter, int percent);
}

#endif /* AUDIOENGINE_MASTERENHANCER_HEADPHONECURVE_H_ */
