// Copyright 2020 Wojciech Jakóbczyk (jakobczyk.woj@gmail.com)

#include "effect_polyverb.h"
#include "cr_mtb_buffer.h"
#include <cr_section_macros.h>
#include "utility/dspinst.h"

extern uint16_t externalRamReverbBuff[];
#ifdef PLATFORM_IMX
// Place buffer E (8 of 12 reads and 8 of 11 writes per reverb sample) in internal SRAM on i.MX.
static uint16_t internalRamReverbBuff[16384] __attribute__((section(".noinit")));
#else
// On MK66 keep buffer E in external SDRAM to preserve internal heap/stack headroom.
static __NOINIT(EXTERNAL_RAM) uint16_t internalRamReverbBuff[16384];
alignas(4) static __NOINIT(EXTERNAL_RAM) int16_t studioReverbBuff[StudioReverb::kExternalSamples];
#endif

AudioEffectPolyverb::AudioEffectPolyverb()
  : AudioStream(kInputs, inputQueueArray)
{
    buffer = internalRamReverbBuff;
    buffer2 = externalRamReverbBuff;
    reverb.Init(buffer, buffer2);
#ifdef HAS_STUDIO_REVERB
    studio.setMemory(studioReverbBuff);
#endif

    reverb.SetInputGain(0.1f);
    reverb.SetDiffusion(0.625f);
    setTime(0.7f);
    setDamp(0.2f);
    setAmount(0.8f);
    blockUpdate();
}

AudioEffectPolyverb::~AudioEffectPolyverb()
{
}

#ifdef AUDIO_NULL_IS_SILENCE
static bool isSilentOrMissing(const audio_block_t* block)
{
    if (block == NULL)
        return true;
    const uint32_t* p = (const uint32_t*)block->data;
    for (int i = 0; i < AUDIO_BLOCK_SAMPLES / 2; i++)
    {
        if (p[i] != 0)
            return false;
    }
    return true;
}
#endif

AUDIO_CORE_RAM void AudioEffectPolyverb::update(void)
{
    if (isBlockedUpdate)
        return;

#ifdef HAS_STUDIO_REVERB
    // Output 0 of the delay is the right side.
    audio_block_t* delay[2] = { receiveReadOnly(4), receiveReadOnly(3) };
    const bool hasDelay = delaySend != 0 && (delay[0] != nullptr || delay[1] != nullptr);
    const struct Releaser
    {
        audio_block_t** blocks;
        ~Releaser()
        {
            for (int i = 0; i < 2; i++)
                if (blocks[i] != nullptr)
                    release(blocks[i]);
        }
    } releaser = { delay };
    if (updateStudio(hasDelay ? delay : nullptr))
        return;
#else
    constexpr bool hasDelay = false;
#endif

    audio_block_t* block_left;
    audio_block_t* block_right;

#ifdef AUDIO_NULL_IS_SILENCE
    // Peek read-only first so shared zero blocks while asleep never allocate or copy memory.
    audio_block_t* ro_left = receiveReadOnly(0);
    audio_block_t* ro_right = receiveReadOnly(1);
    const bool silentIn = !hasDelay && isSilentOrMissing(ro_left) && isSilentOrMissing(ro_right);
    if (silentIn && reverb.IsQuiet())
    {
        // Silent input and a reverb that has decayed below 1 LSB everywhere (the line buffers are zero): nothing to compute, nothing to
        // transmit. The next block with sound starts from a clean reverb.
        if (ro_left)
            release(ro_left);
        if (ro_right)
            release(ro_right);
        reverb.SkipQuiet(AUDIO_BLOCK_SAMPLES);
        return;
    }
    auto toWritable = [this](audio_block_t*& ro) -> audio_block_t*
    {
        if (ro == NULL)
        {
            audio_block_t* blk = allocate();
            if (blk)
                memset(blk->data, 0, sizeof(blk->data));
            return blk;
        }
        if (ro->ref_count == 1)
        {
            audio_block_t* blk = ro;
            ro = NULL;
            return blk;
        }
        audio_block_t* blk = allocate();
        if (blk)
        {
            memcpy(blk->data, ro->data, sizeof(blk->data));
            release(ro);
            ro = NULL;
        }
        return blk;
    };
    block_left = toWritable(ro_left);
    block_right = block_left ? toWritable(ro_right) : NULL;
    if (block_left == NULL || block_right == NULL)
    {
        if (ro_left)
            release(ro_left);
        if (ro_right)
            release(ro_right);
        if (block_left)
            release(block_left);
        if (block_right)
            release(block_right);
        return;
    }
#else
    block_left = receiveWritable(0);
    if (block_left == NULL)
        return;
    block_right = receiveWritable(1);
    if (block_right == NULL)
    {
        release(block_left);
        return;
    }
#endif

#ifdef HAS_STUDIO_REVERB
    if (isBack)
    {
        StudioReverb::fadeIn(block_left->data);
        StudioReverb::fadeIn(block_right->data);
        isBack = false;
    }
#endif
#ifdef HAS_STUDIO_REVERB
    if (hasDelay)
    {
        addDelay(block_left->data, delay, true, 0);
        memcpy(block_right->data, block_left->data, sizeof(block_left->data)); // both inputs are the same
    }
#endif
    reverb.Process(block_left->data, block_right->data, AUDIO_BLOCK_SAMPLES);
#ifdef AUDIO_NULL_IS_SILENCE
    if (!silentIn)
        reverb.ClearQuiet();
#endif

#ifdef HAS_STUDIO_REVERB
    if (isStudioWanted)
    {
        // Its last block: it fades out.
        StudioReverb::fadeOut(block_left->data);
        StudioReverb::fadeOut(block_right->data);
        isStudio = true;
        classicToClear = 2 * 16384;
    }
#endif

    transmit(block_left, 0);
    transmit(block_right, 1);

    release(block_left);
    release(block_right);
}

