#pragma once

#include <cstdarg>
#include <functional>
#include <string>
#include <vector>

namespace sf {

/// Severity of a log record.
enum class LogLevel { Trace = 0, Info, Warn, Error };

/// Process wide logger. Writes to the console (when attached) and to a log file
/// next to the executable, and keeps a small ring buffer so the in-game debug
/// console can display recent lines.
class Log {
public:
    /// Opens the log file. Safe to call once at startup; a failure to open the
    /// file is reported on the console but is not fatal.
    static void init(const std::string& logFilePath);
    static void shutdown();

    static void write(LogLevel level, const char* format, ...);
    static void writeV(LogLevel level, const char* format, va_list args);

    /// Extra sinks receive every formatted line (used by the debug console).
    static void addSink(std::function<void(const std::string&)> sink);
    static const std::vector<std::string>& recentLines();
    static void setEchoToConsole(bool enabled);
    static const char* levelName(LogLevel level);

private:
    static void emit(LogLevel level, const std::string& message);
};

} // namespace sf

#define SF_TRACE(...) ::sf::Log::write(::sf::LogLevel::Trace, __VA_ARGS__)
#define SF_INFO(...)  ::sf::Log::write(::sf::LogLevel::Info, __VA_ARGS__)
#define SF_WARN(...)  ::sf::Log::write(::sf::LogLevel::Warn, __VA_ARGS__)
#define SF_ERROR(...) ::sf::Log::write(::sf::LogLevel::Error, __VA_ARGS__)
