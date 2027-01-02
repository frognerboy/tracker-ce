#include "compressorPanel.h"
#include "DisplayList.h"
#include "FT812.h"
#include "bus_compressor.h"
#include "util_math.h"
#include "display.h"
#include <cmath>
#include <cstring>

// Flash is short, and time is not: this is drawn when a knob is turned.
#define ONE_COPY __attribute__((noinline))

namespace
{
// The face of the meter, and the point below it that the needle turns around
constexpr int kFaceLeft = 236, kFaceTop = 44, kFaceRight = 564, kFaceBottom = 206;
constexpr float kPivotX = 400.0f, kPivotY = 262.0f;
constexpr float kArc = 178.0f;     // its radius
constexpr float kMostAngle = 0.72f; // to each side, in radians
constexpr float kEndOfVu = 1.4125375f; // +3 dB

constexpr int kKnobY = 342, kKnobRadius = 24;
constexpr float kFirstAngle = -2.36f, kAllAngles = 4.72f; // from the top

// Points to a sixteenth of a pixel, so that what turns does not jump
ONE_COPY void vertex(float x, float y)
{
    API_VERTEX2F((int16_t)(x * 16.0f), (int16_t)(y * 16.0f));
}
ONE_COPY void ray(float x, float y, float angle, float from, float to)
{
    const float dx = sinf(angle), dy = -cosf(angle);
    vertex(x + dx * from, y + dy * from);
    vertex(x + dx * to, y + dy * to);
}
ONE_COPY void beginFine() { displayList::put(VERTEX_FORMAT(4)); }
ONE_COPY void endFine()
{
    API_END();
    displayList::put(VERTEX_FORMAT(0));
}
ONE_COPY void box(int left, int top, int right, int bottom, uint32_t color)
{
    API_COLOR(color);
    API_LINE_WIDTH(64);
    API_BEGIN(RECTS);
    API_VERTEX2F(left, top);
    API_VERTEX2F(right, bottom);
    API_END();
}
ONE_COPY void disc(float x, float y, float radius, uint32_t color)
{
    API_COLOR(color);
    API_POINT_SIZE((uint16_t)(radius * 16.0f));
    API_BEGIN(FTPOINTS);
    vertex(x, y);
}
ONE_COPY void write(float x, float y, const char* text, int length, int font)
{
    API_CMD_TEXT(lroundf(x), lroundf(y), fonts[font].handle, OPT_CENTERX | OPT_CENTERY, text, length);
}
// Of two colours, 0 to 256 of the second
ONE_COPY uint32_t blend(uint32_t a, uint32_t b, int part)
{
    uint32_t color = 0;
    for (int shift = 0; shift < 24; shift += 8)
    {
        const int x = (a >> shift) & 0xff, y = (b >> shift) & 0xff;
        color |= (uint32_t)(x + (y - x) * part / 256) << shift;
    }
    return color;
}
float getNeedleAngle(float position) { return kMostAngle * (2.0f * position - 1.0f); }

uint32_t getBack() { return display.getTheme().activeBarColors[4]; }
ONE_COPY uint32_t getInk(int part = 256) { return blend(getBack(), display.getTheme().activeLabelsColors[0], part); }
uint32_t getFace() { return getInk(14); }
uint32_t getEdge() { return getInk(70); }

void framedBox(int left, int top, int right, int bottom, uint32_t color)
{
    box(left - 2, top - 2, right + 2, bottom + 2, getEdge());
    box(left, top, right, bottom, color);
}
ONE_COPY void arc(float from, float to, int width, uint32_t color)
{
    API_COLOR(color);
    API_LINE_WIDTH(width);
    beginFine();
    API_BEGIN(LINE_STRIP);
    for (int i = 0; i <= 16; i++)
    {
        const float angle = getNeedleAngle(from + (to - from) * i / 16);
        vertex(kPivotX + kArc * sinf(angle), kPivotY - kArc * cosf(angle));
    }
    endFine();
}
ONE_COPY void scaleMark(float position, float length, int number, uint32_t color)
{
    const float angle = getNeedleAngle(position);
    API_COLOR(color);
    API_LINE_WIDTH(24);
    beginFine();
    API_BEGIN(LINES);
    ray(kPivotX, kPivotY, angle, kArc, kArc + length);
    endFine();
    if (number >= 0)
    {
        char text[4];
        sprintf(text, "%d", number);
        write(kPivotX + (kArc + 25.0f) * sinf(angle), kPivotY - (kArc + 25.0f) * cosf(angle), text, 0, 0);
    }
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
    API_COLOR(getBack());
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
    framedBox(kFaceLeft - 6, kFaceTop - 6, kFaceRight + 6, kFaceBottom + 6, getFace());
    const uint32_t ink = getInk(data->isLit ? 256 : 110); // its light is off while the compressor is
    const bool isVu = data->meter != BusCompressor::kReductionMeter;
    if (isVu)
    {
        static constexpr int8_t kMarks[] = { -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 };
        const uint32_t red = data->isLit ? theme.red : blend(getBack(), theme.red, 110);
        arc(0.0f, 1.0f / kEndOfVu, 24, ink);
        arc(1.0f / kEndOfVu, 1.0f, 44, red);
        for (int mark : kMarks)
        {
            const bool hasNumber = mark != -2 && mark != -1 && mark != 1;
            scaleMark(powf(10.0f, mark * 0.05f) / kEndOfVu, 13.0f, hasNumber ? abs(mark) : -1, mark > 0 ? red : ink);
        }
    }
    else
    {
        arc(0.0f, 1.0f, 24, ink);
        for (int mark = 0; mark <= 20; mark++)
        {
            const bool isBig = mark % 4 == 0;
            scaleMark(mark / 20.0f, isBig ? 13.0f : 7.0f, isBig ? mark : -1, ink);
        }
    }
    static constexpr const char* kNames[] = { "INPUT", "REDUCTION", "OUTPUT" };
    API_COLOR(ink);
    write(kPivotX, kPivotY - kArc + 46.0f, isVu ? "VU" : "dB", 0, 1);
    write(kPivotX, kPivotY - kArc + 68.0f, kNames[data->meter], 0, 4);

    for (int i = 0; i < BusCompressor::kMetersCount; i++)
    {
        const int y = 62 + 48 * i;
        const bool isChosen = i == data->meter;
        framedBox(614, y - 15, 760, y + 15, isChosen ? theme.activeBarColors[0] : getFace());
        API_COLOR(isChosen ? getBack() : getInk(170));
        write(687, y, kNames[i], 0, 0);
    }
    API_COLOR(getInk(130));
    write(687, 199, "SHIFT + LEFT/RIGHT", 0, 4);
    write(118, 164, "ON", 0, 4);
    API_COLOR(getInk());
    write(118, 72, "STEREO BUS", 0, 1);
    write(118, 96, "COMPRESSOR", 0, 1);
    beginFine();
    disc(118, 140, 9, getEdge());
    disc(118, 140, 7, data->isLit ? theme.red : blend(getBack(), theme.red, 60));
    endFine();
}

void cKnobPanel::drawKnob(int column) const
{
    const strKnobPanelData::Knob& knob = data->knobs[column];
    const float x = 100.0f * column + 50.0f, y = kKnobY;

    int marks = 1;
    for (const char* c = knob.marks; *c != 0; c++)
    {
        marks += *c == '|';
    }
    API_COLOR(getInk(130));
    API_LINE_WIDTH(16);
    beginFine();
    API_BEGIN(LINES);
    for (int i = 0; i < marks; i++)
    {
        ray(x, y, kFirstAngle + kAllAngles * i / (marks - 1), kKnobRadius + 3, kKnobRadius + 7);
    }
    API_END();
    disc(x, y, kKnobRadius, getEdge());
    disc(x, y, kKnobRadius - 1.5f, getFace());
    API_COLOR(display.getTheme().activeBarColors[0]);
    API_LINE_WIDTH(32);
    API_BEGIN(LINES);
    ray(x, y, kFirstAngle + kAllAngles * knob.position / 100, 8, kKnobRadius - 4);
    endFine();

    API_COLOR(getInk(190));
    const char* text = knob.marks;
    for (int i = 0; i < marks; i++)
    {
        const int length = strcspn(text, "|");
        const float angle = kFirstAngle + kAllAngles * i / (marks - 1);
        write(x + 39.0f * sinf(angle), y - 40.0f * cosf(angle), text, length, 4);
        text += length + 1;
    }
}

void cMeterNeedle::update()
{
    const float angle = getNeedleAngle(clamp<int>(value, 0, kEnd * 104 / 100) / (float)kEnd) /* a little past the end is its stop */;
    API_SAVE_CONTEXT();
    API_SCISSOR_XY(kFaceLeft, kFaceTop);
    API_SCISSOR_SIZE(kFaceRight - kFaceLeft, kFaceBottom - kFaceTop);
    beginFine();
    API_COLOR(display.getTheme().activeBarColors[0]);
    API_LINE_WIDTH(24);
    API_BEGIN(LINES);
    ray(kPivotX, kPivotY, angle, 40.0f, kArc + 8.0f);
    API_END();
    disc(kPivotX, kPivotY, 70.0f, getEdge()); // the cover of its foot
    endFine();
    API_RESTORE_CONTEXT();
}
