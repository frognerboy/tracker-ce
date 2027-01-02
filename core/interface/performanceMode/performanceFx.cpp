

#include "mtAudioEngine.h"
#include "mtSequencer.h"

#include "performanceFx.h"

#include "performanceEngine.h"

// INSTRUKCJA DODAWANIA FXa
// 1. Dodaj odpowiednią pozycje enuma w odpowiednim jego miejscu
// 2. Powiel blok tworzący obiekt dowolnego dzialającego juz fxa
// 3. W nowo utworzonym:
//	  - Pozmieniaj nazwy zmiennych/funkcji na odpowiednie
// 	  - Przypisz prawidlowe funkcje i parametry struktury
//    - przypisz wartosc enuma i nazwe do wyswietlania w interfejsie

// enum okreslajacy kolejnosic i ilosc efektow oraz niepowtarzalne id efektu
enum
{
    mtPerfFxNone,
    //------------------------- \/ ---
    mtPerfFxVolume,
    mtPerfPanning,
    mtPerfTune,
    mtPerfLowPass,
    mtPerfHighPass,
    mtPerfBandPass,
    mtPerfDelaySend,
    mtPerfReverbSend,
    mtPerfSamplePosition,
    mtPerfSampleEnd,
    mtPerfSamplePlayback,
    mtPerfVolumeLfoSpeed,
    mtPerfPanningLfoSpeed,
    mtPerfFinetuneLfoSpeed,
    mtPerfFilterfoSpeed,
    mtPerfGranWtfoSpeed,
    mtPerfStepStutter,
    mtPerfPatternPlayMode,
    mtPerfPatternLength,
    mtPerfBitDepth,
    mtPerfOverdrive,

#ifdef FEATURE_SYNTH
    mtPerfSynth1ReverbSend,
    mtPerfSynth2ReverbSend,
    mtPerfSynth3ReverbSend,

    mtPerfSynth1DelaySend,
    mtPerfSynth2DelaySend,
    mtPerfSynth3DelaySend,

    mtPerfSynth1Macro1,
    mtPerfSynth1Macro2,
    mtPerfSynth1Macro3,
    mtPerfSynth1Macro4,
    mtPerfSynth1Macro5,
    mtPerfSynth1Macro6,

    mtPerfSynth2Macro1,
    mtPerfSynth2Macro2,
    mtPerfSynth2Macro3,
    mtPerfSynth2Macro4,
    mtPerfSynth2Macro5,
    mtPerfSynth2Macro6,

    mtPerfSynth3Macro1,
    mtPerfSynth3Macro2,
    mtPerfSynth3Macro3,
    mtPerfSynth3Macro4,
    mtPerfSynth3Macro5,
    mtPerfSynth3Macro6,
#endif
    mtPerfVarispeed,
    mtPerfTapeStop,
    mtPerfRecord,
    //--- dodwac efekty powyzej /\ ---
    performanceFxesCount
};

cPerformEngine performance(performanceFxesCount, performanceDataSource, performanceDataSourceCount);

//##################################################################################
//##################################################################################
//########## NONE ########################################################################
void noneSet([[maybe_unused]] uint8_t track, [[maybe_unused]] int16_t value)
{
}
void noneClear([[maybe_unused]] uint8_t track)
{
}
const fxSetup noneSetup = { -100, 100, nullptr };

cPerformFx nonePerfFx(mtPerfFxNone, "", noneSet, noneClear, &noneSetup);

//########## VOLUME ########################################################################
void volumeSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeVolumePerformanceMode(value);
    }
    sequencer.setPerformanceMidiVolume(track, value);
}
void volumeClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endVolumePerformanceMode();
    }
    sequencer.setPerformanceMidiVolume(track, 0);
}
const fxSetup volumeSetup = { -100, 100, nullptr };

cPerformFx volumePerfFx(mtPerfFxVolume, "Volume/Velocity", volumeSet, volumeClear, &volumeSetup);

//########## PANNING ########################################################################
void panningSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changePanningPerformanceMode(value);
    }
}
void panningClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endPanningPerformanceMode();
    }
}
const fxSetup panningSetup = { -100, 100, nullptr };

cPerformFx panningPerfFx(mtPerfPanning, "Sample panning", panningSet, panningClear, &panningSetup);

