// ass_file.h first: agi::signal has a member named `slots`, which Qt's macros
// would mangle if a Qt header were parsed first (see docs/qt6-frontend.md #2).
#include "ass_file.h"

#include "ass_dialogue.h"
#include "ass_karaoke.h"
#include "subtitle_grid_model.h"
#include "undo_manager.h"

#include "../../options.h"
#include "audio_vm.h"
#include "karaoke_vm.h"

#include "../aegisub_core.h"
#include "../commit_bridge.h"

#include <QString>
#include <QTextBoundaryFinder>
#include <QTimer>
#include <QVariantMap>

#include <algorithm>
#include <cstdint>
#include <string>

namespace {

int roundToCentisecond(int64_t value) {
    // ASS stores karaoke durations in centiseconds; round like the original
    // Karaoke timing controller ((new_position + 5) / 10 * 10).
    return int(((value + 5) / 10) * 10);
}

/// Nearest grapheme-cluster boundary to `utf16Pos`. QML's Text.positionAt gives
/// a UTF-16 offset which may land inside a surrogate pair or between a base
/// character and a combining mark; splitting there would corrupt the text.
int graphemeBoundary(const QString &text, int utf16Pos) {
    if (text.isEmpty())
        return 0;
    const int pos = std::clamp(utf16Pos, 0, int(text.size()));
    if (pos == 0 || pos == text.size())
        return pos;

    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
    finder.setPosition(pos);
    if (finder.isAtBoundary())
        return pos;

    const int previous = finder.toPreviousBoundary();
    const int next = finder.toNextBoundary();
    const int previousBoundary = previous < 0 ? 0 : previous;
    const int nextBoundary = next < 0 ? text.size() : next;
    // Ties go to the later boundary so "e" + combining acute splits *after*
    // the cluster instead of leaving the mark behind.
    return pos - previousBoundary < nextBoundary - pos ? previousBoundary : nextBoundary;
}

/// Byte offset in `utf8` corresponding to a UTF-16 offset. It walks complete
/// UTF-8 code points only, so the result is always a legal byte boundary even
/// when the QString view had to substitute malformed input.
size_t utf8OffsetForUtf16(const std::string &utf8, int utf16Pos) {
    size_t byte = 0;
    int units = 0;
    while (byte < utf8.size() && units < utf16Pos) {
        const auto lead = static_cast<unsigned char>(utf8[byte]);
        size_t length = 1;
        uint32_t code_point = lead;
        if ((lead & 0xE0) == 0xC0 && byte + 1 < utf8.size()) {
            length = 2;
            code_point = (uint32_t(lead & 0x1F) << 6) |
                (static_cast<unsigned char>(utf8[byte + 1]) & 0x3F);
        } else if ((lead & 0xF0) == 0xE0 && byte + 2 < utf8.size()) {
            length = 3;
            code_point = (uint32_t(lead & 0x0F) << 12) |
                (uint32_t(static_cast<unsigned char>(utf8[byte + 1]) & 0x3F) << 6) |
                (static_cast<unsigned char>(utf8[byte + 2]) & 0x3F);
        } else if ((lead & 0xF8) == 0xF0 && byte + 3 < utf8.size()) {
            length = 4;
            code_point = (uint32_t(lead & 0x07) << 18) |
                (uint32_t(static_cast<unsigned char>(utf8[byte + 1]) & 0x3F) << 12) |
                (uint32_t(static_cast<unsigned char>(utf8[byte + 2]) & 0x3F) << 6) |
                (static_cast<unsigned char>(utf8[byte + 3]) & 0x3F);
        }

        const int code_units = code_point > 0xFFFF ? 2 : 1;
        if (units + code_units > utf16Pos)
            break;
        units += code_units;
        byte += length;
    }
    return byte;
}

int tagTypeIndex(const std::string &tag) {
    if (tag == "\\kf" || tag == "\\K")
        return 1;
    if (tag == "\\ko")
        return 2;
    return 0;
}

std::string tagTypeString(int type) {
    if (type == 1)
        return "\\kf";
    if (type == 2)
        return "\\ko";
    return "\\k";
}

} // namespace

