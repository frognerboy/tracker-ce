#include "SampleMemoryReload.h"

#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"

#include <cstring>

void SampleMemoryReload::update()
{
    SampleMemoryReloadStep nextStep = operationStep;

    switch (operationStep)
    {
        case SampleMemoryReloadStep::initStep:
        {
            sampleMemoryReloadInit();
            nextStep = moveToNextSlot() ? SampleMemoryReloadStep::loadInstrumentStruct
                                        : SampleMemoryReloadStep::finishStep;
            break;
        }
        case SampleMemoryReloadStep::loadInstrumentStruct:
        {
            if (isPartial())
            {
                sizeBefore = currentInstrument == edited.slot
                               ? edited.sizeAfter
                               : newFileManager.getSampleMemorySize(currentInstrument, currentInstrument);
                hasUnsavedSettings = currentInstrument != edited.slot &&
                                     newFileManager.isInstrumentStructChanged(currentInstrument);
                if (hasUnsavedSettings)
                {
                    unsavedSettings = mtProject.instrument[currentInstrument];
                }
            }

            if (loadInstrStruct(currentInstrument, currentInstrumentFileDataOffset))
            {
                nextStep = SampleMemoryReloadStep::loadInstrumentSample;
            }
            else
            {
                nextStep = checkLoadedSlot() ? SampleMemoryReloadStep::loadInstrumentStruct
                                             : SampleMemoryReloadStep::finishStep;
            }
            break;
        }
        case SampleMemoryReloadStep::loadInstrumentSample:
        {
            bool result = newFileManager.loadSampleData(
              currentInstrument, sampleLoadStep, currentInstrumentFileDataOffset, true);
            if (result)
            {
                nextStep = checkLoadedSlot() ? SampleMemoryReloadStep::loadInstrumentStruct
                                             : SampleMemoryReloadStep::finishStep;
            }
            break;
        }
        case SampleMemoryReloadStep::finishStep:
        {
            sampleMemoryReloadFinish();
            break;
        }
        default: stopOperationWithError(fmReloadSamplesError); break;
    }

    operationStep = nextStep;
}

//=================================================================================================
//=================================================================================================
void SampleMemoryReload::sampleMemoryReloadInit()
{
    currentInstrument = -1;
    sampleLoadStep = 0;

    if (isPartial() && !makeRoomForEdited())
    {
        loadAll();
        return;
    }

    // Loading adds what it loads.
    mtProject.used_memory = 0;
    for (int slot = 0; slot < kSampleInstrumentsCount; slot++)
    {
        if (!((slotsToLoad >> slot) & 1))
        {
            mtProject.used_memory += newFileManager.getSampleMemorySize(slot, slot);
        }
    }
}

void SampleMemoryReload::loadAll()
{
    slotsToLoad = kAllSlots;
    edited = {};
    currentInstrument = -1;
    sampleLoadStep = 0;
    mtProject.used_memory = 0;
}

// The samples lie one after another without gaps.
bool SampleMemoryReload::makeRoomForEdited()
{
    if (edited.slot < 0)
    {
        return true;
    }
    uint32_t others = 0;
    for (int slot = 0; slot < kSampleInstrumentsCount; slot++)
    {
        others += slot == edited.slot ? 0 : newFileManager.getSampleMemorySize(slot, slot);
    }
    if (edited.wasStreamed || edited.sizeAfter == 0 ||
        others + edited.sizeAfter > mtProject.max_memory)
    {
        return false;
    }
    newFileManager.moveSampleMemory(newFileManager.calcFirstSlotToMoveInMemory(edited.slot + 1),
                                    (int32_t)edited.sizeAfter - (int32_t)edited.sizeBefore);
    return true;
}

// false: there is none left
bool SampleMemoryReload::moveToNextSlot()
{
    do
    {
        currentInstrument++;
    } while (currentInstrument < kSampleInstrumentsCount &&
             !((slotsToLoad >> currentInstrument) & 1));
    sampleLoadStep = 0;
    return currentInstrument < kSampleInstrumentsCount;
}

// Goes on to the next slot, or starts again with all of them if this one needs another size than
// the gap that was left for it. false: there is none left
bool SampleMemoryReload::checkLoadedSlot()
{
    if (isPartial())
    {
        if (newFileManager.getSampleMemorySize(currentInstrument, currentInstrument) != sizeBefore)
        {
            loadAll();
        }
        else if (hasUnsavedSettings)
        {
            mtProject.instrument[currentInstrument] = unsavedSettings;
        }
    }
    return moveToNextSlot();
}

// return value: true = success, false = fail
bool SampleMemoryReload::loadInstrStruct(int idx, uint32_t& instrumentFileDataOffsetOut)
{
    if (idx >= kSampleInstrumentsCount)
    {
        return false;
    }

    char instrumentFilePath[WORKSPACE_INSTRUMENTS_FORMAT_MAX_LENGTH];
    volatile int pathSize = sizeof(instrumentFilePath);

    snprintf(instrumentFilePath, pathSize, cWorkspaceInstrumentFileFormatNew, idx + 1);

    strInstrumentFile fileManagerInstrumentBuffer;
    uint32_t instrumentFileSize = fileSystem->getFileSize(instrumentFilePath);

    uint8_t loadStatus = fileTransfer.loadFileToMemory(instrumentFilePath,
                                                       (uint8_t*)&fileManagerInstrumentBuffer,
                                                       sizeof(strInstrumentFile),
                                                       fileWholeOnce);

    if (loadStatus == fileTransferEnd)
    {
        if (newFileManager.loadInstrumentFormFileStruct(&mtProject.instrument[idx],
                                                        &fileManagerInstrumentBuffer,
                                                        instrumentFileSize,
                                                        instrumentFileDataOffsetOut))
        {
            newFileManager.removeWavExtensionFromName(mtProject.instrument[idx].sample.file_name);
            mtProject.instrument[idx].isActive = 1;
            return true;
        }
    }

    newFileManager.completeLoadedInstrumentStruct(idx, false);
    return false;
}

void SampleMemoryReload::sampleMemoryReloadFinish()
{
    newFileManager.setStatus(fmReloadSamplesEnd);
    newFileManager.setCurrentOperation(fmNoOperation);
}

//=================================================================================================
//=================================================================================================
bool SampleMemoryReload::reload()
{
    if (newFileManager.getStatus() != fmIdle)
        return false;
    if (newFileManager.getCurrentOperation() != fmNoOperation)
        return false;

    slotsToLoad = kAllSlots;
    edited = {};
    newFileManager.setStatus(fmReloadingSamples);
    newFileManager.setCurrentOperation(fmReloadSamples);
    operationStep = SampleMemoryReload::initStep;
    return true;
}

bool SampleMemoryReload::reload(uint64_t slots, const SampleMemorySave::Change& edited)
{
    if (!reload())
    {
        return false;
    }
    this->edited = edited;
    slotsToLoad = slots & kAllSlots;
    if (edited.slot >= 0 && edited.slot < kSampleInstrumentsCount)
    {
        slotsToLoad |= 1ull << edited.slot;
    }
    return true;
}

//=================================================================================================
//=================================================================================================

//=================================================================================================
//=================================================================================================
