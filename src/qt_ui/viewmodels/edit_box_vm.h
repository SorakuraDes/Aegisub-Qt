#pragma once

// agi::signal (via ass_file.h) has members named `slots`; keep this before any
// Qt header for the same reason ass_file.h is included first in the .cpp.
#include <libaegisub/signal.h>

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <utility>

class AssDialogue;
class AssFile;
class StylesViewModel;
class SubtitleGridModel;
class UndoManager;
class VideoViewModel;

/// View model for the edit box at the bottom of the window.
///
/// Reads/writes the AssDialogue selected in SubtitleGridModel. Every write goes
/// through AssFile::Commit so that the UndoManager records it; consecutive
/// edits of the same field on the same line reuse one commit id and therefore
/// collapse into a single undo step.
class EditBoxViewModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QString startTime READ startTime WRITE setStartTime NOTIFY startTimeChanged)
    Q_PROPERTY(QString endTime READ endTime WRITE setEndTime NOTIFY endTimeChanged)
    Q_PROPERTY(QString duration READ duration WRITE setDuration NOTIFY durationChanged)
    Q_PROPERTY(bool spellTemplateLine READ spellTemplateLine NOTIFY spellTemplateLineChanged)
    Q_PROPERTY(bool comment READ comment WRITE setComment NOTIFY commentChanged)
    Q_PROPERTY(int layer READ layer WRITE setLayer NOTIFY layerChanged)
    Q_PROPERTY(QString style READ style WRITE setStyle NOTIFY styleChanged)
    Q_PROPERTY(QString actor READ actor WRITE setActor NOTIFY actorChanged)
    Q_PROPERTY(QString effect READ effect WRITE setEffect NOTIFY effectChanged)
    /// Per-line margins (0 = use the style value). Clamped to 0..9999.
    Q_PROPERTY(int marginL READ marginL WRITE setMarginL NOTIFY marginLChanged)
    Q_PROPERTY(int marginR READ marginR WRITE setMarginR NOTIFY marginRChanged)
    Q_PROPERTY(int marginV READ marginV WRITE setMarginV NOTIFY marginVChanged)
    /// Edit the times as frame numbers instead of ASS timestamps. Only valid
    /// while the video (or an external timecodes file) provides a timebase.
    Q_PROPERTY(bool byFrame READ byFrame WRITE setByFrame NOTIFY byFrameChanged)
    Q_PROPERTY(bool frameModeAvailable READ frameModeAvailable
                   NOTIFY frameModeAvailableChanged)
    /// The active line's text when it became active. It does not change while
    /// the body is edited, so it can be used as a translation reference.
    Q_PROPERTY(QString originalText READ originalText NOTIFY originalTextChanged)
    Q_PROPERTY(bool showOriginal READ showOriginal WRITE setShowOriginal
                   NOTIFY showOriginalChanged)
    /// True when more than one line is selected and the field differs between
    /// them (the corresponding editor shows a "<multiple>" placeholder).
    Q_PROPERTY(bool styleMixed READ styleMixed NOTIFY mixChanged)
    Q_PROPERTY(bool actorMixed READ actorMixed NOTIFY mixChanged)
    Q_PROPERTY(bool effectMixed READ effectMixed NOTIFY mixChanged)
    Q_PROPERTY(bool layerMixed READ layerMixed NOTIFY mixChanged)
    Q_PROPERTY(bool marginLMixed READ marginLMixed NOTIFY mixChanged)
    Q_PROPERTY(bool marginRMixed READ marginRMixed NOTIFY mixChanged)
    Q_PROPERTY(bool marginVMixed READ marginVMixed NOTIFY mixChanged)
    /// Style names of the current file (never empty; falls back to "Default").
    Q_PROPERTY(QStringList availableStyles READ availableStyles NOTIFY availableStylesChanged)
    /// Cursor position (UTF-16 code units) of the body editor. EditBox.qml
    /// keeps this up to date so hotkey commands can insert tags at the caret.
    Q_PROPERTY(int editorCursorPosition READ editorCursorPosition WRITE
                   setEditorCursorPosition NOTIFY editorCursorPositionChanged)
    Q_PROPERTY(int editorSelectionStart READ editorSelectionStart NOTIFY editorSelectionChanged)
    Q_PROPERTY(int editorSelectionEnd READ editorSelectionEnd NOTIFY editorSelectionChanged)
    Q_PROPERTY(int formattingRevision READ formattingRevision NOTIFY formattingStateChanged)
    Q_PROPERTY(bool callTipsEnabled READ callTipsEnabled NOTIFY callTipsEnabledChanged)
    Q_PROPERTY(bool timeEditOverwrite READ timeEditOverwrite NOTIFY timeEditOverwriteChanged)

