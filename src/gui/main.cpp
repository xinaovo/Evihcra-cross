#include "evihcra/build_info.hpp"
#include "evihcra/core.hpp"
#include "evihcra/version.hpp"
#include "file_dialog.hpp"
#include "platform.hpp"
#include "hello_imgui/hello_imgui.h"
#include "hello_imgui/hello_imgui_assets.h"
#include "hello_imgui/hello_imgui_font.h"
#include "hello_imgui/imgui_theme.h"
#include "imgui.h"
#include "imgui_stdlib.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace evihcra::gui {
namespace {
using evihcra::Options;
using evihcra::Plan;

constexpr const char *SettingsVersion = "1";
const std::vector<std::string> formats{"zip", "7z",     "gzip",   "zlib",
                                       "xz",  "tar.gz", "tar.xz", "tar.zlib"};
const char *const format_labels[] = {"ZIP", "7z",         "GZIP",     "zlib",
                                     "XZ",  "TAR + GZIP", "TAR + XZ", "TAR + zlib"};
const char *const codec_labels[] = {"DEFLATE", "LZMA2"};

struct Result {
    Plan plan;
    Options options;
    bool written = false;
    std::string error, detail;
};

struct InputRow {
    fs::path path;
    bool directory = false;
    std::uint64_t size = 0;
};

struct App {
    std::string language = "zh";
    int appearance = 0; // 0 system, 1 light, 2 dark
    ImVec4 accent = ImVec4(0.23f, 0.51f, 0.93f, 1.0f);
    bool style_dirty = true;

    std::vector<InputRow> inputs;
    std::set<std::string> selection;
    std::string output;
    int format_index = 0;
    int codec_index = 0;
    int encryption_index = 0;
    bool maximize = false;
    std::string target = "300";
    std::string password;

    std::optional<Result> result;
    fs::path last_output;
    std::string notice;
    double notice_until = 0.0;

    bool busy = false, closing = false;
    std::thread worker;
    std::atomic_bool cancelled{false};
    std::atomic_bool job_done{false};
    std::atomic<std::uint64_t> input_done{0}, input_total{0};
    std::mutex result_mutex;
    std::unique_ptr<Result> pending_result;

    bool open_settings = false, open_about = false, open_help = false;
    FileDialog dialog;
    FileDialog::Mode dialog_mode = FileDialog::Mode::OpenFiles;
};

App app;

std::string tr(const std::string &key) {
    return evihcra::text(key, app.language);
}

std::string path_text(const fs::path &path) {
    return path.u8string();
}

fs::path path_from_text(const std::string &text) {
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
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(size < 10.0 ? 2 : 1) << size << ' ' << units[index];
    return stream.str();
}

std::string percentage(double value) {
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3) << value << '%';
    return stream.str();
}

std::string format_id() {
    return formats.at(static_cast<std::size_t>(
        std::clamp(app.format_index, 0, static_cast<int>(formats.size()) - 1)));
}

std::string extension_for(const std::string &format) {
    return format == "gzip" ? "gz" : format;
}

fs::path settings_path() {
    std::string base =
        HelloImGui::IniFolderLocation(HelloImGui::IniFolderType::AppUserConfigFolder);
    if (base.empty())
        base = home_directory().u8string();
    return fs::u8path(base) / "Evihcra" / "settings.ini";
}

void save_settings() {
    auto path = settings_path();
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path);
    if (!file)
        return;
    file << "version=" << SettingsVersion << '\n';
    file << "theme=" << app.appearance << '\n';
    file << "language=" << app.language << '\n';
    file << "accent=" << std::setprecision(9) << app.accent.x << ',' << app.accent.y << ','
         << app.accent.z << '\n';
}

void load_settings() {
    std::ifstream file(settings_path());
    if (!file)
        return;
    std::string line;
    while (std::getline(file, line)) {
        auto at = line.find('=');
        if (at == std::string::npos)
            continue;
        auto key = line.substr(0, at);
        auto value = line.substr(at + 1);
        if (key == "theme") {
            try {
                app.appearance = std::clamp(std::stoi(value), 0, 2);
            } catch (...) {
            }
        } else if (key == "language") {
            app.language = value == "en" ? "en" : "zh";
        } else if (key == "accent") {
            std::istringstream stream(value);
            std::string part;
            float channels[3]{};
            int count = 0;
            while (count < 3 && std::getline(stream, part, ',') && !part.empty()) {
                try {
                    channels[count] = std::stof(part);
                    channels[count] = std::clamp(channels[count], 0.0f, 1.0f);
                    ++count;
                } catch (...) {
                    break;
                }
            }
            if (count == 3)
                app.accent = ImVec4(channels[0], channels[1], channels[2], 1.0f);
        }
    }
}

