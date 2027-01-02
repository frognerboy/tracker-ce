#ifndef PTFX_PRESETS_H_
#define PTFX_PRESETS_H_

#include "Platform.h"
#include <string>

// Finds the presets of an effect in their folders, in the order in which the file browser shows
// them (folders first), and keeps the last used one on the card.
namespace PtfxPresets
{
// The first preset in a folder or the folders below it. Empty if there is none.
std::string first(FileSystem* fs, const std::string& root);

// The preset after (direction 1) or before (direction -1) this one, on into the next folder.
// Empty at either end.
std::string step(FileSystem* fs, const std::string& root, const std::string& preset, int direction);

// "Gate 9.8s Dark" for ".../1 Gate/Gate 9.8s Dark.ptp"
std::string displayName(const std::string& preset);

// A path in a small text file. Reading gives an empty path if it or the file it names is gone.
std::string readPath(FileSystem* fs, const std::string& textFile);
bool writePath(FileSystem* fs, const std::string& textFile, const std::string& path);
} // namespace PtfxPresets

#endif /* PTFX_PRESETS_H_ */
