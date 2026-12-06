// ass_file.h and options.h first: agi::signal has a member named `slots`,
// which Qt's macros would mangle if a Qt header were parsed first.
#include "../../ass_file.h"
#include "../../options.h"

#include "kanji_timer_vm.h"

#include "../../ass_dialogue.h"
#include "../aegisub_core.h"
#include "../commit_bridge.h"

#include <libaegisub/karaoke_matcher.h>

#include <QVariantMap>

#include <algorithm>
#include <iterator>

namespace {
constexpr auto kInterpolationOption = "Tool/Kanji Timer/Interpolation";

std::string toUtf8StdString(const QString &value) {
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), size_t(bytes.size()));
}
} // namespace

KanjiTimerViewModel::KanjiTimerViewModel(AssFile *file, QObject *parent)
: QObject(parent)
, file_(file)
{
    loadInterpolationOption();
    refreshStyles();
    setInputData(nullptr, nullptr);
    if (file_) {
        commit_connection_ = file_->AddCommitListener([this](int type, const AssDialogue *) {
            if (type & AssFile::COMMIT_STYLES)
                refreshStyles();
            if (type & AssFile::COMMIT_DIAG_ADDREM) {
                // Keep pointers safe if lines were added or removed outside the dialog.
                if (activePair() || !pending_changes_.empty())
                    reset();
            }
        });
    }
}

void KanjiTimerViewModel::refreshStyles() {
    QStringList next;
    if (file_) {
        for (auto const &style : file_->GetStyles())
            next.append(QString::fromStdString(style));
    }
    if (next != styles_) {
        styles_ = next;
        emit stylesChanged();
    }

    bool selectionChanged = false;
    if (!source_style_.isEmpty() && !styles_.contains(source_style_)) {
        source_style_.clear();
        selectionChanged = true;
    }
    if (!dest_style_.isEmpty() && !styles_.contains(dest_style_)) {
        dest_style_.clear();
        selectionChanged = true;
    }
    if (selectionChanged)
        emit styleSelectionChanged();
}

void KanjiTimerViewModel::loadInterpolationOption() {
    if (!config::opt)
        return;
    const bool value = OPT_GET(kInterpolationOption)->GetBool();
    if (interpolate_ != value) {
        interpolate_ = value;
        emit interpolateChanged();
    }
}

void KanjiTimerViewModel::saveInterpolationOption() const {
    if (!config::opt)
        return;
    if (OPT_GET(kInterpolationOption)->GetBool() != interpolate_) {
        OPT_SET(kInterpolationOption)->SetBool(interpolate_);
        aegisub_qt::FlushOptions();
    }
}

void KanjiTimerViewModel::setSourceStyle(const QString &style) {
    if (source_style_ == style)
        return;
    source_style_ = style;
    emit styleSelectionChanged();
}

void KanjiTimerViewModel::setDestStyle(const QString &style) {
    if (dest_style_ == style)
        return;
    dest_style_ = style;
    emit styleSelectionChanged();
}

void KanjiTimerViewModel::setInterpolate(bool enabled) {
    if (interpolate_ == enabled)
        return;
    interpolate_ = enabled;
    saveInterpolationOption();
    emit interpolateChanged();
    if (interpolate_ && activePair()) {
        tryAutoMatch();
        rebuildMatchModel();
    }
}

void KanjiTimerViewModel::setStatusMessage(const QString &message) {
    if (status_message_ == message)
        return;
    status_message_ = message;
    emit statusMessageChanged();
}

int KanjiTimerViewModel::currentSourceRow() const {
    return rowIndexOf(current_source_);
}

int KanjiTimerViewModel::currentDestRow() const {
    return rowIndexOf(current_dest_);
}

int KanjiTimerViewModel::rowIndexOf(const AssDialogue *line) const {
    if (!file_ || !line)
        return -1;
    int row = 0;
    for (auto const &entry : file_->Events) {
        if (&entry == line)
            return row;
        ++row;
    }
    return -1;
}

QString KanjiTimerViewModel::previewOutputLine() const {
    return QString::fromStdString(buildOutputLine());
}

void KanjiTimerViewModel::open() {
    loadInterpolationOption();
    refreshStyles();
    reset();
}

