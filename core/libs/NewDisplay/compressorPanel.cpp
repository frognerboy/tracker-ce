#include "compressorPanel.h"
#include "DisplayList.h"
#include "FT812.h"
#include "display.h"
#include <cmath>
#include <cstring>

namespace
{
// The face of the meter, and the point below it that the needle turns around
constexpr int kFaceLeft = 236, kFaceTop = 44, kFaceRight = 564, kFaceBottom = 206;
constexpr float kPivotX = 400.0f, kPivotY = 262.0f;
constexpr float kArc = 178.0f;     // its radius
constexpr float kMostAngle = 0.72f; // to each side, in radians
constexpr uint32_t kFaceColor = 0xD9CDA8, kInkColor = 0x2A241C, kRedColor = 0xB3352A;

constexpr int kKnobY = 342, kKnobRadius = 25;
constexpr float kFirstAngle = -2.36f, kAllAngles = 4.72f; // from the top

// Points to a sixteenth of a pixel, so that what turns does not jump
void vertex(float x, float y)
{
    API_VERTEX2F((int16_t)(x * 16.0f), (int16_t)(y * 16.0f));
}
void ray(float x, float y, float angle, float from, float to)
{
    const float dx = sinf(angle), dy = -cosf(angle);
    vertex(x + dx * from, y + dy * from);
    vertex(x + dx * to, y + dy * to);
}
void beginFine() { displayList::put(VERTEX_FORMAT(4)); }
void endFine()
{
    API_END();
    displayList::put(VERTEX_FORMAT(0));
}
void box(int left, int top, int right, int bottom, uint32_t color)
{
    API_COLOR(color);
    API_LINE_WIDTH(64);
    API_BEGIN(RECTS);
    API_VERTEX2F(left, top);
    API_VERTEX2F(right, bottom);
    API_END();
}
void disc(float x, float y, float radius, uint32_t color)
{
    API_COLOR(color);
    API_POINT_SIZE((uint16_t)(radius * 16.0f));
    API_BEGIN(FTPOINTS);
    vertex(x, y);
}
void write(float x, float y, const char* text, int length, int font)
{
    API_CMD_TEXT(lroundf(x), lroundf(y), fonts[font].handle, OPT_CENTERX | OPT_CENTERY, text, length);
}
// Of two colours, 0 to 256 of the second
uint32_t blend(uint32_t a, uint32_t b, int part)
{
    uint32_t color = 0;
    for (int shift = 0; shift < 24; shift += 8)
    {
        const int x = (a >> shift) & 0xff, y = (b >> shift) & 0xff;
        color |= (uint32_t)(x + (y - x) * part / 256) << shift;
    }
    return color;
}
float getNeedleAngle(float decibels)
{
    return kMostAngle * (2.0f * decibels / cMeterNeedle::kMostDecibels - 1.0f);
}
} // namespace

cPanelControl::cPanelControl(strControlProperties* properties)
  : cDisplayControl(controlIdTemplate, 1)
{
    style = properties->style;
    value = properties->value;
}

void cKnobPanel::update()
{
    const Theme& theme = display.getTheme();
    API_COLOR(theme.activeBarColors[4]);
    API_LINE_WIDTH(16);
    API_BEGIN(RECTS);
    API_VERTEX2F(0, 29);
    API_VERTEX2F(799, 423);
    API_END();

    drawMeter();
    for (int column = 0; column < data->count; column++)
    {
        drawKnob(column);
    }
}

