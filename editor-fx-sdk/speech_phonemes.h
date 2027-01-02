// English text as phonemes, for the speech effects: the sounds, and the rules to get them from text.
// From speech_gen.c by Sandroid. The rules are those of NRL Report 7948 (1976), public domain.
#ifndef SPEECH_PHONEMES_H_
#define SPEECH_PHONEMES_H_

#include "tracker_plugin.h"

// Phoneme IDs
enum {
    PH_SIL = 0,
    // Vowels
    PH_IY, PH_IH, PH_EY, PH_EH, PH_AE, PH_AA, PH_AO, PH_OW, PH_UH, PH_UW, PH_AH, PH_AX, PH_ER,
    // Diphthongs (expanded into 2 vowel frames during queueing)
    PH_AY, PH_AW, PH_OY,
    // Liquids, glides, nasals
    PH_L, PH_R, PH_W, PH_Y, PH_M, PH_N, PH_NG,
    // Fricatives
    PH_F, PH_V, PH_TH, PH_DH, PH_S, PH_Z, PH_SH, PH_ZH, PH_HH,
    // Plosives (stops: closure + burst)
    PH_P, PH_B, PH_T, PH_D, PH_K, PH_G,
    // Affricates (expanded to T+SH / D+ZH)
    PH_CH, PH_JH,
    // Pauses
    PH_PAU_WORD, PH_PAU_COMMA, PH_PAU_PERIOD,
    PH_COUNT
};

// Phoneme flags
#define PF_VOICED    0x01u
#define PF_VOWEL     0x02u
#define PF_FRIC      0x04u
#define PF_STOP      0x08u
#define PF_NASAL     0x10u
#define PF_ASPIRATED 0x20u
#define PF_AFFRIC    0x40u

typedef struct {
    uint16_t f1;       // Formant 1 Hz
    uint16_t f2;       // Formant 2 Hz
    uint16_t f3;       // Formant 3 Hz
    uint16_t bw1;      // Bandwidth 1 Hz
    uint16_t bw2;      // Bandwidth 2 Hz
    uint16_t bw3;      // Bandwidth 3 Hz
    uint16_t fric_f;   // Parallel fricative/burst center Hz
    uint16_t fric_bw;  // Parallel fricative/burst bandwidth Hz
    uint8_t  dur_ms;   // Nominal duration at 150 WPM (ms)
    uint8_t  v_gain;   // Voiced gain (0..100)
    uint8_t  n_gain;   // Noise/fricative gain (0..100)
    uint8_t  flags;    // PF_* bitmask
} PhoneDef;