//########## BIT DEPTH ######################################################################
void bitDepthSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeBitDepthPerformanceMode(value);
    }
}
void bitDepthClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endBitDepthPerformanceMode();
    }
}
const fxSetup bitDepthSetup = { -12, 12, nullptr };

cPerformFx bitDepthPerfFx(mtPerfBitDepth,
                          "Sample bit depth",
                          bitDepthSet,
                          bitDepthClear,
                          &bitDepthSetup);

//########## OVERDRIVE ######################################################################
void overdriveSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeOverdrivePerformanceMode(value);
    }
}
void overdriveClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endOverdrivePerformanceMode();
    }
}
const fxSetup overdriveSetup = { -100, 100, nullptr };

cPerformFx overdrivePerfFx(mtPerfOverdrive,
                           "Sample overdrive",
                           overdriveSet,
                           overdriveClear,
                           &overdriveSetup);

//########## TUNE ########################################################################
void tuneSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeTunePerformanceMode(value);
    }
    sequencer.setPerformanceMidiTune(track, value);
}
void tuneClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endTunePerformanceMode();
    }
    sequencer.setPerformanceMidiTune(track, 0);
}
const fxSetup tuneSetup = { -48, 48, nullptr };

cPerformFx tunePerfFx(mtPerfTune, "Tune", tuneSet, tuneClear, &tuneSetup);

//########## VARISPEED, TAPE STOP ##########################################################
void varispeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].setVarispeed(value * 0.1f);
    }
}
void varispeedClear(uint8_t track)
{
    varispeedSet(track, 0);
}
// Tenths of a semitone
const fxSetup varispeedSetup = { -120, 120, nullptr };

cPerformFx varispeedPerfFx(mtPerfVarispeed,
                           "Sample varispeed",
                           varispeedSet,
                           varispeedClear,
                           &varispeedSetup);

void tapeStopSet(uint8_t track, int16_t value)
{
    static constexpr float kSeconds[] = { 0.0f, 0.15f, 0.3f, 0.6f, 1.2f, 2.4f };
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].setTapeStop(kSeconds[clamp<int>(value, 0, 5)]);
    }
}
void tapeStopClear(uint8_t track)
{
    tapeStopSet(track, 0);
}
const char tapeStopPerfLabels[6][5] = { "Off", "0.15", "0.3s", "0.6s", "1.2s", "2.4s" };
const fxSetup tapeStopSetup = { 0, 5, &tapeStopPerfLabels[0][0], 5 };

cPerformFx tapeStopPerfFx(mtPerfTapeStop,
                          "Sample tape stop",
                          tapeStopSet,
                          tapeStopClear,
                          &tapeStopSetup);

// The wow of a record, at the speed that it turns: LP, single or shellac, and three sizes of it
void recordSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].setRecord(value);
    }
}
void recordClear(uint8_t track)
{
    recordSet(track, 0);
}
const char recordPerfLabels[10][5] = { "Off",  "33 1", "33 2", "33 3", "45 1",
                                       "45 2", "45 3", "78 1", "78 2", "78 3" };
const fxSetup recordSetup = { 0, 9, &recordPerfLabels[0][0], 5 };

cPerformFx recordPerfFx(mtPerfRecord, "Sample vinyl rpm", recordSet, recordClear, &recordSetup);

//########## FILTER ########################################################################
void lowPassSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeFilterTypePerformanceMode(1);
        instrumentPlayer[track].changeCutoffPerformanceMode(value);
    }
}
void highPassSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeFilterTypePerformanceMode(2);
        instrumentPlayer[track].changeCutoffPerformanceMode(value);
    }
}
void bandPassSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeFilterTypePerformanceMode(3);
        instrumentPlayer[track].changeCutoffPerformanceMode(value);
    }
}
void filterClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endCutoffPerformanceMode();
        instrumentPlayer[track].endFilterTypePerformanceMode();
    }
}
const fxSetup lowPassSetup = { -100, 100, nullptr, 0, mtPerfHighPass, mtPerfBandPass };
const fxSetup highPassSetup = { -100, 100, nullptr, 0, mtPerfLowPass, mtPerfBandPass };
const fxSetup bandPassSetup = { -100, 100, nullptr, 0, mtPerfLowPass, mtPerfHighPass };

