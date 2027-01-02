#pragma once
// An SD card in memory, with faults that can be switched on.
#include "Platform.h"
#include <map>
#include <string>
#include <vector>

class FakeFileSystem : public FileSystem
{
  public:
    std::map<std::string, std::vector<uint8_t>> files;
    std::map<std::string, bool> folders; // path -> hidden
    std::string failWritesTo, failReadsFrom; // part of a path
    int writesBeforeFailure = 0;

    struct Open
    {
        std::string path;
        uint32_t pos = 0;
        bool isOpen = false;
    };

    static bool matches(const std::string& path, const std::string& part)
    {
        return !part.empty() && path.find(part) != std::string::npos;
    }

    bool isSdCardInserted() override { return true; }
    void setMountEventCallback(CardStateChangeCallback) override {}
    bool remount() override { return true; }
    bool exists(const char* p) override { return files.count(p) || folders.count(p); }
    bool rename(const char* from, const char* to) override
    {
        if (!exists(from) || exists(to))
            return false;
        std::string f = from, t = to;
        decltype(files) newFiles;
        for (auto& [p, d] : files)
            newFiles[p == f || p.rfind(f + "/", 0) == 0 ? t + p.substr(f.size()) : p] = d;
        files = newFiles;
        decltype(folders) newFolders;
        for (auto& [p, h] : folders)
            newFolders[p == f || p.rfind(f + "/", 0) == 0 ? t + p.substr(f.size()) : p] = h;
        folders = newFolders;
        return true;
    }
    bool mkdir(uint8_t hidden, const char* p, bool) override
    {
        folders[p] = hidden;
        return true;
    }
    bool setHidden(const char* p, bool hidden) override
    {
        folders[p] = hidden;
        return true;
    }
    bool remove(const char* p) override { return files.erase(p) > 0; }
    bool removeDirWithFiles(const char* p) override
    {
        removeOnlyDirFiles(p);
        std::string prefix = std::string(p) + "/";
        for (auto it = folders.begin(); it != folders.end();)
            it = (it->first == p || it->first.rfind(prefix, 0) == 0) ? folders.erase(it) : ++it;
        return true;
    }
    bool removeOnlyDirFiles(const char* p) override
    {
        std::string prefix = std::string(p) + "/";
        for (auto it = files.begin(); it != files.end();)
            it = it->first.rfind(prefix, 0) == 0 ? files.erase(it) : ++it;
        return true;
    }
    size_t getFileSize(const char* p) override { return files.count(p) ? files[p].size() : 0; }
    size_t getFileSize(FileHandle h) override { return files[((Open*)h)->path].size(); }
    size_t getFileAvailable(FileHandle h) override { return getFileSize(h) - ((Open*)h)->pos; }

