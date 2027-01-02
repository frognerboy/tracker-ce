#include "Themes.h"

// COLORS
static constexpr uint32_t one_true_red = 0xdd2020;
static constexpr uint32_t one_true_green = 0x30cb3f;
static constexpr uint32_t white = 0xFFFFFF;
static constexpr uint32_t black = 0x000000;
static constexpr uint32_t cyan = 0x3FFFFF;
static constexpr uint32_t dark_cyan = 0x00A4B3;
static constexpr uint32_t red = 0xFF0000;
static constexpr uint32_t green = 0x00FF00;
static constexpr uint32_t orange = 0xD67022;

static constexpr uint32_t instrYellow = 0xfef749;

static constexpr uint32_t grey_08 = 0x080808;
static constexpr uint32_t grey_0A = 0x0A0A0A;
static constexpr uint32_t grey_12 = 0x121212;
static constexpr uint32_t grey_22 = 0x222222;
static constexpr uint32_t grey_32 = 0x323132;
static constexpr uint32_t grey_33 = 0x333333;
static constexpr uint32_t grey_37 = 0x373737;
static constexpr uint32_t grey_3F = 0x3F3F3F;
static constexpr uint32_t grey_44 = 0x444344;
static constexpr uint32_t grey_57 = 0x575757;
static constexpr uint32_t grey_77 = 0x777777;
static constexpr uint32_t grey_90 = 0x909090;

// For bars, areas and the text of lists: white would be too much of it
static constexpr uint32_t light = 0xC9C9CA;

static constexpr uint32_t grey_X08 = 0xC7C7C7;
static constexpr uint32_t grey_X0A = 0xC0C0C0;
static constexpr uint32_t grey_X12 = 0xA8A8A8;
static constexpr uint32_t grey_X22 = 0x7E7E7E;
static constexpr uint32_t grey_X32 = 0x6E6E6E;
static constexpr uint32_t grey_X33 = 0x6D6D6D;
static constexpr uint32_t grey_X37 = 0x696969;
static constexpr uint32_t grey_X3F = 0x616161;
static constexpr uint32_t grey_X44 = 0x5C5C5C;
static constexpr uint32_t grey_X57 = 0x494949;
static constexpr uint32_t grey_X77 = 0x292929;

// clang-format off

