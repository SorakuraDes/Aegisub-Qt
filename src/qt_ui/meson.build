if host_machine.system() != 'windows'
    message('Skipping Qt6 frontend on non-Windows host (@0@).'.format(host_machine.system()))
    subdir_done()
endif

qt6_dep = dependency('qt6', modules: ['Core', 'Gui', 'Qml', 'Quick', 'Svg', 'Network'], required: false)
if not qt6_dep.found()
    message('Qt6 (Core, Gui, Qml, Quick, Svg, Network) not found; skipping Qt6 frontend.')
    subdir_done()
endif

qt6 = import('qt6')

# Match the dependency objects from the root build. CMake's internal
# dependencies do not have a useful name() (several other deps are internal).
qt_wx_deps = []
if wx_dep.found()
    qt_wx_deps += wx_dep
else
    qt_wx_deps += [wx.dependency('wxmono'), wx.dependency('wxregex'), wx.dependency('wxscintilla')]
    if get_option('wx_version').version_compare('>=3.3.0')
        qt_wx_deps += wx.dependency('wxlexilla')
    endif
    if host_machine.system() in ['windows', 'darwin']
        qt_wx_deps += wx.dependency('wxpng')
    endif
    if host_machine.system() == 'windows'
        qt_wx_deps += [wx.dependency('wxzlib'), wx.dependency('wxexpat')]
    endif
endif

deps_no_wx = []
foreach dep : deps
    if not qt_wx_deps.contains(dep)
        deps_no_wx += dep
    endif
endforeach

qt6_resources = qt6.compile_resources(name: 'aegi_qrc', sources: 'resources.qrc')

qt6_moc = qt6.preprocess(
    moc_headers: files(
        'viewmodels/app_info_vm.h',
        'viewmodels/about_vm.h',
        'viewmodels/translation_service.h',
        'viewmodels/preferences_vm.h',
        'viewmodels/assistant_vms.h',
        'viewmodels/spell_checker_vm.h',
        'spell_service.h',
        'viewmodels/timing_processor_vm.h',
        'viewmodels/align_video_vm.h',
        'align_image_picker_item.h',
        'viewmodels/hotkey_vm.h',
        'viewmodels/mru_vm.h',
        'automation/automation_vm.h',
        'viewmodels/log_vm.h',
        'viewmodels/theme_vm.h',
        'viewmodels/properties_vm.h',
        'viewmodels/color_picker_vm.h',
        'viewmodels/subtitle_grid_model.h',
        'viewmodels/edit_box_vm.h',
        'viewmodels/document_vm.h',
        'viewmodels/undo_manager.h',
        'viewmodels/search_vm.h',
        'viewmodels/select_lines_vm.h',
        'viewmodels/paste_over_vm.h',
        'viewmodels/attachments_vm.h',
        'viewmodels/fonts_collector_vm.h',
        'viewmodels/styles_vm.h',
        'viewmodels/video_vm.h',
        'viewmodels/audio_vm.h',
        'viewmodels/karaoke_vm.h',
        'viewmodels/kanji_timer_vm.h',
        'viewmodels/shift_times_vm.h',
        'viewmodels/resample_vm.h',
        'viewmodels/visual_tools_vm.h',
        'visual_overlay_item.h',
        'video_viewport_item.h',
        'audio_waveform_item.h',
        'windows_frameless_helper.h',
        'asr/asr_service.h',
        'asr/asr_vm.h',
    ),
    include_directories: [include_directories('.')],
    dependencies: qt6_dep,
)

highlighter_moc = qt6.preprocess(moc_headers: files('ass_syntax_highlighter.h'), dependencies: qt6_dep)

# The wxWidgets build compiles these JSON blobs into libresrc. The Qt target
# reads them at startup for agi::Options, so copy them next to the executable.
default_config = configure_file(
    input: '../libresrc/default_config.json',
    output: 'default_config.json',
    copy: true,
)
default_config_platform = configure_file(
    input: host_machine.system() == 'windows'
        ? '../libresrc/default_config_win.json'
        : '../libresrc/default_config_platform.json.in',
    output: 'default_config_platform.json',
    copy: true,
)