public:
    EditBoxViewModel(SubtitleGridModel *model, AssFile *file, UndoManager *undoManager,
                     QObject *parent = nullptr);

    QString text() const;
    Q_INVOKABLE int longestVisibleLineLength(const QString &value) const;
    void setText(const QString &value);

    QString startTime() const;
    void setStartTime(const QString &value);

    QString endTime() const;
    void setEndTime(const QString &value);

    /// End - Start, formatted like the time fields (clamped at zero).
    QString duration() const;
    void setDuration(const QString &value);

    bool comment() const;
    bool spellTemplateLine() const;
    Q_INVOKABLE bool replaceSpelling(int start, int length, const QString &word,
                                     const QString &replacement);
    Q_INVOKABLE void splitAtCursor(int position, int timing);
    void setComment(bool value);

    int layer() const;
    void setLayer(int value);

    QString style() const;
    void setStyle(const QString &value);

    QString actor() const;
    void setActor(const QString &value);

    QString effect() const;
    void setEffect(const QString &value);

    int marginL() const;
    void setMarginL(int value);
    int marginR() const;
    void setMarginR(int value);
    int marginV() const;
    void setMarginV(int value);

    bool byFrame() const { return by_frame_; }
    void setByFrame(bool value);
    bool frameModeAvailable() const;

    QString originalText() const { return original_text_; }
    bool showOriginal() const { return show_original_; }
    void setShowOriginal(bool value);

    bool styleMixed() const;
    bool actorMixed() const;
    bool effectMixed() const;
    bool layerMixed() const;
    bool marginLMixed() const;
    bool marginRMixed() const;
    bool marginVMixed() const;

    /// Open the styles manager on the active line's style.
    Q_INVOKABLE void editActiveStyle();

    /// Wired from main.cpp once the media/style view models exist.
    void setVideoViewModel(VideoViewModel *video);
    void setStylesViewModel(StylesViewModel *styles) { styles_vm_ = styles; }
    /// New/Open replaced the document: recapture the original text.
    void handleDocumentReload();

    QStringList availableStyles() const;
    int editorCursorPosition() const { return editor_cursor_position_; }
    int editorCursorByteOffset() const;
    int editorSelectionStart() const { return editor_selection_start_; }
    int editorSelectionEnd() const { return editor_selection_end_; }
    std::pair<int, int> editorSelectionByteRange() const;
    void setEditorCursorPosition(int position);
    Q_INVOKABLE void setEditorSelection(int start, int end);
    void setAutomationTextSelection(int anchorByte, int cursorByte);
    /// Insert or update a colour override tag at the body caret:
    /// 0 = \1c/\c, 1 = \2c, 2 = \3c, 3 = \4c. The colour is the line style's
    /// effective colour and the edit is one COMMIT_DIAG_TEXT undo step.
    Q_INVOKABLE void insertColorTag(int kind);
    int formattingRevision() const { return formatting_revision_; }
    Q_INVOKABLE QVariantMap formattingStateAt(int selStart) const;
    Q_INVOKABLE bool toggleFormattingTag(const QString &tag, int selStart, int selEnd);
    Q_INVOKABLE bool applyFontTags(const QString &fontName, int fontSize, int selStart, int selEnd);
    Q_INVOKABLE bool setColorTag(int kind, const QString &hex, int opacity, int selStart, int selEnd);

    /// Move to the next line, creating one after the current line when the
    /// active line is the last one (keeps the typing flow going).
    Q_INVOKABLE void commitAndNextLine();
    Q_INVOKABLE QVariantMap calltipAt(const QString &text, int cursorPosition) const;
    Q_INVOKABLE QString normalizeTimeText(const QString &value) const;
    Q_INVOKABLE QString parsePasteTime(const QString &raw) const;
    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE void setClipboardText(const QString &text) const;
    bool callTipsEnabled() const { return call_tips_enabled_; }
    bool timeEditOverwrite() const { return time_edit_overwrite_; }

    /// Enter / Shift+Enter from the body editor.
    ///
    /// The body is a TextArea, which consumes Return itself, so QML `Keys`
    /// handlers never see it; main.cpp's key filter forwards the key here.
    /// Shift+Enter asks QML to insert a literal "\N"; plain Enter commits and
    /// moves on.
    void handleEnterKey(bool shift);

