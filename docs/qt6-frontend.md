# Aegisub Qt6 frontend (`aegisub-qt`)

本文件记录在 `feature` 分支上并行开发 Qt6/QML 前端的架构、构建方式、已完成进度与已知限制，便于随时交接。

> 原则：**wxWidgets 原版构建保持可用**（双轨制），Qt 前端是新入口 `aegisub-qt`，不修改 `src/` 下原版 wx 界面文件与 `libaegisub/` 核心逻辑；新增 Qt 代码只放在 `src/qt_ui/`。

> 计划：设置页与原版 Preferences 的对齐审计与分阶段执行清单见 [preferences-parity.md](preferences-parity.md)。开工前先读本文 §4（构建）、§5（坑）、§6（已知限制）、§7（验证方式）。

## Stage 44：音频窗口常驻播放头与顶部时间刻度条点击/拖动定位

基线：Stage 43 之后（未提交）。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build` 与 `CON`。

- **常驻播放头绘制与音画双向联动**：
  - [audio_waveform_item.h](../src/qt_ui/audio_waveform_item.h) / [audio_waveform_item.cpp](../src/qt_ui/audio_waveform_item.cpp)：暴露只读常量属性 `rulerHeight`（`kRulerHeight = 20`）；顶部时间刻度条底部绘制 `1 px` 分隔线；音频加载后在 `paint()` 中常驻绘制播放头（不再限于 `isPlaying()`）：顶部时间刻度条内绘制向下的五边形指示帽（裁切在控件边界内，不越界），下方贯穿波形/频谱区域绘制 `1.5 px` 高对比度垂直播放头线，并按播放头亮度叠加明暗对比描边底衬（频谱模式下 `3.5 px`、波形模式下 `3.0 px`），确保在浅/深主题与高亮频谱峰值带之上均清晰可辨；播放头绘于起止边界线之上，光标时间跟随当前播放头位置；仅当视频位置与播放头偏差达到 `>= 50 ms` 且 `>= 4 px` 时绘制 `drawVideoPosition()` 虚线，避免 1 帧量化造成双线重影。
  - [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp) 与 [video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp)：新增 `AudioViewModel::seekPlayhead(int ms)`、`playheadSeeked(int ms)` 信号与 `seeking_playhead_` 重入守卫；打开音频时按当前视频位置（或活动行起点）初始化播放头；`stopPlayback()` 保留实际停止/结束位置（支持 `suppress_video_sync` 供标尺重定位时避免旧帧抢占）；未播放音频且未处于标尺擦洗时，`setVideoTimeMs()` 同步更新 `playback_time_ms_`，使切帧、视频跳转与视频播放时播放头平滑跟随且永不消失或意外跳回 0；`VideoViewModel::onAudioPlayheadSeeked()` 在用户点击/拖动顶部标尺时平稳停止播放并按目标帧变化按需解码刷新画面（同帧不重复解码）。
- **按 `y < rulerHeight` 与 `y >= rulerHeight` 严格分区交互**：
  - **顶部时间刻度条（`y < 20`）**：悬停显示 `Qt::PointingHandCursor`；左键按下进入 `DragMode::PlayheadScrub`（拖动时显示 `Qt::ClosedHandCursor`）立即调用 `seekPlayhead(xToMs(x))` 并支持按住拖动连续擦洗（即使指针纵向滑出标尺区仍保持擦洗模式直至松手），同步定位已加载视频帧，**绝不修改**当前字幕行 `Start`/`End`、卡拉 OK 音节或撤销栈；标尺区右键点击同样屏蔽改轴；音频或视频正在播放时点击标尺可平稳停止并直接跳至目标位置。
  - **下方波形/频谱区（`y >= 20`）**：完整保留既有 Aegisub 打轴交互（左键设起点/拖拽选区、右键设终点、`Alt` 平移整行、边界拖拽、关键帧吸附及卡拉 OK 音节选择/边界拖拽与试听）。
- **离屏回归测试、视觉自检与审计**：
  - 新增 [stage44_integration_test.cpp](../src/qt_ui/stage44_integration_test.cpp) 并接入 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage44-audio-playhead-ruler`，`--stage44`）：覆盖顶部标尺/波形体悬停光标切换、顶部标尺左键点击/跨区连续拖动擦洗/右键点击/播放中点击/卡拉 OK 模式下点击（断言播放头与视频帧同步更新且 `Start`/`End` 与撤销栈零变动）、视频切帧/步进/播放后停止的播放头联动、浅/深主题 × 波形/频谱 4 态指示帽与垂直线像素级清晰度断言，以及下方波形区左键改起点/右键改终点/左键拖选区与单步撤销回归。
  - 浅/深主题 × 波形/频谱 4 张截图已保存至 `.build-tools/stage44/audio-playhead-{waveform,spectrum}-{light,dark}.png` 并完成视觉自检（确认指示帽、对比描边垂直线与时间标签清晰无遮挡、无越界、无双线重影）。
  - 双轨构建（`aegisub.exe`、`aegisub-qt.exe` 与 4 个 Qt 测试可执行文件）EXIT 0；`QT_QPA_FONTDIR=C:/Windows/Fonts` 下全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 "qt-*"` **41/41 PASS**；零 wx 审计 **176/176** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）；全部改动与新增文件保持纯 LF 换行符。

## Stage 42：`LayoutRes` 对齐 + 频谱强度/垂直缩放滑块 + 非活动行起止角标清晰绘制 + 播放当前行视频同步

基线：Stage 41 之后（未提交，待实机验收后封板）。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build` 与 `CON`。

- **`LayoutResX` / `LayoutResY` 读写与保存对齐（消除原版 `arch1t3cht/Aegisub` 的 `LayoutRes not set` 警告）**：
  - 原版契约核对（`src/ass_file.cpp`、`src/dialog_properties.cpp`、`src/dialog_video_properties.cpp`、`src/resolution_resampler.cpp` 及上游 `arch1t3cht/Aegisub` 3.5+ `LayoutRes not set` 行为）：本地基线 `694a8d648` 仅实现 `AssFile::GetLayoutResolution()` / `GetEffectiveLayoutResolution()`（优先取已打开视频分辨率，否则回退 `PlayRes`）与属性窗字段；`AssFile::LoadDefault()`（供新建、`.srt` 与 MKV-SRT 导入使用）本身不写 `LayoutResX/Y`，且 `src/dialog_video_properties.cpp` 在 `PlayRes` 未设定时无条件（含 Dummy 视频与 `Auto == false`）写入视频分辨率；而原版 `arch1t3cht` 3.5+ 在打开缺少 `LayoutResX/Y` 的 `.ass` 时会弹出 `LayoutRes not set`。
  - [document_vm.h](../src/qt_ui/viewmodels/document_vm.h) / [document_vm.cpp](../src/qt_ui/viewmodels/document_vm.cpp)、[undo_manager.h](../src/qt_ui/viewmodels/undo_manager.h) / [undo_manager.cpp](../src/qt_ui/viewmodels/undo_manager.cpp)、[mkv_subtitle_reader.cpp](../src/qt_ui/mkv_subtitle_reader.cpp) 与 [main.cpp](../src/qt_ui/main.cpp)：提供 `setVideoResolutionProvider()`（存储尺寸）与 `setVideoDisplayResolutionProvider()`（显示尺寸）以及共享 `populateDefaultResolutions()`，同时覆盖启动默认文档（路径 A）、`newDocument()`（路径 B）、`.srt` 导入与 MKV 内嵌 `S_TEXT/UTF8` 字幕（路径 D：`Auto == false` 时对齐 `LayoutResX/Y`，视频已打开时直接继承视频存储/显示分辨率）；在 `saveToPath()` 与 `writeAutosave()` 落盘 `.ass` 前调用 `ensureEffectiveLayoutResolution()`（对齐 `AssFile::GetEffectiveLayoutResolution()`：若 `LayoutResX/Y` 缺失且未被用户在脚本属性窗显式清空，则按已打开视频显示尺寸或 `PlayRes` 自动补齐并同步刷新当前快照与 `PropertiesViewModel`），彻底覆盖路径 C（含同分辨率与整数倍旧 `.ass`、视频先开/后开、关联视频与 CLI 打开）而不破坏只读打开零脏状态或阻塞快捷键。
  - [video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp) 与 [Main.qml](../src/qt_ui/Main.qml)：重构 `syncScriptResolution()`，在 `PlayRes` 未定（含 Dummy 视频与 `Auto == false`）时始终同步写入 `PlayResX/Y` 与 `LayoutResX/Y`；在 `Video/Script Resolution Mismatch` 为 `2`/`3` 时对失配脚本及缺少 `LayoutRes` 的匹配旧脚本立即写入 `LayoutResX/Y`；新增 `openVideoPath()`、`setLayoutResolutionToVideo()` 与 `setLayoutResolutionToScript()` 供 `Recent Videos` 与关联媒体使用。
  - [resample_vm.cpp](../src/qt_ui/viewmodels/resample_vm.cpp)：`apply()` 校验四项分辨率，`applyFull()` 在调用 `ResampleResolution()` 前同步写入 `LayoutResX/Y`（带异常回滚），与重采样共享同一次 `AssFile::Commit`（保持单步 `Ctrl+Z` 同时还原 `PlayRes` 与 `LayoutRes`）。
  - [properties_vm.h](../src/qt_ui/viewmodels/properties_vm.h) / [properties_vm.cpp](../src/qt_ui/viewmodels/properties_vm.cpp) 与 [main.cpp](../src/qt_ui/main.cpp)：补齐 `layoutResX` / `layoutResY` 属性、接入 `AssFile::AddCommitListener`（响应外部 `COMMIT_SCRIPTINFO` / `COMMIT_NEW`）、`DocumentViewModel::documentReloaded` / `scriptInfoUpdated -> handleDocumentReload()`，并通过 `layoutResExplicitlyClearedChanged()` 保留用户在脚本属性窗手动清空 `LayoutRes` 的显式意图。
- **统一本地路径规范化（修复 `FileDialog` `file:///` URL 打开关键帧/时间码失败）**：
  - 根因：`Main.qml` 中 `keyframeOpenDialog` / `keyframeSaveDialog` / `timecodeOpenDialog` / `timecodeSaveDialog` 将 `FileDialog.selectedFile`（`QUrl`）直接传入接受 `const QString &` 的 `VideoViewModel::loadKeyframesFile()` 等方法，QML 字符串化后把原始 `file:///C:/.../[SubsPlease] ... .mkv.kf.txt` 传给 `QFileInfo` / `ToNativePath()` 导致报 `Keyframes file not found`。
  - [qt_path.h](../src/qt_ui/qt_path.h)：新增统一的 `aegisub_qt::normalizeLocalFilePath(const QString &)` / `normalizeLocalFilePath(const QUrl &)`（并接入 `ToNativePath()`），兼容普通本地路径、`file:///` 原始与百分号编码 URL、空格、方括号 `[SubsPlease]` / `[F89CC7E7]`、中文及含 `#` 文件名。
  - 全量排查并接入 [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp)、[audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)、[document_vm.cpp](../src/qt_ui/viewmodels/document_vm.cpp)、[asr_vm.cpp](../src/qt_ui/asr/asr_vm.cpp)、[fonts_collector_vm.cpp](../src/qt_ui/viewmodels/fonts_collector_vm.cpp)、[preferences_vm.cpp](../src/qt_ui/viewmodels/preferences_vm.cpp)、[styles_vm.cpp](../src/qt_ui/viewmodels/styles_vm.cpp) 与 [automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 全部文件对话框与本地路径入口，确保无任何路径将原始 `file:///` 字符串传给文件系统接口。
- **音频频谱强度 / 垂直缩放滑块与 `Audio/Link` 音量联动**：
  - 原版契约核对（`src/audio_box.cpp`、`src/audio_renderer_spectrum.cpp`、`src/audio_renderer_waveform.cpp`、`default_config.json`）：滑块范围 `0..100`（默认 `Audio/Zoom/Vertical = 50`、`Audio/Volume = 50`、`Audio/Link = true`），采用三次映射 `pow(mid(1, pos, 100) / 50.0, 3)`（`50 -> 1.0`、`100 -> 8.0`），同步作用于频谱强度倍率与波形振幅；`Shift + 滚轮` 按 `±3` 步进调整垂直缩放。
  - [audio_bridge.cpp](../src/qt_ui/audio_bridge.cpp)：放开 `AudioBridge::SetVolume()` 上限至 `[0.0, 8.0]`（`XAudio2PlayerQt` 已原生支持至 `XAUDIO2_MAX_VOLUME_LEVEL`）。
  - [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp) 与 [preferences_vm.cpp](../src/qt_ui/viewmodels/preferences_vm.cpp)：新增 `verticalZoom`、`amplitudeScale`、`linkVerticalZoom`、`volumePercent`，双向订阅并持久化 `Audio/Zoom/Vertical`、`Audio/Volume`、`Audio/Link`；联动开启时垂直缩放同步驱动音量并禁用独立音量滑块，重新开启联动立即以垂直缩放对齐音量。
  - [audio_waveform_item.h](../src/qt_ui/audio_waveform_item.h) / [audio_waveform_item.cpp](../src/qt_ui/audio_waveform_item.cpp)：缓存对数频率分桶后的浮点频谱矩阵 `spectrum_rows_`，在 `verticalZoomChanged` 时零重算 FFT 实时按 `amplitudeScale` 重建 8-bit 频谱亮度图（`rebuildSpectrumImage()`）；波形模式下按 `amplitudeScale` 实时缩放峰谷与 RMS；`wheelEvent()` 支持 `Shift + Wheel`（`±3`）。
  - [AudioPanel.qml](../src/qt_ui/AudioPanel.qml)、[hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc)、[hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc)、[translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp)、[resources.qrc](../src/qt_ui/resources.qrc) 与新增图标 [link.svg](../src/qt_ui/icons/link.svg)、[volume_up.svg](../src/qt_ui/icons/volume_up.svg)：在波形/频谱右侧新增对齐原版布局的 `audioVerticalControlsStrip`（自定义居中 Material 3 `VerticalAudioSlider` 规避 Qt 6.6 垂直轨道偏移、垂直缩放滑块 `audioVerticalZoomSlider`、音量滑块 `audioVolumeSlider` 与 `audioVerticalLinkToggle` 联动开关），注册 `audio/opt/vertical_link` 命令并补齐三语译文。
- **非活动行起止边界与方向角标清晰绘制**：
  - 原版契约核对（`src/audio_display.cpp` `PaintFoot`、`src/audio_timing_dialogue.cpp`、`default_config.json`）：`Audio/Inactive Lines Display Mode` 默认 `3`（全部非活动行），起止边界在上下两端绘制向行内指的方向三角角标（起点右指 `Feet_Right`，终点左指 `Feet_Left`），且非活动行绘制在活动行红/蓝边界之下。
  - [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)：`inactiveLineRanges()` 过滤 `0 -> 0` 未打轴占位行，避免大量未打轴行堆积在 `x = 0`。
  - [audio_waveform_item.cpp](../src/qt_ui/audio_waveform_item.cpp)：当未自定义 `Colour/Audio Display/Line Boundary Inactive Line` 时采用适配浅/深主题的高对比度中性灰/银灰（不再退回过淡的 `outlineVariant`），增强区间半透明底色遮罩，并在波形与频谱模式下为所有非活动行及活动行起止边界绘制 `7 px` 上下向内方向三角角标；频谱模式下额外叠加明暗对比描边底衬，确保高亮度频谱带绝不吞没起止边界与角标。
- **播放当前行时视频画面实时同步跟随**：
  - 原版契约核对（`src/command/audio.cpp`、`src/command/video.cpp`、`src/video_controller.cpp`、`src/audio_controller.cpp`）：核查了 `Audio → Play Line`（`audio/play/line`）、`AudioPanel.qml` `audioPlayLineButton`、`audio/play/selection` / `audio/play/toggle` / `audio/play/to_end` 与 `video/play/line`。此前 `AudioViewModel::playSelection()` 仅触发 `linePlaybackStarted()` 暂停视频播放，音频播放头推进未通知 `VideoViewModel` 解码刷新画面。
  - [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)：为音频播放补充 `sync_video_playback_`、`playback_finished_naturally_` 与 `isPlayingSelection()` 标记（`playSelection()`、`playSelection{Before,After,Begin,End}()`、`playToEndOfSelection()` 开启视频跟随，而视频步进试听与视频自主时钟回放传 `sync_video = false` 避免递归回拉），并在手动停止时于 `bridge_.Stop()` 前捕获当前精确采样位置。
  - [video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp)：连接 `AudioViewModel::playbackTimeChanged` 与 `playingChanged` 至 `onAudioPlaybackTimeChanged()` / `onAudioPlayingChanged()`，在已加载视频时按当前音频播放头时间实时解码刷新帧（驱动 `frameReady` 同时更新嵌入 `VideoPanel` 与独立 `DetachedVideoWindow`），自然结束时精准停在 `FrameAtTimeEnd(end_ms)`、手动停止时停在当前播放头帧；同时加固 `playActiveLine()` 以支持已预填未打轴行与单帧短行，且完整保持 `Styling Assistant` `End` 键独立音频播放语义。
- **自动化回归、视觉自检与零 wx 审计**：
  - 新增 [stage42_integration_test.cpp](../src/qt_ui/stage42_integration_test.cpp) 并注册至 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage42-parity`，`--stage42`）：全自动验证 `LayoutResX/Y` 路径 A（启动默认文档 + 真实/Dummy 视频）、路径 B（新建固定/自动 + 视频先开/后开）、路径 C（同分辨率与 2x 整数倍旧 `.ass` + 模式 1/2 + 视频先开）、路径 D（`.srt` 导入 + 视频后开/先开/固定默认）全部落盘 `[Script Info]` 文本校验、失配/重采样+单步撤销/`PropertiesWindow`、以及含空格/方括号 `[SubsPlease]`/`[F89CC7E7]`/中文/`#` 的 `file:///` URL（含真实 `keyframeOpenDialog` 回调）加载与保存关键帧/时间码/视频/字幕；同时覆盖垂直缩放与 `Audio/Link` 联动+`Shift+Wheel`+`config.json` 持久化+频谱亮度/波形振幅像素级实测、非活动行 `0/1/2/3` 模式及频谱/波形下起止竖线与方向角标像素级实测、以及嵌入视频窗与独立 `DetachedVideoWindow` 下 `audioPlayLineButton` / `audio/play/line` / `audio/play/selection`（含中途停止）/ `video/play/line` 音画同步推进与精准停帧。
  - 浅/深主题 × 频谱/波形 4 张 `AudioPanel` 截图已保存至 `.build-tools/stage42/audio-panel-{spectrum,waveform}-{dark,light}.png` 并完成视觉自检（确认居中垂直滑块轨道与方向、清晰非活动行起止边界与角标、零裁切/溢出）。
  - 双轨构建（`aegisub.exe`、`aegisub-qt.exe` 与 4 个 Qt 测试可执行文件，日志 `.build-tools/stage42/full-build.log`）EXIT 0；全量离屏 Qt 回归（`.build-tools/stage42/qt-tests.log`）**39/39 PASS**；零 wx 审计（`.build-tools/stage42/wx-audit.log`）**174/174** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）；全部改动与新增文件保持纯 LF 换行符。

## Stage 41：实验性 AI 自动打轴（`Experimental AI Auto-Timing`，云端 OpenAI 兼容 API + 本地 CLI 双后端）

基线：Stage 40 之后（分支 `feat/ai-auto-timing`）。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build`、`default_config.json`、`default_hotkey.json` 与 `CON`。

- **统一音频分片导出（`AudioBridge` + `AsrAudioExporter`）**：
  - [audio_bridge.h](../src/qt_ui/audio_bridge.h) / [audio_bridge.cpp](../src/qt_ui/audio_bridge.cpp) 与 [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h)：新增零 wx 纯 C++ 方法 `AudioBridge::ReadInt16Mono(start_sample, count, out)` 与 `AudioViewModel::bridge()` 访问器，直接从当前音频 provider 读取已解码的单声道 16-bit PCM 样本。
  - 新增 [asr_types.h](../src/qt_ui/asr/asr_types.h) 与 [asr_audio_exporter.h](../src/qt_ui/asr/asr_audio_exporter.h) / [asr_audio_exporter.cpp](../src/qt_ui/asr/asr_audio_exporter.cpp)：`AsrAudioExporter::exportWav()` 在读取前校验 `bridge.DecodedSamples() >= srcEnd`（防 `RAMAudioProvider` 异步解码未完成导致的尾部零填充），支持 `FullAudio`（全音频）与 `Selection`（选中行跨度或当前音频选区）两种范围并记录 `offsetMs` 与 `durationMs`，分块重采样至 **16 kHz、单声道、16-bit PCM WAV**（降采样加权盒式平均 / 升采样线性插值，零边界接缝），写入 RAII `QTemporaryDir`（`aegisub-asr-XXXXXX`，`setAutoRemove(true)`，完成、取消或异常析构时自动清理）。
- **DPAPI 密钥存储与双后端异步识别服务（`AsrSecretStore` + `AsrService`）**：
  - 新增 [asr_secret_store.h](../src/qt_ui/asr/asr_secret_store.h) / [asr_secret_store.cpp](../src/qt_ui/asr/asr_secret_store.cpp)：将 ASR 设置持久化至与 `config.json` 同目录的 `qt-asr.json`（自动遵循 `AEGISUB_QT_CONFIG_DIR` 与便携版 `.qt_user/`）。`saveApiKey` 默认为 `false`（仅当前会话保留，不写盘）；勾选保存时通过 Windows DPAPI（`CryptProtectData` / `CryptUnprotectData`、`CRYPTPROTECT_UI_FORBIDDEN`、固定熵 `aegisub-qt-asr-v1`）加密为 `dpapi:v1:...` 写入 `apiKeyEncrypted`（绝不写入明文 `apiKey`），取消勾选时立即擦除磁盘密文；密文损坏时仅清空密钥并保留非敏感配置。
  - 新增 [asr_service.h](../src/qt_ui/asr/asr_service.h) / [asr_service.cpp](../src/qt_ui/asr/asr_service.cpp)（[src/qt_ui/meson.build](../src/qt_ui/meson.build) 接入 `Qt6Network` 与 Windows `crypt32`）：
    - **Backend A（Cloud / Compatible API，`AsrBackendMode::CloudApi`）**：基于 `QNetworkAccessManager` + `QHttpMultiPart` 向 `<baseUrl>/audio/transcriptions` 发送 `multipart/form-data` `POST`（包含 `file`、`model`、`response_format=verbose_json`、`timestamp_granularities[]=segment`，非 `auto` 时附带 `language`、非空时附带 `prompt`，有密钥时附带 `Authorization: Bearer ...`，支持本地无鉴权 HTTP 服务如 Ollama / Faster-Whisper HTTP），取消时立即调用 `QNetworkReply::abort()`；`parseOpenAiResponse()` 支持 `segments[]`、`whisper.cpp` `transcription[]`、纯 `{"text":...}`（按音频时长回退单行）与 SRT 文本回退解析（均自动剥离 UTF-8 BOM 并忽略空文本段）。
    - **Backend B（Local CLI Engine，`AsrBackendMode::LocalCli`）**：通过 `QProcess` 进程隔离执行，提供 `whisper.cpp (whisper-cli)` 预设（`-m`、`-f`、`-oj`、`-of` 及可选 `-l`/`--prompt`/额外参数，解析 `transcription[]` 的 `offsets.from/to` 或 `timestamps`）与 `Custom CLI` 预设（`splitCommandArgs()` 保留 Windows 反斜杠与引号语义分词后逐 token 替换 `{audio}`、`{model}`、`{lang}`、`{out_json}`、`{out_srt}`、`{out_dir}`，依次尝试解析 `{out_json}`、`{out_srt}` 或 `stdout`）；实时流式输出 `stdout`/`stderr` 日志并提取进度百分比，取消时先 `terminate()` 并在超时（默认 `1000 ms`）后 `kill()`；通过 `completionEmitted_` 单次完成守卫隔离子进程 `FailedToStart`/`Crashed`/非零退出码而不影响主进程。
- **ViewModel、字幕写回、QML 面板与三语本地化（`AsrViewModel` + `AiAutoTimingDialog.qml`）**：
  - 新增 [asr_vm.h](../src/qt_ui/asr/asr_vm.h) / [asr_vm.cpp](../src/qt_ui/asr/asr_vm.cpp) 并接入 [main.cpp](../src/qt_ui/main.cpp)（`asrVM` 上下文属性、`Aegisub` 类型注册及 `DocumentViewModel::documentReloaded` 连接）：维护 `request_epoch_` / `active_epoch_` 代次守卫（文档重载、音频变更或 Undo 恢复时取消运行中任务并丢弃过期回调）；支持 `Append`（追加到脚本末尾）、`InsertAfterActive`（插入到活动行之后）与 `ReplaceSelection`（替换当前选中行）三种写回模式，支持选择当前脚本 `[V4+ Styles]` 中的目标样式（默认 `Default`），将段内换行规范为 `\N`、以 `agi::Time` 厘秒对齐并叠加 `offsetMs`，最终通过单次 `aegisub_qt::commit(file_, "AI Auto-Timing", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL)` 提交（单步 `Ctrl+Z` 完整撤销），同时选中新写入行并预览识别行数与耗时。
  - 新增 [AiAutoTimingDialog.qml](../src/qt_ui/AiAutoTimingDialog.qml) 并注册至 [resources.qrc](../src/qt_ui/resources.qrc)：遵循 Monet 浅/深色 Material 3 样式，包含 `Experimental` 徽章、顶部 `Cloud / Compatible API` / `Local CLI Engine` 双后端切换、无音频提示横幅与 `Start Recognition` 禁用态、API 密钥遮罩与显示切换、Local CLI 文件选择器与可折叠进程日志抽屉、共享选项（`Full Audio`/`Selection`、可编辑 `Language`、`Write Mode`、`Target Style`）、底部进度条与状态/错误文本及 `Start Recognition` / `Cancel` / `Close` 按钮，关闭弹窗时自动取消运行中任务。
  - [Main.qml](../src/qt_ui/Main.qml)、[hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc)、[hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc) 与 [translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp)：在 `Timing` 菜单接入 `AI Auto-Timing (Experimental)...`（`qt/time/ai_auto_timing`，将 `Timing` 菜单宽度调整为 `320`，主窗口关闭时自动取消运行中的 ASR 任务），并补齐 `en_US` / `zh_CN` / `zh_TW` 全部菜单项、对话框文本、状态/错误模板及 `AI Auto-Timing` 撤销描述翻译。
- **离线集成测试、构建与截图验证**：
  - 新增 [stage41_integration_test.cpp](../src/qt_ui/stage41_integration_test.cpp) 并接入 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage41-ai-auto-timing`，`--stage41`）：完整离线验证无音频禁用态与菜单入口、16 kHz 单声道 16-bit WAV 全量/选区导出与 `offsetMs` 及 RAII 临时目录回收、Win32 DPAPI 加解密与 `saveApiKey` 防明文落盘/擦除/损坏密文容错、回环 `QTcpServer` 验证 multipart 上传 / `Authorization` / `verbose_json` 与文本/SRT 解析 / HTTP `401`/`500` / `abort()` 取消、Python Mock CLI 脚本验证 `whisper.cpp` JSON / `CustomCli` `.srt` / 实时日志 / 崩溃（exit code 2）/ 挂起强杀取消、`Append`/`InsertAfterActive`/`ReplaceSelection` + `offsetMs` + `agi::Time` 对齐 + `AltStyle` + 单步 `Ctrl+Z` 完整撤销，以及 `en_US` / `zh_CN` / `zh_TW` 本地化与 8 态（`{api,cli}` × `{en_US,zh_CN}` × `{light,dark}`）无溢出/无截断/对比度 `>= 4.5` 自检。
  - 双轨构建 `ninja -C build` 与 Stage 41 离屏集成测试 `meson test -C build qt-stage41-ai-auto-timing -v` 已通过（`Ok: 1, Fail: 0`）；`AiAutoTimingDialog.qml` 8 张截图已保存至 `.build-tools/stage41/ai-auto-timing-{api,cli}-{en_US,zh_CN}-{light,dark}.png`。

## Stage 40B：全应用圆角与按钮形状规范统一（4 档圆角 Token + 共享弹窗/菜单/分组基组件）

基线：`feature` 分支（工作区保留前置 Stage 41 改动，Stage 40B 未提交）。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build` 与 `CON`。

- **建立全局 4 档圆角 Token（`ThemeViewModel`）**：
  - [theme_vm.h](../src/qt_ui/viewmodels/theme_vm.h)：新增只读常量属性 `radiusDialog: 12`（Modal 弹窗）、`radiusCard: 8`（分组卡片 / 列表容器 / 弹出菜单）、`radiusControl: 6`（全部常规按钮、输入框、下拉框、SpinBox、热键按钮），保留 `radiusSmall: 4`（工具栏小图标按钮悬浮底、微型标签/色块），并将旧 `radiusMedium` 别名收口返回 `radiusControl()`。
- **收敛 Qt Material 3 默认造型、消除 28px 手机风大圆角与全胶囊按钮**：
  - 新增并注册至 [resources.qrc](../src/qt_ui/resources.qrc) 的 4 个主题基础组件：
    - [ThemedDialog.qml](../src/qt_ui/ThemedDialog.qml)：统一 Modal `Dialog` 圆角为 `themeVM.radiusDialog`（`12`），`Material.elevation: 0`、`1 px` `outlineVariant` 边框、无 `PaddedRectangle` 遮挡标题栏及 `ThemedDialogButtonBox` 页脚。
    - [ThemedDialogButtonBox.qml](../src/qt_ui/ThemedDialogButtonBox.qml)：清除 Material `DialogButtonBox` 自带的 `28 px` `PaddedRectangle` 背景，以 [ToolDialogButton.qml](../src/qt_ui/ToolDialogButton.qml) 作为标准按钮委托，按 `AcceptRole`/`YesRole` 自动映射主按钮样式。
    - [ThemedMenu.qml](../src/qt_ui/ThemedMenu.qml)：统一弹出菜单背景圆角为 `themeVM.radiusCard`（`8`）与 `1 px` `outlineVariant` 边框。
    - [ThemedGroupBox.qml](../src/qt_ui/ThemedGroupBox.qml)：统一分组卡片圆角为 `themeVM.radiusCard`（`8`），使用 `surfaceContainerLow` 填充与 `1 px` 边框。
  - [ToolDialogButton.qml](../src/qt_ui/ToolDialogButton.qml)：统一按钮圆角为 `themeVM.radiusControl`（`6`）、浅/深主题主/次按钮对比度与悬浮/禁用态边框，同时支持 `highlighted`（兼容 `LuaDialog` 主按钮标记）及 `icon` 图标渲染（以 `Item` + `Row` 暴露 `text`/`color` 别名并规避 `RowLayout` polish loop）。
- **全量 QML 排查与收敛（36 处既有 QML + `AiAutoTimingDialog.qml` 改动 + 4 个新建组件）**：
  - 弹窗与对话框统一迁移至 `ThemedDialog` / `ThemedDialogButtonBox` / `ToolDialogButton` / `ThemedGroupBox` / `ThemedMenu`：`Main.qml`、`PasteOverDialog.qml`、`PreferencesWindow.qml`（含热键按钮、Scoped 标签与图标按钮悬浮底）、`StylesWindow.qml`、`SpellCheckerDialog.qml`、`TimingProcessorDialog.qml`、`StylingAssistantDialog.qml`、`AlignVideoDialog.qml`、`KanjiTimerDialog.qml`、`ResampleDialog.qml`、`ExportSubtitlesDialog.qml`、`ShiftTimesDialog.qml`、`SearchDialog.qml`、`SelectLinesDialog.qml`、`AttachmentsDialog.qml`、`FontsCollectorDialog.qml`、`DummyVideoDialog.qml`、`VideoDetailsDialog.qml`、`AutosaveDialog.qml`、`ColorPickerDialog.qml`、`AboutWindow.qml`、`LogWindow.qml`、`AutomationManagerDialog.qml`、`LuaDialog.qml`、`LuaForm.qml`、`LanguageDialog.qml`、`TrackPickerDialog.qml`、`AutomationProgressDialog.qml`、`BackgroundProgressDialog.qml`、`AutomationFileDialog.qml`、`AiAutoTimingDialog.qml`。
  - 控件与菜单细节统一：`EditBox.qml`、`SubtitleGrid.qml`、`FontFamilyComboBox.qml`、`ContentWidthMenu.qml`、`RecentMenu.qml`；全量排查确认无残留 `radius: height / 2` 全胶囊按钮与 `radiusMedium`。
- **视觉复验、双轨构建、全量回归与零 wx 审计**：
  - 已保存浅/深对比截图至 `.build-tools/stage40b/`（包含 `paste-over-{en,zh}-{light,dark}.png`、`select-lines-*`、`attachments-*`、`unsaved-{en_US,zh_CN}.png`、`hotkeys-{en_US,zh_CN}-{light,dark}.png`、`resample-{en_US,zh_CN}-{light,dark}.png`、`export-tf-*`、`styles-zh_CN-closed.png` 等），核验按钮 `6 px` 圆角矩形一致、弹窗 `12 px` / 卡片 `8 px` 圆角协调、无 28px 大圆角混用、无裁切且浅/深对比度清晰。
  - 双轨构建（`aegisub.exe`、`aegisub-qt.exe` 及全部 4 个 Qt 测试可执行文件）EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 "qt-*"` **38/38 PASS**；零 wx 审计 **173/173** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）；全部改动文件保持 LF 换行。

## Stage 40：`zh_TW` / `zh_CN` 菜单与动态 Undo/Redo 完整补译 + 按 `G` 提交后视频窗口防回跳/正确跳转

基线：Stage 39B 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build` 与 `CON`。

- **修复按 `G`（`audio/commit`）提交后及点选 `0 -> 0` 未打轴行时视频窗口回跳第 0 帧**：
  - 根因定位：原版 [video_controller.cpp](../src/video_controller.cpp) 的 `OnActiveLineChanged` 在切换活动行时调用 `JumpToTime(line->Start)`。Qt 侧 `AudioViewModel::advanceToNextLine()` 在推进到 `0 -> 0` 未打轴下一行时，先调用 `grid_model_->selectSingle(row + 1)` 同步触发 `SubtitleGridModel::activeRowChanged`，此时 `next->Start == 0`，`VideoViewModel::onActiveRowChanged()` 直接读取 `line->Start = 0` 将视频拉回 Frame 0；随后 `advanceToNextLine()` 才把音频选区预填为 `[prev.End, prev.End + Default Duration]`，但未通知 `VideoViewModel`。手动点选其他 `0 -> 0` 未打轴行时，`VideoViewModel::activeLineStartMs()` 同样无条件返回 `0` 导致回跳。
  - [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)：新增 `hasPendingTimingFor(const AssDialogue *line)` 与 `activeLineTimingPrimed()` 信号，在 `advanceToNextLine()` 预填未打轴行（`End == 0`）或按默认时长重置下一行时间后触发该信号。
  - [video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp)：连接 `activeLineTimingPrimed()` 至 `onAudioActiveLinePrimed()`；`activeLineStartMs()` 仅在当前行存在有效时间（`Start > 0 || End > 0`）时直接返回 `Start`，当行处于 `0 -> 0` 未打轴状态且 `audio_vm_->hasPendingTimingFor(line)` 为真时返回预填起始时间 `audio_vm_->activeStartMs()`，否则返回 `-1`（不拉回 Frame 0）。由此实现：推进到已有时间行时精准跳转至其 `Start`；推进到未打轴行时视频停在/跳至 `prev.End`；手动点选 `0 -> 0` 未打轴行时不回跳 Frame 0；原生 `0:00:00.00 -> 0:00:03.00` 有效行仍正常跳转 Frame 0。
- **系统补齐 `zh_TW`（及 `zh_CN`）顶层菜单与动态 Undo/Redo 本地化**：
  - [Main.qml](../src/qt_ui/Main.qml)：为 `undoMenuItem` / `redoMenuItem` 动态拼接补上 `i18n.t(undoVM.undoDescription)` / `i18n.t(undoVM.redoDescription)`，使繁/简中 `Undo Set line timing` / `Redo ...` 均显示本地化前缀与动作描述（如 `復原 設定行時間`、`重做 設定行時間`）。
  - [translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp)：将原仅覆盖 `zh_CN` 的内置 Qt 词条统一并入 `zh_CN || zh_TW` 分支，补齐用户反馈的全部 12 处 `zh_TW` 漏译（`Save Subtitles with Charset...`、`Undo`/`Redo`、`Open/Close/Clear all Folds`、`Reset Video Pan`、`Select Audio Track...`、`Use Dummy Audio`、`Play Line`、`Follow Playhead`、`Dark Mode`）、扫描 `Main.qml` 发现的其余菜单/弹窗缺漏（`Stripped Text`、`Fit`、`Log Window`、字符集与分辨率失配弹窗等），以及全部常见 `AssFile::Commit` 撤销描述的繁/简中译文。
- **回归测试、双轨构建、零 wx 审计与便携包**：
  - 新增 [stage40_integration_test.cpp](../src/qt_ui/stage40_integration_test.cpp) 并接入 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage40-sync-and-zh-tw`，`--stage40`），验证 `G` 推进至已打轴行、推进至 `0 -> 0` 未打轴行（停在 `13.00s`、不回跳 Frame 0）、手动点选 `0 -> 0` 行不回跳、原生 `0:00:00.00 -> 0:00:03.00` 行正常跳转 Frame 0、`audio/commit/default`，以及 `zh_TW` / `zh_CN` 全部顶层菜单及动态 Undo/Redo 零英文回退。
  - 双轨构建 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **37/37 PASS**；零 wx 审计 **166/166** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）；已刷新 Windows 便携包 `.build-tools/dist/aegisub-qt-portable/` 与 `aegisub-qt-portable.zip`。

## Stage 39B：修复点选无时间信息行时音频时间轴回跳 & 便携打包防低完整性标签回归

基线：Stage 39 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 或根 `meson.build`。

- **原版契约核对（`src/audio_display.cpp` / `src/audio_timing_dialogue.cpp` / `src/audio_box.cpp` / `src/base_grid.cpp`）**：
  - `AudioTimingControllerDialogue::Revert()` 调用 `TimeableLine::SetLine(new_line)`：当已有活动行且新行 `End <= 0`（如 `Start == 0 && End == 0`）时，仅更新内部指针而不重置 `marker1`/`marker2` 或触发 `AnnounceUpdatedPrimaryRange()`；`GetIdealVisibleTimeRange()` 与 `AudioDisplay::ScrollTimeRangeInView()` 不会在单选无时间行时将视口拉回 `0:00`。
- **点选未打轴行保持音频视口与播放头位置**：
  - [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)：`syncViewportAndPlayheadToActiveLine()` 在 `active_start_ms_ <= 0 && active_end_ms_ <= 0` 时直接返回，不再调用 `centerOnActiveLine()` 也不将 `playback_time_ms_` 重置为 `0`（避免无有效起始/结束时间的行把音频时间轴拉回开头）；已有有效时间区间（`End > Start` 或 `Start > 0`）的字幕行仍保持既有自动滚屏至可见区间与停靠播放头的行为不变。
  - [SubtitleGrid.qml](../src/qt_ui/SubtitleGrid.qml)：`onDoubleClicked` 同步仅在活动行具有有效时间（`activeEndMs > activeStartMs || activeStartMs > 0`）时调用 `audioVM.centerOnActiveLine()`。
- **便携打包低完整性标签检测与自动重置**：
  - [package_windows.py](../src/qt_ui/packaging/package_windows.py)：在 Windows 平台打包输出落盘后新增 `has_low_integrity_label()` 与 `ensure_medium_integrity()`，通过 `icacls` 检测输出 `aegisub-qt.exe` 是否继承 `Low Mandatory Level`（含 `S-1-16-4096` 与中英文标签）；若检测到则自动尝试执行 `icacls <dir> /setintegritylevel M /T /C /Q` 与 `icacls <dir> /setintegritylevel (OI)(CI)M /Q` 并复检，若因当前打包进程自身处于 Low IL 而未能提权则输出明确 `WARNING` 与修复命令并记录至 `.build-tools/stage28b/integrity-warning.log`。
- **回归测试、构建与零 wx 审计**：
  - 扩展 [stage37_integration_test.cpp](../src/qt_ui/stage37_integration_test.cpp)（第 6 节）：使用 65 秒静音 WAV 验证在 `followPlayhead` 开启与关闭两种状态下，将视口滚至 30s / 50s 后点选 `Start = 0, End = 0` 行时 `viewStartMs` 与 `playbackTimeMs` 均保持原处不回跳，点选 50s / 5s 有效时间行仍正常自动滚屏。
  - 双轨构建 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **36/36 PASS**；零 wx 审计 **165/165** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）；`package_windows.py` 打包（579 文件 / 74 PE / 73 DLL / 0 未解析 / 0 wx 导入）与完整性检测/重置逻辑验证通过。

## Stage 39：修复 `audio/commit` 自动跳转下一行与 `Audio/Next Line on Commit` 开关接入

基线：Stage 38 之后（保留工作区 Stage 38 未提交改动）。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/`、`meson.build` 与 `.github/workflows/ci.yml`。

- **原版契约对齐（`src/command/audio.cpp` / `src/audio_timing_dialogue.cpp` / `src/audio_timing_karaoke.cpp` / `src/command/grid.cpp`）**：
  - `Audio/Next Line on Commit` 默认值为 `true`（`default_config.json`）；
  - `audio/commit` 提交当前行后检查 `Audio/Next Line on Commit`：开启时推进到下一行，关闭时停留在当前行；对话模式下若当前已是末行则按 `grid/line/next/create` 新建下一行（`Start = prev.End`、`End = prev.End + Timing/Default Duration`、`Style = prev.Style`，单步 `COMMIT_DIAG_ADDREM` 可撤销），若下一行已存在且 `End == 0` 则仅预填音频选区为 `[prev.End, prev.End + Default Duration]` 而不污染撤销栈；卡拉 OK 模式下末行不新建行、切行后试听首音节。
- **ViewModel、热键与 UI 接入**：
  - [audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)：新增 `nextLineOnCommit`（`Audio/Next Line on Commit` 双向订阅与 `config.json` 持久化）、`commitTiming()`、`commitAndNext()`、`commitAndStay()`、更新 `commitDefaultAndNext()`，以及 `syncViewportAndPlayheadToActiveLine()`；[subtitle_grid_model.h](../src/qt_ui/viewmodels/subtitle_grid_model.h) / [subtitle_grid_model.cpp](../src/qt_ui/viewmodels/subtitle_grid_model.cpp) 为 `insertAfter()` 增加 `clampToFollowing` 参数以支持末行顺延新建；[karaoke_vm.h](../src/qt_ui/viewmodels/karaoke_vm.h) / [karaoke_vm.cpp](../src/qt_ui/viewmodels/karaoke_vm.cpp) 新增 `advanceToNextLine()`；[preferences_vm.cpp](../src/qt_ui/viewmodels/preferences_vm.cpp) 将 `Audio/Next Line on Commit` 纳入配置白名单。
  - [hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc) / [hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc)：放开 `audio/commit` 对对话模式的支持（`audioVM.hasAudio() && gridModel.activeRow() >= 0`），并补齐 `audio/commit/next`、`audio/commit/stay` 与 `audio/opt/autonext`。
  - [AudioPanel.qml](../src/qt_ui/AudioPanel.qml)：在音频传输栏新增 `audioAutoNextToggle`（复用官方 Material Symbols [skip_next.svg](../src/qt_ui/icons/skip_next.svg)），双向绑定 `audioVM.nextLineOnCommit`。
- **测试、构建与零 wx 审计**：
  - 扩展 [stage37_integration_test.cpp](../src/qt_ui/stage37_integration_test.cpp)（第 5 节）覆盖默认开启下 `G`/`KP_Enter` 热键提交与跳转、Grid/EditBox/音频选区/视频帧联动、末行新建与单步撤销、未定时行（`End == 0`）无脏状态预填、关闭后停留当前行、`audio/commit/next` / `audio/commit/stay` 与 `audio/opt/autonext` `config.json` 持久化；同步更新 [stage25_integration_test.cpp](../src/qt_ui/stage25_integration_test.cpp) 以匹配 `Medusa` 下 `KP_Enter` 执行 `audio/commit` 并按默认 `Audio/Next Line on Commit = true` 跳行的原版行为。
  - 双轨构建 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **36/36 PASS**；零 wx 审计 **165/165** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入（`ZERO-WX AUDIT: PASS`）。

## Stage 38：Qt 6 构建优雅跳过 + 修复 GitHub Actions CI + 自动产出 Windows Qt 6 便携版 ZIP Artifact

基线：Stage 37 之后。修改严格限定 [src/qt_ui/meson.build](../src/qt_ui/meson.build)、[src/qt_ui/packaging/package_windows.py](../src/qt_ui/packaging/package_windows.py)、[.github/workflows/ci.yml](../.github/workflows/ci.yml) 与本文件；未改原版 `src/`、`libaegisub/`、根 `meson.build` 与 `meson_options.txt`。

- **`src/qt_ui/meson.build` 优雅跳过**：
  - 顶部检测 `host_machine.system() != 'windows'`，非 Windows 平台输出提示并通过 `subdir_done()` 优雅跳过；
  - 将 `qt6_dep`（`Core`/`Gui`/`Qml`/`Quick`/`Svg`）改为 `required: false`，未探测到 Qt 6 时输出提示并 `subdir_done()` 跳过；
  - 将 `qt_test_dep`（`Test`）改为 `required: false`，仅在探测到 `Test` 模块时声明 4 个 Qt 测试可执行目标并注册 36 项 `qt-*` 测试。
- **`.github/workflows/ci.yml` 修复与新增 `Windows Qt6 Portable` Job**：
  - 修复原版 `build` Job：注入 `CMAKE_POLICY_VERSION_MINIMUM: "3.5"`（兼容 CMake 4.x 与 wxWidgets 3.1.4）、将 Windows MSVC（两路）与 Ubuntu AppImage 的 `-Dbestsource=enabled` 改为 `-Dbestsource=disabled`（规避 Bitbucket `libp2p` 子模块认证失败）、将 `macos-13` 更新为 `macos-14`；
  - 新增独立 Job `windows-qt6-portable`（`Windows Qt6 Portable`，`windows-latest`）：使用 `jurplel/install-qt-action@v4` 安装 Qt `6.6.3`（`host: windows`、`target: desktop`、`arch: win64_msvc2019_64`）、`ilammy/msvc-dev-cmd@v1` 配置 MSVC x64、`ninja` 与 `gettext`、校验 Qt 模块与 `qt_zh_CN.qm` 并配置 `CMAKE_PREFIX_PATH` / `CMAKE_POLICY_VERSION_MINIMUM=3.5`、以 `-Davisynth=disabled -Dbestsource=disabled -Dvapoursynth=disabled` 配置 Meson（校验已注册 36 项 `qt-*` 测试）、编译 `aegisub-qt.exe` + 4 个 Qt 测试可执行目标 + `aegisub-gmo`、配置离屏环境（`QT_QPA_PLATFORM=offscreen`、`QT_QUICK_BACKEND=software`、`QT_PLUGIN_PATH`、`QML_IMPORT_PATH`、`QML2_IMPORT_PATH`、`QT_QPA_FONTDIR=C:/Windows/Fonts`）运行 `meson test -C build --no-rebuild -j1 'qt-*'`、调用 `package_windows.py --zip-out build/aegisub-qt-portable.zip` 生成便携目录与校验和并通过 `actions/upload-artifact@v4` 上传 `aegisub-qt-portable.zip` 与 `aegisub-qt-portable.zip.sha256`。
- **`src/qt_ui/packaging/package_windows.py` CI 适配**：
  - `toolchain()` 优先读取 `VCToolsInstallDir` / `PATH`（定位 `dumpbin.exe`）与 `VCToolsRedistDir`（定位 x64 `Microsoft.VC*.CRT`），缺失时再回退 `vswhere`（兼容不同 VS 版本与 GitHub runner）；
  - 新增可选 `--zip-out` 参数：打包 `aegisub-qt-portable/` 目录为 ZIP 并生成同名 `.sha256` 校验文件。
- **本机验证结果**：
  - `.github/workflows/ci.yml` 经 Python `yaml.safe_load` 校验语法合法（`YAML valid: True`）；4 个修改文件全部为纯 LF 换行符；
  - `.build-tools\reconfigure.bat` EXIT 0，确认注册全部 **36/36** 项 `qt-*` 测试；Qt 单目标与全量双轨构建均 EXIT 0；
  - 全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **36/36 PASS**；
  - 零 wx 审计（[audit_wx.py](../.build-tools/stage37/audit_wx.py)）**165/165** Qt TU、0 wx 头/宏/PCH、`0/8` `libwx*.a`、`5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）；
  - 本机实跑 `package_windows.py --qt-dir .build-tools\qt6\6.6.3\msvc2019_64 --build-dir build --zip-out .build-tools\dist\aegisub-qt-portable.zip` EXIT 0：579 文件 / 74 PE / 73 DLL / 0 未解析 / 0 wx 导入，生成 `aegisub-qt-portable.zip`（60,934,356 字节）及 `.sha256`（`3e6e40d8dd41868d50ec5b7ab7727d754fda12901d0e5a40c9b3bfda78385a42`），并单独验证 `VCToolsRedistDir` 自动定位路径通过。

## Stage 37：卡拉 OK 进阶闭环（`edit/line/split/by_karaoke` + `Audio/Auto/Commit` + `Kanji Timer`）

基线：Stage 36B 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **`edit/line/split/by_karaoke`（按卡拉 OK 音节拆分行）**：
  - [subtitle_grid_model.h](../src/qt_ui/viewmodels/subtitle_grid_model.h) / [subtitle_grid_model.cpp](../src/qt_ui/viewmodels/subtitle_grid_model.cpp) 新增 `splitSelectedRowsByKaraoke()`：复用 `AssKaraoke::SetLine()` 与 `Syllable::GetText(false)`，按每个音节计算独立 `Start` / `End`、保留行首与音节内非卡拉 OK 覆写标签、以单次 `AssFile::Commit(..., COMMIT_DIAG_ADDREM | COMMIT_DIAG_FULL)` 提交（一步 Ctrl+Z 撤销），并将选区更新为拆分出的全部新行。
  - 在 [Main.qml](../src/qt_ui/Main.qml) 顶层 `Subtitle` 菜单、`recombine` 之后按原版 `default_menu.json` 顺序接入 `Split Lines (by karaoke)`，并在 [hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc)、[hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc) 与 [stage15b_integration_test.cpp](../src/qt_ui/stage15b_integration_test.cpp) 注册/校验本地化与快捷键。
- **`Audio/Auto/Commit`（音频自动提交开关）**：
  - [preferences_vm.cpp](../src/qt_ui/viewmodels/preferences_vm.cpp) 将 `Audio/Auto/Commit` 纳入通用设置持久化、`config.json` 与恢复默认；[audio_vm.h](../src/qt_ui/viewmodels/audio_vm.h) / [audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)、[karaoke_vm.h](../src/qt_ui/viewmodels/karaoke_vm.h) / [karaoke_vm.cpp](../src/qt_ui/viewmodels/karaoke_vm.cpp) 与 [audio_waveform_item.cpp](../src/qt_ui/audio_waveform_item.cpp) 接入真实消费者：开启时拖拽音频起止边界或卡拉 OK 音节边界实时使用固定 Undo coalesce ID 提交文档（松手定稿后生成单步撤销），关闭时保留手动/松手提交与草稿模式语义。
  - [AudioPanel.qml](../src/qt_ui/AudioPanel.qml) 音频传输栏新增 `audioAutoCommitToggle`（官方 Material Symbols `autorenew.svg`），并在 [hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc) / [hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc) 注册 `audio/opt/autocommit`。
- **`Kanji Timer`（`tool/time/kanji`，主工具栏 28/28 = 100%）**：
  - 新增 [kanji_timer_vm.h](../src/qt_ui/viewmodels/kanji_timer_vm.h) / [kanji_timer_vm.cpp](../src/qt_ui/viewmodels/kanji_timer_vm.cpp) 与 [KanjiTimerDialog.qml](../src/qt_ui/KanjiTimerDialog.qml)（对齐 `src/dialog_kara_timing_copy.cpp`）：支持 Source/Destination Style 配对、`AssKaraoke` 源音节与 Unicode 字素簇（`boost::locale::boundary`）切分、`agi::auto_match_karaoke` 汉字插值（持久化 `Tool/Kanji Timer/Interpolation`）、手动增减源/目标选区长度（键盘 `Up`/`Down`/`Left`/`Right`/`Enter`/`Backspace`）、`Link` / `Unlink` / `Skip Source Line` / `Skip Dest Line` / `Go Back a Line` / `Accept Line`、保留目标行样式与 `\k`/`\kf`/`\ko` 标签风格，以及点击 `OK` 单次批量提交与一步撤销。
  - 下载官方 Google Material Symbols Outlined 24px（上游 commit `10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`）[lyrics.svg](../src/qt_ui/icons/lyrics.svg) 与 [autorenew.svg](../src/qt_ui/icons/autorenew.svg)，注册至 [resources.qrc](../src/qt_ui/resources.qrc) 与 [src/qt_ui/icons/README.md](../src/qt_ui/icons/README.md)；在 [Main.qml](../src/qt_ui/Main.qml) `Timing` 菜单、[MainToolbar.qml](../src/qt_ui/MainToolbar.qml)、[main.cpp](../src/qt_ui/main.cpp)、[translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp) 与 [stage33_integration_test.cpp](../src/qt_ui/stage33_integration_test.cpp) 接入 `tool/time/kanji`，主工具栏达成 **28/28 = 100%**，顶层菜单达 **115/119**。
- **测试、构建、视觉自检与零 wx 审计**：
  - 新增 [stage37_integration_test.cpp](../src/qt_ui/stage37_integration_test.cpp) 并注册到 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage37-kanji-karaoke`，`--stage37`），覆盖 `edit/line/split/by_karaoke`、`Audio/Auto/Commit`（开关差异 + `config.json` 持久化）、`Kanji Timer`（配对/插值/手动调整/跳过/回退/批量提交与一步 Undo）及主工具栏 `28/28` 零断链渲染；产出 `kanji-timer-{en_US,zh_CN}-{light,dark}.png` 4 张截图（[.build-tools/stage37/](../.build-tools/stage37/)）自检排版清晰、无截断与高对比度。
  - Qt 单目标与全量双轨构建均 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **36/36 PASS**（[qt-tests.log](../.build-tools/stage37/qt-tests.log)）；全量零 wx 审计（[wx-audit.log](../.build-tools/stage37/wx-audit.log)）覆盖 **165/165** 个 Qt 编译单元与有效依赖记录、wx 头/宏/PCH、`0/8` `libwx*.a` 及 `5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）。

## Stage 36B：Automation 4 缺失 Lua API 补全

基线：Stage 36A 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **`aegisub.clipboard` / `aegisub.__init_clipboard`**：
  - [lua_runtime.cpp](../src/qt_ui/automation/lua_runtime.cpp) 新增 `clipboardInit`、`clipboardGet`、`clipboardSet`，通过 `Host::onGui` 安全封送至 GUI 线程调用 `QGuiApplication::clipboard()`，支持 UTF-8 多字节文本与空剪贴板返回 `nil`，同时兼容 `require 'aegisub.clipboard'`（`automation/include/aegisub/clipboard.lua` 调用 `aegisub.__init_clipboard()`）与 `aegisub.clipboard.{get,set}` 直接访问。
- **`aegisub.get_frame()` / `aegisub.get_frame(frame, withSubtitles)`**：
  - [lua_runtime.h](../src/qt_ui/automation/lua_runtime.h) / [lua_runtime.cpp](../src/qt_ui/automation/lua_runtime.cpp)、[video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp) 与 [automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 替换 `noValue` 占位：无参调用在已加载视频时返回当前整型帧号（未加载时返回 `nil`），传帧号参数时在 GUI 线程解码并返回完整 `VideoFrame` userdata（`width`/`height`/`getPixel`/`getPixelFormatted`/`data`/`__gc`）。
- **`aegisub.get_audio_selection()`**：
  - `Host::audioSelection` 与 `LuaScript::State::getAudioSelection` 在音频已加载且存在有效活动行选区（`activeRow >= 0` 且 `end_ms > start_ms`）时返回 `(start_ms, end_ms)` 两个整数，否则返回 `nil`。
- **`aegisub.gui.*`（`get_cursor`、`set_cursor`、`get_selection`、`set_selection`、`is_modified`）**：
  - 对齐原版 `src/auto4_lua.cpp` 与 `automation/v4-docs/gui.txt` 契约：全部索引为 **1-based UTF-8 字节偏移**，支持宏运行期暂存（`stagedTextSelection`，含 `end < start` 反向选区与读回最新暂存值），仅在宏成功提交字幕与网格选区后才应用于 EditBox，失败或取消时自动丢弃。
  - [edit_box_vm.h](../src/qt_ui/viewmodels/edit_box_vm.h) / [edit_box_vm.cpp](../src/qt_ui/viewmodels/edit_box_vm.cpp) 与 [EditBox.qml](../src/qt_ui/EditBox.qml) 同步 `editorSelectionStart`/`editorSelectionEnd` 并通过 `utf16ToByteOffset`/`byteOffsetToUtf16`（含 UTF-8 续字节边界回退对齐与代理对安全处理）实现多字节中文与 QML `TextArea` UTF-16 索引双向换算；[automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 通过 `Host::onGui` 将 `get_cursor`、`get_selection`、`is_modified` 同步封送到 GUI 线程执行，在 [main.cpp](../src/qt_ui/main.cpp) 传入 `&editBoxVM`。
- **`aegisub.set_status_text(text)`**：
  - [automation_job.h](../src/qt_ui/automation/automation_job.h)、[automation_vm.h](../src/qt_ui/automation/automation_vm.h) / [automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 与 [Main.qml](../src/qt_ui/Main.qml) 为宏运行期（同步更新 `progressTask`、`statusText` 与日志）及加载/空闲/宏结束后接入主窗口底部状态栏 `mainStatusTextLabel` 与 10 秒单次清除定时器（对齐原版 `FrameMain::StatusTimeout(..., 10000)`，传空串立即清除）。
- **测试、构建与零 wx 审计**：
  - 新增 [stage36b_integration_test.cpp](../src/qt_ui/stage36b_integration_test.cpp) 并注册到 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage36b-automation-api`，`--stage36b`），通过真实执行的 Lua 宏工作线程脚本自动化验证上述 5 组 API（含中文 UTF-8 与空值剪贴板、无视频/Dummy 视频跳转帧与 `VideoFrame`、无音频/Dummy 音频选区与边界、`aegisub.gui.*` 混排多字节换算/反向选区/脏状态/失败回滚、`set_status_text` 进度框+主状态栏+日志联动，以及跨线程/QML 零警告断言）。
  - Qt 单目标与全量双轨构建（[qt-build.log](../.build-tools/stage36b/qt-build.log)、[full-build.log](../.build-tools/stage36b/full-build.log)）均 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **35/35 PASS**（[qt-tests.log](../.build-tools/stage36b/qt-tests.log)）；全量零 wx 审计（[wx-audit.log](../.build-tools/stage36b/wx-audit.log)）覆盖 **162/162** 个 Qt 编译单元与有效依赖记录、wx 头/宏/PCH、`0/8` `libwx*.a` 及 `5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）。

## Stage 36A：SubtitleGridModel 局部增量更新、鼠标左键拖拽多选与表头点击排序

基线：Stage 35B 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **`SubtitleGridModel` 局部增量更新**：
  - [subtitle_grid_model.h](../src/qt_ui/viewmodels/subtitle_grid_model.h) / [subtitle_grid_model.cpp](../src/qt_ui/viewmodels/subtitle_grid_model.cpp)：新增 `CachedRow` 行快照与 `syncIncrementalStructureAndFolds()` / `syncIncrementalContent()` / `emitDataChangedForVisibleRows()`，在单行或连续区间文本/时间/元数据提交（含 `single_line == nullptr` 的批量编辑）、行插入/复制/删除/合并/拆分、Folds 展开/收起及 `UndoManager::restored()` 时按旧/新可见行索引精准发射 `beginRemoveRows`/`endRemoveRows`、`beginInsertRows`/`endInsertRows` 与局部 `dataChanged`（消除常规操作的全量 `beginResetModel()`，仅在整文档 `refresh()`/`COMMIT_NEW` 或 `COMMIT_ORDER` 排序重排时回退重置）；`applySelection()` 改用选区对称差集发射局部 `SelectedRole` `dataChanged`。
  - 新增 `gridStructureUpdated()` 信号并接入 [edit_box_vm.cpp](../src/qt_ui/viewmodels/edit_box_vm.cpp)、[audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp)、[karaoke_vm.cpp](../src/qt_ui/viewmodels/karaoke_vm.cpp)、[visual_tools_vm.cpp](../src/qt_ui/viewmodels/visual_tools_vm.cpp) 与 [automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp)，确保在无 `modelReset` 的增量结构更新与撤销恢复后仍同步刷新 EditBox、音频起止、卡拉 OK 草稿、视觉工具覆盖层与自动化状态。
  - [SubtitleGrid.qml](../src/qt_ui/SubtitleGrid.qml) 在 `onDocumentAboutToReload()` / `onDocumentReloaded()` 间暂时禁用 `reuseItems` 以清理上一文档的复用池绑定，防止跨文档复用保留旧 `docRow` 绑定；同文档增量更新保留 `reuseItems: true` 与当前滚动位置。
- **鼠标左键拖拽多行选择与双击跳转（对齐 `src/base_grid.cpp`）**：
  - `SubtitleGridModel` 新增 `isRowSelected()`、`beginDragSelection()`、`updateDragSelection()` 与 `endDragSelection()`，在拖拽期间维持锚点与 `[anchor, hoverRow]` 闭区间（跨折叠行同步选中隐藏行），并保留 `Ctrl`+点击/拖动追加反选与 `Shift`+点击/`Shift+↑/↓` 原有锚点语义。
  - [SubtitleGrid.qml](../src/qt_ui/SubtitleGrid.qml) 在 `ListView` 上接入统一 `gridMouseArea`（`preventStealing: true`）与 `autoScrollTimer`：普通左键拖动跨行扫选、顶/底边缘平滑自动滚动，松手/取消/隐藏/清表可靠停止定时器；按下命中 `foldMarker` 时透传给折叠按钮，右键上下文菜单保留既有不破坏多选的弹出语义，左键双击（无修饰键）触发 `seekToActiveLine()` / `centerOnActiveLine()` 跳转视频与音频。
- **表头点击排序（对齐 `src/command/grid.cpp`）**：
  - `SubtitleGridModel` 新增 `lastSortField` 属性与 `lastSortFieldChanged()` 信号（`sortAllLines()` 更新并在文档重载/非排序提交/撤销时复位）；[SubtitleGrid.qml](../src/qt_ui/SubtitleGrid.qml) 抽象 `SortableHeaderCell` 为 `Start`、`End`、`Layer`、`Style`、`Actor`、`Effect`、`Text` 接入点击排序与高亮/下划线/Tooltip 反馈（保持表头紧凑高度与列宽），`#` 与 `CPS` 点击无副作用，单次 `COMMIT_ORDER` 提交可一步 `Ctrl+Z` 完整还原。
- **测试、构建与零 wx 审计**：
  - 新增 [stage36a_integration_test.cpp](../src/qt_ui/stage36a_integration_test.cpp) 并注册到 [main.cpp](../src/qt_ui/main.cpp) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage36a-grid-incremental-drag-sort`，`--stage36a`），覆盖 2200 行脚本的 `QSignalSpy`（`modelReset == 0`、精准 `rowsInserted`/`rowsRemoved`/`dataChanged`、折叠与长列表滚动不漂移）、鼠标左键跨折叠拖拽扫选/反向收缩/`Ctrl`/`Shift`/边缘自动滚动与定时器停止/折叠按钮/右键/双击，以及全部 7 个可排序列头排序与一步 `Ctrl+Z` 还原。
  - Qt 单目标与全量双轨构建（[qt-build.log](../.build-tools/stage36a/qt-build.log)、[full-build.log](../.build-tools/stage36a/full-build.log)）均 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **34/34 PASS**（[qt-tests.log](../.build-tools/stage36a/qt-tests.log)）；全量零 wx 审计（[wx-audit.log](../.build-tools/stage36a/wx-audit.log)）覆盖 **161/161** 个 Qt 编译单元与有效依赖记录、wx 头/宏/PCH、`0/8` `libwx*.a` 及 `5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）。

## Stage 35B：Transform Framerate 导出滤镜、Resample 完整对齐与失配弹窗策略记忆

基线：Stage 35A 之后。修改严格限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **`Transform Framerate` 导出滤镜（对齐 `src/export_framerate.cpp`）**：
  - [video_bridge.h](../src/qt_ui/video_bridge.h) / [video_bridge.cpp](../src/qt_ui/video_bridge.cpp) 与 [video_vm.h](../src/qt_ui/viewmodels/video_vm.h) / [video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp) 新增 `ProviderFramerateSnapshot()`、`providerFramerateSnapshot()` 与 `effectiveFramerateSnapshot()`，将视频原生帧率与生效时间码（含外部 VFR 文件）暴露给导出流程。
  - [automation_vm.h](../src/qt_ui/automation/automation_vm.h) / [automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 在 `exportFilters()` 中接入内置 `Transform Framerate`（`id = -2`，优先级 `1000`，与 `Fix Styles` 并列），扩展 `exportSubtitles()` 可选 `builtinOptions` 参数并在工作线程对字幕副本执行原版 `ConvertTime`、`TransformTimeTags`（`\move` / `\t` / `\fad` / `\fade` / `\k` 等相对时间与卡拉 OK 音节）及 `Reverse` 换算，不污染活动文档。
  - [ExportSubtitlesDialog.qml](../src/qt_ui/ExportSubtitlesDialog.qml) 在勾选 `Transform Framerate` 后于下方展开零 wx 参数卡片（Input framerate + `From video`、Output `Variable`/`Constant:`、Reverse transformation），并以 `Material.elevation: 0` + 显式背景保证软件渲染下完全不透明；同步更新 [stage16b_integration_test.cpp](../src/qt_ui/stage16b_integration_test.cpp) `Select All` 后的内置滤镜预期（`[-2,-1]`）。
- **`Resample Resolution` 完整对齐（对齐 `src/dialog_resample.cpp` & `src/resolution_resampler.cpp`）**：
  - [ass_isolate_source.py](../src/qt_ui/ass_isolate_source.py) 与 [src/qt_ui/meson.build](../src/qt_ui/meson.build) 将原版 `src/resolution_resampler.cpp` 零 wx 隔离编译进 `ass_qt_core`（替换 `utils.h` 与 `<wx/intl.h>`，通过 `commit_bridge.h` 提交 `COMMIT_SCRIPTINFO | COMMIT_STYLES | COMMIT_DIAG_FULL`）。
  - [resample_vm.h](../src/qt_ui/viewmodels/resample_vm.h) / [resample_vm.cpp](../src/qt_ui/viewmodels/resample_vm.cpp) 与 [ResampleDialog.qml](../src/qt_ui/ResampleDialog.qml) 完整接入 Source 分辨率覆盖（含 `From script`）、Destination 分辨率（含 `From video`）、4 种宽高比策略（Stretch / Add borders / Remove borders / Manual）、四边独立 Margin（Top/Bottom/Left/Right + `Symmetrical` 开关）及 9 种 YCbCr 色彩矩阵转换（`None`–`PC.240M`），单步提交可由一次 `Ctrl+Z` 完整撤销。
- **分辨率失配弹窗策略选择与记忆（对齐 `src/dialog_video_properties.cpp`）**：
  - `VideoViewModel` 新增 `lastResolutionMismatchChoice()`、`setLastResolutionMismatchChoice()` 与 `resampleScriptToVideo(int arMode = 0)`，持久化 `Video/Last Script Resolution Mismatch Choice` 并在 `Always resample`（mode 3）交互打开且宽高比变化时落回弹窗询问。
  - [Main.qml](../src/qt_ui/Main.qml) 升级 `resolutionMismatchDialog`：宽高比变化时提供 4 项策略（Set to video resolution / Stretch / Add borders / Remove borders），等比失配时仅显示前 2 项并将记忆选项钳位至有效范围；取消不覆写记忆值；[translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp) 补齐 `Top` / `Bottom` 与校验错误提示的简/繁中翻译。
- **测试、视觉复验与零 wx 审计**：
  - 新增 [stage35b_integration_test.cpp](../src/qt_ui/stage35b_integration_test.cpp) 并注册到 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage35b-export-resample-mismatch`，`--stage35b`），覆盖 `Transform Framerate`（CFR/Reverse/VFR/UI/文档隔离）、`Resample Resolution`（4 种 AR 策略/四边独立边距/Source 覆盖/YCbCr 转换/单步 Undo）及 `resolutionMismatchDialog`（4 策略与记忆持久化）。
  - Qt 单目标与全量双轨构建（[qt-build.log](../.build-tools/stage35b/qt-build.log)、[full-build.log](../.build-tools/stage35b/full-build.log)）均 EXIT 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **33/33 PASS**（[qt-tests.log](../.build-tools/stage35b/qt-tests.log)）；全量零 wx 审计（[wx-audit.log](../.build-tools/stage35b/wx-audit.log)）覆盖 **160/160** 个 Qt 编译单元与有效依赖记录、wx 头/宏/PCH、`0/8` `libwx*.a` 及 `5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）；8 张对话框截图（`ExportSubtitlesDialog` 展开 `Transform Framerate` 与 `ResampleDialog`，EN/zh_CN × Light/Dark，存放在 `.build-tools/stage35b/`）人工视觉复验不透明、无重叠无截断、对比度清晰。

## Stage 35A：文件拖放打开、命令行多文件分派、顶层菜单补挂与 EditBox 排版快捷栏

基线：Stage 34B 之后。修改严格限定 `src/qt_ui/`、[docs/qt6-frontend.md](qt6-frontend.md) 与 [preferences-parity.md](preferences-parity.md)；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **文件拖放打开（`DropArea`）与命令行多文件分派**：
  - [document_vm.h](../src/qt_ui/viewmodels/document_vm.h) / [document_vm.cpp](../src/qt_ui/viewmodels/document_vm.cpp)：新增 `hasLocalFileUrls()`、`classifyDroppedUrls()`、`classifyLocalPaths()` 与 `parseCommandLineFiles()`，按原版 `Project::LoadList` 扩展名分类规则识别本地单/多文件（含中文/Unicode 路径）：字幕（`.ass`/`.ssa`/`.srt` 等）、视频（`.mkv`/`.mp4`/`.avi`/`.mov`/`.webm`/`.ts`/`.flv` 等）、纯音频（`.wav`/`.flac`/`.mp3`/`.m4a`/`.aac`/`.ogg`/`.opus` 等）、`.txt`/`.log` 时间码/关键帧头识别（并忽略未知扩展名）。
  - [Main.qml](../src/qt_ui/Main.qml)：挂载覆盖主工作区的 `DropArea`（`workspaceDropArea`）及 Monet 拖放提示遮罩（`workspaceDropOverlay`），经 `openDroppedBatch()` / `applyDroppedBatch()` 将字幕打开接入 Dirty Guard（`unsavedDialog`），并支持字幕 + 视频/音频/时间码/关键帧同批加载。
  - [main.cpp](../src/qt_ui/main.cpp)：在保留 `--video` / `--audio` 显式参数的前提下，接入 `DocumentViewModel::parseCommandLineFiles()` 分派多个位置文件路径。
- **补挂 `Main.qml` 顶层菜单（113/119）**：
  - 对照 `src/libresrc/default_menu.json`，在 `Main.qml` 的 `Subtitle → Join Lines` 子菜单补挂 `joinAsKaraokeMenuItem`（`edit/line/join/as_karaoke`），在 `Subtitle` 主菜单补挂 `recombineLinesMenuItem`（`edit/line/recombine`），并在 [translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp) 补齐 `As Karaoke`、`Recombine Lines` 与新增提示文案的简/繁中本地化（同步更新 [stage15b_integration_test.cpp](../src/qt_ui/stage15b_integration_test.cpp) 菜单期望列表）。
- **EditBox 排版快捷按钮栏（对齐 `src/subs_edit_box.cpp` / `src/command/edit.cpp`）**：
  - [edit_box_vm.h](../src/qt_ui/viewmodels/edit_box_vm.h) / [edit_box_vm.cpp](../src/qt_ui/viewmodels/edit_box_vm.cpp)：新增 `formattingRevision`、`formattingStateAt()`、`toggleFormattingTag()`、`applyFontTags()`、`setColorTag()` 与 `textFormattingApplied` 信号；实现与原版一致的 `{}` 覆写块解析、选区/光标处 `\b`/`\i`/`\u`/`\s` 插入/反转/闭合标签恢复、`\fn`/`\fs` 写入及 `\1c`–`\4c`（含 alpha）单步撤销更新，同时保留 `Alt+1..4`（`insertColorTag()`）即时路径兼容。
  - [EditBox.qml](../src/qt_ui/EditBox.qml)：在编辑框上方增加紧凑排版栏 `editBoxFormattingBar`（复用既有 Material Symbols SVG `format_bold.svg`、`format_italic.svg`、`format_underlined.svg`、`format_strikethrough.svg`、`font_download.svg` 及 `FontFamilyComboBox` 字体选择弹窗 `editBoxFontDialog`、共享 `ColorPickerDialog.qml` 颜色按钮 `1c`–`4c`，字符计数 `editBoxCharacterCount` 右对齐同行），按钮使用 `focusPolicy: Qt.NoFocus` 保持文本选区；`EditBox` 保持 `185px` 默认高度以兼顾 880px 窄宽布局与视频工作区垂直拆分空间。
- **文档同步清理与验证**：
  - 已清理本文 §6 / §6.1 及 [preferences-parity.md](preferences-parity.md) §3 / §4 / §5.4 过时限制与旧统计数字（同步为 `HAVE 123 / NA 34`、顶层菜单 `113/119`、Stage 31C-1/2/3/4 与 33/34/35A 完成状态）。
  - 新增 [stage35a_integration_test.cpp](../src/qt_ui/stage35a_integration_test.cpp) 并注册到 [src/qt_ui/meson.build](../src/qt_ui/meson.build)（`qt-stage35a-drop-menu-editbox`，`--stage35a`）；同步加固 [stage20_integration_test.cpp](../src/qt_ui/stage20_integration_test.cpp) 右键菜单关闭过渡等待（`qWaitFor`）。
  - **构建与回归结果**：Qt 单目标与全量双轨构建（[qt-build.log](../.build-tools/stage35a/qt-build.log)、[full-build.log](../.build-tools/stage35a/full-build.log)）均 EXIT 0；全量离屏 Qt 测试 `meson test -C build --no-rebuild -j1 'qt-*'` **32/32 PASS**（[qt-tests.log](../.build-tools/stage35a/qt-tests.log)）；全量零 wx 审计（[wx-audit.log](../.build-tools/stage35a/wx-audit.log)）覆盖 **158/158** 个 Qt 编译单元与有效依赖记录、wx 头/宏/PCH、`0/8` `libwx*.a` 及 `5/5` Qt PE 零 wx 导入均通过（`ZERO-WX AUDIT: PASS`）；6 张 EditBox 截图（EN/zh_CN × Light/Dark + 880px 窄宽，存放在 `.build-tools/stage35a/`）视觉复验无裁切溢出，对比度达标（`>= 7.0` 断言通过）。

## Stage 34B：修复便携版 Windows 原生双标题栏问题

基线：`feature@06a9ea17c`（Stage 34 之后）。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **根因定位**：`engine.load("qrc:/Main.qml")` 期间 `Main.qml` 触发 `PlatformSurfaceCreated` / `Show`，此时 `WindowsFramelessHelper::eventFilter` 虽已调用 `applyFramelessToWindow(win)` 置位 `styledHwnd_` 并触发 `SetWindowPos(..., SWP_FRAMECHANGED)`，但 `mainWindow_` 尚为 `nullptr`（直至 `attachMainWindow()` 才赋值），导致 `NativeFilter::nativeEventFilter` 放行了 `WM_NCCALCSIZE`（`DefWindowProc` 保留了原生标题栏）；随后的 `attachMainWindow()` 因 `styledHwnd_` 已缓存而跳过 `SWP_FRAMECHANGED` 重算，且 `stage34` 仅用 `QQuickWindow::grabWindow()`（只抓客户区）未覆盖非客户区。
- **修复与硬化**：
  - [windows_frameless_helper.cpp](../src/qt_ui/windows_frameless_helper.cpp)：在 `eventFilter` 命中 `objectName == "mainWindow"` 时立即回填 `mainWindow_`，在 `applyFramelessToWindow()` 中增加非最大化态 `clientOrigin.y - wr.top > 1` 与所需 `GWL_STYLE` 校验（若仍存在原生顶部边框则强制重新执行 `SetWindowPos(..., SWP_FRAMECHANGED)`），并将 `WM_NCCALCSIZE` 对 `wParam == FALSE` 一并截获返回 `0`；`DwmExtendFrameIntoClientArea` 使用 `{0, 0, 1, 0}` 维持 Win11 圆角与阴影。
  - [stage34_integration_test.cpp](../src/qt_ui/stage34_integration_test.cpp)：新增 Win32 几何硬断言（`GetWindowRect` + `ClientToScreen` 验证非最大化态 `topInset = pt.y - wr.top <= 1`、最大化态 `pt.y` 贴齐显示器 `rcWork.top` 且 `topInset` 等于 `SM_CYFRAME + SM_CXPADDEDBORDER`），并通过 `QScreen::grabWindow(0, ...)` 截取包含 OS 边框的整窗画面（`.build-tools/stage34b/`）复验。
- **验证与便携包刷新**：双轨构建（EXIT 0）、全量离屏 Qt 回归 **31/31 PASS**、`-platform windows --stage34`（EXIT 0，非最大化态 `topInset=0, leftInset=0`，最大化态 `clientOrigin=(0,0), topInset=13`）、零 wx 审计 **157/157** TU / `0/8` wx 静态库 / **5/5** Qt PE 零 wx 导入均通过；已刷新便携包 `.build-tools/dist/aegisub-qt-portable/`（579 文件 / 74 PE / 0 未解析 / 0 wx 导入）并独立实机启动验证 `topInset=0, leftInset=0`、干净退出 `0`。

## Stage 34：自绘 Material 3 一体化顶部窗口栏与新版 Material You 应用图标

基线：`feature@be043a198`（Stage 33 之后）。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **新版 Material You 应用图标**：
  - 将用户提供的 Material You 矢量图标接入 [aegisub_app_icon.svg](../src/qt_ui/icons/aegisub_app_icon.svg) 并注册至 [resources.qrc](../src/qt_ui/resources.qrc)（来源与许可记入 [src/qt_ui/icons/README.md](../src/qt_ui/icons/README.md)）；
  - [main.cpp](../src/qt_ui/main.cpp) 通过零 wx 的 `QSvgRenderer` 将 `:/icons/aegisub_app_icon.svg` 渲染为多尺寸（16/24/32/48/64/128/256 px）`QIcon` 并调用 `QGuiApplication::setWindowIcon(...)`，统一主窗、子窗口、任务栏与 Alt+Tab 图标；[AboutWindow.qml](../src/qt_ui/AboutWindow.qml) 与自定义标题栏同步展示该 SVG 图标；
  - 生成 7 尺寸（16/24/32/48/64/128/256 px）PNG 压缩多分辨率 [aegisub_qt.ico](../src/qt_ui/icons/aegisub_qt.ico) 与零 wx 资源脚本 [aegisub_qt.rc](../src/qt_ui/aegisub_qt.rc)，在 [src/qt_ui/meson.build](../src/qt_ui/meson.build) 中经 `windows.compile_resources` 仅链接至 `aegisub-qt.exe`（不影响原版 `aegisub.exe`）。
- **Win32 原生无边框窗口框架与 DWM 暗色同步**：
  - 新增 [windows_frameless_helper.h](../src/qt_ui/windows_frameless_helper.h) / [windows_frameless_helper.cpp](../src/qt_ui/windows_frameless_helper.cpp)，仅在 `#ifdef Q_OS_WIN` 且平台插件为 `windows` 时激活（`offscreen` 安全跳过）；
  - 保留 `WS_THICKFRAME | WS_CAPTION | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU`，通过 `QAbstractNativeEventFilter` 处理 `WM_NCCALCSIZE`（移除原生标题栏并按 `GetSystemMetricsForDpi(SM_CXFRAME/SM_CYFRAME + SM_CXPADDEDBORDER)` 修正最大化内缩）与 `WM_NCHITTEST`（非最大化态 8 向 DPI 缩放热区 + 标题栏空白区 `HTCAPTION`；菜单项、控制按钮、弹窗/遮罩期间严格返回 `HTCLIENT`）；
  - 为应用全部顶层窗口同步 `DWMWA_USE_IMMERSIVE_DARK_MODE`，随 Monet 深浅主题实时切换。
- **QML 一体化自定义标题栏**：
  - 从 `google/material-design-icons@10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7` 补入官方 Material Symbols Outlined (24px) `minimize.svg`、`check_box_outline_blank.svg` 与 `filter_none.svg`（配合既有 `close.svg`）；
  - 新增 [MainTitleBar.qml](../src/qt_ui/MainTitleBar.qml) 挂载于 [Main.qml](../src/qt_ui/Main.qml) 顶部（`MainToolbar` 正上方，高 32px），按 `[18×18 应用图标] [MenuBar 全部 9 菜单] [弹性可拖拽区 + 文档标题与未保存星标] [最小化] [最大化/还原] [关闭]` 排布，复用 Monet `surfaceContainer` / `surfaceContainerHighest` 悬浮态与 `#C42B1C` 白字关闭警示态、失焦降饱和度、支持 `i18n` 简中/英文 Tooltip（[translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp)），关闭按钮经 `Main.qml` `onClosing` Dirty Guard 保护。
- **测试、原生复验、零 wx 审计与截图**：
  - 新增 [stage34_integration_test.cpp](../src/qt_ui/stage34_integration_test.cpp) 注册为 `qt-stage34-titlebar`（`--stage34`）；Qt 单目标与全量双轨构建均退出 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **31/31 PASS**（退出 0）；
  - Windows 原生平台（`-platform windows`）实跑 `--stage34` 退出 0：验证 `aegisub-qt.exe` 嵌入 `RT_GROUP_ICON`（1 组 / 7 图标）、Win32 样式保留、`WM_NCHITTEST`（`HTCAPTION`/`HTCLIENT`/`HTLEFT`/`HTRIGHT`/`HTBOTTOM`）、最大化工作区不溢出及 `DWMWA_USE_IMMERSIVE_DARK_MODE` 主/子窗同步；
  - 全量零 wx 审计覆盖 **157/157** 个 Qt 编译单元及有效依赖记录，wx 头/宏/PCH、`0/8` wx 静态库及 5 个 Qt PE 的 wx DLL 导入均为 **0**；7 张截图（EN/zh_CN × 浅/深、880px 窄宽、最大化、About 图标，保存在 `.build-tools/stage34/`）实测标题栏文字/图标对比度 14.87:1（浅色）/ 14.17:1（深色），关闭悬浮对比度 5.66:1，无裁切或溢出。

## Stage 33：主窗口顶部工具栏

基线：2026-12-04 音频打轴与时间编辑修复之后。修改限定 `src/qt_ui/`、[docs/qt6-frontend.md](qt6-frontend.md) 与 [docs/preferences-parity.md](preferences-parity.md)；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **配套命令与热键/本地化补齐**：
  - `subtitle/select/visible`：[SubtitleGridModel](../src/qt_ui/viewmodels/subtitle_grid_model.cpp) 新增 `selectVisibleOnVideoFrame()`，选中当前视频帧全部可见对话行并将首条设为活动行（视频加载时启用）；
  - `am/reload` 与 `am/meta`：[AutomationViewModel](../src/qt_ui/automation/automation_vm.cpp) 新增 `reloadAll()` 重载自动加载与当前脚本本地自动化脚本；`am/meta` 普通点击打开 Automation Manager、`Ctrl+点击` 执行 `am/reload/autoload`、`Ctrl+Shift+点击` 执行 `am/reload`；
  - `grid/tag/cycle_hiding`：`SubtitleGridModel::cycleTagDisplayMode()` 按 `(tagDisplayMode + 1) % 3` 在显示/简化/隐藏间循环切换；
  - `app/toggle/toolbar`：切换 `App/Show Toolbar` 并接入 [Main.qml](../src/qt_ui/Main.qml) `View` 菜单末尾，动态本地化显示 `"Hide Toolbar"` / `"Show Toolbar"`（`隐藏工具栏` / `显示工具栏`）；
  - [HotkeyViewModel](../src/qt_ui/viewmodels/hotkey_vm.cpp) 新增 `tooltipShortcut()` 格式化绑定热键后缀，[hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc)、[hotkey_labels.inc](../src/qt_ui/hotkey_labels.inc) 与 [translation_service.cpp](../src/qt_ui/viewmodels/translation_service.cpp) 补齐全部新增命令注册及简/繁中文翻译。
- **官方 Material Symbols 图标补全**：从 `google/material-design-icons@10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7` 补入 23 个官方 Material Symbols Outlined (24px) SVG，复用 4 个既有 SVG，为 `default_toolbar.json` `"main"` 的 27 个按钮（跳过未迁移的 `tool/time/kanji`）逐一配齐图标，注册至 [resources.qrc](../src/qt_ui/resources.qrc) 并更新 [src/qt_ui/icons/README.md](../src/qt_ui/icons/README.md)。
- **主工具栏组件与偏好设置接入**：新增 [MainToolbar.qml](../src/qt_ui/MainToolbar.qml) 挂载于 [Main.qml](../src/qt_ui/Main.qml) `ApplicationWindow.header`（菜单栏正下方，`App/Show Toolbar` 为 `false` 时完全折叠为高度 0），严格按 `default_toolbar.json` 分组排列 27 个按钮与 6 条垂直分隔符（无连续分隔符），支持 `App/Toolbar Icon Size`（16–32 px）实时缩放、原版 `Validate` 启用态（`subtitle/save` 绑定 `documentVM.dirty`、`video/zoom/in|out` 在视频分离时禁用等）、实时本地化 + 热键 Tooltip（含 Monet 深浅高对比度样式）与 `Flickable` + 滚轮横向滚动防溢出（880px 窄宽无越界）。[preferences_vm.cpp](../src/qt_ui/viewmodels/preferences_vm.cpp)、[PreferencesWindow.qml](../src/qt_ui/PreferencesWindow.qml)（`General` 页）、[preferences_manifest.h](../src/qt_ui/preferences_manifest.h) 与 [preferences-parity.md](preferences-parity.md) 同步将 `App/Show Toolbar` 与 `App/Toolbar Icon Size` 由 `NA` 升为 `HAVE`（157 键统计升为 **HAVE 123 / NA 34**）。
- **测试、视觉复验与零 wx 审计**：新增 [stage33_integration_test.cpp](../src/qt_ui/stage33_integration_test.cpp) 注册为 `qt-stage33-toolbar`（`--stage33`）。Qt 单目标与全量双轨构建均退出 0；全量离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **30/30 PASS**（退出 0）；全量零 wx 审计覆盖 **154/154** 个 Qt 编译单元及依赖记录，wx 头/宏/PCH、`0/8` wx 静态库及 5 个 Qt PE 的 wx DLL 导入均为 **0**；5 张主窗口工具栏对比截图（EN/zh_CN × 浅/深 + 880px 窄宽，保存在 `.build-tools/stage33/`）实测图标对比度 14.87:1（浅色）/ 14.17:1（深色），居中清晰无截断。

## 音频打轴交互与时间编辑修复（Stage 32C 之后）

基线：2026-12-04 32C 之后。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与根 `meson.build`。

- **音频波形拖拽模式与光标反馈**：[audio_waveform_item.h](../src/qt_ui/audio_waveform_item.h) / [audio_waveform_item.cpp](../src/qt_ui/audio_waveform_item.cpp) 将 `DragEdge` 重构为 `DragMode`（`Marker` / `ShiftLine` / `SyllableBoundary`），新增 `hoverMoveEvent` / `hoverLeaveEvent` / `mouseUngrabEvent` 实时更新悬停光标，支持延迟拖拽判定与整行时间平移。
- **音频提交厘秒对齐**：[audio_vm.cpp](../src/qt_ui/viewmodels/audio_vm.cpp) 在 `commitLineTiming()` 中通过 `agi::Time(...)` 规范化 `Start`/`End`，保证波形提交时间与 ASS 厘秒精度一致。
- **连续时间编辑保护与纯文本粘贴**：[edit_box_vm.h](../src/qt_ui/viewmodels/edit_box_vm.h) / [edit_box_vm.cpp](../src/qt_ui/viewmodels/edit_box_vm.cpp) 增加 `initial_times_` 缓存，避免连续编辑时间框时的中间按键把另一端时间永久钳制；[subtitle_grid_model.cpp](../src/qt_ui/viewmodels/subtitle_grid_model.cpp) 在 `pasteRows()` 粘贴纯文本新建行时将 `End` 设为 `0`。
- **测试与验收**：扩充 [stage21_integration_test.cpp](../src/qt_ui/stage21_integration_test.cpp)（连续时间输入与纯文本粘贴 `End=0`）与 [stage31b_integration_test.cpp](../src/qt_ui/stage31b_integration_test.cpp)（波形点击/拖拽起止点、音节边界及整行平移）；Qt 单目标 `aegisub-qt.exe` 与全量双轨构建均退出 0，离屏 Qt 回归 `meson test -C build --no-rebuild -j1 'qt-*'` **29/29 PASS**（退出 0）；零 wx 审计覆盖 **153/153** 个 Qt 编译单元及有效依赖记录，wx 头/宏/PCH、静态库（`0/8`）及 5 个 Qt PE 的 wx DLL 导入均为 **0**。

## Stage 32C：高频字幕文件 I/O 补齐（P0-4）

基线：2026-12-04 32B 之后。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/`、`libaegisub/` 与 `meson.build`。

- **零 wx MKV 字幕提取**：新增 [mkv_subtitle_reader.h](../src/qt_ui/mkv_subtitle_reader.h) / [mkv_subtitle_reader.cpp](../src/qt_ui/mkv_subtitle_reader.cpp)（由 `document_vm.cpp` 引入，自包含 EBML/Matroska 解析，支持 `S_TEXT/ASS`、`S_TEXT/SSA`、`S_TEXT/UTF8` 与 zlib/header-stripping 压缩，接入 `QtBackgroundRunner` 进度与取消）；[DocumentViewModel](../src/qt_ui/viewmodels/document_vm.cpp) 支持 `.mkv/.mka/.mks` 探测与提取，多字幕轨时复用 [TrackPickerDialog.qml](../src/qt_ui/TrackPickerDialog.qml) 选轨，并接入 `subtitle/open/video` 命令。
- **指定字符集打开/另存与 SRT 有损预警告**：`DocumentViewModel` 暴露 `availableCharsets`（`agi::charset::GetEncodingsList` + `<libaegisub/charsets.def>` 显示名→真实编码映射）、`openFileWithCharset()` / `saveFileAsWithCharset()` 与 `canSaveAsSrt()`（复用 `SRTSubtitleFormat::CanSave()`）；[Main.qml](../src/qt_ui/Main.qml) 新增 `Open Subtitles with Charset...`（`subtitle/open/charset`）、`Open Subtitles from Video`（`subtitle/open/video`）、`Save Subtitles with Charset...` 菜单项与 `charsetPickerDialog` / `srtLossyWarningDialog`。
- **测试与验收**：新增 [stage32c_integration_test.cpp](../src/qt_ui/stage32c_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage32c`），覆盖 `GB18030` 写出/重开往返、SRT `CanSave()` 与有损警告弹窗、双字幕轨 MKV 探测与 ASS/UTF-8 提取及热键命令注册；Qt 单目标、全量双轨构建及 `--stage32c` 退出 0（`--stage32b`、`--stage32a`、`--stage15b`、`--stage30b` 在修正字符集名称前已退出 0）。

## Stage 32B：异步视频索引与字体缓存进度弹窗（P0-1）

基线：2026-12-04 32A 之后。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`。

- **异步任务运行器与 ViewModel**：[qt_background_runner.h](../src/qt_ui/qt_background_runner.h) / [qt_background_runner.cpp](../src/qt_ui/qt_background_runner.cpp) 保持零 Qt/wx 依赖并提供 `SetBackgroundTaskHandler` 注入钩子；[app_info_vm.h](../src/qt_ui/viewmodels/app_info_vm.h) / [app_info_vm.cpp](../src/qt_ui/viewmodels/app_info_vm.cpp) 新增 `BackgroundProgressViewModel`，在工作线程执行任务并用局部 `QEventLoop` 驱动 UI 刷新（150ms 延迟防闪烁、30ms 节流同步、支持 `indeterminate` 与 `cancel()`、跨线程异常重抛）。
- **QML 进度弹窗与取消安全**：新增 [BackgroundProgressDialog.qml](../src/qt_ui/BackgroundProgressDialog.qml) 并在 [Main.qml](../src/qt_ui/Main.qml) 纳入 `hotkeysBlocked`；[ffmpegsource_common_qt.cpp](../src/qt_ui/ffmpegsource_common_qt.cpp) 在取消时抛出 `agi::UserCancelException`，[video_bridge.cpp](../src/qt_ui/video_bridge.cpp) / [audio_bridge.cpp](../src/qt_ui/audio_bridge.cpp) 静默取消返回而不报错，[subtitles_provider_libass_qt.cpp](../src/qt_ui/subtitles_provider_libass_qt.cpp) 对空 `renderer()` 做保护。
- **测试与验收**：新增 [stage32b_integration_test.cpp](../src/qt_ui/stage32b_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage32b`），覆盖工作线程确定性进度与 UI 响应、不确定进度与取消、跨线程异常传播及短任务防闪烁；Qt 目标、全量双轨构建及 `--stage32b`、`--stage32a`、`--stage19a` 均退出 0。

## Stage 32A：Styles Manager 样式字段补齐（P0-5）

基线：2026-12-04 31C-4 之后。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`。

- **ViewModel 扩展**：[styles_vm.h](../src/qt_ui/viewmodels/styles_vm.h) 与 [styles_vm.cpp](../src/qt_ui/viewmodels/styles_vm.cpp) 补齐 `scaleX`、`scaleY`、`spacing`、`angle`、`encoding` 五个属性及 `encodingOptions`（20 项标准 ASS 编码列表），遵循原版范围钳制（`ScaleX/Y` `0..10000`、`Spacing` `0..1000`、`Angle` `-360..360`）并在 `applyEdit()` / `finishChange()` 中调用 `AssStyle::UpdateData()`。
- **QML 表单与守卫**：[StylesWindow.qml](../src/qt_ui/StylesWindow.qml) 在 Margins 下方新增 `Scale X%`、`Scale Y%`、`Rotation`、`Spacing`（`DoubleValidator` 校验）与 `Encoding` 下拉框，纳入 `loadingForm` 回填守卫，支持脚本侧撤销/重做与样式库 `.sty` 持久化。
- **测试与验收**：新增 [stage32a_integration_test.cpp](../src/qt_ui/stage32a_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage32a`），覆盖加载、钳制、Undo/Redo、ASS 往返与 `.sty` 存储往返；Qt 单目标、全量双轨构建及 `--stage32a`、`--stage29b`、`--stage30a` 均退出 0。

## Stage 31C-4：自动化 Base 路径（1 项）

基线：2026-12-04 31C-3 之后。修改限定 `src/qt_ui/` 与文档；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **本地脚本读写与 `$`/`~`/`/` 解析**：[automation_vm.cpp](../src/qt_ui/automation/automation_vm.cpp) 新增 `reloadLocalScripts()` 与 `saveLocalScripts()`，在 `documentReloaded` 时按原版 `LocalScriptManager` 规则解析 `file.Properties.automation_scripts` 的 `$`（`Path/Automation/Base`，含 `?data/` 开发目录回退）、`~`（脚本目录）与 `/`（绝对路径）并加载本地脚本；增删本地脚本时按最短相对路径编码回写 `Automation Scripts`。
- **设置控件与 Manifest**：`Path/Automation/Base` 接入 Preferences → Automation 页，157 键 manifest 升为 **HAVE 121 / UI 0 / P1 0 / P2 0 / NA 36**，当前适用项 **121/121** 全部对齐。
- **测试与验收**：新增 [stage31c4_integration_test.cpp](../src/qt_ui/stage31c4_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage31c4`）；同步调整 [stage16a_integration_test.cpp](../src/qt_ui/stage16a_integration_test.cpp) 在重载无脚本夹具后重新加载本地测试脚本。Qt 目标与全量双轨构建退出 0；`--stage31a`、`--stage31b`、`--stage31c1`–`31c4` 与 `--stage16a` 全部退出 0。

## Stage 31C-3：编辑框高亮与调用提示（12 项）

基线：2026-12-04 31C-2 之后。修改限定 `src/qt_ui/` 与文档；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **语法高亮迁移**：[ass_syntax_highlighter.cpp](../src/qt_ui/ass_syntax_highlighter.cpp) 改为复用 `agi::ass::SyntaxHighlight` / `agi::ass::SyntaxStyle`，保留 UTF-8 到 UTF-16 偏移换算与未闭合 `{` / 孤立 `}` 错误标红；补齐 `Comment`、`Drawing Command`、`Drawing X`、`Drawing Y`、`Slashes`、`Background/Error`、`Karaoke Template`、`Karaoke Variable` 颜色覆盖及 `Underline/Drawing Endpoint` 开关（`underlineDrawingEndpoints`）。[EditBox.qml](../src/qt_ui/EditBox.qml) 接入 `Colour/Subtitle/Background` 编辑框背景覆盖。
- **光标处 Call Tips**：[edit_box_vm.cpp](../src/qt_ui/viewmodels/edit_box_vm.cpp) 订阅 `App/Call Tips` 并通过 `agi::GetCalltip` 计算光标处标签与当前参数高亮区间；[EditBox.qml](../src/qt_ui/EditBox.qml) 渲染 `editBoxCalltip` 浮层并高亮当前参数。
- **时间框覆盖输入**：`EditBoxViewModel` 订阅 `Subtitle/Time Edit/Insert Mode`（默认 `true` 为覆盖模式），`EditBox.qml` 在非帧模式下拦截时间框（Start/End/Duration）数字与标点输入实现就地覆盖、`Backspace` 左移与 `Delete` 忽略。
- **设置控件与 Manifest**：上述 12 键全部接入 Preferences（Interface 与 Colors 页，其中 `Underline/Drawing Endpoint` 走布尔开关），157 键 manifest 升为 **HAVE 120 / P2 1 / NA 36**（Interface 20/21、Colors 42/44 对齐，仅余 31C-4 的 `Path/Automation/Base`）。
- **测试与验收**：新增 [stage31c3_integration_test.cpp](../src/qt_ui/stage31c3_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage31c3`）。Qt 目标与测试目标构建退出 0；全量双轨构建退出 0；`qt-ass-highlighter-test.exe` 与 `--stage31a`、`--stage31b`、`--stage31c1`、`--stage31c2`、`--stage31c3` 全部退出 0。

## Stage 31C-2：网格与视频（10 项）

基线：2026-12-04 31C-1 之后。修改限定 `src/qt_ui/` 与文档；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **字幕网格帧内高亮、碰撞与颜色**：`SubtitleGridModel` 订阅 `Subtitle/Grid/Highlight Subtitles in Frame`、视频当前帧/时间码变化及活动行时间提交，新增 `inFrame`（当前帧可见）与 `isCollision`（与活动行时间重叠的非活动行）角色；[SubtitleGrid.qml](../src/qt_ui/SubtitleGrid.qml) 接入 `Colour/Subtitle Grid/{Collision,Background/Inframe,Background/Selected Comment,Header,Left Column,Lines}` 颜色覆盖。
- **视觉工具 Autohide 与滚轮缩放**：`VisualOverlayItem` 订阅 `Tool/Visual/Autohide`，新增 `autohide`/`toolsVisible` 属性，在悬停或拖拽期间显示覆盖层工具；[video_vm.cpp](../src/qt_ui/viewmodels/video_vm.cpp) 与 [VideoPanel.qml](../src/qt_ui/VideoPanel.qml) 统一 `wheelZoom()` 处理 `Video/Default to Video Zoom`、`Video/Disable Scroll Zoom` 与 `Video/Reverse Zoom`。
- **脚本分辨率不匹配处理**：`VideoViewModel` 接入 `ResampleViewModel`，在打开视频时按 `Video/Script Resolution Mismatch`（0=Never / 1=Ask / 2=Always set / 3=Always resample）处理与视频分辨率不一致且非整倍缩放的脚本；交互打开且为 Ask 模式时弹出 [Main.qml](../src/qt_ui/Main.qml) 的 `resolutionMismatchDialog`。
- **设置控件与 Manifest**：上述 10 键全部接入 Preferences（Video、Interface 与 Colors 页），157 键 manifest 升为 **HAVE 108 / P2 13 / NA 36**（Video 页 14/14 全部对齐）。
- **测试与验收**：新增 [stage31c2_integration_test.cpp](../src/qt_ui/stage31c2_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage31c2`）。Qt 目标与测试目标构建退出 0；全量双轨 `ninja -C build` 退出 0；`--stage31a`、`--stage31b`、`--stage31c1`、`--stage31c2` 及 7 项 `meson test` Qt 回归全部通过。

## Stage 31C-1：音频显示（7 项）

基线：2026-12-04 31B 之后。修改限定 `src/qt_ui/` 与文档；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **非活动行与波形样式**：`AudioBridge::ComputePeaks` 新增可选 `out_rms` 输出计算每列 RMS 均值；`AudioViewModel` 订阅 `Audio/Inactive Lines Display Mode`（0–3）、`Audio/Display/Draw/Inactive Comments` 与 `Audio/Display/Waveform Style`（0=Maximum / 1=Maximum + Average），并提供 `inactiveLineRanges()` 按模式、注释开关及视口范围返回非活动行区间；`AudioWaveformItem` 绘制非活动行半透明底色与边界线，并在样式 1 下叠加 RMS 均值带。
- **颜色覆盖**：`PreferencesWindow.qml` 与 `AudioPanel.qml` 接入 `Colour/Audio Display/Line Boundary Inactive Line` 与 `Colour/Audio Display/Seconds Line`（未启用覆盖时秒线保持原主题刻度色，启用后使用自定义颜色）。
- **悬停聚焦与视频步进试听**：`AudioWaveformItem` 开启悬停事件并在 `hoverEnterEvent` 按 `Audio/Auto/Focus` 聚焦波形；`VideoViewModel::stepFrame` 新增 `frameStepped(startMs, endMs)` 信号，在 `main.cpp` 按 `Audio/Plays When Stepping Video` 触发 `audioVM.playRangeMs()` 单帧试听。
- **设置控件与 Manifest**：上述 7 键全部接入 Preferences（Audio 与 Colors 页），157 键 manifest 升为 **HAVE 98 / P2 23 / NA 36**（Audio 页 22/22 全部对齐）。
- **测试与验收**：新增 [stage31c1_integration_test.cpp](../src/qt_ui/stage31c1_integration_test.cpp)（由 `stage31b_integration_test.cpp` 引入，入口 `--stage31c1`）。Qt 目标与测试目标构建退出 0；全量双轨 `ninja -C build` 退出 0；`--stage31a`、`--stage31b`、`--stage31c1` 及 `qt-stage18a*`/`qt-stage30b*` 回归全部通过。

## Stage 31B：设置页行为接线（P1）

基线：2026-12-03 31A 之后。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **音频波形**：`Audio/Drag Timing`（空白处左拖默认改 End）、`Audio/Start Drag Sensitivity`（1–15 px 抓取阈值）、`Audio/Line Boundaries Thickness`（1–5 px 红/蓝/音节线宽）、对话/卡拉 OK 模式的关键帧显示开关、游标时间、视频位置标记、秒线。`AudioViewModel` 订阅这些选项并暴露属性，`AudioWaveformItem` 实时重绘；视频位置由 `main.cpp` 的 `currentFrameChanged`/`hasVideoChanged` 推给音频 VM。
- **视频默认缩放**：打开真实或 Dummy 视频时应用 `Video/Default Zoom`；索引 7（wx 默认 100%）映射为 Qt Fit，避免小窗口按原生分辨率裁切，其余档按 12.5%–300% 原生缩放（Qt 整百分比属性按最近 1% 取整）。
- **网格与视觉工具**：`Subtitle/Grid/Focus Allow` 控制网格点击是否抢键盘焦点；`Tool/Visual/Shape Handle Size` 驱动覆盖层手柄半径；新增 `secondaryColor`/`secondaryHighlightColor` 属性，接入 `Lines Secondary`/`Highlight Secondary`（旋转网格次级线与拖拽高亮）。
- **设置控件**：上述 13 个键全部进入 Preferences（Audio 的 Display 分组、Video 的 Default Zoom、Interface 的 Focus/Handle、Colors 的 Visual Tools 次级颜色），因此 31A 的 157 键 manifest 升为 **HAVE 91 / P2 30 / NA 36**。
- **测试**：新增 [stage31b_integration_test.cpp](../src/qt_ui/stage31b_integration_test.cpp)，注册为 `qt-stage31b-preferences-behavior`。覆盖 8 个音频渲染选项实时生效、默认缩放 Fit/300%、手柄大小、次级颜色、网格 Focus Allow 焦点行为。
- **验收**：Qt 目标与测试目标构建退出 0；全量双轨构建退出 0；`qt-stage31a-preferences-parity` 与 `qt-stage31b-preferences-behavior` 均通过；完整 `qt-*` **29/29** 通过（本机需可写 `TEMP/TMP/TMPDIR`）。
- **已知差异**：`Video/Default Zoom` 索引 7 显示为 Fit（保持 wx 100% 档的配置值），因此 Qt 默认打开视频始终适应窗口；其余 12.5% 奇数档在 Qt 整百分比属性上按最近 1% 取整；音频游标时间使用播放头（停止时用活动行起点）而非鼠标位置；视频位置标记使用 Play Cursor 颜色，Seconds 线暂用主题刻度色（原版 Seconds Line 颜色属 31C 颜色补齐）。

## Stage 31A：设置页补控件与全局恢复默认

基线：2026-12-03 工作区。修改限定 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`。逐项审计见 [preferences-parity.md](preferences-parity.md)。

- **补 13 个已生效但缺控件的键**：General → Default styles 的 ASS/SRT 默认样式库；Audio labels 字体族/字号；Dictionaries path（文件夹浏览）；Screenshot save path（沿用原版 `?video/?script/.` 标签）；分离视频滚轮缩放开关/方向；Colors 的 `Syllable Boundaries`；Advanced 的 `Audio/Cache/Type`、FFmpegSource 音频错误处理、`Index All Tracks`、`Downmix`。新增 `dir`、`catalog`、`section` 字段类型；Advanced 页用 Audio/Video 分组承载原版子页内容。
- **Restore Defaults**：底部按钮 + 确认弹窗；重置 `settings[]`（保留 `Tool/Preferences/Page` 与当前页）、关闭 4 个颜色覆盖组，并调用 `hotkeyVM.restoreDefaults()`。`formRevision` 递增触发字段 Repeater 重建，避免一次性绑定在重置后失效。
- **样式库列表**：`AssStyleStorage::GetCatalogs()` + `Default` + 五个格式已引用值，去重排序；打开设置时刷新。
- **测试**：新增 [stage31a_integration_test.cpp](../src/qt_ui/stage31a_integration_test.cpp) 与 [preferences_manifest.h](../src/qt_ui/preferences_manifest.h)（157 键状态清单，由审计文档生成），注册为 `qt-stage31a-preferences-parity`。覆盖 78 个 HAVE/UI 控件存在、79 个 P1/P2/NA 键无控件、13 个新键写盘/回读、样式库 fixture、字典路径编辑、颜色 override，以及 Restore Defaults（选项/颜色/热键/当前页/表单重建）。
- **验收**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe src/qt_ui/qt-stage15-integration-test.exe` 与全量双轨 `bash .build-tools/build_ninja.sh` 均退出 0；Stage 18A/18B/30B/31A 通过；完整 `qt-*` **28/28** 通过。本机需把 `TEMP/TMP/TMPDIR` 指到可写目录，否则依赖 `QTemporaryDir` 的既有用例会失败，与本次改动无关。
- **已知差异**：`Audio/Cache/Type` 第三项显示 “Hard Disk (not available)”，实际仍走 Lock（无 RAM 缓存），不伪装成可用硬盘缓存；Qt 保持即时保存，不引入 OK/Cancel/Apply；颜色覆盖仍需组开关。

## Stage 30B：热键名称、搜索与列对齐

- Preferences → 热键页显示本地化命令名称，副标题显示「作用域 · commandId」。192 个注册命令涵盖全部 91 个默认热键命令。名称以原版命令及简繁目录为依据，优先读取 MO，并为缺译、Qt 专用命令和未安装目录的简中环境提供回退文案。
- 搜索不区分大小写，支持本地化名称、英文名称、内部命令 ID、原始或本地化作用域，以及当前快捷键。组合键支持界面中的 `Ctrl+…` 和传统配置中的 `Ctrl-…`。
- 快捷键编辑列固定为 168 个逻辑像素，删除与添加列各固定为 28 个逻辑像素。名称与副标题在狭窄布局中右侧省略，悬停时显示全文。搜索占位符采用主题次要文字色。
- `qt-stage30b-hotkey-preferences` 检查默认热键覆盖、英简名称、搜索、常规和最小窗口宽度下的列几何及占位符对比度。设置 `AEGISUB_STAGE30B_SCREENSHOTS` 可保存英简双语的浅色和深色截图。 [截图与验收日志](../.build-tools/stage30b/)
- Qt ??????????????????? 0??? Qt ???? 27/27 ???? wx ???? 151/151 ? Qt ?????????????wx ???? PCH ???? 0?wx ????? 0/8??? Qt PE ? wx DLL ???? 0?
- Windows ????????????? 670 ? 560 ????????????????????????`Ctrl+Shift+KP_Enter` ????????????????????? 7.06:1????? 8.48:1??????????????????????????????? [????](../.build-tools/stage30b/native/) ? [????](../.build-tools/stage30b/capture.log)

## Stage 30A：未保存提示本地化与本机字体浏览

- 未保存提示的标题、整段正文和按钮均走 Qt 翻译服务。上游标题的大小写与 Qt 不同，`Save` 在简中 PO 中为空，正文与 `Discard` 需要 Qt 补译。简中补译在外部 MO 缺失时也可用，繁中同一弹窗补齐对应文案，英文保持原有语义。主窗口与常用对话框的 Qt 专用简中词条一并补齐。
- 打开样式管理器或偏好设置时，Qt 通过 `QFontDatabase::families()` 刷新字体族，去重并按不区分大小写的字母顺序排序。字体数据库变化时同步刷新。样式编辑器、编辑框字体和字幕网格字体共用可编辑下拉框，列表采用 `ListView` 虚拟化，支持点选、滚轮、方向键和手动输入。
- 当前脚本的字体更改仍即时应用到文档，并可用一步撤销。样式库编辑沿用现有的应用和保存流程。未安装的字体名可以手输、保存，并在切换样式时回显。偏好设置通过已有选项服务即时写入 `config.json`。
- `qt-stage30a-localization-fonts` 覆盖双语未保存提示、无外部简中 MO 的回退、字体下拉交互、Undo、ASS 重载及两个字体偏好落盘。设置 `AEGISUB_STAGE30A_SCREENSHOTS` 可生成弹窗双语对比和简中样式字体下拉截图。 [截图与验收日志](../.build-tools/stage30a/)
- Qt 单目标与全量双轨构建均退出 0，离屏 Qt 回归 **26/26 PASS**，Windows 原生平台测试通过并枚举 **379** 个字体族。零 wx 审计覆盖 **150/150** 个 Qt 编译单元和有效头依赖，wx 头、宏、PCH 均零命中，Qt 链接命中 **0/8** 个 wx 静态库，五个 Qt PE 的 wx DLL 导入均为 0。简中截图抽测弹窗及字体列表文字最低对比度 **6.66:1**。

## Stage 29B：Style Storage 与 Autosave 恢复

- Styles Manager 使用样式库和当前脚本双栏。两栏均支持多选、新建、编辑、复制、删除和排序。跨栏复制和导入 ASS/SSA/SRT 时逐项处理同名冲突。脚本侧批量操作和显式编辑应用各产生一条撤销记录。
- 样式库复用 `AssStyleStorage`，即时保存至 `?user/catalog/*.sty`（UTF-8 BOM 和 ASS `Style:` 行）。首次打开时创建 `Default` 库，库删除需确认并至少保留一库。`Last Style Storage` 随 ASS 保存。新文档加载已配置的默认样式库。撤销脚本操作时保留库选择和磁盘内容。
- Open Autosaved Subtitles 非递归扫描 `Path/Auto/Save`、`Path/Auto/Backup` 和 `?user/recovered`，按脚本分组并按时间倒序显示。秒和毫秒时间戳均可解析，解析失败则使用文件修改时间。扫描和写入共用目录解析，相对路径以脚本目录为基准，未命名时使用配置目录。
- 打开选中版本时先处理未保存的改动并重新校验扫描条目。三类版本均打开为可编辑的未命名副本，通过 Save As 保存，跳过 MRU、备份和关联媒体自动加载。
- `qt-stage29b-storage-recovery` 覆盖库重启、ASS 属性、冲突、撤销与三类恢复文件。使用中文路径下的隔离 `.qt_user` 配置目录。设置 `AEGISUB_STAGE29B_SCREENSHOTS` 可生成英文和简中深浅主题的八张截图。 [截图与验收日志](../.build-tools/stage29b/)
- Qt 6.6.3 单目标与全量双轨构建均退出 0，离屏 Qt 回归 **25/25 PASS**。零 wx 审计覆盖 **149/149** 个 Qt 编译单元和有效依赖，wx 头、宏、PCH 均零命中，静态库 **0/8**，五个 Qt PE 无 wx DLL 导入。截图检查双栏对齐、中英文标签及版本文字，已测文字和控件对比度最低 **6.72:1**。

## Stage 29A：Detached Video 独立视频窗口

- Video → **Detach Video** 在视频已加载时可用，勾选状态随分离窗口同步。切换前关闭视频右键菜单、结束拖拽和鼠标抓取，并暂停播放。两个窗口使用各自的 VideoPanel 和场景图资源，共享视频与视觉工具 ViewModel。切换后立即显示最后解码的帧。
- 手动关窗或再次执行命令会恢复主窗视频区并清除 `Video/Detached/Enabled`。关闭视频或退出应用时关闭独立窗，保留分离偏好。窗口标题随视频更新，按 `Video/Detached/Last/X`、`Last/Y` 和 `Maximized` 恢复位置与最大化状态。初始大小依据视频面板，几何范围限制在选定屏幕的可用工作区内。
- 独立窗走 `Video` 热键上下文和默认绑定回退。定位进度滑块和复制坐标都发往当前面板。分离时通过窗内下拉框或滚轮调整视口缩放，原版的五个缩放命令仅在回嵌后启用。
- `qt-stage29a-detached-video` 覆盖命令状态、即时出帧、位置与最大化、换源、关闭视频后自动重新分离、热键、拖拽及中断清理、下拉和滚轮缩放、右键复制坐标及反复切换后退出。
- Qt 6.6.3 单目标与全量双轨构建均退出 0，离屏 Qt 回归 **24/24 PASS**。`-platform windows` 下的软件与默认渲染后端均通过 Stage 29A，切换和退出无 `0xc0000005`。零 wx 审计覆盖 **148/148** 个 Qt 编译单元及有效头依赖，wx 头、宏、PCH 命中均为 0，wx 静态库命中 **0/8**，五个 Qt PE 无 wx DLL 导入。 [构建、测试和审计日志](../.build-tools/stage29a/)

## Stage 28B：Windows x64 绿色便携包

在已配置 Meson 构建的 MSVC x64 环境中，从仓库根目录运行以下命令。打包机需要 64 位 Python 3.12+、与构建匹配的 Qt 6 MSVC x64 SDK、Visual Studio C++ 工具及 x64 VC Redistributable 文件。脚本通过 `vswhere` 查找 `dumpbin` 和 CRT，也可传入 `--dumpbin`、`--crt-dir`。额外的第三方 DLL 目录可通过 `--dll-dir` 指定。 [打包脚本](../src/qt_ui/packaging/package_windows.py)

```powershell
ninja -C build
python src/qt_ui/packaging/package_windows.py --qt-dir .build-tools/qt6/6.6.3/msvc2019_64
```

脚本先在临时目录部署，再用 `dumpbin /dependents` 扫描 EXE、插件、QML 原生插件及新增的依赖 DLL。系统 DLL 按 Windows API set 或 System32 清单识别，MSVC 运行库从 x64 Redistributable 目录复制。全部导入解析且 wx 检查通过后，才发布到 `.build-tools/dist/aegisub-qt-portable/`。

```text
aegisub-qt-portable/
├── aegisub-qt.exe, qt.conf, aegisub-qt.portable
├── default_config*.json, Qt6*.dll, MSVC CRT DLL, 图形运行库 DLL
├── platforms/, imageformats/, iconengines/, styles/
├── networkinformation/, tls/
├── qml/                            QtQml、QtQuick、Controls、Layouts、Dialogs、Window 等
├── translations/                   Qt .qm
├── po/<locale>/LC_MESSAGES/        Aegisub .mo
├── automation/{autoload,include}/ Lua 与 MoonScript
├── LICENCE, licenses/Material-Symbols/
└── .qt_user/, .qt_local/           首次运行创建的配置与缓存
```

将整个包复制到可写目录，双击 `aegisub-qt.exe`。便携标记启用同级配置和缓存目录，Windows 上的 `?data` 指向 EXE 所在目录。词典可置于同级 `dictionaries/`，每种词典使用一对同名 `.aff` 和 `.dic`。本次包内有 29 份 Aegisub `.mo` 和 29 份 Qt `.qm`，仓库暂无可发布的 Hunspell 词典。

### 隔离环境验收

在同一台 Windows x64 主机上，将成品复制到 `.build-tools/stage28b/portable-ascii/` 和 `.build-tools/stage28b/便携测试/`。从独立空工作目录启动各副本，子进程的 PATH 仅含 `C:\Windows\System32;C:\Windows`，并清空 `QT_PLUGIN_PATH`、`QML_IMPORT_PATH`、`QML2_IMPORT_PATH`、`QT_QPA_FONTDIR` 和 Aegisub 路径覆盖变量。

- 两个目录均打开原生主窗口并正常退出，退出码均为 0。启动日志和进程模块清单确认 QML、`qwindows.dll`、Qt DLL 和 MSVC CRT 来自各自的便携副本。两次启动均无错误弹窗、缺失 DLL 或 QML 模块加载失败。 [ASCII 启动](../.build-tools/stage28b/ascii-launch.log) · [中文路径启动](../.build-tools/stage28b/unicode-launch.log)
- 从 **View → Language** 在同一进程切换为简中再切回美式英文。主菜单与表头即时更新，简中读取包内 `po/zh_CN/LC_MESSAGES/aegisub.mo`，`en_US` 使用源文本。 [简中截图](../.build-tools/stage28b/ascii-simplified-chinese.png) · [英文截图](../.build-tools/stage28b/ascii-english.png)
- Automation 菜单列出 7 个内置宏。脚本详情确认 Lua 与 MoonScript 均从便携副本的 `automation/autoload/` 加载。 [Automation 菜单](../.build-tools/stage28b/ascii-automation-menu.png) · [中文路径 MoonScript 详情](../.build-tools/stage28b/unicode-automation-moon-info.png)
- 在中文路径副本打开 `字幕输入.ass`，用 Windows 原生对话框另存为 `字幕输出.ass` 并重开，UTF-8 字幕正文保留。 [重开截图](../.build-tools/stage28b/unicode-reopened.png)
- 便携成品共 **579 个文件、147,821,196 字节（140.97 MiB）**。相同构建和 SDK 连续两次打包的文件路径和 SHA-256 一致。扫描 **74 个 PE（1 EXE、73 DLL）**，未解析导入和 wx DLL 命中均为 0。 [依赖清单](../.build-tools/stage28b/dll-audit.txt) · [可复现性日志](../.build-tools/stage28b/reproducibility.log)
- 全量双轨构建退出 0，Qt 回归 **23/23 PASS**。147/147 个 Qt 编译单元及其有效依赖记录中，wx 头、宏和 PCH 命中均为 0。五个 Qt EXE 的 wx 静态库命中 **0/8**，PE 无 wx DLL 导入。 [构建](../.build-tools/stage28b/full-build.log) · [Qt 回归](../.build-tools/stage28b/offline.log) · [零 wx 审计](../.build-tools/stage28b/wx-audit.log)

## Stage 28A：Qt 前端 QA 修复与帮助外链

- `help/contents` 接入 F1，默认热键命令覆盖达到 **91/91（100.0%）**。Help 菜单提供手册目录、视觉排版、官网、问题追踪和 IRC，URL 沿用原版。回归使用 `QDesktopServices::setUrlHandler` 验证目标地址。
- 取消或写入失败会清除未命名文档的后续动作。英文菜单和相关按钮去掉助记符标记。简中补齐未保存提示、按钮和原生文件窗口标题与过滤器。
- 网格和视频右键菜单根据实际标签和快捷键计算宽度，限制在窗口可用宽度内。主窗最小宽度提升到 880 个逻辑像素，窄版 EditBox 使用较短的输入栏，窄版音频工具条将关键帧吸附和音量放到第二行。
- Windows 回归通过原生文件选择器的按钮结束系统模态循环，随后等待窗口关闭再恢复焦点和继续。Automation 取消会使迟到的对话请求响应失效，销毁时先停止轮询、唤醒并等待 Lua 工作线程。拼写菜单回归等待实际关闭后再重新打开或退出。
- Qt 6.6.3 离屏模式的 `implicitWidth` 绑定循环出自 Qt Quick Dialogs 内部 `FileDialog.qml:35` 的覆盖确认对话框。应用的 `FileDialog` 公开接口无法设置该内部对话框的宽度。原生对话框使用 Windows 平台帮助器。
- [构建、回归、截图与零 wx 审计日志](../.build-tools/stage28a/)。

## Stage 27B：视觉工具多选与批量撤销

- Cross 双击及 Drag 双击按活动行到点击位置的位移平移选区，保留 `\move` 时间。位置、移动端点及原点手柄按各行起点应用位移。Rotate Z 的原点手柄对缺少 `\org` 的行使用该行位置。Rotate Z、Rotate XY、Scale、矩形及矢量裁剪将活动行算出的结果写入选区，裁剪保留各行极性。
- Perspective 从活动行四边形求解同一组位置、原点、旋转、缩放和剪切。描边及阴影按活动行缩放变化计算，每个目标行按自己的样式默认值省略标签。
- 拖拽开始时捕获选中行及起点。每次更新批量提交一次，松手时结束合并。未被保存点或其他编辑打断的手势可一步撤销和重做。单行合并更新快照中的对应行，多行更新使用完整快照。
- 本阶段范围为现有视觉工具的批量写回。Rotate XY 原点手柄、Vector Clip 手绘与框选、Perspective 外部平面和 nofax/keep 模式仍属于交互差异。透视引导仍使用 Qt 字体度量。
- 集成测试 `qt-stage27b-visual-batch` 覆盖八个工具、混合裁剪极性、样式默认值、选区快照、保存及其他编辑打断合并。离屏测试直接向覆盖层投递鼠标事件。验收日志位于 [Stage 27B 日志目录](../.build-tools/stage27b/)。
- Qt 6.6.3 单目标和全量双轨构建均退出 0，离屏 Qt 回归 **22/22 PASS**。审计覆盖 **146/146** 个 Qt 翻译单元及有效头依赖，wx 头、宏和 PCH 命中均为 0。Qt 应用与四个测试可执行文件的 wx 静态库命中 **0/8**，Qt 应用 PE 无 wx DLL 导入。 [Qt 构建](../.build-tools/stage27b/qt-build.log) · [双轨构建](../.build-tools/stage27b/full-build.log) · [Qt 回归](../.build-tools/stage27b/qt-tests.log) · [零 wx 审计](../.build-tools/stage27b/wx-audit.log)

## Stage 27A：字幕网格交互与 EditBox 实时拼写

- 字幕网格的 Shift+↑/↓ 沿可见行移动，保留文档行锚点。跨越折叠时，落点之间的隐藏行也进入选区。右键菜单覆盖 23 项，新增按卡拉 OK 合并、重组字幕和导出音频片段。两条字幕结构命令各提交一次撤销。WAV 导出复用当前音频 provider，连续覆盖所选行的最早起点至最晚终点。
- EditBox 的实时拼写、右键菜单和 Stage 26A 对话框共用一套零 wx Hunspell 服务。拼写下划线用点线区分 ASS 语法错误。语言、词典路径和用户词条变更会使查词缓存失效并刷新高亮。鼠标右键按点击命中，菜单键按光标命中，替换建议作为独立撤销步。
- 集成测试 `qt-stage27a-grid-editbox` 覆盖折叠范围选择、网格命令、WAV 采样、UTF-16 选区、拼写格式及词典切换。验收日志位于 [Stage 27A 日志目录](../.build-tools/stage27a/)。

- Qt 6.6.3 下，Qt 单目标及全量双轨构建均退出 0。离屏全量 Qt 回归 **21/21 PASS**。全量编译命令及有效头依赖覆盖 **145/145** 个 Qt 翻译单元，wx 头、宏及 PCH 命中均为 0。Qt 应用和四个测试可执行文件的 wx 静态库命中 **0/8**，Qt 应用 PE 无 wx DLL 导入。 [Qt 构建](../.build-tools/stage27a/qt-build.log) · [双轨构建](../.build-tools/stage27a/full-build.log) · [Qt 回归](../.build-tools/stage27a/qt-tests.log) · [零 wx 审计](../.build-tools/stage27a/wx-audit.log)

## Stage 26B：Align to Video by Key Point

基线为 `feature@e292dc4fb`。Timing → **Align to Video by Key Point...** 在视频已加载且存在活动行时可用。Subtitle Grid 的小键盘 Tab 也可打开同一个非模态窗口。Qt 热键扫描将 `KP_TAB` 与 `KP_Tab` 视为同一个键，热键文件保留用户原有拼写。默认热键命令覆盖 **90/91（98.9%）**，唯一缺项为 `help/contents`。

- 打开窗口时停止播放，并用 `VideoBridge::DecodeFrameRaw()` 读取当前 BGRA8 原始帧。预览、十字线、鼠标拖动和 X/Y 输入统一使用从零开始的显示坐标。底朝上的帧只在访问原始缓冲时使用一次 `height - 1 - y`。
- 搜索沿用原版的 CIELAB 转换、中心像素检查和四向边界，允许各边界偏差 5 像素。向两侧每两帧探测一次，失败或到达视频边缘时回查中间一帧。Qt 事件循环每次处理一个探测帧，取消或更换视频会停止搜索。
- OK 和预览双击均按当前生效的时基写入触发应用时活动行的 `TimeAtFrame(left, START)` 与 `TimeAtFrame(right, END)`，产生一次 `COMMIT_DIAG_TIME`。Cancel 停止任务并保留合法的 Tolerance 设置。窗口打开时读取 `Tool/Align to Video/Tolerance` 和 `Tool/Align to Video/Maximized`，默认分别为 20 与开启。
- 集成测试注册为 `qt-stage26b-align-video`，覆盖合成底朝上 BGRA8、FFMS2 原始帧、外部 VFR 时间码、撤销和取消、坐标与颜色控件、小键盘 Tab 分发和自定义绑定保存。设置 `AEGISUB_STAGE26B_SCREENSHOTS` 可输出 EN/简中、深/浅主题截图，并校验窗口不透明度和按钮对比度。
- Qt 单目标和全量双轨构建均退出 0。Qt 6.6.3 离屏软件渲染环境下，设置 `QT_QPA_FONTDIR=C:/Windows/Fonts` 后执行 `meson test -C build --no-rebuild -j1 'qt-*'`，结果为 **20/20 PASS，退出 0**。Ninja 编译命令和有效头依赖覆盖 144/144 个 Qt 翻译单元，wx 头、宏和 PCH 命中均为 0。应用及四个测试可执行文件的 wx 静态库命中 0/8，Qt 应用 PE 无 wx DLL 导入。
- 本地截图和日志位于 `.build-tools/stage26b/`。四张截图所有像素的 Alpha 均为 255。两种语言的 OK 对比度在浅色和深色主题下分别为 6.70:1 和 10.59:1，Cancel 分别为 12.52:1 和 11.43:1。

## Stage 26A：Spell Checker 与 Timing Post-Processor

基线为 `feature@b04357459`。Subtitle 菜单在 Resample Resolution 下方提供 Spell Checker，Timing 菜单在 Shift Times 下方提供 Timing Post-Processor。两个工具的字幕改动均通过 Qt 提交桥进入现有撤销栈。

- **Spell Checker** 以非模态单实例运行。Qt 的 ASS 静态目标直接编译原版 Hunspell 后端，沿用 `deps_no_wx` 和 `libhunspell.a`。词典优先从 `Path/Dictionary` 加载，后备路径为 `?dictionary`，每种语言需在同一目录配对 `.aff` 与 `.dic`。`?user/dictionaries/user_<lang>.dic` 即时保存自定义词。无词典或读写失败时显示提示。配置语言不可用时，下拉按 `en`、`en_US`、首项回退显示，用户选择后才写语言键。
- `TokenizeDialogueBody` / `SplitWords` 复用 ICU 分词，Qt 启动为共享分词器初始化 UTF-8 C++ locale。从活动行编辑器光标开始按脚本顺序回绕，命中时单选该行并转换 UTF-8 字节区间为编辑器的 UTF-16 选区。Replace 产生独立的文本提交，Replace All 的自动替换按当次查找合并为一条撤销记录。
- **Timing Post-Processor** 以模态窗口运行，沿用原版 `Tool/Timing Post Processor/*` 键和样式/选区过滤。依次执行 Lead-in、Lead-out、Adjacent 和 Keyframe snapping。吸附使用当前生效的帧时基与关键帧，End 使用最近关键帧的前一帧。每次有效应用生成一条 `COMMIT_DIAG_TIME`，一次撤销回退整批。
- 集成测试注册为 `qt-stage26a-subtitle-tools`。用临时词典、脚本和 VFR 时间码覆盖两个工具及重启持久化。设置 `AEGISUB_STAGE26A_SCREENSHOTS` 可输出两窗口的 EN/简中、深/浅主题截图，检查不透明背景和主按钮对比度。本地验收日志和截图放在 `.build-tools/stage26a/`。
- Qt 单目标和双轨构建均退出 0。Ninja 编译数据库和有效头依赖记录覆盖 138/138 个 Qt 翻译单元，wx 头、宏和 PCH 命中均为 0。Qt 应用及测试链接的 wx 静态库命中 0/8，Qt PE 无 wx DLL 导入。8 张截图的背景均为不透明，Replace / OK 对比度在浅色和深色下分别为 6.70:1 和 10.59:1，Cancel 为 12.52:1 和 11.43:1。
- Stage 15B 的简中菜单用例包含新入口。Stage 17A 的附件按钮填充色检查沿用面板的每通道 1 级舍入容差，仍检查填充面积、Alpha 255 和文字对比度。
- Qt 6.6.3 离屏软件渲染下，`meson test -C build --no-rebuild -j1 'qt-*'` 为 **19/19 PASS，退出 0**。本机测试显式指定仓库 Qt 的插件和 QML 目录，并为测试及其子进程设置 `QT_QPA_FONTDIR=C:/Windows/Fonts`。

## Stage 25：Styling Assistant、Translation Assistant 与按行播放

基线为 `feature@6860b634b`。Subtitle 菜单在 Styles Manager 下方提供两个助手。Styling Assistant 是非模态单实例窗口，按 ASS 样式表顺序做大小写不敏感的前缀补全。单击样式或按 F8 在当前行提交，双击或 Enter 提交并切到下一行。每次提交写入活动行的样式并生成独立撤销记录。

Translation Assistant 在模态窗口内复用 `AssDialogue::ParseTags()`，高亮当前纯文本块，跨块和跨行导航时跳过覆写、注释与绘图。Preferences → Interface 的 Skip over whitespace 持久化到原版配置键 `Tool/Translation Assistant/Skip Whitespace`，默认开启。Insert 插入当前原文，Shift+Enter 输入换行，提交时转为 ASS 的 `\N`。覆写块保留原始字节，F8 提交后留在当前块，Enter 提交并前进。找不到可译块或提交最后一块时显示对应提示。

两个助手共用 `video/play/line`。Home 从活动行起始帧播放，到行末停止，有可用音频时跟随音频时钟。End 停止视频并试听当前行。热键沿用原版上下文和 Medusa 优先级，输入法组字期间由文本控件处理。默认绑定命令覆盖 **89/91（97.8%）**，仍缺 `help/contents`、`time/align`。

Stage 25 集成测试注册为 `qt-stage25-assistants`。设置 `AEGISUB_STAGE25_SCREENSHOTS` 可输出两个助手的 EN/简中、深/浅主题截图。截图和本地日志放在 `.build-tools/stage25/`。

本地验收中，`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与 `bash .build-tools/build_ninja.sh` 均退出 0，`meson test -C build --no-rebuild -j1 'qt-*'` 为 **18/18 PASS，退出 0**。Ninja 编译数据库的 132 条 Qt 编译命令未带 wx 头路径、宏或 PCH，Qt 链接中的 8 类 wx 静态库命中 0 项，PE 无 wx DLL 导入。截图共 8 张，背景不透明，Play Audio 按钮实测文字对比度在深色和浅色主题下分别为 11.46:1 与 12.52:1。既有中文菜单测试更新了 Subtitle 菜单顺序，附件弹窗像素断言允许软件渲染的单通道 1 级舍入误差，仍要求 Alpha 255。

## Stage 24B：ASS 核心摘除 wx PCH，Qt 可执行文件零 wx 链接

基线 `feature@6a6386724`，仅改 `src/qt_ui/` 与本文件。

- [Qt Meson](../src/qt_ui/meson.build) 让 `ass_qt_core` 使用 `deps_no_wx`，不再使用 PCH。三个 ASS 数据/样式源的 `utils.h` 换成窄头，Qt 构建不生成未使用的 wx 样式编码列表。原版 `AssFile` 复用同一份实现，生成时只隔离 Qt 未调用的 `GetEffectiveLayoutResolution(agi::Context*)` 和对应原版界面依赖。[提交桥](../src/qt_ui/commit_bridge.cpp) 用仅供 Qt 使用的 UTF-8 载体转发描述，保留提交信号、行号刷新和撤销 ID 语义；不链接真实 `wxString` 实现。[工具实现](../src/qt_ui/ass_core_util.cpp) 保留 `CleanCache` 和 `float_to_string`，`mid` 仍由窄头提供，Qt 不再编译原版 `utils.cpp` 或 `compat.cpp`。
- [字体收集器](../src/qt_ui/font_file_lister_qt.cpp) 使用 UTF-8 回调和去重的 `uint32_t` 码点列表；[源码生成器](../src/qt_ui/ass_isolate_source.py) 复用原版 GDI / DirectWrite 的字体选择和物理文件定位，仅替换接口与缺字记录方式。[桥](../src/qt_ui/fonts_collector_bridge.cpp) 直接读取缺失计数，继续复用原有 ZIP、目录复制逻辑。
- Qt 侧 `aegisub-for-qt` 复用 `libaegisub.extract_all_objects()`，不继承根静态目标的 wx 链接元数据。原版 `libaegisub` 和 wx 前端的编译配置保持不变；Qt 专用静态归档不重新编译这批共享对象。
- **审计**：从 [build.ninja](../build/build.ninja) 提取编译、PCH 和展开后的链接命令，与 Ninja 实际头依赖交叉核验。[129/129 个 Qt TU](../build/stage24b-audit.log) 无 wx 头、wx 宏或 `agi_pre.h`：`qt-frontend` 68、`av_qt_core` 14、`ass_qt_core` 20、正式应用 2、测试 25。正式应用及四个测试的链接命令中 `wxmono`、`wxzlib`、`wxregex`、`wxpng`、`wxjpeg`、`wxtiff`、`wxscintilla`、`wxexpat` 各出现 **0 次**。`dumpbin /dependents` 也未发现 wx DLL 导入。
- **体积与回归**：[Qt PE](../build/src/qt_ui/aegisub-qt.exe) 从 60,531,712 降至 **56,821,248 字节**，减少 **3,710,464 字节（6.13%）**。[Qt 单目标](../build/stage24b-qt-final.log)、[全量双轨](../build/stage24b-full.log) 和[四个测试目标](../build/stage24b-tests-build.log) 均退出 0。Qt 6.6.3、离屏软件渲染和隔离临时目录下，`meson test -C build --no-rebuild -j1 'qt-*'` **17/17 PASS，退出 0**，见[回归日志](../build/meson-logs/testlog.txt)。

## Stage 24A：Qt 与音视频核心移除 wx 编译依赖

基线 `feature@c8c3a1aee`（Stage 23 已封板）。只改 [Qt 子目录](../src/qt_ui) 和本文件；原版源码、`libaegisub` 及根构建配置保持不变。

- [Qt Meson](../src/qt_ui/meson.build) 按依赖对象过滤根 `deps`：系统 `wxWidgets` 或 CMake 回退的 `wxmono`、`wxregex`、`wxscintilla`，以及按版本/平台启用的 `wxlexilla`、`wxpng`、`wxzlib`、`wxexpat`。普通 zlib、FFMS2、libass、Boost、ICU、LuaJIT 等仍保留。Qt 可执行文件继续经静态核心的链接依赖解析 wx 符号，Qt 自身不继承 wx 的编译参数。
- 原版 [FFMS 视频 provider](../src/video_provider_ffmpegsource.cpp) 和 [颜色空间转换](../src/colorspace.cpp) 通过 `utils.h` 间接引入 wx，只用其中的 `mid`；Qt 构建从原件生成对应编译输入，把这一个 include 换成窄头，不维护两份算法源码。[Qt FFMS 公共代码](../src/qt_ui/ffmpegsource_common_qt.cpp) 也从窄头取得 `CleanCache` 声明，定义仍在 ASS 核心；[FFMS 音频 provider](../src/audio_provider_ffmpegsource.cpp) 不包含 `utils.h`。AV 编译显式包含生成的 `acconf.h`，保留 `WITH_FFMS2`、`WITH_CSRI`、`WITH_XAUDIO2` 等功能开关，无 PCH。
- [libass Qt provider](../src/qt_ui/subtitles_provider_libass_qt.cpp) 替换原版 `wx/intl.h`、`wx/thread.h` 和 `compat.h`，用标准线程 ID 保留字体索引等待路径；libass 渲染及 BGRA 混合算法不变。

- **Ninja 验证**：从 [build.ninja](../build/build.ninja) 用 `ninja -t compdb cpp_COMPILER` 枚举编译命令，并按当前对象路径与 `ninja -t deps` 的有效记录比对。`qt-frontend` 68（37 个手写、31 个 moc），`av_qt_core` 14，正式应用 2（`main.cpp` + qrc），测试 25（集成 17、ASS 标签 3、高亮 3、频谱 2）；合计 **109/109** 无 wx include 路径、wx 头、`agi_pre.h` 或 wx 编译宏。AV 私有配置头同时处理 Windows `GetMessage` 宏冲突；生成器显式列为两个生成源的依赖。
- **24B 保留范围**：[ASS 核心源清单](../src/qt_ui/meson.build#L98) 的 21 个 Windows TU 仍统一使用 wx 参数与 `agi_pre.h`。其中包括 `commit_bridge`、字体收集桥和共用 `utils.cpp`；不代表每个 TU 都显式使用 wx API。最终链接仍带 `libwxmono.a`。根级 `libaegisub` 另有 53 个 TU 继承 wx 编译参数（使用自己的 `lagi_pre`，不是 `agi_pre`）；原版 `aegisub` 的 177 个 TU 和 `libresrc` 的 3 个 TU 不在迁移范围。[本机 Ninja 源文件清单](../build/stage24a-retained-wx-tu.txt) 逐项列出这 254 个仍有 wx 参数的项目编译单元（不含第三方、PCH 生成步骤）。
- **回归**：重配、[Qt 单目标](../build/stage24a-qt-verified.log)、[全量双轨](../build/stage24a-full.log) 与 [四个测试可执行目标](../build/stage24a-test-build.log) 均退出 0。Qt 6.6.3、离屏软件渲染、隔离 `TEMP/TMP` 和 `QT_QPA_FONTDIR=C:/Windows/Fonts` 下运行 `meson test -C build --no-rebuild -j1 'qt-*'`，[17/17 PASS，退出 0](../build/meson-logs/testlog.txt)。覆盖 FFMS2 真实媒体、Dummy、libass 像素、关键帧和视觉工具。补充开启详细日志时，Stage 19B/20 都通过，且[记录了实际 XAudio2 启动](../build/meson-logs/stage24a-media.txt#L350)，不是静音降级；同一补跑中的 Stage 15B 子进程已退出 0，但其 stderr 检查不能接受全量调试输出，正式回归未开启该开关。

## Stage 23：5 个核心半成品弹窗补全（Properties / Dummy / Autosave / Video Details / ColorPicker）

基线 `feature@b34ae5b2a`（Stage 22 已封板）。修改只落在 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`，未提交。

- **原版核对**：
  - [dialog_properties.cpp](../src/dialog_properties.cpp)：8 个 Script Info 文本域（`Title` / `Original Script` / `Original Translation` / `Original Editing` / `Original Timing` / `Synch Point` / `Script Updated By` / `Update Details`）、`PlayResX/Y`、`LayoutResX/Y`（两个 From Video 按钮都按 DAR 换算显示尺寸）、`WrapStyle` 0–3、`ScaledBorderAndShadow`（`boost::iequals(...,"yes")`）、`YCbCr Matrix`（`resolution_resampler.cpp` 的 9 个只读选项）。原版 `OnOK` 逐字段比较，只有确有变化才 `Commit(_("property changes"), COMMIT_SCRIPTINFO)`。
  - [dialog_dummy_video.cpp](../src/dialog_dummy_video.cpp)：11 个分辨率预设、宽/高 1–100000、`Video/Dummy/FPS String`（小数或 `num/den`）、`Video/Dummy/Last/{Width,Height,Length}`、`Colour/Video Dummy/Last Colour`、`Video/Dummy/Pattern`，时长用 `Framerate::TimeAtFrame(length)` 实时显示，确认后把全部参数交给 `DummyVideoProvider::MakeFilename`。
  - [dialog_autosave.cpp](../src/dialog_autosave.cpp)：扫描 `Path/Auto/Save`，按版本时间倒序；双击版本即打开。Qt 版按任务要求只扫描该目录的 `.ass`，不扫描 Backup/recovered 目录，但同样按最后修改时间倒序。
  - [dialog_video_details.cpp](../src/dialog_video_details.cpp)：`File name` / `FPS` / `Resolution`（含 AR 约分）/ `Length`（帧数 + 时长）/ `Decoder`；Qt 版按任务扩展为完整只读信息 + Copy。
  - [dialog_colorpicker.cpp](../src/dialog_colorpicker.cpp)：光谱 + 色相条 + Alpha 条、RGB/HSV、ASS/HTML/Alpha、8×4 最近色（`Tool/Colour Picker/Recent Colours`）、新旧对比。Qt 版不移植屏幕取色器与 HSL 列。
- **Properties**：[`PropertiesViewModel`](../src/qt_ui/viewmodels/properties_vm.cpp) 新增 `scriptInfo`（固定白名单的 `[Script Info]` 快照）、`ycbcrMatrixOptions`（从 `MatrixNames()` 逐字复制的 `None`/`TV.601`/`PC.601`/`TV.709`/`PC.709`/`TV.FCC`/`PC.FCC`/`TV.240M`/`PC.240M`）、`videoResolution()` 与 `applyScriptInfo(QVariantMap)`。`applyScriptInfo` 只处理白名单字段、逐字段比较后写入，最后用 **`amend_id = -1` 单次** `COMMIT_SCRIPTINFO`；因此一次 `Ctrl+Z` 整体回退，未编辑的自定义 `[Script Info]` 字段不会丢。[`PropertiesWindow.qml`](../src/qt_ui/PropertiesWindow.qml) 重写为可滚动全字段表单，显式回填（坑 26），`From Video` 只改表单、不提交，OK 才批量应用；`Dump ASS` 保留。
- **Dummy Video**：[`VideoBridge::OpenDummy`](../src/qt_ui/video_bridge.cpp) 改为接收 FPS 字符串、RGB 与 pattern，并用原版 `DummyVideoProvider::TryParseFramerate` 解析 `24000/1001` 这类有理数；`VideoViewModel::openDummyVideoOptions()` 把参数交给 provider 后，按原键持久化并立即 `FlushOptions`，`dummyVideoDefaults()` 供对话框重开回填。新增 [`DummyVideoDialog.qml`](../src/qt_ui/DummyVideoDialog.qml)：11 个预设（非预设值显示 `Custom`）、宽/高、FPS、帧数、实时 `H:MM:SS.CC` 时长、颜色块（打开 ColorPicker）与棋盘格。无头/测试路径的无参快捷调用 `openDummyVideo(width,height,fps,length)` 保持原有暗色棋盘格行为。
- **Open Autosaved**：[`hotkey_commands.inc`](../src/qt_ui/hotkey_commands.inc) 登记 `subtitle/open/autosave`，[`Main.qml`](../src/qt_ui/Main.qml) 按 `default_menu.json` 放在 Open Subtitles 之后。[`DocumentViewModel`](../src/qt_ui/viewmodels/document_vm.cpp) 新增 `autosaveFiles()`（`Path/Auto/Save`、`*.ass`、按 mtime 倒序、返回文件名/路径/修改时间/大小）、`autosaveDirectory()` 与 `openAutosave()`。打开时走**未命名恢复文档**：`loadFromPath(..., asAutosave=true)` 保留内容但清空 `filePath`，显示名 `<原名>.ass [Autosaved]`，不写 MRU、不做原文件备份，避免把 `?autosave` 路径当成 Ctrl+S 的覆盖目标。[`AutosaveDialog.qml`](../src/qt_ui/AutosaveDialog.qml) 空目录显示提示并禁用 Open，双击/回车打开；打开前由 Main.qml 的 `requestAction("autosave", path)` 走统一 Dirty Guard。
- **Video Details**：[`VideoViewModel`](../src/qt_ui/viewmodels/video_vm.cpp) 暴露 `providerName`（Dummy / FFmpegSource+decoder）、`colorSpace`/`realColorSpace`、`videoDurationText`（总时长，按 `Framerate::TimeAtFrame(frameCount)` 计算）、`frameRateText`（CFR/VFR + external timecodes）、`aspectRatioText`（DAR + 原生比例 + 模式）、`displayWidth/Height`、`keyframeSourceText`（External/Provider/None）、`videoDetailsText` 与 `copyVideoDetails()`。新增 [`VideoDetailsDialog.qml`](../src/qt_ui/VideoDetailsDialog.qml)，14 行只读字段 + Copy/Close；打开时先 `refresh()` 再 `open()`（Material Dialog 的 `opened` 在入场动画后才发）。
- **ColorPicker**：新增 [`ColorPickerViewModel`](../src/qt_ui/viewmodels/color_picker_vm.cpp)（RGB/HSV/hex 转换、`#RGB` 展开、最近色去重并持久化到 `Tool/Colour Picker/Recent Colours`，上限 32）与全站复用的 [`ColorPickerDialog.qml`](../src/qt_ui/ColorPickerDialog.qml)：SV 色板/色相条/Alpha 条都是 Canvas + MouseArea，支持点击与拖动；RGB/HSV/Hex 数值联动；新旧色块对比；普通透明度（0–255）与 ASS 透明度（`&HAA`，00 不透明）两种模式；OK 时记录最近色并通过回调回填。[`StylesWindow.qml`](../src/qt_ui/StylesWindow.qml) 的 4 个色块点击即弹选，`StylesViewModel::setStyleColor()` 把颜色与不透明度合成**一条**提交；[`DummyVideoDialog.qml`](../src/qt_ui/DummyVideoDialog.qml) 背景色与 [`PreferencesWindow.qml`](../src/qt_ui/PreferencesWindow.qml) Colors 色块（与既有 hex 输入并存）也接入同一组件。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量双轨 `bash .build-tools/build_ninja.sh` 均 `EXIT 0`。新增 [Stage 23 集成测试](../src/qt_ui/stage23_integration_test.cpp)（`--stage23`，注册为 `qt-stage23-dialogs`），覆盖：Properties 全字段/From Video/单次撤销/自定义字段保留/ASS 重开、Dummy 自定义参数与配置持久化、隔离 `?autosave` 目录的中文文件倒序/空目录禁用/恢复副本不覆盖原文件/Dirty Guard、Video Details 的 VFR/外部关键帧/时长/AR/色彩空间与 Copy 剪贴板、ColorPicker 的 SV/Hue/Alpha 选色、RGB/HSV/Hex 联动、Recent Colors 持久化及 Styles/Dummy/Preferences 回填（一次撤销、无多余脏标记）。Qt 6.6.3 SDK、离屏软件渲染、可写 `TEMP`（本机用 `build/qt-test-tmp`）、`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**17/17 通过，退出 0**。设置 `AEGISUB_STAGE23_SCREENSHOTS` 可输出 `stage23-{properties,dummy-video,autosave,video-details,colorpicker}-{dark,light}.png`，本机已采集到 `.build-tools/stage23/`（不入库）。
- **已知差异**：
  - Properties 是一次性批次提交，而不是原版“逐字段比较后一次提交”的等价结果；行为与 Undo 粒度一致。表单用滚动容纳全部字段，700px 高窗口下 ScaledBorderAndShadow 下方的说明文字可能需要滚动。
  - Dummy 的视频名显示实际解析后的 FPS 字符串（如 `30000/1001`），原版是原始输入；非预设分辨率在预设下拉里显示 `Custom`（原版是空选择）。
  - Autosave 仅扫描 `Path/Auto/Save`（任务范围），不含原版的 `?user/autoback` `.ORIGINAL.ass` 与 `?user/recovered`；恢复文档使用 `[Autosaved]` 后缀且强制 Save As，这是有意的原文件保护，比原版“直接以 autosave 路径打开”更安全。
  - Video Details 的时长用 `H:MM:SS.CC`（原版 `GetAssFormatted(true)` 是毫秒）；DAR 行同时给原生约分比例与当前模式，显示尺寸按生效 DAR 计算。
  - ColorPicker 没有原版的屏幕取色器（eyedropper）与 HSL 列，ASS 输入框用 `&HAABBGGRR&` 预览代替可编辑的 ASS 字符串；最近色上限 32（与原版 8×4 一致），没有“清空最近色”按钮（VM 提供 `clearRecentColors()` 供测试/后续 UI 使用）。
  - 新文案（`From Video`、`Script Properties`、`Open Autosaved Subtitles...` 等）尚未进 po，实际显示英文；Material Dialog 有入场/退场动画，测试按 `visible` 轮询而不是固定延时。

## Stage 22：Rotate XY / Vector Clip / Perspective（视频视觉工具 8/8 齐备）

基线 `feature@589e11a57`（Stage 21 已封板）。修改只落在 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`，未提交。

- **原版核对**：
  - **Rotate XY**（[visual_tool_rotatexy.cpp](../src/visual_tool_rotatexy.cpp)）：拖动量 `delta = (mouse − drag_start) × 2`，`angle_x = orig_x − delta.Y`、`angle_y = orig_y + delta.X`；`Shift` 走 `Vector2D::SingleAxis()` 锁单轴，`Ctrl` 吸附 30°，写标签前 `fmod(angle + 360, 360)`，值用 `%.4g`。Qt 版按本阶段约定归一到 `[-180,180]`、最多 1 位小数（libass 内部同样对 360° 取模，二者渲染等价）；网格与三条坐标轴由 [gl_wrap.cpp](../src/gl_wrap.cpp) 的变换栈复刻：translate → video/script 缩放 → Z/X/Y 旋转（`zScale = PlayResY / layoutY`）→ `\fsc` → `\fax/\fay` → 透视除法（`w = z + 2500`）。
  - **Vector Clip**（[visual_tool_vector_clip.cpp](../src/visual_tool_vector_clip.cpp) + [spline.cpp](../src/spline.cpp)）：`\clip([scale,]m …)` / `\iclip(…)` 的 `m/l/b` 解析、`float_to_string(x,2)` 编码（最多 2 位小数去尾零）、`m/l/b` 游程前缀、坐标 = 绘制单位 ÷ `2^(scale-1)`；节点移动（`MovePoint`）、插点（closest t + 线段/三次贝塞尔 de Casteljau 分割）、删点（端点合并、控制柄降级为直线）、线↔贝塞尔转换逐条对照原版。路径与原版一样**隐式闭合**（闭合段参与命中与插点，但不写入标签）。
  - **Perspective**（[visual_tool_perspective.cpp](../src/visual_tool_perspective.cpp)，arch1t3cht）：四角 → 标签的正逆求解完整移植：`Solve2x2` 求透视系数 `z1/z3`、以屏幕平面作 `screenZ = 312.5 × PlayResY / layoutY` 归一、求 rotX/rotY/rotZ、求剪切与缩放，`pos = org + r0 − bbox.first × scale + 对齐偏移`；标签组 `\fax \fay \fscx \fscy \frz \frx \fry` 用 `WrapSetOverride`（等于样式默认值或 0 的标签删除）+ 恒写 `\pos`/`\org`。Qt 版只实现原版默认的 **org mode center**（org = 四边形中点），未移植 nofax/keep 两种 org 模式、环境平面（Surrounding Plane）与 `\xbord/\ybord/\xshad/\yshad` 重算。
- **[标签工具](../src/qt_ui/ass_tag_utils.cpp) 扩展**：`parseRotationXY` / `setRotationXYTags`（`\frx`/`\fry`，去重、缺省插入首个覆写块，`\frz` 与 `\t(...)` 内标签不动）、`parseShear`、`lineAlignment`；`VectorClipPath` + `parseVectorClip` / `setVectorClip` / `removeVectorClip` / `parseDrawing` / `moveVectorClipPoint` / `insertVectorClipPoint` / `deleteVectorClipPoint` / `convertVectorClipCurve` / `closestVectorClipPoint`（只改第一个矢量裁剪，普通矩形 `\clip(x1,y1,x2,y2)` 永不触碰）；`PerspectiveParams` / `PerspectiveContext` / `perspectiveTextToQuad` / `perspectiveQuadToParams` / `setPerspectiveTags` / `quadToUV` / `quadFromUV` / `quadIsConvex`（奇异、共线、自交返回 `valid=false`，绝不输出 `NaN`/`inf`）。
- **[VisualToolsViewModel](../src/qt_ui/viewmodels/visual_tools_vm.cpp)**：工具枚举扩到 9 个互斥模式（`Standard/DragPos/Move/RotateZ/Scale/RectClip/RotateXY/VectorClip/Perspective`）；新增 `rotX/rotY/shearX/shearY/vectorClipPath/vectorClipNodes/vectorClipInverse/vectorClipMode/perspectiveQuad/gridZScale/perspectiveGridScale`。拖动仍复用 Stage 12 的 `COMMIT_DIAG_TEXT` 合并提交：整次手势一条 Undo，实时刷新 EditBox/网格/libass（16 ms 合并）。**拖动期间不重新解析自己的矢量/透视内存状态**（标签只有 1–2 位小数，回读会让手柄逐帧漂移），松手 `endDrag()` 再从标签同步；perspective 的 `screenZ`、bbox 与样式默认值在切行/切工具/文档重载时重算，文本尺寸用 `QFontMetricsF`（对应原版 `Automation4::CalculateTextExtents` 的 GDI 度量）。
- **[覆盖层](../src/qt_ui/visual_overlay_item.cpp)**：仍与画面共用 `contentRect_`，`QPainter::Antialiasing`。Rotate XY 画 3D 参考网格 + X/Y 箭头 + 原点手柄与角度读数；Vector Clip 画闭合路径 + 圆/方手柄 + 贝塞尔控制柄虚线，`\iclip` 时用奇偶填充遮罩裁剪外区域；Perspective 画四角虚线四边形、中心平移手柄、透视网格与角点手柄。网格按原版 GL 视口裁到画面矩形内，不渗入黑边。交互：Rotate XY 任意点拖动（`Shift` 单轴、`Shift+Ctrl` 30°）；Vector Clip 拖节点、`Ctrl+左键` 插点、`Alt+左键` 删点、6 个子模式按钮、`\clip`↔`\iclip` 与清除；Perspective 拖四角（`Shift` 沿四边形透视轴吸附、`Ctrl` 中心对称、`Alt` 禁用吸附）、拖中心整体平移，非法/共线/自交四边形拒绝写标签。
- **工具栏/图标/热键**：[VideoPanel.qml](../src/qt_ui/VideoPanel.qml) 左侧 36 px 工具栏新增 3 个 28×28 工具按钮与 Vector Clip 子工具列（`drag/line/bez/conv/ins/del` + `clip/iclip` + `clear`，9 px 文本按钮，仍随 36 px 栏纵向滚动并可键盘滚动露出）。图标为 Google Material Symbols Outlined 官方 24 px SVG（固定提交 `10ecc14…`）：`3d_rotation.svg`（Rotate XY）、`polyline.svg`（Vector Clip）、`transform.svg`（Perspective；该提交没有 `perspective` 符号，取官方等价图标），已进 [resources.qrc](../src/qt_ui/resources.qrc) 与 [icons/README.md](../src/qt_ui/icons/README.md)，沿用 Apache-2.0 说明。[hotkey_commands.inc](../src/qt_ui/hotkey_commands.inc) 登记 `video/tool/rotate/xy`、`video/tool/vector_clip`、`video/tool/perspective`，直接采用 [default_hotkey.json](../src/libresrc/default_hotkey.json) 的 Video 默认键 `F`/`K`/`G`；默认 91 个命令 ID 已接 **81 个（89%）**，剩余缺口是 Help、`time/align`、Styling/Translation Assistant 与 `video/play/line`。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量双轨 `bash .build-tools/build_ninja.sh` 均 `EXIT 0`（`aegisub.exe` 与 `aegisub-qt.exe` 正常链接）。[ass_tag_utils_test.cpp](../src/qt_ui/ass_tag_utils_test.cpp) 增补三组纯 C++ 单测（旋转归一/去重/样式回退、矢量裁剪解析-序列化往返与节点增删改/矩形隔离、透视正逆往返 <1e-6、共线/自交拒绝、UV 往返）。新增 [Stage 22 集成测试](../src/qt_ui/stage22_integration_test.cpp)（`--stage22`，注册为 `qt-stage22-visual-tools`）：8 个 `video/tool/*` 热键与默认键位、9 个工具按钮与 3 个新图标、Rotate XY 拖动/`Shift` 单轴/一次撤销/libass 画面像素变化、Vector Clip 多边形创建/拖节点/`Ctrl` 插点/`Alt` 删点/线↔贝塞尔/`\clip`↔`\iclip`/清除/矩形隔离/一次撤销、Perspective 角点拖动/标签有限性/中文与 `\i1\fad` 保留/一次撤销/共线拒绝/200% 缩放 + Pan 与非方形 DAR（2:1）下 `contentRect` 映射与落点、窄视频高度下工具栏滚动。Qt 6.6.3 SDK（`QT_PLUGIN_PATH`、`QML_IMPORT_PATH`）、离屏软件渲染、隔离 `TEMP/TMP`、`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**16/16 通过，退出 0**。设置 `AEGISUB_STAGE22_SCREENSHOTS` 可输出 `stage22-{rotatexy,vectorclip,perspective}-{dark,light}.png`，本机已采集到 `.build-tools/stage22/`（不入库）。
- **已知差异**：
  - Rotate XY 只写 `\frx`/`\fry`（1 位小数、`[-180,180]`），原版是 `%.4g` + `[0,360)`；Qt 版不提供拖动 `\org` 三角手柄（原点跟随显式 `\org` 或字幕锚点）。
  - Vector Clip 的“闭合多边形”沿用原版隐式闭合语义，不额外写闭合段；没有原版手绘（freehand/freehand smooth）与框选（drag）子工具，只有拖动/直线/贝塞尔/转换/插点/删点 6 个模式；坐标按 2 位小数重写（与原版 `float_to_string(...,2)` 一致，但会损失更高精度的输入）。
  - 三个新工具都只写**活动行**（原版 `SetSelectedOverride` 会作用于全部选中行）；这与 Stage 12/14 的 Pos/Move/RotZ/Scale/Clip 既有实现一致，多选批量视觉编辑仍未做。
  - Perspective 只实现 org mode center；不写 `\xbord/\ybord/\xshad/\yshad`（原版会把描边/阴影按缩放带过去），因此缩放后描边粗细与原版略有差异；文本 bbox 用 `QFontMetricsF` 近似 `Automation4::CalculateTextExtents`，特殊字体的引导框可能略大/略小；`\fax=0` 等等于默认值的标签按原版规则**删除**。
  - 覆盖层网格是原版 GL 网格的等价复刻（同样的间距/衰减/透视），但原版的颜色数组实现只让部分线段可见，Qt 版按设计意图对称绘制；环境平面与 nofax/keep org 模式未画。
  - 离屏测试里 `QTest` 的窗口级鼠标事件不会路由到 `QQuickPaintedItem` 覆盖层（实测只到 viewport），因此 Stage 22 测试把 `QMouseEvent` 直接投递给覆盖层（`mapFromScene` 后发送），走的是同一套 `mousePress/Move/Release` 与 VM 路径；真实桌面输入仍由窗口路由，Stage 14 已做过桌面验收。

## Stage 21：EditBox 三边距、Time/Frame 按帧编辑、Show Original 与多选差异

基线 `feature@f43f8ae49`（Stage 20 已封板）。修改只落在 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`，未提交。

- **原版语义核查**：`SubsEditBox::MakeMarginCtrl` 每次文本变化都把选中行写一遍 `AssDialogue::Margin` 并提交 `COMMIT_DIAG_META`（多选传 `single_line = nullptr`）；Qt 版按任务约定把范围钳到 `0..9999`（原版是 `-9999..99999`）。`CommitTimes` 的 Start 会把 End 抬到 `max(newStart, 旧 End)`，End 会把 Start 压到 `min(newEnd, 旧 Start)`。`TimeEdit` 的 Start 用 `START`、End 用 `END`，Duration 帧数固定为 `endFrame - startFrame + 1`，按帧改 Duration 时 `End = TimeAtFrame(startFrame + frames - 1, END)`；这些换算全部走 Stage 19A 的**生效时基**（`VideoViewModel::framerateSnapshot()`，外部 Timecodes 或 provider 共用）。
- **三边距**：[`EditBoxViewModel`](../src/qt_ui/viewmodels/edit_box_vm.cpp) 新增 `marginL` / `marginR` / `marginV` 读写属性，单选与多选都经 `metadataTargets()` 批量写并各用独立 `field_key` 合并，最后一次 `Ctrl+Z` 整体撤销。QML 在时间行右侧提供零 inset 的 `L`/`R`/`V` 数字框；输入按 `0..9999` 钳制，失焦时按模型值回填。
- **Time / Frame**：新增 `byFrame` 与 `frameModeAvailable`。`byFrame` 只在 `framerateSnapshot().IsLoaded()` 且存在视频或外部 Timecodes 时可选；关闭视频/失去时基时 `hasVideoChanged`/`timecodesChanged`/`videoInfoChanged` 会把模式自动切回 Time 并禁用 Frame。Start / End / Duration 的 getter 在帧模式下返回整数帧号，setter 把帧号经 START/END 语义换回 `agi::Time` 后走 `COMMIT_DIAG_TIME`；显示切换本身不提交、不标脏。QML 时间框在失焦时会重新规范化。
- **Show Original**：新增 `showOriginal`（沿用原版配置键 `Subtitle/Show Original`）与只读 `originalText`。行首次变为活动行（或 New/Open 后）时按 `AssDialogue::Id` 捕获该行 `Text`，当前行编辑正文不更新它；切行、文档重载会重新捕获。QML 在主编辑左侧展开只读 `ScrollView + TextArea`（`surfaceContainerLow` 底色 + 边框 + 同一套 ASS 语法高亮），关闭时整块折叠不占空间；只读文本可选中、复制。
- **Edit Style 与多选差异**：Style 下拉旁新增 28×28 `edit.svg` 图标按钮（Material Symbols Outlined，沿用既有 Apache-2.0 说明）。`editActiveStyle()` 先把 `StylesViewModel` 定位到活动行样式再发 `styleEditorRequested`，[`Main.qml`](../src/qt_ui/Main.qml) 打开/复用 `StylesWindow`。`styleMixed` / `actorMixed` / `effectMixed` / `layerMixed` / `margin{L,R,V}Mixed` 在 `selectionCount > 1` 且选中行值不同时为真；Actor / Effect / 边距输入框显示 `<multiple>` 占位，Style 下拉旁显示 `<multiple>` 轻标签，批量写入后立即恢复。
- **紧凑布局**：[`EditBox.qml`](../src/qt_ui/EditBox.qml) 仍为两行工具条 + 正文。四区 1000×700 下 EditBox 实际约 160 px：边距/间距压到 8/4 px、正文最小高度 36 px，所有新增控件都有 `isEditBoxField: true` 焦点保护。Show Original 采用左右分栏而不是上下分栏，避免在 160 px 高度里再压缩正文；分栏容器用锚定的 `Item`（见坑 65）。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量 `bash .build-tools/build_ninja.sh` 均 `EXIT 0`。新增[Stage 21 集成测试](../src/qt_ui/stage21_integration_test.cpp)并注册为 `qt-stage21-editbox`（`--stage21`）：覆盖单行/多选边距、一次 Undo、越界钳制、ASS 保存重开、边距焦点隔离、VFR 生效时基下 Start/End/Duration 帧显示与修改、显示切换不标脏、关闭视频回退 Time、Show Original 捕获/切行/折叠/复制、Edit Style 打开并定位 StylesWindow、多选差异占位与批量写入。Qt 6.6.3 SDK、离屏软件渲染、隔离 `TEMP/TMP`、`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**15/15 通过，退出 0**。设置 `AEGISUB_STAGE21_SCREENSHOTS` 可输出 `stage21-editbox-dark.png` / `stage21-editbox-light.png`，本机已采集到 `.build-tools/stage21/`（不入库）。
- **已知差异**：边距钳制范围按任务约定为 `0..9999`，比 wx 版窄；新的 UI 文案（`Show Original`、`Time`、`Frame`、`Edit Style`、`<multiple>` 等）还没有进 po，实际显示英文；Show Original 采用左右分栏，而原版是正文上方；撤销会换入新的 `AssDialogue` 副本（Id 变化），因此 `originalText` 会按还原后的正文重新捕获，这一点比“首次选中时的文本”更贴近撤销后的实际文档。

## Stage 20：网格/视频右键菜单、视频 Pan 与高频音视频热键

基线 `feature@f0352211a`（Stage 19B 已封板）。修改只落在 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`，未提交。

- **网格右键全量接入**：[`SubtitleGrid.qml`](../src/qt_ui/SubtitleGrid.qml) 的 `subtitleGridRowMenu` 按 [`default_menu.json`](../src/libresrc/default_menu.json) 的 `grid_context` 顺序重排为 20 项（原版 23 项中覆盖 20 项，**87%**）：4 个插行、Duplicate、Split before/after、Swap、Join concatenate/keep first、Time continuous start/end、Fold create/toggle/clear、Cut/Copy/Paste/Paste Over/Delete。全部使用 30 px `ShortcutMenuItem`，快捷键列由 `hotkeyVM.menuShortcut(commandId, context)` 动态读取；菜单项只负责 `hotkeyVM.dispatch()`，实际行为仍由 [`hotkey_commands.inc`](../src/qt_ui/hotkey_commands.inc) 的 C++ 处理器执行。`grid/fold/create` 与 `grid/fold/clear` 补登记进热键表，折叠命令不再只由 QML 直接调用。原版 `grid_context` 中未实现的 `join/as_karaoke`、`recombine`、`audio/save/clip` 未放入 Qt 菜单。
- **视频 Pan**：[`VideoViewportItem`](../src/qt_ui/video_viewport_item.cpp) 新增 `panX`/`panY`，直接平移完整 `contentRect_`；画面、Overscan 遮罩、Slider 刻度和 6 个视觉工具继续共用唯一矩形，因此拖拽后 `\pos` 等脚本坐标映射不产生额外偏移。鼠标中键按下/拖动/释放与 wx `VideoDisplay::OnMouseEvent` 一致；`VideoViewModel::panBy()` 累计偏移，`resetPan()` 归零，视频打开/关闭也会重置。`Zoom In/Out` 按原版 `.125` 步进，用未取整的精确值保证 in/out 往返；缩放时 Pan 按比例缩放（对齐 `SetWindowZoom`）。
- **帧抓取**：[`VideoBridge`](../src/qt_ui/video_bridge.cpp) 新增 `DecodeFrameRaw()` 与 `DecodeSubtitlesOnly()`。`raw` 不调用 libass；`subs` 复用 `AsyncVideoProvider::GetSubtitles()` 的黑/白两帧透明度求解，输出透明底 BGRA（alpha 保留）；`composite` 沿用现有实时渲染路径。`VideoViewModel::saveFrameSnapshotToPath()` 用 `QSaveFile`（禁用 direct-write fallback）显式 `commit()` 写 PNG，支持中文目录；默认文件名为 `<视频名>_<序号>_<帧号>.png`（Dummy 用 `dummy`），目录取 `Path/Screenshot`（默认 `?video`，Dummy 回退用户目录）。`copyFrameSnapshot()` 把三种图像写入系统剪贴板；`video/copy_coordinates` 用 `VideoViewportItem::hoverScriptPoint()`（与视觉工具同一 `contentRect_` 映射）格式化 `x,y` 到剪贴板。
- **视频右键 8 项**：[`VideoPanel.qml`](../src/qt_ui/VideoPanel.qml) 的 `videoContextMenu` 按 `video_context` 顺序提供 Save/Copy composite、raw、subs 共 6 项，以及 Copy coordinates、Reset Video Pan（**8/8，100%**）；右键由 `VideoViewportItem::contextMenuRequested` 打开。`Video` 主菜单同步新增 `Reset Video Pan`。命令 ID 全部登记进热键表。
- **高频热键**：`video/frame/{prev,next}/{keyframe,boundary}`（关键帧读 `effectiveKeyframeFrames`，边界按 START/END 语义移动活动行）、`video/zoom/{in,out}`；Audio 的 Numpad 试听 `audio/play/selection/{before,after,begin,end}`、`audio/play/to_end`（全部经 `AudioViewModel::playRangeMs()/playFrom()`，before/after 保持原版固定 500 ms 语义）、`audio/commit/default`（提交并切下一行，按 `Timing/Default Duration` 重置新行）、`time/{start,length}/{decrease,increase}` 与两个 `/shift` 变体（每步 10 ms，单次 `COMMIT_DIAG_TIME`，可一次 Undo；Dialogue timing controller 本身忽略 shift_following，因此两个变体当前等价）；`edit/color/{primary,secondary,outline,shadow}`（`Alt+1..4`，在光标所在 override 块内更新或插入 `\1c`/`\2c`/`\3c`/`\4c`，重复颜色标签会去重，单次 `COMMIT_DIAG_TEXT` 可撤销）。默认热键表 91 个命令 ID 中已登记 78 个（**85.7%**）；剩余缺口是 3 个未实现的视觉工具、Help、Time align 与 Styling/Translation Assistant 专用命令。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe`、测试目标构建与全量双轨 `bash .build-tools/build_ninja.sh` 均退出 0。新增[Stage 20 集成测试](../src/qt_ui/stage20_integration_test.cpp)并注册为 `qt-stage20-interaction`：覆盖 20 项网格/8 项视频菜单 ID 与真实右键、菜单 Join/Swap/Create Fold/Split/Paste Over/Paste 与一次撤销、视频中键拖拽后 `contentRect` 位移与中心坐标映射、`video/pan_reset`、剪贴板坐标 `320,180`、composite/raw/subs 三种 PNG 的红字像素/透明度差异、中文路径 `QSaveFile` 写盘、默认命名、剪贴板图像、关键帧/边界跳转、缩放往返、Numpad 试听范围、时间微调单步 Undo、`commit/default` 下一行默认时长、四种颜色标签及 Alt+1 真实热键。Qt 6.6.3 SDK、离屏软件渲染、隔离 `TEMP/TMP`、`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**14/14 通过，退出 0**。设置 `AEGISUB_STAGE20_SCREENSHOTS` 可输出网格/视频右键菜单的深浅主题截图，本机已采集到 `.build-tools/stage20/`（不入库）；离屏 Popup 的材质背景不参与 `grabWindow()`，截图中菜单项文字与快捷键列可见、背景为窗口内容透出。
- **已知差异**：颜色命令不弹原版颜色选择器，直接用当前行样式的有效颜色插入/更新覆写标签（任务允许“颜色选择或插入”二选一）；网格菜单未包含原版三个未实现命令；视频/网格 Popup 的阴影/材质层在离屏截图中不呈现，不影响桌面运行。

## Stage 19B：音频卡拉 OK 音节切分与波形边界打轴

基线 `feature@c38ae3400`（Stage 19A 已封板）。修改只落在 `src/qt_ui/` 与本文件；未改原版 `src/` 与 `libaegisub/`，未提交。

- **复用原版模型**：[`ass_karaoke.cpp`](../src/ass_karaoke.cpp) 本来已编进 `ass_qt_core`（[meson](../src/qt_ui/meson.build) 的 `../ass_karaoke.cpp`），零 wx 依赖。新增的 [`KaraokeViewModel`](../src/qt_ui/viewmodels/karaoke_vm.cpp) 持有 `AssFile*`、`SubtitleGridModel*`、`AudioViewModel*`、`UndoManager*` 与 `std::unique_ptr<AssKaraoke>`；不复制/改写原版解析逻辑。
- **切分草稿**：进入 Karaoke 模式、切行、文档重载、外部 `COMMIT_DIAG_TEXT`/`COMMIT_DIAG_TIME`、Undo/Redo 后统一 `AssKaraoke::SetLine(active, true, true)`。`auto_split=true` 只在解析后仅 1 个音节时按 ASCII 空格预切分；`normalize=true` 按原版规则把总时长补到行尾或截断到行尾。`{\c...}` 等非 karaoke 覆写标签由原版 `ovr_tags` 保留。草稿只存在 ViewModel 中，未确认前不写 `AssDialogue::Text`、不标脏。
- **UTF-8 安全切分**：[`splitSyllableAtChar`](../src/qt_ui/viewmodels/karaoke_vm.cpp) 的入参是 QML `Text.positionAt()` 的 UTF-16 字符索引。先用 `QTextBoundaryFinder::Grapheme` 找到最近的**字素簇**边界（避免把代理对或「基字符 + 组合附加符」切开），再沿原始 UTF-8 字节逐个完整码点走到该边界的字节偏移，最后才调用 `AssKaraoke::AddSplit`。`joinSyllable(boundaryIndex)` 映射到 `RemoveSplit(boundaryIndex + 1)`。中文、`e` + U+0301 由 Stage 19B 测试覆盖。
- **确认/取消/标签**：`acceptSplit()`（`✓`）把 `AssKaraoke::GetText()` 写回 `AssDialogue::Text` 并 `commit_bridge` 提交 `COMMIT_DIAG_TEXT`（描述 `karaoke split`，单步可撤销）；`cancelSplit()`（`×`）只重新解析当前行、丢弃草稿，不提交也不标脏。`tagType` 为 `0=\k`、`1=\kf`、`2=\ko`；原版解析器会把 `\K` 归一为 `\kf`。切换标签按原版 `AudioKaraoke::SetTagType` 语义**立即确认并提交**（包括待确认的切分草稿），一次 `Ctrl+Z` 回到切换前。
- **音节边界打轴**：内部边界 `i` 位于音节 `i` 与 `i+1` 之间。`moveBoundary()` 把目标时间夹在 `[前一音节 start, 后一音节 start]`（最后一条边界夹到行尾），然后按原版 `(t + 5) / 10 * 10` 取整到 10 ms；`shiftFollowing=true`（`Ctrl` 拖）把后续边界整体顺移同一 delta，再逐条夹紧。拖动只改 `AssKaraoke` 草稿并实时重绘；松手或 `commitTiming()` 才写回 `Text` 并提交 `COMMIT_DIAG_TEXT`（描述 `karaoke timing`），一次手势 = 一条 Undo。零长音节（前后边界相同）夹紧后为 no-op，不触发 `SetStartTime` 断言。
- **纯切分草稿与时间草稿分离**：`hasPendingSplit`/`splitMode` 只表示切分草稿，`hasPendingTiming` 表示边界草稿；`commitTiming()`（`Enter`/`G`）只在有时间草稿时提交，不会单独吞掉一个未确认的纯切分草稿。若时间草稿与切分草稿同时存在，提交时一起写回（与原文 `GetText()` 一致）。
- **音节试听与切换**：[`AudioViewModel::playRangeMs()`](../src/qt_ui/viewmodels/audio_vm.cpp) 精准播放 `[startMs, startMs + durationMs)`，按音频总长夹紧并复用既有 XAudio2/静音降级路径；零长音节直接跳过并停止当前播放。`selectAndPlaySyllable()`、`prevSyllable()`/`nextSyllable()` 会在到达本行首/尾时跨到相邻字幕行（对齐原版 `AudioTimingControllerKaraoke::Prev/Next`）。
- **切分条 UI**：[`AudioPanel.qml`](../src/qt_ui/AudioPanel.qml) 在波形与 36 px 控制条之间展开 38 px 切分条，仅在 `karaokeMode` 时可见；音节文字使用 `Audio/Karaoke/Font Face`、`Font Size`（默认 `Verdana 9`）。点击字符边界插入切分、点击音节间竖线合并；右侧 `✓`/`×` 与 `\k`/`\kf`/`\ko` 复用 `ToolDialogButton`，深/浅主题都有明确选中态。底部控制条新增 28×28 `music_note` 模式切换按钮。
- **图标**：[`music_note.svg`](../src/qt_ui/icons/music_note.svg) 为 Google Material Symbols Outlined 官方 24 px SVG（固定提交 `10ecc14...`），沿用 [Apache-2.0 说明](../src/qt_ui/icons/README.md)、随 qrc 打包。
- **波形交互**：[`AudioWaveformItem`](../src/qt_ui/audio_waveform_item.cpp) 在 Karaoke 模式下读取 `Colour/Audio Display/Syllable Boundaries`（Preferences 的 Colors 组已加入该键；未启用覆盖时回退莫奈 `primary`）画点状内部边界，并用 `primary` 半透明色高亮 `activeSyllableIndex` 区间。关键帧紫线仍照常绘制，但拖动音节边界**不做关键帧吸附**。左键点音节选中，靠近内部边界 ±6 px 拖动（按住 `Ctrl` 顺移后续边界）；右键直接选中并试听。退出 Karaoke 模式会清掉拖拽状态，普通首尾红蓝线拖拽与 `Snap KF` 吸附完全恢复原路径。
- **热键**：[`hotkey_commands.inc`](../src/qt_ui/hotkey_commands.inc) 在 `Audio` 上下文接管原版默认键位：`time/prev`（`Left`/`Z`）、`time/next`（`Right`/`X`）、`audio/commit`（`Enter`/`G`）、`audio/play/selection`（`S`/`Space`，Karaoke 模式下播当前音节）、`audio/play/line`（`R`，播整行）。上述命令只在 `karaokeMode` 下启用（播整行仍沿用既有音频命令），焦点在 EditBox 时不会进入 `Audio` 上下文。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量 `bash .build-tools/build_ninja.sh` 均 `EXIT 0`。新增[Stage 19B 集成测试](../src/qt_ui/stage19b_integration_test.cpp)并注册为 `qt-stage19b-karaoke`：覆盖中文/组合字符 UTF-8 切分与合并、覆写标签保留、`✓` 写 `\k` 后一次 Undo、`×` 不标脏、`\k→\kf→\ko` 立即提交、10 ms 取整/不交叉/Ctrl 顺移/关键帧不吸附/零长安全、右键试听与 `Audio` 上下文热键，以及退出 Karaoke 后普通首尾打轴与关键帧吸附回归。Qt 6.6.3 SDK、离屏软件渲染、隔离 `TEMP/TMP`、`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**13/13 通过，退出 0**。设置 `AEGISUB_STAGE19B_SCREENSHOTS` 可输出 `stage19b-dark.png` / `stage19b-light.png`，本机已采集到 `.build-tools/stage19b/`（不入库）。
- **已知差异**：与原版一致不支持 `\kt`（它要求相邻音节首尾严格相接）；`Audio/Auto/Commit` 自动提交开关未接，边界始终在松手时提交一次；切分条用 `Flickable` 水平滚动，没有原版左右箭头的按住连滚；Karaoke 模式退出时会丢弃未提交的时间/切分草稿（不写文档）。

## Stage 19A：外部 Timecodes / Keyframes I/O、统一生效时基、Slider 刻度、Snap to Scene 与 AR / Overscan

基线 `feature@20956cb32`。修改只落在 `src/qt_ui/`；本步骤未提交、未改原版 `src/` 与 `libaegisub/`。

- **唯一生效时基**：[视频桥](../src/qt_ui/video_bridge.cpp)现在分别保存 provider 时基与 `effective_fps`。加载外部 Timecodes 覆盖后者；`Close Timecodes` 或打开新视频回退到 provider（无视频则未加载）。桥接的 `TimeAtFrame/FrameAtTime`（含 START/END）、`FPS()`、`FramerateSnapshot()` 全部读生效时基，因此 seek、播放、字幕渲染、`frameAtTimeMs/timeAtFrameMs`（帧模式 Shift Times）、Automation 快照与音频关键帧毫秒表共享同一映射。Dummy 视频也走这条路径。
- **原始帧号关键帧表**：桥接维护排序去重的 0-based `effectiveKeyframeFrames`（有视频时过滤 `[0, frameCount)`）与派生毫秒表（`TimeAtFrame(frame, START)`，钳零、升序去重）。`currentFrameIsKeyframe`、Slider 刻度与 Snap to Scene 直接对帧号二分，不再用毫秒表反查，避免 VFR 同毫秒碰撞与首帧 START 为负的边界。音频波形继续使用毫秒表，外部时基或帧表变化时由 `keyframeTimesChanged` 重算并推送。
- **Timecodes / Keyframes I/O**：复用 `libaegisub.a` 的 `agi::vfr::Framerate`（v1/v2 读）与 `agi::keyframe::Load`（Aegisub v1 / XviD / DivX / x264 / WWXD qpfile）。写盘不复用 `agi::io::Save`：Timecodes 按 v2 生成（有视频时补足到 `frameCount`，并保留原文件条目数，绝不截短），Keyframes 写 Aegisub v1（`fps 0` + 帧号），两者都经 `QSaveFile`（禁止 direct-write fallback）先写同目录临时文件再显式 commit；目标被占用/只读时保留旧字节、返回错误，且不会触发析构重命名异常。
- **生命周期与关联**：加载成功覆盖数据、把路径记入 Qt `mru.json` 的 `Timecodes`/`Keyframes` 列表，并重算 `[Aegisub Project Garbage]` 的相对 `?script` 路径（不碰 `Video File`）；失败保留原数据/路径、从对应 MRU 移除并显示错误；关闭只清关联、不删 MRU，回退 provider 数据；另存只加 MRU、不改当前关联。新开视频重置两项外部覆盖；打开 ASS 时先开视频再加载非空关联；ASS 另存后按新目录重算相对路径。空字段只在视频本次发生变化时才 Close（对齐原版 `LoadUnloadFiles`）。
- **菜单与命令**：`Video` 菜单按 [default_menu.json](../src/libresrc/default_menu.json) 顺序补 `Open/Save/Close Timecodes File` + Recent、`Open/Save/Close Keyframes` + Recent、`Set Zoom`、`Override AR` 子菜单与 `Show Overscan Mask`；命令 `timecode/{open,save,close}`、`keyframe/{open,save,close}`、`video/aspect/{default,full,wide,cinematic,custom}`、`video/show_overscan`、`time/snap/scene` 全部登记进[热键表](../src/qt_ui/hotkey_commands.inc)。`Preferences → Video` 新增 `Show keyframes in slider`（`Video/Slider/Show Keyframes`，默认 true）。
- **Slider 刻度**：[VideoPanel](../src/qt_ui/VideoPanel.qml)在进度条上按 0-based 生效帧号画 1px 细刻度，受配置实时控制；不会吞掉滑块的鼠标事件。
- **Snap to Scene**：`Timing → Snap to Scene`（默认 `Ctrl+5`）无阈值吸附：有视频、关键帧非空且有选中行时启用；取包含当前帧的 `[prev, next)`（正好落在关键帧时该帧为 prev；首关键帧前 `prev=0`；末关键帧及之后 `next=frameCount`），所有选中行设为 `TimeAtFrame(prev, START)`…`TimeAtFrame(next-1, END)`，单次 `COMMIT_DIAG_TIME`。与原版的差异：首关键帧前的 START 在原版会写入约 −20 ms，Qt 钳到 0，避免 ASS 出现负时间。
- **Override AR**：[视频桥](../src/qt_ui/video_bridge.cpp)暴露 provider DAR 与解码画面 W/H；打开视频时若 provider DAR > 0 按原版进入 Custom，否则 Default。预设 4:3 / 16:9 / 2.35，Custom 接受小数、`:`/`/`/`x`/`X` 比例或分辨率，范围 0.5–5.0，模式与值写入 `Video AR Mode/Value` 并随文档恢复/保存。`VideoViewportItem` 只按生效 AR 重算完整 `contentRect_`（Fit 与 200% 都按“原生高度 × 缩放、宽度 = 高度 × AR”），画面、视觉工具覆盖层与 Overscan 全部继续共享该矩形，不改源帧或 `PlayRes`。
- **Overscan Mask**：`Video/Overscan Mask`（默认 false）绑定菜单勾选并在 Preferences 之外即时生效。按原版 BBC 比例基于完整 `contentRect_` 绘制、位于画面之上/视觉工具之下、随视口裁切：`AR > 1.75` 时外框每侧 `3.5%/3.5%`（93%×93%）、内框 `10%/5%`（80%×90%）；其余外框 `3.3%/3.5%`、内框 `6.7%/5%`。200% 缩放时仍锚定完整画面矩形，不用裁切后的可见区域重算。
- **验证**：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量双轨均退出 0。新增[Stage 19A 集成测试](../src/qt_ui/stage19a_integration_test.cpp)并注册为 `qt-stage19a-timecodes`，覆盖 VFR v2 加载后的 fps/seek/帧映射/音频关键帧毫秒、Aegisub v1 与 WWXD 关键帧、坏文件保留状态并从 MRU 移除、关闭回退、Unicode 路径写出、只读目标失败不损坏旧文件、ASS 相对关联与重开恢复、Snap to Scene 四种边界与一次撤销、`KF` 帧号判定、Slider 刻度开关、AR 预设/Custom/非法值、Fit 与 200% 的 `contentRect`、Overscan 可见性与覆盖范围。Qt 6.6.3 SDK、离屏软件渲染、隔离 `TEMP/TMP` 下 `meson test -C build --no-rebuild -j1 'qt-*'`：**12/12 通过，退出 0**。设置 `AEGISUB_STAGE19A_SCREENSHOTS` 可输出 `stage19a-dark.png` / `stage19a-light.png`，本机已采集到 `.build-tools/stage19a/`（不入库）。
- **已知差异**：Dummy 视频 provider 不报告 DAR，因此打开 Dummy 仍是 Default（真实视频才按 DAR 进入 Custom）；Overscan 遮罩用 Canvas 矩形带近似原版的圆角多边形，比例与层级一致但拐角不是样条曲线；外部时基不会改写视频自身的帧内容缓存键（解码仍按帧号）。

## Stage 18B：共用热键表与 Hotkeys 设置页

- Qt 只读打包原版默认表；有效的 `?user/hotkey.json` 整体替代默认表。热键路由用 `agi::hotkey::Hotkey::Scan`，顺序为启用时的 `Always`、焦点上下文、`Default`；错误配置启动时回退，不在启动时覆写用户文件。保存先用原版 `SetHotkeyMap` 写入同目录临时区并校验，再原子更新用户文件，保留未接管的条目；恢复默认也不删除这些条目。
- [主窗口](../src/qt_ui/Main.qml)的命令菜单与键盘共享 [C++ 注册表](../src/qt_ui/hotkey_commands.inc)。菜单提示只显示当前上下文实际可用的绑定；原版无对应命令的少量 Qt 动作以 `qt/` 区分。原版默认文件不加 Qt 专用键位：例如行删除是 `Ctrl+Delete`，快跳属于字幕网格和视频，`Ctrl+Space` 聚焦视频定位控件。正文保留本地的 `Shift+Enter`，按原版软换行选项插入 `\n` 或 `\N`。
- [Preferences](../src/qt_ui/PreferencesWindow.qml)在 Interface 下提供 Hotkeys 页，可按上下文、命令或键位查找，录制、添加或删除绑定，检查同上下文冲突并恢复默认。`Always` 开关沿用 `Audio/Medusa Timing Hotkeys`。
- [集成测试](../src/qt_ui/stage18b_integration_test.cpp)入口为 `--stage18b`，注册为 `qt-stage18b-hotkeys`，覆盖重新绑键、解绑、冲突、恢复、独立进程重读、未知命令保留、Always、焦点和修饰键隔离。IME 验证使用 Qt 合成的预编辑和提交事件，不等同于 Windows 原生输入法手测。

验收：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与无参数全量双轨构建均退出 0。显式构建 Qt 测试目标后，用 Qt 6.6.3 和离屏软件渲染执行 `meson test -C build --no-rebuild -j1 'qt-*'`：**11/11 通过，退出 0**。设置 `AEGISUB_STAGE18B_SCREENSHOTS` 可输出 `preferences-hotkeys-light.png` 与 `preferences-hotkeys-dark.png`；本机已采集到 `.build-tools/stage18b/`（不入库）。

## Stage 18A：Preferences 与分组颜色覆盖

基线 `feature@630a4af68`。本期不迁移 Hotkeys（留给 18B）。修改限定于 Qt 前端和本交接文档。

- [Preferences](../src/qt_ui/PreferencesWindow.qml) 新增 Automation 页和 Interface 下的 Colors 页，保留现有页面编号。Automation 的 Include、Autoload 是 `|` 分隔的路径串；Include 随脚本加载和重载读取，Autoload 在启动与手动 Rescan 时读取，不在保存设置时扫描。Trace Level 约束 Lua 数字日志，无等级日志不筛。Base 和 Autoreload Mode 不提供控件。
- [Timing 命令与快跳](../src/qt_ui/Main.qml)：Add Lead In/Out 用配置毫秒调整选中行，钳制起点，实际改动单次提交并可撤销；Alt+Left/Right 只在有视频且不在文本输入时按配置快跳。[网格](../src/qt_ui/SubtitleGrid.qml) 与 [EditBox](../src/qt_ui/EditBox.qml) 即时使用字体设置；网格 CPS 与编辑器计数共用忽略选项，CPS 警示随阈值即时重绘。
- [颜色配置](../src/qt_ui/viewmodels/preferences_vm.cpp) 把四组开关存于 Qt 的 `qt-theme.ini`，原版 RGB 与视觉遮罩 alpha 仍用 `Colour/*` 键写到 `config.json`。关闭覆盖立即恢复主题但保留自定义值。覆盖只更新渲染，不改变全局主题或文档。
- [新增集成测试](../src/qt_ui/stage18a_integration_test.cpp) 使用现有测试入口 `--stage18a`，注册为 `qt-stage18a-preferences`。设置 `AEGISUB_STAGE18A_SCREENSHOTS` 可输出 Automation、Colors、Interface 及高 CPS 网格的深浅两套截图；本机已输出到 `.build-tools/stage18a/`（不入库）。

验收：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 和无参数全量双轨均退出 0。显式构建 Qt 测试目标后，用 Qt 6.6.3 SDK 的插件及 QML 路径、隔离 `TEMP/TMP` 和 `QT_QPA_FONTDIR=C:/Windows/Fonts` 执行 `meson test -C build --no-rebuild -j1 'qt-*'`：**10/10 通过，退出 0**。Windows 离屏未指向字体目录时，Qt 会告警，且依赖字体字宽的点击验收可能失败。若源码已经变更但 Ninja 仍不重新编译，先比对改动文件与目标文件的时间戳，再刷新实际改动的 Qt 源文件以避免链接旧对象。

## Stage 17C：ASS 行折叠与双索引网格

基线 `feature@9427263ce`。折叠存储仍使用原版 `[Aegisub Extradata]` 与对话行 `{=N}` 引用；`_aegi_folddata` 值为 `side;collapsed;id`，由原版 ASS 读写器处理磁盘格式。

- [折叠引擎](../src/qt_ui/fold_state.cpp)通过端点栈验证严格嵌套，交叉时沿用原版的先闭合配对规则，起点决定收起状态。同 ID 的后续完整配对可独立操作。无效或孤立标记不参与可见性，普通加载不会改写它们；清除命令移除相应折叠引用，不动其他 Extradata。可见起点下方的隐藏范围含终点。
- [网格模型](../src/qt_ui/viewmodels/subtitle_grid_model.cpp)以完整文档行维护 `lineCount`、`activeRow` 和选区；只有 Qt 模型的 `rowCount()` 和网格滚动使用可见索引。`#` 始终显示文档行号。Shift+点击以两条可见端点选取连续文档区间。查找或显式定位到隐藏行时，一次提交展开其所有收起祖先；打开 ASS 恢复界面时不改写折叠，若保存的活动行不可见，则定位到可见的祖先起点。收起隐藏活动行时也移到可见起点，保留文档选区。
- [字幕网格](../src/qt_ui/SubtitleGrid.qml)有主题折叠栏、隐藏行计数、嵌套引导线；右键可创建、切换和清除，网格聚焦时 Enter 切换，EditBox 的 Enter 不受影响。[Subtitle 菜单](../src/qt_ui/Main.qml)提供全开、全关和全部清除。实际修改通过 `COMMIT_FOLD` 单次提交，支持 Ctrl+Z / Ctrl+Y。

验收：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量双轨均退出 0。集成测试目标默认不构建，先用同一脚本显式构建 `src/qt_ui/qt-stage15-integration-test.exe`，再在 Qt 6.6.3 SDK、离屏软件渲染及隔离 `TEMP/TMP` 下运行 `meson test -C build --no-rebuild -j1 'qt-*'`：**9/9 通过，退出 0**。[Stage 17C 测试](../src/qt_ui/stage17c_integration_test.cpp)覆盖嵌套、无效端点、菜单与网格快捷键、撤销重做、ASS 往返、EditBox、隐藏行查找、排序和删除。设置 `AEGISUB_STAGE17C_SCREENSHOTS` 后可输出深浅主题的完整窗口与网格裁图，本机位于 `.build-tools/stage17c/`。ASS 正常保存和自动保存均只在写出副本中剔除未引用的折叠条目，避免把旧状态写回磁盘。

## Stage 17B：Windows 字体收集器

基线 `feature@ef71a4403`。File → Fonts Collector... 在 Attachments... 下方，按需打开独立的莫奈主题窗口。支持检查、复制到指定目录、复制到字幕目录（未保存时禁用）、打包 ZIP。沿用 `Tool/Fonts Collector/Action` 和 `Path/Fonts Collector Destination`，支持 `?script`、`?user`、`?data`。

- [ViewModel](../src/qt_ui/viewmodels/fonts_collector_vm.cpp)在 GUI 线程取得 `AssFile` 深拷贝（补拷工程属性），后台扫描和导出，排队追加日志；运行时不允许再次启动、切换模式或关闭。收集不提交文档、不影响撤销。Qt 界面可切换英中，扫描日志保留原版诊断。
- [窄桥](../src/qt_ui/fonts_collector_bridge.cpp)复用原版 `FontCollector` 和 GDI/DirectWrite 定位物理字体；wx 头只进入带 PCH 的 `ass_qt_core`。复制使用 Unicode 路径，递归创建目录，不覆盖同名文件。ZIP 用 zlib 写 STORE/DEFLATE 和 UTF-8 条目名，不调用 wx ZIP API；仅在邻接临时文件写完并刷新后替换目标。归档不支持 ZIP64；不区分大小写的条目名冲突会拒绝整个归档。
- 验收：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe`、全量双轨均退出 0。Qt 6.6.3 SDK、离屏软件渲染、隔离临时目录下，`meson test -C build --no-rebuild 'qt-*'` **8/8 通过，退出 0**。新增[集成测试](../src/qt_ui/stage17b_integration_test.cpp)验证 Arial 物理路径、缺字体和缺字形、注释跳过、中文目录和字幕目录复制、同名跳过、ZIP 结构与 CRC/原字节、锁定 ZIP 不损坏旧文件、配置复启与四组中英深浅像素断言。设置 `AEGISUB_STAGE17B_SCREENSHOTS` 可保存四张截图，本机输出在 `.build-tools/stage17b/`。未实机操作原生浏览对话框。

## Stage 17A：条件选行、覆盖粘贴和附件

基线 `feature@9d1f2199e`。三个入口按原版菜单顺序加入，使用现有 Material 莫奈主题和翻译服务。没有改原版 wxWidgets 源码或 `libaegisub`。

- [Select Lines](../src/qt_ui/SelectLinesDialog.qml)：非模态单实例，关闭保存 `Tool/Select Lines/*`。匹配只读扫描全部事件，保留原始 ASS 标签；正则无效时保留选区，空结果保留活动行，其余按文档序选择后备活动行。不提交文档。Apply 生效后 Cancel 不撤回。
- [Paste Lines Over](../src/qt_ui/PasteOverDialog.qml)：`Ctrl+Shift+V` 仅在主窗非文本输入焦点触发。按原 11 位字段顺序补齐旧 10 位掩码（默认仍只选 Effect）。单选从活动行向下，多选按文档序覆盖选中行，不插行或改变选区；仅 OK 保存字段并以一次 `COMMIT_DIAG_FULL` 提交。
- [Attachments](../src/qt_ui/AttachmentsDialog.qml)：复用 `AssFile::Attachments`、`InsertAttachment` 与 ASS UU 解码。导入和删除各单次提交，已打开窗口随撤销和重载刷新。提取不提交；拒绝路径成分与保留设备名，用 `QSaveFile` 检查写入和提交。批量提取拒绝重名和已存在目标，每个文件原子写入，不承诺整批原子性。

验收：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 和全量双轨均退出 0。[Stage 17A 集成测试](../src/qt_ui/stage17a_integration_test.cpp)覆盖选行匹配、重启配置、覆盖粘贴真实快捷键与撤销，以及[附件回归](../src/qt_ui/stage17a_attachments_test.h)的 Unicode 路径、ASS 往返、提取字节一致、路径穿越和撤销。以 Qt 6.6.3 SDK 插件/QML 路径和隔离 `TEMP/TMP` 运行 `meson test -C build --no-rebuild 'qt-*'`，7/7 通过，Stage 17A 用例 stderr 为 0 字节；原有 Stage 16A/16B 用例仍有故意触发的 Automation 日志和 Qt 平台警告。`AEGISUB_STAGE17A_SCREENSHOTS` 指向 `.build-tools/stage17a/` 时采集 6 张英中离屏截图（不入库）。原生文件选择器的系统窗口按钮未作实机验收。

## Stage 16B：Automation 交互与导出

基线 `feature@89da9b583`。Qt 宏、过滤器配置和导出使用单任务工作线程；选择、视频时基、关键帧与项目属性在启动时取值，字体度量和对话框在 GUI 线程处理，日志与进度限频更新。只有宏成功且文档版本未变才写回并提交；取消和错误丢弃事务。导出仅处理副本，采用独立临时目录和原子目标替换。

| 原版源码 | 契约核查 |
| --- | --- |
| [auto4_lua_dialog.cpp](../src/auto4_lua_dialog.cpp) | 控件通用 `name/hint/x/y/width/height`，坐标从 0 起、跨度默认 1。`label` 不回传字段；`edit/textbox` 用 `text` 覆盖 `value`，回传字符串；`intedit` 整数范围、`floatedit` 浮点范围与 `step`；`dropdown` 用 `items/value` 并回传文本；`checkbox` 用 `label/value` 并回传布尔。`color`/`coloralpha` 返回 `#RRGGBB`/`#RRGGBBAA`，A 为 ASS 透明度；原版 `alpha` 是普通文本，Qt 对合法值统一为 `#AA`。默认 OK 返回空字符串，自定义按钮返回标签，取消返回 `false` 与即时表单值。 |
| [auto4_lua_progresssink.cpp](../src/auto4_lua_progresssink.cpp) | 文件参数顺序是标题、目录、文件、通配符；`open` 加多选（默认 false）及必须存在（默认 true），`save` 加 `dont_prompt`（默认 false）。取消返回 `nil`，多选路径表从 1 起。进度使用 0–100、任务、标题、取消查询，日志支持优先级和 Lua 格式化。 |
| [auto4_lua.cpp](../src/auto4_lua.cpp)、[ass_export_filter.cpp](../src/ass_export_filter.cpp)、[ass_exporter.cpp](../src/ass_exporter.cpp)、[dialog_export.cpp](../src/dialog_export.cpp)、[default_menu.json](../src/libresrc/default_menu.json) | File 菜单另存为之后、最近字幕之前，无默认快捷键。默认优先级从高到低、同优先级按登记顺序，用户可调整实际执行顺序。配置回调接收只读字幕和既有选项；处理回调接收可写副本与选项。Qt 支持 ASS/SRT 和原编码列表（原版 ASS 格式只读 SSA，不将它列为导出格式）；移植不依赖 wx 的 Fix Styles，未接需要 wx 配置和时码上下文的 Transform Framerate。 |

七个官方脚本中 `karaoke-auto-leadin.lua` 不调用 `dialog.display`，实际在选中行间插入 lead-in，另用测试夹具覆盖确认/取消。`kara-templater.lua` 实际注册优先级 2000 的 Karaoke template；测试与自定义配置过滤器串联，检查 Windows-1252 输出和实时文档不变。Qt 原生文件选择的多选模式要求文件存在；同时请求多选且允许不存在时，Qt 通过连续文件选择收集路径，再返回 Lua 路径数组。Windows offscreen 测试使用完整 Qt QML 模块路径；保存结果注入回退会在日志明确标记。

合入前加固：导出使用 Qt 在独立临时目录显式写入并检查刷新，最终以禁用直接写入回退的 `QSaveFile::commit()` 替换目标，不再调用可能在析构中提交的原版写入器。忙碌时关闭主窗会取消当前任务、收起其表单和文件选择器，任务结束后重走脏文档确认。Reload、Remove、Rescan 统一清理失效过滤器选项；打开的导出窗口按 ID 保留有效行的勾选和顺序。测试覆盖 ASS 透明度 `00`/`FF` 和非法输入、Windows 拒绝重命名且原目标字节不变、已开窗口刷新、干净与脏文档续关。

验证记录：Qt 单目标和全量双轨构建通过。使用 Qt 6.6.3 SDK 插件与 QML 路径、隔离 `TEMP/TMP` 跑完整 Meson，6 项 Qt 全过；全项目 13/14，原版 `gtest main` 仍有 18 项 `lagi_acs` 失败（与 Stage 13 已知结果一致），命令退出 1、命令级 stderr 为 0 字节。两个原生保存对话框在 offscreen 仍有结果注入回退，未实机验证保存、取消和覆盖确认按钮，不作为桌面验收结果。

原版权限诊断：在同一普通 `build/data/file` 上，链接现有原版库以及从未修改的 Windows 权限源码重新编译，均对相对和绝对路径抛出 `ReadDenied`。独立 Win32 探针使用同一个令牌和安全描述符，零化 `GENERIC_MAPPING` 时读取被拒，填入 `FILE_GENERIC_READ`、`FILE_GENERIC_WRITE`、`FILE_GENERIC_EXECUTE`、`FILE_ALL_ACCESS` 后通过；[原版实现](../libaegisub/windows/access.cpp#L35)没有初始化该结构。在 Git 忽略目录内仅初始化映射并重新链接原有测试对象，原版套件从 336/354 改善到 345/354；剩余 9 项为写权限断言。在同一隔离对照中，再把 `LABEL_SECURITY_INFORMATION` 加入文件安全描述符查询，原版 354 项全部通过，未修改或跳过任何断言。该对照不是正式 Meson 门禁。本阶段不修改原版权限代码，也不跳过原版测试。

## Stage 16A：Automation 4

基线 `feature@b6c0ea5da`。Qt 仅补链根 Meson 已定义的 `libluabins`；LuaJIT 已在公用 `deps`，原生 Lua 模块已编入 `libaegisub`。Qt 在 `main.cpp` 组装 Automation ViewModel，不构造 wx `agi::Context`。

- **原版核查**：[default_menu.json](../src/libresrc/default_menu.json) 将 `A&utomation` 放在 Audio / View 之间；[menu.cpp](../src/menu.cpp) 生成 `am/meta`、分隔符及按 `/` 分层的宏；[default_hotkey.json](../src/libresrc/default_hotkey.json) 没有 `am/*` 默认快捷键。Qt 显式提供重扫自动加载目录的菜单项，不绑定新快捷键。静态文字走现有实时目录和助记符归一化。
- **目录**：[default_config.json](../src/libresrc/default_config.json) 的 `Path/Automation/Autoload` 与 `Path/Automation/Include` 都先搜索 `?user`，再搜索 `?data`，按 `|` 分隔。Windows `?data` 是可执行文件所在目录，`?user` 走实际配置目录（含 Qt 回退或覆盖）；开发构建仅在 `?data` 对应目录不存在时识别源树。`include` 先搜索执行脚本所在目录，再搜索配置目录；内置模块由已有 libaegisub Lua 模块预载。脚本管理器手动加载的条目在当前会话保留。
- **脚本契约**：[auto4_lua.cpp](../src/auto4_lua.cpp)、[auto4_lua_assfile.cpp](../src/auto4_lua_assfile.cpp) 和七个官方入口的核查确认：全文索引依次为 Info、Styles、Events，注释是 `class=dialogue` 加 `comment=true`。Clean Tags / Strip tags / Add edgeblur 需要行表读写；Automatic karaoke lead-in 需要有序选区与校验；Make fullwidth 依赖 Unicode 模块；Karaoke Templater 依赖 `karaskel`、负索引插行、卡拉 OK 解析与文本度量，并与 Clean Tags 一同注册导出过滤器；Select overlaps 需要 MoonScript、`ipairs` 和执行后的绝对选区。
- **提交规则**：校验用只读快照，缺少活动行时传 `nil`；运行用独立工作快照，缺少活动行传 `0`。错误和 `aegisub.cancel()` 丢弃工作副本（包括 extradata），处理成功才发布变更并通过现有 UndoManager 单次提交。重复 `set_undo_point` 在本阶段提供最终名称，不拆分 Undo。纯选区、不变写回都不创建撤销记录。进度和对话框为 Stage 16B 占位，导出过滤器仅记录注册信息。
- **收口**：选区和字幕提交只使菜单校验缓存失效，脚本重载及语言切换只重建菜单骨架；打开 Automation 菜单时才校验失效缓存。直接运行只校验该宏。外部样式提交和 Undo/Redo 会回填打开的样式表单；表单自身的连续编辑不会重复回填。

## Stage 15B 后续：Windows 播放、语言与启动

基线 `feature@8b172c2c1`。Qt 版使用独立的 [XAudio2 播放器](../src/qt_ui/xaudio2_player_qt.cpp)，在专用 MTA 线程管理设备、音源和播放控制；视频保留 28×28 图标按钮，音频当前行使用 58×28 图标加文字按钮。

- `View → Language...` 和 `Preferences → General` 共用 `App/Language`，切换立即刷新当前 QML，重启后沿用选择。[翻译服务](../src/qt_ui/viewmodels/translation_service.cpp)优先匹配 `.mo` 原键，再按去助记符的键查找；显示去掉 `(&X)` 和单个 `&`，`&&` 还原为字面 `&`。简中另补 Qt 菜单用的“时间”“视图”和“去除标签的文本”，不改原版词库。
- [音频画布](../src/qt_ui/audio_waveform_item.cpp)将当前行的起止坐标分别夹在视口内，只在右边界大于左边界时绘制选区底色；波形列用相同的半开区间着色。波形和频谱共享底色选区逻辑。
- [Meson](../src/qt_ui/meson.build)只为正式 Qt 应用启用 Windows GUI 子系统，MSVC 仍用 `mainCRTStartup` 调用标准 `main(argc, argv)`；无头测试目标不变。`dumpbin /headers` 检查正式产物为 `2 subsystem (Windows GUI)`。
- Qt 单目标和 wx + Qt 双轨构建均退出 0。Meson 的四项 Qt 测试全部通过（本机显式设置 SDK 的 `QT_PLUGIN_PATH` 和 `QT_QPA_FONTDIR=C:/Windows/Fonts`）；[集成测试](../src/qt_ui/stage15b_integration_test.cpp)覆盖精确优先、助记符与字面 `&`、实时切换和重启后的八栏主菜单及字幕菜单四个子菜单。
- [桌面验收](../.build-tools/stage16-seal/gui-20261125-213024-41896/desktop.log)：Windows UI Automation 验证八栏依次为文件、编辑、字幕、时间、视频、音频、视图、帮助，字幕下拉 12 项均为中文。波形三行像素检测的底色选区为相对 x=151–248，红蓝标记位于 x=150/250，蓝线以右恢复未选中底色。独立 `--audio` 打开 WAV 并实际播放；[`--video` 回归](../.build-tools/stage16-desktop/20261125-213115-21844/acceptance.log)验证视频推进、暂停、定位、关闭和独立当前行播放。两条路径的 Core Audio 会话峰值约 0.250，桌面实例均退出 0。

## Stage 15B：多页 Preferences 与 Tier 1 菜单

基线 `feature@7a0f62002`。[Preferences](../src/qt_ui/PreferencesWindow.qml)分为 General、Appearance、Audio、Video、Interface、Backup、Advanced (FFMS2)；设置通过[配置模型](../src/qt_ui/viewmodels/preferences_vm.cpp)连接原版 `agi::Options`，即时写入 `config.json`。Appearance 保留动态 OKLCH 色板和十六进制主色。播放跟随、吸附和字幕同步即时联动；视频自动载音及 FFMS2 解码线程、Unsafe Seeking 在打开媒体时应用。

- File、Video、Audio 的 Recent 在成功打开文件后更新，通过 `?user/mru.json` 保存 Unicode 路径；重开字幕遵循未保存更改确认。
- Subtitle 新增按视频帧插入、Stripped Text 排序、只重排选区的八字段排序及两行交换；Timing 新增整组选区平移至当前帧。实际变更各生成一条撤销记录。
- Video 新增 `Ctrl+G` 帧号/ASS 时间码跳转、视频详情及 Fit/50%/100%/200% 缩放。预览裁切不改变视觉工具使用的完整视频坐标矩形。
- View 的四种布局仅变更面板可见性；三种标签模式仅改变网格显示，不写回 ASS 文本。Help 的 Log Window 查看、复制或清空内存环形缓冲，stderr 筛选规则不变。
- [无头集成测试](../src/qt_ui/stage15b_integration_test.cpp)使用真实 QML 和临时用户配置，验证高亮、正文字号、滚动跟随、字幕同步与撤销上限即时生效，子进程重启重读配置；另覆盖三类中文路径 Recent、插行/排序/交换/平移与撤销、跳转、视图、标签、200% 缩放定位拖拽以及日志的显示、复制和清空。

**审查修复与封板验证**：每次修改保存仅对可无损写回的 `.ass` 原地保存；其他格式和定时自动保存只写 ASS 恢复副本，保留原文件及脏标记。首次打开真实视频时按需补写文档缺失的 PlayRes；切换视频时替换旧自动音轨，保留手动音源。ASS 往返保存音视频关联路径、活动行、网格滚动、帧号和缩放。可见区域可直接拖出新矩形裁剪。配置写盘失败有提示且可重试，FFMS2 日志级别兼容原版大小写并支持全部档位。

[回归测试](../src/qt_ui/stage15b_integration_test.cpp)覆盖两种 SRT 自动保存、PlayRes 写盘、连续有声视频、界面状态和媒体往返，以及 200% 裁切下不同 PlayRes 的定位和矩形裁剪。Qt 单目标、wx + Qt 双轨均退出 0；显式使用 Qt SDK 插件目录的 [Meson 复测](../build/meson-logs/stage15b-seal.txt)共三轮 12/12 通过，所有测试进程和配置重启子进程退出 0、stderr 为空。

## Stage 15：原版菜单与高频编辑命令

基线 `feature@276856d8b`，本阶段按双轨构建和 Qt 验收封板。Qt 主菜单按 Stage 15 支持范围对齐[原版菜单](../src/libresrc/default_menu.json)和[默认快捷键](../src/libresrc/default_hotkey.json)，Automation 留待 Stage 16。按本阶段约定，`Delete` 删除字幕行、`Ctrl+Space` 播放活动行音频；`Alt+Up` / `Alt+Down` 只注册快捷键，不出现在主菜单。

- [主菜单](../src/qt_ui/Main.qml)依次为 File、Edit、Subtitle、Timing、Video、Audio、View、Help。普通项、图标项、勾选项和子菜单入口均复用 [ShortcutMenuItem](../src/qt_ui/ShortcutMenuItem.qml)（30 px / 13 px）；Options 使用 16×16 齿轮，勾选框 14×14。`Ctrl+D` / `Ctrl+Shift+D` 只用于按帧拆行，`Ctrl+1` / `Ctrl+2` 按视频 START/END 映射跳活动行首末帧；新增 `F3` 和 `Alt+O`，不再绑定 `Ctrl+J`。Spectrum / Waveform 共享同一状态并互斥。
- [网格模型](../src/qt_ui/viewmodels/subtitle_grid_model.cpp)按选中行顺序复制标准 `Dialogue:` / `Comment:`，支持原版字幕行与普通文本粘贴；从活动行后插入并选中新行。键盘剪贴板命令只在主窗口的非文本焦点触发。拆行按原版帧边界分配当前帧，帧在原行外时追加该帧的副本；合并取选中行时间跨度，Concatenate 以 `\N` 连接，Keep First 保留首行正文。帧卡点、相邻连续化、七种稳定排序和多选移位均单次提交；重排跟随原活动行及选区。
- [重采样窗口](../src/qt_ui/ResampleDialog.qml)支持输入目标分辨率、From Video 和 Esc。[重采样 VM](../src/qt_ui/viewmodels/resample_vm.cpp)一次提交脚本头、样式与字幕；字号、描边、阴影以 Y 比例缩放，边距按轴缩放。[标签工具](../src/qt_ui/ass_tag_utils.cpp)缩放 `\pos`、`\move`、`\org`、矩形裁剪和绝对 `\fs`，保留 move 时间、相对字号、向量裁剪、其他标签和自动化模板代码。未接入原版的宽高比策略和色彩转换。

**构建与验证**： [Qt 单目标](../.build-tools/stage15/build-qt-final.log)、[wx + Qt 双轨](../.build-tools/stage15/build-dual.log)均 `EXIT 0`；[Qt 单测](../.build-tools/stage15/test-qt.log) `3/3` 通过（ASS 标签、语法高亮、音频频谱）。首次受限构建不能读取既有 zlib 目录；切换到完全权限后完成构建，未更改 Windows 文件权限。

- Windows UI Automation 已核对八栏菜单和子菜单顺序，96 DPI 下普通、图标、勾选及子菜单行均为 30 px；验证合并、连续化、Start Time 排序、两方向移位、视频首末帧跳转、两种拆行及一次撤销。1280×720 → 1920×1080 已验证持久化脚本分辨率、字号 20 → 30、描边/阴影、边距和 `\pos(160,100)` → `\pos(240,150)`，一次撤销整体恢复。[通过的桌面用例及截图](../.build-tools/stage15/20261125-101511-49716-Light/acceptance.log)，[最终构建对菜单高度和排序/移位的复测](../.build-tools/stage15/20261125-102317-53504-Light/acceptance.log)。完整通过的测试实例退出 0，stderr 只有普通文档加载/保存记录。后续 Windows 复跑受前台激活限制，改由[无头 Qt 集成测试](../src/qt_ui/stage15_integration_test.cpp)补齐：在真实主窗注入按键，验证标准 Dialogue/Comment 剪贴板往返、剪切/粘贴单次撤销、EditBox 文本焦点隔离、Alt+O 打开 Options、F3 选中下一个匹配行，以及 Ctrl+3/4 卡到 Dummy Video 帧边界并逐步撤销。Meson Qt 用例合计 4/4 通过，集成测试退出 0、stderr 为空；最终双轨构建退出 0。

## Stage 14：视频视觉工具进阶（M3 路线 B）

基线 `feature@4e9e36abb`，本阶段未提交。Qt 视频栏工具依次为 Std / Pos / Move / RotZ / Scale / Clip。36 px 工具栏复用 28 px 紧凑按钮和 18 px SVG；空间不足时纵向滚动，键盘聚焦时自动露出目标按钮。三个新增图标均为 [Google 官方 Material Symbols Outlined](https://github.com/google/material-design-icons/tree/10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7/symbols/web)，来源与 Apache-2.0 许可见[图标说明](../src/qt_ui/icons/README.md)。

- [ASS 标签工具](../src/qt_ui/ass_tag_utils.cpp)按原文区间编辑顶层覆写标签，保留中文、非目标标签及 `\t(...)` 内容。Move 把 `\pos` 原位转换为 `\move`（已有 Move 时保留其六参数时间窗口），清除冲突的定位标签；RotZ 支持 `\fr`、`\frz`、样式默认角和 `\org`；Scale 分轴回退到样式，并在写入时钳到至少 1%。新标签数值最多保留一位小数，旋转写入归一到 ±180°。
- [视觉工具 ViewModel](../src/qt_ui/viewmodels/visual_tools_vm.cpp)沿用 Stage 12 的提交链：行选择、文档重载、提交和撤销同步状态；拖动期间 `COMMIT_DIAG_TEXT` 即时更新 EditBox、网格，libass 按 16 ms 合并刷新，松手补画末态。同一手势复用合并 ID，一次 Ctrl+Z 恢复拖动前文本。
- [视频覆盖层](../src/qt_ui/visual_overlay_item.cpp)与预览共用视频实际绘制区域和脚本坐标映射。Move 有起终点和虚线箭头，未设路径时先显示向画面内偏移的终点，Shift 锁主轴；RotZ 以 `\org`（若有）或字幕锚点为中心，按 `atan2(-dy, dx)` 取逆时针正角，Shift 吸附到 15°；Scale 的右、下、右下手柄分别控制 X、Y、等比缩放，Shift 也可保持初始比例。
- 构建：Qt 应用目标及 wx + Qt 全量双轨均退出 0；更新后的 ASS 标签单测已显式重建。Meson 的 `qt-ass-tag-utils`、`qt-ass-highlighter`、`qt-audio-spectrum` **3/3 通过**（`EXIT 0`）。受限模式首次构建命中既有 zlib 读取限制，使用正常完整文件权限构建通过，未更改文件权限。

- Windows UI Automation + 截图均通过：[深浅主题总日志](../.build-tools/stage14/20261125-091739-10948/acceptance.log)、[Move 终点补测](../.build-tools/stage14/20261125-091938-11952/acceptance.log)。Move 起终点均实测按住时更新 EditBox、网格和 libass；拖终点在暂停的路径中段验证，不改起点且不遗留 `\pos`。逆时针拖动产生 `\frz59.5`，黄色 libass 字幕图形的屏幕主轴约 −61.2°（屏幕 Y 向下），覆盖层射线同向。X 杆将 93×13 px 画宽放大到 165×13 px，角手柄等比放大到 151×21 px。每次拖动一次 Ctrl+Z 即恢复原文和干净标题。深浅主题六个工具 SVG、143 px 高视频区滚动、Pos/Clip 实时刷新及撤销均通过。所有验收实例 `APP_EXIT=0`，stderr 仅正常加载记录。截图及复测脚本仅在 `.build-tools/stage14/`。

## Stage 13：动态主题、图标、ASS 高亮与频谱

本阶段基线 `feature@9c6654f40`。接口及验收约定：

- 全应用共用 `themeVM`：`seedColor` 默认 `#00BCD4`，`darkMode` 默认 true，使用 `?user` 配置自动保存恢复。用 OKLCH 在 sRGB 色域内推导 `primary/onPrimary/primaryContainer/onPrimaryContainer`、`secondary/secondaryContainer/onSecondaryContainer`、`surface/surfaceContainerLow/surfaceContainer/surfaceContainerHigh/surfaceContainerHighest`、`onSurface/onSurfaceVariant/outline/outlineVariant`、`rowActive/rowSelected/rowAlt/rowComment`、`danger/warning/kfLine`。`radiusSmall/radiusMedium/controlHeight/menuBarHeight/statusBarHeight` = 4/6/32/28/24。`presetColors` 含 Cyan #00BCD4、Blue #3B82F6、Violet #8B5CF6、Sakura #EC4899、Mint #10B981、Amber #F59E0B。Appearance 支持开关、色卡、自定义 #RRGGBB。
- 图标资源约定：Google Material Symbols，`qrc:/icons/<name>.svg`。名称：`play_arrow pause stop skip_previous skip_next zoom_in zoom_out graphic_eq equalizer near_me open_with crop close add content_copy delete search settings music_note`。
- `AssSyntaxHighlighter` 在 EditBox 文本上区分括号、块内标签/参数/颜色、块外 `\N/\n/\h`、错误括号。根据 darkMode 与 primary 换色，不产生文档提交或撤销步骤。
- `AudioBridge::ComputeSpectrum`：256 或 512 点 Radix-2 FFT、Hann 窗、对数 dB 归一化、越界列为零；`audioVM.spectrumMode` 默认 false。视口热力图独立缓存，保留打轴、关键帧、播放头与吸附。Audio 菜单 Spectrum Mode 与 Wave / Spec 共用状态。
- UI 验收：青蓝深色启动；Appearance 选 Sakura/Mint、切浅色，自定义值重启恢复；截图主窗口及面板、图标、深浅主题 ` {\fad(300,300)}第一行\N中文` 与多余/未闭合括号；确认主题切换不产生脏标记或 Undo；440Hz 频带、关键帧和选区红蓝线、拖动与一次 Ctrl+Z；Stage 12 `\pos`、`\clip` 与核心读写撤销回归。退出码和 stderr 单独检查。

### 实现与验证记录

- OKLCH 保持色相和感知亮度，对超出 sRGB 色域的颜色二分降低色度。Qt 配置独立写入 `?user/qt-theme.ini`，不更改 wx 配置；样式颜色和实际视频像素不是界面主题的一部分。
- 图标来自 [Google Material Symbols Outlined 官方源码（固定提交）](https://github.com/google/material-design-icons/tree/10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7/symbols/web)，采用 **Apache-2.0**。18 个 24px SVG、[许可证](../src/qt_ui/icons/LICENSE)和[来源说明](../src/qt_ui/icons/README.md)随 qrc 打包。本机 Qt 6.6.3 部署含 `Qt6Svg.dll`、`imageformats/qsvg.dll` 和 `iconengines/qsvgicon.dll`，不需要额外字体。
- 高亮复用 `TokenizeDialogueBody`，将 UTF-8 字节位置换算为 UTF-16 排版位置。Qt 6.6 的 `TextArea` 也会将纯格式重排广播成 `textChanged`；主动换色时仅临时屏蔽编辑器的对外信号，保留文档排版刷新。初始回填结束前不向文档写回。单测使用真实 QML `TextArea` 统计事件，并检查中文/代理对、错误标记、正文及撤销历史。
- 频谱采用 512 点 Hann 窗和 Radix-2 FFT，幅度映射到 −80…0 dBFS，对数频率轴低频在底部。画布按音源、可见采样范围、列数和解码进度缓存 Indexed8 图像；换色仅更新色表，播放头和拖线仅重绘叠加层。C++ 测试调用真实 `AudioBridge::OpenDummy/ComputeSpectrum`，覆盖 440 Hz 主峰、归一化、首尾部分窗口、越界、空区间和关闭音源。
- 构建：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 对应 Qt 目标链接成功；`bash .build-tools/build_ninja.sh` 全量 **EXIT 0**（含 wx `aegisub.exe`）。三个阶段相关测试 `qt-ass-tag-utils`、`qt-ass-highlighter`、`qt-audio-spectrum` 的执行文件均 **EXIT 0**。

- Windows UI Automation：以 168 DPI 启动带中文 ASS、关键帧视频、48 kHz / 440 Hz 单声道 WAV 的四区主窗。实际截图 1750×1225：[默认青蓝深色](../.build-tools/stage13/01-cyan-dark.png)、[Appearance 选 Sakura](../.build-tools/stage13/02-sakura-appearance.png)、[Sakura 主窗](../.build-tools/stage13/03-sakura-dark.png)、[Mint 浅色](../.build-tools/stage13/04-mint-light.png)。截图下四分之一区域出现最多的颜色分别从 `#111719` 变为 `#1C1316`、`#EDF6F1`。换色后标题保持干净，Ctrl+Z 不改变字幕；[错误括号](../.build-tools/stage13/05-brace-errors.png)有独立截图。`#8734AB` 和浅色设置在[重启后恢复](../.build-tools/stage13/06-custom-restart.png)。
- [频谱截图](../.build-tools/stage13/07-spectrum-440.png)：440 Hz 亮带实测位于绘图区自上而下约 66.6%，符合该对数频轴的预期；同时识别起止红蓝线和紫色关键帧线。拖动改变打轴，一次 Ctrl+Z 还原起止时间及干净状态。Stage 12 的 `\\pos` 拖动、写盘、撤销，以及[矩形裁剪](../.build-tools/stage13/08-stage12-clip.png)拖动及一次撤销均通过。主题、重启与媒体三个实例的真实 `APP_EXIT=0`；stderr 仅正常的文档 loaded/saved 信息，无 QML、图标或媒体告警。
- 最终[桌面验收日志](../.build-tools/stage13/acceptance.log)另核对 `Wave` 默认选中、工具栏切 `Spec` 后菜单勾选、菜单取消后工具栏回到 `Wave`。截图在桌面前台采集，按每张 9×7 个采样点检查窗口属于测试进程。
- **原版套件例外**：额外运行 `meson test -C build --no-rebuild --suite Aegisub`，三个 Qt 测试全过；原版 `gtest main` 使用系统 TEMP 时为 327/354，失败集中在 `lagi_acs`（18）和 `lagi_audio`（9）。将 `TEMP`、`TMP`、`TMPDIR` 指向可写的 `build/stage13-gtest-temp` 后，音频专项 **24/24，EXIT 0**；重建夹具并用同样环境运行完整套件，原版最终 **336/354，EXIT 1**，剩余 18 项全部是 `lagi_acs`。在 `build` 工作目录中夹具 `data/file` 存在，但用未包含 Qt 改动的原版测试 EXE 单独运行 `--gtest_filter=lagi_acs.CheckFileRead` 仍失败。未变更原版源码、测试断言或系统权限，不能将整个项目测试套件标为全绿。
- 复测入口：[Windows 测试脚本](../.build-tools/stage13/run.ps1)。使用本机既有 Stage 6 字幕和 Stage 11B 测试视频，创建隔离配置与 440 Hz WAV，不读写用户真实配置。该机系统 TEMP 下的 ffms2 索引/主题文件不可可靠写入；验收使用 `build` 下的独立运行目录。该目录的截图/日志/临时脚本已从 `src/qt_ui/tests/stage13/` 整体移出到 gitignore 的 `.build-tools/stage13/`（仓库内不再混入 `.png`/`.log`）。

### S14：音视频打开闪退修复（2026-11-25）

- **现象**：受限环境（低完整性令牌，或 `%LOCALAPPDATA%`/`%APPDATA%` 不可写）下打开任意视频/音频约 1.6s 后进程 `0xC0000409` 闪退；Windows 事件日志固定同签名（`ucrtbase.dll+0xA527E`），本机 5 个 WER dump 的 `ProcessIntegrityLevel` 全部是 `0x1000`。
- **根因**（详细机制见坑 56–59、61）：`?local/ffms2cache` 建目录失败 → `CHECKED_CALL` default 分支 `LOG_D` 写出 GBK「存取被拒。」→ Windows `EmitSTDOUT` 按 UTF-8 转码抛 `agi::charset::BadInput` → `dispatch::Queue::Async` 在 worker 上 `rethrow_exception` → Qt 版 `invoke_main` 直通且无 catch → `std::terminate` → `abort()`。`FFMS_Init` 时序、中文路径均不是本次崩因（后者是独立的打不开 bug，见坑 60）。
- **修复**（只改 `src/qt_ui/`，不动 `src/` 与 `libaegisub/`）：① `aegisub_core.cpp` 给 `invoke_main` 的 thunk 加 `try/catch`；② 用 no-throw 的 `StderrLogEmitter` 替代 `EmitSTDOUT`（原始字节写 stderr，默认只 Warning 以上）；③ 启动时无条件用 `QDir` 准备 `?local` 与 `?local/ffms2cache`，不可写时按「默认 → exe 旁 `.qt_local` → `%TEMP%\Aegisub-qt\local`」回退（写权限用临时文件真实探测；`AEGISUB_QT_CONFIG_DIR` 模式不回退）；④ `GetCacheFilename()` 的建目录改为非抛 `std::filesystem::create_directories`，失败只写数字错误码；⑤ `ProbeTracks` 前移 `FFMS_Init`、RAII `FFMS_CancelIndexing`、整体 try/catch，`VideoBridge::LoadSubtitles` 与 CLI `--video/--audio` 补 catch（含 `agi::Exception`）；⑥ `FlushOptions` 补 `catch (agi::Exception)`——复测中抓到的第二个同签名崩溃点（退出时写配置失败）。
- **验收环境说明**：DSH exec shell 及其子进程是 **Low Integrity（`S-1-16-4096`）**，实测 `%APPDATA%`/`%LOCALAPPDATA%`/`%TEMP%` 的 `CreateFileW` 均为 `ERROR_ACCESS_DENIED`、只有仓库工作区可写——正好等同用户原始崩溃环境，所以复测直接走 `.qt_local` 回退分支；桌面双击（Medium IL、AppData 可写）不会走回退。
- **验收结果**（重新构建的 `build/src/qt_ui/aegisub-qt.exe`）：裸环境 `--video` / `--audio` / `--video`（含音轨）三个场景均 **ExitCode=0、无 0xC0000409、无 `could not create the ffms2 cache directory`**，`.qt_local/ffms2cache/*.ffindex` 正常写出，视频画面 + libass 字幕、音频波形均正常（[视频+字幕](../.build-tools/diag-s14/lead/verify_final/s1_bare_video.png)、[波形](../.build-tools/diag-s14/lead/verify_final/s2_bare_audio.png)、[四区](../.build-tools/diag-s14/lead/verify_final/s3_bare_video_audio.png)）；`AEGISUB_QT_CONFIG_DIR` 对照组 ExitCode=0；两级 `?local` 都不可写的最坏情况优雅报错、ExitCode 仍 0；`aboutToQuit` 写配置失败场景（`.qt_user/config.json` 变目录）ExitCode=0 且只打 `Failed to flush options` 告警。`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量 `bash .build-tools/build_ninja.sh` 均 **EXIT 0**。
- 复现与验收资产在 `.build-tools/diag-s14/`（不入库）；本阶段临时截图/日志/脚本已从 `src/qt_ui/tests/stage13/` 移到 `.build-tools/stage13/`。

### P4：Windows 中文路径复测（2026-11-25）

- `bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe`、全量 `bash .build-tools/build_ninja.sh`（wx + Qt）和 `qt-audio-spectrum-test.exe` 均 **EXIT 0**。原版 wx 源文件、`libaegisub/` 和第三方库未改动。
- Windows 桌面测试未设置 Aegisub/Qt 覆盖环境变量，素材目录及 ASS、含音轨 AVI、独立 WAV 文件名均包含中文和空格。ASS 编辑后保存到原文件，独立进程重开逐字匹配；仅给 `--video` 即显示视频与自动加载的音轨波形，同帧有/无 ASS 的截图对照确认 libass 绘制字幕；独立 WAV 波形和频谱均有实际像素输出。四次裸环境应用退出均为 **ExitCode=0**，无媒体路径错误或闪退。
- 本机 `?local` 回退到中文程序目录里的 `.qt_local`。冷缓存时，含音轨 AVI 只生成一个 287 B `.ffindex`，视频和自动音轨共用；重开时文件名、大小、SHA-256 和创建时间不变，只有原版 `Touch()` 更新的修改时间变动。单独开启诊断日志后，两路分别读取 287 B，未触发索引写入。独立 WAV 生成另一个 121 B 索引。
- 本机证据：[测试日志](../.build-tools/p4-unicode/verified-中文/run.log)、[视频与字幕及波形](../.build-tools/p4-unicode/verified-中文/02-av-first.png)、[独立音频频谱](../.build-tools/p4-unicode/verified-中文/05-audio-spectrum.png)、[缓存清单](../.build-tools/p4-unicode/verified-中文/after-audio-cache.json)。

### 工具栏与 Follow Playhead（2026-11-25）

- [紧凑按钮](../src/qt_ui/CompactIconButton.qml)统一使用 18×18 SVG、零 inset/padding、主题前景和选中背景；禁用图标降低不透明度，纯图标动作保留无障碍名称与提示。音频工具条优先保留传输、缩放、Wave/Spec 与跟随按钮，状态文字按宽度收起；视频文件名在预览内截断，窄栏帧号与时码换行。辅助窗调整最小尺寸、面板间距和选中态对比度；ASS 对齐格按数字小键盘排列。Qt 6.6 裸部署用显式 Material `ToolTip`，避免附加式提示在运行时懒加载报 `QQmlComponent: Component is not ready`。
- [Follow Playhead](../src/qt_ui/viewmodels/audio_vm.cpp)默认开，Audio 菜单和音频工具栏同步切换。画布将实际宽度同步给 ViewModel；播放期间左越界或超过 85% 时翻页，目标位置为 `playhead - 15% × visibleMs` 并夹在音频范围内。普通 16 ms 播放 tick 仅刷新叠加层；跨页才刷新采样视口并复用已有 FFT 缓存机制。本次验证了实际翻页行为，未做持续帧率基准测试。
- 构建：Qt 目标、wx + Qt 全量、三项 Qt 核心回归（ASS 标签、语法高亮、FFT）均 **EXIT 0**。全部 23 个 SVG 在 QML、QRC 和磁盘上逐项相符；从应用 `PATH` 排除 Qt SDK，保留部署目录自带的 `Qt6Svg.dll` 和 `qsvg` 插件，应用仍能渲染图标。
- Windows 桌面：Cyan 深色与 Mint 浅色各采集主窗和七个辅助窗的原生 1000×700 客户区，两套均通过媒体传输/视觉工具、音频工具、样式按钮、查找及设置图标像素检查。12 秒独立 WAV 在 800 px/s 验证波形和频谱：开关打开后两者约前翻 2.6 s，播放头留在画面内；关掉后标尺像素无位移，播放头越出视口。桌面实例退出码均为 0，stderr 无 QML 或运行时错误。
- 本机证据：[双主题验收记录](../.build-tools/ui-follow/evidence/20261125-011329-82070e6b/acceptance.log)、[Cyan 主窗](../.build-tools/ui-follow/evidence/20261125-011329-82070e6b/cyan-dark-main.png)、[Mint 主窗](../.build-tools/ui-follow/evidence/20261125-011329-82070e6b/mint-light-main.png)、[Follow 验收记录](../.build-tools/ui-follow/evidence/20261125-010905-6e5adb42/acceptance.log)。最终构建另通过 [P4 中文路径回归](../.build-tools/p4-unicode/ui-follow-final-中文/run.log)：ASS 保存重开、带音轨视频、独立 WAV 和索引重用均正常。截图与临时测试脚本仅在被忽略的 `.build-tools/` 中。

- 像素精修：视频与音频底栏统一为 36 px，28×28 px 按钮上下各留 4 px；`Snap KF` 与 `XAudio2` 控件边界实测相隔 10 px。
- 普通、图标及勾选菜单项统一为 30 px 行高、13 px 字号，前置 SVG 为 16×16 px，勾选框为 14×14 px。Windows 96 DPI 特写验证通过，Qt 目标和双轨全量构建均退出 0。

## 1. 当前进度总览

| 阶段 | 提交 | 内容 |
|---|---|---|
| 0 | — | 本地构建基线：VS18 + meson + ninja，`build/` 可编译原版 `aegisub.exe` |
| 1 | `12b2f16b4` | Qt 前端骨架：`aegisub-qt` 目标、QML 窗口、qrc、`aegisub_core`、ViewModels 基础 |
| 2 | `0a6a5cd61` | `AGENTS.md` 项目规则 |
| 3 | `b6095b638` | 桥接 `AssFile`：`PropertiesViewModel` 读写 `[Script Info]`，`dumpAss()` 打印 |
| 4 | `101661e54` | `SubtitleGridModel`（`QAbstractListModel`，O(1) 索引）+ 只读字幕网格 |
| 5 | `785db8cbd` | 行选中 `activeRow`、`EditBoxViewModel` 双向编辑、`EditBox.qml`，网格实时刷新；本文件 |
| 6 | `0c6882011` | 真实 `.ass` 读写（`AssParser` + `AssSubtitleFormat`，方案 B shim）、`DocumentViewModel`、菜单栏 + `FileDialog`、脏标记/标题、`modelReset` 同步 |
| 7 | `acdcb2065` | `AssFile::Commit` 统一提交总线 + 轻量 `UndoManager`（快照栈、合并提交、`isModified`）+ 脏标记改由撤销位置推导 + Edit 菜单 / `Ctrl+Z`·`Ctrl+Y` + 未保存确认框；新增 `commit_bridge`（隔离 wxString） |
| 8A | `b5278c711` | 网格行操作 `insertBefore`/`insertAfter`/`duplicateRow`/`deleteRow`（走 `COMMIT_DIAG_ADDREM`，原生 Undo/Redo）+ 网格右键上下文菜单 + `Subtitle` 菜单 4 项 + 焦点隔离快捷键（`Delete`/`Insert`/`Ctrl+D`） |
| 8B | `8061f69d5` | EditBox 补齐核心字段（`Comment`/`Layer`/`Style`/`Actor`/`Effect`/`Duration`）+ `availableStyles` + 时长联动 + Enter 键盘流（`Enter` 提交并下一行、`Shift+Enter` 插 `\N`，由 C++ 键过滤器实现）；`EditBox.qml` 重排为两行顶栏 + 正文区 |
| 9A | `04e26bb7c` | 网格多选（`selected_rows_`/`anchor`/`isSelected` role/`selectionCount`、`selectSingle`/`toggleSelect`/`selectRange`/`selectAll`）+ 批量行操作与批量元数据（单次 Commit、一次撤销全部）+ `SearchViewModel`/`SearchDialog.qml` 查找替换（正则/字段/选区范围、`Replace All` 单次提交） |
| 9B | `ae2cd9d97` | **M1 终章**：样式管理器（`StylesViewModel` + `StylesWindow.qml`：增删复制/改名联动字幕行、字体字号颜色对齐边距、实时预览）+ 主窗口竖直 `SplitView` + 紧凑菜单栏（28px + 快捷键提示列，`ShortcutMenuItem.qml`）+ 24px 底部状态栏（行数/选区/编码/版本） |
| 10A | `3e3739f34` | **M2a 视频预览**：`av_qt_core` 静态库（原版 ffms2 / Dummy 视频 provider + libass 字幕 provider + wx 隔离桥 `video_bridge`）+ `VideoViewModel` / `VideoViewportItem` / `VideoPanel.qml`：加载真实视频或 Dummy 视频 → libass 实时渲染当前 `AssFile` → 逐帧定位 / 拖动 / 播放 → 编辑与撤销实时重绘画面 |
| 10B | 本次工作区改动（未提交） | **M2b 音频波形（M2 收官）**：`av_qt_core` 增加原版 ffms2 音频 provider 与 XAudio2 player；新增 `audio_bridge`（解码→16bit mono→RAM 缓存、峰值提取、XAudio2/静音降级、区间播放）+ `AudioViewModel` / `AudioWaveformItem` / `AudioPanel.qml`（Aegisub 式波形打轴）+ 四区工作区（视频/波形/网格/EditBox）|
| 11A | 本次工作区改动（未提交） | **M3a 音画同步 + Shift Times + `.srt` 读写**：`VideoViewModel`↔`AudioViewModel` 联动（开视频自动加载音轨、以音频时钟推进视频帧、暂停/拖动/单帧/关闭双向同步停止、`Play Line` 独立）；新增 `ShiftTimesViewModel` + `ShiftTimesDialog.qml`（Time/Frames、Forward/Backward、All/Selected/Selection onward、Start&End/Start/End，单次 `COMMIT_DIAG_TIME` 提交，`Ctrl+I`）；`DocumentViewModel` 按后缀分派原版 `SRTSubtitleFormat` 读写（shim 补齐 4 个静态 helper），`FileDialog` 增加 SRT 过滤器 |
| 11B | 本次工作区改动（未提交） | **M3b 纯 Qt 多轨选轨 + 关键帧显示/吸附**：`ffmpegsource_common_qt.cpp` 替换原版 `ffmpegsource_common.cpp` 编进 `av_qt_core`，用可注入 `TrackSelector` 替换 `wxGetSingleChoiceIndex`（多轨零 wx 弹窗）；`VideoBridge/AudioBridge` 增加 `ProbeVideoTracks/ProbeAudioTracks` 与 `preferredTrack`，`VideoViewModel/AudioViewModel` 两段式 `trackSelectionRequired` → `TrackPickerDialog.qml` → `openLocalPathWithTrack`（命令行自动第一条、音频菜单 `Select Audio Track...`）；`VideoBridge` 暴露关键帧时间，`VideoViewModel` 提供 `keyframeTimesMs/keyframeCount/currentFrameIsKeyframe` 并接线给 `AudioViewModel`，波形绘制淡紫关键帧线 + ±6px 吸附（`Snap KF` 开关、`Shift` 临时禁用），`VideoPanel` 增加 `KF` 徽标 |

> **M1 里程碑（Stage 0–9B）**：Qt6/QML 前端已具备与 wx 版并行的日常编辑能力——真实 `.ass` 读写、统一提交/撤销总线、行操作与多选批量、EditBox 全字段与键盘流、查找替换、样式管理器，以及桌面级工作区（紧凑菜单/可拖拽分区/状态栏）。原版 wx 构建同步保持可用（双轨制）。

> **M2a 里程碑（Stage 10A）**：视频预览闭环打通——`Video` 菜单可开真实视频（ffms2）或 Dummy 视频，libass 把当前脚本实时渲染到视频帧上；切行自动 seek、逐帧步进/点时间轴/播放暂停可用，EditBox 改字与 `Ctrl+Z` 撤销都会立即反映到画面上；无视频时视频区完全隐藏，M1 布局不变。

> **M2 里程碑（M2a + M2b，Stage 10A–10B）**：桌面四区工作区完成——左上视频（libass 实时字幕）、右上音频波形（Aegisub 式打轴：左键/右键/拖拽红蓝线直接改 Start/End，单次 Commit + 一次 Undo，网格/EditBox/视频同步）、中间字幕网格、底部 EditBox；音频用 ffms2 解码 + 原版 XAudio2 player 区间播放（含播放头），无音频设备时降级为墙钟静音播放。视频与音频各自可开可关，全部关闭时回到 M1 纯文本布局。

> **M3a 里程碑（Stage 11A）**：音画同步播放与格式扩展——打开真实视频会自动把同一文件的音轨载入波形面板（无音轨静默跳过，不弹错误条）；视频播放改用**音频播放位置作为主时钟**推进帧号（长时间播放不漂移），暂停/拖动时间轴/单帧步进/关闭视频/关闭音频都会让两侧同时停止，`Play Line` 保持独立（抢占音频设备时只暂停视频，播完自动停）；新增 `Subtitle → Shift Times...`（`Ctrl+I`）桌面窗口（按时间或按帧、正向/反向、全部/选中/选区往后、只改开始/只改结束/两者，单次 `AssFile::Commit` 一次撤销）；`DocumentViewModel` 支持 `.srt`（SubRip）读写（复用原版 `SRTSubtitleFormat`，UTF-8 写出，`.ass`/`.ssa`/`.srt` 互转），FileDialog 与命令行均可用。

> **M3b 里程碑（Stage 11B，路线 A 收尾）**：彻底移除打开多轨音视频时的 wx 选轨弹窗——`av_qt_core` 用 Qt 副本 `ffmpegsource_common_qt.cpp` 替换原版，`AskForTrackSelection()` 改为注入式 C++ 回调；打开文件先轻量 probe 轨道，多轨且是交互入口时弹纯 QML `TrackPickerDialog`（视频/音频两种标题），选完以指定 track id 打开，命令行与自动加载则自动选第一条、永不弹窗；`Audio` 菜单新增 `Select Audio Track...` 可随时重选。视频关键帧接入音频波形：`VideoProvider::GetKeyFrames()` → `TimeAtFrame(START)` 毫秒表 → 波形绘制 1px 淡紫竖线（视口内二分查找，只画可见的）→ 拖拽/点击 Start/End 时在 ±6px 容差内吸附到最近关键帧（`Snap KF` 开关、按住 `Shift` 临时禁用），`VideoPanel` 在关键帧帧号旁显示 `KF` 徽标；吸附提交仍走 `AssFile::Commit`，一次 `Ctrl+Z` 撤销。

## 2. 目录结构

```
src/qt_ui/
├── main.cpp                  # 入口：初始化 core/libass → 建 AssFile → 建 VM → 注入 QML（--video 在 QML 后打开）
├── aegisub_core.{h,cpp}      # libaegisub 子系统初始化（dispatch/log/Path/Options）、FlushOptions
├── commit_bridge.{h,cpp}     # wx 隔离层：Commit/AddUndoManager 的 std::string 版（.cpp 编进 ass_qt_core）
├── subtitle_format_shim.cpp  # 方案 B：补 SubtitleFormat 的 ctor/CanReadFile/CanWriteFile/CanSave + SRT 写出用到的 4 个静态 helper
├── video_bridge.{h,cpp}      # wx 隔离层：建 ffms2/Dummy VideoProvider、libass SubtitlesProvider，取帧+叠加渲染；轨道 probe/preferred track、关键帧毫秒表（编进 av_qt_core）
├── audio_bridge.{h,cpp}      # wx 隔离层：ffms2 音频解码→S16 mono→RAM 缓存、波形峰值、XAudio2 区间播放/静音降级；轨道 probe/preferred track（编进 av_qt_core）
├── ffmpegsource_common_qt.{h,cpp} # wx 隔离：src/ffmpegsource_common.cpp 的 Qt 副本，AskForTrackSelection 改为注入式 TrackSelector + ProbeTracks（编进 av_qt_core）
├── media_track_info.h        # 纯 C++ 轨道信息（id + codec 名），bridge 与 VM 共用
├── color_matrix.cpp          # 从 video_provider_manager.cpp 提取的 4 个 ColorMatrix::* 函数（编进 av_qt_core）
├── qt_background_runner.{h,cpp} # 同步版 agi::BackgroundRunner / ProgressSink（编进 av_qt_core）
├── video_viewport_item.{h,cpp}  # QQuickPaintedItem，注册为 QML `VideoViewport`（黑底、等比居中、直接吃 QImage）
├── audio_waveform_item.{h,cpp}  # QQuickPaintedItem，注册为 QML `AudioWaveform`（标尺/波形/选区/红蓝线/播放头 + 鼠标打轴 + 滚轮缩放）
├── meson.build               # aegisub-qt 目标；ass_qt_core / av_qt_core 两个静态库（均需 wx PCH）
├── resources.qrc             # 全部 QML 注册到 qrc:/
├── Main.qml                  # 主窗口：MenuBar + 竖直 SplitView（视频/音频 | 网格 | EditBox）+ 错误提示条 + FileDialog
├── VideoPanel.qml            # 视频预览面板：VideoViewport + 34px 紧凑控制条（播放/步进/时间轴/帧号时间码/KF 徽标/Sync）
├── AudioPanel.qml            # 音频面板：AudioWaveform + 34px 控制条（Play Line/Stop/缩放/Snap KF/轨道标签/播放状态/音量；窄面板自动隐藏时间区间）
├── TrackPickerDialog.qml     # 模态选轨窗口：Select Video/Audio Track、轨道列表（Track N — codec）、Open/Cancel、Esc/双击
├── SubtitleGrid.qml          # 表格视图（ListView + RowLayout delegate、选中高亮）
├── EditBox.qml               # 底部编辑框：开始/结束时间 + 大字幕文本框
├── AboutWindow.qml           # 关于窗口（版本/版权/译员，来自 po/*.mo）
├── PreferencesWindow.qml     # 多页首选项（含 31A 的 Default styles/Audio labels/Advanced 分组）
├── PropertiesWindow.qml      # 脚本配置（Title / PlayResX / PlayResY + 打印 ASS）
├── SearchDialog.qml          # 非模态查找/替换窗口（Find/Replace 复用同一实例）
├── StylesWindow.qml          # 非模态样式管理器（列表 + 表单 + 实时预览）
├── ShiftTimesDialog.qml      # 非模态时间平移窗口（Time/Frames、方向、范围、字段、Apply/Close）
├── ShortcutMenuItem.qml      # 紧凑菜单项：右侧显示快捷键提示（Qt Quick MenuItem 不渲染）
└── viewmodels/
    ├── app_info_vm.{h,cpp}          # 版本号（src/version.cpp + git_version.h）
    ├── about_vm.{h,cpp}             # 关于窗口数据
    ├── translation_service.{h,cpp}  # i18n：读 build/po/<lang>/LC_MESSAGES/aegisub.mo
    ├── preferences_vm.{h,cpp}       # agi::Options 读写（OPT_GET/OPT_SET）
    ├── properties_vm.{h,cpp}        # AssFile::Get/SetScriptInfo + dumpAss()
    ├── subtitle_grid_model.{h,cpp}  # QAbstractListModel + activeRow + 行操作（插/复制/删）
    ├── edit_box_vm.{h,cpp}          # 选中行全字段双向编辑（文本/时间/时长/元数据）+ Enter 键盘流
    ├── undo_manager.{h,cpp}         # 快照式 Undo/Redo 栈 + 合并提交 + isModified
    ├── search_vm.{h,cpp}            # 查找/替换（正则、字段、选区范围、单次提交）
    ├── styles_vm.{h,cpp}            # [V4+ Styles] 样式列表/字段编辑、改名联动字幕行
    ├── video_vm.{h,cpp}             # 视频预览 VM：开视频/Dummy、轨道 probe 与选轨、取帧+libass 叠加、seek/步进/播放、关键帧属性、提交/撤销实时重绘
    ├── audio_vm.{h,cpp}             # 音频 VM：开音频/Dummy、轨道 probe 与选轨、波形视口（缩放/滚动/居中）、区间播放、波形打轴（单次 Commit）、关键帧吸附
    ├── karaoke_vm.{h,cpp}           # Karaoke VM：AssKaraoke 切分草稿、UTF-8 安全切分/合并、边界打轴、音节试听、模式状态
    ├── shift_times_vm.{h,cpp}       # 时间平移 VM：按时间/按帧、方向、范围（全部/选中/选区往后）、字段（起/止/两者）、单次提交
    └── document_vm.{h,cpp}          # 文件路径/脏标记/错误 + 打开保存（AssParser/AssSubtitleFormat + SRTSubtitleFormat）
```

Stage 19B 另在 `src/qt_ui/` 增加 `stage19b_integration_test.cpp`（`--stage19b`，
注册为 `qt-stage19b-karaoke`）和 `icons/music_note.svg`。

Stage 20 增加 `stage20_integration_test.cpp`（`--stage20`，注册为
`qt-stage20-interaction`），并扩展 `video_viewport_item`、`video_bridge`
与三个 ViewModel 的公开接口。

Stage 21 增加 `stage21_integration_test.cpp`（`--stage21`，注册为
`qt-stage21-editbox`）与 `icons/edit.svg`，并扩展 `EditBoxViewModel` 的边距、
时基/帧、原稿与多选差异接口。

Stage 22 增加 `stage22_integration_test.cpp`（`--stage22`，注册为
`qt-stage22-visual-tools`）与 `icons/{3d_rotation,polyline,transform}.svg`，并把
`ass_tag_utils` 扩展成包含 3D 旋转、矢量裁剪路径与透视正逆求解的纯 C++ 模块。

Stage 31A/31B 增加 `stage31a_integration_test.cpp`（`--stage31a`，注册为
`qt-stage31a-preferences-parity`）、`stage31b_integration_test.cpp`（`--stage31b`，注册为
`qt-stage31b-preferences-behavior`）与 `preferences_manifest.h`（157 键状态清单）；
`PreferencesWindow.qml` / `PreferencesViewModel` 增加 31A 控件、Restore Defaults 与样式库列表。

Stage 23 增加 `stage23_integration_test.cpp`（`--stage23`，注册为
`qt-stage23-dialogs`）、`ColorPickerDialog.qml`、`DummyVideoDialog.qml`、
`AutosaveDialog.qml`、`VideoDetailsDialog.qml` 与
`viewmodels/color_picker_vm.{h,cpp}`；`PropertiesWindow.qml` 重写为全字段表单，
`VideoBridge::OpenDummy` 与 `VideoViewModel`/`DocumentViewModel`/`StylesViewModel`
增加对应配置、恢复与颜色接口。

## 3. 架构

```
QML 视图 (Window/MenuBar/ListView/TextField/FileDialog)
      │  Q_PROPERTY / Q_INVOKABLE / 信号
      ▼
ViewModel (QObject)  ──►  Aegisub 应用层数据模型
      │                     AssFile / AssDialogue / AssStyle / AssInfo
      ▼
aegisub_core ──► libaegisub（agi::Path / agi::Options / agi::Time / agi::dispatch / agi::log / agi::charset）
                     ▲
                     └── qrc + build/po/*.mo（翻译）、default_config*.json（默认配置）
```

- **`aegisub_core`**：无 wx 参与的 Qt 进程需要自己启动 `agi::dispatch::Init`、`agi::log`、`agi::Path`、`agi::Options`（wx 版在 `src/main.cpp` 里做这些）。默认配置 JSON 由 meson 拷到 exe 旁；`config.json` 默认写 `%APPDATA%\Aegisub\config.json`，不可写时回退到 exe 旁 `.qt_user/`。
- **`ass_qt_core` 静态库**：`ass_*` 数据模型 + `ass_parser`、`subtitle_format_ass`、`text_file_reader/writer`、`string_codec`、`utils`、`compat` 等应用层源，需要 wx PCH（`src/include/agi_pre.h`），因此单独编库并 `link_with`。
- **数据模型**：`AssFile::Events` 是 `boost::intrusive::list`，`SubtitleGridModel` 构造时建 `std::vector<AssDialogue*>` 索引实现 O(1) 行访问；`refresh()` 可重建索引（非空表默认选中第 0 行，空表 -1，并发出 `modelReset`）。
- **文件 I/O**：`DocumentViewModel` 用原版 `AssParser` 解析、`AssSubtitleFormat::ReadFile/WriteFile` 读写。读取时先解析到临时 `AssFile`，成功才 `swap` 进主文档（坏文件不会破坏当前文档）；编码用 `agi::charset::Detect()` 自动检测（检测为空则回退 UTF-8）。写出统一 UTF-8。
- **方案 B shim**：`AssSubtitleFormat` 的内联 ctor 需要 `SubtitleFormat(std::string)`，基类 vtable 还需要 `CanReadFile/CanWriteFile/CanSave`；这些都在含 wx 对话框与全部兄弟格式的 `subtitle_format.cpp` 里。`src/qt_ui/subtitle_format_shim.cpp` 只提供这几个 trivial 定义且**不链接** `subtitle_format.cpp`，因此 Qt 前端不引入 wx 对话框/其它字幕格式代码。
- **提交总线（Stage 7）**：所有写操作（文本 / 时间 / `[Script Info]`）先改 `AssFile`，然后调用 `AssFile::Commit(desc, type, amend_id, line)`。`UndoManager` 订阅 `PushState` 记快照，`SubtitleGridModel` / `EditBoxViewModel` 订阅 `AnnounceCommit` 刷新——不再有「改完再手动通知某个 model」的胶水代码。
- **wx 隔离（`commit_bridge`）**：`AssFile::Commit` 收 `wxString`、`PushState` 的 `AssFileCommit` 里也带 `wxString`，而 Qt 翻译单元不能 include wx 头（宏/`slots` 冲突）。`commit_bridge.{h,cpp}` 编进 `ass_qt_core`（有 wx PCH），对 Qt 侧只暴露 UTF-8 `std::string` 的 `aegisub_qt::commit()` / `addUndoManager()`。
- **Undo 快照**：`entries_[0]` 是干净基线，`entries_[i>0]` 是第 i 次提交后的文件状态；`pos_` 当前快照、`saved_pos_` 保存点，`isModified = pos_ != saved_pos_`（上限 100 步）。合并提交沿用原版契约：调用方把上次 `Commit` 返回的 id 再传回去，同 id 且栈顶就是当前状态时**覆盖**栈顶快照而不新增步骤；`EditBoxViewModel` / `PropertiesViewModel` 用 1000ms 单次定时器 + 行号/字段类型变化来断开合并，保存后也会断开（见坑 15）。
- **撤销恢复**：`restoreTo()` 复制目标快照 → `AssFile::swap` 换回 → 发 `restored()`（不走 `Commit`，不会二次压栈）。此时所有 `AssDialogue*` 都失效，`SubtitleGridModel` 先 `beginResetModel`/重建 `rows_`，其它监听者（`EditBoxViewModel`、`PropertiesViewModel`、`DocumentViewModel`）再刷新。`AssFile` 拷贝构造函数不拷贝 `ProjectProperties`，快照里手工补（见坑 14）。
- **脏标记与标题**：`DocumentViewModel::dirty` 直接返回 `UndoManager::isModified()`（撤销回保存点会自动变回 false）；标题为 `displayName + (dirty ? " *" : "") + " - Aegisub Qt6"`。`New`/`Open` 成功后 `resetToClean()`，保存成功 `markSaved()`。
- **快捷键**：`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` 由 `main.cpp` 里的应用级事件过滤器接管（`UndoShortcutFilter`）：先吃掉 `ShortcutOverride`（否则 `QQuickTextInput` 会用自己的撤销栈把键抢走、QML `Action.shortcut` 也拿不到），再处理 `KeyPress`。菜单 `Edit` 里另有 `Undo <desc>` / `Redo <desc>` 动态项（`enabled` 绑 `canUndo`/`canRedo`）。
- **未保存保护**：`Main.qml` 的 `requestAction("new"/"open"/"quit")` 在 `documentVM.dirty` 时弹 Material 3 `Dialog`（`Save` / `Discard` / `Cancel`）；窗口 `onClosing` 也走同一入口（`forceClose` 标记让 `Discard` 之后能真正关闭）。`Save` 在未命名时转 `Save As`，保存成功后继续原动作。
- **行操作（Stage 8A）**：`SubtitleGridModel::insertBefore` / `insertAfter` / `duplicateRow` / `deleteRow` 直接改 `AssFile::Events`（`new AssDialogue` / `new AssDialogue(*src)` 深拷贝、`iterator_to` + `insert`、`erase` + `delete`），随后 `Commit(COMMIT_DIAG_ADDREM)`。`Commit` 统一重排 `Row`，网格的 `onFileCommitted` 走 `refreshPreservingActiveRow()` 修索引，最后由操作自己 `setActiveRow` 定位到新行 / 邻行。时间规则对齐 wx 版：插前 = `End` 接当前行 `Start`、最多 `Timing/Default Duration` 且不压前一行；插后 = `Start` 接当前行 `End`、不越过下一行；删最后一行时补一条空默认行（同 `edit/line/delete`）。
- **焦点隔离快捷键**：`Delete` / `Insert` / `Ctrl+D` 用 QML `Shortcut` 实现，`enabled` 绑 `!textInputFocused()`；`EditBox.qml` 的 `TextArea`/`TextField`/`SpinBox`/`ComboBox`/`CheckBox` 带 `isEditBoxField: true` 标记，`Main.qml` 的 `textInputFocused()` 从 `activeFocusItem` **沿 parent 链**找该标记（SpinBox 聚焦时焦点在它内部的 TextInput 上），避免抢文本框自己的 Delete/插入键操作。网格行的右键上下文菜单在 `SubtitleGrid.qml`（右键先选行再 `popup`，菜单项直接作用于 `gridModel.activeRow`）。
- **EditBox 字段与键盘流（Stage 8B）**：`EditBoxViewModel` 现在覆盖 `Comment`/`Layer`/`Style`/`Actor`/`Effect`/`Duration`，全部走 `commitEdit()`（`COMMIT_DIAG_META` / `COMMIT_DIAG_TIME`）；因为元数据字段共用 `COMMIT_DIAG_META`，合并提交额外用 `field_key` 分组，避免 1 秒内改两个字段被并成一步。`Duration` 是派生值（`End - Start`，钳到非负），改它只写 `End`，改 `Start`/`End` 会发 `durationChanged()` 让 QML 刷新派生字段。`availableStyles` 在 `modelReset` / `COMMIT_STYLES` / `restored` 时重建（空表回退 `Default`）。`Enter` = 提交并跳下一行（末行自动 `insertAfter` 建行），`Shift+Enter` = 光标处插入字面 `\N`；这两个键由 `main.cpp` 的 `BodyEnterFilter` 转发（原因见坑 20）。
- **EditBox 边距/帧/原稿（Stage 21）**：`marginL/R/V` 与其它元数据字段一样对 `metadataTargets()` 批量写，但使用独立 `field_key` 以免与 Actor/Effect 的合并窗口混在一起；Start / End 的帧模式分别用 `agi::vfr::START` / `END`，Duration 帧数固定 `endFrame - startFrame + 1`，改帧时 `End = TimeAtFrame(startFrame + N - 1, END)`。生效时基从 `VideoViewModel::framerateSnapshot()` 读取，`hasVideoChanged` / `timecodesChanged` / `videoInfoChanged` 会重算可用性并在失去时基时把 `byFrame` 归零。`showOriginal` 走原版 `Subtitle/Show Original` 配置键；`originalText` 在活动行 Id 变化（切行、New/Open、撤销换入副本）时捕获，正文自编辑不更新。`editActiveStyle()` 通过 `StylesViewModel::setCurrentIndex` 定位后发 `styleEditorRequested` 给 `Main.qml` 开窗。
- **QML 字段回填策略**：EditBox 的输入框**不做属性绑定**，由 `loadSelection()` 显式回填；时间三件套在 `startTimeChanged`/`endTimeChanged`/`durationChanged` 时用 `syncTimeFields()` 只更新**没有焦点**的字段，避免把正在输入的文本按规范化格式覆盖掉（会跳光标）。
- **多选与批量（Stage 9A）**：`SubtitleGridModel` 维护 `active_row_` + `selected_rows_`（`QSet<int>`）+ `anchor_row_`，新增 `isSelected` role、`selectionCount` 属性以及 `selectSingle` / `toggleSelect` / `selectRange` / `selectAll`；QML 按点击修饰键分派（`Shift`=区间、`Ctrl`=切换、普通=单选、`Ctrl+A`=全选，EditBox 有焦点时不许劫持）。`duplicateSelectedRows()` / `deleteSelectedRows()` 先收集 `AssDialogue*` 再一次性插入或「先摘链再 delete」，**单次** `Commit(COMMIT_DIAG_ADDREM)`，所以一次 `Ctrl+Z` 整体撤销；行结构变化后 `refreshPreservingActiveRow()` 调用 `sanitizeSelection()` 把选中集合校准到合法行号并保证至少选中活动行。EditBox 的元数据字段在多选时对 `metadataTargets()`（全部选中行）批量写入，并以 `single_line = nullptr` 单次提交 `COMMIT_DIAG_META`（正文/时间仍只改活动行）；网格对这类「无 single_line 的内容提交」只发全行 `dataChanged`，不做 model reset，这样撤销合并状态与选中集合都不会被打断。
- **查找与替换（Stage 9A）**：`SearchViewModel` 独立持有 `AssFile*` + `SubtitleGridModel*`，按 `searchField`（0=Text、1=Actor、2=Effect、3=Style）取字段；普通模式用 `QString::contains`（可选大小写），正则模式用 `QRegularExpression`（非法正则只写 `statusMessage`，不崩溃）。`findNext`/`findPrev` 从活动行环形查找，命中后 `selectSingle` 并发 `locateRow`（QML 里 `positionViewAtIndex`）。`replaceAll` 遍历全表或 `inSelectionOnly` 时的选中行，累计后**单次** `Commit`，状态行报 `Replaced N occurrence(s) in M line(s)`；`replaceCurrent` 替换活动行后自动跳下一处。搜索窗口是独立的非模态 `Window`，`Edit→Find...`（`Ctrl+F`）/`Replace...`（`Ctrl+H`）复用同一实例并聚焦对应输入框，主窗口关闭时一起关闭。
- **样式管理器（Stage 9B）**：`StylesViewModel` 持有 `AssFile*`，自己维护 `std::vector<AssStyle*>` 索引 + 名称缓存（`refreshStyles()` 只从缓存重建，不 deref 旧指针，因此 `restored()` 里调用是安全的）；所有字段修改先写 `AssStyle`，再 `UpdateData()`（`AssStyle` 缓存了它的 ASS 行）后 `Commit(COMMIT_STYLES)`，1000ms 合并窗口避免每次 SpinBox 都成一步撤销。改名会同时改 `AssFile::Events` 里的 `Style` 与正文中 `{\rOld}` 覆写标签（`AssDialogue::ParseTags`/`UpdateText` + `ProcessParameters`），以 `COMMIT_STYLES | COMMIT_DIAG_META` **单次**提交。`New`/`Copy`/`Delete` 的名字用大小写不敏感去重，且保证至少保留一条样式。`New`/`Open` 不走 `Commit`，所以 `DocumentViewModel::documentReloaded()` 显式通知样式表重建。
- **桌面工作区（Stage 9B）**：内容区是竖直 `SplitView`（网格 `fillHeight`/min 160，EditBox preferred 185/min 150），可拖拽调比例；`MenuBar` 用自定义 delegate 压到 28px、字号 13px，菜单项改用 `ShortcutMenuItem`（平铺 `MenuItem` + `contentItem` 里左右两段文字）显示快捷键提示——Qt Quick 的 `MenuItem` 本身不渲染快捷键列；快捷键因此全部改用 `Shortcut` 元素注册（`Ctrl+Z/Y` 仍由 `main.cpp` 的过滤器处理）。`footer` 是 24px 状态栏（行数 / 选区数 / 编码 / 版本号）。
- **视频预览（Stage 10A）**：`av_qt_core` 静态库把原版**无 GUI** 的 provider 源文件（`ffmpegsource_common.cpp`、`video_provider_ffmpegsource.cpp`、`video_provider_dummy.cpp`、`video_provider_cache.cpp`、`colorspace.cpp`、`subtitles_provider.cpp`、`subtitles_provider_libass.cpp`、`subtitles_provider_csri.cpp`）编进 Qt 进程；`color_matrix.cpp` 只搬运 `video_provider_manager.cpp` 里 4 个无 wx 的 `ColorMatrix::*`，不链接带 wx 对话框的 manager。provider 需要 wx PCH，因此 `av_qt_core` 与 `ass_qt_core` 一样用 `cpp_pch: ../include/agi_pre.h`。
- **wx 隔离（`video_bridge`）**：Qt 翻译单元不能 include wx/`agi::signal` 头，`video_bridge.{h,cpp}` 对 Qt 侧只暴露纯 C++ 接口（`OpenFile` / `OpenDummy` / `LoadSubtitles` / `DecodeFrame` / `FrameData` …）。实现里，ffms2 走 `CreateFFmpegSourceVideoProvider` 再包 `CreateCacheVideoProvider`，Dummy 直接 `new DummyVideoProvider`，字幕用 `libass::Create` + `SubtitlesProvider::LoadSubtitles(AssFile*)`。`QtBackgroundRunner` 是同步版 `agi::BackgroundRunner`/`ProgressSink`（M2a 没有进度对话框），因此首次索引/字体缓存构建会阻塞 UI，见 §6。
- **帧格式守卫**：`DecodeFrame()` 在调 `SubtitlesProvider::DrawSubtitles()` **之前**检查 `frame.pitch != frame.width * 4`，有行 padding 就先紧凑重排（原版 libass blender 假定 `pitch == width*4`，不能改原文件）；`VideoViewModel` 再把 BGRA8 直接装进 `QImage::Format_ARGB32`（Windows 小端零转换），`frame.flipped` 时做一次垂直翻转。libass 会把叠加像素的 alpha 字节写成 0，转 QImage 后统一把 alpha 置 255，否则 `QPainter` 会把字幕画成透明洞。
- **实时字幕联动**：`VideoViewModel` 订阅 `AssFile::AddCommitListener`（100ms 防抖，避免逐字符输入时反复重建 libass track）、`UndoManager::restored`（延后一拍，等网格重建索引）和 `DocumentViewModel::documentReloaded`；有视频时每次都会 `videoVM → bridge.LoadSubtitles(file_)` 并重绘当前帧，所以 EditBox 改字、Styles Manager 改色/字号、Undo/Redo 都**立即**出现在画面上。`gridModel.activeRowChanged` 在 `hasVideo && autoSeekToActiveLine && !isPlaying` 时用 `FrameAtTime(start, agi::vfr::START)` seek（保证行首那一帧就可见），对应 wx 版 `video/jump/start` 的语义。
- **视频控制与渲染**：播放用 `QTimer` 按平均 FPS 起跳、但以墙钟推进（丢 tick 只跳帧不会变慢），到尾自动停；`VideoViewportItem`（`QQuickPaintedItem`，QML 名 `VideoViewport`）持有 `QImage`、黑底等比 letterbox，帧通过 `VideoViewModel::frameReady(QImage)` 直接推给它（不走 `QQuickImageProvider`，URL 缓存问题少且 `PrintWindow` 截图稳定）。`VideoPanel.qml` 底部 34px 控制条：Play/Pause、`◀`/`▶` 单帧、`0..frameCount-1` 时间轴、`Frame N / total  H:MM:SS.CC`、`Sync`（绑 `autoSeekToActiveLine`）。
- **视频菜单/命令行**：`Video` 菜单位于 `Subtitle` 与 `Audio` 之间：Open Video...、Use Dummy Video、Close Video、Jump to Active Line（`Ctrl+J`）。VideoPanel 与 AudioPanel 并排放在顶部水平 `SplitView` 里，`visible` 各绑自己的 `hasVideo`/`hasAudio`（任一隐藏时另一侧自动铺满，全部关闭时整个媒体区折叠回 M1 布局），媒体区默认 preferred 300px / min 180。命令行 `aegisub-qt.exe [file.ass] [--video <path>] [--audio <path>]`；`--video` 在 `engine.load()` **之后**才打开（否则首帧 `frameReady` 早于 QML 存在，视频区会一直黑到下一次帧变化），`--audio` 同理。
- **音频管线（Stage 10B）**：`av_qt_core` 再编入原版 `audio_provider_ffmpegsource.cpp` + `audio_player_xaudio2.cpp`（不链接带 wx 对话框的 `audio_provider_factory.cpp`）。`audio_bridge.{h,cpp}` 对 Qt 侧只暴露纯 C++ 接口：`CreateFFmpegSourceAudioProvider(path, QtBackgroundRunner*)` → `CreateConvertAudioProvider`（保证 S16 mono，<32k 采样率线性插值倍增）→ 按 `Audio/Cache/Type` 选 `CreateRAMAudioProvider`（默认，后台线程全量解码）/`CreateLockAudioProvider`；播放用 `CreateXAudio2Player(provider, nullptr)`（工厂的 `wxWindow*` 参数不使用）。音频与视频共用同一份 ffms2 索引缓存（`Video/Open Audio` 默认开、`Index All Tracks` 默认开，打开视频时索引已含音轨）。
- **波形与打轴**：`AudioBridge::ComputePeaks(start_sample, end_sample, width)` 一次整段读取可见范围内的 `GetInt16MonoAudio`（S16 → `[-1,1]` 峰值；可见范围外的列保持 0，不会把波形拉伸铺满视口），`AudioWaveformItem` 缓存峰值并在视口/缩放变化时重算。左键点/拖设置 Start、右键点/拖设置 End，靠近红/蓝线（±6px）按左键可抓取拖动；拖拽期间只画预览线，**松手才调用 `AudioViewModel::commitLineTiming()`** 写入 `AssDialogue::Start/End` 并 `commit("Set line timing", COMMIT_DIAG_TIME, -1, line)` → 一次手势 = 一条 Undo；网格/EditBox/视频字幕/波形全部经同一条 `AssFile::Commit` 总线同步。`Ctrl+滚轮` 缩放（20–800 px/s），普通滚轮水平滚动。
- **音频播放**：`AudioViewModel::playSelection()` 用活动行 `[Start, End]`（end<=start 时播 500ms）调 `AudioBridge::PlayRange`；16ms `QTimer` 把 `AudioPlayer::GetCurrentPosition()` 换算成 `playbackTimeMs` 驱动白色播放头，播放器自然结束时自动停。XAudio2 初始化/播放失败（无音频设备的无头环境）会捕获异常并降级为**墙钟静音播放**（播放头照常推进、打轴交互不受影响），`playerStatus` 属性与日志记录原因，绝不崩溃。
- **音频菜单**：位于 `Video` 与 `Tools` 之间：Open Audio...、Open Audio from Video（有真实视频路径时可用）、Use Dummy Audio、**Select Audio Track...**（Stage 11B：多轨时弹 Qt 选轨，单轨静默重开）、Close Audio、Play Line（`Ctrl+Space`）、Stop。`Use Dummy Audio` 不用原版 `DummyAudioProvider`——它只支持 silence/noise 且忽略 `ln` 参数（报告 2.5 小时），Qt 桥自己合成 10 秒 440 Hz 正弦（带慢包络）用于无素材环境验证。
- **音画同步（Stage 11A）**：`main.cpp` 在 `VideoViewModel` / `AudioViewModel` 构造后调用 `videoVM.setAudioViewModel(&audioVM)` 接线。`VideoViewModel::openLocalPath()` 成功打开真实视频后调用 `AudioViewModel::openLocalPathQuiet()`（已有音频则跳过；无音轨/打开失败只写 debug 日志，**不碰错误条**）；`togglePlay()` 时若音频已打开则 `audioVM->playFrom(currentTimeMs())`，播放期间 `onPlaybackTick()` 以 `audioVM->playbackTimeMs()` 换算帧号（内部 `audio_sync_` 标记），没有音频时仍走原墙钟推进；`stopPlayback()` 会同时停音频；所有手动定位（`seekFrame`，含点/拖视频时间轴、`seekToTimeMs`）先 `stopPlayback()` 再定位；`closeVideo()` 也统一走 `stopPlayback()`；音频被关闭/替换时 `VideoViewModel::onAudioAvailabilityChanged()` 停掉视频；`AudioViewModel::playSelection()`（Play Line）先发 `linePlaybackStarted()`，视频收到只暂停、不启动自己的播放，因此两者不会互相抢音频设备。`AudioViewModel::playFrom()` 是整段播放（`playing_selection_ = false`，播放头不被活动行选区钳制），`playSelection()` 仍按活动行 `[Start,End]` 播并在结尾自动停。
- **Shift Times（Stage 11A）**：`ShiftTimesViewModel` 持有 `AssFile*` / `SubtitleGridModel*` / `VideoViewModel*`。目标行从网格行索引按文件顺序取：0=全部行、1=`sortedSelectedRows()`、2=首个选中行（无选中时 `activeRow`）到末尾（对齐原版 `mode==2`，包含未选中的行）。时间模式用 `agi::Time` 解析 `shiftTime` 并加/减毫秒；帧模式用 `VideoViewModel::frameAtTimeMs(ms, end)` / `timeAtFrameMs(frame, end)`（`end` 选择 `agi::vfr::END` 语义——为此 `VideoBridge` 补了 `FrameAtTimeEnd` / `TimeAtFrameStart` / `TimeAtFrameEnd`）；Start 用 START 语义、End 用 END 语义，与原版 `DialogShiftTimes::Shift()` 一致。结果钳制为 `>= 0` 且 `End >= Start`（只改一个字段时也不越界）；只统计真正变化的行，变化 >0 时**单次** `aegisub_qt::commit(file_, "shifting", AssFile::COMMIT_DIAG_TIME, -1, nullptr)`，一次 `Ctrl+Z` 整体撤销，网格/EditBox/视频字幕/波形经同一条提交总线刷新。`Ctrl+I` / `Subtitle → Shift Times...` 打开非模态窗口（`Main.qml::openShiftTimes()`，单实例复用）。
- **`.srt` 读写（Stage 11A）**：`src/subtitle_format_srt.cpp` 只依赖 `SubtitleFormat` 基类 + `TextFileReader/Writer`（**零 wx GUI 依赖**），因此直接编进 `ass_qt_core`；但它的 `WriteFile()` 还会调用 `SubtitleFormat::{ConvertNewlines,StripComments,RecombineOverlaps,MergeIdentical}`，这 4 个静态成员原本定义在**不链接**的 `subtitle_format.cpp` 里（该文件带 wx 对话框与全部兄弟格式），因此 `src/qt_ui/subtitle_format_shim.cpp` 按原文补齐（都是纯 `AssFile` 操作，无 wx）。`DocumentViewModel::loadFromPath()` / `saveToPath()` 按**目标后缀（大小写不敏感）**分派 `SRTSubtitleFormat` 或 `AssSubtitleFormat`：`.srt` 读进临时 `AssFile`（`ReadFile` 自己 `LoadDefault(false, catalog)` 建好 `[Script Info]`/`Default` 样式，空文件只补一条默认行，不能再调 `LoadDefault(true)` 否则重复）；保存时的 `markSaved`/编码/历史基线等收尾两种格式共用。FileDialog 过滤器新增 `Subtitle files (*.ass *.ssa *.srt)` 与 `SRT subtitles (*.srt)`，命令行首参同样按后缀分派。
- **纯 Qt 多轨选轨（Stage 11B）**：`src/ffmpegsource_common.cpp` 里唯一的 GUI 依赖是 `AskForTrackSelection()` 的 `wxGetSingleChoiceIndex`；Qt 进程没有 wxApp，多轨文件会弹 wx 对话框甚至崩。Stage 11B 在 `src/qt_ui/ffmpegsource_common_qt.cpp` 放了一份该文件（含 `DoIndexing`/`GetTracksOfType`/`GetCacheFilename`/`CleanCache` 等）的 Qt 副本并让它**替换** `av_qt_core` 里的原文件：`AskForTrackSelection()` 改为调用 `aegisub_qt::SetTrackSelector()` 注入的 `std::function<int(MediaKind, const std::vector<MediaTrackInfo>&)>`；没有 selector 时回退第一条轨道，永不弹窗。`VideoBridge`/`AudioBridge` 在创建 provider 前用 RAII `TrackSelectorGuard` 安装"返回指定 track id（或自动第一条）"的 selector。选轨是**两段式**：`ProbeVideoTracks()`/`ProbeAudioTracks()`（`FFMS_CreateIndexer` + `GetTracksOfType` + `FFMS_CancelIndexing`，只读容器头、不写索引）→ 交互入口（`Video → Open Video...`、`Audio → Open Audio...`、`Audio → Select Audio Track...`）遇到多轨时发 `trackSelectionRequired(path, kind, tracks)` → QML `TrackPickerDialog` 列出 `Track N — codec` → 选定后 `openLocalPathWithTrack(path, id)` 以该 id 打开；命令行 `--video/--audio`、开视频自动加载音轨（`openLocalPathQuiet()`）走"自动第一条"，绝不弹窗。取消只清 pending，不影响已打开的媒体。
- **Karaoke 模式（Stage 19B）**：`KaraokeViewModel` 是切分草稿、音节边界与试听的唯一状态源；`AssKaraoke` 只解析/重建文本，所有写入仍走 `aegisub_qt::commit(..., COMMIT_DIAG_TEXT, -1, line)`。`AudioWaveformItem` 通过 `karaokeViewModel` 属性读取 `syllableInfos()`，Karaoke 模式下的鼠标事件完全替换普通首尾拖拽（内部边界 ±6 px 抓取、右键试听），且**不调用** `snappedMs()`；退出模式时该分支整体跳过，普通打轴与关键帧吸附沿用 Stage 11B 路径。切分条在 [`AudioPanel.qml`](../src/qt_ui/AudioPanel.qml) 中按 `karaokeVM.karaokeMode` 展开，不改变无音频/非 Karaoke 时的布局。
- **关键帧显示与吸附（Stage 11B）**：`VideoBridge::OpenFile()` 后用 `VideoProvider::GetKeyFrames()` 取关键帧帧号，经 `TimeAtFrame(frame, agi::vfr::START)` 换算毫秒、钳到 `>= 0`、升序去重，存进 `GetKeyframeTimesMs()`（Dummy 视频的 `GetKeyFrames()` 天然为空）。`VideoViewModel` 暴露 `keyframeTimesMs`（QVariantList）、`keyframeCount`、`currentFrameIsKeyframe`（用同一 `TimeAtFrameStart` 在毫秒表里二分），打开/关闭视频时发 `keyframeTimesChanged()`；`main.cpp` 把它接到 `AudioViewModel::setKeyframeTimesMs()`。`AudioWaveformItem` 在波形柱之后、红蓝线/播放头之前画 1px `#b388ff` α≈0.55 竖线，用 `std::lower_bound` 只遍历视口内 `[viewStartMs, viewStart+visibleMs]` 的关键帧；`AudioViewModel::nearestKeyframeMs()` 也是二分。点击/拖拽 Start/End 时，若 `snapToKeyframes` 为真（默认）且没按 `Shift`，把鼠标毫秒吸附到 `±6px 对应的毫秒容差`内最近的关键帧（容差 = `ceil(6 * 1000 / zoomPxPerSec)`），拖拽预览线就会精确贴合紫线，松手照旧单次 `commitLineTiming()` → 一次 Undo。`AudioPanel` 的 `Snap KF` 复选框在有关键帧时可用；`VideoPanel` 在帧号槽位左侧显示 `KF` 徽标（非关键帧时文本为空，不占额外宽度）。
- **菜单/文件对话框**：`Main.qml` 的 `menuBar` 提供 File（New/Open/Save/Save As/Exit）、Edit（Undo/Redo/Find/Replace）、Subtitle（行操作/样式/属性）、Video（Open/Dummy/Close/Jump）、Audio（Open/Open from Video/Dummy/Close/Play Line/Stop）、Tools（Preferences）、Help（About）；`QtQuick.Dialogs` 的 `FileDialog` 负责字幕后缀、视频文件与音频文件选择。
- **命令行**：`aegisub-qt.exe [file.ass] [--video <path>] [--audio <path>]`，字幕参数存在且是文件则启动即打开，否则 `newDocument()`；`--video`/`--audio` 指向的现有文件在 QML 就绪后打开。

## 4. 构建与运行

一次性环境（已装好，位于 `.build-tools/`，被 gitignore）：

- Qt 6.6.3 `win64_msvc2019_64`：`.build-tools/qt6/6.6.3/msvc2019_64`（aqtinstall）
- gettext（`msgfmt` 等）、moonscript：`.build-tools/gettext`、`.build-tools/moonscript`
- Python 3.15 + meson 1.12.1 + ninja；VS 18（MSVC 19.52）

命令（均在仓库根目录）：

```bat
.build-tools\reconfigure.bat        :: meson setup --reconfigure build（注入 Qt 路径/VS 环境）
.build-tools\build.bat               :: 全量构建（wx + qt）
.build-tools\build.bat aegisub-qt    :: 只编 Qt 前端（产物 build/src/qt_ui/aegisub-qt.exe）
.build-tools\build.bat aegisub       :: 只编 wx 版
```

`build.bat` 内部会：`vcvars64.bat` → `VSLANG=1033` → `PYTHONUTF8=0` → `ninja -C build`。**裸终端直接 `ninja -C build` 会因 cl 不在 PATH 失败**，需在 VS 开发者环境里执行。

**本机 DSH 沙箱里的替代构建脚本**：在这个环境的 bash 里 `vcvars64.bat` 会失败（cmd 的 `for /F` 把整条命令当成一个 token，MSVC/SDK 环境根本没设起来），所以用 `.build-tools/build_ninja.sh`：

```bash
bash .build-tools/build_ninja.sh                    # 全量（wx + qt）
bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe   # 只编 Qt
```

它手工拼 MSVC 14.52 / Windows SDK 10.0.26100 / Qt 6.6.3 / Python / gettext 的 `PATH`、`INCLUDE`、`LIB`（外加拿 VS 自带 CMake，meson 的 wxWidgets cmake subproject 需要），再 `ninja -C build`。另外 `subprojects/zlib-1.2.11` 的 DACL 不继承工作区授权，ninja 重建 `build.ninja` 时要 stat 它的 `meson.build`，因此该命令需要 full-access 文件权限（见坑 16）。

**Stage 10A/10B 的构建变化**：`src/qt_ui/meson.build` 新增 `av_qt_core` 静态库（视频/字幕/音频 provider 原件 + XAudio2 player + wx 隔离桥），`aegisub-qt` 改为 `link_with: [libaegisub, ass_qt_core, av_qt_core]`；根 `meson.build` 不需要改——`aegisub-qt` 本来就从根 `deps` 继承 `ffms2`/`libass`/`libav*` 的依赖与链接（`build.ninja` 里能看到 `libffms2.a`、`libass.a`、`libav*.a`），**也早就链接了 `xaudio2.lib`/`winmm.lib`/`ole32.lib`/`uuid.lib`/`dsound.lib`**，所以音频后端零新增依赖、不需要安装 Qt Multimedia。视频解码/字幕渲染/音频播放都是静态链接或系统 DLL，部署目录不需要额外 DLL。

**Stage 11A 的构建变化**：`ass_qt_core` 增加原版 `../subtitle_format_srt.cpp`（SRT 解析器），`aegisub-qt` 增加 `viewmodels/shift_times_vm.cpp` 与对应 moc 头；`resources.qrc` 增加 `ShiftTimesDialog.qml`。无新增第三方依赖（SRT 只用到已有的 `TextFileReader/Writer` 与 boost），wx 目标不受影响。

**Stage 11B 的构建变化**：`av_qt_core` 用 `src/qt_ui/ffmpegsource_common_qt.cpp` **替换** `../ffmpegsource_common.cpp`（同一个 `FFmpegSourceProvider` 实现，只换掉 wx 选轨对话框；原版文件保持不动，供 `aegisub.exe` 使用）；`resources.qrc` 增加 `TrackPickerDialog.qml`。无新增运行期依赖（轨道 probe 与关键帧都用已有的 ffms2 API）。测试素材生成额外用了一个放在 `.build-tools/stage11b/assets/py/imageio_ffmpeg` 的 ffmpeg 可执行文件（仅生成 `.mkv` 素材，不入库、不参与构建）。

**部署注意**：exe 目录 `build/src/qt_ui` 里有一份 windeployqt 的 Qt。使用 `QtQuick.Dialogs` 需要把 Qt 安装目录的 `qml/QtQuick/Dialogs`（含 `quickimpl` 全部文件）以及 `Qt6QuickDialogs2.dll`、`Qt6QuickDialogs2Utils.dll`、`Qt6QuickDialogs2QuickImpl.dll` 拷进去（本阶段已补齐）。

调试用环境变量：

| 变量 | 作用 |
|---|---|
| `AEGISUB_QT_LANGUAGE=zh_CN` | 强制翻译 catalog（默认跟随系统区域；本机 zh-HK 无对应 po，会回退英文） |
| `AEGISUB_QT_CONFIG_DIR=<dir>` | 覆盖 `?user`，沙箱下同时覆盖 `?local`（ffms2 索引缓存也落在该目录），避免污染真实 `%APPDATA%\Aegisub`，也用于自动化测试 |
| `AEGISUB_QT_TRACE=1` | 把启动阶段写入 exe 旁 `aegisub_qt_core.log` |
| `AEGISUB_QT_FFMS_DEBUG=1` | 强制 ffms2/libavformat 的 debug 日志（打印到 stderr，用于排查多轨探测/索引/关键帧问题；默认 quiet） |
| `AEGISUB_PO_DIR=<dir>` | 覆盖 `.mo` 搜索根（默认先查 exe 同级 `po/`，随后查构建树和安装位置） |

## 5. 关键实现细节 / 已踩的坑

1. **Python 3.15 默认 UTF-8 模式** 让 meson 用 UTF-8 解码 `cl.exe` 的 GBK 输出而崩溃 → 所有 meson 调用用 `python -X utf8=0 -m mesonbuild.mesonmain`，并给 ninja 触发的 regenerate 设 `PYTHONUTF8=0`。
2. **头文件顺序**：`libaegisub/signal.h` 有成员名 `slots`，Qt 的 `#define slots public` 会破坏解析 → 含 agi 头的 `.cpp` 必须把 `ass_file.h` / `options.h` 放在任何 Qt 头之前。
3. **`libaegisub/option_value.h` 没有 include guard**：`src/options.h` 已包含它，不能再显式 include 一次。
4. **`AssFile::AssFile()` 是空构造**（此 fork），默认 `[Script Info]`/默认样式来自 `LoadDefault()`。
5. **`agi::fs::CreateDirectory`（boost::filesystem）在本机/沙箱会 fail-fast**（0xC0000409）→ 建目录改用 `QDir::mkpath`。
6. **`TextFileReader` 的编码参数**：传空串并**不会**自动检测（空串会被当成编码名）；需要先用 `agi::charset::Detect(path)` 检测再传入。
7. **`agi::Time`**：字符串构造宽松解析（`0:00:02.40`），格式化用 `GetAssFormatted()`；比较用 `int(Time)`（厘秒）。
8. **QML**：`TextArea` 没有 `textEdited` 信号（只有 `TextField` 有），用 `onTextChanged` + 值比较；从 C++ 刷新输入框用 `Connections` 监听 `activeRowChanged` / `modelReset`，避免与用户光标打架。
9. **qrc 隐式组件**不可靠，跨文件窗口/组件统一用 `Loader { source: "qrc:/X.qml" }` 或 `Qt.createComponent`。
10. **菜单快捷键**：`Action.shortcut` 依赖 `StandardKey`，在窗口真正获得前台焦点时生效（自动化里需先点击窗口再 SendKeys）。
11. **自动化验证**：UI Automation 的 `TogglePattern` 不会触发 QML `toggled`；`TextArea` 需 `ValuePattern.SetValue`；中文 IME 会干扰 SendKeys（自动化脚本可用 UTF-8 BOM 保存并临时切 US 键盘布局）。
12. **部署的 Qt 依赖**：exe 旁 windeployqt 目录若缺 `QtQuick/Layouts` 或 `QtQuick/Dialogs` 会导致 “module ... is not installed”，需从 Qt 安装目录补齐 `qmldir`/插件 DLL/依赖 DLL。
13. **`commit_id` 是回写指针**：`AssFileCommit::commit_id` 指向调用方（`Commit` 的 `amend_id` 参数），`PushState` 的接收者必须把最终采用的 id 写回去；`Commit` 的返回值就是它。合并提交判定必须同时检查「栈顶就是当前状态（`pos_ == size-1`）」，否则撤销后编辑会误改历史快照。
14. **`AssFile` 拷贝构造函数不拷贝 `ProjectProperties`**（`Info`/`Styles`/`Events`/`Attachments`/`Extradata` 才拷）。做 undo 快照和恢复副本时都要手动 `copy.Properties = file->Properties`，否则一次撤销会把工程属性洗成默认值。
15. **保存后不能再合并**：`markSaved()` 之后若继续把新编辑合并进栈顶（= 保存点）快照，会出现 `pos_ == saved_pos_` 但内容已改，脏标记永远为 false。`UndoManager::markSaved()` 会关闭一次合并开关。
16. **本机 DSH 沙箱的两个环境坑**：(a) `cmd` 的 `for /F ('command')` 会把整条命令当成一个 token，导致 `vcvars64.bat`/`VsDevCmd.bat` 全部失效——用 `.build-tools/build_ninja.sh` 代替 `build.bat`；(b) `subprojects/zlib-1.2.11` 的 DACL 是保护态（不继承工作区授权），受限沙箱下列不出目录、ninja 重建 `build.ninja` 会 `Access is denied`，需要 full-access。两者都只是构建环境问题，与源码无关。
17. **局部变量别叫 `restored`**：`UndoManager` 的信号就叫 `restored()`，在 `restoreTo()` 里用 `AssFile restored(...)` 会遮蔽信号名，`emit restored();` 直接编译失败（C2064）。同理信号名与成员变量不要撞。
18. **`wxString::utf8_string()` 在这个 wx 版本没有**：用 `wxString::ToStdString(wxConvUTF8)` 转 UTF-8（`commit_bridge.cpp`）。
19. **`agi::signal` 的槽按「连接顺序的逆序」执行**（`Signal::operator()` 从最后一个槽往前遍历），和 Qt 信号的正序不同。`SubtitleGridModel` 先构造先连接，所以在 `AnnounceCommit` 里**最后**收到通知：行增删提交时 `EditBoxViewModel` 的槽先跑，而网格 `rows_` 还指着刚 `delete` 掉的 `AssDialogue`，此时读 `getActiveDialogue()` 就是 use-after-free。因此 `EditBoxViewModel::onFileCommitted` 对 `COMMIT_DIAG_ADDREM` / `COMMIT_ORDER` / `COMMIT_NEW` 直接返回，交给网格 `modelReset` 刷新；`onRestored()` 的刷新用 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 延后一个事件循环。
20. **`TextArea` 会自己吞掉 `Return`**：`QQuickTextEdit` 在 `keyPressEvent` 里处理 Return 并 accept，QML 的 `Keys.onReturnPressed` / `Keys.onPressed` 根本收不到（这也是 Stage 7 里 `TextArea` 没有 `textEdited` 的同一类问题）。所以 EditBox 的 Enter 流是在 `main.cpp` 里用应用级事件过滤器（`BodyEnterFilter`）接的：它只在焦点对象的 `objectName == "editBoxTextArea"` 时拦截 Return/Shift+Return，再调 `EditBoxViewModel::handleEnterKey()`。`Shift+Enter` 的插入动作交给 QML（`lineBreakRequested` 信号），因为 TextArea 由 QML 拥有。
21. **输入框不要做双向绑定**：`TextField.text` 一旦被用户编辑，QML 绑定就会被破坏；而「绑定 + 每次 commit 回写」会在用户输入中途把文本按解析后的规范格式覆盖（光标跳到末尾）。做法是 `loadSelection()` 显式回填 + 值相等就跳过，跨字段联动（Start/End/Duration）只更新**没有焦点**的那个字段。注意两个方向要分开：**外部变更**（undo/redo、切换行）必须**强制**回填所有字段，哪怕光标就在那个框里，否则撤销后框里还显示旧值；只有**自身编辑**引起的联动刷新才跳过有焦点的字段。
22. **SpinBox 的键盘焦点在它内部的 TextInput 上**：可编辑 `SpinBox` 聚焦时 `Window.activeFocusItem` 是它的 contentItem（`TextInput`），不是 `SpinBox` 本身，所以焦点隔离判断不能只看当前 item 的标记属性，要沿 `parent` 链向上找 `isEditBoxField`，否则在 Layer 框里按 `Insert` 会漏到网格行快捷键上。
23. **批量修改多行要传 `single_line = nullptr`**：网格的 `onFileCommitted` 对「带 single_line 的内容提交」只对那一行发 `dataChanged`；批量改多行如果不传 nullptr，就只有活动行会重绘，其余行还是旧值。传 nullptr 时网格对全部行发 `dataChanged`（**不要**在这里做 model reset，原因见坑 25）。
24. **行号型选中集合必须重新校准**：`selected_rows_` 存的是行号，删除/插入/撤销会改变行号含义，`refreshPreservingActiveRow()` 里必须 `sanitizeSelection()`（丢弃越界、保证有行时至少选中一行），否则 EditBox 的批量目标与 `selectionCount` 会指向错误行甚至越界。
25. **内容类批量提交不能触发 `modelReset`**：`EditBoxViewModel` 在 `modelReset` 里会 `resetCoalescing()`。批量元数据提交是 `single_line = nullptr`（网格拿不到具体行），如果为此走全量 `refreshPreservingActiveRow()`，逐字符输入会被打断成「一个按键一步撤销」。正确做法：内容类提交（`COMMIT_DIAG_FULL`，含批量元数据与 Replace All）只发全行 `dataChanged`；只有结构性提交（`COMMIT_DIAG_ADDREM` / `COMMIT_ORDER` / `COMMIT_STYLES` / `COMMIT_NEW`）才 reset 索引。
26. **表单回填必须先挂守卫**：`SpinBox` / `CheckBox` 在创建时用自己的初始值触发 `onValueChanged` / `onToggled`，如果处理器直接写 ViewModel，会把模型值写成初始值（实测样式管理器的 `fontSize` 被写成 `from: 1`，且顺手提交了一次）。做法：QML 里一个 `loadingForm` 标志，`loadStyleForm()` 赋值前置 true、赋完置 false，处理器里 `if (!loadingForm && vm != value)` 才写回。
27. **`ass_override.h` 没有 include guard**：`ass_dialogue.h` 已经 include 了它，再显式 include 会 C2011 重定义（和坑 3 的 `option_value.h` 同一类问题）。改名联动 `{\r...}` 标签时直接用 `AssDialogue::ParseTags` / `AssDialogue::BlockOverride::ProcessParameters` 即可。
28. **`AssStyle` 缓存了它的 ASS 行**：改完 `name`/`font`/颜色等字段后必须 `AssStyle::UpdateData()` 再 `Commit`，否则写盘用的还是旧串（这也是改名要 `UpdateData()` 的原因）。
29. **Material `Button` 压到 28px 高会看不到文字**：Material 默认上下 padding 合计超过按钮高度，contentItem 被裁掉（实测样式管理器左下的 New/Copy/Delete 变成空胶囊）。压高度时同时把 `topPadding`/`bottomPadding` 归零、高度给到 30px，或干脆自绘（3×3 对齐键盘就是自绘 Rectangle + Label）。
30. **原版视频 provider 把 wx 也带进来了**：`video_provider_ffmpegsource.cpp`/`ffmpegsource_common.cpp` 里有多轨选择用的 `wxGetSingleChoiceIndex`，`subtitles_provider_libass.cpp` 有 `wx/intl.h`/`wxThread::IsMain()`；`av_qt_core` 用 wx PCH 编译这些原件即可（Qt 进程已链接 `libwxmono.a`）。但**多视频轨文件会弹 wx 对话框**（Qt 进程没有 wxApp），M2a 先接受（测试文件都是单轨），后续应在 `video_bridge` 里换掉 AskForTrackSelection。
31. **ffms2 索引缓存目录**：`GetCacheFilename()` 用 `agi::fs::CreateDirectory`，本环境下可能 fail-fast（见坑 5）。`VideoViewModel::openLocalPath()` 先按 `?local/ffms2cache` 用 `QDir::mkpath` 把目录建好，provider 看到的永远是已存在目录；`AEGISUB_QT_CONFIG_DIR` 也会把 `?local` 一起关进沙箱目录。
32. **libass blender 假定 `pitch == width * 4`**：`SubtitlesProvider::DrawSubtitles()` 直接用 `frame.data.data()` 和 `width*4` 当 stride，忽略 `VideoFrame::pitch`。ffms2 的 BGRA 输出可能带行 padding，所以 `VideoBridge::DecodeFrame()` 必须在调 draw **前**重排成紧凑缓冲（不能改原文件）。
33. **libass 会把叠加像素的 alpha 写成 0**：转 `QImage::Format_ARGB32` 时若原样保留，`QPainter` 会把字幕区域当透明，预览里出现「黑洞」。`VideoViewModel::renderCurrentFrame()` 逐像素把 alpha 置 `0xFF`。
34. **命令行打开的视频必须在 `engine.load()` 之后**：`VideoViewModel::openLocalPath()` 会同步取第一帧并发 `frameReady`；若在 QML 引擎加载前打开，`VideoPanel` 还没订阅信号，视频区会一直黑到下一次帧变化。`main.cpp` 把 `--video` 的处理挪到 `engine.load()` + `rootObjects` 检查之后。
35. **本机部署的 Material ToolTip 会打 QML 警告**：视频面板按钮挂了 `ToolTip.visible: hovered` 后，首次 hover 会打印 `QQmlComponent: Component is not ready`（部署目录的 ToolTip 组件加载失败，但不影响功能）。M2a 直接把 ToolTip 去掉，保持 stderr 干净；要恢复提示需先补齐/排查部署的 Qt Quick Controls 文件。
36. **原版 `DummyAudioProvider` 不能用来做波形测试**：它只支持 `silence`/`noise`（文档里的 `sine` 没实现），并且完全忽略 `ln` 参数，永远报告 2.5 小时长度。`AudioBridge::OpenDummy()` 自己实现 10 秒 440 Hz 正弦（带慢包络）的 `SyntheticSineProvider`，长度/内容都可控。
37. **XAudio2 player 的工厂签名带 `wxWindow*`（实际不用）**：`src/audio_player_xaudio2.cpp` 除这个参数外不依赖 wx；手动 `extern std::unique_ptr<AudioPlayer> CreateXAudio2Player(agi::AudioProvider*, wxWindow*)` 后传 `nullptr` 即可。另外 `AudioPlayerOpenError` 定义在**全局命名空间**（`src/include/aegisub/audio_player.h`），不是 `agi::`，catch 错会 C2039。
38. **没有音频设备时要降级而不是崩**：无头/沙箱环境下 `CreateXAudio2Player` 会抛 `AudioPlayerOpenError`（或播放时源语音失败）。`AudioBridge` 捕获后置 `UsingSilentFallback()`，用 `std::chrono` 墙钟推进播放头，打轴/波形功能照常。`AudioPlayer::GetCurrentPosition()` 在未播放时返回 0，所以 VM 必须先判 `IsPlaying()` 再取位置。
39. **波形峰值映射不能把 `end` clamp 到音频总样本数再均分列**：那样请求范围超出音频末尾时会把整段波形拉伸铺满视口（实测 3 秒 WAV 显示成 9 秒波形）。`ComputePeaks` 按**请求的时间范围**映射列，只有落在 `[0, num_samples)` 内的列读样本，其余列保持 0。
40. **Qt 6.6 的 `QQuickItem` 尺寸变化虚函数叫 `geometryChange(new, old)`**，不是 `geometryChanged`；写错 override 会报 C3668 且 moc 生成的代码一起失败（`AudioWaveformItem` 踩过）。
41. **拖拽打轴只在 mouseRelease 提交**：`mousePress`/`mouseMove` 只改预览线并 `update()`，松手时才 `AudioViewModel::commitLineTiming()`；否则每个 mousemove 都会产生一条 Undo 记录，撤销粒度完全失效。
42. **媒体区用「invisible + 动态 fillWidth」实现自适应**：`SplitView` 会忽略 `visible: false` 的子项，所以 VideoPanel/AudioPanel 各自绑自己的 visible；视频面板 `SplitView.fillWidth: !audioVM.hasAudio`，音频面板恒 `fillWidth: true`——单个可见时铺满整行，两者都关时整个媒体 SplitView 折叠回 M1 布局。
43. **QML `Shortcut` 无法区分 `Ctrl+S` 与 `Ctrl+Shift+S`**：对字母键，Qt 的 shortcut 匹配不把 Shift 当作区分条件，两条 `Shortcut`（`StandardKey.Save` / `StandardKey.SaveAs`）同时注册时**两条都不触发**（实测按下 Ctrl+Shift+S 无任何反应）。现在改由 `main.cpp` 的 `FileShortcutFilter` 在应用级过滤器里先吃 `ShortcutOverride`、再在 `KeyPress` 里按 Shift 分派，并通过 `QMetaObject::invokeMethod(root, "saveDocument"/"openSaveAsDialog")` 调 QML 函数（`Ctrl+Z/Y` 的 `UndoShortcutFilter` 是同一套路）。
44. **SRT 写出的 4 个静态 helper 在未链接的 `subtitle_format.cpp` 里**：只把 `subtitle_format_srt.cpp` 编进 `ass_qt_core` 会在 `SRTSubtitleFormat::WriteFile()` 处 LNK2019（`ConvertNewlines`/`StripComments`/`RecombineOverlaps`/`MergeIdentical`）。按方案 B 原文复制进 `src/qt_ui/subtitle_format_shim.cpp` 即可（它们只操作 `AssFile`，无 wx）。注意源码里的字面量是 `"\\h"`/`"\\n"`/`"\\N"`（C++ 字符串 `\h`/`\n`/`\N`，`boost::ireplace_all` 大小写不敏感所以 `\N` 也变真换行）——从文档/日志里抄代码时容易多转义一层。
45. **`TextField.textEdited` 不响应程序化赋值**：自动化（UIA `ValuePattern.SetValue`）或代码设置 `text` 只触发 `textChanged`，不触发 `textEdited`，于是 VM 永远拿不到新值（Shift Times 的 Apply 报 `No lines changed` / `Invalid time`）。`ShiftTimesDialog.qml` 的时间输入框改用 `onTextChanged` + `if (vm !== text)` 守卫（`loadForm()` 回填时不会反向写坏 VM）。这类「用户输入」信号在自动化里都不可靠，优先用 `onTextChanged` 并做值比较。
46. **XAudio2 失败时 `playFrom()` 仍返回 true（静音降级）**：`AudioBridge::PlayRange()` 在 XAudio2 初始化/播放失败时切换到墙钟「静音播放」并返回 true，`AudioViewModel::playFrom()` 因此也返回 true——音画同步这套逻辑照样按音频时钟推进（只是播放头来自墙钟、没有声音），状态栏会显示 `Silent playback (...)` 原因。所以「音频时钟驱动视频」不依赖真实声卡，但验证「可听声音」必须确认状态栏是 `XAudio2`；本机 Stage 11A 自动化运行期间 XAudio2 设备不可用（连 Stage 10B 的 WAV 也降级），E2E 用播放头推进与 `Stop` 可用性验证传输状态（见 §7）。
47. **Shift Times 的时间解析**：`agi::Time(std::string)` 的构造**不抛异常**（垃圾字符串静默变成 0），所以 VM 先用正则 `^[0-9]+(?::[0-9]+){0,2}(?:[.,][0-9]+)?$` 过滤空串/非法输入再交给 `agi::Time`；`int(agi::Time)` 仍是厘秒取整，与原版 wx 的隐式转换一致（亚厘秒会丢）。时间/帧加减用 `long long` 中间量再钳回 `int`，避免极端值溢出。
48. **多轨选轨绕不开原版 provider，但不能改它**：`video_provider_ffmpegsource.cpp` / `audio_provider_ffmpegsource.cpp` 的构造函数在 `TrackList.size() > 1` 时调用 `FFmpegSourceProvider::AskForTrackSelection()`，原实现是 `wxGetSingleChoiceIndex`（Qt 进程没有 wxApp，多轨文件会弹 wx 对话框或崩）。Stage 11B 的做法是**整文件替换**：把 `src/ffmpegsource_common.cpp` 复制成 `src/qt_ui/ffmpegsource_common_qt.cpp` 编进 `av_qt_core`（不编原文件、不改 `src/`），`AskForTrackSelection()` 改成查 `aegisub_qt::SetTrackSelector()` 注入的 `std::function`（无 selector 时回退第一条）。bridge 在创建 provider 前用 RAII guard 装好"返回指定 track id / 第一条"的 selector。不要尝试给原类加成员（`ffmpegsource_common.h` 在 `src/` 禁改）。
49. **两段式选轨（probe → QML picker → 指定 track 打开）**：先 `ProbeTracks()`（`FFMS_CreateIndexer` + `GetTracksOfType` + `FFMS_CancelIndexing`，不写索引）拿轨道列表；多轨且是交互入口时 VM 发 `trackSelectionRequired(path, kind, tracks)`，QML 弹 `TrackPickerDialog`；用户点 Open 后 `openLocalPathWithTrack(path, id)`，provider 构造期间 selector 直接返回该 id、不再询问。命令行 `--video/--audio` 与 `openLocalPathQuiet()`（开视频自动带音轨）走"自动第一条"，绝不弹窗；多轨取消只清 pending，保留当前媒体。
50. **probe 成本与索引缓存**：每次 open 都会多做一次 `FFMS_Indexer` 创建（只读容器头，开销很小）；真正的索引只在首次打开时由 `DoIndexing` 写入 `?local/ffms2cache/*.ffindex`，之后 probe/open 都读缓存。`AEGISUB_QT_CONFIG_DIR` 会同时隔离 `?local`（含 ffms2 缓存），自动化测试注意别复用旧缓存测不同文件。
51. **关键帧毫秒用 `TimeAtFrame(frame, agi::vfr::START)`，不是帧起点**：START 语义给的是"从该时间开始的行在该帧可见"的时间点，CFR 下它约等于帧边界往前半帧（24fps 实测首帧 `-20.8ms`、之后 `979.2 / 1979.2 / …`），所以关键帧毫秒表是 `{0(钳零), 979, 1979, 2979, 3979}`。吸附到 2s 关键帧后 EditBox/网格显示 **`0:00:01.98`** 而不是 `0:00:02.00`——写测试要按真实值断言。`VideoViewModel::currentFrameIsKeyframe` 也必须用同一个 `TimeAtFrameStart` 去二分，混用 `TimeAtFrame` 会在 CFR/VFR 下错位。
52. **不可见 QML `Label` 仍可能留在 UIA 无障碍树里**：`visible: false` 的 Label 在 Windows UIA 里可能仍以 Text 元素出现（Stage 11B 的 `KF` 徽标踩过：非关键帧也检测到 `KF`）。要让 UIA 真正看不到，改成"始终存在但文本为空"（`text: cond ? "KF" : ""`），这样按 Name 精确匹配 `KF` 才可靠；固定槽位宽度还能避免控制条跳动。
53. **AVI 的稀疏 idx1 关键帧标志在 libavformat 里不可靠**：按 `avidec.c` 逻辑 idx1 的 `AVIIF_INDEX(0x10)` 位应映射成 `AV_PKT_FLAG_KEY`，但实测对未压缩 rawvideo AVI（即使 idx1 只有 0/24/… 带 0x10）ffms2 仍把 120 帧全当关键帧（波形上出现密集紫线）。测试素材改用 ffmpeg 生成的 **mpeg4 MKV**（`-g 24 -keyint_min 24 -sc_threshold 0 -bf 0`），I 帧精确落在 0/1/2/3/4s；真实 XviD/H.264 等有正常 I 帧的 AVI/MKV 不受影响。
54. **PowerShell 5.1 `Start-Process -PassThru -RedirectStandard*` 拿不到真实 ExitCode**：`Process.ExitCode` 恒为空（用 `cmd.exe` 最小复现确认），导致自动化里 `APP_EXIT=0` 的断言形同虚设。Stage 11B 的 E2E 改为 .NET `Process` + `ReadToEndAsync` 双流读取，退出后再读 `ExitCode` 并落盘 stdout/stderr。
55. **双面板下控制条空间很紧**：视频面板 460px 时 `Play/步进/时间轴/Frame 时间码/Sync` 本来就放不下（Stage 10A 起 `Sync` 在双面板布局里被裁掉，UIA 文本仍完整）；Stage 11B 的 `KF` 徽标放在帧号槽位内部、不额外占宽，音频条则在面板宽 <700px 时隐藏时间区间 Label、`<620px` 时隐藏轨道标签，把空间留给 `Snap KF`、播放状态和音量。改这些宽度时注意别把 `Play Line`/`Snap KF`/`XAudio2` 状态挤出可见区域（UIA 断言不依赖可见宽度，但人眼看得到）。
56. **后台 dispatch 线程的 C++ 异常会直接杀进程（S14 音视频打开闪退的根因）**。`libaegisub/common/dispatch.cpp` 的 `Queue::Async` 在 catch 后会用 `invoke_main([=]{ std::rethrow_exception(e); })` 把异常交回「主线程钩子」；wx 版 `src/main.cpp` 是把 thunk post 到主循环并在 `EVT_CALL_THUNK` 处理器里 `try/catch`，而 Qt 版最初写成直通 `[](agi::dispatch::Thunk f) { f(); }`（`aegisub_core.cpp`），于是后台任务里任何逃出的异常都会在原 worker 线程重抛 → `std::terminate` → `abort()` → Windows **`0xC0000409`**（实测 `ucrtbase.dll+0xA527E` = `abort+0x4E`，`ExceptionInformation[0]=7` = `FAST_FAIL_FATAL_APP_EXIT`；5 个 WER dump 全同签名，且都是 `ProcessIntegrityLevel=0x1000` 的受限令牌进程）。现已给 `invoke_main` 的 `f()` 包 `try/catch(agi::Exception/std::exception/...)`，异常只写 stderr；**不要**在 dispatch 任务里假设「异常会回到主线程」。
57. **日志 emitter 不能假设消息是 UTF-8**。`libaegisub/windows/log_win.cpp` 的 `EmitSTDOUT` 对每条日志都做 `charset::ConvertW(buff)`（`utf-8`→`utf-16le`、`enableSubst=false`），而日志并不保证是 UTF-8：`libaegisub/common/fs.cpp` 的 `CHECKED_CALL` 用 **POSIX errc 常量**（如 `permission_denied`=13）去 switch **Win32 错误码**（`ERROR_ACCESS_DENIED`=5），匹配不上时走 default 分支先 `LOG_D(...) << ec.message()`；本机（ACP 936）这条 `ec.message()` 是 GBK 的「存取被拒。」，转 UTF-8 时抛 `agi::charset::BadInput`，再配合坑 56 变成 0xC0000409 闪退。Qt 前端现在**不订阅 `EmitSTDOUT`**，改用 `aegisub_core.cpp` 里的 `StderrLogEmitter`：原始字节 `fprintf(stderr, ...)`、不转码、不抛异常；默认只输出 Exception/Assert/Warning（Info/Debug 太吵；但 **Warning 也会进 stderr**，例如无音频设备的 `Silent playback`，所以自动化断言 stderr 时不要假设「为空/无媒体告警」，应按关键字断言），`AEGISUB_QT_LOG_STDERR=0` 关闭全量、非 `0` 值开启全量。日志里要打平台错误信息时只打数值错误码，不要打本地化的 `ec.message()`。
58. **`?local` 必须由 Qt 侧无条件准备，且按三级回退**。`?local` 默认 `%LOCALAPPDATA%\Aegisub`（`libaegisub/windows/path_win.cpp`），ffms2 索引缓存写在 `?local/ffms2cache`；`FFmpegSourceProvider::GetCacheFilename()` 仍会尝试建该目录。受限令牌/只读配置/CI 下建目录失败会同时触发坑 56+57。现在 `aegisub_core.cpp` 启动时用 `QDir` 无条件准备 `?local` 与 `?local/ffms2cache`：`prepareDirectory()` 要求路径必须是目录（普通文件占位也会被判失败），写权限用**临时文件真实探测**（不要用 `QFileInfo::isWritable()`——Windows 下 `_waccess` 对目录只检查存在性，实测恒真），不可写时依次回退 exe 旁 `.qt_local`、`%TEMP%\Aegisub-qt\local`；`AEGISUB_QT_CONFIG_DIR` 模式只认 override 目录、不向目录外回退。`ffmpegsource_common_qt.cpp::GetCacheFilename()` 的建目录改为非抛的 `std::filesystem::create_directories(..., ec)`，失败只写数字错误码——缓存目录建不出来只意味着下次重新索引，绝不再崩。
59. **`FFMS_Init` 必须先于 `FFMS_CreateIndexer`**。Stage 11B 的 `ProbeTracks()` 原来先 `FFMS_CreateIndexer`、后面建 provider 时才 `FFMS_Init`（`ffmpegsource_common_qt.cpp`）。本版 ffms2 的 `FFMS_Init` 只做 `call_once { av_log_set_level(...) }`（`subprojects/ffms2/src/core/ffms.cpp`），暂时无害，但头文件契约要求它先跑（`ffms2.h`：「Pass 0 to both arguments」）；现已前移到 `FFMS_CreateIndexer` 之前。`ProbeTracks` 用 RAII `IndexerGuard` 保证所有路径都 `FFMS_CancelIndexing`，并整体 `try/catch`；`VideoBridge::LoadSubtitles`（libass 的 `LoadSubtitles` 会抛 `agi::InternalError`）与 `main.cpp` 的 CLI `--video/--audio` 打开也都补了 `try/catch(...)`——Qt 6.6 不会吞 `Q_INVOKABLE`/槽里逃出的异常（同样 terminate→abort）。
60. **P4 Unicode 路径窄化（已解决）**：Qt 原来漏掉了 [wx 的 Boost 路径初始化](../src/main.cpp#L124)。Windows 下 [InitializeCore](../src/qt_ui/aegisub_core.cpp#L143) 在启动 dispatch 前用 `boost::locale::generator().generate("en_US.UTF-8")` 给 `agi::fs::path`（`boost::filesystem::path`）做 `imbue`，只替换路径 `codecvt`，不改全局 C/C++ locale。字幕和媒体统一用 `QString::toStdWString()` 构造原生路径；探测、原版 provider 和 `.ffindex` 的 `.string()` 再统一输出 UTF-8。此版 [FFMS_Init](../subprojects/ffms2/src/core/ffms.cpp#L79) 的两个参数不参与编码，保留 `(0, 0)`；媒体由 libavformat 打开，索引由 [FFMS2 FileHandle](../subprojects/ffms2/src/core/filehandle.cpp#L31) 经 AVIO 读写，均走 [FFmpeg 的 Windows UTF-8 主路径](../subprojects/ffmpeg/libavutil/file_open.c#L43)，转换成宽串后用 `_wsopen`，不需要 8.3 短名。视频与自动音轨共用规范化绝对媒体路径，缓存键用该路径的 UTF-8 CRC、文件大小和修改时间；索引基名为 ASCII，缓存父目录可含中文。原版 provider 命中也会 `Touch()` 索引，mtime 变化不代表重建。`ComputeSpectrum()` 现在捕获 `agi::Exception`、`std::exception` 和未知异常，未计算列保留为零，绘制端也检查输出缓冲尺寸。


61. **`agi::Exception` 不继承 `std::exception`，GUI/退出边界的 catch 必须单列它**。`libaegisub/exception.h` 里 `agi::Exception` 是独立类（不是 `std::exception` 派生），所以 `catch (std::exception const &)` 接不住 `agi::fs::FileNotFound`/`FileSystemError`/`AccessDenied` 等。S14 复测在「安装目录只读 + `?user` 回退目录也不可写」时抓到第二个 `0xC0000409`：`aboutToQuit` → `FlushOptions` → `Options::Flush` → `io::Save(?user/config.json)`（`libaegisub/windows/fs.cpp` 的 `Save` 建目录/建文件失败）抛 `agi::fs::FileNotFound` → 原 `FlushOptions` 只 catch `std::exception` → 逃出 `aboutToQuit` → `std::terminate` → `abort()`。现已给 `FlushOptions` 补 `catch (agi::Exception const&)`/`catch (...)`，`main.cpp` 的 CLI `--video/--audio` catch 也补了 agi 分支。规则：所有从 Qt 事件循环/槽/`aboutToQuit`/QML `Q_INVOKABLE` 可达的边界，catch 列表必须含 `agi::Exception`（或直接用 `catch (...)` 兜底 + 记日志）。

62. **QML 的字符索引是 UTF-16，不能直接当 UTF-8 字节偏移用**。`Text.positionAt()` 返回 UTF-16 code unit 索引，可能落在代理对中间，也可能落在「基字符 + 组合附加符」之间；直接用 `std::string::substr` 会切断多字节字符或字素簇。Stage 19B 的 `splitSyllableAtChar()` 先用 `QTextBoundaryFinder::Grapheme` 找最近的字素簇边界，再沿原始 UTF-8 字节只走完整码点得到 byte offset，最后交给 `AssKaraoke::AddSplit`。新增的 Stage 19B 测试用中文和 `e` + U+0301 验证了切分后文本仍可无损往返。
63. **QML delegate 的 `height: parent.height` 会形成绑定环**。Karaoke 切分条最初写的是 `Row { Item { height: parent.height ... } }`，delegate 的 `Row` 没有显式高度，父高依赖子高、子高又依赖父高，最终裁成一条细缝，文字只露出一小截；截图阶段才暴露。修复方式是给 delegate `Row` 显式 `height: syllableRow.height`（或直接给子项固定高度），不要让父子高度互相绑定。
64. **`agi::Time` 的 `int` 转换按厘秒四舍五入**：`operator int()` 返回 `(time + 5) - (time + 5) % 10`，所以 `int(line->End) == fps.TimeAtFrame(...)` 这种比较会差 0..9 ms（Stage 21 实测 END 帧得到 8825、`int(End)` 是 8830）。时间/帧断言要比较 `GetAssFormatted()`，或把期望值也套一层 `agi::Time(ms)`；`FrameAtTime`/`TimeAtFrame` 本身的入参同样经过这个厘秒化，和原版 `TimeEdit` 一致。
65. **两个 ScrollView 不要直接放进同一个 RowLayout**：两个 `TextArea` 的 `height: implicitHeight` 会经 ScrollView 的 implicit 尺寸反馈给 RowLayout，ColumnLayout 在初始布局时报告 `Layout polish loop detected ... Aborting after two iterations`。Stage 21 的 Show Original 分栏改成普通 `Item` + 两个锚定 `ScrollView`（左窗宽度按父宽比例），尺寸只由父 Item 决定，警告消失。定位这类问题的办法是先把可疑布局换成单 ScrollView 二分。
66. **Duration 的帧定义是 `endFrame - startFrame + 1`，不是差值**：Start 用 `FrameAtTime(Start, START)`，End 用 `FrameAtTime(End, END)`；按帧写 Duration N 时 `End = TimeAtFrame(startFrame + N - 1, END)`。直接写 `startFrame + N` 会让每行差一帧，VFR 下更明显。
67. **撤销会换入新的 `AssDialogue` 副本**：`UndoManager` 恢复的是整份 `AssFile` 快照，拷贝构造会给每行分配新的全局 `Id`，因此按 Id 跟踪的 `originalText` 会在撤销后重新捕获还原文本（原版 `InitialLineState` 同样按 Id 判断，行为一致）。不要把 `AssDialogue*` 跨 Undo 保存使用。
68. **离屏 `QTest` 的窗口级鼠标事件不会到达 `QQuickPaintedItem` 覆盖层**：Stage 22 实测 `QTest::mousePress(window, …)` 能驱动 `VideoViewport` 的中键 Pan（Stage 20 用例），但左键事件不会路由到叠在它上面的 `VisualOverlay`（hover 坐标始终为空），原因与 QQuickWindow 对 pointer handler/覆盖层的合成事件分发有关。测试改为把 `QMouseEvent` 在 `overlay->mapFromScene()` 后直接 `QCoreApplication::sendEvent(overlay, …)`，仍然经过覆盖层真实的 `mousePress/Move/Release`、`setKeepMouseGrab` 之外的全部逻辑与 VM 提交路径；真实桌面输入不受影响。同一用例里若要校验 `menuShortcut`，还必须先把焦点放到视频面板（菜单提示跟随 `focusInfo` 的 `hotkeyContext`，而不是调用方传的 context）。
69. **打开字幕时的 “Load Linked Files?” 对话框会污染截图**：`DocumentViewModel::requestLinkedMedia()` 在 `App/Auto/Load Linked Files` 为 Ask（默认 2）时对每次 `openLocalPath()` 都发 `linkedMediaRequested`，QML 弹模态框；测试里反复重开同一份字幕时它会一直挡在画面上（且 `hotkeysBlocked` 变真）。用例开头把该选项设为 `0`（Never）即可；`1`（Always）会按字幕里的空关联把已打开的 Dummy 视频关掉。
70. **矢量/透视拖动期间不要回读刚写的标签**：`setVectorClip` 与 `setPerspectiveTags` 按原版规则只写 1–2 位小数，拖动时若每帧从文本重解析内存状态，手柄会随舍入逐帧漂移（表现为拖到某点又弹回）。`VisualToolsViewModel::refresh()` 用 `dragging_ && committing_` 区分“自己拖动中的提交”，此时保留内存里的 `VectorClipPath` / `PerspectiveParams` 与四边形，只继续重读其它工具属性；`endDrag()` 再统一从标签同步。

### Stage 12：视频视觉工具（M3 路线 B）

- `VideoViewportItem::contentRect` 是实际绘制视频帧的等比居中矩形（不含黑边），尺寸或帧宽高比改变时重新计算。`VisualOverlayItem` 的绘制、八个裁剪手柄的命中、鼠标坐标与脚本坐标互转共享此矩形。`Std` 只显示悬停坐标；`Pos` 可从准星或画面开始定位；`Clip` 可拖角、拖边、框内平移，也可在已有框外拖出新框。无矩形标签时以整帧虚线框起步。
- `ass_tag_utils` 按原文区间编辑顶层覆写标签，不重写正文、中文或其他标签。锚点取显式 `\pos`、`\move` 起点，或按样式/行边距及 `\an`/`\a` 算出的静态位置。首次写静态 `\pos` 会移除与之冲突的顶层 `\move`，可撤销。`Clip` 只编辑普通矩形 `\clip`；不改矢量、反向 `\iclip` 或 `\t(...)` 内嵌裁剪，只有矢量或反向标签时不额外插入普通矩形。
- `VisualToolsViewModel` 使用 `COMMIT_DIAG_TEXT` 展开实时 EditBox/网格联动，通过 `commit_bridge` 的返回 ID 合并同一手势的撤销快照。切行、换工具、文档替换、Undo/Redo 或失去鼠标捕获会结束当前手势。`×` 是独立可撤销提交。视频预览在拖拽时用 16ms 合并刷新，松手补画最后状态；键入文字仍用 100ms 防抖。缺失的 `PlayRes` 按轴回退视频尺寸或 384×288，libass 预览使用同一分辨率而不改写文档头。
- `VideoPanel` 左侧新增 36px 工具栏；控制条使用紧凑播放按钮和独立 `KF` 槽位，窄面板在第二行显示坐标以保留 `Sync` 和时间轴。新增 `qt-ass-tag-utils` Meson 测试，无额外运行依赖。

**构建与实测（2026-11-24，`feature`，未提交）**：

- `bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe src/qt_ui/qt-ass-tag-utils-test.exe` → `EXIT 0`，Qt 与单测均链接成功；单测程序运行 `EXIT 0`。全量 `bash .build-tools/build_ninja.sh` → `EXIT 0`，原版 `aegisub.exe` 正常链接。日志：[Qt](../build/stage12-qt-final.log)、[双轨](../build/stage12-full.log)。
- Windows UI Automation + 实际窗口截图 **38/38**。`test_stage6_input.ass` + Dummy Video：默认准星未写标签；鼠标仍按住时，`\pos(254.2,109.7)` 已出现在 EditBox/网格、标题出现 `*`，黄色字幕像素向左移动。原行加入 `\i1\fad(0,30)` 后对中文行另做拖拽，标签及正文逐字保留；一次 `Ctrl+Z` 恢复拖拽前覆写块。[定位截图](../build/stage12-e2e/20261124-214306/03_pos_mouse_held.png)、[中文和原有标签截图](../build/stage12-e2e/20261124-214306/08_pos_chinese_tags_held.png)。
- 裁剪右边拖到 `\clip(0,0,642,720)` 时，松手前黄色字幕像素已由 1083 降到 560；单次撤销恢复原文和干净标题，Redo 恢复矩形；`×` 清除及一次 Undo 通过。手改 `\pos(100,100)`、切行后准星跳转及 `Std` 悬停 `640, 359` 均通过。双面板 `Sync` 可见且可切换，`KF` 在第 49 帧出现、下一帧消失。两次 GUI 实例正常退出 `0`，stderr 无 QML 警告/错误或致命错误；原始 ASS 文件哈希不变。[裁剪截图](../build/stage12-e2e/20261124-214306/05_clip_mouse_held.png)、[双面板截图](../build/stage12-e2e/20261124-214306/10_dual_panel_sync_kf.png)、[实测记录](../build/stage12-e2e/20261124-214306/transcript.txt)。
- Stage 11 回归 **7/7 套**：音画同步 29/29、无音轨 6/6、Shift Times 28/28、SRT 29/29、多音轨 34/34、关键帧/吸附 45/45、多视频轨 34/34。关键帧及多视频轨在临时脚本改用可见按钮/菜单控件定位后复跑通过；不改原回归脚本。[首轮日志](../build/stage12-regression.log)、[补跑日志](../build/stage12-rerun.log)。

## 6. 已知限制（下一步工作）

- **设置页对齐**：原版 157 项中，31A/31B/31C-1/31C-2/31C-3/31C-4（121 项）与 Stage 33（2 项工具栏设置）已完成全部 **123** 项适用设置（当前 `HAVE 123 / UI 0 / P1 0 / P2 0 / NA 34`）；剩余 34 项对当前单 provider/Qt 架构不适用或为原版死项。逐项清单与记录见 [preferences-parity.md](preferences-parity.md)。
- **缺失的原版菜单命令（4/119）**：原版 `default_menu.json` 顶层 `main` 菜单共 119 个命令条目（另有上下文/工具栏条目），Stage 33 接入 `app/toggle/toolbar`、Stage 35A 补挂 `edit/line/join/as_karaoke` 与 `edit/line/recombine`、Stage 37 补齐 `edit/line/split/by_karaoke` 与 `tool/time/kanji` 后，顶层菜单已接入 **115/119**（91/91 默认热键全覆盖），尚缺 `app/new_window`、`app/updates`、`audio/open/blank`、`audio/open/noise`。
- **Save As 的原生对话框自动化**：Stage 11A 起已覆盖——Windows 的 `FileDialog.SaveFile` 会弹出 `#32770` 原生窗口，自动化流程是「File 菜单 → Down×4 → Enter → 找到 `#32770` → 用控件 id 1001 `WM_SETTEXT` 写入绝对路径 → 点控件 id 1（保存）」，之后弹窗关闭、标题切到新文件名（见 §7）。仍依赖 Windows 原生对话框；换成非原生实现的环境需要另写。
- **撤销粒度**：快照式 undo 每次提交都深拷贝整个 `AssFile`（1000ms 合并窗口内只保留一份），大文件 + 高频输入时内存/CPU 有开销；栈上限 100 步，保存点被挤出后文档会一直显示「已修改」。
- **EditBox 剩余缺口**：三边距、Time/Frame 按帧编辑、Show Original、Edit Style、多选 `<multiple>`、完整语法高亮/背景色覆盖、Call Tips、时间框覆盖输入以及排版快捷按钮栏（`\b`/`\i`/`\u`/`\s`、`\fn`/`\fs`、`\1c`–`\4c`）已补齐；仍没有原版的时间微调按钮（±10ms/±帧）、自动定位到视频时间、同义词词典，边距钳制为 `0..9999`（比 wx 窄），`availableStyles` 只来自当前文件的 `[V4+ Styles]`（不读样式库）。
- **网格操作仍有缺口**：已支持插行 / 复制 / 删行 / 多选批量操作 / 行折叠（含 Undo/Redo）以及当前帧可见高亮与时间碰撞标红（Stage 31C-2），但拖拽框选、表头点击排序与跨行拖动仍未做；`refresh()` / 撤销后的 `refreshPreservingActiveRow()` 仍是全量 `beginResetModel`，行数很多时每次增删都要整体重绘。
- **查找替换限制**：只在当前文件内搜索（没有跨文件/批量目录替换）；命中只是选中整行，网格里不会高亮具体匹配片段；普通模式替换是字面量（正则模式用 `\1` 反向引用，不支持 `$1` 写法）；`In selection` 只在有多选时生效。
- **样式管理器限制**：Stage 29B 已实现样式库（`AssStyleStorage`）与当前脚本双栏及多选操作，Stage 32A 已补齐 `ScaleX` / `ScaleY` / `Spacing` / `Angle` / `Encoding`；四个色块已接入 ColorPicker（颜色 + 不透明度单次提交），但预览是纯 QML `Text`，只反映字体/字号/粗斜下删/主色/描边色，不渲染 ASS 的阴影、不透明度混合等真实效果；删样式不做引用修复（与 wx 版一致，字幕行会保留指向已删除样式的名字）。
- **菜单/工作区限制**：Qt Quick `Label` 不解析 `&` 助记符，菜单栏标题里的 `&` 被剥掉了（`Alt+F` 这类键盘导航不可用）；菜单的快捷键列由 `ShortcutMenuItem` 自绘，并由热键 ViewModel 动态提供提示；状态栏编码在新建文档和保存后固定显示 `UTF-8`（保存永远写 UTF-8）；主工具栏（`app/toggle/toolbar`）、工作区文件拖放（`DropArea`）与命令行多文件分派已分别在 Stage 33 与 Stage 35A 补齐，仍缺 `app/new_window` 多窗口入口。
- **大文件性能**：`ListView` 已复用 delegate，但尚无分页/滚动加载。
- **打开/保存编码与格式限制**：Stage 32C 已补齐指定编码打开（`subtitle/open/charset`）、另存编码选择器（`Save Subtitles with Charset...`）、MKV/MKA/MKS 内置字幕提取（`subtitle/open/video`）及 SRT `CanSave()` 有损预警告；Stage 35B 已接通内置 `Fix Styles` 与 `Transform Framerate` 导出滤镜；仍不支持 MicroDVD / TTXT / TranStation / Encore / Plain Text / EBU STL 等扩展格式。
- **未保存确认框**：Stage 28A 已修复取消或写入失败时清除未命名文档后续动作；没有「稍后再说」以外的记忆。
- **Properties 已补全**：8 个 Script Info 文本域、LayoutRes、YCbCr Matrix、WrapStyle、ScaledBorderAndShadow 与两个 From Video 均已接入；仍没有原版的 Help 按钮和“修改后立即生效”的逐字段提交（统一在 OK 时单次提交）。
- **Dummy / Video Details / ColorPicker 限制**：Autosave 已在 Stage 29B 支持 `Path/Auto/Save`、`Path/Auto/Backup` 与 `?user/recovered` 三目录；Dummy 的非预设分辨率显示 `Custom`；Video Details 不显示 provider warning、颜色范围等底层字段；ColorPicker 无屏幕取色器、无 HSL 列，ASS 输入框为只读预览，最近色上限 32 且没有可见的清空按钮（VM 有 `clearRecentColors()`）。
- **视频预览（Stage 10A）限制**：Stage 32B 已将 `QtBackgroundRunner` 升级为工作线程 + 可取消进度弹窗（FFMS2 建索引与 libass 字体缓存不再卡死 UI）；帧解码仍在 GUI 线程同步完成，4K/高码率播放可能掉帧；Override AR / Overscan / 缩放 / Pan 与 Detached Video 已接入，打开视频时的脚本分辨率不匹配处理与 `Default to Video Zoom` 已在 Stage 31C-2 补齐；Dummy 视频是固定棋盘格，不随时间变化（用于验证字幕叠加而不是动态画面）。
- **视频/字幕状态**：`VideoViewModel` 只在有视频时维护 libass track；关闭视频后不会保留最后一帧；`Sync` 勾选时切行会强制 seek（播放中不 seek），没有 Aegisub 的“自动滚动”与“按帧编辑”联动。
- **音频波形（Stage 10B）限制**：只支持单声道 S16（经 `CreateConvertAudioProvider` 统一转换），没有立体声波形；峰值是整段可见范围一次性读取，超长音频（数小时）+ 高缩放下每次视口变化会重算，没有多级 mipmap 缓存；RAM 缓存按 `Audio/Cache/Type` 默认 1 会把整条音轨解码进内存（与 wx 版一致，长视频音频内存占用高）；`Audio/Cache/Type=2`（HD 缓存）未接，桥里回退到 Lock 模式；多音轨用户交互已由 Stage 11B 的 Qt `TrackPickerDialog` 接管；自动滚动跟随播放头（Follow Playhead）、31A/31B 的拖拽/线宽/颜色/开关选项以及 31C-1 的非活动行边界、`Maximum + Average` 波形样式、悬停自动聚焦与秒线自定义颜色均已接通；播放只支持活动行区间，没有循环播放与速率控制；波形/频谱配色方案跟随 Monet 主题（不提供原版静态预设）。
- **音频与视频的联动（Stage 11A 已接通，仍有缺口）**：打开真实视频会自动加载同文件音轨，播放以音频时钟为准、暂停/定位/关闭双向同步（见 §3），并已接入 `time/lead/in`、`time/lead/out` 与单帧步进试听（`Audio/Plays When Stepping Video`，Stage 31C-1）；但仍没有音视频偏移调节及「按帧对齐/吸附」；`Play Line` 只播当前活动行、不播选区外的连续音频；音频比视频短时播到音频结尾会停掉视频（反之视频到最后一帧也会停音频），没有「循环/续播」策略；多音轨文件已由 Qt `TrackPickerDialog` 处理（Stage 11B），但不会记住每个文件上次选中的轨道。
- **Karaoke 打轴（Stage 19B / 37）限制**：与原版一致不支持 `\kt`（它要求相邻音节首尾严格相接）；Stage 37 已补齐 `Audio/Auto/Commit` 自动提交开关、按音节拆分行（`edit/line/split/by_karaoke`）与 Kanji Timer（`tool/time/kanji`）；切分条用 `Flickable` 水平滚动，没有原版左右箭头的按住连滚；Karaoke 模式退出时丢弃未提交的时间/切分草稿（不写文档，因此不会产生额外的撤销步）；音节试听复用 `playRangeMs()`，仍受 `Audio/Cache/Type` 与 XAudio2/静音降级策略约束。
- **纯 Qt 多轨选轨（Stage 11B）限制**：只对 ffms2 能枚举出多轨的容器生效（AVI/MKV/MKS/MP4 等）；每次 open 会多做一次轻量 `FFMS_Indexer` probe（只读头，成本低）；Stage 35A 已补齐命令行多位置文件按扩展名自动分派（字幕/视频/音频/时间码/关键帧），与 `--video`/`--audio` 及开视频自动加载音轨一样固定选第一条，暂不支持 `--audio-track N` 之类的参数；`Audio → Select Audio Track...` 会在当前文件上重新 probe 并重开（会停止播放、重解码/波形，不保留播放位置）；取消选轨会保留原来已打开的文件和面板状态，但不会把"已关闭的旧文件"恢复回来；选轨结果没有持久化（关闭/重开文件会回到第一条）；多轨标签只在音频面板较宽（>620px）时显示。
- **关键帧显示/吸附（Stage 11B）限制**：关键帧完全来自 `VideoProvider::GetKeyFrames()`——Dummy 视频没有关键帧（紫线与吸附自然不可用），部分容器/编码没有关键帧信息时同样为空；不提供"按帧吸附"或"吸附到帧边界"，只吸附关键帧；吸附开关、距离（`Audio/Snap/Enable`、`Audio/Snap/Distance`）与对话/卡拉 OK 模式关键帧显示开关已接入设置页，按住 `Shift` 可临时禁用吸附；关键帧只影响 Start/End 手动打轴，不影响视频跳转/定位逻辑；全关键帧素材（如未压缩 AVI）在波形上会呈现密集紫线（技术上是正确的，未做密度过滤）。
- **Shift Times（Stage 11A）限制**：只平移 Start/End（不动样式/文本/图层），没有原版的 `shift_history.json`（最近 50 条历史）；没有预览/试算；时间输入按厘秒取整（`agi::Time` 的 int 转换），亚厘秒会丢；`Selection onward` 以首个选中行起算（无选中时用活动行），与原版「从第一个命中行往后全部行」一致；帧模式完全依赖已打开视频的帧率/时间戳映射（VFR 用 `FrameAtTime`/`TimeAtFrame` 的 START/END 语义），没有视频时该选项禁用；`Apply` 不关闭窗口（原版 Apply 即关窗），可连续调整多次，每次都是一条独立 Undo。
- **SRT 读写（Stage 11A / 32C）限制**：`Save Subtitles` 默认写出 UTF-8，另存编码需求可走 Stage 32C 补齐的 `Save Subtitles with Charset...` 与 `SRTSubtitleFormat::CanSave()` 有损预警告；ASS→SRT 仍会按原版规则丢样式/注释行、拆分或合并重叠/相同行（样式全部落到 `Default`，SRT 本身没有样式）；没有 SRT 专属导入/导出选项（帧率、默认样式目录仍走 `agi::Options`）；SRT 的 `<font color=...>` 等标签按原版 `SrtTagParser` 能力处理，不支持全部 HTML。
- **跨平台与多引擎**：Fonts Collector 仅实现 Windows（GDI/DirectWrite），未接入 fontconfig / CoreText；音频输出仅接入 XAudio2；**bestsource** 在本机构建中被禁用（子模块 `libp2p` 在 bitbucket 需要认证），视频源只有 ffms2，不含 AviSynth / VapourSynth / YUV4MPEG。
- **视频视觉工具（Stage 22/27B）限制**：Rotate XY 不提供拖动 `\org` 的原点三角手柄，角度按 1 位小数写 `\frx`/`\fry`；Vector Clip 没有原版的手绘/平滑手绘/框选子工具，也没有“取反后填充”的原版多边形着色（用奇偶填充近似），路径隐式闭合且高精度坐标会被重写成 2 位小数；Perspective 只有 org mode center，没有 nofax/keep 与外部平面，文本 bbox 是 `QFontMetricsF` 近似值（特殊字体引导框可能略偏移）；工具网格按设计意图对称绘制，原版颜色数组只让部分线段可见。

### 6.1 后续功能完善计划（按需求度排序）

> 按日常译制/打轴/特效工作流的使用频率与阻塞程度排序，共分 5 个优先级梯队；所有改动继续严格限定在 `src/qt_ui/` 与文档内，保持零 wx 依赖与双轨构建。

#### P0 — 高频日常痛点与核心工作流（最优先）

1. **异步视频索引与字体缓存进度弹窗（已完成，Stage 32B）**
   - 已将 `QtBackgroundRunner` 升级为工作线程执行 + 可取消的 `BackgroundProgressDialog.qml` 进度弹窗，消除 FFMS2 建索引与 libass 字体索引时的 UI 卡顿。
2. **Stage 31C-2（网格与视频核心感知，10 项设置，已完成）**
   - 已补齐字幕网格**当前帧可见行高亮**与**活动行时间碰撞标红**，以及表头/行号列/分隔线/选中注释背景色。
   - 已接入打开视频时的**脚本分辨率不匹配处理**（`Video/Script Resolution Mismatch`：Never / Ask / Always set / Always resample，复用 `ResampleViewModel`）。
   - 已接入视觉工具悬停自动隐藏（`Tool/Visual/Autohide`）与 `Video/Default to Video Zoom`。
3. **Stage 31C-1（音频波形打轴体验，7 项设置，已完成）**
   - 已补齐波形**非活动行边界**（含注释行开关与颜色）、**Maximum + Average 波形样式**、**秒线自定义颜色**、**鼠标悬停自动聚焦音频面板**（`Audio/Auto/Focus`）与**视频单帧步进试听音频**（`Audio/Plays When Stepping Video`）。
4. **高频字幕文件 I/O 缺口（已完成，Stage 32C）**
   - 已接入零 wx MKV/MKA/MKS 字幕探测与提取（`subtitle/open/video` + 多轨 `TrackPickerDialog`）。
   - 已接入 `subtitle/open/charset`、另存编码选择器（`Save Subtitles with Charset...`）与 SRT 导出有损预警告（`CanSave()`）。
5. **Styles Manager 字段补齐（已完成，Stage 32A）**
   - 已补齐 `ScaleX`、`ScaleY`、`Spacing`、`Angle`、`Encoding` 五个常用 ASS 样式字段。

#### P1 — 进阶排版、编辑效率与脚本生态

6. **Stage 31C-3（EditBox 高亮、Call Tips 与时间框覆盖，12 项设置，已完成）**
   - 已将 [ass_syntax_highlighter.cpp](../src/qt_ui/ass_syntax_highlighter.cpp) 迁移至复用 `agi::ass::SyntaxHighlight` / `SyntaxStyle`，补齐注释、绘图命令/坐标、端点下划线、标点斜杠、错误背景与卡拉 OK 模板/变量高亮及 EditBox 背景色覆盖。
   - 已接入 `agi::GetCalltip` 光标处标签提示（`App/Call Tips`）与时间框覆盖输入模式（`Subtitle/Time Edit/Insert Mode`）。
7. **字幕网格交互与大文件性能**
   - 支持鼠标拖拽框选、表头点击排序、跨行拖动；将增删行从全量 `beginResetModel` 改为局部 `beginInsertRows` / `beginRemoveRows`（或区间刷新），降低长剧本重绘开销。
8. **卡拉 OK 进阶工具（已完成，Stage 37）**
   - 已接入按卡拉 OK 音节拆分行（`edit/line/split/by_karaoke`）、**Kanji Timer**（`tool/time/kanji`，达成主工具栏 28/28 = 100%）以及 `Audio/Auto/Commit` 自动提交开关。
9. **视频视觉工具高级模式**
   - 补齐 Rotate XY `\org` 原点手柄、Vector Clip 手绘/平滑手绘/框选子工具、Perspective `nofax/keep` 与外部平面模式。
10. **主工具栏与工作区入口（已完成主工具栏 28/28：Stage 33 / 34 / 35A / 37）**
    - Stage 33 已补齐主窗口顶部可开关工具栏（`app/toggle/toolbar`）及 `App/Show Toolbar`、`App/Toolbar Icon Size` 设置项；Stage 34 已补齐 Windows 自绘标题栏；Stage 35A 已补齐工作区文件拖放（`DropArea`）、命令行多文件按扩展名分派、顶层 `Subtitle` 菜单 `edit/line/join/as_karaoke` / `edit/line/recombine` 与 EditBox 排版快捷按钮栏（`B/I/U/S`、`Font`、`\1c`–`\4c`）。
11. **Stage 31C-4 与内置导出滤镜（已完成，Stage 35B）**
    - Stage 31C-4 已实现脚本内本地脚本列表、`$`/`~`/`/` 路径解析与 `Path/Automation/Base`；Stage 35B 已完成原版 `Fix Styles` 与 `Transform Framerate` 内置导出滤镜迁移。

#### P2 — 中低频辅助工具与体验打磨

12. **对话框与编辑细节打磨**
    - Color Picker：屏幕取色器（Eyedropper；同步启用 `Tool/Colour Picker/Restrict to Window` 设置）、HSL 数值列、可编辑 ASS 颜色输入框、清空最近色按钮。
    - Shift Times：`shift_history.json` 历史记录与试算预览。
    - Styles Manager：改为 libass 真实渲染样式预览（还原阴影、描边与透明度混合）。
    - EditBox：时间微调按钮（±10ms/±帧）、自动定位到视频时间、同义词词典（`thesaurus`）。
13. **扩展字幕格式导入导出**
    - 按需求接入 Plain Text 导入（`dialog_text_import`）、MicroDVD、TTXT、TranStation、Encore 与 EBU STL（`dialog_export_ebu3264`），同步启用 `Subtitle Format/{MicroDVD,TTXT,TXT}/Default Style Catalog` 设置。
14. **多窗口与音视频便利性**
    - `app/new_window` 新建独立窗口；菜单 `&` 助记符键盘导航（`Alt+F` 等）；超长音频多级 mipmap 峰值缓存、每文件音轨选择记忆、区间循环与变速播放。

#### P3 — 跨平台与多引擎扩展（按需）

15. **跨平台适配（Linux / macOS）**
    - Fonts Collector 接入 `fontconfig` / `CoreText`；音频播放接入 PortAudio / PulseAudio / OpenAL（同步评估 `Player/Audio/*` 设置）。
16. **多 Provider 与底层优化**
    - 按环境支持 BestSource / VapourSynth / AviSynth / YUV4MPEG、音频 HD 缓存（`Audio/Cache/Type=2`）、`audio/open/blank` 与 `audio/open/noise`、增量 Undo 栈以降低超大文件内存占用；对应启用 `Audio/Cache/HD/Location`、Provider/Player 选择及 BestSource / VapourSynth / AviSynth / Spectrum 参数设置。

#### 暂不计划（架构差异 / 已取代）

- `app/updates` / `App/Auto/Check For Updates`（原版 3.2 更新检查服务器与规则不适用本 fork）。
- 原版静态波形/频谱配色方案（`Colour/Audio Display/Spectrum`、`Colour/Audio Display/Waveform`）与原版死项（`Limits/Find Replace`、`Automation/Autoreload Mode`）。

## 7. 验证方式

- 编译：`.build-tools\build.bat aegisub-qt`（EXIT 0）、`.build-tools\build.bat`（wx 回归 EXIT 0）。本机 DSH 沙箱里改用 `bash .build-tools/build_ninja.sh [target]`（见 §4），Stage 7 / 8A / 10A 实测 `aegisub-qt` 与全量（wx + qt）均 EXIT 0。
- 运行验证用 UI Automation + `PrintWindow` 截取窗口（不抓桌面），已确认：
  - About：版本/版权/简体中文译员名单；
  - Preferences：开关写回 `agi::Options` 并落盘 `config.json`；
  - Properties：改 Title/PlayRes 后 `dumpAss()` 输出的 `[Script Info]` 反映修改；
  - Grid/EditBox：点击行 → 底部显示该行时间与文本；编辑文本 → 网格对应行实时更新；
  - Stage 6：`aegisub-qt test.ass` 打开含中文/多行/多样式的文件 → 编辑文本与开始时间 → 标题出现 ` *` → Ctrl+S 保存 → 标题 ` *` 消失 → 重新打开文件，网格与 EditBox 内容为修改后的值，`[Script Info]`（Title/PlayResX/PlayResY）与 `[V4+ Styles]`（Default/Title）完整保留（截图 `.build-tools/qt_*_check.png`、`.build-tools/stage6_result.png`，不入库）。
  - Stage 7（`aegisub-qt test.ass`，脚本 + 16 张截图 + 机器可读状态在 `.build-tools/stage7/`，不入库）：
    - 打开 → 标题无 `*`、EditBox 与网格第 1 行一致；
    - TextArea 内逐字符输入 → 标题出现 `*`、网格与 EditBox 同步；
    - **焦点在 TextArea 时按 Ctrl+Z** → EditBox 与网格**同时**回退、标题 `*` 消失；Ctrl+Y → 修改恢复、`*` 重现；
    - 合并提交：6 个字符（间隔约 155ms）输入后**一次** Ctrl+Z 全部回退（不是只删末字符）；
    - 未保存确认框：`Ctrl+N` / 窗口关闭都弹 Save·Discard·Cancel；Cancel 内容不丢，Discard 新建/退出成功；
    - 保存点：Ctrl+S 去 `*`，随后 Ctrl+Z 回原值并重新变脏；Ctrl+Y 回到保存点自动变干净；
    - Properties：改 Title → 主窗口变脏，Ctrl+Z → Title 字段与主标题同时回退（`PropertiesViewModel` 订阅 `restored`）；
    - Edit 菜单：栈空时 `Undo` 置灰，`Redo <desc>` 显示历史名（动态文案）；
    - 已知限制：菜单里不显示 `Ctrl+Z`/`Ctrl+Y` 文本（见 §6）。
  - Stage 8A（行操作，脚本/截图在 `.build-tools/stage8/`，不入库；用副本 `test_rows.ass`，原文件不动）：
    - 右键任意行 → 上下文菜单 4 项（`Insert Before`/`Insert After`/`Duplicate`/`Delete`）；`Insert After` → 行数 +1、选中新行、EditBox 空、标题 `*`、Style 继承、Start = 当前行 End；
    - `Ctrl+Z` → 行数与内容复原、`*` 消失；`Ctrl+Y` → 新行回来；
    - `Subtitle → Insert Before` → 新行插到当前行上方、Style 继承；`Ctrl+D` → 副本紧跟原行，Text/Start/End/Style/Actor 逐字段一致；
    - `Delete` → 行数 -1、选中落到邻行且 EditBox/时间框同步；`Ctrl+Z` → 被删行内容完整恢复；
    - 连删到空表：最后一行删除后自动补空默认行（`0:00:00.00`–`0:00:03.00`），撤销可恢复；
    - 焦点隔离：焦点在 EditBox 文本框时 `Delete`/`Insert` 只作用于文本（不删行/不插行）；点网格行后焦点转到网格，`Delete`/`Insert`/`Ctrl+D` 直接作用于行；
    - 混合操作（插行 + 复制 + 删行）后 `Ctrl+S` → 关闭重开，逐行 Text/Start/End/Style/Actor 与保存前一致；
    - Stage 7 回归不受影响（文本编辑、Ctrl+Z、未保存确认框）；`app_stderr.log` 无 QML 警告/报错。
  - Stage 8B（EditBox 字段与键盘流，脚本/截图在 `.build-tools/stage8b/`，不入库；用副本 `test_meta.ass`）：
    - `Comment` 勾选 → 网格该行灰显（文本列亮度 p95 161→104）且标题带 `*`，Ctrl+Z 精确恢复颜色与标题；
    - `Style` 下拉（`Default`/`Title`）切换 → 网格 Style 列实时更新；`Layer`/`Actor`/`Effect` 修改 → 网格对应列更新，逐步 Ctrl+Z 可回退；
    - `Duration` 与 `Start`/`End` 双向联动（改 Duration → End 与网格同步；改 Start → Duration 实时），撤销后三个时间框**立即**回填（即使光标还在框里）；
    - `Enter` = 提交并跳下一行、末行自动新建（5→6 行）且焦点留在正文可继续输入；`Shift+Enter` = 插入字面 `\N`（保存后磁盘 ASS 确认）；
    - 焦点隔离覆盖 `SpinBox`/`ComboBox`/`CheckBox`：Layer 框内按 `Insert`/`Delete` 不再增删行，点网格行后快捷键照常可用；
    - 布局：1000x700 客户区下元数据行 / 时间行 / 正文区全部完整可见（EditBox 约 176px 实际高度，无裁剪、无浮动占位符溢出）；
    - 回归：行操作、文本撤销、未保存确认框、元数据保存重开均无损。
  - Stage 9A（多选批量 + 查找替换，脚本/截图在 `.build-tools/stage9a/`，不入库；用副本 `test_multi.ass`）：
    - `Shift+Click` 选 1–3 行 → 活动行深蓝、其余选中行浅蓝，`Ctrl+Click` 切换不把选择清空，`Ctrl+A` 全选 5 行且 EditBox 内 `Ctrl+A` 只选文本不影响行选择；
    - 批量 `Comment`：3 行同时变灰（文本列亮度 151/154/186 → 97/97/115），**一次** `Ctrl+Z` 三行同时恢复；
    - 批量 `Delete`：5→3 行，一次撤销回到 5 行且逐行内容与 ASS 一致；批量 `Ctrl+D`：5→7，一次撤销复原；
    - 批量元数据（Actor/Effect/Layer）：3 行同时应用并**一次撤销全部恢复**（修复前逐字符一步），且选中集合在批量编辑后保留；
    - `Ctrl+F` 打开非模态 `Find & Replace`：`Find Next`/`Find Prev` 选中并滚动定位（状态 `Line N`）；
    - `Replace All`（普通/正则/`In selection`）：状态 `Replaced N occurrence(s) in M line(s)`，一次 `Ctrl+Z` 全部撤销；正则非法只显示 `Invalid regular expression` 不崩溃；`Replace` 替换当前命中并跳到下一处；
    - `Esc` 关闭搜索窗，`Edit→Find/Replace` 复用同一实例并聚焦对应输入框，关闭主窗口时搜索窗一起关闭、进程退出。
  - Stage 9B（M1 终章：样式管理器 + 桌面工作区，脚本/截图在 `.build-tools/stage9b/`，不入库）：
    - Styles Manager 独立窗（800×560）：列表 `Default`/`Title`、表单与 ASS 一致（`Arial`/`48`/`#ffffff`/`A=255`）、`Preview Text` 正常渲染；
    - `New`/`Copy`/`Delete`：新样式实时进入 EditBox 的 `Style` 下拉、`Copy` 不重名、删除同步消失；删到只剩 1 条再删显示 `Cannot delete the last style` 且列表保留 1 条；
    - 改 `Size`/`Bold`/`Primary`/对齐 → 预览实时变化、标题 `*`；保存后磁盘 `Style: Title` 行为 `60`/`-1`/`&H0000FF00`/`7`，重开文件后值仍在；
    - 重命名 `Title`→`TitleNew` 联动网格 `Style` 列，级联到 `{\r...}` 标签，**一次** `Ctrl+Z` 样式表与字幕行同时回退；
    - 样式字段编辑撤销后表单/预览立即刷新（即使样式窗仍打开）；`Esc` 关闭、关闭主窗口连带关闭；
    - 紧凑菜单栏高 **28px**、无 `&` 字符，File/Edit/Subtitle 菜单右侧显示 `Ctrl+N/O/S/Shift+S/Q`、`Ctrl+Z/Y/F/H`、`Ctrl+D`/`Del`/`Insert` 提示；
    - `SplitView` 可拖拽（实测网格 457→409、EditBox 175→223，且不低于 160/150）；状态栏 `5 lines` → `5 lines | 3 selected` → `6 lines`，右侧 `utf-8 | Aegisub <版本>`；
    - 回归（文本编辑/撤销、行操作、查找替换、未保存确认框）正常，stderr 无 QML 警告/报错。
    - **「偶发静默退出」的排查结论**：不是应用崩溃，而是**两套自动化脚本按进程名互杀**（旧 `lib.ps1` 的 `Start-App()` 用 `Get-Process -Name aegisub-qt | Stop-Process -Force` 做全局清理，且两个测试同时在跑）。改为按 PID 清理后串行复跑 30 轮：`ExitCode` 全为 0、无 PREMATURE_EXIT、事件日志无 `Application Error`/WER、无按键被误触到窗口关闭按钮。
  - Stage 10A（M2a 视频预览，脚本/截图在 `.build-tools/stage10a/`，不入库；素材 = `test_stage6_input.ass` + 自制 640×360 / 24fps 未压缩 AVI）：
    - 构建：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量 `bash .build-tools/build_ninja.sh` 均 **EXIT 0**（`aegisub-qt.exe` 与 `aegisub.exe` 都链接成功）。
    - 无视频启动：布局与 M1 完全一致（`s1_m1_layout.png`）；`Video → Use Dummy Video` 后视频区从隐藏展开为上方约 300px（`s2_dummy_open.png`），按脚本 `PlayResX/Y` 打开 Dummy 1280×720/23.976fps 棋盘格，libass 实时渲染第 1 行（`Title` 样式黄字），`Frame 37 / 36000`、`0:00:01.50`；
    - 点第 2 行（`Default` 中文行，`0:00:02.50`）→ 自动 seek 到 `Frame 61 / 36000`、`0:00:02.50`，画面渲染「第二行：QML 网格与编辑框」（`s3_row2.png`）；
    - 正文改成 `live_edit`（自动化用 UI Automation `ValuePattern.SetValue`，绕开本机 IME 把 ASCII 吞成拼音组合的问题，见坑 11）→ 网格第 2 行 / EditBox / **视频上的字幕**同时变化（`s4_edit.png`）；`Edit → Undo` 后三者一起回退到中文原文、标题 `*` 消失（`s6_undo.png`）；
    - 单帧 `▶`×2 → `Frame 61→63`、时间 `0:00:02.59`（`s7_step.png`）；`Play` 约 1.3s → `Frame 94 / 0:00:03.88`、按钮变 `Pause`（`s8_playing.png`）；点时间轴中段 → `Frame 16590 / 36000`、`0:11:31.86`（`s10_slider.png`）；
    - `Video → Close Video` → 视频区塌缩、界面恢复 M1 布局（`s11_closed.png`）；再开 Dummy 后关窗 → 进程干净退出（bash `wait` 得 `APP_EXIT=0`，stderr 无 QML 警告）；
    - 真实 ffms2 路径：`aegisub-qt test_stage6_input.ass --video test_video.avi` → 打开自制 640×360/24fps AVI（首次索引写入 `?local/ffms2cache/*.ffindex`），首帧即有画面 + `Title` 字幕叠加（`r1_open.png`），切第 2 行后画面进度与字幕同步（`r2_row2.png`）；
    - 错误路径：`--video bogus_video.mp4`（把 ASS 改名成 mp4）→ stderr 输出 `Failed to open video ... "no video tracks found"`，窗口正常、视频区保持隐藏（`e1_bad_video.png`），不崩溃；
    - 回归：行操作、查找替换、样式管理器、未保存确认框等 M1 功能不受影响（视频面板 `visible: videoVM.hasVideo`，无视频时 SplitView 完全折叠）。

  - Stage 10B（M2b 音频波形与播放，脚本/截图在 `.build-tools/stage10b/`，不入库；素材 = `test_stage6_input.ass` + 自制 3 秒 44.1k mono S16 `test_audio.wav`）：
    - 构建：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 与全量 `bash .build-tools/build_ninja.sh` 均 **EXIT 0**（含新增 `audio_provider_ffmpegsource.cpp` + `audio_player_xaudio2.cpp`；无 Qt Multimedia 依赖）。
    - 四区布局：`Use Dummy Video` + `Use Dummy Audio` → 左上视频（libass 字幕）+ 右上 10 秒 440Hz 正弦波形（标尺 0:00–0:09、红 Start / 蓝 End、选区青蓝高亮、控制条 `0:00:01.50 → 0:00:02.50` + `XAudio2` 状态）+ 中间网格 + 底部 EditBox，无裁切（`f1_four_zone.png`）；
    - 切到第 2 行 → 波形自动居中显示 `[2.50, 5.00]`（`f2_row2.png`）；
    - **左键点波形空白**设置新 Start（2.79s）→ 网格 `Start=0:00:02.79`、EditBox Start/Duration 同步、标题 `*`、红线下移，且视频画面（Frame 61 = 2.50s）上的字幕**立即消失**（行已不覆盖该帧，`f3_setstart.png`）；`Edit → Undo` → 波形红蓝线、网格、EditBox、视频字幕全部回退、`*` 消失（`f4_undo_start.png`）；
    - **右键点波形空白**设置 End（3.18s）→ 网格 `End=0:00:03.18`、Duration 0.68、蓝线移动（`f5_setend.png`），Undo 回退；
    - **拖拽红色 Start 线**（按住线拖到 ~3.03s）→ 松手后单条提交：网格 Start 3.03、Duration 1.97、标题 `*`、视频字幕消失（`f6_dragstart.png`），一次 `Ctrl+Z`（Edit→Undo）完整回退（`f7_undo_drag.png`）；
    - **Play Line**（XAudio2 真实设备存在，状态显示 `XAudio2`）：白色播放头在选区内推进、Stop 可用（`f8_playing.png`），约 2.5s 后自动停止、播放头消失（`f9_stopped.png`）；
    - **真实音频**：`aegisub-qt test_stage6_input.ass --audio test_audio.wav` → ffms2 解码 WAV（首次索引进 `?local/ffms2cache`）→ 波形正确在 3 秒处结束（之后平直，`w1_wav_open.png`），`Play Line` 播放头推进（`w4_wav_playing.png`）；
    - **关闭**：`Audio → Close Audio` → 音频区折叠、视频区铺满（`f10_audio_closed.png`）；再 `Close Video` → 恢复 M1 布局（`f11_all_closed.png`）；开 Dummy 视频+音频、播一下再关两者、关窗 → bash `wait` 得 `APP_EXIT=0`，stderr 无 QML 警告；
    - 回归：视频预览、行操作、文本编辑/撤销、查找替换、样式管理器等 M1/M2a 功能不受影响。

  - Stage 11A（M3a 音画同步 + Shift Times + `.srt`，脚本/截图/日志在 `.build-tools/stage11a/`，不入库；素材 = `test_av.avi`（320×180 10fps 60 帧 + 44.1k PCM16 mono 440Hz 6s，FFmpeg 标准 AVI 双流）、`test_stage11a.srt`（6 条中文 cue，含多行与 `<i>/<b>` 标签）、`test_shift.ass`（`test_stage6_input.ass` 逐字节副本））：
    - 构建：`bash .build-tools/build_ninja.sh` 全量双轨 **EXIT 0**、日志无 FAILED（`build/src/qt_ui/aegisub-qt.exe` 与 `build/aegisub.exe` 均为最新）；Qt 单目标 `bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` 同样 EXIT 0。
    - 自动化方式：PowerShell + Win32（`PrintWindow` 截图、`keybd_event` 组合键、原生 Save As 对话框用控件 id 1001/1 操作）+ UI Automation 读控件与网格单元格（不 OCR）；磁盘结果用 `verify_stage11a.py` 解析 `.ass`/`.srt` 做逐字段断言。脚本 `e2e_a_av.ps1` / `e2e_a2_noaudio.ps1` / `e2e_b_shift.ps1` / `e2e_c_srt.ps1` + `lib2.ps1`，结果文件 `e2e_a_results.txt` / `e2e_a2_results.txt` / `e2e_b_results.txt` / `e2e_c_results.txt`。
    - **A/V 同步（29/29 PASS）**：`aegisub-qt test_shift.ass --video test_av.avi`（**不带** `--audio`）→ 音频面板与波形自动出现、`Play Line`/`Stop` 就绪（`a1_loaded.png`）；点播放 → 按钮变 `Pause`、`Stop` 可用（音频传输在跑），1.6s 后视频 `Frame 16→32 / 0:00:03.10`（`a2_playing.png`），再等 1s 视频时间 `+1000ms`（墙钟 +1000ms，`a3_playing_1s_later.png`）；`Pause` → 帧冻结在 `Frame 44 / 0:00:04.30`、`Stop` 变灰（`a4_paused.png`）；播放中点视频时间轴 → 双方停止、跳到 `Frame 56 / 0:00:05.50`（`a5_after_seek.png`）；播放中点 `Play Line` → 视频立刻暂停、音频播完活动行自动停（`a6_play_line.png`）；播放中 `Audio → Close Audio` → 视频停在 `Frame 28 / 0:00:02.70`、音频面板折叠（`a7_audio_closed.png`）；`Audio → Open Audio from Video` 后面板恢复并重新同步；播放中 `Video → Close Video` → 音频停止、视频面板折叠而音频面板保留（`a8_video_closed.png`）。**无音轨视频（6/6 PASS，`e2e_a2_noaudio.ps1`）**：`--video .build-tools/stage10a/test_video.avi`（34MB 纯视频 AVI）→ 视频正常打开（`Frame 37 / 50`）、音频面板不出现、错误提示条为空（自动加载静默跳过），播放按墙钟推进（`a9_no_audio_video.png`）。
    - **Shift Times（28/28 PASS）**：打开 `e2e_shift.ass`（`test_shift.ass` 副本）→ 点第 2 行 + `Ctrl+Click` 第 3 行（状态栏 `5 lines | 2 selected`，`b2_selected.png`）→ `Ctrl+I` 弹出 Shift Times（`b3_dialog.png`），设 `0:00:05.00`、`Selected rows`、`Start and End`、Forward → `Apply` 显示 `Shifted 2 line(s)`（`b4_dialog_applied.png`）→ 网格仅第 2/3 行变为 `0:00:07.50–0:00:10.00` / `0:00:10.00–0:00:13.00`、其余行不动、标题出现 ` *`（`b5_applied.png`）→ **一次** `Ctrl+Z` 全部回退且 `*` 消失（`b6_undo.png`）；再次 Apply 后 `Ctrl+S`，磁盘 `.ass` 经 Python 校验第 2/3 行 `+5000ms`、其余逐字段一致；`Ctrl+Z` 后标题重新变脏、再 `Ctrl+S` 磁盘回到基线逐字段一致（`b7_restored_saved.png`）。
    - **`.srt`（29/29 PASS）**：`aegisub-qt test_stage11a.srt` → 网格 6 行中文 cue、时间码 `0:00:01.50–0:00:02.60`、多行文本以 `\N` 显示、`<i>/<b>` 转成 `{\i1}/{\b1}`、Style 全为 `Default`、状态栏编码 `utf-8`（`c1_srt_open.png`）；选中第 2 行把正文改成 `SRT 编辑行：中文与换行\N第二行内容` → 网格实时更新、标题 `*`（`c2_edited.png`）；`File → Save As...`（原生对话框）存成新 `.srt` → Python 校验 6 条 cue 时间不变、cue2 为两行新文本、其余 cue 文本与基线（含 `<i>/<b>` 标签）一致（19/19，`c3_saved_srt.png`）；再 Save As 成 `.ass` → 6 个 event、时间一致、样式全 `Default`、`{\i1}/{\b1}` 保留、`[Script Info]` 与 `Default` 样式存在（23/23，`c4_saved_ass.png`）；重新打开新 `.srt` 与新 `.ass` 均 6 行、cue2 多行编辑内容、标签与时间码无损（`c5_reopened_srt.png` / `c6_reopened_ass.png`）。
    - 回归：`Ctrl+S` 保存（`FileShortcutFilter` 改造后）、`Ctrl+Z` 撤销、网格多选与 EditBox 联动、视频/音频面板开合均正常；自动化 stderr 无 QML 警告，进程按 PID 干净退出。
    - 说明：本轮自动化期间本机 XAudio2 设备不可用（状态栏 `Silent playback (XAudio2 playback failed)`，连 Stage 10B 的 WAV 也一样降级），所以实际出声是墙钟静音降级；但 `playFrom()` 走的是同一条音频时钟路径，视频帧与音频播放头按音频时间推进/停止的断言全部成立（见坑 46）。

  - Stage 11B（M3b 纯 Qt 多轨选轨 + 关键帧显示/吸附，脚本/截图/日志在 `.build-tools/stage11b/`，不入库；素材：`test_multiaudio.avi`（1 视频 + 2 条 PCM16 44.1k 音轨：440Hz/幅度0.2 与 880Hz/幅度0.7，各 6s）、`test_keyframe.mkv`（320×180 24fps 120 帧 5s、mpeg4、I 帧恰在 0/1/2/3/4s）、`test_twovideo.mkv`（2 条视频轨：Track1 320×180 24fps 72 帧、Track2 641×361 12fps **36 帧**）；字幕/参考音频复用 Stage 11A）：
    - 构建：`bash .build-tools/build_ninja.sh src/qt_ui/aegisub-qt.exe` **EXIT 0**；`bash .build-tools/build_ninja.sh` 全量双轨 **EXIT 0、日志 0 个 FAILED**（`build/src/qt_ui/aegisub-qt.exe` 与 `build/aegisub.exe`）。测试素材用 `.build-tools/stage11b/assets/py/imageio_ffmpeg` 里的 ffmpeg 生成（仅测试用，不入库、不进构建）。
    - 自动化方式：沿用 Stage 11A 的 PowerShell + Win32 + UIAutomation；新增 `.build-tools/stage11b/e2e/common.ps1`（顶层窗口枚举与 wx/#32770 检测、命名 UIA 控件、菜单/选轨窗口驱动、System.Drawing 关键帧紫线像素分析、真实 ExitCode 关窗——PS 5.1 的 `Start-Process -PassThru -RedirectStandard*` 拿不到 ExitCode，改用 .NET `Process` + `ReadToEndAsync`，见坑 54）。原生打开对话框自动化：`#32770` 里文件名 Edit **id=1148** 用 `WM_SETTEXT` 写路径、确认 Button **id=1** 点击。
    - **纯 Qt 多轨选轨 - 音频（34/34 PASS，`e2e_d_tracks.ps1`）**：`aegisub-qt test_shift.ass --audio test_multiaudio.avi` 启动不弹选轨（自动第一条），音频面板出现、trackLabel = `Track 1 — pcm_s16le`（`d1_autofirst.png`）；`Audio → Select Audio Track...` → 弹出标题 `Select Audio Track` 的 Qt 窗口，含 RadioButton `Track 1 — pcm_s16le`/`Track 2 — pcm_s16le` 与 `trackPickerOpenButton`/`trackPickerCancelButton`（`d2_picker.png`）；点 Cancel → 窗口关闭、trackLabel 仍 Track 1、面板与错误条状态不变（`d3_cancelled.png`）；重开 → 选 Track 2 → Open → 窗口关闭、trackLabel 变 `Track 2 — pcm_s16le`、波形仍正常（`d4_track2.png`）；单音轨文件（`stage11a/test_av.avi`）走 `Select Audio Track...` 不弹窗、静默重开（`d5_single.png`）；全程无 `#32770`/wx 顶层窗口，两个实例真实 ExitCode=0、stderr 仅 `[document] loaded ...`。
    - **关键帧显示与吸附（45/45 PASS，`e2e_e_keyframes.ps1`）**：`aegisub-qt test_shift.ass --video test_keyframe.mkv --audio <6s wav>` → 初始 `Frame 37 / 120   0:00:01.50`、无 `KF`；点 `▶`×12 → `Frame 49 / 120   0:00:02.00`、UIA Text `KF` 出现，再 `▶`×1 → `Frame 50 / 120   0:00:02.04`、`KF` 消失（`e1_kf_badge.png`）；截图像素扫描检出 **5 条紫色关键帧竖线** x=482/579/679/779/879（间距 97/100/100/100 px），红线 x=632；在第 3 条（2.0s）线右侧 4px 点击 → 网格第 1 行 Start **`0:00:01.98`**（`agi::vfr::START` 语义下的关键帧毫秒是 1979，不是 2000，见坑 51）、End 仍 `0:00:02.50`、标题 `test_shift.ass * - Aegisub Qt6`、EditBox Start ValuePattern=`0:00:01.98`（`e2_snap_click.png`）；一次 `Ctrl+Z` → Start 回 `0:00:01.50`、标题干净（`e2_after_undo.png`）；拖拽红线从 1.5s 到同一位置 → 松手 Start `0:00:01.98`、一次 Undo 回退（`e3_snap_drag.png`）；取消勾选 `Snap KF` 后同一位置点击 → Start `0:00:02.01`（≠1.98 且 >2.00，`e4_snap_off.png`）；无原生弹窗、ExitCode=0、stderr 干净。
    - **纯 Qt 多轨选轨 - 视频（34/34 PASS，`e2e_f_videotrack.ps1`）**：`Video → Open Video...`（原生 `#32770`，Edit id=1148 + Button id=1）打开 `test_twovideo.mkv` → 弹出标题 `Select Video Track` 的 Qt 窗口，列出 `Track 1 — mpeg4`/`Track 2 — mpeg4` 两个 RadioButton 与 Open/Cancel（`f2_video_picker.png`）；Cancel → 窗口关闭、仍无视频、无错误条、无原生窗口残留（`f4_cancelled.png`）；重开 → 选 Track 2 → Open → 视频打开且帧标签 `Frame 19 / 36   0:00:01.50`（Track 1 是 72 帧，`/36` 证明选中的是第 2 条视频轨，`f3_video_track2.png`）；ExitCode=0、stderr 干净。
    - **回归（4/4 suites PASS，`regression.ps1`）**：Stage 11A 的 `e2e_a_av` 29/29、`e2e_a2_noaudio` 6/6、`e2e_b_shift` 28/28、`e2e_c_srt` 29/29 全部通过（仅测试脚本随 `Audio` 菜单新增 `Select Audio Track...` 把 `Close Audio` 的键盘序号 4→5 调整，产品行为无回归）；Stage 11A 的截图/结果由 regression 重新生成在当前构建上。
    - 说明：XAudio2 设备是否可用在多次自动化之间会变化（Stage 11B 的关键帧/选轨截图里常见 `XAudio2`，而同一轮 Stage 11A 回归里又出现 `Silent playback (...)` 降级），两种情况下传输状态/播放头断言均通过；关键帧吸附与波形渲染不依赖音频设备。

  - Stage 43（选择性粘贴多选修复 + `snap_to_keyframes.lua` + 触控板滚动与快捷键录制体验修复）：
    - **任务 1（Paste Over 多选修复）**：原版 `edit/line/paste/over` 与旧 Qt 实现在多选场景下将目标行数截断为剪贴板行数（当复制 1 行并选中包含源行的多行时仅覆盖第 1 行，或复制 1/2 行并选中 1/2/3/4 行时仅覆盖源行本身导致看似粘贴失败）。已在 `src/qt_ui/viewmodels/paste_over_vm.cpp` 中保留单行向下覆盖语义，多选（`selected.size() > 1`）时覆盖全部选中行并循环配对剪贴板行（`parsed[i % parsed.size()]`），单次 `COMMIT_DIAG_FULL` 提交支持单步 `Ctrl+Z` 撤销；同步更新 `stage17a_integration_test.cpp` 多选断言。
    - **任务 2（关键帧吸附 Lua 插件 & Qt Lua 宿主对齐）**：
      - 审计 `src/qt_ui/automation/automation_vm.cpp` 与 `src/qt_ui/viewmodels/video_vm.cpp` 对照 `src/auto4_lua.cpp`：`host()` 与 `workerHost()` 的 `frame_from_ms`/`ms_from_frame` 改用 `effectiveFramerateSnapshot()`，无视频仅加载外挂时间码 + 关键帧时亦可正常换算；`video_size()` 补齐实际 `aspectRatioMode`；`sourceKeyframes()` 统一返回已排序去重的 `keyframe_frames_`；开发构建树 `?data/automation/autoload/` 回退同时扫描 `src/qt_ui/automation/autoload/`，且 `src/qt_ui/packaging/package_windows.py` 打包时同步复制该目录至便携版 `automation/autoload/`。
      - 新增 `src/qt_ui/automation/autoload/snap_to_keyframes.lua`：固定仅对当前选中的字幕行（`sel`）生效（已取消“全部行”作用范围选项），支持跳过注释行、独立开关起始/结束时间吸附、关键帧前/后容差独立可调（默认 `250 ms` / `250 ms`，`0~5000 ms`）、`start < end` 边界保护、无选中/无可处理字幕行及无关键帧/时间码友好弹窗提示（保持文档不变并退出）与 `aegisub.set_undo_point()` 单步撤销。
    - **任务 3（音频窗口触控板双指横向滑动与速度平滑）**：修改 `src/qt_ui/audio_waveform_item.{h,cpp}` 的 `wheelEvent`，完整读取 `pixelDelta.x/y` 与 `angleDelta.x/y`；触控板高精度 `pixelDelta` 按当前视口 `visibleMs() / width()` 1:1 像素平滑换算毫秒并累积小数余量，鼠标 `angleDelta` 按 `delta / 120.0` 比例缩放步进；`Ctrl` 水平缩放（`1.25^steps`）与 `Shift` 垂直缩放（小数累积）同步平滑化。
    - **任务 4（SubtitleGrid 触控板纵向滚动跟手度优化）**：在 `src/qt_ui/SubtitleGrid.qml` 中以 `ListView` 同级 `WheelHandler` 覆盖层拦截垂直滚轮/触控板事件，优先 `pixelDelta.y` 1:1 像素跟随，回退 `angleDelta.y` 为每 120 格约 3 行行高（`rowHeight * 3`），并设为 `Flickable.StopAtBounds`，不破坏左键拖选与 `ScrollBar` 同步。
    - **任务 5（Preferences 快捷键录制防跳动与禁止列表回顶）**：在 `src/qt_ui/viewmodels/hotkey_vm.{h,cpp}` 中新增 `HotkeyRowModel`（`QAbstractListModel`），`rebind`/`restoreDefaults` 等仅更新变化行的 `modelData` 并发射 `dataChanged` 而不重置模型；`src/qt_ui/PreferencesWindow.qml` 将录制提示栏固定高度为 `34px`、锁定快捷键按钮尺寸 `168×32` 并改绑 `hotkeyVM.rowModel`，消除进入录制态时的布局跳动与改绑后的列表回顶。
    - **Stage 43B（音频轴缩放 Precision Touchpad 平滑支持与去卡顿优化）**：
      - `src/qt_ui/viewmodels/audio_vm.{h,cpp}`：引入连续浮点视口起点 `view_start_ms_f_` 与光标锚定缩放 `zoomByAt(factor, anchor_x_px)` / `setZoomAtAnchor(new_zoom, anchor_x_px, anchor_ms)`，消除高频微缩放时的整数截断漂移；`setVerticalZoom()` / `setVolumePercent()` 的 `FlushOptions()` 改为 `40ms` 单次防抖（析构兜底刷新），消除 `Shift+Wheel` 或拖动滑块时每次刻度同步写盘造成的卡顿。
      - `src/qt_ui/audio_waveform_item.{h,cpp}`：覆写 `event()` 接入 `QEvent::NativeGesture`（`BeginNativeGesture` / `ZoomNativeGesture` / `EndNativeGesture`，以 `std::exp(value)` 连续缩放并锚定指针时间点）；针对 Windows 10/11 触控板双指捏合被系统转为离散 `Ctrl + WM_MOUSEWHEEL`（`angleDelta.y = ±120`、`pixelDelta = (0,0)`）的情况，新增 `16ms` 高频指数缓动插值（对数空间 `tau = 55ms`，单格柔和因子 `1.16×`，固定光标锚点，缓动期间直接投影拉伸频谱/波形缓存零 FFT 阻塞，收敛后自动补绘 1:1 高清细节，平移/点击/外部视口变化立即打断缓动）；真正连续的 `Qt::ZoomNativeGesture` 与触控板 `pixelDelta` 保持无拖尾即时响应。
    - **Stage 43C（Shift Times / EditBox 共享掩码 `TimeEdit` 对齐原版 + `FontFamilyComboBox` 前缀匹配展开定位）**：
      - **原版契约核对**（`src/timeedit_ctrl.cpp`、`src/dialog_shift_times.cpp`、`libaegisub/ass/time.cpp`）：原版 `TimeEdit` 使用 `agi::Time::GetAssFormatted()`（`h:mm:ss.cc`，保留 `:` 与 `.`），受 `Subtitle/Time Edit/Insert Mode` 控制（默认 `true` 为覆写模式）；覆写模式下数字 `0–9` 自动跳过 `:` / `.` 覆写下一位数字、`Backspace` 仅左移光标不删字符、`Delete` 与非法可打印字符忽略、`Ctrl+C`/`Ctrl+X` 复制完整时间不破坏分隔符、`Ctrl+V`/`Shift+Insert` 规范格式化后整体替换。
      - **共享 `TimeEditField` 与 ViewModel 接入**：新增并注册至 `src/qt_ui/resources.qrc` 的共享组件 [TimeEditField.qml](../src/qt_ui/TimeEditField.qml)，统一供 [ShiftTimesDialog.qml](../src/qt_ui/ShiftTimesDialog.qml) 与 [EditBox.qml](../src/qt_ui/EditBox.qml)（Start / End / Duration）复用；[shift_times_vm.{h,cpp}](../src/qt_ui/viewmodels/shift_times_vm.cpp) 与 [edit_box_vm.{h,cpp}](../src/qt_ui/viewmodels/edit_box_vm.cpp) 补齐 `Subtitle/Time Edit/Insert Mode` 订阅（`timeEditOverwrite`）、`shiftTimeMs`、`normalizeTimeText()`、`parsePasteTime()` 及剪贴板桥接；`ShiftTimesDialog` 展开自动聚焦并全选时间框，同步支持外部/历史回填与「帧数」模式切换且不丢失时间值。
      - **`FontFamilyComboBox` 前缀/子串匹配与下拉定位**：更新 [FontFamilyComboBox.qml](../src/qt_ui/FontFamilyComboBox.qml)（供 `StylesWindow.qml`、`EditBox.qml`、`PreferencesWindow.qml` 共享）：按不区分大小写前缀优先、其次子串匹配定位首个匹配字体，点击下拉箭头或按 `Alt+Down` / `Down` 展开时立即通过 `overrideHighlightIndex` 与 `positionViewAtIndex(..., ListView.Beginning)` 高亮并滚动至目标项且不覆盖用户输入的 `editText`（零 `ComboBox.text` 绑定环告警）；弹窗已展开时继续输入同步跟随滚动，键盘 `Up` / `Down` / `Return` 从当前匹配位置自然衔接选择。
      - **验证**：扩展 [stage43_integration_test.cpp](../src/qt_ui/stage43_integration_test.cpp)（Task 6 / Task 7）覆盖 `ShiftTimesDialog` 连续纯数字覆写（`0031416` → `0:03:14.16` / `194160 ms`）、`Backspace`/`Delete`/非法字符、`Ctrl+V` 与 `Shift+Insert` 粘贴规范化及无效文本拒绝、平移应用与单步撤销、外部回填与帧数切换、`Insert Mode` 偏好切换，以及 `FontFamilyComboBox` 靠后字体前缀点击展开（`contentY > 0` 且匹配项可见并高亮）、展开态实时跟随+`Down` 衔接、`Alt+Down`/`Down` 展开、子串回退与键盘粘贴；双轨构建（`aegisub.exe`、`aegisub-qt.exe` 与 4 个 Qt 测试目标）EXIT 0，`QT_QPA_FONTDIR=C:/Windows/Fonts` 下 `meson test -C build --no-rebuild -j1 "qt-*"` 全量 **40/40 PASS**，零 wx 审计 **175/175** Qt TU、`5/5` Qt PE 零 wx 依赖（`ZERO-WX AUDIT: PASS`），全部改动文件纯 LF。
    - **验证**：`src/qt_ui/stage43_integration_test.cpp`（`qt-stage43-paste-over-and-snap-keyframes`）全量覆盖上述任务、`QNativeGestureEvent` 捏合锚定缩放、高频微增量 `Ctrl+Wheel`、离散 `Ctrl+Wheel` 多帧缓动收敛/锚点稳定/高清补绘与平移打断；双轨构建 `ninja -C build` 通过，`meson test -C build --no-rebuild -j1 "qt-*"` 全量 **40/40 PASS**。