KaraokeViewModel::KaraokeViewModel(AssFile *file, SubtitleGridModel *gridModel,
                                   AudioViewModel *audioVM, UndoManager *undoManager,
                                   QObject *parent)
: QObject(parent)
, file_(file)
, grid_model_(gridModel)
, audio_vm_(audioVM)
, karaoke_(std::make_unique<AssKaraoke>())
{
    if (file_)
        commit_connection_ = file_->AddCommitListener(&KaraokeViewModel::onFileCommitted, this);
    if (grid_model_) {
        connect(grid_model_, &SubtitleGridModel::activeRowChanged,
                this, &KaraokeViewModel::onActiveRowChanged);
        connect(grid_model_, &QAbstractItemModel::modelReset, this, [this] {
            if (karaoke_mode_)
                reloadActiveLine();
        });
        connect(grid_model_, &SubtitleGridModel::gridStructureUpdated, this, [this] {
            if (karaoke_mode_)
                reloadActiveLine();
        });
    }
    // UndoManager::restored swaps the whole AssFile; defer like the audio view
    // model so the grid has rebuilt its row index first.
    if (undoManager)
        connect(undoManager, &UndoManager::restored, this, &KaraokeViewModel::onRestored);
    if (audio_vm_) {
        connect(audio_vm_, &AudioViewModel::autoCommitChanged, this, [this] {
            if (!audio_vm_->autoCommit()) {
                auto_commit_id_ = -1;
            } else if (karaoke_mode_ && timing_dirty_) {
                commitTiming();
            }
        });
    }
    updateFontFromOptions();
    if (config::opt) {
        font_face_connection_ = OPT_SUB("Audio/Karaoke/Font Face", [this] {
            updateFontFromOptions();
        });
        font_size_connection_ = OPT_SUB("Audio/Karaoke/Font Size", [this] {
            updateFontFromOptions();
        });
    }
}

KaraokeViewModel::~KaraokeViewModel() = default;

AssDialogue *KaraokeViewModel::activeDialogue() const {
    return grid_model_ ? grid_model_->getActiveDialogue() : nullptr;
}

void KaraokeViewModel::updateFontFromOptions() {
    QString face = font_face_;
    int size = font_size_;
    if (config::opt) {
        face = QString::fromStdString(OPT_GET("Audio/Karaoke/Font Face")->GetString());
        size = int(std::clamp<int64_t>(OPT_GET("Audio/Karaoke/Font Size")->GetInt(), 1, 200));
    }
    if (face.isEmpty())
        face = QStringLiteral("Verdana");
    if (face == font_face_ && size == font_size_)
        return;
    font_face_ = face;
    font_size_ = size;
    emit fontChanged();
}

void KaraokeViewModel::setKaraokeMode(bool enabled) {
    if (karaoke_mode_ == enabled)
        return;
    auto_commit_id_ = -1;
    karaoke_mode_ = enabled;
    // Entering parses the line and pre-splits it at spaces, exactly like the
    // original AudioKaraoke::LoadFromLine. Leaving throws away the draft and
    // reparses from the document so no stale split can leak into normal timing.
    reloadActiveLine();
    if (enabled && audio_vm_ && audio_vm_->hasAudio())
        audio_vm_->centerOnActiveLine();
    emit karaokeModeChanged();
}

void KaraokeViewModel::reloadActiveLine() {
    auto_commit_id_ = -1;
    AssDialogue *line = activeDialogue();
    const int old_tag = tag_type_;
    if (!line) {
        karaoke_ = std::make_unique<AssKaraoke>();
    } else {
        // auto_split=true: a line without any \k tags is split at ASCII spaces.
        // normalize=true: fill or truncate the total duration to the line end.
        karaoke_->SetLine(line, true, true);
    }

    auto_split_pending_ = line && !karaoke_->GetText().empty() &&
        karaoke_->GetText() != std::string(line->Text);
    user_split_changed_ = false;
    timing_dirty_ = false;

    tag_type_ = karaoke_->size() > 0 ? tagTypeIndex(karaoke_->GetTagType()) : 0;
    active_syllable_ = karaoke_->size() > 0 ? 0 : -1;

    rebuildSyllables();
    if (tag_type_ != old_tag)
        emit tagTypeChanged();
    emit splitChanged();
    emit pendingChanged();
    emit activeSyllableChanged();
    emit syllablesChanged();
}

