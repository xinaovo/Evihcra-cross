#pragma once
#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace evihcra::gui {
namespace fs = std::filesystem;

struct DirEntry {
    fs::path path;
    std::string name;
    bool directory = false;
    std::uint64_t size = 0;
};

class FileDialog {
  public:
    enum class Mode { OpenFiles, PickFolder, SaveFile };
    enum class Result { None, Accepted, Cancelled };

    void open(Mode mode, const fs::path &start, const std::string &suggested_name = {});
    bool is_open() const {
        return open_;
    }
    Result draw(const std::string &language);
    const std::vector<fs::path> &selected() const {
        return selected_;
    }
    fs::path save_path() const;

  private:
    void navigate(const fs::path &path);
    void reload();
    void toggle(const fs::path &path, bool additive);
    bool accept();
    void cancel();

    Mode mode_ = Mode::OpenFiles;
    bool open_ = false, popup_opened_ = false, refresh_ = true, show_hidden_ = false;
    fs::path directory_;
    std::string path_edit_;
    std::string file_name_;
    std::string language_ = "zh";
    std::string error_;
    std::set<std::string> selected_keys_;
    std::vector<fs::path> selected_;
    std::vector<DirEntry> entries_;
};
} // namespace evihcra::gui