// Textbook Klatt / Peterson-Barney formant table (male baseline, 22.05 kHz safe)
static const PhoneDef kPhoneTable[PH_COUNT] = {
    //               f1    f2    f3   bw1  bw2  bw3  frF  frBW dur  vG  nG  flags
    [PH_SIL]     = { 500, 1500, 2500, 100, 150, 200, 3000, 800,  40,  0,  0, 0 },
    // Vowels (crisp Klatt formant targets & bandwidths for clear intelligibility)
    [PH_IY]      = { 280, 2280, 2950,  50,  75, 130, 3000, 800, 115, 95,  0, PF_VOICED | PF_VOWEL },
    [PH_IH]      = { 400, 1950, 2580,  55,  85, 135, 3000, 800,  85, 95,  0, PF_VOICED | PF_VOWEL },
    [PH_EY]      = { 480, 2100, 2680,  60,  85, 135, 3000, 800, 125, 95,  0, PF_VOICED | PF_VOWEL },
    [PH_EH]      = { 550, 1790, 2500,  65,  85, 140, 3000, 800,  95, 98,  0, PF_VOICED | PF_VOWEL },
    [PH_AE]      = { 690, 1680, 2500,  75,  95, 150, 3000, 800, 120, 100, 0, PF_VOICED | PF_VOWEL },
    [PH_AA]      = { 710, 1100, 2540,  75,  95, 150, 3000, 800, 120, 100, 0, PF_VOICED | PF_VOWEL },
    [PH_AO]      = { 590,  880, 2540,  70,  85, 145, 3000, 800, 115, 98,  0, PF_VOICED | PF_VOWEL },
    [PH_OW]      = { 450,  890, 2450,  65,  80, 140, 3000, 800, 125, 96,  0, PF_VOICED | PF_VOWEL },
    [PH_UH]      = { 450, 1030, 2380,  60,  85, 140, 3000, 800,  85, 92,  0, PF_VOICED | PF_VOWEL },
    [PH_UW]      = { 310,  860, 2250,  55,  80, 135, 3000, 800, 115, 92,  0, PF_VOICED | PF_VOWEL },
    [PH_AH]      = { 620, 1220, 2550,  70,  90, 145, 3000, 800,  90, 96,  0, PF_VOICED | PF_VOWEL },
    [PH_AX]      = { 500, 1400, 2480,  70,  95, 150, 3000, 800,  65, 85,  0, PF_VOICED | PF_VOWEL },
    [PH_ER]      = { 480, 1350, 1680,  65,  85, 120, 3000, 800, 110, 95,  0, PF_VOICED | PF_VOWEL },
    // Diphthongs (placeholders; expanded into vowel pairs)
    [PH_AY]      = { 710, 1100, 2540,  85, 110, 170, 3000, 800, 130, 98,  0, PF_VOICED | PF_VOWEL },
    [PH_AW]      = { 710, 1100, 2540,  85, 110, 170, 3000, 800, 130, 98,  0, PF_VOICED | PF_VOWEL },
    [PH_OY]      = { 590,  880, 2540,  80, 100, 160, 3000, 800, 130, 98,  0, PF_VOICED | PF_VOWEL },
    // Liquids, glides, nasals
    [PH_L]       = { 360, 1050, 2650,  70, 110, 180, 3000, 800,  75, 80,  0, PF_VOICED },
    [PH_R]       = { 420, 1280, 1620,  75, 105, 140, 3000, 800,  75, 82,  0, PF_VOICED },
    [PH_W]       = { 280,  640, 2250,  60,  85, 150, 3000, 800,  82, 88,  0, PF_VOICED },
    [PH_Y]       = { 270, 2200, 2950,  60,  95, 160, 3000, 800,  70, 82,  0, PF_VOICED },
    [PH_M]       = { 280, 1050, 2200,  90, 180, 240, 2000, 900,  78, 68,  0, PF_VOICED | PF_NASAL },
    [PH_N]       = { 280, 1650, 2500,  90, 180, 240, 2500, 900,  75, 68,  0, PF_VOICED | PF_NASAL },
    [PH_NG]      = { 280, 2100, 2600,  90, 180, 240, 2500, 900,  82, 65,  0, PF_VOICED | PF_NASAL },
    // Fricatives
    [PH_F]       = { 400, 1300, 2400, 150, 200, 250, 3400, 2200, 84,  0, 44, PF_FRIC },
    [PH_V]       = { 320, 1300, 2400, 120, 180, 240, 3200, 1800, 74, 62, 24, PF_VOICED | PF_FRIC },
    [PH_TH]      = { 400, 1500, 2500, 150, 200, 250, 3700, 2200, 82,  0, 40, PF_FRIC },
    [PH_DH]      = { 320, 1500, 2500, 120, 180, 240, 3300, 1800, 68, 62, 26, PF_VOICED | PF_FRIC },
    [PH_S]       = { 400, 1750, 2650, 150, 200, 250, 4800, 1400, 90,  0, 48, PF_FRIC },
    [PH_Z]       = { 300, 1750, 2650, 110, 160, 220, 4600, 1200, 78, 66, 22, PF_VOICED | PF_FRIC },
    [PH_SH]      = { 400, 1950, 2600, 150, 200, 250, 2450,  950, 92,  0, 52, PF_FRIC },
    [PH_ZH]      = { 300, 1950, 2600, 110, 160, 220, 2400,  950, 76, 62, 26, PF_VOICED | PF_FRIC },
    [PH_HH]      = { 500, 1500, 2500, 120, 160, 220, 1600, 1400, 62,  0, 36, PF_ASPIRATED },
    // Stops (unvoiced P/T/K have longer duration for 30-35 ms VOT aspiration)
    [PH_P]       = { 300,  900, 2100, 120, 180, 240,  950,  900, 84,  0, 48, PF_STOP },
    [PH_B]       = { 240,  900, 2100, 100, 160, 220,  850,  900, 58, 52, 18, PF_VOICED | PF_STOP },
    [PH_T]       = { 320, 1750, 2650, 120, 180, 240, 3200, 1700, 82,  0, 50, PF_STOP },
    [PH_D]       = { 260, 1750, 2650, 100, 160, 220, 2800, 1500, 58, 54, 20, PF_VOICED | PF_STOP },
    [PH_K]       = { 320, 1950, 2400, 120, 180, 240, 1900, 1100, 88,  0, 48, PF_STOP },
    [PH_G]       = { 260, 1950, 2400, 100, 160, 220, 1750, 1100, 60, 54, 20, PF_VOICED | PF_STOP },
    // Affricates (dedicated closure + crisp fricative release)
    [PH_CH]      = { 380, 1950, 2600, 140, 190, 240, 2550,  950, 96,  0, 56, PF_AFFRIC },
    [PH_JH]      = { 300, 1950, 2600, 110, 170, 220, 2450,  950, 88, 58, 38, PF_VOICED | PF_AFFRIC },
    // Pauses
    [PH_PAU_WORD]   = { 500, 1500, 2500, 100, 150, 200, 3000, 800,  65, 0, 0, 0 },
    [PH_PAU_COMMA]  = { 500, 1500, 2500, 100, 150, 200, 3000, 800, 160, 0, 0, 0 },
    [PH_PAU_PERIOD] = { 500, 1500, 2500, 100, 150, 200, 3000, 800, 240, 0, 0, 0 },
};

