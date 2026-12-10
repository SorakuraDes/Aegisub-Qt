    command("subtitle/new", "Default", [main] { showCommandUi(main, "subtitle/new"); });
    command("subtitle/open", "Default", [main] { showCommandUi(main, "subtitle/open"); });
    command("subtitle/open/charset", "Default", [main] { showCommandUi(main, "subtitle/open/charset"); });
    command("subtitle/open/video", "Default", [main] { showCommandUi(main, "subtitle/open/video"); },
            [&] { return videoVM.hasVideo() && !videoVM.filePath().isEmpty() && documentVM.hasMkvSubtitles(videoVM.filePath()); });
    command("subtitle/open/autosave", "Default", [main] { showCommandUi(main, "subtitle/open/autosave"); });
    command("subtitle/save", "Default", [main] { showCommandUi(main, "subtitle/save"); });
    command("subtitle/save/as", "Default", [main] { showCommandUi(main, "subtitle/save/as"); });
    command("tool/export", "Default", [main] { showCommandUi(main, "tool/export"); }, [&] { return !automationVM.busy(); });
    command("subtitle/properties", "Default", [main] { showCommandUi(main, "subtitle/properties"); });
    command("subtitle/attachment", "Default", [main] { showCommandUi(main, "subtitle/attachment"); });
    command("tool/font_collector", "Default", [main] { showCommandUi(main, "tool/font_collector"); });
    command("app/exit", "Default", [main] { showCommandUi(main, "app/exit"); });
    command("edit/undo", "Default", [&] { undoManager.undo(); }, [&] { return undoManager.canUndo(); });
    command("edit/redo", "Default", [&] { undoManager.redo(); }, [&] { return undoManager.canRedo(); });
    command("edit/line/cut", "Default", [&] { gridModel.cutSelectedRows(); }, [&] { return gridModel.selectionCount() > 0; });
    command("edit/line/copy", "Default", [&] { gridModel.copySelectedRows(); }, [&] { return gridModel.selectionCount() > 0; });
    command("edit/line/paste", "Default", [&] { gridModel.pasteRows(); });
    command("edit/line/paste/over", "Default", [main] { showCommandUi(main, "edit/line/paste/over"); }, [&] { return gridModel.selectionCount() > 0; });
    command("subtitle/find", "Default", [main] { showCommandUi(main, "subtitle/find"); });
    command("subtitle/find/next", "Default", [main] { showCommandUi(main, "subtitle/find/next"); });
    command("edit/find_replace", "Default", [main] { showCommandUi(main, "edit/find_replace"); });
    command("tool/style/manager", "Default", [main] { showCommandUi(main, "tool/style/manager"); });
    command("tool/style/assistant", "Default", [main] { showCommandUi(main, "tool/style/assistant"); });
    command("tool/translation_assistant", "Default", [main] { showCommandUi(main, "tool/translation_assistant"); });
    command("tool/styling_assistant/commit", "Styling Assistant", [&] { stylingAssistantVM.commit(true); });
    command("tool/styling_assistant/preview", "Styling Assistant", [&] { stylingAssistantVM.commit(false); });
    command("grid/line/prev", "Styling Assistant", [&] { stylingAssistantVM.step(-1); });
    command("grid/line/next", "Styling Assistant", [&] { stylingAssistantVM.step(1); });
    command("tool/translation_assistant/commit", "Translation Assistant", [&] { translationAssistantVM.commit(true); });
    command("tool/translation_assistant/preview", "Translation Assistant", [&] { translationAssistantVM.commit(false); });
    command("tool/translation_assistant/next", "Translation Assistant", [&] { translationAssistantVM.step(1); });
    command("tool/translation_assistant/prev", "Translation Assistant", [&] { translationAssistantVM.step(-1); });
    command("tool/translation_assistant/insert_original", "Translation Assistant", [&] { translationAssistantVM.insertOriginal(); });
    command("video/play/line", "Default", [&] { videoVM.playActiveLine(); }, [&] { return videoVM.hasVideo() && gridModel.getActiveDialogue(); });
    const auto playAssistantAudio = [&] {
        videoVM.stopPlayback();
        audioVM.playSelection();
    };
    const auto canPlayAssistantAudio = [&] { return audioVM.hasAudio(); };
    command("audio/play/selection", "Styling Assistant", playAssistantAudio, canPlayAssistantAudio);
    command("audio/play/selection", "Translation Assistant", playAssistantAudio, canPlayAssistantAudio);
    command("video/play/line", "Styling Assistant", [&] { videoVM.playActiveLine(); }, [&] { return videoVM.hasVideo(); });
    command("video/play/line", "Translation Assistant", [&] { videoVM.playActiveLine(); }, [&] { return videoVM.hasVideo(); });
    command("tool/resampleres", "Default", [main] { showCommandUi(main, "tool/resampleres"); });
    command("subtitle/spellcheck", "Default", [main] { showCommandUi(main, "subtitle/spellcheck"); });
    command("subtitle/insert/before", "Default", [&] { gridModel.insertBefore(gridModel.activeRow()); });
    command("subtitle/insert/after", "Default", [&] { gridModel.insertAfter(gridModel.activeRow()); });
    command("subtitle/insert/before/videotime", "Default", [&] { gridModel.insertAtVideoTime(false); }, [&] { return videoVM.hasVideo(); });
    command("subtitle/insert/after/videotime", "Default", [&] { gridModel.insertAtVideoTime(true); }, [&] { return videoVM.hasVideo(); });
    command("edit/line/duplicate", "Default", [&] { gridModel.duplicateSelectedRows(); }, [&] { return gridModel.selectionCount() > 0; });
    command("edit/line/split/before", "Default", [&] { gridModel.splitAtVideoFrame(true); }, [&] { return videoVM.hasVideo() && gridModel.selectionCount() > 0; });
    command("edit/line/split/after", "Default", [&] { gridModel.splitAtVideoFrame(false); }, [&] { return videoVM.hasVideo() && gridModel.selectionCount() > 0; });
    command("edit/line/delete", "Default", [&] { gridModel.deleteSelectedRows(); }, [&] { return gridModel.selectionCount() > 0; });
    command("edit/line/join/concatenate", "Default", [&] { gridModel.joinSelectedRows(true); }, [&] { return gridModel.selectionCount() >= 2; });
    command("edit/line/join/as_karaoke", "Default", [&] { gridModel.joinSelectedRowsAsKaraoke(); }, [&] { return gridModel.selectionCount() >= 2; });
    command("edit/line/recombine", "Default", [&] { gridModel.recombineSelectedRows(); }, [&] { return gridModel.selectionCount() >= 2; });
    command("edit/line/split/by_karaoke", "Default", [&] { gridModel.splitSelectedRowsByKaraoke(); }, [&] { return gridModel.selectionCount() > 0; });
    command("audio/save/clip", "Default", [main] { showCommandUi(main, "audio/save/clip"); },
            [&] { return audioVM.hasAudio() && gridModel.selectionCount() > 0; });
    command("edit/line/join/keep_first", "Default", [&] { gridModel.joinSelectedRows(false); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/fold/open_all", "Default", [&] { gridModel.openAllFolds(); }, [&] { return gridModel.hasFolds(); });
    command("grid/fold/close_all", "Default", [&] { gridModel.closeAllFolds(); }, [&] { return gridModel.hasFolds(); });
    command("grid/fold/clear_all", "Default", [&] { gridModel.clearAllFolds(); }, [&] { return gridModel.hasFolds(); });
    command("grid/fold/create", "Subtitle Grid", [&] { gridModel.createFoldFromSelection(); },
            [&] { return gridModel.selectionCount() >= 2; });
    command("grid/fold/clear", "Subtitle Grid", [&] { gridModel.clearFoldsForSelection(); },
            [&] { return gridModel.selectionHasFolds(); });
    command("grid/swap", "Default", [&] { gridModel.swapSelectedLines(); }, [&] { return gridModel.selectionCount() == 2; });
    command("tool/line/select", "Default", [main] { showCommandUi(main, "tool/line/select"); });
    command("subtitle/select/all", "Subtitle Grid", [&] { gridModel.selectAll(); });
    command("subtitle/select/visible", "Default", [&] { gridModel.selectVisibleOnVideoFrame(); },
            [&] { return videoVM.hasVideo(); });
    command("time/shift", "Default", [main] { showCommandUi(main, "time/shift"); });
    command("tool/time/postprocess", "Default", [main] { showCommandUi(main, "tool/time/postprocess"); });
    command("tool/time/kanji", "Default", [main] { showCommandUi(main, "tool/time/kanji"); });
    command("qt/time/ai_auto_timing", "Default", [main] { showCommandUi(main, "qt/time/ai_auto_timing"); });
    command("time/align", "Subtitle Grid", [main] { showCommandUi(main, "time/align"); },
            [&] { return videoVM.hasVideo() && gridModel.dialogueAt(gridModel.activeRow()); });
    command("time/snap/start_video", "Default", [&] { gridModel.snapToVideo(true); }, [&] { return videoVM.hasVideo() && gridModel.selectionCount() > 0; });
    command("time/snap/end_video", "Default", [&] { gridModel.snapToVideo(false); }, [&] { return videoVM.hasVideo() && gridModel.selectionCount() > 0; });
    command("time/snap/scene", "Default", [&] { videoVM.snapToScene(); }, [&] { return videoVM.hasVideo() && videoVM.keyframeCount() > 0 && gridModel.selectionCount() > 0; });
    command("time/frame/current", "Default", [&] { gridModel.shiftSelectionToCurrentFrame(); }, [&] { return videoVM.hasVideo() && gridModel.selectionCount() > 0; });
    command("time/continuous/start", "Default", [&] { gridModel.makeTimesContinuous(true); }, [&] { return gridModel.selectionCount() >= 2; });
    command("time/continuous/end", "Default", [&] { gridModel.makeTimesContinuous(false); }, [&] { return gridModel.selectionCount() >= 2; });
    command("time/lead/in", "Audio", [&] { audioVM.addLeadIn(); }, [&] { return gridModel.selectionCount() > 0; });
    command("time/lead/out", "Audio", [&] { audioVM.addLeadOut(); }, [&] { return gridModel.selectionCount() > 0; });
    command("video/open", "Default", [main] { showCommandUi(main, "video/open"); });
    command("video/detach", "Default", [main] { showCommandUi(main, "video/detach"); }, [&] { return videoVM.hasVideo(); });
    command("video/close", "Default", [&] { videoVM.closeVideo(); }, [&] { return videoVM.hasVideo(); });
    command("video/open/dummy", "Default", [main] { showCommandUi(main, "video/open/dummy"); });
    command("video/details", "Default", [main] { showCommandUi(main, "video/details"); }, [&] { return videoVM.hasVideo(); });
    command("video/jump", "Default", [main] { showCommandUi(main, "video/jump"); }, [&] { return videoVM.hasVideo(); });
    command("video/jump/start", "Default", [&] { videoVM.seekToActiveLine(); }, [&] { return videoVM.hasVideo() && gridModel.activeRow() >= 0; });
    command("video/jump/end", "Default", [&] { videoVM.seekToActiveLineEnd(); }, [&] { return videoVM.hasVideo() && gridModel.activeRow() >= 0; });
    command("timecode/open", "Default", [main] { showCommandUi(main, "timecode/open"); });
    command("timecode/save", "Default", [main] { showCommandUi(main, "timecode/save"); }, [&] { return videoVM.hasExternalTimecodes() || videoVM.hasVideo(); });
    command("timecode/close", "Default", [&] { videoVM.closeTimecodesFile(); }, [&] { return videoVM.hasExternalTimecodes(); });
    command("keyframe/open", "Default", [main] { showCommandUi(main, "keyframe/open"); });
    command("keyframe/save", "Default", [main] { showCommandUi(main, "keyframe/save"); }, [&] { return videoVM.keyframeCount() > 0; });
    command("keyframe/close", "Default", [&] { videoVM.closeKeyframesFile(); }, [&] { return videoVM.hasExternalKeyframes(); });
    command("video/aspect/default", "Default", [&] { videoVM.setAspectRatio(0); }, [&] { return videoVM.hasVideo(); });
    command("video/aspect/full", "Default", [&] { videoVM.setAspectRatio(1); }, [&] { return videoVM.hasVideo(); });
    command("video/aspect/wide", "Default", [&] { videoVM.setAspectRatio(2); }, [&] { return videoVM.hasVideo(); });
    command("video/aspect/cinematic", "Default", [&] { videoVM.setAspectRatio(3); }, [&] { return videoVM.hasVideo(); });
    command("video/aspect/custom", "Default", [main] { showCommandUi(main, "video/aspect/custom"); }, [&] { return videoVM.hasVideo(); });
    command("video/show_overscan", "Default", [&] { videoVM.setOverscanMask(!videoVM.overscanMask()); }, [&] { return videoVM.hasVideo(); });
    command("audio/open", "Default", [main] { showCommandUi(main, "audio/open"); });
    command("audio/open/video", "Default", [&] { audioVM.openLocalPath(videoVM.filePath()); }, [&] { return videoVM.hasVideo() && !videoVM.filePath().isEmpty(); });
    command("qt/audio/select_track", "Default", [&] { audioVM.openAudioTrackPicker(); }, [&] { return audioVM.hasAudio(); });
    command("audio/close", "Default", [&] { audioVM.closeAudio(); }, [&] { return audioVM.hasAudio(); });
    command("qt/audio/open/dummy", "Default", [&] { audioVM.openDummyAudio(); });
    command("audio/view/spectrum", "Default", [&] { audioVM.setSpectrumMode(true); });
    command("audio/view/waveform", "Default", [&] { audioVM.setSpectrumMode(false); });
    command("audio/play/line", "Audio", [&] { audioVM.playSelection(); }, [&] { return audioVM.hasAudio(); });
    // Stage 19B / Stage 39 audio commit commands. The original default_hotkey.json
    // binds audio/commit to KP_Enter (Always) and Enter/G (Audio).
    const auto runAudioCommit = [&audioVM, &karaokeVM](bool advanceNext, bool resetDefault) {
        if (karaokeVM.karaokeMode()) {
            karaokeVM.commitTiming();
            if (advanceNext)
                karaokeVM.advanceToNextLine();
            return;
        }
        if (resetDefault)
            audioVM.commitDefaultAndNext();
        else if (advanceNext)
            audioVM.commitAndNext();
        else
            audioVM.commitAndStay();
    };
    command("audio/commit", "Audio", [&audioVM, runAudioCommit] {
        runAudioCommit(audioVM.nextLineOnCommit(), false);
    }, [&] { return audioVM.hasAudio() && gridModel.activeRow() >= 0; });
    command("audio/commit/next", "Audio", [runAudioCommit] {
        runAudioCommit(true, false);
    }, [&] { return audioVM.hasAudio() && gridModel.activeRow() >= 0; });
    command("audio/commit/stay", "Audio", [runAudioCommit] {
        runAudioCommit(false, false);
    }, [&] { return audioVM.hasAudio() && gridModel.activeRow() >= 0; });
    command("audio/opt/autocommit", "Audio", [&] { audioVM.setAutoCommit(!audioVM.autoCommit()); });
    command("audio/opt/autonext", "Audio", [&] { audioVM.setNextLineOnCommit(!audioVM.nextLineOnCommit()); });
    command("audio/opt/vertical_link", "Audio", [&] { audioVM.setLinkVerticalZoom(!audioVM.linkVerticalZoom()); });
    command("time/prev", "Audio", [&] { karaokeVM.prevSyllable(); },
            [&] { return karaokeVM.karaokeMode(); });
    command("time/next", "Audio", [&] { karaokeVM.nextSyllable(); },
            [&] { return karaokeVM.karaokeMode(); });
    command("audio/stop", "Audio", [&] { audioVM.stop(); }, [&] { return audioVM.hasAudio() && audioVM.isPlaying(); });
    command("qt/audio/follow_playhead", "Default", [&] { audioVM.setFollowPlayhead(!audioVM.followPlayhead()); });
    command("am/manager", "Default", [main] { showCommandUi(main, "am/manager"); });
    command("am/reload", "Default", [main] { showCommandUi(main, "am/reload"); });
    command("am/reload/autoload", "Default", [main] { showCommandUi(main, "am/reload/autoload"); });
    command("am/meta", "Default", [main] {
        const auto mods = QGuiApplication::keyboardModifiers();
        if (mods.testFlag(Qt::ControlModifier)) {
            if (mods.testFlag(Qt::ShiftModifier))
                showCommandUi(main, "am/reload");
            else
                showCommandUi(main, "am/reload/autoload");
        } else {
            showCommandUi(main, "am/manager");
        }
    });
    command("app/language", "Default", [main] { showCommandUi(main, "app/language"); });
    command("app/options", "Default", [main] { showCommandUi(main, "app/options"); });
    command("app/toggle/toolbar", "Default", [&] { preferencesVM.setShowToolbar(!preferencesVM.showToolbar()); });
    command("qt/app/dark_mode", "Default", [&] { themeVM.setDarkMode(!themeVM.darkMode()); });
    command("app/about", "Default", [main] { showCommandUi(main, "app/about"); });
    command("help/contents", "Default", [] { openHelpLink("http://docs.aegisub.org/3.2/Main_Page/"); });
    command("help/video", "Default", [] { openHelpLink("http://docs.aegisub.org/3.2/Visual_Typesetting/"); });
    command("help/website", "Default", [] { openHelpLink("http://www.aegisub.org/"); });
    command("help/bugs", "Default", [] { openHelpLink("https://github.com/Aegisub/Aegisub/issues"); });
    command("help/irc", "Default", [] { openHelpLink("irc://irc.rizon.net/aegisub"); });
    command("app/log", "Default", [main] { showCommandUi(main, "app/log"); });
    command("grid/sort/start", "Default", [&] { gridModel.sortAllLines(0); });
    command("grid/sort/start/selected", "Default", [&] { gridModel.sortSelectedLines(0); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/end", "Default", [&] { gridModel.sortAllLines(1); });
    command("grid/sort/end/selected", "Default", [&] { gridModel.sortSelectedLines(1); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/style", "Default", [&] { gridModel.sortAllLines(2); });
    command("grid/sort/style/selected", "Default", [&] { gridModel.sortSelectedLines(2); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/actor", "Default", [&] { gridModel.sortAllLines(3); });
    command("grid/sort/actor/selected", "Default", [&] { gridModel.sortSelectedLines(3); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/effect", "Default", [&] { gridModel.sortAllLines(4); });
    command("grid/sort/effect/selected", "Default", [&] { gridModel.sortSelectedLines(4); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/layer", "Default", [&] { gridModel.sortAllLines(5); });
    command("grid/sort/layer/selected", "Default", [&] { gridModel.sortSelectedLines(5); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/text", "Default", [&] { gridModel.sortAllLines(6); });
    command("grid/sort/text/selected", "Default", [&] { gridModel.sortSelectedLines(6); }, [&] { return gridModel.selectionCount() >= 2; });
    command("grid/sort/text_stripped", "Default", [&] { gridModel.sortAllLines(7); });
    command("grid/sort/text_stripped/selected", "Default", [&] { gridModel.sortSelectedLines(7); }, [&] { return gridModel.selectionCount() >= 2; });
    command("app/display/subs", "Default", [main] { showCommandUi(main, "app/display/subs"); });
    command("app/display/video_subs", "Default", [main] { showCommandUi(main, "app/display/video_subs"); });
    command("app/display/audio_subs", "Default", [main] { showCommandUi(main, "app/display/audio_subs"); });
    command("app/display/full", "Default", [main] { showCommandUi(main, "app/display/full"); });
    command("grid/tag/cycle_hiding", "Default", [&] { gridModel.cycleTagDisplayMode(); });
    command("grid/tags/show", "Default", [&] { gridModel.setTagDisplayMode(0); });
    command("grid/tags/simplify", "Default", [&] { gridModel.setTagDisplayMode(1); });
    command("grid/tags/hide", "Default", [&] { gridModel.setTagDisplayMode(2); });
    command("qt/video/zoom/fit", "Video", [&] { videoVM.setZoomPercent(0); }, [&] { return videoVM.hasVideo(); });
    command("video/zoom/50", "Video", [&] { videoVM.setZoomPercent(50); }, [&] { return videoVM.hasVideo() && !videoVM.detached(); });
    command("video/zoom/100", "Video", [&] { videoVM.setZoomPercent(100); }, [&] { return videoVM.hasVideo() && !videoVM.detached(); });
    command("video/zoom/200", "Video", [&] { videoVM.setZoomPercent(200); }, [&] { return videoVM.hasVideo() && !videoVM.detached(); });
    command("grid/fold/toggle", "Subtitle Grid", [&] { gridModel.toggleFoldsForSelection(); }, [&] { return gridModel.selectionHasFolds(); });
    command("grid/line/next/create", "Subtitle Edit Box", [&] { editBoxVM.handleEnterKey(false); }, [&] { return hasBodyFocus(); });
    command("grid/line/next", "Default", [&] { gridModel.selectSingle(gridModel.activeRow() + 1); }, [&] { return gridModel.activeRow() + 1 < gridModel.lineCount(); });
    command("grid/line/prev", "Default", [&] { gridModel.selectSingle(gridModel.activeRow() - 1); }, [&] { return gridModel.activeRow() > 0; });
    command("grid/move/up", "Default", [&] { gridModel.moveSelectedRows(-1); }, [&] { return gridModel.selectionCount() > 0; });
    command("grid/move/down", "Default", [&] { gridModel.moveSelectedRows(1); }, [&] { return gridModel.selectionCount() > 0; });
    command("video/frame/next", "Video", [&] { videoVM.stepFrame(1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/prev", "Video", [&] { videoVM.stepFrame(-1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/next/large", "Video", [&] { videoVM.stepFrameLarge(1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/prev/large", "Video", [&] { videoVM.stepFrameLarge(-1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/next/keyframe", "Video", [&] { videoVM.stepToKeyframe(1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/prev/keyframe", "Video", [&] { videoVM.stepToKeyframe(-1); }, [&] { return videoVM.hasVideo(); });
    command("video/frame/next/boundary", "Video", [&] { videoVM.stepToBoundary(1); },
            [&] { return videoVM.hasVideo() && gridModel.activeRow() >= 0; });
    command("video/frame/prev/boundary", "Video", [&] { videoVM.stepToBoundary(-1); },
            [&] { return videoVM.hasVideo() && gridModel.activeRow() >= 0; });
    command("video/zoom/in", "Video", [&] { videoVM.zoomStep(1); }, [&] { return videoVM.hasVideo() && !videoVM.detached(); });
    command("video/zoom/out", "Video", [&] { videoVM.zoomStep(-1); }, [&] { return videoVM.hasVideo() && !videoVM.detached(); });
    command("video/frame/save", "Video", [&] { videoVM.saveFrameSnapshot(QStringLiteral("composite")); },
            [&] { return videoVM.hasVideo(); });
    command("video/frame/copy", "Video", [&] { videoVM.copyFrameSnapshot(QStringLiteral("composite")); },
            [&] { return videoVM.hasVideo(); });
    command("video/frame/save/raw", "Video", [&] { videoVM.saveFrameSnapshot(QStringLiteral("raw")); },
            [&] { return videoVM.hasVideo(); });
    command("video/frame/copy/raw", "Video", [&] { videoVM.copyFrameSnapshot(QStringLiteral("raw")); },
            [&] { return videoVM.hasVideo(); });
    command("video/frame/save/subs", "Video", [&] { videoVM.saveFrameSnapshot(QStringLiteral("subs")); },
            [&] { return videoVM.hasVideo(); });
    command("video/frame/copy/subs", "Video", [&] { videoVM.copyFrameSnapshot(QStringLiteral("subs")); },
            [&] { return videoVM.hasVideo(); });
    command("video/copy_coordinates", "Video", [main] { showCommandUi(main, "video/copy_coordinates"); },
            [&] { return videoVM.hasVideo(); });
    command("video/pan_reset", "Video", [&] { videoVM.resetPan(); }, [&] { return videoVM.hasVideo(); });
    command("video/play", "Default", [&] { videoVM.togglePlay(); }, [&] { return videoVM.hasVideo(); });
    command("video/focus_seek", "Default", [main] { showCommandUi(main, "video/focus_seek"); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/cross", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::Standard); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/drag", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::DragPos); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/rotate/z", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::RotateZ); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/scale", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::Scale); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/clip", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::RectClip); }, [&] { return videoVM.hasVideo(); });
    // Stage 22: the three remaining wx visual tools use the default_hotkey.json
    // Video bindings (F/G/K) automatically because they are registered here.
    command("video/tool/rotate/xy", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::RotateXY); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/vector_clip", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::VectorClip); }, [&] { return videoVM.hasVideo(); });
    command("video/tool/perspective", "Video", [&] { visualToolsVM.setActiveTool(VisualToolsViewModel::Perspective); }, [&] { return videoVM.hasVideo(); });
    command("audio/play/selection", "Audio", [&] {
        if (karaokeVM.karaokeMode())
            karaokeVM.playSyllable(karaokeVM.activeSyllableIndex());
        else
            audioVM.playSelection();
    }, [&] { return audioVM.hasAudio() && (!karaokeVM.karaokeMode() || karaokeVM.syllableCount() > 0); });
    command("audio/play/toggle", "Audio", [&] { audioVM.isPlaying() ? audioVM.stop() : audioVM.playSelection(); }, [&] { return audioVM.hasAudio(); });
    command("audio/play/selection/before", "Audio", [&] { audioVM.playSelectionBefore(); }, [&] { return audioVM.hasAudio(); });
    command("audio/play/selection/after", "Audio", [&] { audioVM.playSelectionAfter(); }, [&] { return audioVM.hasAudio(); });
    command("audio/play/selection/begin", "Audio", [&] { audioVM.playSelectionBegin(); }, [&] { return audioVM.hasAudio(); });
    command("audio/play/selection/end", "Audio", [&] { audioVM.playSelectionEnd(); }, [&] { return audioVM.hasAudio(); });
    command("audio/play/to_end", "Audio", [&] { audioVM.playToEndOfSelection(); }, [&] { return audioVM.hasAudio(); });
    command("audio/commit/default", "Audio", [runAudioCommit] { runAudioCommit(true, true); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/start/decrease", "Audio", [&] { audioVM.adjustActiveTiming(0, -10); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/start/increase", "Audio", [&] { audioVM.adjustActiveTiming(0, 10); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/length/decrease", "Audio", [&] { audioVM.adjustActiveTiming(1, -10); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/length/increase", "Audio", [&] { audioVM.adjustActiveTiming(1, 10); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/length/decrease/shift", "Audio", [&] { audioVM.adjustActiveTiming(1, -10, true); },
            [&] { return gridModel.selectionCount() > 0; });
    command("time/length/increase/shift", "Audio", [&] { audioVM.adjustActiveTiming(1, 10, true); },
            [&] { return gridModel.selectionCount() > 0; });
    command("edit/color/primary", "Subtitle Edit Box", [&] { editBoxVM.insertColorTag(0); },
            [&] { return gridModel.selectionCount() > 0; });
    command("edit/color/secondary", "Subtitle Edit Box", [&] { editBoxVM.insertColorTag(1); },
            [&] { return gridModel.selectionCount() > 0; });
    command("edit/color/outline", "Subtitle Edit Box", [&] { editBoxVM.insertColorTag(2); },
            [&] { return gridModel.selectionCount() > 0; });
    command("edit/color/shadow", "Subtitle Edit Box", [&] { editBoxVM.insertColorTag(3); },
            [&] { return gridModel.selectionCount() > 0; });
    command("audio/go_to", "Audio", [&] { audioVM.centerOnActiveLine(); }, [&] { return audioVM.hasAudio(); });
    command("audio/scroll/left", "Audio", [&] { audioVM.scrollByMs(-audioVM.visibleMs() / 2); }, [&] { return audioVM.hasAudio(); });
    command("audio/scroll/right", "Audio", [&] { audioVM.scrollByMs(audioVM.visibleMs() / 2); }, [&] { return audioVM.hasAudio(); });
    command("app/toggle/global_hotkeys", "Audio", [&] { preferencesVM.setOption(medusaKey(), !preferencesVM.option(medusaKey()).toBool()); });
