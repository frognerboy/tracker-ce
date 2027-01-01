/* Audio Library for Teensy 3.X
 * Copyright (c) 2014, Paul Stoffregen, paul@pjrc.com
 *
 * Development of this audio library was funded by PJRC.COM, LLC by sales of
 * Teensy and Audio Adaptor boards.  Please support PJRC's efforts to develop
 * open source software by purchasing Teensy or other PJRC products.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice, development funding notice, and this permission
 * notice shall be included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

#include "output_i2s.h"
#include "config.h"
#include "memcpy_audio.h"

int16_t AudioOutputI2S::buffer_left[kAudioBlockSamples];
int16_t AudioOutputI2S::buffer_right[kAudioBlockSamples];
BlockRing AudioOutputI2S::ring;
void (*AudioOutputI2S::updateBuffersFunc)(void* left, void* right) = nullptr;

DMAMEM static uint32_t i2s_tx_buffer[kAudioBlockSamples * BlockRing::kBlocks];
// One for each block, and each leads to the next, so there is an interrupt after every block
static DMASetting blockSettings[BlockRing::kBlocks];

DMAChannel AudioOutputI2S::dma(false);

void AudioOutputI2S::setupBlocks()
{
    memset(i2s_tx_buffer, 0, sizeof(i2s_tx_buffer));
    for (int i = 0; i < BlockRing::kBlocks; i++)
    {
        auto* const tcd = blockSettings[i].TCD;
        tcd->SADDR = &i2s_tx_buffer[i * kAudioBlockSamples];
        tcd->SOFF = 2;
        tcd->ATTR = DMA_TCD_ATTR_SSIZE(1) | DMA_TCD_ATTR_DSIZE(1);
        tcd->NBYTES_MLNO = 2;
        tcd->SLAST = 0;
        tcd->DADDR = (void*)((uint32_t)&I2S0_TDR0 + 2);
        tcd->DOFF = 0;
        tcd->CITER_ELINKNO = kAudioBlockSamples * 2;
        tcd->BITER_ELINKNO = kAudioBlockSamples * 2;
        tcd->CSR = DMA_TCD_CSR_INTMAJOR;
        blockSettings[i].replaceSettingsOnCompletion(blockSettings[(i + 1) % BlockRing::kBlocks]);
    }
    dma = blockSettings[0];
}

void AudioOutputI2S::begin(void (*updateBuffersFunc)(void* left, void* right))
{
    this->updateBuffersFunc = updateBuffersFunc;
    dma.begin(true); // Allocate the DMA channel first

    // TODO: should we set & clear the I2S_TCSR_SR bit here?
    config_i2s();
    // CORE_PIN22_CONFIG = PORT_PCR_MUX(6); // pin 22, PTC1, I2S0_TXD0
    PORTE_PCR10 = PORT_PCR_MUX(4);

    setupBlocks();
    dma.triggerAtHardwareEvent(DMAMUX_SOURCE_I2S0_TX);
    dma.enable();

    I2S0_TCSR = I2S_TCSR_SR;
    I2S0_TCSR = I2S_TCSR_TE | I2S_TCSR_BCE | I2S_TCSR_FRDE;
    dma.attachInterrupt(isr);
    dma.setInterruptPriority(kAudioOutputInterruptLevel);
}

int AudioOutputI2S::getPlaying()
{
    // At the very end of a block it is where the next one begins.
    const uint32_t at = (uint32_t)dma.TCD->SADDR - (uint32_t)i2s_tx_buffer;
    return at / (kAudioBlockSamples * sizeof(uint32_t)) % BlockRing::kBlocks;
}

void AudioOutputI2S::isr(void)
{
    dma.clearInterrupt();

    static int pause = 0;
    if (pause > 0)
    {
        pause--;
        return;
    }

    // One each time, or more to make up for late ones
    for (int i = 0;; i++)
    {
        ring.onPlaying(getPlaying());
        if (!ring.isWanted())
        {
            break;
        }
        if (i >= BlockRing::kMostAtOnce && ring.isLate())
        {
            // Too much for the processor. The buttons and the screen get some time, so that something
            // can be done about it, and do not wait for a pause that never comes.
            pause = 2; // the interrupt that waits already, and the next one
            break;
        }
        if (updateBuffersFunc != nullptr)
        {
            (*updateBuffersFunc)(buffer_left, buffer_right);
        }
        ring.onPlaying(getPlaying());
        const int block = ring.onMade();
        memcpy_tointerleaveLR((int16_t*)&i2s_tx_buffer[block * kAudioBlockSamples], buffer_left, buffer_right);
    }
}

// MCLK needs to be 48e6 / 1088 * 256 = 11.29411765 MHz -> 44.117647 kHz sample rate
//
#if F_CPU == 96000000 || F_CPU == 48000000 || F_CPU == 24000000
// PLL is at 96 MHz in these modes
#define MCLK_MULT 2
#define MCLK_DIV 17
#elif F_CPU == 72000000
#define MCLK_MULT 8
#define MCLK_DIV 51
#elif F_CPU == 120000000
#define MCLK_MULT 8
#define MCLK_DIV 85
#elif F_CPU == 144000000
#define MCLK_MULT 4
#define MCLK_DIV 51
#elif F_CPU == 168000000
#define MCLK_MULT 8
#define MCLK_DIV 119
#elif F_CPU == 180000000
#define MCLK_MULT 16
#define MCLK_DIV 255
#define MCLK_SRC 0
#elif F_CPU == 192000000
#define MCLK_MULT 1
#define MCLK_DIV 17
#elif F_CPU == 216000000
#define MCLK_MULT 8
#define MCLK_DIV 153
#define MCLK_SRC 0
#elif F_CPU == 240000000
#define MCLK_MULT 4
#define MCLK_DIV 85
#elif F_CPU == 16000000
#define MCLK_MULT 12
#define MCLK_DIV 17
#else
#error "This CPU Clock Speed is not supported by the Audio library";
#endif

#ifndef MCLK_SRC
#if F_CPU >= 20000000
#define MCLK_SRC 3 // the PLL
#else
#define MCLK_SRC 0 // system clock
#endif
#endif

void AudioOutputI2S::config_i2s(void)
{
    SIM_SCGC6 |= SIM_SCGC6_I2S;
    SIM_SCGC7 |= SIM_SCGC7_DMA;
    SIM_SCGC6 |= SIM_SCGC6_DMAMUX;

    // if either transmitter or receiver is enabled, do nothing
    if (I2S0_TCSR & I2S_TCSR_TE)
        return;
    if (I2S0_RCSR & I2S_RCSR_RE)
        return;

    // enable MCLK output
    I2S0_MCR = I2S_MCR_MICS(MCLK_SRC) | I2S_MCR_MOE;
    while (I2S0_MCR & I2S_MCR_DUF)
        ;
    I2S0_MDR = I2S_MDR_FRACT((MCLK_MULT - 1)) | I2S_MDR_DIVIDE((MCLK_DIV - 1));

    // configure transmitter
    I2S0_TMR = 0;
    I2S0_TCR1 = I2S_TCR1_TFW(1); // watermark at half fifo size
    I2S0_TCR2 = I2S_TCR2_SYNC(0) | I2S_TCR2_BCP | I2S_TCR2_MSEL(1) | I2S_TCR2_BCD | I2S_TCR2_DIV(1);
    I2S0_TCR3 = I2S_TCR3_TCE;
    I2S0_TCR4 = I2S_TCR4_FRSZ(1) | I2S_TCR4_SYWD(31) | I2S_TCR4_MF | I2S_TCR4_FSE | I2S_TCR4_FSP |
                I2S_TCR4_FSD;
    I2S0_TCR5 = I2S_TCR5_WNW(31) | I2S_TCR5_W0W(31) | I2S_TCR5_FBT(31);

    // configure receiver (sync'd to transmitter clocks)
    I2S0_RMR = 0;
    I2S0_RCR1 = I2S_RCR1_RFW(1);
    I2S0_RCR2 = I2S_RCR2_SYNC(1) | I2S_TCR2_BCP | I2S_RCR2_MSEL(1) | I2S_RCR2_BCD | I2S_RCR2_DIV(1);
    I2S0_RCR3 = I2S_RCR3_RCE;
    I2S0_RCR4 = I2S_RCR4_FRSZ(1) | I2S_RCR4_SYWD(31) | I2S_RCR4_MF | I2S_RCR4_FSE | I2S_RCR4_FSP |
                I2S_RCR4_FSD;
    I2S0_RCR5 = I2S_RCR5_WNW(31) | I2S_RCR5_W0W(31) | I2S_RCR5_FBT(31);

    // configure pin mux for 3 clock signals
    // CORE_PIN23_CONFIG = PORT_PCR_MUX(6); // pin 23, PTC2, I2S0_TX_FS (LRCLK)
    // CORE_PIN9_CONFIG  = PORT_PCR_MUX(6); // pin  9, PTC3, I2S0_TX_BCLK
    // CORE_PIN11_CONFIG = PORT_PCR_MUX(6); // pin 11, PTC6, I2S0_MCLK

    PORTE_PCR11 = PORT_PCR_MUX(4); // LRCLK
    PORTE_PCR12 = PORT_PCR_MUX(4); // BCLK
    PORTE_PCR6 = PORT_PCR_MUX(4);  // MCLK
}

/******************************************************************/