// ============================================================================
// Compact NRL-style English Letter-to-Phoneme Rules (Public Domain 1976 rules)
// Stored with fixed inline arrays (zero pointer relocations for PIC .ptfx!)
// Pattern symbols:
//   '#' = 1 or more vowels (A,E,I,O,U,Y)
//   ':' = 0 or more consonants
//   '^' = 1 consonant
//   '.' = voiced consonant (B,D,V,G,J,L,M,N,R,W,Z)
//   '+' = front vowel (E,I,Y)
//   ' ' = word boundary (non-letter)
// ============================================================================
typedef struct {
    char left[5];
    char mid[7];
    char right[6];
    uint8_t out[4]; // up to 4 phonemes, 0 (PH_SIL) = end
} LtsRule;

static const LtsRule kLtsRules[] = {
    // High-frequency irregular words (exact word-bounded matches)
    { " ", "THE",     " ",  { PH_DH, PH_AX, 0, 0 } },
    { " ", "YOU",     " ",  { PH_Y,  PH_UW, 0, 0 } },
    { " ", "YOUR",    " ",  { PH_Y,  PH_AO, PH_R, 0 } },
    { " ", "ARE",     " ",  { PH_AA, PH_R,  0, 0 } },
    { " ", "ZERO",    " ",  { PH_Z,  PH_IY, PH_R,  PH_OW } },
    { " ", "ONE",     " ",  { PH_W,  PH_AH, PH_N, 0 } },
    { " ", "TWO",     " ",  { PH_T,  PH_UW, 0, 0 } },
    { " ", "FOUR",    " ",  { PH_F,  PH_AO, PH_R, 0 } },
    { " ", "EIGHT",   " ",  { PH_EY, PH_T,  0, 0 } },
    { " ", "TO",      " ",  { PH_T,  PH_UW, 0, 0 } },
    { " ", "DO",      " ",  { PH_D,  PH_UW, 0, 0 } },
    { " ", "OF",      " ",  { PH_AH, PH_V,  0, 0 } },
    { " ", "HAVE",    " ",  { PH_HH, PH_AE, PH_V, 0 } },
    { " ", "WHAT",    " ",  { PH_W,  PH_AH, PH_T, 0 } },
    { " ", "WHO",     " ",  { PH_HH, PH_UW, 0, 0 } },
    { " ", "WHERE",   " ",  { PH_W,  PH_EH, PH_R, 0 } },
    { " ", "THERE",   " ",  { PH_DH, PH_EH, PH_R, 0 } },
    { " ", "HERE",    " ",  { PH_HH, PH_IH, PH_R, 0 } },
    { " ", "THIS",    " ",  { PH_DH, PH_IH, PH_S, 0 } },
    { " ", "THAT",    " ",  { PH_DH, PH_AE, PH_T, 0 } },
    { " ", "THEY",    " ",  { PH_DH, PH_EY, 0, 0 } },
    { " ", "THEM",    " ",  { PH_DH, PH_EH, PH_M, 0 } },
    { " ", "WITH",    " ",  { PH_W,  PH_IH, PH_DH, 0 } },
    { " ", "FROM",    " ",  { PH_F,  PH_R,  PH_AH, PH_M } },
    { " ", "SOME",    " ",  { PH_S,  PH_AH, PH_M, 0 } },
    { " ", "COME",    " ",  { PH_K,  PH_AH, PH_M, 0 } },
    { " ", "LOVE",    " ",  { PH_L,  PH_AH, PH_V, 0 } },
    { " ", "HELLO",   " ",  { PH_HH, PH_EH, PH_L, PH_OW } },
    { " ", "WORLD",   " ",  { PH_W,  PH_ER, PH_L, PH_D } },
    { " ", "SYNTH",   " ",  { PH_S,  PH_IH, PH_N, PH_TH } },
    { " ", "POLY",    "",   { PH_P,  PH_AA, PH_L, PH_IY } },
    { " ", "SAY",     " ",  { PH_S,  PH_EY, 0, 0 } },
    { " ", "I",       " ",  { PH_AY, 0,     0, 0 } },
    { " ", "A",       " ",  { PH_AX, 0,     0, 0 } },

    // Common suffixes & multi-letter clusters
    { "",  "TION",    "",   { PH_SH, PH_AX, PH_N, 0 } },
    { "",  "SION",    "",   { PH_ZH, PH_AX, PH_N, 0 } },
    { "",  "OUGH",    "",   { PH_OW, 0,     0, 0 } },
    { "",  "IGHT",    "",   { PH_AY, PH_T,  0, 0 } },
    { "",  "AUGH",    "",   { PH_AO, 0,     0, 0 } },
    { "",  "EIGH",    "",   { PH_EY, 0,     0, 0 } },
    { "",  "ING",     " ",  { PH_IH, PH_NG, 0, 0 } },
    { "",  "ABLE",    " ",  { PH_AX, PH_B,  PH_AX, PH_L } },
    { "",  "FULL",    "",   { PH_F,  PH_UH, PH_L, 0 } },
    { "",  "NESS",    " ",  { PH_N,  PH_AX, PH_S, 0 } },
    { "",  "MENT",    " ",  { PH_M,  PH_AX, PH_N, PH_T } },
    { "",  "SCH",     "",   { PH_S,  PH_K,  0, 0 } },
    { "",  "TCH",     "",   { PH_CH, 0,     0, 0 } },
    { "",  "DGE",     "",   { PH_JH, 0,     0, 0 } },
    { "",  "CK",      "",   { PH_K,  0,     0, 0 } },
    { "",  "CH",      "",   { PH_CH, 0,     0, 0 } },
    { "",  "SH",      "",   { PH_SH, 0,     0, 0 } },
    { "",  "PH",      "",   { PH_F,  0,     0, 0 } },
    { "",  "WH",      "",   { PH_W,  0,     0, 0 } },
    { "",  "TH",      "E ", { PH_DH, 0,     0, 0 } },
    { "",  "TH",      "",   { PH_TH, 0,     0, 0 } },
    { "",  "NG",      "",   { PH_NG, 0,     0, 0 } },
    { "",  "NK",      "",   { PH_NG, PH_K,  0, 0 } },
    { "",  "QU",      "",   { PH_K,  PH_W,  0, 0 } },
    { " ", "KN",      "",   { PH_N,  0,     0, 0 } },
    { " ", "WR",      "",   { PH_R,  0,     0, 0 } },
    { "",  "GH",      "",   { 0,     0,     0, 0 } }, // silent GH
    { "",  "MB",      " ",  { PH_M,  0,     0, 0 } },
    { "",  "LE",      " ",  { PH_AX, PH_L,  0, 0 } },

    // A rules
    { "",  "AI",      "",   { PH_EY, 0, 0, 0 } },
    { "",  "AY",      "",   { PH_EY, 0, 0, 0 } },
    { "",  "AU",      "",   { PH_AO, 0, 0, 0 } },
    { "",  "AW",      "",   { PH_AO, 0, 0, 0 } },
    { "",  "ALL",     "",   { PH_AO, PH_L, 0, 0 } },
    { "",  "ALK",     "",   { PH_AO, PH_K, 0, 0 } },
    { "",  "AR",      " ",  { PH_AA, PH_R, 0, 0 } },
    { "",  "AR",      "^",  { PH_AA, PH_R, 0, 0 } },
    { "",  "ARE",     " ",  { PH_EH, PH_R, 0, 0 } },
    { "",  "AIR",     "",   { PH_EH, PH_R, 0, 0 } },
    { "",  "A",       "^E ",{ PH_EY, 0, 0, 0 } },
    { "",  "A",       "^+", { PH_EY, 0, 0, 0 } },
    { "#", "A",       " ",  { PH_AX, 0, 0, 0 } },
    { "",  "A",       "",   { PH_AE, 0, 0, 0 } },

    // B rules
    { "",  "BB",      "",   { PH_B,  0, 0, 0 } },
    { "",  "B",       "",   { PH_B,  0, 0, 0 } },

    // C rules
    { "",  "CI",      "#",  { PH_SH, 0, 0, 0 } },
    { "",  "C",       "+",  { PH_S,  0, 0, 0 } },
    { "",  "CC",      "+",  { PH_K,  PH_S, 0, 0 } },
    { "",  "CC",      "",   { PH_K,  0, 0, 0 } },
    { "",  "C",       "",   { PH_K,  0, 0, 0 } },

    // D rules
    { "",  "DD",      "",   { PH_D,  0, 0, 0 } },
    { "",  "D",       "",   { PH_D,  0, 0, 0 } },

    // E rules
    { "",  "EE",      "",   { PH_IY, 0, 0, 0 } },
    { "",  "EA",      "R",  { PH_IH, 0, 0, 0 } },
    { "",  "EA",      "",   { PH_IY, 0, 0, 0 } },
    { "",  "EI",      "",   { PH_IY, 0, 0, 0 } },
    { "",  "EY",      " ",  { PH_IY, 0, 0, 0 } },
    { "",  "EY",      "",   { PH_EY, 0, 0, 0 } },
    { "",  "EW",      "",   { PH_Y,  PH_UW, 0, 0 } },
    { "",  "EU",      "",   { PH_Y,  PH_UW, 0, 0 } },
    { "",  "ER",      "",   { PH_ER, 0, 0, 0 } },
    { "#", "ED",      " ",  { PH_D,  0, 0, 0 } },
    { "#", "ES",      " ",  { PH_Z,  0, 0, 0 } },
    { "#:","E",       " ",  { 0,     0, 0, 0 } }, // silent final E
    { "",  "E",       " ",  { PH_IY, 0, 0, 0 } }, // short word final E (ME, BE, WE)
    { "",  "E",       "^E ",{ PH_IY, 0, 0, 0 } },
    { "",  "E",       "",   { PH_EH, 0, 0, 0 } },

    // F rules
    { "",  "FF",      "",   { PH_F,  0, 0, 0 } },
    { "",  "F",       "",   { PH_F,  0, 0, 0 } },

    // G rules
    { "",  "GG",      "",   { PH_G,  0, 0, 0 } },
    { "",  "GE",      " ",  { PH_JH, 0, 0, 0 } },
    { "",  "G",       "+",  { PH_JH, 0, 0, 0 } },
    { "",  "G",       "",   { PH_G,  0, 0, 0 } },

    // H rules
    { "",  "H",       "#",  { PH_HH, 0, 0, 0 } },
    { "",  "H",       "",   { 0,     0, 0, 0 } }, // silent H before consonant/end

    // I rules
    { "",  "IE",      " ",  { PH_IY, 0, 0, 0 } },
    { "",  "IE",      "",   { PH_IY, 0, 0, 0 } },
    { "",  "IR",      "^",  { PH_ER, 0, 0, 0 } },
    { "",  "IR",      " ",  { PH_ER, 0, 0, 0 } },
    { "",  "I",       "^E ",{ PH_AY, 0, 0, 0 } },
    { "",  "I",       "ND", { PH_AY, 0, 0, 0 } },
    { "",  "I",       "LD", { PH_AY, 0, 0, 0 } },
    { "",  "I",       "",   { PH_IH, 0, 0, 0 } },

    // J, K, L, M, N rules
    { "",  "J",       "",   { PH_JH, 0, 0, 0 } },
    { "",  "K",       "",   { PH_K,  0, 0, 0 } },
    { "",  "LL",      "",   { PH_L,  0, 0, 0 } },
    { "",  "L",       "",   { PH_L,  0, 0, 0 } },
    { "",  "MM",      "",   { PH_M,  0, 0, 0 } },
    { "",  "M",       "",   { PH_M,  0, 0, 0 } },
    { "",  "NN",      "",   { PH_N,  0, 0, 0 } },
    { "",  "N",       "",   { PH_N,  0, 0, 0 } },

    // O rules
    { "",  "OO",      "K",  { PH_UH, 0, 0, 0 } },
    { "",  "OO",      "D",  { PH_UH, 0, 0, 0 } },
    { "",  "OO",      "",   { PH_UW, 0, 0, 0 } },
    { "",  "OA",      "",   { PH_OW, 0, 0, 0 } },
    { "",  "OI",      "",   { PH_OY, 0, 0, 0 } },
    { "",  "OY",      "",   { PH_OY, 0, 0, 0 } },
    { "",  "OU",      "",   { PH_AW, 0, 0, 0 } },
    { "",  "OW",      " ",  { PH_OW, 0, 0, 0 } },
    { "",  "OW",      "N",  { PH_AW, 0, 0, 0 } },
    { "",  "OW",      "",   { PH_OW, 0, 0, 0 } },
    { "",  "OR",      "",   { PH_AO, PH_R, 0, 0 } },
    { "",  "O",       "LD", { PH_OW, 0, 0, 0 } },
    { "",  "O",       "^E ",{ PH_OW, 0, 0, 0 } },
    { "",  "O",       " ",  { PH_OW, 0, 0, 0 } },
    { "",  "O",       "",   { PH_AA, 0, 0, 0 } },

    // P, Q, R rules
    { "",  "PP",      "",   { PH_P,  0, 0, 0 } },
    { "",  "P",       "",   { PH_P,  0, 0, 0 } },
    { "",  "Q",       "",   { PH_K,  0, 0, 0 } },
    { "",  "RR",      "",   { PH_R,  0, 0, 0 } },
    { "",  "R",       "",   { PH_R,  0, 0, 0 } },

    // S rules
    { "",  "SS",      "",   { PH_S,  0, 0, 0 } },
    { "",  "SH",      "",   { PH_SH, 0, 0, 0 } },
    { ".", "S",       " ",  { PH_Z,  0, 0, 0 } },
    { "#", "S",       "#",  { PH_Z,  0, 0, 0 } },
    { "",  "S",       "",   { PH_S,  0, 0, 0 } },

    // T rules
    { "",  "TT",      "",   { PH_T,  0, 0, 0 } },
    { "",  "T",       "",   { PH_T,  0, 0, 0 } },

    // U rules
    { "",  "UR",      "^",  { PH_ER, 0, 0, 0 } },
    { "",  "UR",      " ",  { PH_ER, 0, 0, 0 } },
    { "",  "UE",      " ",  { PH_UW, 0, 0, 0 } },
    { "",  "UI",      "",   { PH_UW, 0, 0, 0 } },
    { "",  "U",       "^E ",{ PH_Y,  PH_UW, 0, 0 } },
    { "",  "U",       "",   { PH_AH, 0, 0, 0 } },

    // V, W, X, Y, Z rules
    { "",  "V",       "",   { PH_V,  0, 0, 0 } },
    { "",  "W",       "",   { PH_W,  0, 0, 0 } },
    { "",  "X",       "",   { PH_K,  PH_S, 0, 0 } },
    { " ", "Y",       "",   { PH_Y,  0, 0, 0 } },
    { "",  "Y",       "#",  { PH_Y,  0, 0, 0 } },
    { "#", "Y",       " ",  { PH_IY, 0, 0, 0 } },
    { "",  "Y",       " ",  { PH_AY, 0, 0, 0 } },
    { "",  "Y",       "",   { PH_IH, 0, 0, 0 } },
    { "",  "ZZ",      "",   { PH_Z,  0, 0, 0 } },
    { "",  "Z",       "",   { PH_Z,  0, 0, 0 } },
};