    std::tuple<bool, FileHandle> openFile(const char* p, FileOpenMode m, FileHandle* io) override
    {
        Open* o = (io && *io) ? (Open*)*io : new Open;
        if (io)
            *io = o;
        *o = Open{ p, 0, m != kRead || files.count(p) > 0 };
        if (o->isOpen && m == kWriteCreateNew)
            files[p].clear();
        else if (o->isOpen)
            files[p];
        if (m == kWriteAppend)
            o->pos = files[p].size();
        return { o->isOpen, o };
    }
    int32_t readFile(void* buf, size_t n, FileHandle h) override
    {
        Open* o = (Open*)h;
        if (!o->isOpen || matches(o->path, failReadsFrom))
            return -1;
        auto& d = files[o->path];
        n = o->pos < d.size() ? std::min<size_t>(n, d.size() - o->pos) : 0;
        memcpy(buf, d.data() + o->pos, n);
        o->pos += n;
        return n;
    }
    int32_t writeFile(const void* buf, size_t n, FileHandle h) override
    {
        Open* o = (Open*)h;
        if (!o->isOpen)
            return -1;
        if (matches(o->path, failWritesTo) && writesBeforeFailure-- <= 0)
            n /= 2; // a full card: FatFs reports fewer bytes, not an error
        auto& d = files[o->path];
        if (d.size() < o->pos + n)
            d.resize(o->pos + n);
        memcpy(d.data() + o->pos, buf, n);
        o->pos += n;
        return n;
    }
    bool seekFileCur(int off, FileHandle h) override { return seekFile(((Open*)h)->pos + off, h); }
    bool seekFile(uint32_t p, FileHandle h) override
    {
        Open* o = (Open*)h;
        if (p > files[o->path].size())
            files[o->path].resize(p);
        o->pos = p;
        return true;
    }
    void closeFile(FileHandle h, bool) override
    {
        if (h)
            ((Open*)h)->isOpen = false;
    }
    void endFile(FileHandle h) override { files[((Open*)h)->path].resize(((Open*)h)->pos); }
    bool isFileOpen(FileHandle h) override { return h && ((Open*)h)->isOpen; }
    bool enableFastSeek(FileHandle, uint32_t*, uint32_t, uint32_t*, uint32_t*) override { return false; }
    bool readSectorsAsync(uint8_t*, uint32_t, uint32_t) override { return false; }
    bool pollAsyncRead(bool*) override { return true; }
    bool waitAsyncRead() override { return true; }
    bool isAsyncReadBusy() override { return false; }
    int createInstrumentsList(const char* dir, char** list, uint8_t length, uint32_t*) override
    {
        // Slot number, space, name: "Projects/A/instruments/1 kick.pti"
        int found = 0;
        for (auto& [p, d] : files)
        {
            std::string prefix = std::string(dir) + "/";
            if (p.rfind(prefix, 0) != 0)
                continue;
            std::string name = p.substr(prefix.size());
            int slot = atoi(name.c_str());
            if (slot < 1 || slot > length)
                continue;
            name = name.substr(name.find(' ') + 1);
            name = name.substr(0, name.rfind('.'));
            list[slot - 1] = new char[name.size() + 1];
            strcpy(list[slot - 1], name.c_str());
            found++;
        }
        return found;
    }
    int countContainedFiles(const char*) override { return 0; }
    int createFilesList(const char*, uint8_t, char**, uint8_t, uint16_t, enListFileFilter) override { return 0; }
    void listDirContents(const char* dir, DirContentType type, std::function<bool(const char*)> filter, char* names,
                         int size, int, int& n, char** list) override
    {
        const std::string prefix = std::string(dir) + "/";
        std::map<std::string, bool> found; // name -> is a folder
        for (auto& [p, d] : files)
            if (p.rfind(prefix, 0) == 0)
                found[p.substr(prefix.size(), p.find('/', prefix.size()) - prefix.size())] |=
                  p.find('/', prefix.size()) != std::string::npos;
        const int most = n;
        n = 0;
        for (auto it = found.rbegin(); it != found.rend() && n < most; ++it) // a card has no order
        {
            if (it->second != (type == kFolders) || (filter && !filter(it->first.c_str())))
                continue;
            if ((int)it->first.size() + 2 > size)
                break;
            list[n++] = names;
            if (it->second)
                *names++ = '/', size--;
            strcpy(names, it->first.c_str());
            names += it->first.size() + 1;
            size -= it->first.size() + 1;
        }
    }
    std::map<std::string, uint32_t> dates;
    void readFolderDates(const char* dir, std::function<void(const char*, uint32_t)> onFolder) override
    {
        const std::string prefix = std::string(dir) + "/";
        std::map<std::string, bool> found;
        for (auto& [p, d] : files)
            if (p.rfind(prefix, 0) == 0 && p.find('/', prefix.size()) != std::string::npos)
                found[p.substr(prefix.size(), p.find('/', prefix.size()) - prefix.size())] = true;
        for (auto& [name, is] : found)
            onFolder(name.c_str(), dates.count(prefix + name) ? dates[prefix + name] : (38u << 25 | 1 << 21 | 1 << 16));
    }
    bool setDate(const char* p, uint32_t date) override { return dates[p] = date, true; }
    int readNbFiles(const char*) override { return 0; }
    bool nesDir_open(const char*) override { return false; }
    bool nesDir_readItem(char*, uint8_t*, uint8_t*, uint32_t*) override { return false; }
    void nesDir_close() override {}
};
