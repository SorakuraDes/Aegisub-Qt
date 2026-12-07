#pragma once

// agi::signal (pulled in by ass_karaoke.h) has a member named `slots`, which
// Qt's `#define slots` would mangle; parse libaegisub before any Qt header.
#include <libaegisub/signal.h>

#include <QObject>
#include <QString>
#include <QVariantList>

#include <memory>
#include <vector>

class AssDialogue;
class AssFile;
class AssKaraoke;
class AudioViewModel;
class SubtitleGridModel;
class UndoManager;

/// View model for the Stage 19B karaoke timing workflow.
///
/// It owns the original wx-free AssKaraoke parser (compiled into ass_qt_core) and
/// exposes three things to QML:
///
///  * the pending split draft (the split/join bar), with accept/cancel and the
///    \k / \kf / \ko tag switch;
///  * the parsed syllables and their timing boundaries, edited by the waveform
///    and committed through the normal AssFile::Commit bus;
///  * syllable audition through AudioViewModel.
///
/// A split/join edit is never written to the document until it is accepted; an
/// internal-boundary drag stays in this draft as well and is committed on mouse
/// release (one gesture = one undo step). Disabling karaoke mode drops the draft
/// and reparses the active line, so the normal dialogue timing path is exactly
/// the one that was there before.
class KaraokeViewModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool karaokeMode READ karaokeMode WRITE setKaraokeMode NOTIFY karaokeModeChanged)
    Q_PROPERTY(bool splitMode READ splitMode NOTIFY splitChanged)
    Q_PROPERTY(bool hasPendingSplit READ hasPendingSplit NOTIFY splitChanged)
    Q_PROPERTY(bool canCancelSplit READ canCancelSplit NOTIFY splitChanged)
    Q_PROPERTY(bool hasPendingTiming READ hasPendingTiming NOTIFY pendingChanged)
    Q_PROPERTY(int tagType READ tagType WRITE setTagType NOTIFY tagTypeChanged)
    Q_PROPERTY(int activeSyllableIndex READ activeSyllableIndex NOTIFY activeSyllableChanged)
    Q_PROPERTY(int syllableCount READ syllableCount NOTIFY syllablesChanged)
    Q_PROPERTY(QVariantList syllables READ syllables NOTIFY syllablesChanged)
    Q_PROPERTY(QString fontFace READ fontFace NOTIFY fontChanged)
    Q_PROPERTY(int fontSize READ fontSize NOTIFY fontChanged)

