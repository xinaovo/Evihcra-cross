# 更新记录

## Unreleased

- 用跨平台 Hello ImGui（GLFW + OpenGL3 + Dear ImGui）替换 Win32 + GDI+ 界面，Windows、macOS 与 Linux 共用同一套 GUI 源码。
- 新增跨平台文件/目录/保存对话框、GLFW 拖放、系统主题检测、CJK 字体查找和打开输出目录。
- 设置改为用户配置目录中的 `Evihcra/settings.ini`，不再依赖 Windows 注册表；Hello ImGui 同时保存窗口几何。
- 新增 `tools/build.sh` 与 Linux/macOS CMake preset；Windows 构建脚本和命令行保持不变。
- 移除已失效的 Win32 控件级 smoke/截图脚本，更新中英文构建说明和发行清单。
- 关于页移除公开仓库和投喂作者区块，只保留版本、作者、构建信息与信息复制。
- 新增 Linux GUI AppImage 打包脚本与 `appimage` CMake 目标，产物包含 GUI、CLI、图标和运行时资源。
- 新增 GitHub Actions CI（Windows / Linux / macOS 构建测试）和标签发布工作流，自动创建 GitHub Release 并上传三平台产物。
- 修复 macOS 上源文件在读取期间增长但时间戳未更新时未被检测的问题；每次读取校验文件大小，并在结束时重新打开源文件确认。

## 0.1.0

- 新增 C++17 核心、Windows 原生界面及 JSON 命令行。
- 新增 DEFLATE 长码字和非空 LZMA2 数据块编码，支持预估、目标比例、容差与模板内最大化。
- 新增 ZIP、7z、gzip、zlib、XZ 和三种 TAR 组合格式。
- 新增 ZIP AES-256 / ZipCrypto、7z AES-256、后台处理、取消及不覆盖输出。
- 新增中文/英文、浅色/深色/跟随系统及主题色设置。
- 调整 Windows UI 为 Win32 + GDI+ 紧凑工具布局：文件列表、集中归档参数、设置菜单和底部状态；7z 编码与密码栏按需显示。
- 修复预估后密码被清空导致不能继续生成的问题，并补充 Tab 焦点循环与短窗口参数区滚动。
- 完善单页面关于：版本、作者、架构、公开仓库、构建日期与信息复制。
- 新增内置投喂图片；单独运行 EXE 即可查看。新增中英 README、介绍文章与实际运行截图。
- 修复“语言”和“外观”子菜单右侧箭头重复绘制。
- 配置软件图标：多尺寸 ICO 内嵌 GUI/CLI，窗口、任务栏、关于页和中英 README 使用同一图案。
- 改为分块读写、增量校验和流式加密，取消默认输入/输出体积、块数与成员数量上限；CLI 保留默认关闭的可选任务限制。
- 自动使用 ZIP64 处理大文件、偏移和大量条目；TAR 大尺寸字段使用 PAX，目录组合格式直接流式编码。
- 中英 README 加入 Linux.Do 社区和彩色 emoji；介绍文章中的三个原文件及演示 ZIP 放入“实验文件”，随完整包提供。
- 关于页和复制信息只显示版本等元信息，去除开发版/未发布标记；更新中英文实机截图。
- 中英 README 加入归档属性效果图和网盘下载入口；完整发行包可用 Evihcra 自身编码到约 10 MiB。
- Linux Release 命令行程序去除调试符号，减小运行文件体积。
- 当前限制：RAR 研究中；部分平台 GUI 及正式发布验收尚未完成；ZIP 密码当前限可打印 ASCII。
