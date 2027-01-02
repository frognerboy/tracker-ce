// Copyright 2020 Wojciech Jakóbczyk (jakobczyk.woj@gmail.com)

#include "AudioStream.h"

#include "reverb.h"

#ifndef PLATFORM_IMX
#define HAS_STUDIO_REVERB
#include "studio_reverb.h"
#endif

class AudioEffectPolyverb : public AudioStream
{
  public:
    AudioEffectPolyverb();
    ~AudioEffectPolyverb();
    virtual void update(void);

    // Reset/clear buffers
    void reset();

    // Does reverb still produce sound
    bool isActive();

    // Set threshold of activity check (sample value)
    void setActiveThreshold(float threshold);

    // Wet/dry ratio, 1.0 full wet
    void setAmount(float amount) { reverb.SetAmount(amount); }

    // Decay time, 1.0 infinite
    void setTime(float time) { reverb.SetTime(time); }

    // High frequency damping, 0-1
    void setDamp(float damp) { reverb.SetLP(damp); }

    // Delay lines diffusion ratio, 0-1
    void SetDiffusion(float diffusion) { reverb.SetDiffusion(diffusion); }

    // Predelay length, 0-1
    void SetPredelayLength(float length) { reverb.SetPredelayLength(length); }

#ifdef HAS_STUDIO_REVERB
    // From the main loop: the other styles of the reverb. isStereo: the third input is the right side then.
    void setStudio(const StudioReverb::Settings& settings, bool isStereo)
    {
        studio.set(settings);
        isStereoIn = isStereo;
        isStudioWanted = true;
    }
    void setClassic() { isStudioWanted = false; }
    // How much of the delay goes in as well, 0 to 1. Its two sides are the last two inputs.
    void setDelaySend(float gain) { delaySend = (int32_t)(gain * 65536.0f); }
#endif

    void blockUpdate()
    {
        isBlockedUpdate = true;
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
    }

    void unblockUpdate()
    {
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        isBlockedUpdate = false;
    }

  private:
#ifdef HAS_STUDIO_REVERB
    static constexpr int kInputs = 5;
    audio_block_t* inputQueueArray[kInputs];
    StudioReverb studio;
    volatile bool isStudioWanted = false, isStereoIn = false;
    bool isStudio = false, isBack = false; // isBack: the classic one begins again
    int classicToClear = 0; // samples of its two buffers, after it was left
    bool updateStudio(audio_block_t* delay[2]);
    volatile int32_t delaySend = 0;
    void addDelay(int16_t* data, audio_block_t* const delay[2], bool isMono, int side) const;
#else
    static constexpr int kInputs = 2;
    audio_block_t* inputQueueArray[kInputs];
#endif
    Reverb reverb;
    uint16_t* buffer;
    uint16_t* buffer2;
    volatile bool isBlockedUpdate;
};
