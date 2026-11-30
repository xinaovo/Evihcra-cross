# 开发与验证

运行版本由 `VERSION` 唯一维护。CMake 生成版本头；Windows 还能从 GUI 资源生成图标。修改版本需要项目授权。

图标原图为 `src/gui/assets/app_settings/icon.png`；替换后运行 `py -3.11 tools/generate_icon.py` 同步多尺寸 ICO、README 图标和哈希表。Pillow 只用于重新生成图标；普通 CMake 构建直接使用已有 ICO，不增加 Python 构建/运行依赖。

## 构建

GUI 基于 [Hello ImGui](https://github.com/pthom/hello_imgui)（GLFW + OpenGL3 + Dear ImGui），GUI 与 CLI 支持 Windows、macOS 和 Linux。需要 CMake 3.20+、Ninja、Git 和支持 C++17 的编译器。首次配置通过 CMake FetchContent 下载固定版本的 Hello ImGui 与 GLFW，需要网络连接；之后的增量构建可离线进行。

如果系统已有 GLFW，可让 Hello ImGui 使用系统库：

```sh
cmake -S . -B build/local -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DHELLOIMGUI_DOWNLOAD_GLFW_IF_NEEDED=OFF
```

### Windows

安装 Visual Studio C++ 工具与 Windows SDK。构建脚本通过 vswhere 定位工具链，在当前进程载入环境，不修改系统 PATH。

```powershell
./tools/build.ps1 -Arch x64
./tools/build.ps1 -Arch x86
./tools/build.ps1 -Arch arm64
```

产物为 `build/windows-<arch>-release/Evihcra.exe` 和 `evihcra-cli.exe`，运行时所需图片位于同目录 `assets/`。ARM64 是交叉构建，脚本不会在 x64 主机执行 ARM64 测试程序。首次更换编译器、控制台编码或损坏的 CMake 缓存时加 `-Fresh`。

使用开发者终端也可运行 `cmake --preset windows-release`、`cmake --build build/windows-x64-release`。x86 / ARM64 preset 需要先载入对应架构环境。

### Linux / macOS

```sh
./tools/build.sh Release

# 或手动使用 preset：
cmake --preset linux-release      # macOS 使用 macos-release
cmake --build build/linux-x64-release --parallel 4
ctest --test-dir build/linux-x64-release --output-on-failure
./build/linux-x64-release/Evihcra
./build/linux-x64-release/evihcra-cli --help
```

macOS 使用 `macos-release` / `macos-debug` preset，默认生成标准 `.app`。Linux 构建需要 X11/OpenGL 开发头文件；GLFW 默认由 Hello ImGui 自动下载，也可用发行版包并关闭自动下载。

构建 Linux AppImage：

```sh
./tools/build_appimage.sh
# 或在已配置的构建目录中：
cmake --build build/linux-x64-release --target appimage
```

产物为 `dist/Evihcra-<version>-<arch>.AppImage`。脚本会生成标准 AppDir（GUI、CLI、桌面文件、图标和 assets），首次运行下载 `appimagetool` 到 `.cache/`。可用 `APPIMAGETOOL=/path/to/appimagetool` 指定已有工具，或 `EVIHCRA_BUILD_DIR` 复用构建目录。

只构建命令行时设置 `-DEVIHCRA_GUI=OFF`，或使用 `cli-release` preset：

```sh
cmake --preset cli-release
cmake --build build/cli-release --parallel 4
```

核心只依赖 C++17 标准库与内置加密源码；安全随机数和原子提交由平台 API 提供。

## 测试

核心检查由 CTest 执行。格式互通脚本用 Python 标准库和独立 7-Zip 解码器，覆盖实际 CLI；脚本只在新建临时目录内生成和解压测试数据。

```sh
ctest --test-dir build/linux-x64-release --output-on-failure
py -3.11 tests/interop.py --exe build/linux-x64-release/evihcra-cli --sevenzip 7z --report evidence/interop.json
py -3.11 tests/streaming_limits.py --exe build/linux-x64-release/evihcra-cli --sevenzip 7z --large --report evidence/streaming/large.json
```

流式测试在 Windows 使用 psutil 采样进程内存，在 Linux 也可直接读取 `/proc`。默认覆盖 300 MiB 实际输入、超过 1 GiB 产物、16 GiB 稀疏文件规划和真实取消；`--large` 追加 4 GiB 以上输入的 ZIP64 独立解压及 65,536 成员，需至少 8 GiB 可用测试空间。Linux 额外通过进程文件大小限制制造真实系统写入失败，确认未提交产物且临时文件清理。测试数据都在本次新建临时目录中，完成后移除。

GUI 是 Hello ImGui/OpenGL 应用，跨平台 UI 自动化需平台输入工具；当前仓库不再维护原先依赖 Win32 控件 ID 的 smoke 脚本。发布前至少人工检查：添加/拖入文件、目录、格式切换、7z 编码、加密、预估、生成、取消、语言/主题/主题色、关于页和输出目录。

## 结构

- `include/evihcra/core.hpp`：共享模型、规划、取消和创建入口；可选任务限制默认 0。
- `src/core/`：64 KiB 数据缓冲、流式 DEFLATE / LZMA2、增量校验、容器/ZIP64、加密与双语文案。
- `src/cli/`：无交互 JSON、密码输入、退出码与取消。
- `src/gui/main.cpp`：Hello ImGui 主界面、后台任务、设置、关于与帮助。
- `src/gui/file_dialog.cpp`：跨平台文件/目录/保存对话框；`src/gui/platform.cpp`：系统主题、字体查找、拖放和打开目录。
- `src/gui/win32_entry.cpp`：Windows GUI 子系统入口，保留命令行文件参数。
- `src/gui/assets/`：关于页投喂图片、应用图标和图标哈希。
- `third_party/`：内置依赖、原始许可与文件校验表。
- `实验文件/`：只提供文章演示的 `notes.txt`、`sample.bin`、`table.csv` 和 `demo-300.zip`；完整包根目录的 `SHA256SUMS.txt` 包含这四个文件的校验值。完整实验工程及验证集不随包。

新增格式先明确数据块约束和精确长度模型，再接规划、写入与独立解压验证。不得只改扩展名，不得靠插入无作用的字段或空块达到目标。

## 公开源码、内部文件与用户包

文件选择以 [`distribution/manifest.json`](distribution/manifest.json) 为唯一机器清单，未列入的文件默认留在本地。`tools/distribution.py` 核对边界、导出源码，并按清单生成本地完整包及 SHA-256；不提交或上传。

| 类别 | 内容 | GitHub 源码 | 用户包 |
|---|---|---|---|
| 可公开实现 | `src/`、`include/`、`cmake/`、CMake 工程、内置依赖及许可 | 是 | 编译进程序；不带源码 |
| 可公开工程工具 | 清单指定的 `tools/`、`tests/`、格式配置 | 是 | 否 |
| 可公开文档资源 | 中英 README、介绍文章、CHANGELOG、CONTRIBUTING、图标与中性截图 | 是 | 按用户包清单附带文档和截图 |
| 用户运行产物 | 对应平台的 GUI / CLI 及 GUI `assets/` | 否，成品另行发行 | 是 |
| 随包实验资源 | `实验文件/` 中文章演示的三个原文件和 `demo-300.zip` | 是，精确列入白名单 | 是，供直接解压比对 |
| 内部记录与原始材料 | 协作规则、进度、授权、内部研究、原资料工作副本、证据、缓存、代理启动脚本 | 否 | 否 |

```powershell
# 核对全部已分类文件；未分类项使命令失败
py -3.11 tools/distribution.py --report evidence/distribution-review.json

# 依据已审清单更新 Git 忽略规则
py -3.11 tools/distribution.py --write-gitignore

# 导出到一个尚不存在的目录，并逐文件核对 SHA-256
py -3.11 tools/distribution.py --source-output .cache/public-source-review --report evidence/source-export.json

# 构建各目标后，生成本地完整包；输出目录必须不存在
py -3.11 tools/distribution.py --package-output dist/0.1.0 --report evidence/package-export.json

# 用 Evihcra 自己把每个完整包编码到约 10 MiB
py -3.11 tools/distribution.py --package-output dist/0.1.0-self --self-encoder build/windows-x64-release/evihcra-cli.exe --self-size-mib 10 --report evidence/self-package-export.json
```

`.gitignore` 由清单生成，采用默认忽略、逐项放行；不能用它代替对已跟踪 Git 历史的审查。正式源码上传前，必须从白名单导出的独立源码树构建，确保不依赖内部目录。内部 `发布清单.md` 记录授权和发行状态，不进入公开源码。完整包使用各自的程序架构，Windows 为 ZIP，Linux 为 tar.xz 并保留可执行权限。生成后逐成员校验路径、大小及 SHA-256，再做独立解包与入口验证；本地打包不等于已上传发行。

`--self-encoder` 用指定的现用 CLI 编码：Windows 直接生成 ZIP；Linux 先生成保留可执行权限的 TAR，再由 Evihcra 编码为 XZ。目标大小通过真实编码开销达到，不添加填充文件或无效数据。报告记录目标/实际大小、编码器哈希和所有包的 SHA-256。