void KanjiTimerViewModel::reset() {
    pending_changes_.clear();
    history_.clear();
    current_source_ = nullptr;
    current_dest_ = nullptr;
    setStatusMessage(QString());
    setInputData(nullptr, nullptr);
    emit pairChanged();
}

AssDialogue *KanjiTimerViewModel::findFirstStyleMatch(const std::string &style) const {
    if (!file_ || style.empty())
        return nullptr;
    for (auto &line : file_->Events) {
        if (line.Style == style && !line.Text.get().empty())
            return &line;
    }
    return nullptr;
}

AssDialogue *KanjiTimerViewModel::findNextStyleMatch(AssDialogue *searchFrom,
                                                     const std::string &style) const {
    if (!file_ || !searchFrom)
        return nullptr;
    auto it = file_->iterator_to(*searchFrom);
    ++it;
    for (; it != file_->Events.end(); ++it) {
        if (it->Style == style && !it->Text.get().empty())
            return &*it;
    }
    return nullptr;
}

AssDialogue *KanjiTimerViewModel::findPrevStyleMatch(AssDialogue *searchFrom,
                                                     const std::string &style) const {
    if (!file_ || !searchFrom)
        return nullptr;
    EntryList<AssDialogue>::reverse_iterator it(file_->iterator_to(*searchFrom));
    for (; it != file_->Events.rend(); ++it) {
        if (it->Style == style && !it->Text.get().empty())
            return &*it;
    }
    return nullptr;
}

void KanjiTimerViewModel::setInputData(AssDialogue *src, AssDialogue *dst) {
    matched_groups_.clear();
    unmatched_source_.clear();
    source_sel_length_ = 0;

    if (src && dst) {
        AssKaraoke kara(src);
        std::copy(kara.begin(), kara.end(), std::back_inserter(unmatched_source_));
        source_sel_length_ = unmatched_source_.empty() ? 0 : 1;
        destination_str_ = dst->GetStrippedText();
    } else {
        destination_str_.clear();
    }

    using namespace boost::locale::boundary;
    destination_ = ssegment_index(character, destination_str_.cbegin(), destination_str_.cend());
    match_begin_ = match_end_ = destination_.begin();
    if (!destination_str_.empty())
        ++match_end_;

    rebuildMatchModel();
}

void KanjiTimerViewModel::rebuildMatchModel() {
    matched_groups_qml_.clear();
    for (auto const &group : matched_groups_) {
        QString srcText;
        int durationMs = 0;
        std::string tag = "\\k";
        if (!group.src.empty()) {
            tag = group.src.front().tag_type;
            if (tag != "\\k" && tag != "\\kf" && tag != "\\ko")
                tag = "\\k";
        }
        for (auto const &syl : group.src) {
            srcText += QString::fromStdString(syl.text);
            durationMs += syl.duration;
        }
        QVariantMap item;
        item.insert(QStringLiteral("srcText"), srcText);
        item.insert(QStringLiteral("dstText"), QString::fromStdString(group.dst));
        item.insert(QStringLiteral("durationCs"), (durationMs + 5) / 10);
        item.insert(QStringLiteral("tagType"), QString::fromStdString(tag));
        matched_groups_qml_.append(item);
    }

    unmatched_source_qml_.clear();
    for (auto const &syl : unmatched_source_) {
        QVariantMap item;
        item.insert(QStringLiteral("text"), QString::fromStdString(syl.text));
        item.insert(QStringLiteral("durationCs"), (syl.duration + 5) / 10);
        unmatched_source_qml_.append(item);
    }

    if (match_begin_ != match_end_) {
        const std::string sel(match_begin_->begin(),
                              match_end_ == destination_.end() ? destination_str_.cend() : match_end_->begin());
        selected_dest_text_ = QString::fromStdString(sel);
    } else {
        selected_dest_text_.clear();
    }

    if (match_end_ != destination_.end()) {
        const std::string rem(match_end_->begin(), destination_str_.cend());
        remaining_dest_text_ = QString::fromStdString(rem);
    } else {
        remaining_dest_text_.clear();
    }

    remaining_dest_count_ = int(std::distance(match_end_, destination_.end()));
    emit matchStateChanged();
}