# Qt uses the prebuilt libaegisub objects without the root target's wx link
# metadata. Keep the original target unchanged for the wx executable.
libaegisub_for_qt = static_library('aegisub-for-qt',
    objects: libaegisub.extract_all_objects(recursive: true),
    dependencies: deps_no_wx,
)

qt_isolate_python = import('python').find_installation()
ass_isolate_source = files('ass_isolate_source.py')
ass_isolated_sources = []
foreach source : ['ass_file', 'ass_dialogue', 'ass_override', 'ass_style', 'resolution_resampler']
    ass_isolated_sources += custom_target(source + '-qt-source',
        input: '../' + source + '.cpp',
        output: source + '_qt.cpp',
        depend_files: ass_isolate_source,
        command: [qt_isolate_python, ass_isolate_source, '@INPUT@', '@OUTPUT@'],
    )
endforeach
ass_config_args = cxx.get_argument_syntax() == 'msvc' ? ['/FIass_compile_config.h'] : ['-include', 'ass_compile_config.h']

qt_fonts_sources = files('fonts_collector_bridge.cpp')
qt_fonts_deps = []
qt_win_deps = []
if host_machine.system() == 'windows'
    qt_fonts_sources += files('font_file_lister_qt.cpp')
    qt_fonts_sources += custom_target('font-file-lister-gdi-qt-source',
        input: '../font_file_lister_gdi.cpp',
        output: 'font_file_lister_gdi_qt.cpp',
        depend_files: ass_isolate_source,
        command: [qt_isolate_python, ass_isolate_source, '@INPUT@', '@OUTPUT@'],
    )
    qt_fonts_deps += [cc.find_library('gdi32'), cc.find_library('dwrite')]
    qt_win_deps += [cc.find_library('dwmapi'), cc.find_library('user32'), cc.find_library('shell32'), cc.find_library('crypt32')]
endif

ass_qt_core = static_library('ass_qt_core',
    ass_isolated_sources,
    qt_fonts_sources,
    files(
        '../ass_entry.cpp',
        '../ass_karaoke.cpp',
        '../ass_attachment.cpp',
        '../ass_style_storage.cpp',
        'ass_core_util.cpp',
        '../ass_parser.cpp',
        '../subtitle_format_ass.cpp',
        # SRT import/export: the original SubRip reader/writer has no wx GUI
        # dependency (only SubtitleFormat + TextFileReader/Writer), so the Qt
        # frontend compiles it as-is instead of reimplementing the parser.
        '../subtitle_format_srt.cpp',
        '../text_file_reader.cpp',
        '../text_file_writer.cpp',
        '../string_codec.cpp',
        'subtitle_format_shim.cpp',
        # AssFile::Commit / AddUndoManager take wxString; this bridge does the
        # conversion so the Qt sources never include a wx header.
        'commit_bridge.cpp',
        '../spellchecker_hunspell.cpp',
    ),
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('..')],
    dependencies: deps_no_wx,
    cpp_args: ['/utf-8'] + ass_config_args,
)

# Reuse the original providers without their wx precompiled header. The two
# generated sources replace only a broad utils.h include with a narrow one.
av_isolate_source = files('av_isolate_source.py')
av_isolated_sources = []
foreach source : ['video_provider_ffmpegsource', 'colorspace']
    av_isolated_sources += custom_target(source + '-qt-source',
        input: '../' + source + '.cpp',
        output: source + '_qt.cpp',
        depend_files: av_isolate_source,
        command: [qt_isolate_python, av_isolate_source, '@INPUT@', '@OUTPUT@'],
    )
endforeach

# Supply build configuration and Win32 macro cleanup without a PCH.
av_config_args = cxx.get_argument_syntax() == 'msvc' ? ['/FIav_compile_config.h'] : ['-include', 'av_compile_config.h']