cPerformFx lowPassPerfFx(mtPerfLowPass, "Sample LP cutoff", lowPassSet, filterClear, &lowPassSetup);
cPerformFx highPassPerfFx(mtPerfHighPass,
                          "Sample HP cutoff",
                          highPassSet,
                          filterClear,
                          &highPassSetup);
cPerformFx bandPassPerfFx(mtPerfBandPass,
                          "Sample BP cutoff",
                          bandPassSet,
                          filterClear,
                          &bandPassSetup);

//########## DELAY ########################################################################
void delaySet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeDelaySendPerformanceMode(value);
    }
}
void delayClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endDelaySendPerformanceMode();
    }
}
const fxSetup delaySetup = { -100, 100, nullptr };

cPerformFx delayPerfFx(mtPerfDelaySend, "Sample delay send", delaySet, delayClear, &delaySetup);

//########## REVERB ########################################################################
void reverbSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeReverbSendPerformanceMode(value);
    }
}
void reverbClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endReverbSendPerformanceMode();
    }
}
const fxSetup reverbSetup = { -100, 100, nullptr };

cPerformFx reverbPerfFx(mtPerfReverbSend,
                        "Sample reverb snd",
                        reverbSet,
                        reverbClear,
                        &reverbSetup);

//########## SAMPLE POS ########################################################################
void samplePosSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changePositionPerformanceMode(value);
    }
}
void samplePosClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endPositionPerformanceMode();
    }
}
const fxSetup samplePosSetup = { -100, 100, nullptr };

cPerformFx samplePosPerfFx(mtPerfSamplePosition,
                           "Sample position",
                           samplePosSet,
                           samplePosClear,
                           &samplePosSetup);

//########## SAMPLE END ########################################################################
void sampleEndSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeEndPointPerformanceMode(value);
    }
}
void sampleEndClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endEndPointPerformanceMode();
    }
}
const fxSetup sampleEndSetup = { -100, 100, nullptr };

cPerformFx sampleEndPerfFx(mtPerfSampleEnd,
                           "Sample end",
                           sampleEndSet,
                           sampleEndClear,
                           &sampleEndSetup);

//########## SYNTH STUFF #############################################################

#ifdef FEATURE_SYNTH
const fxSetup synthFxSetup = { .min = -100, .max = 100, .isGlobalFx = true };