public:
    /// C++ mirror of one parsed syllable, used by AudioWaveformItem so painting
    /// does not have to unpack the QVariantList on every frame.
    struct SyllableInfo {
        int start_ms = 0;
        int duration_ms = 0;
        int utf8_start = 0;
        int byte_length = 0;
    };

    KaraokeViewModel(AssFile *file, SubtitleGridModel *gridModel, AudioViewModel *audioVM,
                     UndoManager *undoManager, QObject *parent = nullptr);
    ~KaraokeViewModel() override;

    bool karaokeMode() const { return karaoke_mode_; }
    bool splitMode() const { return hasPendingSplit(); }
    bool hasPendingSplit() const { return auto_split_pending_ || user_split_changed_; }
    bool canCancelSplit() const { return user_split_changed_ || timing_dirty_; }
    bool hasPendingTiming() const { return timing_dirty_; }
    int tagType() const { return tag_type_; }
    int activeSyllableIndex() const { return active_syllable_; }
    int syllableCount() const { return int(syllable_infos_.size()); }
    QVariantList syllables() const { return syllables_; }
    QString fontFace() const { return font_face_; }
    int fontSize() const { return font_size_; }

    std::vector<SyllableInfo> const &syllableInfos() const { return syllable_infos_; }

    /// Enter/leave karaoke mode. Leaving reparses the line and discards any
    /// uncommitted split or timing draft without creating an undo step.
    void setKaraokeMode(bool enabled);
    /// Change \k / \kf / \ko (0/1/2). Like the original AudioKaraoke, this
    /// accepts the pending split and commits COMMIT_DIAG_TEXT immediately.
    void setTagType(int type);

    // ---- Split/join draft ------------------------------------------------
    /// Split `syllableIndex` before the UTF-16 character position
    /// `utf16CharPos`. The position is snapped to the nearest grapheme boundary
    /// and then converted to a UTF-8 byte offset, so a multi-byte character or a
    /// base-character + combining-mark cluster is never cut in half.
    Q_INVOKABLE bool splitSyllableAtChar(int syllableIndex, int utf16CharPos);
    /// Merge the syllables on both sides of `boundaryIndex` (0 = between the
    /// first and second syllable).
    Q_INVOKABLE bool joinSyllable(int boundaryIndex);
    /// Write the pending split draft and commit COMMIT_DIAG_TEXT (one undo).
    Q_INVOKABLE bool acceptSplit();
    /// Discard the draft, reparse the active line and keep it unmodified.
    Q_INVOKABLE bool cancelSplit();

    // ---- Timing ----------------------------------------------------------
    /// Preview an internal-boundary move. `boundaryIndex` is 0-based and names
    /// the line between syllable `boundaryIndex` and `boundaryIndex + 1`; the
    /// value is clamped between the adjacent syllables and rounded to 10 ms.
    /// With `shiftFollowing` the later boundaries move by the same delta.
    /// Nothing is written to the document here.
    Q_INVOKABLE bool moveBoundary(int boundaryIndex, int newTimeMs, bool shiftFollowing);
    /// Commit the current timing draft (Enter/G). A pure split draft is left
    /// pending: this deliberately does not accept splits behind the user's back.
    Q_INVOKABLE bool commitTiming();
    /// Advance to the next line in karaoke mode (AudioTimingControllerKaraoke::Next).
    /// Unlike dialogue mode, karaoke timing does not create a new line at EOF.
    Q_INVOKABLE void advanceToNextLine();
    /// End any coalesced auto-commit drag gesture so the next drag creates a
    /// distinct undo step.
    Q_INVOKABLE void finishAutoCommitGesture();

    // ---- Selection and audition -----------------------------------------
    Q_INVOKABLE void selectSyllable(int index);
    Q_INVOKABLE bool playSyllable(int index);
    Q_INVOKABLE bool selectAndPlaySyllable(int index);
    Q_INVOKABLE void prevSyllable();
    Q_INVOKABLE void nextSyllable();

    /// New/Open replaced the document: reparse the active line if the karaoke
    /// bar is open. The main window wires DocumentViewModel::documentReloaded
    /// to this entry point (same pattern as AudioViewModel).
    Q_INVOKABLE void handleDocumentReload();

signals:
    void karaokeModeChanged();
    void splitChanged();
    void pendingChanged();
    void tagTypeChanged();
    void activeSyllableChanged();
    void syllablesChanged();
    void fontChanged();

private:
    AssDialogue *activeDialogue() const;
    void reloadActiveLine();
    void rebuildSyllables();
    /// Write the draft text and commit it. Returns false (and commits nothing)
    /// when there is no line or the draft already matches the line.
    bool commitDraft(const char *description);
    void setActiveSyllable(int index);
    void updateFontFromOptions();
    void onFileCommitted(int type, const AssDialogue *line);
    void onRestored();
    void onActiveRowChanged();

    AssFile *file_;
    SubtitleGridModel *grid_model_;
    AudioViewModel *audio_vm_;
    std::unique_ptr<AssKaraoke> karaoke_;

    bool karaoke_mode_ = false;
    bool auto_split_pending_ = false;
    bool user_split_changed_ = false;
    bool timing_dirty_ = false;
    bool committing_ = false;
    int auto_commit_id_ = -1;
    int active_syllable_ = -1;
    int tag_type_ = 0;

    QString font_face_ = QStringLiteral("Verdana");
    int font_size_ = 9;

    QVariantList syllables_;
    std::vector<SyllableInfo> syllable_infos_;

    agi::signal::Connection commit_connection_;
    agi::signal::Connection font_face_connection_;
    agi::signal::Connection font_size_connection_;
};
