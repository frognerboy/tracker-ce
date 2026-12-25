#include "fileManagerDefs.h"
#include "mtStructs.h"

#include "mtSequencer.h"

#include "fileManager.h"

#include <cstring>

bool cFileManager::createNewProjectInWorkspace()
{
    addCurrentProjectToRecentList();

    clearWorkspace();
    createWorkspaceDirs();

    report(" crating new project ");

    strcpy(currentProjectName, cNewProjectName);
    currentProjectPatch[0] = 0;

    getDefaultProject(&mtProject);
    mtProject.values.projectNotSavedFlag = 2; // nie zapiany do folderu Projects
    mtProject.values.actualPattern = 1;

    // saveActualPattern(cWorkspacePatternsPath, mtProject.values.actualPattern);
    sequencer.clearAllPatternSlots(); // czyszczenie sekwencji przed pierwszym zapisem
    changesFlags.pattern[mtProject.values.actualPattern] = 1;
    savePatternToWorkspace();
    sequencer.saveToFileDone(); // xxx ?

    changesFlags.project = 1;
    saveProjectFileToWorkspace();
    currentOperationStep = 0;

    return true;
}

bool cFileManager::createWorkspaceDirs()
{
    if (!fileSystem->exists(cWorkspacePath))
    {
        fileSystem->mkdir(1, cWorkspacePath);
    }

    if (!fileSystem->exists(cWorkspaceInstrumentsPath))
    {
        fileSystem->mkdir(1, cWorkspaceInstrumentsPath);
    }

    if (!fileSystem->exists(cWorkspacePatternsPath))
    {
        fileSystem->mkdir(1, cWorkspacePatternsPath);
    }

    if (!fileSystem->exists(cWorkspaceSamplesPath))
    {
        fileSystem->mkdir(1, cWorkspaceSamplesPath);
    }

    return true;
}

bool cFileManager::isWorkspaceWorthKeeping()
{
    if (fileSystem->exists(cProjectFileNameInWorkspace))
    {
        return true;
    }
    // Power lost while the project file is replaced leaves the patterns without it.
    for (int patternIdx = PATTERN_INDEX_MIN; patternIdx <= PATTERN_INDEX_MAX; patternIdx++)
    {
        char path[PATCH_SIZE];
        snprintf(path, sizeof(path), cWorkspacePatternFileFormat, patternIdx);
        if (fileSystem->exists(path))
        {
            return true;
        }
    }
    return false;
}

int cFileManager::moveWorkspaceToRecovered()
{
    if (!fileSystem->exists(cWorkspacePath) || !isWorkspaceWorthKeeping())
    {
        return 0;
    }
    if (!fileSystem->exists(cRecoveredSessionsPath))
    {
        fileSystem->mkdir(0, cRecoveredSessionsPath);
    }

    for (int session = 1; session <= kMaxRecoveredSessions; session++)
    {
        char path[PATCH_SIZE];
        snprintf(path, sizeof(path), cRecoveredSessionPathFormat, session);
        if (fileSystem->exists(path))
        {
            continue;
        }
        if (!fileSystem->rename(cWorkspacePath, path))
        {
            return 0;
        }

        // Workspace and its folders are hidden, which would hide this from its owner.
        fileSystem->setHidden(path, false);
        for (const char* folder : { "patterns", "instruments", "samples" })
        {
            char folderPath[PATCH_SIZE];
            snprintf(folderPath, sizeof(folderPath), "%s/%s", path, folder);
            if (fileSystem->exists(folderPath))
            {
                fileSystem->setHidden(folderPath, false);
            }
        }
        return session;
    }
    return 0;
}

void cFileManager::clearWorkspace()
{
    fileSystem->removeDirWithFiles(cWorkspacePath);
}