constexpr Theme themeDefault =
{
	.backgroundColor = black,
	//------------------------------
                                        // tekst         tło           ramka         tekst2
	.topBarLabelColors =                 { white, black, white, white},
	.songTimerLabelColors =              { white, black, one_true_red, white},

    .activeLabelsColors =                { white, grey_X32, one_true_red, white},
    .inactiveLabelsColors =              { grey_32, grey_X32, one_true_red, grey_32},
    .activeButtonLabelsColors =          { white, grey_X32, one_true_red, white},
    .inactiveButtonLabelsColors =        { grey_32, grey_X32, one_true_red, grey_32},
	.highlightedButtonLabelsColors =     { white, grey_X77, one_true_red, white},
	.redButtonLabelsColors =             { white, one_true_red, one_true_red, white},
    .masterEditTrackNameLabelsColors =   { white, grey_X32, one_true_red, one_true_red},
    .redBlinkLabelColors =               { one_true_red, one_true_red, one_true_red, one_true_red},
    .performActiveTrackLabelsColors =    { white, one_true_red, one_true_red, white},
    .performMutedTrackLabelsColors =     { white, 0xC64E4D, one_true_red, white},
	.blankSpaceCoverLabelColors =        { white,        grey_0A,      red,          black},


	.patchEditSynthModelIconColors =     { white,        grey_0A,      red,     black},


	.bottomButtonsBgColors =             { black, black, one_true_red},

	                                    // text          box-bg        box-sel       bg         frame          dots-bg   dots-sel
	.miniBoxMenuColors =                 { white,        grey_22,      grey_32,      black,     one_true_red,  grey_12,  grey_77},

	                                    // text          active img    non-active img  active square  non-active sqr   frame
	.imgGridColors =                     { white,        grey_32,      white,          white,         grey_32,         one_true_red, },

                                        // kolor główny, kolor dod. 1, kolor dod. 2, kontener, tło
	.activeBarColors =                   { light,        red,          green,        grey_08,  grey_0A},
	.inactiveBarColors =                 { grey_32,      red,          green,        grey_08,  grey_0A},

                                         // frameNormal, frameSelect,  listScrollBar,  listBg,   fontNormal, fontSelection,  scrollParCont
	.activeListColors =                  { light,        light,        grey_57,        grey_0A,  light,      light,          black},
	.inactiveListColors =                { grey_X22,     light,        grey_57,        grey_0A,  grey_32,    grey_32,        black},
	.projectActiveListColors =           { one_true_red, one_true_red, grey_57,        grey_0A,  light,      one_true_green, black},
	.projectInactiveListColors =         { light,        light,        grey_57,        grey_0A,  light,      one_true_green, black},
    .sampleLoaderActiveListColors =      { one_true_red, one_true_red, grey_57,        grey_0A,  light,      light,          black},
    .sampleLoaderInactiveListColors =    { light,        light,        grey_57,        grey_0A,  light,      light,          black},

	                                    // tekst         kontener      ramka          zaznaczenie  tło
	.editBoxColors =                     { white,        grey_08,      one_true_red,  grey_22,     grey_0A},

    .frameColors =                       { one_true_red,   grey_3F},
    .greenFrameColors =                  { one_true_green, grey_3F},

                                        // klawisze      tekst         ramka
	.keyboardColors =                    { grey_0A,      white,        one_true_red},

	//------------------------------

    .stepPopupTitleLabelColor =          { black,        white,        one_true_red, black},
    .stepPopupListColor =                { white,        black,        grey_57,      grey_0A,  white,    white,        black}, // activeListColors
    .stepPopupBgLabelColor =             { white,        grey_0A,      red , 		 black},
    .stepPopupDescriptionTextBoxColors = { white,        grey_0A,      one_true_red}, // valueLabelColorsEdit

    .notePopupColors =                   { grey_0A,      white,        one_true_red},

										 // text         bg            text 2
	.noteKeyboardColors =                { grey_77,      grey_08,      white},

    .popupHorizontalBarColors =          { grey_22,      grey_22,      white,        grey_12},
                                        // text          bg            shadow
	.popupTextColors =                   { white,        grey_22,      black},

	                                    // tlo           ramka         pasek/tekst
	.popupWithProgressColors =           { grey_22,      grey_22,      white},

	.noSdInfoTextColors =                { white,        white},

	//------------------------------
                                        // 0                1         2         3            4         5         6             7              8
                                        // nazwy tr,        backgr,   nuta,     instr,       FX 1,     FX 2,     nuta nieakt,  instr nieakt,  FX 1 nieakt,
	.patternTrackerColors =              { 0xD0D0D0,           grey_08,  0x00e8be, instrYellow, 0xc672f6, 0x57f1ff, 0x00524a,     0x564a20,      0x573a68,
			                            // 9                10             11         12            13         14         15              16
			                            // FX 2 nieakt,     zaznaczenie,   podziałka, track nieakt, playhead,  txt zazn., podziałka pion, step num
			                               0x2c5263,        one_true_red,  0x0e0e0e,  0x171717,     grey_22,   black,     black,          light,
                                        // 17               18         19              20
								        // green mode,      unfocused  track aktywnny  trackend
								           one_true_green,  white,     grey_32,        instrYellow},

	.patternFillBgLabelColors =          { white,        black,    red,   white},

                                        // texty        activ bar/block  scroll     tlo        noact text    editmode        scroll bg   playhead/mute     emptytrack   playhead/activ bar
	.songPlayerColors =                  { white,       white,           grey_57,   grey_0A,   grey_33,      one_true_red,   black,      grey_44,          grey_12,     one_true_green},


	.configItemEditorTextLabelColors =   { white,        grey_0A,      red,          black },
    .gridEditorColors =                  { grey_0A,      white,        one_true_red },
    .configConfirmPopUpLabelColors =     { white,        grey_22,      one_true_red, white},


    .sampleLoadMemBarNormalColors =      { white,        one_true_red, one_true_green, grey_08,  grey_0A},
    .sampleLoadMemBarFullColors =        { one_true_red, one_true_red, one_true_red,   grey_08,  grey_0A},


    .perfFxNameTextLabelColors =         { white,        grey_12,      red,             white},
	.perfValueNormalMLabelColors =       { white,        grey_0A,      one_true_green  },
	.perfValueEditMLabelColors =         { white,        grey_0A,      one_true_red    },


	.startScreenColors =                 { white,        white},

	//------------------------------

    .waveformColors =                    { light,        grey_77},
    .waveformPointsColors =              { white,        grey_0A,      one_true_red,    one_true_green},
    .waveformProgressColors =            { white,        one_true_red},
    .granularProgressColors =            { cyan,         grey_22},
    .waveTablePositionColors =           { white,        white},
    .sliceColors =                       { instrYellow,     one_true_red, one_true_green },

	//------------------------------

	.batteryIconColors =                 { grey_90, green, red},

	.defaultTextColors =                 { black,        white,        one_true_red, black},


    // bars colors
    .white = light,
    .red = one_true_red,
	.orange = orange,
	.yellow = instrYellow,
	.green = one_true_green,
    .cyan = cyan,
    .grey_22 = grey_32,

    .bottomScreenShadow = 0,
    .barShadow = 0,
    .patternEditorPlayheadShadow = 0,
    .patternEditorBottomButtonsLines = 0,
    .moreButtonColors =                  { white, grey_X32, white, grey_X32},
};

