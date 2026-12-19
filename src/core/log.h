// MineCraft-CPP: lightweight thread-safe logging
#pragma once
#include <cstdarg>

namespace mcpp {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

void setLogLevel(LogLevel level);
LogLevel logLevel();

void logf(LogLevel level, const char* fmt, ...);

} // namespace mcpp

#define LOG_DEBUG(...) ::mcpp::logf(::mcpp::LogLevel::Debug, __VA_ARGS__)
#define LOG_INFO(...)  ::mcpp::logf(::mcpp::LogLevel::Info,  __VA_ARGS__)
#define LOG_WARN(...)  ::mcpp::logf(::mcpp::LogLevel::Warn,  __VA_ARGS__)
#define LOG_ERROR(...) ::mcpp::logf(::mcpp::LogLevel::Error, __VA_ARGS__)
