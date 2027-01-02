// Saving projects and patterns with the real file manager on a card that fails.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "FileBrowser.h"
#include "VoiceStreamManager.h"
#include "fileManager.h"
#include "fileManagerDefs.h"
#include "fileTransfer.h"
#include "mtSequencer.h"
#include <cstdio>
#include <string>

strMtProject mtProject;
VoiceStreamManager voiceStreamManager;
static int16_t kick[40000];
static char streamPath[255];
char* VoiceStreamManager::getInstrumentStreamPath(int) { return streamPath; }
bool VoiceStreamManager::setupInstrumentStream(int, const char* p, uint32_t, uint32_t, bool)
{
    strcpy(streamPath, p);
    return true;
}

struct FakeCrc : CrcCalculator
{
    uint32_t calculate32bitCrc(const uint8_t*, const uint16_t) override { return 1; }
} crc;

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

static FakeFileSystem* fs;

static void runUntilDone()
{
    for (int i = 0; i < 20000 && newFileManager.getCurrentOperation() != fmNoOperation; i++)
        newFileManager.update();
}

// Project "Song" with patterns 1 and 2 and one sample, saved once without faults.
static void start(const char* title)
{
    printf("%s\n", title);
    fs = new FakeFileSystem;
    newFileManager.init(fs, nullptr, true);
    newFileManager.setCrcCalculator(&crc);
    sequencer.init();
    sequencer.setCrcCalculator(&crc);
    newFileManager.setStatus(fmIdle);
    newFileManager.setCurrentOperation(fmNoOperation);
    newFileManager.createNewProjectInWorkspace();
    newFileManager.clearUndoHistory();

    auto& instrument = mtProject.instrument[0];
    instrument.isActive = 1;
    strcpy(instrument.sample.file_name, "kick");
    instrument.sample.type = mtSampleTypeWaveFile;
    instrument.sample.address = kick;
    instrument.sample.length = 40000;
    for (int i = 0; i < 40000; i++)
        kick[i] = i;
    mtProject.sampleMemory[0].isStreamed = false;
    fs->files["Workspace/patterns/pattern_02.mtp"] = fs->files["Workspace/patterns/pattern_01.mtp"];
}

static void save(const char* path, const char* name)
{
    char p[255], n[64];
    strcpy(p, path);
    strcpy(n, name);
    newFileManager.saveProject(p, n);
    runUntilDone();
}

static bool failed()
{
    uint8_t operation, error;
    return newFileManager.takeFailedOperation(operation, error);
}