std::string KanjiTimerViewModel::buildOutputLine() const {
    std::string res;
    for (auto const &match : matched_groups_) {
        int duration = 0;
        std::string tag = "\\k";
        if (!match.src.empty()) {
            tag = match.src.front().tag_type;
            if (tag != "\\k" && tag != "\\kf" && tag != "\\ko")
                tag = "\\k";
        }
        for (auto const &syl : match.src)
            duration += syl.duration;
        res += "{" + tag + std::to_string((duration + 5) / 10) + "}" + match.dst;
    }
    return res;
}

void KanjiTimerViewModel::tryAutoMatch() {
    if (interpolate_ && activePair())
        autoMatchJapanese();
}

void KanjiTimerViewModel::autoMatchJapanese() {
    if (!current_source_ || !current_dest_)
        return;

    std::vector<std::string> source;
    source.reserve(unmatched_source_.size());
    for (auto const &syl : unmatched_source_)
        source.emplace_back(syl.text);

    const std::string remaining = match_begin_ == destination_.end()
        ? std::string()
        : std::string(match_begin_->begin(), destination_str_.cend());
    const auto result = agi::auto_match_karaoke(source, remaining);
    source_sel_length_ = std::min(result.source_length, unmatched_source_.size());
    match_end_ = match_begin_;
    for (size_t i = 0; i < result.destination_length && match_end_ != destination_.end(); ++i)
        ++match_end_;
}

void KanjiTimerViewModel::resetForNewLine(bool notifyInvalid) {
    if (!current_source_ || !current_dest_) {
        current_source_ = nullptr;
        current_dest_ = nullptr;
        setInputData(nullptr, nullptr);
        if (notifyInvalid)
            setStatusMessage(QStringLiteral("No more matching lines."));
        emit pairChanged();
        return;
    }

    setStatusMessage(QString());
    setInputData(current_source_, current_dest_);
    tryAutoMatch();
    rebuildMatchModel();
    emit pairChanged();
    emit pairReset();
}

bool KanjiTimerViewModel::start() {
    if (source_style_.isEmpty() || dest_style_.isEmpty()) {
        setStatusMessage(QStringLiteral("Select source and destination styles first."));
        return false;
    }
    if (source_style_ == dest_style_) {
        setStatusMessage(QStringLiteral("The source and destination styles must be different."));
        return false;
    }

    pending_changes_.clear();
    history_.clear();
    const std::string srcStyle = toUtf8StdString(source_style_);
    const std::string dstStyle = toUtf8StdString(dest_style_);
    current_source_ = findFirstStyleMatch(srcStyle);
    current_dest_ = findFirstStyleMatch(dstStyle);
    if (!current_source_ || !current_dest_) {
        current_source_ = nullptr;
        current_dest_ = nullptr;
        setInputData(nullptr, nullptr);
        setStatusMessage(QStringLiteral("No matching line pairs found."));
        emit pairChanged();
        return false;
    }

    resetForNewLine(false);
    return true;
}

bool KanjiTimerViewModel::link() {
    if (!activePair())
        return false;
    if (source_sel_length_ == 0 && match_begin_ == match_end_)
        return false;

    MatchGroup match;
    const size_t count = std::min(source_sel_length_, unmatched_source_.size());
    std::copy(unmatched_source_.begin(), unmatched_source_.begin() + ptrdiff_t(count),
              std::back_inserter(match.src));
    unmatched_source_.erase(unmatched_source_.begin(), unmatched_source_.begin() + ptrdiff_t(count));
    source_sel_length_ = 0;

    if (match_begin_ != match_end_) {
        match.dst = std::string(match_begin_->begin(),
                                match_end_ == destination_.end() ? destination_str_.cend() : match_end_->begin());
        match_begin_ = match_end_;
    }

    matched_groups_.emplace_back(std::move(match));
    source_sel_length_ = std::min<size_t>(1, unmatched_source_.size());
    if (match_end_ != destination_.end())
        ++match_end_;

    tryAutoMatch();
    setStatusMessage(QString());
    rebuildMatchModel();
    return true;
}