void KaraokeViewModel::rebuildSyllables() {
    syllables_.clear();
    syllable_infos_.clear();
    if (!karaoke_)
        return;

    int utf8_start = 0;
    int index = 0;
    for (auto it = karaoke_->begin(); it != karaoke_->end(); ++it, ++index) {
        SyllableInfo info;
        info.start_ms = it->start_time;
        info.duration_ms = it->duration;
        info.utf8_start = utf8_start;
        info.byte_length = int(it->text.size());
        syllable_infos_.push_back(info);

        QVariantMap item;
        item.insert(QStringLiteral("index"), index);
        item.insert(QStringLiteral("startMs"), it->start_time);
        item.insert(QStringLiteral("durationMs"), it->duration);
        item.insert(QStringLiteral("endMs"), it->start_time + it->duration);
        item.insert(QStringLiteral("text"), QString::fromStdString(it->text));
        item.insert(QStringLiteral("tagType"), QString::fromStdString(it->tag_type));
        item.insert(QStringLiteral("utf8Start"), utf8_start);
        item.insert(QStringLiteral("byteLength"), int(it->text.size()));
        syllables_.append(item);
        utf8_start += int(it->text.size());
    }
}

bool KaraokeViewModel::splitSyllableAtChar(int syllableIndex, int utf16CharPos) {
    AssDialogue *line = activeDialogue();
    if (!line || !karaoke_ || syllableIndex < 0 || syllableIndex >= int(karaoke_->size()))
        return false;

    const auto syllable = karaoke_->begin() + syllableIndex;
    if (syllable->text.empty())
        return false;

    const QString text = QString::fromStdString(syllable->text);
    const int boundary = graphemeBoundary(text, utf16CharPos);
    const size_t byte = utf8OffsetForUtf16(syllable->text, boundary);
    karaoke_->AddSplit(size_t(syllableIndex), byte);
    user_split_changed_ = true;

    rebuildSyllables();
    emit splitChanged();
    emit syllablesChanged();
    return true;
}

bool KaraokeViewModel::joinSyllable(int boundaryIndex) {
    if (!karaoke_ || boundaryIndex < 0 || boundaryIndex + 1 >= int(karaoke_->size()))
        return false;
    // RemoveSplit takes the index of the syllable to merge into its predecessor.
    karaoke_->RemoveSplit(size_t(boundaryIndex + 1));
    user_split_changed_ = true;

    if (active_syllable_ >= int(karaoke_->size()))
        active_syllable_ = int(karaoke_->size()) - 1;
    rebuildSyllables();
    emit activeSyllableChanged();
    emit splitChanged();
    emit syllablesChanged();
    return true;
}

bool KaraokeViewModel::commitDraft(const char *description) {
    auto_commit_id_ = -1;
    AssDialogue *line = activeDialogue();
    if (!line || !karaoke_)
        return false;

    const std::string text = karaoke_->GetText();
    const bool changed = text != std::string(line->Text);
    if (changed) {
        line->Text = text;
        // Guard the commit listener: this commit is ours and must not throw the
        // draft away (which would also reset the active syllable).
        committing_ = true;
        aegisub_qt::commit(file_, description, AssFile::COMMIT_DIAG_TEXT, -1, line);
        committing_ = false;
    }

    auto_split_pending_ = false;
    user_split_changed_ = false;
    timing_dirty_ = false;
    emit splitChanged();
    emit pendingChanged();
    if (changed)
        emit syllablesChanged();
    return changed;
}

