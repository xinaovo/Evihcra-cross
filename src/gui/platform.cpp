#include "platform.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#if defined(HELLOIMGUI_USE_GLFW3)
#include <GLFW/glfw3.h>
#endif

namespace evihcra::gui {
namespace {
std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

#if !defined(_WIN32)
std::string command_output(const char *command) {
    std::string result;
#if defined(_WIN32)
    (void)command;
#else
    FILE *pipe = popen(command, "r");
    if (!pipe)
        return result;
    std::array<char, 512> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe))
        result += buffer.data();
    pclose(pipe);
#endif
    return result;
}
#endif
} // namespace

fs::path home_directory() {
#if defined(_WIN32)
    if (const char *profile = std::getenv("USERPROFILE"))
        return fs::u8path(profile);
    const char *drive = std::getenv("HOMEDRIVE");
    const char *path = std::getenv("HOMEPATH");
    if (drive && path)
        return fs::u8path(std::string(drive) + path);
#else
    if (const char *home = std::getenv("HOME"))
        return fs::u8path(home);
#endif
    std::error_code ec;
    auto current = fs::current_path(ec);
    return ec ? fs::path(".") : current;
}

bool system_uses_dark_theme() {
#if defined(_WIN32)
    DWORD light = 1, size = sizeof light;
    if (RegGetValueW(
            HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS)
        return light == 0;
    return false;
#elif defined(__APPLE__)
    auto output = command_output("defaults read -g AppleInterfaceStyle 2>/dev/null");
    return lower(output).find("dark") != std::string::npos;
#else
    if (const char *theme = std::getenv("GTK_THEME"))
        if (lower(theme).find("dark") != std::string::npos)
            return true;
    if (const char *color_scheme = std::getenv("COLORSCHEME"))
        if (lower(color_scheme).find("dark") != std::string::npos)
            return true;
    auto scheme =
        lower(command_output("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null"));
    if (scheme.find("dark") != std::string::npos)
        return true;
    auto theme =
        lower(command_output("gsettings get org.gnome.desktop.interface gtk-theme 2>/dev/null"));
    return theme.find("dark") != std::string::npos;
#endif
}

std::string find_ui_font() {
    std::vector<fs::path> candidates;
#if defined(_WIN32)
    std::string windir = "C:\\Windows";
    if (const char *value = std::getenv("WINDIR"))
        windir = value;
    for (const char *name : {"msyh.ttc", "msyhbd.ttc", "Deng.ttf", "simhei.ttf", "simsun.ttc"})
        candidates.push_back(fs::u8path(windir) / "Fonts" / name);
    candidates.push_back(fs::u8path(windir) / "Fonts" / "segoeui.ttf");
#elif defined(__APPLE__)
    for (const char *path :
         {"/System/Library/Fonts/PingFang.ttc", "/System/Library/Fonts/STHeiti Light.ttc",
          "/Library/Fonts/Arial Unicode.ttf"})
        candidates.push_back(fs::u8path(path));
#else
    for (const char *path : {"/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                             "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                             "/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
                             "/usr/share/fonts/adobe-source-han-sans/SourceHanSansCN-Regular.otf",
                             "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
                             "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        candidates.push_back(fs::u8path(path));
    auto home = home_directory();
    for (const char *path :
         {".local/share/fonts/NotoSansCJK-Regular.ttc", ".fonts/NotoSansCJK-Regular.ttc"})
        candidates.push_back(home / path);
#endif
    std::error_code ec;
    for (const auto &candidate : candidates)
        if (fs::is_regular_file(candidate, ec))
            return candidate.u8string();
    return {};
}

void open_folder(const fs::path &path) {
    if (path.empty())
        return;
#if defined(_WIN32)
    auto target = path.wstring();
    ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    auto child = fork();
    if (child == 0) {
#if defined(__APPLE__)
        execlp("open", "open", path.c_str(), static_cast<char *>(nullptr));
#else
        execlp("xdg-open", "xdg-open", path.c_str(), static_cast<char *>(nullptr));
#endif
        _exit(127);
    } else if (child > 0) {
        int status = 0;
        waitpid(child, &status, 0);
    }
#endif
}

std::string compiler_name() {
#if defined(_MSC_VER)
    std::ostringstream s;
    s << "MSVC " << _MSC_VER;
    return s.str();
#elif defined(__clang__)
    return std::string("Clang ") + __clang_version__;
#elif defined(__GNUC__)
    std::ostringstream s;
    s << "GCC " << __GNUC__ << '.' << __GNUC_MINOR__ << '.' << __GNUC_PATCHLEVEL__;
    return s.str();
#else
    return "Unknown";
#endif
}

std::string architecture_name() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return sizeof(void *) == 8 ? "64-bit" : "32-bit";
#endif
}

void install_drop_callback(void *glfw_window, DropCallback callback) {
#if defined(HELLOIMGUI_USE_GLFW3)
    if (!glfw_window || !callback)
        return;
    static DropCallback installed = nullptr;
    installed = callback;
    auto forward = [](GLFWwindow *, int count, const char **paths) {
        if (installed)
            installed(count, paths);
    };
    glfwSetDropCallback(static_cast<GLFWwindow *>(glfw_window), forward);
#else
    (void)glfw_window;
    (void)callback;
#endif
}
} // namespace evihcra::gui