cPerformFx synth1ReverbSend(
  mtPerfSynth1ReverbSend,
  "S1 reverb send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 0;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 0;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

cPerformFx synth2ReverbSend(
  mtPerfSynth2ReverbSend,
  "S2 reverb send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 1;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 1;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

cPerformFx synth3ReverbSend(
  mtPerfSynth3ReverbSend,
  "S3 reverb send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 2;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 2;
      const auto paramIdx = audioEngine::SynthParam::kReverbSend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

// delay
cPerformFx synth1DelaySend(
  mtPerfSynth1DelaySend,
  "S1 delay send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 0;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 0;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

cPerformFx synth2DelaySend(
  mtPerfSynth2DelaySend,
  "S2 delay send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 1;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 1;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

cPerformFx synth3DelaySend(
  mtPerfSynth3DelaySend,
  "S3 delay send",
  [](uint8_t, int16_t value)
  {
      const int synthIdx = 2;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;

      float paramValue = map<float>(value,
                                    synthFxSetup.min,
                                    synthFxSetup.max,
                                    -audioEngine::synthParamsBoundaries[paramIdx].max,
                                    audioEngine::synthParamsBoundaries[paramIdx].max);
      engine.setSynthParam(
        paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
  },
  [](uint8_t)
  {
      const int synthIdx = 2;
      const auto paramIdx = audioEngine::SynthParam::kDelaySend;
      engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
  },
  &synthFxSetup);

template<int synthIdx, int macroIdx>
void setSynthMacro(uint8_t, int16_t value)
{
    const auto paramIdx = audioEngine::SynthParam(audioEngine::SynthParam::kMacro1 + macroIdx);
    float paramValue = map<float>(value,
                                  synthFxSetup.min,
                                  synthFxSetup.max,
                                  -audioEngine::synthParamsBoundaries[paramIdx].max,
                                  audioEngine::synthParamsBoundaries[paramIdx].max);
    engine.setSynthParam(
      paramIdx, synthIdx, paramValue, audioEngine::SynthValuesSource::kPerformance);
};
template<int synthIdx, int macroIdx>
void resetSynthMacro(uint8_t)
{
    const auto paramIdx = audioEngine::SynthParam(audioEngine::SynthParam::kMacro1 + macroIdx);
    engine.cleanSynthParam(paramIdx, synthIdx, audioEngine::SynthValuesSource::kPerformance);
};

cPerformFx synth1Macro1(mtPerfSynth1Macro1,
                        "S1 macro 1",
                        setSynthMacro<0, 0>,
                        resetSynthMacro<0, 0>,
                        &synthFxSetup);
cPerformFx synth1Macro2(mtPerfSynth1Macro2,
                        "S1 macro 2",
                        setSynthMacro<0, 1>,
                        resetSynthMacro<0, 1>,
                        &synthFxSetup);
cPerformFx synth1Macro3(mtPerfSynth1Macro3,
                        "S1 macro 3",
                        setSynthMacro<0, 2>,
                        resetSynthMacro<0, 2>,
                        &synthFxSetup);
cPerformFx synth1Macro4(mtPerfSynth1Macro4,
                        "S1 macro 4",
                        setSynthMacro<0, 3>,
                        resetSynthMacro<0, 3>,
                        &synthFxSetup);
cPerformFx synth1Macro5(mtPerfSynth1Macro5,
                        "S1 macro 5",
                        setSynthMacro<0, 4>,
                        resetSynthMacro<0, 4>,
                        &synthFxSetup);
cPerformFx synth1Macro6(mtPerfSynth1Macro6,
                        "S1 macro 6",
                        setSynthMacro<0, 5>,
                        resetSynthMacro<0, 5>,
                        &synthFxSetup);

cPerformFx synth2Macro1(mtPerfSynth2Macro1,
                        "S2 macro 1",
                        setSynthMacro<1, 0>,
                        resetSynthMacro<1, 0>,
                        &synthFxSetup);
cPerformFx synth2Macro2(mtPerfSynth2Macro2,
                        "S2 macro 2",
                        setSynthMacro<1, 1>,
                        resetSynthMacro<1, 1>,
                        &synthFxSetup);
cPerformFx synth2Macro3(mtPerfSynth2Macro3,
                        "S2 macro 3",
                        setSynthMacro<1, 2>,
                        resetSynthMacro<1, 2>,
                        &synthFxSetup);
cPerformFx synth2Macro4(mtPerfSynth2Macro4,
                        "S2 macro 4",
                        setSynthMacro<1, 3>,
                        resetSynthMacro<1, 3>,
                        &synthFxSetup);
cPerformFx synth2Macro5(mtPerfSynth2Macro5,
                        "S2 macro 5",
                        setSynthMacro<1, 4>,
                        resetSynthMacro<1, 4>,
                        &synthFxSetup);
cPerformFx synth2Macro6(mtPerfSynth2Macro6,
                        "S2 macro 6",
                        setSynthMacro<1, 5>,
                        resetSynthMacro<1, 5>,
                        &synthFxSetup);

cPerformFx synth3Macro1(mtPerfSynth3Macro1,
                        "S3 macro 1",
                        setSynthMacro<2, 0>,
                        resetSynthMacro<2, 0>,
                        &synthFxSetup);
cPerformFx synth3Macro2(mtPerfSynth3Macro2,
                        "S3 macro 2",
                        setSynthMacro<2, 1>,
                        resetSynthMacro<2, 1>,
                        &synthFxSetup);
cPerformFx synth3Macro3(mtPerfSynth3Macro3,
                        "S3 macro 3",
                        setSynthMacro<2, 2>,
                        resetSynthMacro<2, 2>,
                        &synthFxSetup);
cPerformFx synth3Macro4(mtPerfSynth3Macro4,
                        "S3 macro 4",
                        setSynthMacro<2, 3>,
                        resetSynthMacro<2, 3>,
                        &synthFxSetup);
cPerformFx synth3Macro5(mtPerfSynth3Macro5,
                        "S3 macro 5",
                        setSynthMacro<2, 4>,
                        resetSynthMacro<2, 4>,
                        &synthFxSetup);
cPerformFx synth3Macro6(mtPerfSynth3Macro6,
                        "S3 macro 6",
                        setSynthMacro<2, 5>,
                        resetSynthMacro<2, 5>,
                        &synthFxSetup);

#endif

//########## SAMPLE PLAYBACK
//########################################################################
void samplePlaybackSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeSamplePlaybackPerformanceMode(value);
    }
}
void samplePlaybackClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endSamplePlaybackPerformanceMode();
    }
}
const char samplePlaybackPerfLabels[2][4] = { ">>>", "<<<" };
const fxSetup samplePlaybackSetup = { 0, 1, &samplePlaybackPerfLabels[0][0], 4 };

cPerformFx samplePlaybackPerfFx(mtPerfSamplePlayback,
                                "Sample playback",
                                samplePlaybackSet,
                                samplePlaybackClear,
                                &samplePlaybackSetup);

//########## VOLUME LFO SPEED
//########################################################################
void volumeLfoSpeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeAmpLfoRatePerformanceMode(value);
    }
}
void volumeLfoSpeedClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endAmpLfoRatePerformanceMode();
    }
}
const fxSetup volumeLfoSpeedSetup = { -CONSTRAIN_SPEED_AMP_ENVELOPE,
                                      CONSTRAIN_SPEED_AMP_ENVELOPE,
                                      nullptr };