bool KaraokeViewModel::acceptSplit() {
    if (!activeDialogue() || !hasPendingSplit())
        return false;
    return commitDraft("karaoke split");
}

bool KaraokeViewModel::cancelSplit() {
    if (!activeDialogue() || (!hasPendingSplit() && !timing_dirty_))
        return false;
    // No commit: SetLine reparses AssDialogue::Text, so the document is not
    // marked dirty and the pre-split state is regenerated.
    reloadActiveLine();
    return true;
}

void KaraokeViewModel::setTagType(int type) {
    if (type < 0 || type > 2 || !karaoke_ || karaoke_->size() == 0)
        return;

    const bool same = type == tag_type_;
    if (same && !hasPendingSplit() && !timing_dirty_)
        return;

    // AudioKaraoke::SetTagType always accepts and commits the draft, including
    // a pending split. Keep that contract: switching \k -> \kf writes the line
    // immediately and a single Ctrl+Z returns to the previous tag.
    karaoke_->SetTagType(tagTypeString(type));
    tag_type_ = type;
    emit tagTypeChanged();
    commitDraft("karaoke split");
}

bool KaraokeViewModel::moveBoundary(int boundaryIndex, int newTimeMs, bool shiftFollowing) {
    AssDialogue *line = activeDialogue();
    if (!line || !karaoke_ || boundaryIndex < 0 || boundaryIndex + 1 >= int(karaoke_->size()))
        return false;

    const int syllableIndex = boundaryIndex + 1;
    const int count = int(karaoke_->size());
    const auto syllable = karaoke_->begin() + syllableIndex;
    const int old_start = syllable->start_time;
    const int lower = (karaoke_->begin() + syllableIndex - 1)->start_time;
    const int upper = syllableIndex + 1 < count
        ? (karaoke_->begin() + syllableIndex + 1)->start_time
        : int(line->End);
    if (lower > upper)
        return false;

    int target = std::clamp(newTimeMs, lower, upper);
    target = std::clamp(roundToCentisecond(target), lower, upper);
    if (target == old_start)
        return false;

    karaoke_->SetStartTime(size_t(syllableIndex), target);

    if (shiftFollowing) {
        const int delta = target - old_start;
        for (int index = syllableIndex + 1; index < count; ++index) {
            const int current = (karaoke_->begin() + index)->start_time;
            const int lo = (karaoke_->begin() + index - 1)->start_time;
            const int hi = index + 1 < count
                ? (karaoke_->begin() + index + 1)->start_time
                : int(line->End);
            int shifted = std::clamp(current + delta, lo, hi);
            shifted = std::clamp(roundToCentisecond(shifted), lo, hi);
            if (shifted != current)
                karaoke_->SetStartTime(size_t(index), shifted);
        }
    }

    timing_dirty_ = true;
    if (audio_vm_ && audio_vm_->autoCommit()) {
        const std::string text = karaoke_->GetText();
        if (text != std::string(line->Text)) {
            line->Text = text;
            committing_ = true;
            auto_commit_id_ = aegisub_qt::commit(file_, "karaoke timing", AssFile::COMMIT_DIAG_TEXT,
                                                 auto_commit_id_, line);
            committing_ = false;
            auto_split_pending_ = false;
            user_split_changed_ = false;
            timing_dirty_ = false;
        }
    }
    rebuildSyllables();
    emit splitChanged();
    emit pendingChanged();
    emit syllablesChanged();
    return true;
}

void KaraokeViewModel::finishAutoCommitGesture() {
    auto_commit_id_ = -1;
}

bool KaraokeViewModel::commitTiming() {
    if (!karaoke_mode_ || !activeDialogue() || !timing_dirty_)
        return false;
    // A pure split draft is intentionally not accepted here: Enter/G confirms
    // the timing of the current karaoke draft, while the split bar keeps its
    // own explicit accept button.
    return commitDraft("karaoke timing");
}