// clang-format on

static constexpr uint32_t grey_71 = 0x717171;
static constexpr uint32_t grey_C9CA = 0xC9C9CA;

static constexpr uint32_t background = 0x4B4B4B;

static constexpr uint32_t block = 0x3E3E3E;
static constexpr uint32_t dark_block = 0x303030;

static constexpr uint32_t active_object = 0xC9C9CA;
static constexpr uint32_t inactive_object = 0x303030;

static constexpr uint32_t bright = 0xB9B9BA;

static constexpr uint32_t bright_text = 0xC9C9CA;
static constexpr uint32_t active_text = white;
static constexpr uint32_t inactive_text = 0x303030;
static constexpr uint32_t two_true_red = 0xdd2020;

static constexpr uint32_t patt_text = 0xD0D0D0;
static constexpr uint32_t patt_text2 = 0x454545;

// clang-format off

constexpr Theme themeWhiteout =
{
	.backgroundColor = black,
	//------------------------------
                                        // tekst          tło            ramka             tekst2
	.topBarLabelColors =                 { white,         black,         white,            white},
	.songTimerLabelColors =              { white,         black,         two_true_red,     white},

    .activeLabelsColors =                { active_text,   grey_X32,      white,     active_text},
    .inactiveLabelsColors =              { inactive_text, grey_X32,      white,     inactive_text},
    .activeButtonLabelsColors =          { active_text,   grey_X32,      white,     active_text},
    .inactiveButtonLabelsColors =        { inactive_text, grey_X32,      white,     inactive_text},
	.highlightedButtonLabelsColors =     { active_text,   grey_X77,      white,     active_text},
	.redButtonLabelsColors =             { active_text,   two_true_red,  two_true_red,     active_text},
    .masterEditTrackNameLabelsColors =   { active_text,   grey_X32,      white,     white},
    .redBlinkLabelColors =               { two_true_red,  two_true_red,  two_true_red,     two_true_red},
    .performActiveTrackLabelsColors =    { active_text,   two_true_red,  two_true_red,     active_text},
    .performMutedTrackLabelsColors =     { active_text,   0xC64E4D,      two_true_red,     active_text},

    .blankSpaceCoverLabelColors =        { active_text,   black,         white,     active_text},

	.patchEditSynthModelIconColors =     { white,        grey_0A,      red,     black},

                                        // linie         tło            ramka
	.bottomButtonsBgColors =             { black,        black,         white},

                                        // text          box-bg        box-sel       bg         frame          dots-bg   dots-sel
    .miniBoxMenuColors =                 { white,        grey_22,      grey_32,      black,     white,  grey_12,  grey_77},

                                        // text          active img    non-active img  active square  non-active sqr   frame
    .imgGridColors =                     { white,        grey_32,      white,          white,         grey_32,         white, },

                                        // kolor główny,       kolor dod. 1,      kolor dod. 2,          kontener,  tło
	.activeBarColors =                   { active_object,      two_true_red,      one_true_green,        black,     black},
	.inactiveBarColors =                 { inactive_object,    two_true_red,      one_true_green,        black,     black},

	                                     // frameNormal,  frameSelection, listScrollBar, listBg,   fontNormal,   fontSelection,  scrollParCont
	.activeListColors =                  { active_object, active_object,  grey_57,       black,    bright_text,  bright_text,    black},
	.inactiveListColors =                { grey_X22,      active_object,  grey_57,       black,  	0x303030,    0x303030,       black},
	.projectActiveListColors =           { active_object, white,   grey_57,       black,  	bright_text, one_true_green, black},
	.projectInactiveListColors =         { active_object, active_object,  grey_57,       black,  	bright_text, one_true_green, black},
    .sampleLoaderActiveListColors =      { active_object, white,   grey_57,       black,  	bright_text, bright_text,    black},
    .sampleLoaderInactiveListColors =    { active_object, active_object,  grey_57,       black,  	bright_text, bright_text,    black},

	                                    // tekst          kontener   ramka             zaznaczenie        tło
	.editBoxColors =                     { active_text,   black,     white,     background,        background},

    .frameColors =                       { white,           grey_X3F},
    .greenFrameColors =                  { one_true_green,         grey_X3F},

                                        // klawisze       tekst              ramka
	.keyboardColors =                    { block,         active_text,     white},

	//------------------------------

    .stepPopupTitleLabelColor =          { active_text,   black,   white,         black},
                                        // listItemFr,    listItemFrBg, listScrollBar,   listBg,    fontList,        select,        scrollParCont
    .stepPopupListColor =                { active_object, black,        grey_57,         black,     active_text,     active_text,   black},
    .stepPopupBgLabelColor =             { active_text,   black,        white,    black},
    .stepPopupDescriptionTextBoxColors = { active_text,   black,        white},

    .notePopupColors =                   { black,         active_text, white},
	                                     // text          bg            text 2
    .noteKeyboardColors =                { active_text,   black,       active_text},

    .popupHorizontalBarColors =          { grey_22,       grey_22,      white,        grey_12},

    .popupTextColors =                   { active_text,   background,   white},

                                        // tlo           ramka         pasek/tekst
    .popupWithProgressColors =           { grey_22,      grey_22,      white},

	.noSdInfoTextColors =                { active_text, active_text},

	//------------------------------
                                        // 0            1           2            3             4             5              6               7               8
                                        // nazwy tr,    backgr,     nuta,        instr,        FX 1,         FX 2,          nuta nieakt,    instr nieakt,   FX 1 nieakt,
	.patternTrackerColors =              { patt_text,   grey_08,    patt_text,   patt_text,    patt_text,     patt_text,    patt_text2,     patt_text2,     patt_text2,
			                            // 9            10             11          12             13                14         15              16
			                            // FX 2 nieakt,   zaznaczenie,   podziałka,  track nieakt,  playhead,       txt zazn., podziałka pion  step num
			                               patt_text2,    white,  0x0e0e0e,   0x171717,      grey_22,        black,     black,          bright_text,
	                                    // 17               18         19                  20
								        // green mode       white mode     track aktywnny  trackend
								           one_true_green,  active_text,   dark_block,     instrYellow },

	.patternFillBgLabelColors =          { black,        black,        white,    black},

                                        // texty        activ bar/block  scroll     tlo        noact text    editmode        scroll bg   playhead/mute     emptytrack   playhead/activ bar
    .songPlayerColors =                  { white,       white,           grey_57,   black,     grey_33,      one_true_red,   black,      grey_44,          grey_12,     one_true_green},


	.configItemEditorTextLabelColors =   { active_text,  black,         white,      active_text},
	.gridEditorColors =                  { grey_X0A,     black,         white},
    .configConfirmPopUpLabelColors =     { active_text,  grey_X22,      white,      black},

                                        // kolor główny,    kolor dod. 1,    kolor dod. 2,    kontener,    tło
    .sampleLoadMemBarNormalColors =      { active_object,   two_true_red,    one_true_green,  black,       black},
    .sampleLoadMemBarFullColors =        { two_true_red,    two_true_red,    two_true_red,    black,       black},


    .perfFxNameTextLabelColors =         { bright_text,      grey_X12,      white,        black},
    .perfValueNormalMLabelColors =       { bright_text,      black,         one_true_green       },
    .perfValueEditMLabelColors =         { bright_text,      black,         two_true_red         },

	.startScreenColors =                 { active_text,      active_object},

	//------------------------------

    .waveformColors =                    { active_object,    grey_77},
    .waveformPointsColors =              { white,            grey_0A,       two_true_red,        one_true_green},
    .waveformProgressColors =            { black,            two_true_red},
    .granularProgressColors =            { cyan,             grey_X22},
    .waveTablePositionColors =           { black,            black},
    .sliceColors =                       { instrYellow,         two_true_red,  one_true_green  },

	//------------------------------

	.batteryIconColors =                 { grey_90, white, red},

	.defaultTextColors =                 { active_text,        black,         white,         active_text},


    // bars colors
    .white = active_object,
    .red = two_true_red,
	.orange = orange,
	.yellow = instrYellow,
	.green = one_true_green,
    .cyan = dark_cyan,
    .grey_22 = inactive_object,

    .bottomScreenShadow = 0,
    .barShadow = 0,
    .patternEditorPlayheadShadow = 0,
    .patternEditorBottomButtonsLines = 0,
    .moreButtonColors =                  { active_text,   grey_X32,      active_text,      grey_X32},
};

