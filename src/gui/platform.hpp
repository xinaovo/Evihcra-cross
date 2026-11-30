#pragma once
#include <filesystem>
#include <string>

namespace evihcra::gui {
namespace fs = std::filesystem;

fs::path home_directory();
bool system_uses_dark_theme();
std::string find_ui_font();
void open_folder(const fs::path &path);
std::string compiler_name();
std::string architecture_name();

using DropCallback = void (*)(int count, const char **paths);
void install_drop_callback(void *glfw_window, DropCallback callback);
} // namespace evihcra::gui