signals:
    void textChanged();
    void startTimeChanged();
    void endTimeChanged();
    void durationChanged();
    void commentChanged();
    void spellTemplateLineChanged();
    void layerChanged();
    void styleChanged();
    void actorChanged();
    void effectChanged();
    void marginLChanged();
    void marginRChanged();
    void marginVChanged();
    void byFrameChanged();
    void frameModeAvailableChanged();
    void originalTextChanged();
    void showOriginalChanged();
    void mixChanged();
    /// EditBox.qml asks Main.qml to show the styles manager for `styleName`.
    void styleEditorRequested(const QString &styleName);
    void availableStylesChanged();
    void editorCursorPositionChanged();
    void editorSelectionChanged();
    void callTipsEnabledChanged();
    void timeEditOverwriteChanged();
    /// The colour tag edit wrote `text`; the body editor should reload it and
    /// put the caret at `cursorPosition` (UTF-16 code units).
    void colorTagInserted(const QString &text, int cursorPosition);
    void formattingStateChanged();
    void textFormattingApplied(const QString &text, int selStart, int selEnd);
    void textSelectionRequested(int anchor, int cursor);

    /// Emitted when the active line changed behind this view model's back
    /// (undo/redo or a commit from another editor). The QML edit box reloads
    /// its fields; self-commits deliberately do not, so the cursor never jumps
    /// while the user is typing.
    void externalReload();
    /// Shift+Enter: insert a literal "\N" at the cursor (QML owns the TextArea).
    void lineBreakRequested();
    /// Plain Enter: take focus back and select the (new) active line's text.
    void bodyEditorFocusRequested();

private:
    AssDialogue *active() const;
    void reload();
    void resetCoalescing();
    /// Frame <-> time conversion through the effective (external timecodes or
    /// provider) timebase. `end` selects the agi::vfr::END semantics.
    int frameForTime(int ms, bool end) const;
    int timeForFrame(int frame, bool end) const;
    void refreshFrameModeAvailability();
    void emitTimeFieldsChanged();
    /// Capture the active line's text as `originalText`; `force` is used when a
    /// new document replaced the old one.
    void captureOriginalText(bool force);
    /// Update one margin on every metadata target and commit once.
    void applyMargin(int index, int value, int field_key, const QString &description);
    /// Commit an edit of `line`. `field_key` keeps the coalescing groups of
    /// different metadata fields apart (they all share COMMIT_DIAG_META).
    /// `line` is the single line the commit refers to, or nullptr for a batch
    /// edit of all selected rows.
    void commitEdit(const QString &description, int type, AssDialogue *line, int field_key);
    /// Rows a metadata edit applies to: every selected row when more than one
    /// is selected, otherwise just the active line.
    QList<AssDialogue *> metadataTargets() const;
    /// Commit a metadata edit for `targets` with a single AssFile::Commit.
    void commitMetadata(const QString &description, int field_key,
                        const QList<AssDialogue *> &targets);
    void refreshAvailableStyles();

    /// AssFile::AnnounceCommit slot: an external commit changed the file.
    void onFileCommitted(int type, const AssDialogue *single_line);
    /// UndoManager::restored slot: a snapshot was swapped into the file.
    void onRestored();
    /// Deferred part of onRestored(): runs after the grid rebuilt its rows.
    void refreshAfterExternalChange();

    SubtitleGridModel *model_;
    AssFile *file_;
    UndoManager *undo_manager_;

    /// Single-shot timer that closes the coalescing window for typing.
    QTimer coalesce_timer_;
    /// Commit id to amend on the next commit, or -1 to start a new undo step.
    int commit_id_ = -1;
    int last_type_ = 0;
    int last_row_ = -1;
    int last_field_ = 0;
    /// True while this view model is inside its own AssFile::Commit call.
    bool in_self_commit_ = false;
    /// Initial {Start, End} ms captured per line during a continuous time-field
    /// edit so intermediate keystrokes do not permanently clamp the opposite end.
    QHash<AssDialogue *, std::pair<int, int>> initial_times_;

    QStringList available_styles_;
    int editor_cursor_position_ = 0;
    int editor_selection_start_ = 0;
    int editor_selection_end_ = 0;
    int formatting_revision_ = 0;

    VideoViewModel *video_vm_ = nullptr;
    StylesViewModel *styles_vm_ = nullptr;
    bool by_frame_ = false;
    bool frame_mode_available_ = false;
    QString original_text_;
    int original_line_id_ = -1;
    bool show_original_ = false;
    bool call_tips_enabled_ = false;
    bool time_edit_overwrite_ = true;

    agi::signal::Connection commit_connection_;
    agi::signal::Connection call_tips_connection_;
    agi::signal::Connection time_insert_connection_;
};
