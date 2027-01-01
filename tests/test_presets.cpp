// Going through the presets of a Sample Editor effect with the wheel.
#include "FakeFileSystem.h"
#include "FakeTimer.h"
#include "ptfx_presets.h"
#include <cstdio>
#include <iostream>

static int failures = 0;
#define CHECK(x) \
    do { bool ok = (x); printf("  %s  %s\n", ok ? "ok  " : "FAIL", #x); failures += !ok; } while (0)

static std::vector<std::string> walk(FileSystem& fs, const std::string& root, std::string at, int direction)
{
    std::vector<std::string> all;
    while (!at.empty() && all.size() < 1000)
    {
        all.push_back(at);
        at = PtfxPresets::step(&fs, root, at, direction);
    }
    return all;
}

int main(int argc, char**)
{
    const std::string root = "/System/Effects/Presets/Verb";
    FakeFileSystem fs;

    printf("No presets\n");
    CHECK(PtfxPresets::first(&fs, root).empty());
    CHECK(PtfxPresets::step(&fs, root, root + "/gone.ptp", 1).empty());

    printf("Folders first, then files, by number and not by letter\n");
    if (argc > 1)
        ; // paths of a real card, one per line
    else
        for (auto p : { "/b.ptp", "/a.ptp", "/last_preset.txt", "/.hidden.ptp", "/10 Ten/x.ptp", "/2 Two/y.ptp",
                        "/2 Two/Sub/z.ptp", "/3 Empty/readme.txt", "/1 One/Gate 10s.ptp", "/1 One/Gate 9.8s.ptp" })
            fs.files[root + p] = {};
    for (std::string line; argc > 1 && std::getline(std::cin, line);)
        fs.files[root + "/" + line] = {};

    const auto forward = walk(fs, root, PtfxPresets::first(&fs, root), 1);
    auto back = walk(fs, root, forward.back(), -1);
    std::reverse(back.begin(), back.end());
    CHECK(forward == back);
    if (argc > 1)
    {
        CHECK(forward.size() == fs.files.size());
        for (size_t i = 0; i < forward.size(); i += i < 12 ? 1 : 24)
            printf("    %s\n", forward[i].c_str() + root.size());
        return failures != 0;
    }
    std::vector<std::string> expected;
    for (auto p : { "/1 One/Gate 9.8s.ptp", "/1 One/Gate 10s.ptp", "/2 Two/Sub/z.ptp", "/2 Two/y.ptp", "/10 Ten/x.ptp",
                    "/a.ptp", "/b.ptp" })
        expected.push_back(root + p);
    CHECK(forward == expected);

    printf("A preset that was deleted, or from another folder\n");
    CHECK(PtfxPresets::step(&fs, root, root + "/1 One/Gate 9.9s.ptp", 1) == root + "/1 One/Gate 10s.ptp");
    CHECK(PtfxPresets::step(&fs, root, "/Samples/x.ptp", 1).empty());
    CHECK(PtfxPresets::displayName(root + "/1 One/Gate 9.8s.ptp") == "Gate 9.8s");

    printf("Remembering a preset\n");
    const std::string memory = root + "/last_preset.txt";
    CHECK(PtfxPresets::writePath(&fs, memory, expected[2]));
    CHECK(PtfxPresets::readPath(&fs, memory) == expected[2]);
    PtfxPresets::writePath(&fs, memory, expected[0]);
    CHECK(PtfxPresets::readPath(&fs, memory) == expected[0]);
    fs.files.erase(expected[0]);
    CHECK(PtfxPresets::readPath(&fs, memory).empty());

    printf(failures ? "\n%d FAILED\n" : "\nAll passed\n", failures);
    return failures != 0;
}
