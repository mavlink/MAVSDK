#include "log.hpp"
#include "mavsdk_time.hpp"
#include "unused.hpp"

#include <memory>
#include <mutex>

#if defined(WINDOWS)
#include <windows.h>
#define WIN_COLOR_RED 4
#define WIN_COLOR_GREEN 10
#define WIN_COLOR_YELLOW 14
#define WIN_COLOR_BLUE 1
#define WIN_COLOR_GRAY 8
#define WIN_COLOR_RESET 7
#else
#define ANSI_COLOR_RED "\x1b[31m"
#define ANSI_COLOR_GREEN "\x1b[32m"
#define ANSI_COLOR_YELLOW "\x1b[33m"
#define ANSI_COLOR_BLUE "\x1b[34m"
#define ANSI_COLOR_GRAY "\x1b[37m"
#define ANSI_COLOR_RESET "\x1b[0m"
#endif

namespace mavsdk {

static std::mutex callback_mutex_{};
static log::Callback callback_{nullptr};

// What emit_log() actually uses. Held as a shared_ptr so the logging path can take a
// reference to the callback under callback_mutex_ and then invoke it with the lock released:
// the callback is user code, and calling it under the lock would deadlock the moment it logs
// anything itself. Copying the std::function on every log line instead would mean an
// allocation per line, whereas copying the shared_ptr is one atomic increment.
static std::shared_ptr<const log::Callback> callback_in_use_{nullptr};

// Dedicated mutex for logging operations - moved from header to avoid inlining issues
static std::mutex log_mutex_{};

MAVSDK_TEST_EXPORT std::mutex& get_log_mutex()
{
    return log_mutex_;
}

// Note that this hands out a reference to the stored callback, so it is only safe as long as
// nobody calls subscribe() concurrently. It is kept because it is public API; the logging
// path deliberately does not use it, see callback_in_use_ and emit_log().
MAVSDK_PUBLIC log::Callback& log::get_callback()
{
    std::lock_guard<std::mutex> lock(callback_mutex_);
    return callback_;
}

void log::subscribe(const log::Callback& callback)
{
    std::lock_guard<std::mutex> lock(callback_mutex_);
    callback_ = callback;
    callback_in_use_ = callback ? std::make_shared<const log::Callback>(callback) : nullptr;
}

MAVSDK_TEST_EXPORT void set_color(Color color)
{
#if defined(WINDOWS)
    HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
    switch (color) {
        case Color::Red:
            SetConsoleTextAttribute(handle, WIN_COLOR_RED);
            break;
        case Color::Green:
            SetConsoleTextAttribute(handle, WIN_COLOR_GREEN);
            break;
        case Color::Yellow:
            SetConsoleTextAttribute(handle, WIN_COLOR_YELLOW);
            break;
        case Color::Blue:
            SetConsoleTextAttribute(handle, WIN_COLOR_BLUE);
            break;
        case Color::Gray:
            SetConsoleTextAttribute(handle, WIN_COLOR_GRAY);
            break;
        case Color::Reset:
            SetConsoleTextAttribute(handle, WIN_COLOR_RESET);
            break;
    }
#elif defined(ANDROID) || defined(IOS)
    UNUSED(color);
#else
    switch (color) {
        case Color::Red:
            std::cerr << ANSI_COLOR_RED;
            break;
        case Color::Green:
            std::cerr << ANSI_COLOR_GREEN;
            break;
        case Color::Yellow:
            std::cerr << ANSI_COLOR_YELLOW;
            break;
        case Color::Blue:
            std::cerr << ANSI_COLOR_BLUE;
            break;
        case Color::Gray:
            std::cerr << ANSI_COLOR_GRAY;
            break;
        case Color::Reset:
            std::cerr << ANSI_COLOR_RESET;
            break;
    }
#endif
}

void emit_log(log::Level level, const std::string& message, const char* filename, int line)
{
    // Fetched once, and invoked with the lock released. Fetching twice -- once to test it
    // and once to call it -- let a subscribe() in between turn the second fetch into an
    // empty std::function, and calling one of those throws, which with -fno-exceptions ends
    // the process.
    std::shared_ptr<const log::Callback> callback;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        callback = callback_in_use_;
    }

    if (callback && (*callback)(level, message, filename, line)) {
        return;
    }

#if defined(ANDROID)
    switch (level) {
        case log::Level::Debug:
            __android_log_print(ANDROID_LOG_DEBUG, "Mavsdk", "%s", message.c_str());
            break;
        case log::Level::Info:
            __android_log_print(ANDROID_LOG_INFO, "Mavsdk", "%s", message.c_str());
            break;
        case log::Level::Warn:
            __android_log_print(ANDROID_LOG_WARN, "Mavsdk", "%s", message.c_str());
            break;
        case log::Level::Err:
            __android_log_print(ANDROID_LOG_ERROR, "Mavsdk", "%s", message.c_str());
            break;
    }
    (void)filename;
    (void)line;
#else
    switch (level) {
        case log::Level::Debug:
            set_color(Color::Green);
            break;
        case log::Level::Info:
            set_color(Color::Blue);
            break;
        case log::Level::Warn:
            set_color(Color::Yellow);
            break;
        case log::Level::Err:
            set_color(Color::Red);
            break;
    }

    const std::tm timeinfo = to_local_tm(std::time(nullptr));
    char time_buffer[10]{}; // We need 8 characters + \0
    strftime(time_buffer, sizeof(time_buffer), "%I:%M:%S", &timeinfo);
    std::cerr << "[" << time_buffer;

    switch (level) {
        case log::Level::Debug:
            std::cerr << "|Debug] ";
            break;
        case log::Level::Info:
            std::cerr << "|Info ] ";
            break;
        case log::Level::Warn:
            std::cerr << "|Warn ] ";
            break;
        case log::Level::Err:
            std::cerr << "|Error] ";
            break;
    }

    set_color(Color::Reset);

    std::cerr << message;
    std::cerr << " (" << filename << ":" << std::dec << line << ")";
    std::cerr << std::endl;
#endif
}

} // namespace mavsdk