bool KanjiTimerViewModel::unlink() {
    if (!activePair() || matched_groups_.empty())
        return false;

    MatchGroup &group = matched_groups_.back();
    source_sel_length_ = group.src.size();
    std::copy(group.src.rbegin(), group.src.rend(), std::front_inserter(unmatched_source_));
    group.src.clear();

    match_end_ = match_begin_;
    for (size_t size = group.dst.size(); size > 0 && match_begin_ != destination_.begin(); ) {
        --match_begin_;
        size -= std::min(size, size_t(match_begin_->length()));
    }

    matched_groups_.pop_back();
    setStatusMessage(QString());
    rebuildMatchModel();
    return true;
}

void KanjiTimerViewModel::skipSource() {
    if (!current_source_)
        return;
    history_.push_back(HistoryStep{current_source_, current_dest_, false});
    current_source_ = findNextStyleMatch(current_source_, toUtf8StdString(source_style_));
    resetForNewLine(true);
}

void KanjiTimerViewModel::skipDest() {
    if (!current_dest_)
        return;
    history_.push_back(HistoryStep{current_source_, current_dest_, false});
    current_dest_ = findNextStyleMatch(current_dest_, toUtf8StdString(dest_style_));
    resetForNewLine(true);
}

bool KanjiTimerViewModel::goBack() {
    if (!history_.empty()) {
        const HistoryStep prev = history_.back();
        history_.pop_back();
        if (prev.pushed_change && !pending_changes_.empty())
            pending_changes_.pop_back();
        current_source_ = prev.src;
        current_dest_ = prev.dst;
        resetForNewLine(false);
        return true;
    }

    if (!current_source_ && !current_dest_)
        return false;

    AssDialogue *prevSrc = findPrevStyleMatch(current_source_, toUtf8StdString(source_style_));
    AssDialogue *prevDst = findPrevStyleMatch(current_dest_, toUtf8StdString(dest_style_));
    if (!prevSrc || !prevDst)
        return false;
    if (!pending_changes_.empty())
        pending_changes_.pop_back();
    current_source_ = prevSrc;
    current_dest_ = prevDst;
    resetForNewLine(false);
    return true;
}

bool KanjiTimerViewModel::acceptLine() {
    if (!activePair())
        return false;
    if (!unmatched_source_.empty()) {
        setStatusMessage(QStringLiteral("Group all of the source text."));
        return false;
    }

    history_.push_back(HistoryStep{current_source_, current_dest_, true});
    pending_changes_.emplace_back(current_dest_, buildOutputLine());

    current_source_ = findNextStyleMatch(current_source_, toUtf8StdString(source_style_));
    current_dest_ = findNextStyleMatch(current_dest_, toUtf8StdString(dest_style_));
    resetForNewLine(false);
    return true;
}

bool KanjiTimerViewModel::apply() {
    saveInterpolationOption();
    if (!file_ || pending_changes_.empty()) {
        reset();
        return false;
    }

    for (auto const &entry : pending_changes_) {
        if (entry.first)
            entry.first->Text = entry.second;
    }
    aegisub_qt::commit(file_, "kanji timing", AssFile::COMMIT_DIAG_TEXT);
    reset();
    return true;
}

void KanjiTimerViewModel::cancel() {
    saveInterpolationOption();
    reset();
}

void KanjiTimerViewModel::increaseSourceMatch() {
    if (!activePair())
        return;
    const size_t next = std::min(source_sel_length_ + 1, unmatched_source_.size());
    if (next == source_sel_length_)
        return;
    source_sel_length_ = next;
    rebuildMatchModel();
}

void KanjiTimerViewModel::decreaseSourceMatch() {
    if (!activePair())
        return;
    const size_t next = std::max<size_t>(source_sel_length_, 1) - 1;
    if (next == source_sel_length_)
        return;
    source_sel_length_ = next;
    rebuildMatchModel();
}

void KanjiTimerViewModel::increaseDestMatch() {
    if (!activePair() || match_end_ == destination_.end())
        return;
    ++match_end_;
    rebuildMatchModel();
}

void KanjiTimerViewModel::decreaseDestMatch() {
    if (!activePair() || match_end_ == match_begin_)
        return;
    --match_end_;
    rebuildMatchModel();
}