# The Qt-specific FFMS common code retains the Stage 11B track selector.
av_qt_core = static_library('av_qt_core',
    av_isolated_sources,
    files(
        'ffmpegsource_common_qt.cpp',
        '../video_provider_dummy.cpp',
        '../video_provider_cache.cpp',
        '../audio_provider_ffmpegsource.cpp',
        'xaudio2_player_qt.cpp',
        '../subtitles_provider.cpp',
        '../subtitles_provider_csri.cpp',
        'subtitles_provider_libass_qt.cpp',
        # ColorMatrix helpers extracted from video_provider_manager.cpp (which
        # also contains wx dialogs and must not be linked here).
        'color_matrix.cpp',
        'qt_background_runner.cpp',
        'video_bridge.cpp',
        'audio_bridge.cpp',
    ),
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('..')],
    dependencies: deps_no_wx,
    cpp_args: ['/utf-8'] + av_config_args,
)

qt_frontend = static_library('qt-frontend',
    files(
        'aegisub_core.cpp',
        'viewmodels/app_info_vm.cpp',
        'viewmodels/about_vm.cpp',
        'viewmodels/translation_service.cpp',
        'viewmodels/preferences_vm.cpp',
        'viewmodels/assistant_vms.cpp',
        'viewmodels/spell_checker_vm.cpp',
        'spell_service.cpp',
        'viewmodels/timing_processor_vm.cpp',
        'viewmodels/align_video_vm.cpp',
        'align_video_search.cpp',
        'align_image_picker_item.cpp',
        'viewmodels/hotkey_vm.cpp',
        'viewmodels/mru_vm.cpp',
        'automation/automation_vm.cpp',
        'automation/lua_ass_file.cpp',
        'automation/lua_runtime.cpp',
        'viewmodels/log_vm.cpp',
        'viewmodels/theme_vm.cpp',
        'ass_syntax_highlighter.cpp',
        'viewmodels/properties_vm.cpp',
        'viewmodels/color_picker_vm.cpp',
        'viewmodels/subtitle_grid_model.cpp',
        'fold_state.cpp',
        'viewmodels/edit_box_vm.cpp',
        'viewmodels/document_vm.cpp',
        'viewmodels/undo_manager.cpp',
        'viewmodels/search_vm.cpp',
        'viewmodels/select_lines_vm.cpp',
        'viewmodels/paste_over_vm.cpp',
        'viewmodels/attachments_vm.cpp',
        'viewmodels/fonts_collector_vm.cpp',
        'viewmodels/styles_vm.cpp',
        'viewmodels/video_vm.cpp',
        'viewmodels/audio_vm.cpp',
        'viewmodels/karaoke_vm.cpp',
        'viewmodels/kanji_timer_vm.cpp',
        'viewmodels/shift_times_vm.cpp',
        'viewmodels/resample_vm.cpp',
        'ass_tag_utils.cpp',
        'viewmodels/visual_tools_vm.cpp',
        'visual_overlay_item.cpp',
        'video_viewport_item.cpp',
        'audio_waveform_item.cpp',
        'windows_frameless_helper.cpp',
        'asr/asr_audio_exporter.cpp',
        'asr/asr_secret_store.cpp',
        'asr/asr_service.cpp',
        'asr/asr_vm.cpp',
        '../version.cpp',
    ),
    qt6_moc,
    highlighter_moc,
    version_h,
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('.'), include_directories('..')],
    dependencies: [qt6_dep] + deps_no_wx,
    cpp_args: ['/utf-8'],
)

qt_frontend_dep = declare_dependency(
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('.'), include_directories('..')],
    link_with: [qt_frontend, av_qt_core, ass_qt_core, libaegisub_for_qt, libluabins],
    dependencies: [qt6_dep] + deps_no_wx + qt_fonts_deps + qt_win_deps,
)

# Keep the standard main(argc, argv) entry point without allocating a console.
qt_gui_link_args = []
if host_machine.system() == 'windows' and cxx.get_argument_syntax() == 'msvc'
    qt_gui_link_args += ['/ENTRY:mainCRTStartup']