int main()
{
    elapsedMillis::init(&fakeTimer);

    start("A save without faults");
    save("Projects", "Song");
    CHECK(newFileManager.getStatus() == fmSaveEnd);
    CHECK(!failed());
    CHECK(fs->files.count("Projects/Song/patterns/pattern_02.mtp") == 1);
    CHECK(mtProject.values.projectNotSavedFlag == 0);
    CHECK(!newFileManager.isProjectChanged());
    std::string kickFile;
    for (auto& [p, d] : fs->files)
        if (p.find("Projects/Song/instruments/") == 0)
            kickFile = p;
    CHECK(fs->files[kickFile].size() == sizeof(strInstrumentFile) + 80000);

    start("Card full while copying a pattern (1, 2, 29)");
    fs->failWritesTo = "Projects/Song/patterns/pattern_02";
    save("Projects", "Song");
    CHECK(newFileManager.getStatus() == fmSaveError);
    CHECK(failed());
    CHECK(mtProject.values.projectNotSavedFlag & 1);
    CHECK(newFileManager.isProjectChanged());
    newFileManager.clearStatus();
    fs->failWritesTo = "";
    save("Projects", "Song");
    CHECK(newFileManager.getStatus() == fmSaveEnd);
    CHECK(fs->files["Projects/Song/patterns/pattern_02.mtp"].size() == sizeof(Sequencer::strPattern));

    start("Card full while writing a sample from memory (3)");
    fs->failWritesTo = "Projects/Song/instruments";
    fs->writesBeforeFailure = 2;
    save("Projects", "Song");
    CHECK(newFileManager.getStatus() == fmSaveError);
    CHECK(fs->files.count(kickFile) == 0);
    newFileManager.clearStatus();
    fs->failWritesTo = "";
    save("Projects", "Song");
    CHECK(newFileManager.getStatus() == fmSaveEnd);
    CHECK(fs->files[kickFile].size() == sizeof(strInstrumentFile) + 80000);

    for (bool readFault : { false, true })
    {
        start(readFault ? "Streamed sample, source cannot be read (3)"
                        : "Streamed sample, card full (3)");
        save("Projects", "Song");
        newFileManager.clearStatus();
        fs->removeOnlyDirFiles("Workspace/instruments");
        strcpy(streamPath, kickFile.c_str());
        mtProject.sampleMemory[0].isStreamed = true;
        mtProject.sampleMemory[0].fileDataOffset = sizeof(strInstrumentFile);
        (readFault ? fs->failReadsFrom : fs->failWritesTo) =
          readFault ? "Projects/Song/instruments" : "Projects/Copy/instruments";
        fs->writesBeforeFailure = 3;
        save("Projects", "Copy");
        CHECK(newFileManager.getStatus() == fmSaveError);
        CHECK(kickFile == streamPath);
        CHECK(fs->files[kickFile].size() == sizeof(strInstrumentFile) + 80000);
        int left = 0;
        for (auto& [p, d] : fs->files)
            left += p.find("Projects/Copy/instruments/") == 0;
        CHECK(left == 0);
    }

    start("Streamed sample whose file is a little short still saves (3)");
    save("Projects", "Song");
    newFileManager.clearStatus();
    fs->removeOnlyDirFiles("Workspace/instruments");
    fs->files[kickFile].resize(fs->files[kickFile].size() - 100);
    strcpy(streamPath, kickFile.c_str());
    mtProject.sampleMemory[0].isStreamed = true;
    mtProject.sampleMemory[0].fileDataOffset = sizeof(strInstrumentFile);
    save("Projects", "Copy");
    CHECK(newFileManager.getStatus() == fmSaveEnd);
    mtProject.sampleMemory[0].isStreamed = false;

    start("Pattern that cannot be saved before switching (6)");
    newFileManager.setActualPatternStructChanged();
    fs->failWritesTo = "Workspace/patterns";
    CHECK(!newFileManager.saveWorkspacePatternNow(1));
    CHECK(newFileManager.isPatternStructChanged(1));
    CHECK(failed());
    fs->failWritesTo = "";
    CHECK(newFileManager.saveWorkspacePatternNow(1));
    CHECK(!newFileManager.isPatternStructChanged(1));

    start("Autosave that keeps failing says so once (29)");
    fs->failWritesTo = "Workspace/patterns";
    int reports = 0;
    for (int i = 0; i < 3; i++)
    {
        newFileManager.setActualPatternStructChanged();
        newFileManager.saveProjectToWorkspace();
        runUntilDone();
        reports += failed();
        newFileManager.clearStatus();
    }
    CHECK(reports == 1);

    start("Undo after another project is loaded (31)");
    sequencer.getActualPattern()->track[0].step[0].note = 42;
    newFileManager.storePatternUndoRevision();
    newFileManager.createNewProjectInWorkspace();
    newFileManager.openProjectFromWorkspace();
    newFileManager.update(); // first step
    sequencer.getActualPattern()->track[0].step[0].note = 7;
    newFileManager.undoPattern();
    CHECK(sequencer.getActualPattern()->track[0].step[0].note == 7);

    start("Session that does not load is kept (30)");
    fs->files["Workspace/project.mt"].resize(3);
    CHECK(newFileManager.moveWorkspaceToRecovered() == 1);
    CHECK(!fs->exists("Workspace"));
    CHECK(fs->files.count("Recovered/Session_01/patterns/pattern_02.mtp") == 1);
    CHECK(fs->folders["Recovered/Session_01"] == false);
    CHECK(fs->folders["Recovered/Session_01/patterns"] == false);
    newFileManager.createNewProjectInWorkspace();
    CHECK(newFileManager.moveWorkspaceToRecovered() == 2);
    CHECK(newFileManager.moveWorkspaceToRecovered() == 0);

    start("A project that nobody has touched has nothing to save");
    const auto isUntouched = [] { return !newFileManager.isProjectChanged() && !(mtProject.values.projectNotSavedFlag & 1); };
    const auto later = [] { for (int i = 0; i < 50; i++) fakeTimer.now += 1000, newFileManager.update(); };
    newFileManager.createNewProjectInWorkspace();
    CHECK(newFileManager.openProjectFromWorkspace());
    runUntilDone();
    newFileManager.clearStatus();
    CHECK(isUntouched());
    later();
    CHECK(isUntouched());
    newFileManager.openProjectFromWorkspace(); // switched off and on
    runUntilDone();
    newFileManager.clearStatus();
    CHECK(isUntouched());
    sequencer.getActualPattern()->track[0].step[0].note = 7;
    newFileManager.setActualPatternStructChanged();
    CHECK(!isUntouched());
    later();
    newFileManager.clearStatus();
    CHECK(!newFileManager.isProjectChanged() && !isUntouched()); // in Workspace, but not in Projects

    save("Projects", "Zebra");
    newFileManager.clearStatus();
    CHECK(isUntouched());
    for (bool hasNames : { true, false }) // the second one is from before patterns had names
    {
        if (!hasNames)
            for (auto it = fs->files.begin(); it != fs->files.end();)
                it = it->first.find("etadata") != std::string::npos ? fs->files.erase(it) : std::next(it);
        char path[] = "Projects", name[] = "Zebra";
        CHECK(newFileManager.openProject(path, name));
        runUntilDone();
        newFileManager.clearStatus();
        if (newFileManager.getCurrentProjectName()[0] == 0 || mtProject.values.projectNotSavedFlag) printf("  flag %d\n", mtProject.values.projectNotSavedFlag);
        CHECK(isUntouched());
        later();
        CHECK(isUntouched());
    }

    start("The newest project is on top");
    for (const char* name : { "Zebra", "apple", "Mango" }) save("Projects", name), newFileManager.clearStatus();
    fs->files["Projects/Old B/project.mt"] = { 1 }, fs->files["Projects/Old A/project.mt"] = { 1 }; // all with the same date
    fs->files["Projects/From the Mac/project.mt"] = { 1 };
    fs->dates["Projects/From the Mac"] = (2027u - 1980) << 25 | 12 << 21 | 31 << 16 | 23 << 11 | 59 << 5 | 29;
    static char names[20000];
    static char* browserList[256];
    static char selection[256];
    FileBrowserData data{};
    data.mode = kProjectBrowser, data.selectionEnabled = true;
    data.maxBrowserListLen = 256, data.fileNamesBufferSize = sizeof(names), data.fileNamesBuffer = names;
    data.browserList = browserList, data.selectionList = selection;
    strcpy(data.currentPath, "Projects");
    FileBrowser browser;
    const auto shown = [&] { browser.refresh(); std::string all; for (int i = 0; i < data.browserListLength; i++) all += data.browserList[i]; return all; };
    browser.start(fs, &data);
    CHECK(shown() == "/../apple/From the Mac/Mango/Old A/Old B/Zebra");
    data.isNewestFirst = true;
    CHECK(shown() == "/../From the Mac/Mango/apple/Zebra/Old B/Old A" && selection[1] && selection[6] && !selection[0]);
    save("Projects", "Zebra"), newFileManager.clearStatus();
    CHECK(shown() == "/../Zebra/From the Mac/Mango/apple/Old B/Old A");
    CHECK(fs->dates["Projects/Zebra"] == ((2028u - 1980) << 25 | 1 << 21 | 1 << 16));
    for (int i = 0; i < 100; i++) save("Projects", i % 2 ? "apple" : "Mango"), newFileManager.clearStatus();
    CHECK(shown() == "/../apple/Mango/Zebra/From the Mac/Old B/Old A");

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