cPerformFx volumeLfoSpeedPerfFx(mtPerfVolumeLfoSpeed,
                                "Volume LFO speed",
                                volumeLfoSpeedSet,
                                volumeLfoSpeedClear,
                                &volumeLfoSpeedSetup);

//########## PANNING LFO SPEED
//########################################################################
void panningLfoSpeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changePanningLfoRatePerformanceMode(value);
    }
}
void panningLfoSpeedClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endPanningLfoRatePerformanceMode();
    }
}
const fxSetup panningLfoSpeedSetup = { -CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                       CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                       nullptr };

cPerformFx panningLfoSpeedPerfFx(mtPerfPanningLfoSpeed,
                                 "Panning LFO speed",
                                 panningLfoSpeedSet,
                                 panningLfoSpeedClear,
                                 &panningLfoSpeedSetup);

//########## PITCH LFO SPEED
//########################################################################
void finetuneLfoSpeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeFinetuneLfoRatePerformanceMode(value);
    }
}
void finetuneLfoSpeedClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endFinetuneLfoRatePerformanceMode();
    }
}
const fxSetup finetuneLfoSpeedSetup = { -CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                        CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                        nullptr };

cPerformFx finetuneLfoSpeedPerfFx(mtPerfFinetuneLfoSpeed,
                                  "Finetune LFO spd",
                                  finetuneLfoSpeedSet,
                                  finetuneLfoSpeedClear,
                                  &finetuneLfoSpeedSetup);

//########## FILTER LFO SPEED
//########################################################################
void filterLfoSpeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changeCutoffLfoRatePerformanceMode(value);
    }
}
void filterLfoSpeedClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endCutoffLfoRatePerformanceMode();
    }
}
const fxSetup filterLfoSpeedSetup = { -CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                      CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                      nullptr };

cPerformFx filterLfoSpeedPerfFx(mtPerfFilterfoSpeed,
                                "Filter LFO speed",
                                filterLfoSpeedSet,
                                filterLfoSpeedClear,
                                &filterLfoSpeedSetup);

//########## GRAN/WT LFO SPEED
//########################################################################
void granWtLfoSpeedSet(uint8_t track, int16_t value)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].changePositionLfoRatePerformanceMode(value);
    }
}
void granWtLfoSpeedClear(uint8_t track)
{
    if (isSampleTrack(track))
    {
        instrumentPlayer[track].endPositionLfoRatePerformanceMode();
    }
}
const fxSetup granWtLfoSpeedSetup = { -CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                      CONSTRAIN_SPEED_OTHER_ENVELOPE,
                                      nullptr };

cPerformFx granWtLfoSpeedPerfFx(mtPerfGranWtfoSpeed,
                                "Gran/Wt LFO speed",
                                granWtLfoSpeedSet,
                                granWtLfoSpeedClear,
                                &granWtLfoSpeedSetup);

