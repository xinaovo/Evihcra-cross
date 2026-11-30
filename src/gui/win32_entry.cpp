#include "app.hpp"
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <string>
#include <vector>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> arguments;
    if (argv) {
        for (int index = 1; index < argc; ++index)
            arguments.push_back(std::filesystem::path(argv[index]).u8string());
        LocalFree(argv);
    }
    return evihcra::gui::run_app(arguments);
}