void KaraokeViewModel::advanceToNextLine() {
    if (!karaoke_mode_ || !grid_model_)
        return;
    if (grid_model_->activeRow() + 1 < grid_model_->lineCount()) {
        grid_model_->selectSingle(grid_model_->activeRow() + 1);
        if (!syllable_infos_.empty())
            setActiveSyllable(0);
    }
    playSyllable(active_syllable_);
}

void KaraokeViewModel::setActiveSyllable(int index) {
    if (index < 0 || index >= int(syllable_infos_.size()) || index == active_syllable_)
        return;
    active_syllable_ = index;
    emit activeSyllableChanged();
}

void KaraokeViewModel::selectSyllable(int index) {
    setActiveSyllable(index);
}

bool KaraokeViewModel::playSyllable(int index) {
    if (!audio_vm_ || !audio_vm_->hasAudio() || index < 0 ||
        index >= int(syllable_infos_.size()))
        return false;

    const auto &info = syllable_infos_[size_t(index)];
    if (info.duration_ms <= 0) {
        // Zero-length syllables are legal in karaoke lines; skip them instead of
        // asking the player for an empty range.
        audio_vm_->stop();
        return false;
    }
    return audio_vm_->playRangeMs(info.start_ms, info.start_ms + info.duration_ms);
}

bool KaraokeViewModel::selectAndPlaySyllable(int index) {
    if (index < 0 || index >= int(syllable_infos_.size()))
        return false;
    setActiveSyllable(index);
    return playSyllable(index);
}

void KaraokeViewModel::prevSyllable() {
    if (!karaoke_mode_ || syllable_infos_.empty())
        return;

    if (active_syllable_ > 0) {
        setActiveSyllable(active_syllable_ - 1);
    } else if (grid_model_ && grid_model_->activeRow() > 0) {
        // Same contract as AudioTimingControllerKaraoke::Prev: crossing the
        // line start selects the previous line and lands on its last syllable.
        grid_model_->selectSingle(grid_model_->activeRow() - 1);
        if (!syllable_infos_.empty())
            setActiveSyllable(int(syllable_infos_.size()) - 1);
    }
    playSyllable(active_syllable_);
}

void KaraokeViewModel::nextSyllable() {
    if (!karaoke_mode_ || syllable_infos_.empty())
        return;

    if (active_syllable_ + 1 < int(syllable_infos_.size())) {
        setActiveSyllable(active_syllable_ + 1);
    } else if (grid_model_ && grid_model_->activeRow() + 1 < grid_model_->lineCount()) {
        grid_model_->selectSingle(grid_model_->activeRow() + 1);
        if (!syllable_infos_.empty())
            setActiveSyllable(0);
    }
    playSyllable(active_syllable_);
}

void KaraokeViewModel::handleDocumentReload() {
    auto_commit_id_ = -1;
    if (karaoke_mode_)
        reloadActiveLine();
    else {
        karaoke_ = std::make_unique<AssKaraoke>();
        auto_split_pending_ = false;
        user_split_changed_ = false;
        timing_dirty_ = false;
        active_syllable_ = -1;
        rebuildSyllables();
        emit splitChanged();
        emit pendingChanged();
        emit activeSyllableChanged();
        emit syllablesChanged();
    }
}

void KaraokeViewModel::onFileCommitted(int type, const AssDialogue *line) {
    if (committing_ || !karaoke_mode_)
        return;
    if (!(type & (AssFile::COMMIT_DIAG_TEXT | AssFile::COMMIT_DIAG_TIME)))
        return;
    if (line && line != activeDialogue())
        return;
    // External text/time edits invalidate both the parsed syllables and any
    // draft. Our own commits set committing_ and never reach this branch.
    reloadActiveLine();
}

void KaraokeViewModel::onRestored() {
    auto_commit_id_ = -1;
    QTimer::singleShot(0, this, [this] {
        if (karaoke_mode_)
            reloadActiveLine();
    });
}

void KaraokeViewModel::onActiveRowChanged() {
    if (karaoke_mode_)
        reloadActiveLine();
}
