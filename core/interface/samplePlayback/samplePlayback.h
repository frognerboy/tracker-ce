#ifndef INTERFACE_SAMPLEPLAYBACK_H_
#define INTERFACE_SAMPLEPLAYBACK_H_

#include "core/modulesBase.h"

#include "mtSequencer.h"

#include "mtStructs.h"
#include "synthPages.h"

#undef MAX_SELECT_NODES
#define MAX_SELECT_NODES 4

const char playModeFunctLabels[playModeCount][15] = {
    "1-Shot", "Forward Loop", "Backward Loop", "Pingpong Loop",
    "Slice",  "Beat Slice",   "Wavetable",     "Granular",

};

constexpr uint8_t MAX_WAVETABLE_WINDOWS_COUNTER = 11;
constexpr uint8_t MIN_WAVETABLE_WINDOWS_COUNTER = 5;

class cSamplePlayback : public ModuleBase
{

  public:
    enum ParamsCC
    {
        kWavetablePosition_GranularPosition = 16,
        kWavetableWindow_GranularPositionLength = 17,
        kGranularShape = 18,
        kGranularLoop = 19
    };

    static constexpr int kNoTrack = -1;
    static constexpr int kNoInstrument = -1;

    virtual void update();
    virtual void start(uint32_t options);
    virtual void stop();

    virtual void initDisplayControls();
    virtual void destroyDisplayControls() {}

    cSamplePlayback()
    {
        playModeListControl = -1;
        frameControl = -1;
        wtPositionCursor = -1;
        bgLabel = -1;

        editorInstrument = nullptr;

        progressCursor = -1;
        granularCursor = -1;
        spectrumControl[0] = -1;
        spectrumControl[1] = -1;
        pointsControl = -1;
        slicePointsControl = -1;
        label[8] = { -1 };
        // popupLabel = -1;
        lastSampleLength = 0;
    }
    virtual ~cSamplePlayback() {}

    void showDefaultScreen();
    void showZoomValue();
    void showPlayModeList();
    void showTitleBar();
    void hideUselessControls();
    void resizeWaveforms();

    void setDefaultScreenFunct();
    void cancelPopups();

    void processPoints();
    void processSlicePoints();
    void showPreviewValue();
    void hidePreviewValue();

    char startPointValueText[9];
    char endPointValueText[9];
    char loopPoint1ValueText[9];
    char loopPoint2ValueText[9];
    char playTimeValueText[9];
    char equalSliceNumberText[8];
    void showStartPointValue();
    void showEndPointValue();
    void showLoopPoint1Value();
    void showLoopPoint2Value();
    void showSlicesSelectValue();
    void showSlicesAdjustValue();
    void showSlicesEqualNumberValue();
    void showSlicesPlayThruValue();

    void onEndTrackDisplay();
    void clearDisplayedTrack();

    void noteOnHandle(uint8_t channel, uint8_t note, uint8_t velocity, int16_t source);
    void noteOffHandle(uint8_t channel, uint8_t note, uint8_t velocity, int16_t source);

    void lightUpPadBoard();

    void hideLoopPoints();
    void showLoopPoints();

    void showWavetablePositionCursor();
    void hideWavetablePositionCursor();

    void selectCorrectPoints();

    void refreshLiveParams();
    void refreshGranularAutomation();
    void refreshWavetableAutomation();
    void refreshPreviewTimeLabel();

    void calcPlayProgressValue();
    void activateLabelsBorder();

    void showAutoSlicePopup();
    void setAutoSlicePopupFunct();

    void modEqualSliceNumber(int16_t val);
    void modSlicePlayThru(int16_t val);
    bool slice2ndScreenActive();

    void setDefault(uint8_t pos);
    void setDefaultStartPoint();
    void setDefaultLoopPoint1();
    void setDefaultLoopPoint2();
    void setDefaultEndPoint();
    void setDefaultZoom();
    void setDefaultSelectedSlice();
    void setDefaultEqualSliceNumber();
    void setDefaultWavetablePosition();
    void setDefaultWavetableWindow();
    void setDefaultGranularPosition();
    void setDefaultGranularLength();
    void setDefaultGranularShape();
    void setDefaultGranularLoop();

    void onControlChangeReceive(int param, int value);
    int getControlChangeDelta(ParamsCC param, int cc_value);
    void changeControlChangeParam(ParamsCC param, int delta);

    strFrameData frameData;

    strLabelData labelArrow;
    strLabelData labelDataMore;

    hControl label[8];
    hControl playModeListControl;
    hControl spectrumControl[2];
    hControl pointsControl;
    hControl slicePointsControl;
    hControl frameControl;
    hControl progressCursor;
    hControl granularCursor;
    hControl wtPositionCursor;
    hControl bgLabel;

    uint8_t selectedPlace = 6;