void cKnobPanel::drawMeter() const
{
    const Theme& theme = display.getTheme();
    box(kFaceLeft - 8, kFaceTop - 8, kFaceRight + 8, kFaceBottom + 8, 0x3A3A3A);
    box(kFaceLeft - 5, kFaceTop - 5, kFaceRight + 5, kFaceBottom + 5, 0x0A0A0A);
    // The light behind it is off while the compressor is.
    box(kFaceLeft, kFaceTop, kFaceRight, kFaceBottom, data->isLit ? kFaceColor : blend(kFaceColor, 0, 150));

    API_COLOR(kInkColor);
    API_LINE_WIDTH(24);
    beginFine();
    API_BEGIN(LINE_STRIP);
    for (int i = 0; i <= 20; i++)
    {
        const float angle = getNeedleAngle(i);
        vertex(kPivotX + kArc * sinf(angle), kPivotY - kArc * cosf(angle));
    }
    API_END();
    API_BEGIN(LINES);
    for (int i = 0; i <= 20; i++)
    {
        ray(kPivotX, kPivotY, getNeedleAngle(i), kArc, kArc + (i % 4 == 0 ? 13.0f : 7.0f));
    }
    endFine();
    for (int i = 0; i <= 5; i++)
    {
        static constexpr const char* kTexts[] = { "0", "4", "8", "12", "16", "20" };
        const float angle = getNeedleAngle(4 * i);
        write(kPivotX + (kArc + 25.0f) * sinf(angle), kPivotY - (kArc + 25.0f) * cosf(angle), kTexts[i], 0, 0);
    }
    write(kPivotX, kPivotY - kArc + 46.0f, "dB", 0, 1);
    write(kPivotX, kPivotY - kArc + 68.0f, "COMPRESSION", 0, 4);

    beginFine();
    disc(kFaceRight + 40, kFaceTop + 12, 8, 0x0A0A0A);
    disc(kFaceRight + 40, kFaceTop + 12, 6, data->isLit ? theme.red : blend(theme.red, 0, 190));
    endFine();
}

void cKnobPanel::drawKnob(int column) const
{
    const Theme& theme = display.getTheme();
    const strKnobPanelData::Knob& knob = data->knobs[column];
    const float x = 100.0f * column + 50.0f, y = kKnobY;
    const uint32_t ink = theme.activeLabelsColors[0];

    int marks = 1;
    for (const char* c = knob.marks; *c != 0; c++)
    {
        marks += *c == '|';
    }
    API_COLOR(blend(theme.activeBarColors[4], ink, 130));
    API_LINE_WIDTH(16);
    beginFine();
    API_BEGIN(LINES);
    for (int i = 0; i < marks; i++)
    {
        ray(x, y, kFirstAngle + kAllAngles * i / (marks - 1), kKnobRadius + 3, kKnobRadius + 7);
    }
    API_END();
    disc(x, y, kKnobRadius, 0x0A0A0A);
    disc(x, y, kKnobRadius - 2, blend(theme.activeBarColors[4], ink, 70));
    disc(x, y, kKnobRadius - 8, blend(theme.activeBarColors[4], ink, 40));
    API_COLOR(theme.activeBarColors[0]);
    API_LINE_WIDTH(32);
    API_BEGIN(LINES);
    ray(x, y, kFirstAngle + kAllAngles * knob.position / 100, 8, kKnobRadius - 4);
    endFine();

    API_COLOR(blend(theme.activeBarColors[4], ink, 190));
    const char* text = knob.marks;
    for (int i = 0; i < marks; i++)
    {
        const int length = strcspn(text, "|");
        const float angle = kFirstAngle + kAllAngles * i / (marks - 1);
        write(x + 42.0f * sinf(angle), y - 40.0f * cosf(angle), text, length, 4);
        text += length + 1;
    }
}

void cMeterNeedle::update()
{
    const float angle = getNeedleAngle(value < 0 ? 0 : value > 100 * kMostDecibels ? kMostDecibels : value / 100.0f);
    API_SAVE_CONTEXT();
    API_SCISSOR_XY(kFaceLeft, kFaceTop);
    API_SCISSOR_SIZE(kFaceRight - kFaceLeft, kFaceBottom - kFaceTop);
    beginFine();
    API_COLOR(kRedColor);
    API_LINE_WIDTH(18);
    API_BEGIN(LINES);
    ray(kPivotX, kPivotY, angle, 40.0f, kArc + 8.0f);
    API_END();
    disc(kPivotX, kPivotY, 70.0f, 0x1A1714); // the cover of its foot
    endFine();
    API_RESTORE_CONTEXT();
}