//########## STEP REPEATER ########################################################################
void stepRepeaterSet(uint8_t track, int16_t value)
{
    sequencer.setStepRepeater(track, value);
}
void stepRepeaterClear(uint8_t track)
{
    sequencer.setStepRepeater(track, 0);
}
const char stutterPerfLabels[16][5] = {
    "Off", "16",  "12",  "8",   "6",   "4",   "3",    "2",
    "1",   "1/2", "1/3", "1/4", "1/6", "1/8", "1/12", "1/16",
};
const fxSetup stepRepeaterSetup = { Sequencer::strFxConsts::STUTTER_PERIOD_MIN,
                                    Sequencer::strFxConsts::STUTTER_PERIOD_MAX,
                                    &stutterPerfLabels[0][0],
                                    5 };

cPerformFx stepRepeaterPerfFx(mtPerfStepStutter,
                              "Step repeater",
                              stepRepeaterSet,
                              stepRepeaterClear,
                              &stepRepeaterSetup);

//########## PATTERN PLAY MODE
//########################################################################
void patternPlayModeSet(uint8_t track, int16_t value)
{
    sequencer.setPerformancePlayMode(track, value);
}
void patternPlayModeClear(uint8_t track)
{
    sequencer.setPerformancePlayMode(track, 0);
    sequencer.alignToGlobalPos(track);
}
const char patternPlayModePerfLabels[23][5] = {
    "Fwd", "Back", "Rnd", "C1",  "C2",  "C3",  "C4",  "C5",  "C6",  "C7",  "C8",  "C9",
    "C10", "C11",  "C12", "C13", "C14", "C15", "C16", "C17", "C18", "C19", "C20",
};
const fxSetup patternPlayModeSetup = { 0, 22, &patternPlayModePerfLabels[0][0], 5 };

cPerformFx patternPlayModePerfFx(mtPerfPatternPlayMode,
                                 "Pattern play mode",
                                 patternPlayModeSet,
                                 patternPlayModeClear,
                                 &patternPlayModeSetup);

//########## PATTERN LENGTH ########################################################################
void patternLengthSet([[maybe_unused]] uint8_t track, int16_t value)
{
    sequencer.setPerformancePatternLengthFromFxVal(value);
}
void patternLengthClear([[maybe_unused]] uint8_t track)
{
    sequencer.setPerformancePatternLengthFromFxVal(0);
}
const char patternLengthPerfLabels[9][4] = { "---", "1", "2", "4", "8", "16", "32", "64", "128" };
const fxSetup patternLengthSetup = { 0, 8, &patternLengthPerfLabels[0][0], 4, 0, 0, true };

cPerformFx patternLengthPerfFx(mtPerfPatternLength,
                               "Pattern length",
                               patternLengthSet,
                               patternLengthClear,
                               &patternLengthSetup);

// Varispeed is nearly the same as Tune. Projects that use it go on, but it cannot be chosen any more.
bool cPerformEngine::isHidden(uint8_t fx)
{
    return fx == mtPerfVarispeed;
}

// Not the order of the steps, which the moves depend on themselves
bool cPerformEngine::canBeMove(uint8_t fx)
{
    return fx != mtPerfFxNone && fx != mtPerfPatternPlayMode && fx != mtPerfPatternLength &&
           !performance.isGlobalFx(fx);
}

//########## SLOTS OF THE SONG #####################################################################
bool cPerformEngine::hasPlayOrder(const PerformState& state)
{
    return state.tracks != 0 && state.find(mtPerfPatternPlayMode) >= 0;
}

// The numbers above depend on the model. Those in files must stay as they are.
constexpr int kSynthFileNumber = 40;
constexpr int kLaterFileNumber = 100;

int cPerformEngine::getFileNumber(uint8_t fx)
{
    return fx >= mtPerfVarispeed   ? kLaterFileNumber + fx - mtPerfVarispeed
           : fx > mtPerfOverdrive ? kSynthFileNumber + fx - mtPerfOverdrive - 1
                                   : fx;
}

int cPerformEngine::fromFileNumber(uint8_t number)
{
    for (int fx = 0; fx < performanceFxesCount; fx++)
    {
        if (getFileNumber(fx) == number)
        {
            return fx;
        }
    }
    return mtPerfFxNone;
}

int cPerformEngine::limitValue(uint8_t fx, int value) const
{
    const fxSetup* const setup = fxList[fx]->setup;
    value = clamp<int>(value, setup->min, setup->max);
    if (fx == mtPerfPatternLength && value > 0 && value < 3)
    {
        return 3; // four steps, as the next pattern has to come from the card meanwhile
    }
    return value;
}
