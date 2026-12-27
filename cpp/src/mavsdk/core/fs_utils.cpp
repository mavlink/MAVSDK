
#include "fs_utils.hpp"
#include "log.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <string_view>

#if defined(LINUX) || defined(APPLE)
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef WINDOWS
#include <windows.h>
#include <shlobj.h>
#endif

namespace mavsdk {

#ifdef WINDOWS
static std::optional<std::filesystem::path> get_known_windows_path(REFKNOWNFOLDERID folderId)
{
    std::filesystem::path path;
    PWSTR path_tmp;

    /* Attempt to get user's AppData folder
     *
     * Microsoft Docs:
     * https://learn.microsoft.com/en-us/windows/win32/api/shlobj_core/nf-shlobj_core-shgetknownfolderpath
     * https://learn.microsoft.com/en-us/windows/win32/shell/knownfolderid
     */
    auto get_folder_path_ret = SHGetKnownFolderPath(folderId, 0, nullptr, &path_tmp);

    /* Error check */
    if (get_folder_path_ret != S_OK) {
        CoTaskMemFree(path_tmp);
        return std::nullopt;
    }

    /* Convert the Windows path type to a C++ path */
    path = path_tmp;

    CoTaskMemFree(path_tmp);
    return path;
}
#endif

std::optional<std::filesystem::path> get_cache_directory()
{
    // Windows: %LOCALAPPDATA%
    // Android: /data/data/<package>/cache
    // Linux: ~/.cache
    // macOS: ~/Library/Caches
#if defined(WINDOWS)
    auto path = get_known_windows_path(FOLDERID_LocalAppData);
    if (path) {
        return path->append("mavsdk_cache");
    }
#elif defined(ANDROID)
    // Read /proc/self/cmdline
    std::ifstream cmdline("/proc/self/cmdline");
    std::string line;
    // /proc/self/cmdline stores the package name followed by a NUL byte, which we want to exclude
    if (std::getline(cmdline, line, '\0')) {
        return "/data/data/" + line + "/mavsdk_cache";
    }
#elif defined(APPLE) || defined(LINUX)
    const char* homedir;
    if ((homedir = getenv("HOME")) == NULL) {
        // getpwuid() can return NULL if there is no passwd entry for the uid (common in
        // minimal containers), so guard against dereferencing it.
        const struct passwd* pw = getpwuid(getuid());
        homedir = (pw != nullptr) ? pw->pw_dir : nullptr;
    }
    if (!homedir) {
        return std::nullopt;
    }
#if defined(APPLE)
    return std::filesystem::path(homedir) / "Library" / "Caches" / "mavsdk";
#else // Linux
    return std::filesystem::path(homedir) / ".cache" / "mavsdk";
#endif
#else
#error "Unsupported platform"
#endif

    return std::nullopt;
}

std::optional<std::filesystem::path> create_tmp_directory(const std::string& prefix)
{
    // Inspired by https://stackoverflow.com/a/58454949/8548472
#ifdef ANDROID
    // Android points TMPDIR at the app's cache directory, which is the only
    // temporary location an app process may write to.
    const char* env_tmp_dir = std::getenv("TMPDIR");
    if (env_tmp_dir == nullptr || env_tmp_dir[0] == '\0') {
        LogErr("TMPDIR is not set; cannot create a temporary directory.");
        return std::nullopt;
    }
    const auto tmp_dir = std::filesystem::path(env_tmp_dir);
#else
    const auto tmp_dir = std::filesystem::temp_directory_path();
#endif

    std::random_device dev;
    std::mt19937 prng(dev());
    std::uniform_int_distribution<uint32_t> rand(0);

    static constexpr unsigned max_tries = 100;

    for (unsigned i = 0; i < max_tries; ++i) {
        std::stringstream ss;
        ss << prefix << '-' << std::hex << rand(prng);
        auto path = tmp_dir / ss.str();

        // The error_code overload: the throwing one turns an unwritable temp
        // directory into an uncaught filesystem_error, and callers already
        // handle nullopt.
        std::error_code ec;
        if (std::filesystem::create_directory(path, ec)) {
            return path.string();
        }
    }

    LogErr("Could not create a temporary directory, aborting.");
    return std::nullopt;
}

std::string replace_non_ascii_and_whitespace(const std::string& input)
{
    std::string result = input;
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        if (ch > 127 || std::isspace(ch)) {
            return '_';
        }
        return static_cast<char>(ch);
    });
    return result;
}

std::string sanitize_filename(const std::string& input)
{
    std::string result = replace_non_ascii_and_whitespace(input);
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
        const bool is_control = ch < 0x20 || ch == 0x7F;
        if (is_control ||
            std::string_view{"/\\:*?\"<>|"}.find(static_cast<char>(ch)) != std::string_view::npos) {
            return '_';
        }
        return static_cast<char>(ch);
    });

    // Only dots, so it would be the directory itself or its parent.
    if (result.find_first_not_of('.') == std::string::npos) {
        result.assign(std::max<std::size_t>(result.size(), 1), '_');
    }
    return result;
}

std::filesystem::path utf8_path(const std::string& utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string utf8_string(const std::filesystem::path& path)
{
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

} // namespace mavsdk
