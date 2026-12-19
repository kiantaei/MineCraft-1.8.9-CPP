#include "log.h"
#include <atomic>
#include <cstdio>
#include <mutex>
#include <ctime>

namespace mcpp {

static std::atomic<LogLevel> g_level{LogLevel::Info};
static std::mutex g_mutex;

void setLogLevel(LogLevel level) { g_level.store(level, std::memory_order_relaxed); }
LogLevel logLevel() { return g_level.load(std::memory_order_relaxed); }

static const char* levelTag(LogLevel l) {
    switch (l) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO ";
        case LogLevel::Warn:  return "WARN ";
        case LogLevel::Error: return "ERROR";
    }
    return "?";
}

void logf(LogLevel level, const char* fmt, ...) {
    if (level < logLevel()) return;
    char msg[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    char ts[32] = {0};
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::strftime(ts, sizeof(ts), "%H:%M:%S", &tm);

    std::lock_guard<std::mutex> lock(g_mutex);
    std::fprintf(stderr, "[%s] [%s] %s\n", ts, levelTag(level), msg);
    std::fflush(stderr);
}

} // namespace mcpp
