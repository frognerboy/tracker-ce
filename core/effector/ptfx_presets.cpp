#include "ptfx_presets.h"
#include "config.h"
#include "util_string.h"

#include <cstring>

namespace
{
constexpr int kMaxDepth = 6;

// The name that follows `name` in a folder, or the one before it. With an empty name: the first,
// or the last. Goes through the folder once and needs no list of it.
std::string neighbour(FileSystem* fs,
                      const std::string& folder,
                      FileSystem::DirContentType type,
                      const std::string& name,
                      int direction)
{
    std::string best;
    char unusedNames[4];
    char* unusedList[1];
    int count = 1;

    fs->listDirContents(
      folder.c_str(),
      type,
      [&](const char* candidate)
      {
          if (candidate[0] == '.' ||
              (type == FileSystem::kFiles && !hasFileExtension(candidate, "ptp")))
          {
              return false;
          }
          const auto isBefore = [direction](const char* a, const char* b)
          { return direction > 0 ? compareStrings(a, b) : compareStrings(b, a); };

          if ((name.empty() || isBefore(name.c_str(), candidate)) &&
              (best.empty() || isBefore(candidate, best.c_str())))
          {
              best = candidate;
          }
          return false; // nothing goes into the list
      },
      unusedNames,
      sizeof(unusedNames),
      kMaxFileNameLen,
      count,
      unusedList);

    return best;
}

// First or last preset in a folder and everything below it
std::string outermost(FileSystem* fs, const std::string& folder, int direction, int depth)
{
    if (depth > kMaxDepth)
    {
        return {};
    }

    const auto fromFiles = [&]() -> std::string
    {
        const std::string file = neighbour(fs, folder, FileSystem::kFiles, "", direction);
        return file.empty() ? file : folder + "/" + file;
    };

    if (direction < 0)
    {
        const std::string file = fromFiles();
        if (!file.empty())
        {
            return file;
        }
    }

    std::string sub = neighbour(fs, folder, FileSystem::kFolders, "", direction);
    while (!sub.empty())
    {
        const std::string found = outermost(fs, folder + "/" + sub, direction, depth + 1);
        if (!found.empty())
        {
            return found;
        }
        sub = neighbour(fs, folder, FileSystem::kFolders, sub, direction);
    }

    return direction > 0 ? fromFiles() : std::string{};
}
} // namespace

namespace PtfxPresets
{
std::string first(FileSystem* fs, const std::string& root)
{
    return fs == nullptr ? std::string{} : outermost(fs, root, 1, 0);
}

std::string step(FileSystem* fs, const std::string& root, const std::string& preset, int direction)
{
    if (fs == nullptr || preset.compare(0, root.size() + 1, root + "/") != 0)
    {
        return {};
    }

    std::string at = preset;
    bool isFile = true;
    while (at.size() > root.size())
    {
        const size_t slash = at.rfind('/');
        const std::string folder = at.substr(0, slash);
        const std::string name = at.substr(slash + 1);

        if (isFile)
        {
            const std::string file = neighbour(fs, folder, FileSystem::kFiles, name, direction);
            if (!file.empty())
            {
                return folder + "/" + file;
            }
        }

        // Folders come before files, so going back from the files leads to the last folder.
        std::string sub = isFile ? std::string{} : name;
        if (!isFile || direction < 0)
        {
            sub = neighbour(fs, folder, FileSystem::kFolders, sub, direction);
            while (!sub.empty())
            {
                const std::string found = outermost(fs, folder + "/" + sub, direction, 1);
                if (!found.empty())
                {
                    return found;
                }
                sub = neighbour(fs, folder, FileSystem::kFolders, sub, direction);
            }
        }

        if (!isFile && direction > 0)
        {
            const std::string file = neighbour(fs, folder, FileSystem::kFiles, "", direction);
            if (!file.empty())
            {
                return folder + "/" + file;
            }
        }

        at = folder;
        isFile = false;
    }

    return {};
}

std::string displayName(const std::string& preset)
{
    const size_t slash = preset.rfind('/');
    const std::string name = slash == std::string::npos ? preset : preset.substr(slash + 1);
    return hasFileExtension(name.c_str(), "ptp") ? name.substr(0, name.size() - 4) : name;
}

std::string readPath(FileSystem* fs, const std::string& textFile)
{
    char path[kMaxFilePathLen + 1]{};
    if (fs == nullptr || !fs->exists(textFile.c_str()))
    {
        return {};
    }
    auto [isOpen, file] = fs->openFile(textFile.c_str(), FileSystem::FileOpenMode::kRead);
    if (!isOpen)
    {
        return {};
    }
    const int32_t length = fs->readFile(path, kMaxFilePathLen, file);
    fs->closeFile(file);
    if (length <= 0)
    {
        return {};
    }
    path[strcspn(path, "\r\n")] = '\0';
    return path[0] != '\0' && fs->exists(path) ? path : std::string{};
}

bool writePath(FileSystem* fs, const std::string& textFile, const std::string& path)
{
    if (fs == nullptr)
    {
        return false;
    }
    auto [isOpen, file] = fs->openFile(textFile.c_str(), FileSystem::FileOpenMode::kWriteCreateNew);
    if (!isOpen)
    {
        return false;
    }
    const bool ok =
      fs->writeFile(path.c_str(), path.size(), file) == static_cast<int32_t>(path.size());
    fs->closeFile(file);
    return ok;
}
} // namespace PtfxPresets