#define NUM_LTS_RULES ((uint32_t)(sizeof(kLtsRules) / sizeof(kLtsRules[0])))

// Digit words (inline char arrays, no pointer relocations!)
static const char kDigitWords[10][6] = {
    "ZERO", "ONE", "TWO", "THREE", "FOUR",
    "FIVE", "SIX", "SEVEN", "EIGHT", "NINE"
};

// Raw phoneme token table for [HH EH L OW] mode
typedef struct {
    char name[3];
    uint8_t id;
} PhoneName;

static const PhoneName kPhoneNames[] = {
    {"IY", PH_IY}, {"IH", PH_IH}, {"EY", PH_EY}, {"EH", PH_EH}, {"AE", PH_AE},
    {"AA", PH_AA}, {"AO", PH_AO}, {"OW", PH_OW}, {"UH", PH_UH}, {"UW", PH_UW},
    {"AH", PH_AH}, {"AX", PH_AX}, {"ER", PH_ER}, {"AY", PH_AY}, {"AW", PH_AW},
    {"OY", PH_OY}, {"L",  PH_L},  {"R",  PH_R},  {"W",  PH_W},  {"Y",  PH_Y},
    {"M",  PH_M},  {"N",  PH_N},  {"NG", PH_NG}, {"F",  PH_F},  {"V",  PH_V},
    {"TH", PH_TH}, {"DH", PH_DH}, {"S",  PH_S},  {"Z",  PH_Z},  {"SH", PH_SH},
    {"ZH", PH_ZH}, {"HH", PH_HH}, {"P",  PH_P},  {"B",  PH_B},  {"T",  PH_T},
    {"D",  PH_D},  {"K",  PH_K},  {"G",  PH_G},  {"CH", PH_CH}, {"JH", PH_JH},
};
#define NUM_PHONE_NAMES ((uint32_t)(sizeof(kPhoneNames) / sizeof(kPhoneNames[0])))

