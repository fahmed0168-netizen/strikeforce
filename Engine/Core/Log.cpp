#include "Core/Log.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <fstream>
#include <mutex>

namespace sf {
namespace {
std::mutex g_mutex;
std::ofstream g_file;
bool g_echo = true;
std::vector<std::string> g_recent;
std::vector<std::function<void(const std::string&)>> g_sinks;
constexpr size_t kMaxRecentLines = 256;

std::string timestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t t = system_clock::to_time_t(now);
    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &t);
#else
    localtime_r(&t, &tmBuf);
#endif
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", tmBuf.tm_hour, tmBuf.tm_min,
                  tmBuf.tm_sec, static_cast<int>(ms.count()));
    return buffer;
}
} // namespace

void Log::init(const std::string& logFilePath) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_file.open(logFilePath, std::ios::out | std::ios::trunc);
    if (!g_file.is_open()) {
        std::fprintf(stderr, "[strikeforce] could not open log file: %s\n", logFilePath.c_str());
    }
}

void Log::shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) {
        g_file.flush();
        g_file.close();
    }
}

void Log::setEchoToConsole(bool enabled) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_echo = enabled;
}

void Log::addSink(std::function<void(const std::string&)> sink) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sinks.push_back(std::move(sink));
}

const std::vector<std::string>& Log::recentLines() { return g_recent; }

const char* Log::levelName(LogLevel level) {
    switch (level) {
    case LogLevel::Trace: return "TRACE";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warn: return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

void Log::write(LogLevel level, const char* format, ...) {
    va_list args;
    va_start(args, format);
    writeV(level, format, args);
    va_end(args);
}

void Log::writeV(LogLevel level, const char* format, va_list args) {
    char buffer[2048];
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    emit(level, buffer);
}

void Log::emit(LogLevel level, const std::string& message) {
    const std::string line = "[" + timestamp() + "][" + levelName(level) + "] " + message;

    std::vector<std::function<void(const std::string&)>> sinks;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_echo) {
            std::fprintf(level == LogLevel::Error ? stderr : stdout, "%s\n", line.c_str());
            std::fflush(level == LogLevel::Error ? stderr : stdout);
        }
        if (g_file.is_open()) {
            g_file << line << '\n';
            g_file.flush();
        }
        g_recent.push_back(line);
        if (g_recent.size() > kMaxRecentLines) {
            g_recent.erase(g_recent.begin());
        }
        sinks = g_sinks;
    }
    for (auto& sink : sinks) {
        sink(line);
    }
}

} // namespace sf