// clang-format on


// clang-format off

constexpr Theme themeAnniversary=
{
	.backgroundColor = black,
	//------------------------------
                                        // tekst          tło            ramka             tekst2
	.topBarLabelColors =                 { white,         black,         white,            white},
	.songTimerLabelColors =              { white,         black,         two_true_red,     white},

    .activeLabelsColors =                { active_text,   grey_X32,      two_true_red,     active_text},
    .inactiveLabelsColors =              { inactive_text, grey_X32,      two_true_red,     inactive_text},
    .activeButtonLabelsColors =          { active_text,   grey_X32,      two_true_red,     active_text},
    .inactiveButtonLabelsColors =        { inactive_text, grey_X32,      two_true_red,     inactive_text},
	.highlightedButtonLabelsColors =     { active_text,   grey_X77,      two_true_red,     active_text},
	.redButtonLabelsColors =             { active_text,   two_true_red,  two_true_red,     active_text},
    .masterEditTrackNameLabelsColors =   { active_text,   grey_X32,      two_true_red,     two_true_red},
    .redBlinkLabelColors =               { two_true_red,  two_true_red,  two_true_red,     two_true_red},
    .performActiveTrackLabelsColors =    { active_text,   two_true_red,  two_true_red,     active_text},
    .performMutedTrackLabelsColors =     { active_text,   0xC64E4D,      two_true_red,     active_text},

    .blankSpaceCoverLabelColors =        { active_text,   black,         two_true_red,     active_text},

	.patchEditSynthModelIconColors =     { white,        grey_0A,      red,     black},

                                        // linie         tło            ramka
	.bottomButtonsBgColors =             { black,        black,         two_true_red},

                                        // text          box-bg        box-sel       bg         frame          dots-bg   dots-sel
    .miniBoxMenuColors =                 { white,        grey_22,      grey_32,      black,     one_true_red,  grey_12,  grey_77},

                                        // text          active img    non-active img  active square  non-active sqr   frame
    .imgGridColors =                     { white,        grey_32,      white,          white,         grey_32,         one_true_red, },

                                        // kolor główny,       kolor dod. 1,      kolor dod. 2,          kontener,  tło
	.activeBarColors =                   { active_object,      two_true_red,      one_true_green,        black,     black},
	.inactiveBarColors =                 { inactive_object,    two_true_red,      one_true_green,        black,     black},

	                                     // frameNormal,  frameSelection, listScrollBar, listBg,   fontNormal,   fontSelection,  scrollParCont
	.activeListColors =                  { active_object, active_object,  grey_57,       black,    bright_text,  bright_text,    black},
	.inactiveListColors =                { grey_X22,      active_object,  grey_57,       black,  	0x303030,    0x303030,       black},
	.projectActiveListColors =           { active_object, two_true_red,   grey_57,       black,  	bright_text, one_true_green, black},
	.projectInactiveListColors =         { active_object, active_object,  grey_57,       black,  	bright_text, one_true_green, black},
    .sampleLoaderActiveListColors =      { active_object, two_true_red,   grey_57,       black,  	bright_text, bright_text,    black},
    .sampleLoaderInactiveListColors =    { active_object, active_object,  grey_57,       black,  	bright_text, bright_text,    black},

	                                    // tekst          kontener   ramka             zaznaczenie        tło
	.editBoxColors =                     { active_text,   black,     two_true_red,     background,        background},

    .frameColors =                       { two_true_red,           grey_X3F},
    .greenFrameColors =                  { one_true_green,         grey_X3F},

                                        // klawisze       tekst              ramka
	.keyboardColors =                    { block,         active_text,     two_true_red},

	//------------------------------

    .stepPopupTitleLabelColor =          { active_text,   black,   two_true_red,         black},
                                        // listItemFr,    listItemFrBg, listScrollBar,   listBg,    fontList,        select,        scrollParCont
    .stepPopupListColor =                { active_object, black,        grey_57,         black,     active_text,     active_text,   black},
    .stepPopupBgLabelColor =             { active_text,   black,        two_true_red,    black},
    .stepPopupDescriptionTextBoxColors = { active_text,   black,        two_true_red},

    .notePopupColors =                   { black,         active_text, two_true_red},
	                                     // text          bg            text 2
    .noteKeyboardColors =                { active_text,   black,       active_text},

    .popupHorizontalBarColors =          { grey_22,       grey_22,      white,        grey_12},

    .popupTextColors =                   { active_text,   background,   two_true_red},

                                        // tlo           ramka         pasek/tekst
    .popupWithProgressColors =           { grey_22,      grey_22,      white},

	.noSdInfoTextColors =                { active_text, active_text},

	//------------------------------
                                        // 0            1           2            3             4             5              6               7               8
                                        // nazwy tr,    backgr,     nuta,        instr,        FX 1,         FX 2,          nuta nieakt,    instr nieakt,   FX 1 nieakt,
	.patternTrackerColors =              { patt_text,   grey_08,    patt_text,   patt_text,    patt_text,     patt_text,    patt_text2,     patt_text2,     patt_text2,
			                            // 9            10             11          12             13                14         15              16
			                            // FX 2 nieakt,   zaznaczenie,   podziałka,  track nieakt,  playhead,       txt zazn., podziałka pion  step num
			                               patt_text2,    two_true_red,  0x0e0e0e,   0x171717,      grey_22,        black,     black,          bright_text,
	                                    // 17               18         19                  20
								        // green mode       white mode     track aktywnny  trackend
								           one_true_green,  active_text,   dark_block,     instrYellow },

	.patternFillBgLabelColors =          { black,        black,        two_true_red,    black},

                                        // texty        activ bar/block  scroll     tlo        noact text    editmode        scroll bg   playhead/mute     emptytrack   playhead/activ bar
    .songPlayerColors =                  { white,       white,           grey_57,   black,     grey_33,      one_true_red,   black,      grey_44,          grey_12,     one_true_green},


	.configItemEditorTextLabelColors =   { active_text,  grey_X0A,      two_true_red,      active_text},
	.gridEditorColors =                  { grey_X0A,     black,         two_true_red},
    .configConfirmPopUpLabelColors =     { active_text,  grey_X22,      two_true_red,      black},

                                        // kolor główny,    kolor dod. 1,    kolor dod. 2,    kontener,    tło
    .sampleLoadMemBarNormalColors =      { active_object,   two_true_red,    one_true_green,  black,       black},
    .sampleLoadMemBarFullColors =        { two_true_red,    two_true_red,    two_true_red,    black,       black},


    .perfFxNameTextLabelColors =         { bright_text,      grey_X12,      two_true_red,        black},
    .perfValueNormalMLabelColors =       { bright_text,      black,         one_true_green       },
    .perfValueEditMLabelColors =         { bright_text,      black,         two_true_red         },

	.startScreenColors =                 { active_text,      active_object},

	//------------------------------

    .waveformColors =                    { active_object,    grey_77},
    .waveformPointsColors =              { white,            grey_0A,       two_true_red,        one_true_green},
    .waveformProgressColors =            { black,            two_true_red},
    .granularProgressColors =            { cyan,             grey_X22},
    .waveTablePositionColors =           { black,            black},
    .sliceColors =                       { instrYellow,         two_true_red,  one_true_green  },

	//------------------------------

	.batteryIconColors =                 { grey_90, white, red},

	.defaultTextColors =                 { active_text,        black,         two_true_red,         active_text},


    // bars colors
    .white = active_object,
    .red = two_true_red,
	.orange = orange,
	.yellow = instrYellow,
	.green = one_true_green,
    .cyan = dark_cyan,
    .grey_22 = inactive_object,

    .bottomScreenShadow = 0,
    .barShadow = 0,
    .patternEditorPlayheadShadow = 0,
    .patternEditorBottomButtonsLines = 0,
    .moreButtonColors =                  { active_text,   grey_X32,      active_text,      grey_X32},
};

Theme themeCustom = themeDefault;

// clang-format on