void AudioOutputI2Sslave::begin(void)
{
    dma.begin(true); // Allocate the DMA channel first

    // pinMode(2, OUTPUT);

    AudioOutputI2Sslave::config_i2s();
    CORE_PIN22_CONFIG = PORT_PCR_MUX(6); // pin 22, PTC1, I2S0_TXD0
    setupBlocks();
    dma.triggerAtHardwareEvent(DMAMUX_SOURCE_I2S0_TX);
    dma.enable();

    I2S0_TCSR = I2S_TCSR_SR;
    I2S0_TCSR = I2S_TCSR_TE | I2S_TCSR_BCE | I2S_TCSR_FRDE;
    dma.attachInterrupt(isr);
}

void AudioOutputI2Sslave::config_i2s(void)
{
    SIM_SCGC6 |= SIM_SCGC6_I2S;
    SIM_SCGC7 |= SIM_SCGC7_DMA;
    SIM_SCGC6 |= SIM_SCGC6_DMAMUX;

    // if either transmitter or receiver is enabled, do nothing
    if (I2S0_TCSR & I2S_TCSR_TE)
        return;
    if (I2S0_RCSR & I2S_RCSR_RE)
        return;

    // Select input clock 0
    // Configure to input the bit-clock from pin, bypasses the MCLK divider
    I2S0_MCR = I2S_MCR_MICS(0);
    I2S0_MDR = 0;

    // configure transmitter
    I2S0_TMR = 0;
    I2S0_TCR1 = I2S_TCR1_TFW(1); // watermark at half fifo size
    I2S0_TCR2 = I2S_TCR2_SYNC(0) | I2S_TCR2_BCP;

    I2S0_TCR3 = I2S_TCR3_TCE;
    I2S0_TCR4 = I2S_TCR4_FRSZ(1) | I2S_TCR4_SYWD(31) | I2S_TCR4_MF | I2S_TCR4_FSE | I2S_TCR4_FSP;

    I2S0_TCR5 = I2S_TCR5_WNW(31) | I2S_TCR5_W0W(31) | I2S_TCR5_FBT(31);

    // configure receiver (sync'd to transmitter clocks)
    I2S0_RMR = 0;
    I2S0_RCR1 = I2S_RCR1_RFW(1);
    I2S0_RCR2 = I2S_RCR2_SYNC(1) | I2S_TCR2_BCP;

    I2S0_RCR3 = I2S_RCR3_RCE;
    I2S0_RCR4 = I2S_RCR4_FRSZ(1) | I2S_RCR4_SYWD(31) | I2S_RCR4_MF | I2S_RCR4_FSE | I2S_RCR4_FSP |
                I2S_RCR4_FSD;

    I2S0_RCR5 = I2S_RCR5_WNW(31) | I2S_RCR5_W0W(31) | I2S_RCR5_FBT(31);

    // configure pin mux for 3 clock signals
    CORE_PIN23_CONFIG = PORT_PCR_MUX(6); // pin 23, PTC2, I2S0_TX_FS (LRCLK)
    CORE_PIN9_CONFIG = PORT_PCR_MUX(6);  // pin  9, PTC3, I2S0_TX_BCLK
    CORE_PIN11_CONFIG = PORT_PCR_MUX(6); // pin 11, PTC6, I2S0_MCLK
}