// ============================================================================
// Freestanding character & matching helpers
// ============================================================================
static inline char to_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}
static inline int is_alpha(char c) {
    return (c >= 'A' && c <= 'Z');
}
static inline int is_vowel(char c) {
    return (c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U' || c == 'Y');
}
static inline int is_consonant(char c) {
    return is_alpha(c) && !is_vowel(c);
}
static inline int is_voiced_cons(char c) {
    return (c == 'B' || c == 'D' || c == 'V' || c == 'G' || c == 'J' ||
            c == 'L' || c == 'M' || c == 'N' || c == 'R' || c == 'W' || c == 'Z');
}
static inline int is_front_vowel(char c) {
    return (c == 'E' || c == 'I' || c == 'Y');
}

static uint32_t str_len_max(const char* s, uint32_t max_n) {
    uint32_t n = 0;
    if (!s) return 0;
    while (n < max_n && s[n] != '\0') n++;
    return n;
}

static int match_left(const char* pat, const char* text, int pos) {
    int plen = (int)str_len_max(pat, 5);
    int pi = plen - 1;
    int ti = pos - 1;
    while (pi >= 0) {
        char p = pat[pi];
        if (p == ' ') {
            if (ti >= 0 && is_alpha(text[ti])) return 0;
            pi--;
        } else if (p == '#') {
            if (ti < 0 || !is_vowel(text[ti])) return 0;
            while (ti >= 0 && is_vowel(text[ti])) ti--;
            pi--;
        } else if (p == ':') {
            while (ti >= 0 && is_consonant(text[ti])) ti--;
            pi--;
        } else if (p == '^') {
            if (ti < 0 || !is_consonant(text[ti])) return 0;
            ti--; pi--;
        } else if (p == '.') {
            if (ti < 0 || !is_voiced_cons(text[ti])) return 0;
            ti--; pi--;
        } else if (p == '+') {
            if (ti < 0 || !is_front_vowel(text[ti])) return 0;
            ti--; pi--;
        } else {
            if (ti < 0 || text[ti] != p) return 0;
            ti--; pi--;
        }
    }
    return 1;
}

static int match_right(const char* pat, const char* text, int pos, int tlen) {
    int pi = 0;
    int ti = pos;
    while (pat[pi] != '\0') {
        char p = pat[pi];
        if (p == ' ') {
            if (ti < tlen && is_alpha(text[ti])) return 0;
            pi++;
        } else if (p == '#') {
            if (ti >= tlen || !is_vowel(text[ti])) return 0;
            while (ti < tlen && is_vowel(text[ti])) ti++;
            pi++;
        } else if (p == ':') {
            while (ti < tlen && is_consonant(text[ti])) ti++;
            pi++;
        } else if (p == '^') {
            if (ti >= tlen || !is_consonant(text[ti])) return 0;
            ti++; pi++;
        } else if (p == '.') {
            if (ti >= tlen || !is_voiced_cons(text[ti])) return 0;
            ti++; pi++;
        } else if (p == '+') {
            if (ti >= tlen || !is_front_vowel(text[ti])) return 0;
            ti++; pi++;
        } else {
            if (ti >= tlen || text[ti] != p) return 0;
            ti++; pi++;
        }
    }
    return 1;
}

#endif /* SPEECH_PHONEMES_H_ */
