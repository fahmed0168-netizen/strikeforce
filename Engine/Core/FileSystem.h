#pragma once

#include <string>
#include <vector>

namespace sf {
namespace fsutil {

/// Directory that holds the running executable (empty when unknown).
std::string executableDirectory();

/// Directory that holds the shipped Assets folder, or empty when not found.
std::string assetRoot();

/// Resolves a path relative to the asset root, falling back to the raw path.
std::string assetPath(const std::string& relativePath);

bool fileExists(const std::string& path);
bool readTextFile(const std::string& path, std::string& outContents);
/// Reads a whole file as bytes, for assets such as sounds.
bool readBinaryFile(const std::string& path, std::vector<unsigned char>& outBytes);
bool writeTextFile(const std::string& path, const std::string& contents);
bool ensureDirectory(const std::string& path);
std::string joinPath(const std::string& a, const std::string& b);
std::string directoryOf(const std::string& path);

} // namespace fsutil
} // namespace sf
