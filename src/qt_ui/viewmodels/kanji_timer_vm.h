#pragma once

// agi::signal has members named `slots`, which Qt's macros would mangle;
// keep libaegisub headers before Qt headers in implementation files.
#include <libaegisub/signal.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <boost/locale/boundary.hpp>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#include "../../ass_karaoke.h"

class AssDialogue;
class AssFile;

/// View model for the Stage 37 Kanji Timer dialog (`tool/time/kanji`).
///
/// Mirrors the original `DialogKanjiTimer` + `KaraokeLineMatchDisplay`
/// contract: pairs lines by Source/Destination style, splits source syllables
/// via `AssKaraoke` and destination text into Unicode grapheme clusters,
/// auto-matches via `agi::auto_match_karaoke`, supports interactive
/// grouping/linking/unlinking/skipping/going back, preserves `\k`/`\kf`/`\ko`
/// tag types and destination line styles, and applies all accepted lines in a
/// single `AssFile::Commit` batch for single-step Undo.
class KanjiTimerViewModel final : public QObject {
    Q_OBJECT

    Q_PROPERTY(QStringList styles READ styles NOTIFY stylesChanged)
    Q_PROPERTY(QString sourceStyle READ sourceStyle WRITE setSourceStyle NOTIFY styleSelectionChanged)
    Q_PROPERTY(QString destStyle READ destStyle WRITE setDestStyle NOTIFY styleSelectionChanged)
    Q_PROPERTY(bool interpolate READ interpolate WRITE setInterpolate NOTIFY interpolateChanged)
    Q_PROPERTY(bool activePair READ activePair NOTIFY pairChanged)
    Q_PROPERTY(int currentSourceRow READ currentSourceRow NOTIFY pairChanged)
    Q_PROPERTY(int currentDestRow READ currentDestRow NOTIFY pairChanged)
    Q_PROPERTY(QVariantList matchedGroups READ matchedGroups NOTIFY matchStateChanged)
    Q_PROPERTY(QVariantList unmatchedSource READ unmatchedSource NOTIFY matchStateChanged)
    Q_PROPERTY(int sourceSelLength READ sourceSelLength NOTIFY matchStateChanged)
    Q_PROPERTY(QString selectedDestText READ selectedDestText NOTIFY matchStateChanged)
    Q_PROPERTY(QString remainingDestText READ remainingDestText NOTIFY matchStateChanged)
    Q_PROPERTY(int remainingSourceCount READ remainingSourceCount NOTIFY matchStateChanged)
    Q_PROPERTY(int remainingDestCount READ remainingDestCount NOTIFY matchStateChanged)
    Q_PROPERTY(int queuedLineCount READ queuedLineCount NOTIFY pairChanged)
    Q_PROPERTY(QString previewOutputLine READ previewOutputLine NOTIFY matchStateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)

public:
    explicit KanjiTimerViewModel(AssFile *file, QObject *parent = nullptr);

    QStringList styles() const { return styles_; }
    QString sourceStyle() const { return source_style_; }
    void setSourceStyle(const QString &style);
    QString destStyle() const { return dest_style_; }
    void setDestStyle(const QString &style);
    bool interpolate() const { return interpolate_; }
    void setInterpolate(bool enabled);

    bool activePair() const { return current_source_ != nullptr && current_dest_ != nullptr; }
    int currentSourceRow() const;
    int currentDestRow() const;
    QVariantList matchedGroups() const { return matched_groups_qml_; }
    QVariantList unmatchedSource() const { return unmatched_source_qml_; }
    int sourceSelLength() const { return int(source_sel_length_); }
    QString selectedDestText() const { return selected_dest_text_; }
    QString remainingDestText() const { return remaining_dest_text_; }
    int remainingSourceCount() const { return int(unmatched_source_.size()); }
    int remainingDestCount() const { return remaining_dest_count_; }
    int queuedLineCount() const { return int(pending_changes_.size()); }
    QString previewOutputLine() const;
    QString statusMessage() const { return status_message_; }

    Q_INVOKABLE void open();
    Q_INVOKABLE void reset();
    Q_INVOKABLE bool start();
    Q_INVOKABLE bool link();
    Q_INVOKABLE bool unlink();
    Q_INVOKABLE void skipSource();
    Q_INVOKABLE void skipDest();
    Q_INVOKABLE bool goBack();
    Q_INVOKABLE bool acceptLine();
    Q_INVOKABLE bool apply();
    Q_INVOKABLE void cancel();

    Q_INVOKABLE void increaseSourceMatch();
    Q_INVOKABLE void decreaseSourceMatch();
    Q_INVOKABLE void increaseDestMatch();
    Q_INVOKABLE void decreaseDestMatch();

signals:
    void stylesChanged();
    void styleSelectionChanged();
    void interpolateChanged();
    void pairChanged();
    void matchStateChanged();
    void statusMessageChanged();
    void pairReset();

private:
    struct MatchGroup {
        std::vector<AssKaraoke::Syllable> src;
        std::string dst;
    };

    struct HistoryStep {
        AssDialogue *src = nullptr;
        AssDialogue *dst = nullptr;
        bool pushed_change = false;
    };

    void refreshStyles();
    void loadInterpolationOption();
    void saveInterpolationOption() const;
    void setStatusMessage(const QString &message);
    void setInputData(AssDialogue *src, AssDialogue *dst);
    void resetForNewLine(bool notifyInvalid);
    void tryAutoMatch();
    void autoMatchJapanese();
    void rebuildMatchModel();
    std::string buildOutputLine() const;
    int rowIndexOf(const AssDialogue *line) const;
    AssDialogue *findFirstStyleMatch(const std::string &style) const;
    AssDialogue *findNextStyleMatch(AssDialogue *searchFrom, const std::string &style) const;
    AssDialogue *findPrevStyleMatch(AssDialogue *searchFrom, const std::string &style) const;

    AssFile *file_;
    QStringList styles_;
    QString source_style_;
    QString dest_style_;
    bool interpolate_ = true;

    AssDialogue *current_source_ = nullptr;
    AssDialogue *current_dest_ = nullptr;
    std::vector<std::pair<AssDialogue *, std::string>> pending_changes_;
    std::vector<HistoryStep> history_;

    std::vector<MatchGroup> matched_groups_;
    std::deque<AssKaraoke::Syllable> unmatched_source_;
    size_t source_sel_length_ = 0;

    std::string destination_str_;
    boost::locale::boundary::ssegment_index destination_;
    boost::locale::boundary::ssegment_index::iterator match_begin_;
    boost::locale::boundary::ssegment_index::iterator match_end_;

    QVariantList matched_groups_qml_;
    QVariantList unmatched_source_qml_;
    QString selected_dest_text_;
    QString remaining_dest_text_;
    int remaining_dest_count_ = 0;
    QString status_message_;

    agi::signal::Connection commit_connection_;
};