    //----------------------------------
    // The pages of a wavetable synth: press Sample Playback again to turn them
    void createSynthControls();
    void openSynthPage(int page); // 0 = the usual screen, 1 is the first of SynthPages
    void nextSynthPage();
    void showPageTitle(const char* title);
    void showSynthPage();
    void showSynthColumn(int column);
    void showSynthFrame();
    void hideSynthControls();
    void setSynthFunct();
    void changeSynth(int delta);
    void moveSynthSelection(int direction);
    void applySynthChange(uint32_t refresh);
    bool isSynthPageOpen() const { return synthPage != 0; }
    bool hasSynthPage(int page) const;
    bool isCompareColumn(int column) const
    {
        return synthPage == kEqPage && column == SynthPages::kCompareColumn;
    }
    void toggleEqCompare();
    void stepInstrument(int direction);

    static constexpr int kEqPage = SynthPages::kEq + 1;

    bool isOnScreen = false;
    uint8_t synthPage = 0;
    uint8_t synthColumn = 0;
    strInstrument* synthInstrument = nullptr; // the presets chosen belong to this one
    hControl synthBar[8];
    strBarData synthBarData[8];
    hControl synthFrame = -1;
    strFrameData synthFrameData;
    char synthText[8][12];

    //----------------------------------
    // spectrum + points

    enum enOverwriteSliceSource
    {
        overvwriteAutoSlice,
        overwriteEqualSlice
    };

    uint8_t refreshSpectrum = 0;
    uint8_t refreshPoints = 0;
    uint8_t refreshSlicePoints = 0;
    uint8_t currentAutoSlice = 0;
    uint8_t lastAutoSlice = 0;
    uint8_t overwriteSliceSource;

    uint8_t refreshSpectrumProgress = 0;
    uint32_t playProgressValue = 0;      // 0 - MAX_LEN_RECORD
    uint16_t playProgressInSpectrum = 0; // 0 - 600
    uint8_t loopDirection = 0;
    elapsedMicros refreshPlayProgressValue = 0;
    float playPitch = 1.0;
    bool sliceScreenMode2;
    int8_t displayedTrack = kNoTrack;
    int16_t displayedInstrument = kNoInstrument;

    strInstrument* editorInstrument = nullptr;
    uint32_t lastSampleLength = 0xFFFFFFFF;

    strZoomParams zoom;

    char zoomTextValue[7];

    char sliceSelectTextValue[11];
    char sliceAdjustTextValue[9];

    static strTrackerSpectrum spectrum[2];
    strTrackerPoints points;
    strSlicePoints slicePoints;

    wt_position_data_t wtPosition;

    strLineIndicatorSelection lineIndicatorSelection;

    //----------------------------------
    // lista play mode
    strList playModeList;

    void listPlayMode();

    char* playModeNames[playModeCount];

    //----------------------------------
    // odtwarzanie
    uint8_t currentSeqState = 0;
    uint8_t lastSeqState = 0;
    uint8_t isPlayingSample = 0;
    uint8_t isPlayingWavetable = 0;
    uint32_t currentEnvelopeWtPos;
    uint32_t lastEnvelopeWtPos;
    uint32_t currentEnvelopeGranPos;
    uint32_t lastEnvelopeGranPos;
    uint32_t currentEnvelopeGranLen = 0;
    uint32_t lastEnvelopeGranLen = 0;
    int8_t playNote = 24;
    uint8_t glidePreviewDif = 0;
    uint8_t seqReleaseFlag = 0;
    uint8_t startNoteStoppedSeq = 0;

    //----------------------------------
    // multisel
    select_node_t selectNodes[MAX_SELECT_NODES];

    void addNode(editFunct_t funct, uint8_t nodeNum);
    void removeNode(uint8_t nodeNum);
    void stepThroughNodes(int16_t value);
    void clearAllNodes();
    void cancelMultiFrame();
    //--------------------------------------
    uint8_t loadedInstrumentType = 0;
    char wavetablePositionText[7];
    char wavetableWindowSizeText[7];
    void showWavetablePosition();
    void showWavetableWindowSize();
    char waveOsc2Text[8];
    void showWaveSmooth();
    void showWaveOsc2();
    void modWaveSmooth(int16_t val);
    void modWaveOsc2(int16_t val);
    uint16_t convertWavetableWindowsCounterToSize(uint8_t cnt);
    uint8_t convertWavetableWindowsSizeToCounter(uint16_t size);
    uint8_t wavetableWindowsCounter = 11;
    uint8_t refreshWavetablePosition;

    void processWavetableCursor(uint32_t position);

    char granularPositionTextValue[15];
    char grainLengthTextValue[15];
    char shapeText[15];
    char loopTypeText[15];

    uint16_t granularPositionInSpectrum;
    float grainLengthMs;

    void showGranularPositionValue();
    void showGrainLengthValue();
    void showShapeText();
    void showLoopTypeText();

    float samplePosToTime(uint32_t pos);

    void formatTimeSeconds(char* destBuffer, size_t destBufferSize, float value);
};

extern cSamplePlayback samplePlayback;

#endif /* INTERFACE_SAMPLEPLAYBACK_H_ */
