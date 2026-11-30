#include "file_dialog.hpp"
#include "evihcra/core.hpp"
#include "platform.hpp"
#include "imgui.h"
#include "imgui_stdlib.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <system_error>

namespace evihcra::gui {
namespace {
constexpr const char *PopupId = "##evihcra_file_dialog";

std::string label(const char *key, const std::string &language) {
    return evihcra::text(key, language);
}

std::string key_of(const fs::path &path) {
    return path.u8string();
}

bool begins_with_dot(const fs::path &path) {
    auto name = path.filename().u8string();
    return !name.empty() && name.front() == '.';
}

fs::path expand_home(std::string text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\r' || text.back() == '\n'))
        text.pop_back();
    if (text == "~" || text.rfind("~/", 0) == 0 || text.rfind("~\\", 0) == 0)
        return home_directory() / fs::u8path(text.substr(text.size() > 1 ? 2 : 1));
    return fs::u8path(text);
}

std::string readable_size(std::uint64_t bytes) {
    if (bytes < 1024)
        return std::to_string(bytes) + " B";
    static const char *units[] = {"KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    double size = static_cast<double>(bytes) / 1024.0;
    unsigned index = 0;
    while (size >= 1024.0 && index < 5) {
        size /= 1024.0;
        ++index;
    }
    char buffer[32]{};
    std::snprintf(buffer, sizeof buffer, "%.2f %s", size, units[index]);
    return buffer;
}
} // namespace

void FileDialog::open(Mode mode, const fs::path &start, const std::string &suggested_name) {
    mode_ = mode;
    open_ = true;
    popup_opened_ = false;
    refresh_ = true;
    error_.clear();
    selected_keys_.clear();
    selected_.clear();
    file_name_ = suggested_name;
    std::error_code ec;
    fs::path target = fs::absolute(start, ec);
    if (ec || !fs::is_directory(target, ec))
        target = home_directory();
    if (!fs::is_directory(target, ec))
        target = fs::current_path(ec);
    directory_ = target;
    path_edit_ = directory_.u8string();
}

void FileDialog::navigate(const fs::path &path) {
    std::error_code ec;
    fs::path target = fs::absolute(path, ec);
    if (ec)
        target = path;
    target = fs::weakly_canonical(target, ec);
    if (ec)
        target = fs::absolute(path, ec);
    if (!fs::is_directory(target, ec)) {
        error_ = label("cannot_read_folder", language_);
        return;
    }
    directory_ = target;
    path_edit_ = directory_.u8string();
    refresh_ = true;
    error_.clear();
}

void FileDialog::reload() {
    refresh_ = false;
    entries_.clear();
    error_.clear();
    std::error_code ec;
    fs::directory_iterator iterator(directory_, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        error_ = label("cannot_read_folder", language_);
        return;
    }
    for (const auto &entry : iterator) {
        std::error_code entry_error;
        if (!show_hidden_ && begins_with_dot(entry.path()))
            continue;
        DirEntry row;
        row.path = entry.path();
        row.name = entry.path().filename().u8string();
        row.directory = entry.is_directory(entry_error);
        if (!row.directory)
            row.size = entry.file_size(entry_error);
        if (entry_error)
            row.size = 0;
        entries_.push_back(std::move(row));
    }
    std::sort(entries_.begin(), entries_.end(), [](const DirEntry &a, const DirEntry &b) {
        if (a.directory != b.directory)
            return a.directory;
        std::string left = a.name, right = b.name;
        std::transform(left.begin(), left.end(), left.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(right.begin(), right.end(), right.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return left < right;
    });
}

void FileDialog::toggle(const fs::path &path, bool additive) {
    if (mode_ == Mode::PickFolder) {
        if (!fs::is_directory(path))
            return;
        selected_keys_.clear();
        selected_.clear();
        selected_keys_.insert(key_of(path));
        selected_.push_back(path);
        return;
    }
    auto key = key_of(path);
    if (additive) {
        auto at = selected_keys_.find(key);
        if (at == selected_keys_.end()) {
            selected_keys_.insert(key);
            selected_.push_back(path);
        } else {
            selected_keys_.erase(at);
            selected_.erase(std::remove(selected_.begin(), selected_.end(), path), selected_.end());
        }
        return;
    }
    selected_keys_.clear();
    selected_.clear();
    selected_keys_.insert(key);
    selected_.push_back(path);
}

bool FileDialog::accept() {
    if (mode_ == Mode::SaveFile) {
        if (file_name_.empty())
            return false;
        open_ = false;
        ImGui::CloseCurrentPopup();
        return true;
    }
    if (selected_.empty())
        return false;
    open_ = false;
    ImGui::CloseCurrentPopup();
    return true;
}

void FileDialog::cancel() {
    open_ = false;
    ImGui::CloseCurrentPopup();
}

fs::path FileDialog::save_path() const {
    return directory_ / fs::u8path(file_name_);
}

FileDialog::Result FileDialog::draw(const std::string &language) {
    if (!open_)
        return Result::None;
    language_ = language;

    if (!popup_opened_) {
        ImGui::OpenPopup(PopupId);
        popup_opened_ = true;
    }
    auto work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(std::min(ImGui::GetFontSize() * 52.0f, work.x * 0.95f),
                                    std::min(ImGui::GetFontSize() * 34.0f, work.y * 0.92f)),
                             ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(PopupId, nullptr, ImGuiWindowFlags_NoSavedSettings))
        return Result::None;

    const bool save = mode_ == Mode::SaveFile;
    const char *title_key = mode_ == Mode::OpenFiles    ? "add_files"
                            : mode_ == Mode::PickFolder ? "add_folder"
                                                        : "destination";
    ImGui::TextUnformatted(label(title_key, language_).c_str());
    ImGui::Separator();

    const float em = ImGui::GetFontSize();
    if (ImGui::Button(label("home", language_).c_str()))
        navigate(home_directory());
    ImGui::SameLine();
    std::error_code ec;
    auto parent = directory_.parent_path();
    bool can_go_up = parent != directory_ && fs::is_directory(parent, ec);
    ImGui::BeginDisabled(!can_go_up);
    if (ImGui::Button(label("up", language_).c_str()))
        navigate(parent);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##path", &path_edit_, ImGuiInputTextFlags_EnterReturnsTrue)) {
        auto target = expand_home(path_edit_);
        if (fs::is_directory(target, ec))
            navigate(target);
        else
            error_ = label("cannot_read_folder", language_);
    }
    ImGui::Checkbox(label("show_hidden", language_).c_str(), &show_hidden_);

    if (refresh_)
        reload();

    const float footer_height = ImGui::GetFrameHeightWithSpacing() * (save ? 2.4f : 1.4f);
    float list_height = ImGui::GetContentRegionAvail().y - footer_height;
    list_height = std::max(list_height, em * 8.0f);
    ImGui::BeginChild("##entries", ImVec2(0.0f, list_height), true);
    if (ImGui::BeginTable("##entry_table", 2,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                              ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(label("file_name", language_).c_str(),
                                ImGuiTableColumnFlags_WidthStretch, 0.72f);
        ImGui::TableSetupColumn(label("size", language_).c_str(), ImGuiTableColumnFlags_WidthFixed,
                                em * 5.5f);
        ImGui::TableHeadersRow();
        for (const auto &entry : entries_) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            auto key = key_of(entry.path);
            bool selected = selected_keys_.count(key) != 0;
            std::string shown = entry.name + (entry.directory ? "/" : "");
            ImGui::PushID(key.c_str());
            if (ImGui::Selectable(shown.c_str(), selected,
                                  ImGuiSelectableFlags_SpanAllColumns |
                                      ImGuiSelectableFlags_AllowDoubleClick)) {
                bool additive = ImGui::GetIO().KeyCtrl;
                if (entry.directory) {
                    if (mode_ == Mode::PickFolder)
                        toggle(entry.path, false);
                    else if (ImGui::IsMouseDoubleClicked(0) ||
                             (mode_ == Mode::SaveFile && !additive))
                        navigate(entry.path);
                    else if (!additive)
                        toggle(entry.path, false);
                } else {
                    if (mode_ == Mode::SaveFile) {
                        file_name_ = entry.name;
                        if (ImGui::IsMouseDoubleClicked(0))
                            accept();
                    } else {
                        toggle(entry.path, additive);
                        if (mode_ == Mode::OpenFiles && ImGui::IsMouseDoubleClicked(0))
                            accept();
                    }
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", entry.path.u8string().c_str());
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            if (entry.directory)
                ImGui::TextUnformatted("<dir>");
            else
                ImGui::TextUnformatted(readable_size(entry.size).c_str());
        }
        ImGui::EndTable();
    }
    if (entries_.empty() && error_.empty())
        ImGui::TextDisabled("%s", label("empty_folder", language_).c_str());
    if (!error_.empty())
        ImGui::TextColored(ImVec4(0.85f, 0.32f, 0.28f, 1.0f), "%s", error_.c_str());
    ImGui::EndChild();

    if (save) {
        ImGui::TextUnformatted(label("file_name_only", language_).c_str());
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputText("##file_name", &file_name_);
    }

    bool can_accept =
        save ? !file_name_.empty() : (mode_ == Mode::PickFolder ? true : !selected_.empty());
    const char *accept_key = save ? "save" : mode_ == Mode::PickFolder ? "choose" : "open";
    float button_width = em * 6.5f;
    float buttons_width = button_width * 2.0f + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(
        std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - buttons_width));
    if (ImGui::Button(label("cancel", language_).c_str(), ImVec2(button_width, 0.0f))) {
        cancel();
        ImGui::EndPopup();
        return Result::Cancelled;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_accept);
    if (ImGui::Button(label(accept_key, language_).c_str(), ImVec2(button_width, 0.0f))) {
        if (mode_ == Mode::PickFolder && selected_.empty())
            selected_.push_back(directory_);
        if (accept()) {
            ImGui::EndDisabled();
            ImGui::EndPopup();
            return Result::Accepted;
        }
    }
    ImGui::EndDisabled();

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        cancel();
        ImGui::EndPopup();
        return Result::Cancelled;
    }

    ImGui::EndPopup();
    return Result::None;
}
} // namespace evihcra::gui
