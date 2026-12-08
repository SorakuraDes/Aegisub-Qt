# Aegisub-Qt

[English](#english) | [中文](#中文)

---

## English

### Overview

**Aegisub-Qt** (`SorakuraDes/Aegisub-Qt`) is a Windows desktop subtitle editor frontend built with **Qt 6 (QML / Qt Quick Controls Material 3)**, refactored on top of [`arch1t3cht/Aegisub`](https://github.com/arch1t3cht/Aegisub).

- **Zero wxWidgets Qt Frontend**: The Qt executable (`aegisub-qt.exe`) and its supporting Qt targets have no wxWidgets dependency at compile, link, or runtime (166/166 Qt translation units with 0 wx headers/macros/PCH, 0/8 `libwx*.a` static libraries linked, and 0 wx DLL imports across all Qt PE binaries).
- **Dual-Track Build Architecture**: The original wxWidgets frontend (`aegisub.exe`) and `libaegisub/` core remain untouched and buildable alongside `aegisub-qt.exe`. All new Qt C++ ViewModels, bridges, and QML views live under `src/qt_ui/`.

### Download & Quick Start

1. Go to [GitHub Releases](https://github.com/SorakuraDes/Aegisub-Qt/releases) and download `aegisub-qt-portable.zip` (Windows x64). Optionally verify the archive against `aegisub-qt-portable.zip.sha256`.
2. Extract the archive to any writable directory and launch `aegisub-qt.exe`.
3. **Portable Data Directories**: The archive ships with an `aegisub-qt.portable` marker file. On launch, user settings (`config.json`, `mru.json`, `hotkey.json`, style catalogs, autosaves, and backups) are stored in `.qt_user/` next to the executable, and local media caches (such as `ffms2cache/`) are stored in `.qt_local/` next to the executable, without modifying `%APPDATA%\Aegisub` or `%LOCALAPPDATA%\Aegisub`.
4. **Windows SmartScreen Notice**: Because this open-source release binary is not code-signed, Windows SmartScreen may display a prompt on first launch. After confirming the file came from the official `SorakuraDes/Aegisub-Qt` Releases page and matches its SHA-256 checksum, click **More info** -> **Run anyway**.

### Implemented Scope & Status

The current codebase reflects the **Stage 40** baseline:

- **Command & UI Parity**:
  - Main toolbar: **28/28** commands (`default_toolbar.json`).
  - Default hotkeys: **91/91** commands covered (including `Always`/Medusa precedence and the Hotkeys preferences page).
  - Context menus: **23/23** subtitle grid context menu items and **8/8** video context menu items.
  - Preferences parity: **123/123** applicable items (`HAVE 123 / NA 34` out of 157 original keys; see [docs/preferences-parity.md](docs/preferences-parity.md)).
- **Audio, Video & Timing**:
  - Video decoding and multi-track probing/selection via **FFMS2**, real-time subtitle compositing via **libass**, and Dummy video/audio generators.
  - Audio playback via **XAudio2** (with automatic wall-clock silent fallback on systems without an audio output device), waveform and FFT spectrum display, `Audio/Auto/Commit`, and `Audio/Next Line on Commit`.
  - External VFR timecodes and keyframes I/O, timeline keyframe markers and snapping, `Snap to Scene`, AR override, BBC overscan mask, and a **Detached Video** window.
  - Karaoke mode with UTF-8/grapheme-safe syllable splitting, `\k` / `\kf` / `\ko` boundary timing, and `Split Lines (by karaoke)`.
- **Visual Typesetting & Editing Tools**:
  - **8 visual typesetting tools** supporting multi-line selection and single-step coalesced undo: `Drag/Pos`, `Move`, `Rotate Z`, `Scale`, `Rect Clip`, `Rotate XY`, `Vector Clip`, and `Perspective`.
  - ASS/SSA/SRT file I/O (including explicit charset selection and Matroska/MKV subtitle track extraction), drag-and-drop and multi-file CLI loading, ASS line folding, incremental grid updates with drag-selection and header sorting, EditBox formatting bar with ASS syntax highlighting and call tips.
  - Find/Replace (with regex), Styles Manager with `.sty` Style Storage catalogs, Shift Times, Select Lines, Paste Over, Attachments Manager, Fonts Collector (folder and ZIP export), Styling Assistant, Translation Assistant, Align to Video by Key Point, Timing Post-Processor, **Hunspell** Spell Checker (dialog and live EditBox underlining), **Kanji Timer**, **Resample Resolution** (plus `Transform Framerate` export filter and resolution mismatch handling), and Autosave/Backup recovery.
- **Automation 4**:
  - Full **LuaJIT + MoonScript** Automation 4 runtime supporting autoload/include directories, script-local scripts (`Path/Automation/Base` with `$`/`~`/`/` resolution), `dialog.display`, progress and status bar feedback, file dialogs, export filters (including `Fix Styles` and `Transform Framerate`), `aegisub.clipboard`, `aegisub.get_frame`, `aegisub.get_audio_selection`, and `aegisub.gui.*`.
- **Desktop Integration & Localization**:
  - Custom integrated frameless title bar (`DWMWA_USE_IMMERSIVE_DARK_MODE`), Material 3 / Monet dynamic Light & Dark themes with accent color palettes and per-group color overrides.
  - Live UI language switching across **Simplified Chinese (`zh_CN`)**, **Traditional Chinese (`zh_TW`)**, **English (`en_US`)**, and bundled `.mo` catalogs.

For architecture details, implementation notes, and stage-by-stage verification records, see [docs/qt6-frontend.md](docs/qt6-frontend.md) and [docs/preferences-parity.md](docs/preferences-parity.md).

### Known Limitations

- **Platform**: Windows x64 only (`src/qt_ui/meson.build` skips non-Windows hosts).
- **Subtitle Formats**: Low-frequency legacy formats (`EBU STL`, `MicroDVD`, `Encore`, `TranStation`, `TTXT`, and plain text import) are not included in the Qt frontend. Supported formats are `.ass`, `.ssa`, `.srt`, and subtitle extraction from `.mkv`/`.mka`/`.mks`.
- **Media & Audio Backends**: `AviSynth`, `VapourSynth`, and `BestSource` (as well as PortAudio/OSS/DirectSound audio players) are not linked in `aegisub-qt`; media handling uses FFMS2, `libass`, and `XAudio2`.
- **Hunspell Dictionaries**: No `.dic`/`.aff` dictionary files are bundled in the repository or portable archive. To use spell checking, place matching `.dic` and `.aff` files into `dictionaries/` next to `aegisub-qt.exe` or configure `Path/Dictionary` in Preferences.

### Building & Packaging

Prerequisites on Windows x64: Visual Studio (MSVC x64 Native Tools environment), **Qt 6.6.3** (`win64_msvc2019_64` with `Core`, `Gui`, `Qml`, `Quick`, `Svg`, and `Test` for regression tests), Python 3.12+, Meson, Ninja, CMake, and `gettext` (`msgfmt`).

1. **Configure dual-track build** (from an x64 MSVC developer prompt):

   ```powershell
   meson setup build -Dbuildtype=release -Ddefault_library=static `
     -Davisynth=disabled -Dbestsource=disabled -Dvapoursynth=disabled
   ```

2. **Build**:

   ```powershell
   ninja -C build                  # Dual-track build (aegisub.exe + aegisub-qt.exe)
   ninja -C build src/qt_ui/aegisub-qt.exe aegisub-gmo
   ```

3. **Run offscreen Qt regression tests (37/37)**:

   Build the test executables (`src/qt_ui/qt-stage15-integration-test.exe`, `src/qt_ui/qt-ass-tag-utils-test.exe`, `src/qt_ui/qt-ass-highlighter-test.exe`, `src/qt_ui/qt-audio-spectrum-test.exe`) and run with Qt offscreen environment variables set:

   ```powershell
   $env:QT_QPA_PLATFORM = "offscreen"
   $env:QT_QUICK_BACKEND = "software"
   $env:QT_QPA_FONTDIR = "C:/Windows/Fonts"
   meson test -C build --no-rebuild -j1 'qt-*'
   ```

4. **Package Windows x64 portable archive**:

   ```powershell
   python src/qt_ui/packaging/package_windows.py `
     --qt-dir <path-to-qt-6.6.3-msvc2019_64> `
     --build-dir build `
     --zip-out build/aegisub-qt-portable.zip
   ```

See [docs/qt6-frontend.md](docs/qt6-frontend.md) (§4) and [.github/workflows/ci.yml](.github/workflows/ci.yml) for full environment setup and CI details.

### Credits & License

- **Upstream Projects**:
  - [Aegisub](https://aegisub.org) ([`TypesettingTools/Aegisub`](https://github.com/TypesettingTools/Aegisub)) — original subtitle editor and `libaegisub` core.
  - [`arch1t3cht/Aegisub`](https://github.com/arch1t3cht/Aegisub) — upstream fork (`feature` branch) serving as the direct base of this repository.
- **Icons**:
  - [Google Material Symbols](https://github.com/google/material-design-icons) — licensed under the Apache License 2.0 (see [src/qt_ui/icons/LICENSE](src/qt_ui/icons/LICENSE) and [src/qt_ui/icons/README.md](src/qt_ui/icons/README.md)).
- **License**:
  - Files in this repository are licensed under GPL-compatible BSD-style licenses unless otherwise noted; see [LICENCE](LICENCE) and individual file headers for details (`src/gl/` under MIT, `src/MatroskaParser.(c|h)` under BSDL, `universalchardet/` under MPL 1.1).
  - Windows and OS X release builds are distributed under **GPLv2** due to including `fftw3`.

---

## 中文

### 简介

**Aegisub-Qt**（`SorakuraDes/Aegisub-Qt`）是基于 [`arch1t3cht/Aegisub`](https://github.com/arch1t3cht/Aegisub) 重构的 **Qt 6（QML / Qt Quick Controls Material 3）** Windows 桌面端字幕编辑前端。

- **Qt 前端零 wxWidgets 依赖**：`aegisub-qt.exe` 及其配套 Qt 目标在编译、链接与运行时均已彻底脱离 wxWidgets（166/166 个 Qt 编译单元零 wx 头文件/宏/PCH，链接阶段 0/8 `libwx*.a` 静态库，全部 Qt PE 产物零 wx DLL 导入）。
- **双轨制构建架构**：保留原版 wxWidgets 前端（`aegisub.exe`）与 `libaegisub/` 核心逻辑不变，可与 `aegisub-qt.exe` 并行构建；所有新增 Qt C++ ViewModel、隔离桥接层与 QML 视图均位于 `src/qt_ui/` 目录。

### 下载与运行

1. 前往 [GitHub Releases](https://github.com/SorakuraDes/Aegisub-Qt/releases) 下载 Windows x64 便携版压缩包 `aegisub-qt-portable.zip`（可配合同页提供的 `aegisub-qt-portable.zip.sha256` 校验文件完整性）。
2. 将压缩包解压至任意可写目录，直接运行 `aegisub-qt.exe` 即可。
3. **便携模式目录说明**：便携版内置 `aegisub-qt.portable` 标记文件，运行时的用户配置（`config.json`、`mru.json`、`hotkey.json`、样式库、自动保存与备份）及本地缓存（如 `ffms2cache/`）均写入可执行文件同级的 `.qt_user/` 与 `.qt_local/` 目录，不会读写 `%APPDATA%\Aegisub` 或 `%LOCALAPPDATA%\Aegisub`。
4. **Windows SmartScreen 提示**：由于本开源软件尚未进行代码签名，首次运行 `aegisub-qt.exe` 时可能会触发 Windows SmartScreen 安全提示。在确认包体来自 `SorakuraDes/Aegisub-Qt` 官方 Releases 且 SHA-256 校验无误后，可点击 **更多信息** -> **仍要运行**。

### 当前功能范围与完成度

以下信息基于代码库 **Stage 40** 基线：

- **界面与操作对齐度**：
  - 主工具栏：**28/28**（完整覆盖 `default_toolbar.json`）。
  - 默认热键：**91/91**（支持 `Always`/Medusa 优先级及设置页热键管理）。
  - 右键菜单：字幕网格右键 **23/23**，视频面板右键 **8/8**。
  - 偏好设置：适用项 **123/123**（原版 157 项中 `HAVE 123 / NA 34`，详见 [docs/preferences-parity.md](docs/preferences-parity.md)）。
- **音视频与时间轴打轴**：
  - 基于 **FFMS2** 的音视频解码与多轨道探测/选轨、基于 **libass** 的实时字幕渲染，以及 Dummy 测试视频/音频生成。
  - 基于 **XAudio2** 的音频播放（无音频输出设备环境自动降级为墙钟静音播放）、波形与 FFT 频谱显示、`Audio/Auto/Commit` 自动提交与 `Audio/Next Line on Commit` 自动跳转下一行。
  - 外部 VFR 时间码（Timecodes）与关键帧（Keyframes）读写、关键帧标记与吸附、`Snap to Scene`、纵横比覆写（Override AR）、BBC Overscan 遮罩以及 **Detached Video 独立视频窗口**。
  - 卡拉 OK 模式：UTF-8/字素簇安全音节切分、`\k` / `\kf` / `\ko` 边界打轴试听与按音节拆分行（`Split Lines (by karaoke)`）。
- **视觉排版与字幕编辑工具**：
  - **8 个支持多选与单步合并撤销的视觉排版工具**：`Drag/Pos`、`Move`、`Rotate Z`、`Scale`、`Rect Clip`、`Rotate XY`、`Vector Clip` 与 `Perspective`。
  - ASS/SSA/SRT 字幕读写（支持指定字符集打开/另存与 MKV 内嵌字幕提取）、文件拖放与命令行多文件加载、ASS 行折叠（Folds）、字幕网格局部增量更新与左键拖拽多选/表头点击排序、EditBox 快捷排版栏与 ASS 语法高亮/Call Tips 提示。
  - 查找与替换（支持正则）、样式管理器与 `.sty` 样式库、Shift Times、Select Lines、Paste Over、附件管理器、Fonts Collector（目录复制与 ZIP 打包）、Styling Assistant、Translation Assistant、Align to Video by Key Point、Timing Post-Processor、**Hunspell** 拼写检查（独立窗口与 EditBox 实时下划线检查）、**Kanji Timer**、**Resample Resolution**（含 `Transform Framerate` 导出滤镜与分辨率失配弹窗策略记忆）及自动保存/备份恢复。
- **Automation 4**：
  - 完整 **LuaJIT + MoonScript** Automation 4 运行时：支持 autoload / include 目录、随脚本保存的本地脚本（`Path/Automation/Base` 与 `$`/`~`/`/` 解析）、`dialog.display` 对话框、进度与状态栏反馈、文件选择器、导出滤镜（含内置 `Fix Styles` 与 `Transform Framerate`），以及 `aegisub.clipboard`、`aegisub.get_frame`、`aegisub.get_audio_selection` 与 `aegisub.gui.*` 接口。
- **桌面体验与多语言**：
  - 自定义无边框一体化标题栏（适配 Windows `DWMWA_USE_IMMERSIVE_DARK_MODE`）、Material 3 / Monet 深浅双主题及分组颜色覆盖。
  - 支持 **简体中文（`zh_CN`）**、**繁体中文（`zh_TW`）**、**英文（`en_US`）** 及内置 `.mo` 语言目录的实时切换。

详细架构设计、实现记录与分阶段验收日志请参阅 [docs/qt6-frontend.md](docs/qt6-frontend.md) 与 [docs/preferences-parity.md](docs/preferences-parity.md)。

### 已知限制

- **支持平台**：当前仅支持 **Windows x64**（非 Windows 平台在 `src/qt_ui/meson.build` 中自动跳过 Qt 前端构建）。
- **字幕格式**：未包含低频旧字幕格式（EBU STL、MicroDVD、Encore、TranStation、TTXT 及纯文本导入）；Qt 前端支持 `.ass`、`.ssa`、`.srt` 与 `.mkv`/`.mka`/`.mks` 内嵌字幕提取。
- **音视频后端**：Qt 前端未链接 `AviSynth`、`VapourSynth` 与 `BestSource`（及 PortAudio/OSS/DirectSound 音频后端），音视频固定使用 FFMS2 + `libass` + `XAudio2`。
- **Hunspell 词典**：仓库与便携包均未内置 `.dic`/`.aff` 拼写词典；如需使用拼写检查，请自备配对的 `.dic` 与 `.aff` 文件放入 `aegisub-qt.exe` 同级 `dictionaries/` 目录，或在偏好设置中指定 `Path/Dictionary`。

### 从源码构建与便携打包

Windows x64 构建环境要求：Visual Studio（MSVC x64 开发者命令行环境）、**Qt 6.6.3**（`win64_msvc2019_64`，包含 `Core`、`Gui`、`Qml`、`Quick`、`Svg`，运行回归测试另需 `Test`）、Python 3.12+、Meson、Ninja、CMake 与 `gettext`（`msgfmt`）。

1. **配置双轨构建**（在 x64 MSVC 开发者命令行中执行）：

   ```powershell
   meson setup build -Dbuildtype=release -Ddefault_library=static `
     -Davisynth=disabled -Dbestsource=disabled -Dvapoursynth=disabled
   ```

2. **编译构建**：

   ```powershell
   ninja -C build                  # 全量双轨构建（aegisub.exe + aegisub-qt.exe）
   ninja -C build src/qt_ui/aegisub-qt.exe aegisub-gmo
   ```

3. **运行离屏 Qt 回归测试（37/37）**：

   先编译测试可执行目标（`src/qt_ui/qt-stage15-integration-test.exe`、`src/qt_ui/qt-ass-tag-utils-test.exe`、`src/qt_ui/qt-ass-highlighter-test.exe`、`src/qt_ui/qt-audio-spectrum-test.exe`），配置离屏环境变量后执行：

   ```powershell
   $env:QT_QPA_PLATFORM = "offscreen"
   $env:QT_QUICK_BACKEND = "software"
   $env:QT_QPA_FONTDIR = "C:/Windows/Fonts"
   meson test -C build --no-rebuild -j1 'qt-*'
   ```

4. **生成 Windows x64 便携包**：

   ```powershell
   python src/qt_ui/packaging/package_windows.py `
     --qt-dir <Qt-6.6.3-msvc2019_64-路径> `
     --build-dir build `
     --zip-out build/aegisub-qt-portable.zip
   ```

完整本地环境配置与 CI 流程请参阅 [docs/qt6-frontend.md](docs/qt6-frontend.md)（§4）与 [.github/workflows/ci.yml](.github/workflows/ci.yml)。

### 致谢与许可

- **上游项目**：
  - [Aegisub](https://aegisub.org)（[`TypesettingTools/Aegisub`](https://github.com/TypesettingTools/Aegisub)）—— 原版字幕编辑软件与 `libaegisub` 核心库。
  - [`arch1t3cht/Aegisub`](https://github.com/arch1t3cht/Aegisub) —— 本仓库直接基于其 `feature` 分支展开重构。
- **图标资源**：
  - [Google Material Symbols](https://github.com/google/material-design-icons) —— 采用 Apache License 2.0 许可（详见 [src/qt_ui/icons/LICENSE](src/qt_ui/icons/LICENSE) 与 [src/qt_ui/icons/README.md](src/qt_ui/icons/README.md)）。
- **开源许可**：
  - 本仓库文件除另有说明外均采用兼容 GPL 的 BSD 风格许可协议，完整条款及例外目录见 [LICENCE](LICENCE) 与各源码文件头（`src/gl/` 为 MIT、`src/MatroskaParser.(c|h)` 为 BSDL、`universalchardet/` 为 MPL 1.1）。
  - Windows 与 OS X 发行构建因包含 `fftw3` 而整体适用 **GPLv2** 许可。
