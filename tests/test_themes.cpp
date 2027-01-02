// The colour schemes: what the firmware makes of each file, next to Anniversary, and if it can be read
#include "ThemeManager.h"
#include "Themes.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

static int failures = 0;
#define CHECK(x) \
    do { bool checked_ = (x); if (!checked_) printf("  FAIL  %s\n", #x); failures += !checked_; } while (0)

static double light(uint32_t c)
{
    double sum = 0;
    const double part[] = { 0.0722, 0.7152, 0.2126 };
    for (int i = 0; i < 3; i++)
    {
        const double v = (c >> 8 * i & 0xff) / 255.0;
        sum += part[i] * (v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
    }
    return sum;
}
static double contrast(uint32_t a, uint32_t b)
{
    const double x = light(a), y = light(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

static void look(const char* name, const Theme& t)
{
    const uint32_t* const p = t.patternTrackerColors;
    const int before = failures;
    // Areas are dark
    for (uint32_t c : { t.backgroundColor, t.topBarLabelColors[1], t.activeBarColors[3], t.activeBarColors[4], t.activeListColors[3], t.inactiveListColors[3], t.songPlayerColors[3], p[1], p[11], p[12], t.stepPopupListColor[3] })
        CHECK(light(c) < 0.012);
    // A note is far brighter than an empty step, which can still be seen
    for (int i = 2; i <= 5; i++) CHECK(contrast(p[i], p[1]) > 6.5 && contrast(p[i + 4], p[1]) > 1.6 && contrast(p[i + 4], p[1]) < 3.2);
    CHECK(contrast(p[16], p[1]) > 7); // the numbers of the steps
    CHECK(contrast(p[0], p[19]) > 6); // the names of the tracks
    CHECK(contrast(p[14], p[10]) > 4 && contrast(p[14], p[17]) > 4 && contrast(p[14], p[18]) > 4); // selected steps
    for (const uint32_t* c : { t.topBarLabelColors, t.activeLabelsColors, t.activeButtonLabelsColors, t.highlightedButtonLabelsColors, t.moreButtonColors })
        CHECK(contrast(c[0], c[1]) > 4.5);
    CHECK(contrast(t.redButtonLabelsColors[0], t.redButtonLabelsColors[1]) > 3);
    CHECK(contrast(t.activeListColors[4], t.activeListColors[3]) > 7 && contrast(t.stepPopupListColor[4], t.stepPopupListColor[3]) > 7);
    CHECK(contrast(t.activeBarColors[0], t.activeBarColors[4]) > 7 && light(t.activeBarColors[0]) < 0.62); // no white areas
    CHECK(contrast(t.frameColors[0], p[1]) > 3);
    CHECK(contrast(t.waveformColors[0], t.backgroundColor) > 6);
    printf("  %s  %s\n", failures == before ? "ok  " : "FAIL", name);
}

int main(int count, char** files)
{
    look("Original", themeDefault);
    look("Monochrome", themeWhiteout);
    look("Anniversary", themeAnniversary);
    CHECK(count > 13);
    for (int i = 1; i < count; i++)
    {
        static char text[65536];
        static Theme t;
        FILE* f = fopen(files[i], "rb");
        const size_t size = f ? fread(text, 1, sizeof(text), f) : 0;
        if (f) fclose(f);
        CHECK(size > 0 && size < 8192); // what the firmware has room for
        CHECK(ThemeManager::parseThemeJson(text, size, t));
        look(strrchr(files[i], '/') + 1, t);
    }
    printf(failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures != 0;
}