void set_notice(const std::string &text, double seconds = 2.5) {
    app.notice = text;
    app.notice_until = ImGui::GetTime() + seconds;
}

void invalidate_result() {
    if (app.busy)
        return;
    app.result.reset();
}

void update_output_extension() {
    if (app.output.empty())
        return;
    auto path = path_from_text(app.output);
    auto name = path.filename().u8string();
    if (name.empty())
        return;
    std::string folded = name;
    std::transform(folded.begin(), folded.end(), folded.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const char *suffix :
         {".tar.zlib", ".tar.gz", ".tar.xz", ".zip", ".7z", ".gzip", ".zlib", ".xz", ".gz"}) {
        auto length = std::char_traits<char>::length(suffix);
        if (folded.size() >= length &&
            folded.compare(folded.size() - length, length, suffix) == 0) {
            name.resize(name.size() - length);
            break;
        }
    }
    name += "." + extension_for(format_id());
    path.replace_filename(fs::u8path(name));
    app.output = path_text(path);
}

void add_input(const fs::path &original) {
    std::error_code ec;
    auto path = fs::absolute(original, ec);
    if (ec)
        path = original;
    path = path.lexically_normal();
    std::error_code status_error;
    auto status = fs::status(path, status_error);
    if (status_error || (!fs::is_directory(status) && !fs::is_regular_file(status)))
        return;
    auto key = path_text(path);
    if (std::any_of(app.inputs.begin(), app.inputs.end(),
                    [&](const InputRow &row) { return path_text(row.path) == key; }))
        return;
    bool directory = fs::is_directory(status);
    std::uint64_t size = 0;
    if (!directory) {
        auto measured = fs::file_size(path, ec);
        if (!ec)
            size = measured;
    }
    app.inputs.push_back({path, directory, size});
    app.selection.insert(key);
    if (app.output.empty()) {
        auto name = path.filename().u8string();
        if (name.empty())
            name = "archive";
        name += "." + extension_for(format_id());
        app.output = path_text(path.parent_path() / fs::u8path(name));
    }
    invalidate_result();
}

void remove_selected() {
    if (app.busy)
        return;
    app.inputs.erase(std::remove_if(app.inputs.begin(), app.inputs.end(),
                                    [](const InputRow &row) {
                                        return app.selection.count(path_text(row.path)) != 0;
                                    }),
                     app.inputs.end());
    app.selection.clear();
    invalidate_result();
}

void clear_inputs() {
    if (app.busy)
        return;
    app.inputs.clear();
    app.selection.clear();
    invalidate_result();
}

Options make_options() {
    Options options;
    for (const auto &row : app.inputs)
        options.inputs.push_back(row.path);
    options.output = path_from_text(app.output);
    options.format = format_id();
    options.codec = options.format == "7z" && app.codec_index == 1 ? "lzma2" : "deflate";
    int encryption = (options.format == "zip" || options.format == "7z") ? app.encryption_index : 0;
    options.encryption = encryption == 1 ? "aes256" : encryption == 2 ? "zipcrypto" : "none";
    if (encryption)
        options.password = app.password;
    options.maximize = app.maximize;
    if (!options.maximize) {
        std::size_t used = 0;
        try {
            options.target = std::stod(app.target, &used);
        } catch (...) {
            throw evihcra::Error("number");
        }
        if (used != app.target.size() || !std::isfinite(options.target))
            throw evihcra::Error("number");
    }
    options.tolerance = -1.0;
    return options;
}

void cancel_job() {
    if (!app.busy)
        return;
    app.cancelled.store(true, std::memory_order_relaxed);
}

void start(bool write) {
    if (app.busy)
        return;
    Options options;
    try {
        options = make_options();
    } catch (const evihcra::Error &error) {
        set_notice(tr(error.key));
        return;
    }
    if (app.worker.joinable())
        app.worker.join();
    app.result.reset();
    app.busy = true;
    app.cancelled.store(false, std::memory_order_relaxed);
    app.job_done.store(false, std::memory_order_relaxed);
    app.input_done.store(0, std::memory_order_relaxed);
    app.input_total.store(0, std::memory_order_relaxed);
    app.notice.clear();
    try {
        app.worker = std::thread([options = std::move(options), write]() mutable {
            auto result = std::make_unique<Result>();
            result->written = write;
            try {
                evihcra::Control control{
                    &app.cancelled, [](std::uint64_t done, std::uint64_t total) {
                        app.input_done.store(done, std::memory_order_relaxed);
                        app.input_total.store(total, std::memory_order_relaxed);
                    }};
                result->plan = write ? evihcra::create_archive(options, control)
                                     : evihcra::plan_archive(options, control);
            } catch (const evihcra::Error &error) {
                result->error = error.key;
                if (error.what() != error.key)
                    result->detail = error.what();
            } catch (const std::exception &error) {
                result->error = "filesystem";
                result->detail = error.what();
            }
            std::fill(options.password.begin(), options.password.end(), '\0');
            options.password.clear();
            result->options = std::move(options);
            {
                std::lock_guard<std::mutex> lock(app.result_mutex);
                app.pending_result = std::move(result);
            }
            app.job_done.store(true, std::memory_order_release);
        });
    } catch (const std::exception &) {
        app.busy = false;
        set_notice(tr("worker_failed"));
    }
}

