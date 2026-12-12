#include "Core/FileSystem.h"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <limits.h>
#endif

namespace sf {
namespace fsutil {

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    const char last = a.back();
    if (last == '/' || last == '\\') return a + b;
    return a + "/" + b;
}

std::string directoryOf(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    if (slash == std::string::npos) return std::string();
    return path.substr(0, slash);
}

std::string executableDirectory() {
#if defined(_WIN32)
    char buffer[MAX_PATH] = {0};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0) return std::string();
    return directoryOf(std::string(buffer, length));
#else
    char buffer[PATH_MAX] = {0};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length <= 0) return std::string();
    return directoryOf(std::string(buffer, static_cast<size_t>(length)));
#endif
}

bool fileExists(const std::string& path) {
    struct stat info;
    if (stat(path.c_str(), &info) != 0) return false;
    return (info.st_mode & S_IFREG) != 0;
}

std::string assetRoot() {
    const std::string exeDir = executableDirectory();
    const std::string candidates[] = {
        joinPath(exeDir, "Assets"),
        joinPath(exeDir, "assets"),
        "Assets",
        "../Assets",
        "../../Assets",
    };
    for (const std::string& candidate : candidates) {
        if (!candidate.empty() && (fileExists(joinPath(candidate, "Data/weapons.wpn")) ||
                                   fileExists(joinPath(candidate, "Shaders/lit.vert")))) {
            return candidate;
        }
    }
    return std::string();
}

std::string assetPath(const std::string& relativePath) {
    const std::string root = assetRoot();
    if (root.empty()) return relativePath;
    return joinPath(root, relativePath);
}

bool readTextFile(const std::string& path, std::string& outContents) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file.is_open()) return false;
    std::ostringstream stream;
    stream << file.rdbuf();
    outContents = stream.str();
    return true;
}

bool readBinaryFile(const std::string& path, std::vector<unsigned char>& outBytes) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file.is_open()) return false;
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) return false;
    file.seekg(0, std::ios::beg);
    outBytes.resize(static_cast<std::size_t>(size));
    file.read(reinterpret_cast<char*>(outBytes.data()), size);
    return file.good();
}

bool writeTextFile(const std::string& path, const std::string& contents) {
    std::ofstream file(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return false;
    file << contents;
    return file.good();
}

bool ensureDirectory(const std::string& path) {
    if (path.empty()) return false;
#if defined(_WIN32)
    return _mkdir(path.c_str()) == 0 || errno == EEXIST;
#else
    return mkdir(path.c_str(), 0755) == 0 || errno == EEXIST;
#endif
}

} // namespace fsutil
} // namespace sf
