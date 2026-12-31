#ifndef FILEMANAGER_SAMPLEMEMORYRELOAD_H_
#define FILEMANAGER_SAMPLEMEMORYRELOAD_H_

#include "FileManagerOperation.h"
#include "SampleMemorySave.h"
#include "mtStructs.h"

#include <stdint.h>

class SampleMemoryReload : public FileManagerOperation
{
  public:
    virtual void update() override;

    // All samples
    bool reload();
    // Only these, and the edited one if there is one. The others stay where they are, or are moved
    // if the edited one has another size now. If anything is not as expected, all are loaded.
    bool reload(uint64_t slots, const SampleMemorySave::Change& edited);

  private:
    enum SampleMemoryReloadStep
    {
        initStep,
        loadInstrumentStruct,
        loadInstrumentSample,
        finishStep,
    };

    SampleMemoryReloadStep operationStep;

    int currentInstrument;
    uint8_t sampleLoadStep;
    uint32_t currentInstrumentFileDataOffset;

    static constexpr uint64_t kAllSlots = (1ull << kSampleInstrumentsCount) - 1;
    uint64_t slotsToLoad = kAllSlots;
    SampleMemorySave::Change edited;
    uint32_t sizeBefore = 0;       // of the slot that is loaded, when only some are
    strInstrument unsavedSettings; // of the same slot, if autosave has not had them yet
    bool hasUnsavedSettings = false;

    bool isPartial() const { return slotsToLoad != kAllSlots; }
    bool makeRoomForEdited();
    bool moveToNextSlot();
    void loadAll();
    bool checkLoadedSlot();

    void sampleMemoryReloadInit();
    bool loadInstrStruct(int idx, uint32_t& instrumentFileDataOffsetOut);
    void sampleMemoryReloadFinish();
};

#endif /* FILEMANAGER_SAMPLEMEMORYRELOAD_H_ */