#ifdef HAS_STUDIO_REVERB
AUDIO_CORE_RAM void AudioEffectPolyverb::addDelay(int16_t* data, audio_block_t* const delay[2], bool isMono, int side) const
{
    // The order of the two does not matter for both together.
    const int32_t gain = isMono ? delaySend / 2 : delaySend;
    for (int i = 0; i < 2; i++)
    {
        if (delay[i] == nullptr || (!isMono && i != side))
            continue;
        const int16_t* const from = delay[i]->data;
        for (int n = 0; n < AUDIO_BLOCK_SAMPLES; n++)
            data[n] = saturate16(data[n] + signed_multiply_32x16b(gain, from[n]));
    }
}

// Returns true when it has done the block, and the classic reverb has nothing to do.
AUDIO_CORE_RAM bool AudioEffectPolyverb::updateStudio(audio_block_t* delay[2])
{
    if (!isStudio)
    {
        if (audio_block_t* block = receiveReadOnly(2))
            release(block);
        // With nothing to fade out it can change at once.
        if (!isStudioWanted || !reverb.IsQuiet())
            return false;
        isStudio = true;
    }
    if (classicToClear > 0)
    {
        classicToClear -= 4096;
        uint16_t* const from = classicToClear >= 16384 ? buffer2 + classicToClear - 16384 : buffer + classicToClear;
        memset(from, 0, 4096 * sizeof(uint16_t));
        if (classicToClear == 0)
            reverb.ResetState();
    }

    audio_block_t* in[3];
    for (int i = 0; i < 3; i++)
        in[i] = receiveReadOnly(i);
    const audio_block_t* const inLeft = in[0];
    const audio_block_t* const inRight = isStereoIn ? in[2] : in[0];
    if (!isStudioWanted)
        studio.leave();

    bool hasLeft = studio.isResting();
    if (isStudioWanted ? !hasLeft || delay != nullptr || !isSilentOrMissing(inLeft) || !isSilentOrMissing(inRight) : !hasLeft)
    {
        audio_block_t* const left = allocate();
        audio_block_t* const right = allocate();
        if (left != nullptr && right != nullptr)
        {
            const auto copy = [](audio_block_t* to, const audio_block_t* from) {
                from != nullptr ? memcpy(to->data, from->data, sizeof(to->data)) : memset(to->data, 0, sizeof(to->data));
            };
            copy(left, inLeft);
            copy(right, inRight);
            if (delay != nullptr)
            {
                addDelay(left->data, delay, !isStereoIn, 0);
                addDelay(right->data, delay, !isStereoIn, 1);
            }
            hasLeft = true;
            if (studio.process(left->data, right->data))
            {
                transmit(left, 0);
                transmit(right, 1);
            }
        }
        if (left != nullptr)
            release(left);
        if (right != nullptr)
            release(right);
    }
    if (!isStudioWanted && hasLeft && classicToClear == 0)
    {
        isStudio = false; // its last block was faded out
        isBack = true;
    }
    for (audio_block_t* block : in)
    {
        if (block != nullptr)
            release(block);
    }
    return true;
}
#endif

AUDIO_CORE_FLASH void AudioEffectPolyverb::reset(void)
{
    blockUpdate();
    reverb.Reset();
#ifdef HAS_STUDIO_REVERB
    if (isStudioWanted || isStudio)
    {
        studio.restart(); // an export goes on from here
        classicToClear = 0;
        isStudio = isStudioWanted;
    }
#endif
    unblockUpdate();
}

AUDIO_CORE_FLASH bool AudioEffectPolyverb::isActive(void)
{
    return reverb.IsActive();
}

AUDIO_CORE_FLASH void AudioEffectPolyverb::setActiveThreshold(float threshold)
{
    reverb.SetActiveThreshold(threshold);
}