endif

qt_windows_res = []
if host_machine.system() == 'windows'
    qt_windows = import('windows')
    qt_windows_res += qt_windows.compile_resources('aegisub_qt.rc',
        depend_files: files('icons/aegisub_qt.ico'),
        depends: version_h,
        include_directories: [include_directories('.'), version_inc],
    )
endif

aegisub_qt = executable('aegisub-qt', 'main.cpp', qt6_resources, qt_windows_res,
    dependencies: qt_frontend_dep,
    cpp_args: ['/utf-8'],
    link_args: qt_gui_link_args,
    win_subsystem: 'windows',
)

qt_test_dep = dependency('qt6', modules: ['Test'], required: false)
if not qt_test_dep.found()
    message('Qt6 Test module not found; skipping Qt6 frontend tests.')
    subdir_done()
endif
stage28a_moc = qt6.preprocess(moc_sources: files('stage28a_integration_test.cpp'),
    dependencies: [qt6_dep, qt_test_dep])
stage15_integration_test = executable('qt-stage15-integration-test',
    files(
        'main.cpp',
        'stage15_integration_test.cpp',
        'stage15b_integration_test.cpp',
        'stage16a_integration_test.cpp',
        'stage16b_integration_test.cpp',
        'stage17a_integration_test.cpp',
        'stage17b_integration_test.cpp',
        'stage17c_integration_test.cpp',
        'stage18a_integration_test.cpp',
        'stage18b_integration_test.cpp',
        'stage19a_integration_test.cpp',
        'stage19b_integration_test.cpp',
        'stage20_integration_test.cpp',
        'stage21_integration_test.cpp',
        'stage22_integration_test.cpp',
        'stage23_integration_test.cpp',
        'stage25_integration_test.cpp',
        'stage26a_integration_test.cpp',
        'stage26b_integration_test.cpp',
        'stage27a_integration_test.cpp',
        'stage27b_integration_test.cpp',
        'stage28a_integration_test.cpp',
        'stage29a_integration_test.cpp',
        'stage29b_integration_test.cpp',
        'stage30a_integration_test.cpp',
        'stage30b_integration_test.cpp',
        'stage31a_integration_test.cpp',
        'stage31b_integration_test.cpp',
        'stage33_integration_test.cpp',
        'stage34_integration_test.cpp',
        'stage35a_integration_test.cpp',
        'stage35b_integration_test.cpp',
        'stage36a_integration_test.cpp',
        'stage36b_integration_test.cpp',
        'stage37_integration_test.cpp',
        'stage40_integration_test.cpp',
        'stage41_integration_test.cpp',
        'stage42_integration_test.cpp',
        'stage43_integration_test.cpp',
        'stage44_integration_test.cpp',
    ), qt6_resources, stage28a_moc,
    dependencies: [qt_frontend_dep, qt_test_dep],
    cpp_args: ['/utf-8', '-DAEGISUB_STAGE15_TEST'],
    build_by_default: false,
)
test('qt-stage15-integration', stage15_integration_test,
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 60,
)