void poll_job() {
    if (!app.busy || !app.job_done.load(std::memory_order_acquire))
        return;
    if (app.worker.joinable())
        app.worker.join();
    std::unique_ptr<Result> result;
    {
        std::lock_guard<std::mutex> lock(app.result_mutex);
        result = std::move(app.pending_result);
    }
    app.busy = false;
    app.job_done.store(false, std::memory_order_relaxed);
    if (!result)
        return;
    if (result->error.empty() && result->written)
        app.last_output = result->options.output;
    if (result->written || app.closing)
        app.password.clear();
    app.result = std::move(*result);
    if (app.closing) {
        if (auto *params = HelloImGui::GetRunnerParams())
            params->appShallExit = true;
    }
}

std::string status_text() {
    if (!app.notice.empty() && ImGui::GetTime() < app.notice_until)
        return app.notice;
    if (app.busy) {
        if (app.cancelled.load(std::memory_order_relaxed))
            return tr("cancel_pending");
        auto done = app.input_done.load(std::memory_order_relaxed);
        auto total = app.input_total.load(std::memory_order_relaxed);
        if (total)
            return tr("working") + " " + readable_size(done) + " / " + readable_size(total);
        return tr("working");
    }
    if (!app.result)
        return tr("ready_short");
    const auto &result = *app.result;
    if (!result.error.empty()) {
        auto text = tr(result.error);
        if (!result.detail.empty())
            text += " " + result.detail;
        return text;
    }
    const auto &plan = result.plan;
    if (result.written)
        return tr("done") + ": " + path_text(result.options.output);
    std::string text = tr("planned") + ": " + std::to_string(plan.archive_size) + " B";
    if (plan.source_size && !result.options.maximize) {
        std::ostringstream detail;
        detail << "  ·  " << tr("difference") << ": " << std::showpos << std::fixed
               << std::setprecision(3) << plan.error << " pp";
        text += detail.str();
    }
    return text;
}

bool status_is_error() {
    return !app.busy && app.result && !app.result->error.empty();
}

