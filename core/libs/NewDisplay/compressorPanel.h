#ifndef LIBS_NEWDISPLAY_COMPRESSORPANEL_H_
#define LIBS_NEWDISPLAY_COMPRESSORPANEL_H_

#include "displayControls.h"

// A row of round knobs, one above each of the screen buttons, and the meter above them. They are drawn with
// the lines and points of the display chip, so there are no pictures to keep. The needle is a control of its
// own: only that one is built again while it moves. All colours are those of the theme.
struct strKnobPanelData
{
    static constexpr int kMaxKnobs = 7;
    struct Knob
    {
        uint8_t position;  // 0 to 100
        const char* marks; // around it, with a | between them; they are spread evenly
    };
    uint8_t count;
    uint8_t meter; // BusCompressor::Meter
    bool isLit;    // the lamp: it is on
    Knob knobs[kMaxKnobs];
};

class cPanelControl : public cDisplayControl
{
  public:
    cPanelControl(strControlProperties* properties);
    void setStyle(uint32_t newStyle) override { style = newStyle; }
    void setText(const char*) override {}
    void setValue(int newValue) override { value = newValue; }
    void setColors(const uint32_t*) override {}
    void setData(void*) override {}
};

class cKnobPanel : public cPanelControl
{
  public:
    cKnobPanel(strControlProperties* properties)
      : cPanelControl(properties)
      , data((const strKnobPanelData*)properties->data)
    {
    }
    void update() override;

  private:
    void drawMeter() const;
    void drawKnob(int column) const;
    const strKnobPanelData* const data;
};

// Its value: where it is, kEnd at the end of the scale
class cMeterNeedle : public cPanelControl
{
  public:
    static constexpr int kEnd = 1000;
    using cPanelControl::cPanelControl;
    void update() override;
};

#endif /* LIBS_NEWDISPLAY_COMPRESSORPANEL_H_ */