test('qt-stage16a-automation', stage15_integration_test,
    args: ['--stage16a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 60,
)

test('qt-stage16b-automation', stage15_integration_test,
    args: ['--stage16b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage17a-tools', stage15_integration_test,
    args: ['--stage17a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

if host_machine.system() == 'windows'
    test('qt-stage17b-fonts-collector', stage15_integration_test,
        args: ['--stage17b'],
        env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
        timeout: 120,
    )
endif

test('qt-stage17c-folds', stage15_integration_test,
    args: ['--stage17c'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage18a-preferences', stage15_integration_test,
    args: ['--stage18a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 120,
)

test('qt-stage18b-hotkeys', stage15_integration_test,
    args: ['--stage18b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 120,
)

test('qt-stage19a-timecodes', stage15_integration_test,
    args: ['--stage19a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 180,
)

test('qt-stage19b-karaoke', stage15_integration_test,
    args: ['--stage19b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 180,
)

test('qt-stage20-interaction', stage15_integration_test,
    args: ['--stage20'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 240,
)

test('qt-stage21-editbox', stage15_integration_test,
    args: ['--stage21'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 240,
)

test('qt-stage22-visual-tools', stage15_integration_test,
    args: ['--stage22'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 300,
)

test('qt-stage23-dialogs', stage15_integration_test,
    args: ['--stage23'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 300,
)

test('qt-stage25-assistants', stage15_integration_test,
    args: ['--stage25'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage26a-subtitle-tools', stage15_integration_test,
    args: ['--stage26a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage27b-visual-batch', stage15_integration_test,
    args: ['--stage27b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage27a-grid-editbox', stage15_integration_test,
    args: ['--stage27a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage28a-qa', stage15_integration_test,
    args: ['--stage28a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 120,
)

test('qt-stage29a-detached-video', stage15_integration_test,
    args: ['--stage29a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage29b-storage-recovery', stage15_integration_test,
    args: ['--stage29b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 120,
)

test('qt-stage30a-localization-fonts', stage15_integration_test,
    args: ['--stage30a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 60,
)

test('qt-stage30b-hotkey-preferences', stage15_integration_test,
    args: ['--stage30b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 60,
)

test('qt-stage31a-preferences-parity', stage15_integration_test,
    args: ['--stage31a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage31b-preferences-behavior', stage15_integration_test,
    args: ['--stage31b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'],
    timeout: 90,
)

test('qt-stage26b-align-video', stage15_integration_test,
    args: ['--stage26b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage33-toolbar', stage15_integration_test,
    args: ['--stage33'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage34-titlebar', stage15_integration_test,
    args: ['--stage34'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage35a-drop-menu-editbox', stage15_integration_test,
    args: ['--stage35a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage35b-export-resample-mismatch', stage15_integration_test,
    args: ['--stage35b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage36a-grid-incremental-drag-sort', stage15_integration_test,
    args: ['--stage36a'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage36b-automation-api', stage15_integration_test,
    args: ['--stage36b'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage37-kanji-karaoke', stage15_integration_test,
    args: ['--stage37'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage40-sync-and-zh-tw', stage15_integration_test,
    args: ['--stage40'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage41-ai-auto-timing', stage15_integration_test,
    args: ['--stage41'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage42-parity', stage15_integration_test,
    args: ['--stage42'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage43-paste-over-and-snap-keyframes', stage15_integration_test,
    args: ['--stage43'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

test('qt-stage44-audio-playhead-ruler', stage15_integration_test,
    args: ['--stage44'],
    env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software', 'QT_QPA_FONTDIR=C:/Windows/Fonts'],
    timeout: 120,
)

ass_tag_utils_test = executable('qt-ass-tag-utils-test',
    files('ass_tag_utils.cpp', 'ass_tag_utils_test.cpp', 'aegisub_core.cpp'),
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('..')],
    link_with: [ass_qt_core, libaegisub_for_qt],
    dependencies: [qt6_dep] + deps_no_wx,
    cpp_args: ['/utf-8'],
    build_by_default: false,
)
test('qt-ass-tag-utils', ass_tag_utils_test)

highlighter_test = executable('qt-ass-highlighter-test',
    files('ass_syntax_highlighter_test.cpp'),
    dependencies: qt_frontend_dep,
    cpp_args: ['/utf-8'],
    build_by_default: false,
)
test('qt-ass-highlighter', highlighter_test)

spectrum_test = executable('qt-audio-spectrum-test',
    files('audio_spectrum_test.cpp', 'aegisub_core.cpp'),
    include_directories: [libaegisub_inc, version_inc, deps_inc, include_directories('..')],
    link_with: [av_qt_core, ass_qt_core, libaegisub_for_qt],
    dependencies: [qt6_dep] + deps_no_wx,
    cpp_args: ['/utf-8'],
    build_by_default: false,
)
test('qt-audio-spectrum', spectrum_test)