void apply_theme() {
    bool dark = app.appearance == 2 || (app.appearance == 0 && system_uses_dark_theme());
    ImGuiTheme::ApplyTheme(dark ? ImGuiTheme::ImGuiTheme_ImGuiColorsDark
                                : ImGuiTheme::ImGuiTheme_ImGuiColorsLight);
    auto &style = ImGui::GetStyle();
    const float em = ImGui::GetFontSize();
    style.WindowRounding = em * 0.35f;
    style.ChildRounding = em * 0.3f;
    style.FrameRounding = em * 0.22f;
    style.PopupRounding = em * 0.35f;
    style.GrabRounding = em * 0.22f;
    style.ScrollbarRounding = em * 0.5f;
    style.TabRounding = em * 0.22f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(em * 0.85f, em * 0.75f);
    style.FramePadding = ImVec2(em * 0.55f, em * 0.32f);
    style.ItemSpacing = ImVec2(em * 0.55f, em * 0.45f);
    style.ScrollbarSize = em * 0.85f;

    auto blend = [](const ImVec4 &color, float amount, float alpha) {
        return ImVec4(std::clamp(color.x + amount, 0.0f, 1.0f),
                      std::clamp(color.y + amount, 0.0f, 1.0f),
                      std::clamp(color.z + amount, 0.0f, 1.0f), alpha);
    };
    auto &colors = style.Colors;
    colors[ImGuiCol_Button] = blend(app.accent, 0.0f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = blend(app.accent, 0.10f, 1.0f);
    colors[ImGuiCol_ButtonActive] = blend(app.accent, -0.10f, 1.0f);
    colors[ImGuiCol_Header] = blend(app.accent, -0.12f, dark ? 0.75f : 0.55f);
    colors[ImGuiCol_HeaderHovered] = blend(app.accent, 0.02f, dark ? 0.85f : 0.68f);
    colors[ImGuiCol_HeaderActive] = blend(app.accent, -0.06f, 1.0f);
    colors[ImGuiCol_CheckMark] = app.accent;
    colors[ImGuiCol_SliderGrab] = app.accent;
    colors[ImGuiCol_SliderGrabActive] = blend(app.accent, 0.12f, 1.0f);
    colors[ImGuiCol_TextSelectedBg] = ImVec4(app.accent.x, app.accent.y, app.accent.z, 0.38f);
    colors[ImGuiCol_SeparatorActive] = app.accent;
    colors[ImGuiCol_NavCursor] = app.accent;
    app.style_dirty = false;
}

void draw_files_panel() {
    if (ImGui::BeginChild("##files_panel", ImVec2(0.0f, 0.0f), true)) {
        float em = ImGui::GetFontSize();
        if (app.inputs.empty()) {
            ImGui::TextDisabled("%s", tr("files").c_str());
            ImGui::Separator();
            auto available = ImGui::GetContentRegionAvail();
            auto hint = tr("drop_hint");
            std::vector<std::string> lines;
            std::istringstream stream(hint);
            std::string line;
            while (std::getline(stream, line))
                lines.push_back(line);
            float widest = 0.0f, total = 0.0f;
            for (const auto &text : lines) {
                auto size = ImGui::CalcTextSize(text.c_str());
                widest = std::max(widest, size.x);
                total += size.y + ImGui::GetStyle().ItemSpacing.y;
            }
            auto start = ImGui::GetCursorPos();
            ImGui::SetCursorPos(ImVec2(start.x + std::max(0.0f, (available.x - widest) * 0.5f),
                                       start.y + std::max(0.0f, (available.y - total) * 0.5f)));
            for (const auto &text : lines) {
                ImGui::SetCursorPosX(start.x + std::max(0.0f, (available.x - widest) * 0.5f));
                ImGui::TextDisabled("%s", text.c_str());
            }
        } else {
            if (ImGui::BeginTable("##input_table", 3,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                      ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn(tr("file_name").c_str(), ImGuiTableColumnFlags_WidthStretch,
                                        0.44f);
                ImGui::TableSetupColumn(tr("size").c_str(), ImGuiTableColumnFlags_WidthFixed,
                                        em * 6.0f);
                ImGui::TableSetupColumn(tr("location").c_str(), ImGuiTableColumnFlags_WidthStretch,
                                        0.56f);
                ImGui::TableHeadersRow();
                for (std::size_t index = 0; index < app.inputs.size(); ++index) {
                    const auto &row = app.inputs[index];
                    auto key = path_text(row.path);
                    bool selected = app.selection.count(key) != 0;
                    auto name = row.path.filename().u8string();
                    if (name.empty())
                        name = key;
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::PushID(key.c_str());
                    if (ImGui::Selectable(name.c_str(), selected,
                                          ImGuiSelectableFlags_SpanAllColumns |
                                              ImGuiSelectableFlags_AllowDoubleClick)) {
                        if (ImGui::GetIO().KeyCtrl) {
                            if (selected)
                                app.selection.erase(key);
                            else
                                app.selection.insert(key);
                        } else {
                            app.selection.clear();
                            app.selection.insert(key);
                        }
                    }
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", key.c_str());
                    ImGui::PopID();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(row.directory ? tr("folder").c_str()
                                                         : readable_size(row.size).c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(row.path.parent_path().u8string().c_str());
                }
                ImGui::EndTable();
            }
            if (ImGui::IsWindowFocused() && !app.busy) {
                if (ImGui::IsKeyPressed(ImGuiKey_Delete))
                    remove_selected();
                if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A)) {
                    app.selection.clear();
                    for (const auto &row : app.inputs)
                        app.selection.insert(path_text(row.path));
                }
            }
        }
    }
    ImGui::EndChild();
}

bool format_combo() {
    bool changed = false;
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##format", format_labels[std::clamp(app.format_index, 0, 7)])) {
        for (int index = 0; index < 8; ++index) {
            bool selected = index == app.format_index;
            if (ImGui::Selectable(format_labels[index], selected) && !selected) {
                app.format_index = index;
                changed = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool codec_combo() {
    bool changed = false;
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##codec", codec_labels[std::clamp(app.codec_index, 0, 1)])) {
        for (int index = 0; index < 2; ++index) {
            bool selected = index == app.codec_index;
            if (ImGui::Selectable(codec_labels[index], selected) && !selected) {
                app.codec_index = index;
                changed = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool encryption_combo(bool enabled) {
    bool changed = false;
    const bool zip = format_id() == "zip";
    const char *labels[] = {"none", "aes", zip ? "zipcrypto" : nullptr};
    const int count = zip ? 3 : 2;
    app.encryption_index = std::clamp(app.encryption_index, 0, count - 1);
    std::string preview = app.encryption_index == 0   ? tr("none")
                          : app.encryption_index == 1 ? "AES-256"
                                                      : tr("zipcrypto_short");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::BeginDisabled(!enabled);
    if (ImGui::BeginCombo("##encryption", preview.c_str())) {
        for (int index = 0; index < count; ++index) {
            std::string label = index == 0   ? tr("none")
                                : index == 1 ? "AES-256"
                                             : tr("zipcrypto_short");
            bool selected = index == app.encryption_index;
            if (ImGui::Selectable(label.c_str(), selected) && !selected) {
                app.encryption_index = index;
                changed = true;
            }
            if (selected)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    (void)labels;
    return changed;
}

void draw_options_panel() {
    if (!ImGui::BeginChild("##options_panel", ImVec2(0.0f, 0.0f), true)) {
        ImGui::EndChild();
        return;
    }
    const float em = ImGui::GetFontSize();
    const float width = ImGui::GetContentRegionAvail().x;
    bool busy = app.busy;

    ImGui::TextUnformatted(tr("archive_options").c_str());
    ImGui::Separator();
    ImGui::TextDisabled("%s", tr("format_short").c_str());
    ImGui::BeginDisabled(busy);
    if (format_combo()) {
        app.result.reset();
        if (format_id() != "zip" && format_id() != "7z")
            app.encryption_index = 0;
        if (format_id() != "zip" && app.encryption_index == 2)
            app.encryption_index = 0;
        update_output_extension();
    }
    ImGui::EndDisabled();

    if (format_id() == "7z") {
        ImGui::TextDisabled("%s", tr("codec_short").c_str());
        ImGui::BeginDisabled(busy);
        if (codec_combo())
            app.result.reset();
        ImGui::EndDisabled();
    }

    ImGui::TextDisabled("%s", tr("target_short").c_str());
    ImGui::BeginDisabled(busy || app.maximize);
    ImGui::SetNextItemWidth(std::max(em * 4.0f, width * 0.42f));
    if (ImGui::InputText("##target", &app.target, ImGuiInputTextFlags_CharsDecimal))
        app.result.reset();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(busy);
    if (ImGui::Checkbox(tr("maximum_short").c_str(), &app.maximize))
        app.result.reset();
    ImGui::EndDisabled();

    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextDisabled("%s", tr("ratio_brief").c_str());
    ImGui::PopTextWrapPos();

    const bool can_encrypt = format_id() == "zip" || format_id() == "7z";
    ImGui::TextDisabled("%s", tr("encryption_label").c_str());
    ImGui::BeginDisabled(busy);
    if (encryption_combo(can_encrypt))
        app.result.reset();
    ImGui::EndDisabled();

    const bool use_password = can_encrypt && app.encryption_index > 0;
    if (use_password) {
        ImGui::TextDisabled("%s", tr("password_label").c_str());
        ImGui::BeginDisabled(busy);
        if (ImGui::InputText("##password", &app.password, ImGuiInputTextFlags_Password))
            app.result.reset();
        ImGui::EndDisabled();
    }

    ImGui::Spacing();
    if (busy) {
        if (ImGui::Button(tr("cancel").c_str(), ImVec2(-1.0f, 0.0f)))
            cancel_job();
    } else {
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        float half = (width - spacing) * 0.5f;
        ImGui::BeginDisabled(app.inputs.empty());
        if (ImGui::Button(tr("preview_short").c_str(), ImVec2(half, 0.0f)))
            start(false);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, app.accent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                              ImVec4(std::min(1.0f, app.accent.x + 0.10f),
                                     std::min(1.0f, app.accent.y + 0.10f),
                                     std::min(1.0f, app.accent.z + 0.10f), 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
                              ImVec4(std::max(0.0f, app.accent.x - 0.10f),
                                     std::max(0.0f, app.accent.y - 0.10f),
                                     std::max(0.0f, app.accent.z - 0.10f), 1.0f));
        if (ImGui::Button(tr("create").c_str(), ImVec2(width - half - spacing, 0.0f)))
            start(true);
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
    }

    ImGui::Spacing();
    bool written = app.result && app.result->written && app.result->error.empty();
    ImGui::SeparatorText(tr(written ? "result" : "estimate").c_str());

    std::uint64_t known = 0;
    bool has_folder = false;
    for (const auto &row : app.inputs) {
        known += row.size;
        has_folder = has_folder || row.directory;
    }
    std::string original = has_folder ? tr("calculated_on_preview") : readable_size(known);
    std::string archive = "—";
    std::string ratio = "—";
    if (app.result && app.result->error.empty()) {
        original = readable_size(app.result->plan.source_size);
        archive = readable_size(app.result->plan.archive_size);
        ratio = app.result->plan.source_size ? percentage(app.result->plan.ratio)
                                             : tr("not_applicable");
    }
    auto value_row = [&](const char *label_key, const std::string &value) {
        ImGui::TextDisabled("%s", tr(label_key).c_str());
        ImGui::SameLine(std::max(em * 7.0f, width * 0.43f));
        ImGui::TextUnformatted(value.c_str());
    };
    value_row("original_short", original);
    value_row("archive_size", archive);
    value_row("actual_ratio", ratio);

    ImGui::Spacing();
    ImGui::BeginDisabled(app.last_output.empty());
    if (ImGui::Button(tr("open_folder").c_str(), ImVec2(-1.0f, 0.0f)))
        open_folder(app.last_output.parent_path());
    ImGui::EndDisabled();

    ImGui::EndChild();
}

void draw_output_row() {
    const float em = ImGui::GetFontSize();
    auto browse = tr("browse");
    float browse_width =
        ImGui::CalcTextSize(browse.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    auto label = tr("destination");
    float label_width = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().ItemSpacing.x;
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(app.busy);
    ImGui::SetNextItemWidth(std::max(em * 8.0f, ImGui::GetContentRegionAvail().x - browse_width -
                                                    ImGui::GetStyle().ItemSpacing.x));
    if (ImGui::InputText("##output", &app.output))
        app.result.reset();
    ImGui::SameLine();
    if (ImGui::Button(browse.c_str(), ImVec2(browse_width, 0.0f))) {
        auto path = path_from_text(app.output);
        auto start = path.has_parent_path() ? path.parent_path() : home_directory();
        auto name = path.filename().u8string();
        if (name.empty())
            name = "archive." + extension_for(format_id());
        app.dialog_mode = FileDialog::Mode::SaveFile;
        app.dialog.open(FileDialog::Mode::SaveFile, start, name);
    }
    ImGui::EndDisabled();
    (void)label_width;
}

void draw_toolbar() {
    const float em = ImGui::GetFontSize();
    auto button = [&](const std::string &text, float width = 0.0f) {
        return ImGui::Button(text.c_str(), ImVec2(width, 0.0f));
    };
    ImGui::BeginDisabled(app.busy);
    if (button(tr("add_files"))) {
        auto start = app.inputs.empty() ? home_directory() : app.inputs.front().path.parent_path();
        app.dialog_mode = FileDialog::Mode::OpenFiles;
        app.dialog.open(FileDialog::Mode::OpenFiles, start);
    }
    ImGui::SameLine();
    if (button(tr("add_folder"))) {
        auto start = home_directory();
        if (!app.inputs.empty())
            start = app.inputs.front().directory ? app.inputs.front().path
                                                 : app.inputs.front().path.parent_path();
        app.dialog_mode = FileDialog::Mode::PickFolder;
        app.dialog.open(FileDialog::Mode::PickFolder, start);
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(app.selection.empty());
    if (button(tr("remove_short")))
        remove_selected();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(app.inputs.empty());
    if (button(tr("clear")))
        clear_inputs();
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    ImGui::SameLine();
    auto count = tr("item_count");
    auto at = count.find("{count}");
    if (at != std::string::npos)
        count.replace(at, 7, std::to_string(app.inputs.size()));
    ImGui::TextDisabled("%s", count.c_str());

    float spacing = ImGui::GetStyle().ItemSpacing.x;
    float settings_width =
        ImGui::CalcTextSize(tr("settings").c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    float help_width =
        ImGui::CalcTextSize(tr("help_menu").c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    float about_width =
        ImGui::CalcTextSize(tr("about").c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    float right_width = settings_width + help_width + about_width + spacing * 2.0f;
    float target_x = ImGui::GetWindowContentRegionMax().x - right_width;
    float current_x = ImGui::GetCursorPosX();
    ImGui::SameLine(std::max(current_x, target_x));
    ImGui::BeginDisabled(app.busy);
    if (button(tr("settings"), settings_width))
        app.open_settings = true;
    ImGui::SameLine();
    if (button(tr("help_menu"), help_width))
        app.open_help = true;
    ImGui::SameLine();
    if (button(tr("about"), about_width))
        app.open_about = true;
    ImGui::EndDisabled();
    (void)em;
}

void settings_modal() {
    if (app.open_settings) {
        ImGui::OpenPopup("##evihcra_settings");
        app.open_settings = false;
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 26.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("##evihcra_settings", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize |
                                    ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::TextUnformatted(tr("settings").c_str());
    ImGui::Separator();
    ImGui::TextDisabled("%s", tr("theme_label").c_str());
    if (ImGui::RadioButton(tr("system").c_str(), app.appearance == 0)) {
        app.appearance = 0;
        app.style_dirty = true;
        save_settings();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton(tr("light").c_str(), app.appearance == 1)) {
        app.appearance = 1;
        app.style_dirty = true;
        save_settings();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton(tr("dark").c_str(), app.appearance == 2)) {
        app.appearance = 2;
        app.style_dirty = true;
        save_settings();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("language").c_str());
    if (ImGui::RadioButton(u8"简体中文", app.language == "zh")) {
        app.language = "zh";
        save_settings();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("English", app.language == "en")) {
        app.language = "en";
        save_settings();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("accent").c_str());
    if (ImGui::ColorEdit3("##accent_color", &app.accent.x,
                          ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_PickerHueWheel))
        app.style_dirty = true;
    if (ImGui::IsItemDeactivatedAfterEdit())
        save_settings();
    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button(tr("close").c_str()))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

std::string about_copy_text() {
    std::ostringstream stream;
    stream << "Evihcra " << EVIHCRA_VERSION << '\n'
           << evihcra::text("repository_label", app.language) << '\n'
           << evihcra::text("build_date", app.language) << ": " << EVIHCRA_BUILD_DATE << '\n'
           << evihcra::text("architecture", app.language) << ": " << architecture_name() << '\n'
           << evihcra::text("compiler", app.language) << ": " << compiler_name();
    return stream.str();
}

void about_modal() {
    if (app.open_about) {
        ImGui::OpenPopup("##evihcra_about");
        app.open_about = false;
    }
    const float em = ImGui::GetFontSize();
    auto work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(
        ImVec2(std::min(em * 34.0f, work.x * 0.92f), std::min(em * 32.0f, work.y * 0.90f)),
        ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("##evihcra_about", nullptr, ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::TextUnformatted(tr("about_title").c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("v%s", EVIHCRA_VERSION);
    ImGui::Separator();
    float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    float body_height = std::max(em * 10.0f, ImGui::GetContentRegionAvail().y - footer);
    ImGui::BeginChild("##about_body", ImVec2(0.0f, body_height), false);
    ImGui::TextUnformatted(tr("author_line").c_str());
    ImGui::TextUnformatted(tr("repository_label").c_str());
    ImGui::Text("%s: %s", tr("build_date").c_str(), EVIHCRA_BUILD_DATE);
    ImGui::Text("%s: %s", tr("architecture").c_str(), architecture_name().c_str());
    ImGui::Text("%s: %s", tr("compiler").c_str(), compiler_name().c_str());
    ImGui::Spacing();
    if (ImGui::Button(tr("copy_info").c_str())) {
        ImGui::SetClipboardText(about_copy_text().c_str());
        set_notice(tr("copied"));
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("copy_repo").c_str())) {
        ImGui::SetClipboardText(EVIHCRA_REPOSITORY);
        set_notice(tr("copied"));
    }
    if (!app.notice.empty() && ImGui::GetTime() < app.notice_until)
        ImGui::TextDisabled("%s", app.notice.c_str());

    ImGui::SeparatorText(tr("donate_title").c_str());
    if (HelloImGui::AssetExists("contribution.jpg")) {
        HelloImGui::ImageFromAsset("contribution.jpg", ImVec2(em * 16.0f, em * 16.0f));
    } else {
        ImGui::TextWrapped("%s", tr("resource_missing").c_str());
    }
    ImGui::TextWrapped("%s", tr("donate_hint").c_str());
    ImGui::TextDisabled("%s", tr("donate_offline").c_str());
    ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::Button(tr("close").c_str()))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void help_modal() {
    if (app.open_help) {
        ImGui::OpenPopup("##evihcra_help");
        app.open_help = false;
    }
    const float em = ImGui::GetFontSize();
    auto work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(
        ImVec2(std::min(em * 36.0f, work.x * 0.92f), std::min(em * 30.0f, work.y * 0.90f)),
        ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("##evihcra_help", nullptr, ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::TextUnformatted(tr("help_menu").c_str());
    ImGui::Separator();
    float footer = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
    float body_height = std::max(em * 8.0f, ImGui::GetContentRegionAvail().y - footer);
    ImGui::BeginChild("##help_body", ImVec2(0.0f, body_height), false);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(tr("ui_help").c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::Button(tr("close").c_str()))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void handle_file_dialog() {
    auto previous_mode = app.dialog_mode;
    auto result = app.dialog.draw(app.language);
    if (result == FileDialog::Result::Accepted) {
        if (previous_mode == FileDialog::Mode::SaveFile) {
            auto path = app.dialog.save_path();
            if (path.filename().empty())
                set_notice(tr("output_name_required"));
            else {
                app.output = path_text(path);
                app.result.reset();
            }
        } else {
            for (const auto &path : app.dialog.selected())
                add_input(path);
        }
    }
}

void draw_status() {
    ImGui::Separator();
    if (app.busy) {
        auto done = app.input_done.load(std::memory_order_relaxed);
        auto total = app.input_total.load(std::memory_order_relaxed);
        float fraction = total ? static_cast<float>(static_cast<double>(done) / total) : 0.0f;
        if (!total)
            fraction = static_cast<float>(std::fmod(ImGui::GetTime() * 0.6, 1.0));
        ImGui::ProgressBar(fraction,
                           ImVec2(ImGui::GetFontSize() * 10.0f, ImGui::GetFontSize() * 0.55f), "");
        ImGui::SameLine();
    }
    ImVec4 color = status_is_error() ? ImVec4(0.90f, 0.34f, 0.30f, 1.0f)
                                     : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
    ImGui::TextColored(color, "%s", status_text().c_str());
}

void draw_gui() {
    poll_job();
    if (app.style_dirty)
        apply_theme();

    if (!app.dialog.is_open() && app.busy && ImGui::IsKeyPressed(ImGuiKey_Escape))
        cancel_job();
    if (ImGui::IsKeyPressed(ImGuiKey_F1))
        app.open_help = true;

    draw_toolbar();
    ImGui::Separator();

    const float em = ImGui::GetFontSize();
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    float footer =
        ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + spacing * 2.0f + em * 0.5f;
    float body_height = std::max(em * 8.0f, ImGui::GetContentRegionAvail().y - footer);
    float panel_width =
        std::clamp(ImGui::GetContentRegionAvail().x * 0.37f, em * 17.0f, em * 23.0f);
    float files_width = std::max(em * 12.0f, ImGui::GetContentRegionAvail().x - panel_width -
                                                 ImGui::GetStyle().ItemSpacing.x);
    ImGui::BeginChild("##body_files", ImVec2(files_width, body_height), false);
    draw_files_panel();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##body_options", ImVec2(panel_width, body_height), false);
    draw_options_panel();
    ImGui::EndChild();

    draw_output_row();
    draw_status();

    settings_modal();
    about_modal();
    help_modal();
    handle_file_dialog();
}

void drop_callback(int count, const char **paths) {
    if (!paths)
        return;
    if (app.busy) {
        set_notice(tr("working"));
        return;
    }
    for (int index = 0; index < count; ++index)
        if (paths[index])
            add_input(fs::u8path(paths[index]));
}

void load_fonts() {
    auto font = find_ui_font();
    if (!font.empty()) {
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 2;
        config.PixelSnapH = true;
        HelloImGui::FontLoadingParams params;
        params.insideAssets = false;
        params.fontConfig = config;
        HelloImGui::LoadFont(font, 16.0f, params);
    } else {
        HelloImGui::ImGuiDefaultSettings::LoadDefaultFont_WithFontAwesomeIcons();
    }
}
} // namespace

int run_app(const std::vector<std::string> &arguments) {
    load_settings();
    for (const auto &argument : arguments) {
        if (argument.empty() || argument.front() == '-')
            continue;
        add_input(fs::u8path(argument));
    }

    HelloImGui::RunnerParams params;
    params.appWindowParams.windowTitle = evihcra::text("app", app.language) + " " + EVIHCRA_VERSION;
    params.appWindowParams.windowGeometry.size = {900, 560};
    params.appWindowParams.windowGeometry.positionMode =
        HelloImGui::WindowPositionMode::MonitorCenter;
    params.appWindowParams.restorePreviousGeometry = true;
    params.imGuiWindowParams.showMenuBar = false;
    params.imGuiWindowParams.showStatusBar = false;
    params.imGuiWindowParams.rememberTheme = false;
    params.imGuiWindowParams.defaultImGuiWindowType =
        HelloImGui::DefaultImGuiWindowType::ProvideFullScreenWindow;
    params.iniFolderType = HelloImGui::IniFolderType::AppUserConfigFolder;
    params.iniFilename = "Evihcra/evihcra.ini";
    params.iniFilename_useAppWindowTitle = false;
    params.fpsIdling.fpsIdle = 12.0f;
    params.callbacks.LoadAdditionalFonts = load_fonts;
    params.callbacks.ShowGui = draw_gui;
    params.callbacks.PostInit = []() {
        if (auto *runner = HelloImGui::GetRunnerParams()) {
            install_drop_callback(runner->backendPointers.glfwWindow, drop_callback);
            app.style_dirty = true;
        }
    };
    params.callbacks.ConfirmExit = []() {
        if (app.busy) {
            app.closing = true;
            cancel_job();
            return false;
        }
        return true;
    };
    params.callbacks.BeforeExit = []() {
        save_settings();
        if (app.worker.joinable()) {
            app.cancelled.store(true, std::memory_order_relaxed);
            app.worker.join();
        }
    };
    HelloImGui::Run(params);
    if (app.worker.joinable())
        app.worker.join();
    std::fill(app.password.begin(), app.password.end(), '\0');
    app.password.clear();
    return 0;
}
} // namespace evihcra::gui

int main(int argc, char **argv) {
    std::vector<std::string> arguments;
    for (int index = 1; index < argc; ++index)
        if (argv[index])
            arguments.emplace_back(argv[index]);
    return evihcra::gui::run_app(arguments);
}
