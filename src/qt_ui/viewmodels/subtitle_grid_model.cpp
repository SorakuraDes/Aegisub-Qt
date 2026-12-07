// Must come before any Qt header: agi::signal (via ass_file.h) has members
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../../ass_file.h"
// Also agi-only (libaegisub/option_value.h has no include guard, so it must not
// end up included twice through different orders).
#include "../../options.h"

#include "subtitle_grid_model.h"
#include "undo_manager.h"
#include "video_vm.h"

#include "../commit_bridge.h"

#include "../../ass_dialogue.h"
#include "../../ass_karaoke.h"

#include <libaegisub/ass/time.h>
#include <libaegisub/character_count.h>
#include <libaegisub/exception.h>

#include <QClipboard>
#include <QGuiApplication>
#include <QScopedValueRollback>
#include <QStringList>

#include <algorithm>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/regex.hpp>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>

namespace {

constexpr int kFallbackDefaultDurationMs = 3000;

/// The wx frontend's "Timing/Default Duration" option (new lines are given that
/// much time), with a fallback for the case where the option store is not up.
int defaultDurationMs() {
    if (!config::opt)
        return kFallbackDefaultDurationMs;
    return std::max(0, int(OPT_GET("Timing/Default Duration")->GetInt()));
}

std::string toUtf8StdString(const QString &s) {
    const QByteArray utf8 = s.toUtf8();
    return std::string(utf8.constData(), size_t(utf8.size()));
}

int foldDisplayForDoc(const FoldState &folds, int doc, int *depthOut = nullptr, int *hiddenOut = nullptr) {
    const auto *row = folds.row(doc);
    if (!row) {
        if (depthOut) *depthOut = 0;
        if (hiddenOut) *hiddenOut = 0;
        return SubtitleGridModel::NoFold;
    }
    if (depthOut)
        *depthOut = row->depth - int(row->start);
    const auto *fold = row->start ? folds.fold(row->innermost) : nullptr;
    if (hiddenOut)
        *hiddenOut = (fold && fold->collapsed) ? (fold->end - fold->start) : 0;
    if (fold)
        return fold->collapsed ? SubtitleGridModel::StartCollapsed : SubtitleGridModel::StartOpen;
    return row->end ? SubtitleGridModel::EndFold
         : (row->parent >= 0 ? SubtitleGridModel::InsideFold : SubtitleGridModel::NoFold);
}

} // namespace

SubtitleGridModel::SubtitleGridModel(AssFile *file, UndoManager *undoManager, QObject *parent)
: QAbstractListModel(parent)
, file_(file)
, undo_manager_(undoManager)
{
    if (file_)
        commit_connection_ = file_->AddCommitListener(&SubtitleGridModel::onFileCommitted, this);

    // UndoManager is constructed before this model in main.cpp, so connecting
    // here guarantees the model rebuilds all_rows_ before any later listener of
    // UndoManager::restored asks it for the active line.
    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &SubtitleGridModel::onRestored);

    if (config::opt) {
        highlight_in_frame_ = OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool();
        highlight_in_frame_connection_ = OPT_SUB("Subtitle/Grid/Highlight Subtitles in Frame", [this] {
            const bool enabled = OPT_GET("Subtitle/Grid/Highlight Subtitles in Frame")->GetBool();
            if (enabled == highlight_in_frame_)
                return;
            highlight_in_frame_ = enabled;
            notifyInFrameChanged();
        });
    }

    refresh();
}

void SubtitleGridModel::setVideoViewModel(VideoViewModel *video) {
    if (video_vm_ == video)
        return;
    if (video_vm_)
        disconnect(video_vm_, nullptr, this, nullptr);
    video_vm_ = video;
    if (video_vm_) {
        connect(video_vm_, &VideoViewModel::currentFrameChanged,
                this, &SubtitleGridModel::notifyInFrameChanged);
        connect(video_vm_, &VideoViewModel::hasVideoChanged,
                this, &SubtitleGridModel::notifyInFrameChanged);
        connect(video_vm_, &VideoViewModel::timecodesChanged,
                this, &SubtitleGridModel::notifyInFrameChanged);
    }
    notifyInFrameChanged();
}

void SubtitleGridModel::notifyInFrameChanged() {
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {InFrameRole});
}

void SubtitleGridModel::notifyCollisionChanged() {
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {CollisionRole});
}

void SubtitleGridModel::setCpsIgnoreOptions(bool whitespace, bool punctuation) {
    if (whitespace == cps_ignore_whitespace_ && punctuation == cps_ignore_punctuation_)
        return;
    cps_ignore_whitespace_ = whitespace;
    cps_ignore_punctuation_ = punctuation;
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {CpsRole});
}

void SubtitleGridModel::rebuildRows() {
    all_rows_.clear();
    if (file_) {
        all_rows_.reserve(file_->Events.size());
        for (auto &line : file_->Events)
            all_rows_.push_back(&line);
    }
    rebuildRowCache();
    rebuildFolds();
}

void SubtitleGridModel::rebuildRowCache() {
    row_cache_.resize(all_rows_.size());
    for (size_t i = 0; i < all_rows_.size(); ++i) {
        const AssDialogue *line = all_rows_[i];
        row_cache_[i] = CachedRow{
            int(line->Start),
            int(line->End),
            line->Layer,
            line->Comment,
            line->Style.get(),
            line->Actor.get(),
            line->Effect.get(),
            line->Text.get(),
        };
    }
}

void SubtitleGridModel::setLastSortField(int field) {
    if (last_sort_field_ == field)
        return;
    last_sort_field_ = field;
    emit lastSortFieldChanged();
}

void SubtitleGridModel::emitDataChangedForVisibleRows(const std::vector<int> &visibleRows,
                                                      const QList<int> &roles) {
    if (visibleRows.empty())
        return;
    std::vector<int> sorted = visibleRows;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    const int count = rowCount();
    size_t i = 0;
    while (i < sorted.size()) {
        const int first = sorted[i];
        if (first < 0 || first >= count) {
            ++i;
            continue;
        }
        int last = first;
        while (i + 1 < sorted.size() && sorted[i + 1] == last + 1 && sorted[i + 1] < count) {
            ++i;
            last = sorted[i];
        }
        emit dataChanged(index(first), index(last), roles);
        ++i;
    }
}

void SubtitleGridModel::rebuildFolds() {
    if (file_)
        folds_.rebuild(*file_, all_rows_);
    folds_.buildMappings(visible_to_doc_, doc_to_visible_);
}

void SubtitleGridModel::moveActiveToVisibleFold() {
    const int visible = folds_.visibleRepresentative(active_row_);
    if (visible >= 0 && visible != active_row_) {
        active_row_ = visible;
        anchor_row_ = visible;
        selected_rows_.insert(visible);
    }
}

void SubtitleGridModel::refreshFoldVisibility() {
    if (!syncIncrementalStructureAndFolds(AssFile::COMMIT_FOLD)) {
        const int previous = active_row_;
        const int oldCount = selectionCount();
        beginResetModel();
        rebuildFolds();
        moveActiveToVisibleFold();
        endResetModel();
        emit foldsChanged();
        emit selectionHasFoldsChanged();
        if (selectionCount() != oldCount)
            emit selectionCountChanged();
        emitActiveChanged(previous);
    }
}

void SubtitleGridModel::emitSelectionChanged() {
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1), {SelectedRole});
    emit selectionHasFoldsChanged();
}

void SubtitleGridModel::emitActiveChanged(int previous) {
    if (previous == active_row_)
        return;
    for (int docRow : {previous, active_row_}) {
        const int visible = visibleRowForDocRow(docRow);
        if (visible >= 0)
            emit dataChanged(index(visible), index(visible), {ActiveRole});
    }
    notifyCollisionChanged();
    emit activeRowChanged();
}

void SubtitleGridModel::sanitizeSelection() {
    const int count = int(all_rows_.size());

    QSet<int> selection;
    for (int row : selected_rows_) {
        if (row >= 0 && row < count)
            selection.insert(row);
    }
    // The grid always has an active line selected while it has lines.
    if (selection.isEmpty() && count > 0)
        selection.insert(active_row_ >= 0 && active_row_ < count ? active_row_ : 0);

    selected_rows_ = std::move(selection);

    if (anchor_row_ < 0 || anchor_row_ >= count)
        anchor_row_ = active_row_;
}

void SubtitleGridModel::refresh() {
    setLastSortField(-1);
    beginResetModel();
    rebuildRows();

    // Non-empty models start with the first line selected, empty ones have no
    // selection. Emit only on an actual change so listeners see a stable state.
    const int new_active = all_rows_.empty() ? -1 : 0;
    const bool active_changed = active_row_ != new_active;

    active_row_ = new_active;
    selected_rows_.clear();
    if (new_active >= 0)
        selected_rows_.insert(new_active);
    anchor_row_ = new_active;
    endResetModel();
    emit lineCountChanged();
    emit foldsChanged();
    emit selectionCountChanged();
    emit selectionHasFoldsChanged();
    if (active_changed)
        emit activeRowChanged();
}

void SubtitleGridModel::refreshPreservingActiveRow() {
    const int previous_active = active_row_;
    const int previous_count = selectionCount();
    beginResetModel();
    rebuildRows();
    active_row_ = all_rows_.empty() ? -1 : std::clamp(previous_active, 0, lineCount() - 1);
    moveActiveToVisibleFold();
    sanitizeSelection();
    endResetModel();
    emit lineCountChanged();
    emit foldsChanged();
    emit selectionHasFoldsChanged();
    if (previous_count != selectionCount())
        emit selectionCountChanged();
    emitActiveChanged(previous_active);
}

int SubtitleGridModel::indexOf(const AssDialogue *line) const {
    if (!line)
        return -1;
    const auto it = std::find(all_rows_.begin(), all_rows_.end(), line);
    return it == all_rows_.end() ? -1 : int(it - all_rows_.begin());
}

bool SubtitleGridModel::syncIncrementalStructureAndFolds(int commitType) {
    if (!file_)
        return false;

    const int old_line_count = int(all_rows_.size());
    const int old_active_row = active_row_;
    const int old_selection_count = selectionCount();
    const bool old_has_folds = folds_.hasMarkers();
    const bool old_sel_has_folds = selectionHasFolds();
    const AssDialogue *old_active_ptr = dialogueAt(active_row_);
    const AssDialogue *old_anchor_ptr = dialogueAt(anchor_row_);
    QSet<const AssDialogue *> old_selected_ptrs;
    for (int row : selected_rows_) {
        if (const auto *line = dialogueAt(row))
            old_selected_ptrs.insert(line);
    }

    struct OldVisSnapshot {
        const AssDialogue *ptr = nullptr;
        int doc_row = -1;
        int fold_role = NoFold;
        int fold_depth = 0;
        int fold_hidden = 0;
        bool selected = false;
        bool active = false;
    };
    std::vector<OldVisSnapshot> old_vis;
    old_vis.reserve(visible_to_doc_.size());
    for (int doc : visible_to_doc_) {
        int depth = 0;
        int hidden = 0;
        const int frole = foldDisplayForDoc(folds_, doc, &depth, &hidden);
        old_vis.push_back(OldVisSnapshot{
            all_rows_[size_t(doc)],
            doc,
            frole,
            depth,
            hidden,
            selected_rows_.contains(doc),
            doc == active_row_,
        });
    }

    std::vector<AssDialogue *> new_all_rows;
    new_all_rows.reserve(file_->Events.size());
    std::vector<CachedRow> new_row_cache;
    new_row_cache.reserve(file_->Events.size());
    for (auto &line : file_->Events) {
        new_all_rows.push_back(&line);
        new_row_cache.push_back(CachedRow{
            int(line.Start),
            int(line.End),
            line.Layer,
            line.Comment,
            line.Style.get(),
            line.Actor.get(),
            line.Effect.get(),
            line.Text.get(),
        });
    }

    FoldState new_folds;
    new_folds.rebuild(*file_, new_all_rows);
    std::vector<int> new_vis_to_doc;
    std::vector<int> new_doc_to_vis;
    new_folds.buildMappings(new_vis_to_doc, new_doc_to_vis);

    std::unordered_map<const AssDialogue *, int> new_vis_pos;
    new_vis_pos.reserve(new_vis_to_doc.size());
    for (size_t v = 0; v < new_vis_to_doc.size(); ++v)
        new_vis_pos.emplace(new_all_rows[size_t(new_vis_to_doc[v])], int(v));

    std::vector<int> working_vis_to_doc(old_vis.size(), -1);
    std::unordered_map<const AssDialogue *, int> survivor_old_v;
    survivor_old_v.reserve(old_vis.size());
    int last_new_v = -1;
    for (size_t i = 0; i < old_vis.size(); ++i) {
        const auto it = new_vis_pos.find(old_vis[i].ptr);
        if (it != new_vis_pos.end()) {
            if (it->second <= last_new_v)
                return false;
            last_new_v = it->second;
            working_vis_to_doc[i] = new_vis_to_doc[size_t(it->second)];
            survivor_old_v.emplace(old_vis[i].ptr, int(i));
        }
    }

    std::unordered_map<const AssDialogue *, int> new_doc_pos;
    new_doc_pos.reserve(new_all_rows.size());
    for (size_t d = 0; d < new_all_rows.size(); ++d)
        new_doc_pos.emplace(new_all_rows[d], int(d));

    int new_active = -1;
    if (old_active_ptr) {
        const auto it = new_doc_pos.find(old_active_ptr);
        if (it != new_doc_pos.end())
            new_active = it->second;
    }
    if (new_active < 0 && !new_all_rows.empty())
        new_active = std::clamp(old_active_row, 0, int(new_all_rows.size()) - 1);

    QSet<int> new_selection;
    for (const AssDialogue *ptr : old_selected_ptrs) {
        const auto it = new_doc_pos.find(ptr);
        if (it != new_doc_pos.end())
            new_selection.insert(it->second);
    }

    int new_anchor = -1;
    if (old_anchor_ptr) {
        const auto it = new_doc_pos.find(old_anchor_ptr);
        if (it != new_doc_pos.end())
            new_anchor = it->second;
    }

    const int visible_rep = new_folds.visibleRepresentative(new_active);
    if (visible_rep >= 0 && visible_rep != new_active) {
        new_active = visible_rep;
        new_anchor = visible_rep;
        new_selection.insert(visible_rep);
    }

    if (new_selection.isEmpty() && !new_all_rows.empty())
        new_selection.insert(new_active >= 0 ? new_active : 0);
    if (new_anchor < 0 || new_anchor >= int(new_all_rows.size()))
        new_anchor = new_active;

    const AssDialogue *new_active_ptr = (new_active >= 0 && new_active < int(new_all_rows.size()))
        ? new_all_rows[size_t(new_active)] : nullptr;
    bool collision_basis_changed = (old_active_ptr != new_active_ptr);
    if (!collision_basis_changed && new_active_ptr && (commitType & AssFile::COMMIT_DIAG_TIME) != 0) {
        const auto old_it = new_doc_pos.find(new_active_ptr);
        if (old_it != new_doc_pos.end() && old_active_row >= 0 && old_active_row < int(row_cache_.size())) {
            const auto &oc = row_cache_[size_t(old_active_row)];
            const auto &nc = new_row_cache[size_t(old_it->second)];
            if (oc.start_ms != nc.start_ms || oc.end_ms != nc.end_ms)
                collision_basis_changed = true;
        }
    }

    std::vector<CachedRow> old_row_cache = std::move(row_cache_);
    all_rows_ = std::move(new_all_rows);
    folds_ = std::move(new_folds);
    doc_to_visible_ = std::move(new_doc_to_vis);
    row_cache_ = std::move(new_row_cache);
    visible_to_doc_ = std::move(working_vis_to_doc);
    active_row_ = new_active;
    selected_rows_ = std::move(new_selection);
    anchor_row_ = new_anchor;

    // Phase 1: remove rows from back to front so earlier indices stay valid.
    for (int i = int(visible_to_doc_.size()) - 1; i >= 0; ) {
        if (visible_to_doc_[size_t(i)] >= 0) {
            --i;
            continue;
        }
        int first = i;
        while (first > 0 && visible_to_doc_[size_t(first - 1)] < 0)
            --first;
        beginRemoveRows(QModelIndex(), first, i);
        visible_to_doc_.erase(visible_to_doc_.begin() + first, visible_to_doc_.begin() + i + 1);
        endRemoveRows();
        i = first - 1;
    }

    // Phase 2: insert new rows from front to back.
    std::vector<bool> inserted(new_vis_to_doc.size(), false);
    size_t k = 0;
    size_t j = 0;
    while (j < new_vis_to_doc.size()) {
        if (k < visible_to_doc_.size() && visible_to_doc_[k] == new_vis_to_doc[j]) {
            ++k;
            ++j;
            continue;
        }
        size_t j_end = j;
        while (j_end + 1 < new_vis_to_doc.size()
               && (k >= visible_to_doc_.size() || new_vis_to_doc[j_end + 1] != visible_to_doc_[k])) {
            ++j_end;
        }
        const int first = int(j);
        const int last = int(j_end);
        beginInsertRows(QModelIndex(), first, last);
        visible_to_doc_.insert(visible_to_doc_.begin() + ptrdiff_t(k),
                               new_vis_to_doc.begin() + ptrdiff_t(j),
                               new_vis_to_doc.begin() + ptrdiff_t(j_end + 1));
        endInsertRows();
        for (size_t idx = j; idx <= j_end; ++idx)
            inserted[idx] = true;
        k += (j_end - j + 1);
        j = j_end + 1;
    }

    // Phase 3: emit targeted dataChanged for surviving rows whose properties changed.
    std::vector<int> row_num_changed;
    std::vector<int> detail_changed;
    QSet<int> detail_roles;
    for (size_t v = 0; v < visible_to_doc_.size(); ++v) {
        if (inserted[v])
            continue;
        const int doc = visible_to_doc_[v];
        const auto surv = survivor_old_v.find(all_rows_[size_t(doc)]);
        if (surv == survivor_old_v.end())
            continue;
        const auto &ov = old_vis[size_t(surv->second)];

        bool has_detail = false;
        int depth = 0;
        int hidden = 0;
        const int frole = foldDisplayForDoc(folds_, doc, &depth, &hidden);
        if (frole != ov.fold_role || depth != ov.fold_depth || hidden != ov.fold_hidden) {
            detail_roles.insert(FoldRole);
            detail_roles.insert(FoldDepthRole);
            detail_roles.insert(FoldedHiddenCountRole);
            has_detail = true;
        }
        if (selected_rows_.contains(doc) != ov.selected) {
            detail_roles.insert(SelectedRole);
            has_detail = true;
        }
        if ((doc == active_row_) != ov.active) {
            detail_roles.insert(ActiveRole);
            has_detail = true;
        }
        if ((commitType & (AssFile::COMMIT_DIAG_FULL | AssFile::COMMIT_STYLES)) != 0
            && ov.doc_row >= 0 && ov.doc_row < int(old_row_cache.size())) {
            const auto &oc = old_row_cache[size_t(ov.doc_row)];
            const auto &nc = row_cache_[size_t(doc)];
            if (oc.start_ms != nc.start_ms || oc.end_ms != nc.end_ms) {
                detail_roles.insert(StartTimeRole);
                detail_roles.insert(EndTimeRole);
                detail_roles.insert(CpsRole);
                detail_roles.insert(InFrameRole);
                detail_roles.insert(CollisionRole);
                has_detail = true;
            }
            if (oc.text != nc.text) {
                detail_roles.insert(TextRole);
                detail_roles.insert(DisplayTextRole);
                detail_roles.insert(CpsRole);
                has_detail = true;
            }
            if (oc.layer != nc.layer || oc.comment != nc.comment || oc.style != nc.style
                || oc.actor != nc.actor || oc.effect != nc.effect) {
                detail_roles.insert(LayerRole);
                detail_roles.insert(CommentRole);
                detail_roles.insert(StyleRole);
                detail_roles.insert(ActorRole);
                detail_roles.insert(EffectRole);
                has_detail = true;
            }
        }
        if (collision_basis_changed) {
            detail_roles.insert(CollisionRole);
            has_detail = true;
        }

        if (has_detail) {
            if (doc != ov.doc_row) {
                detail_roles.insert(RowNumberRole);
                detail_roles.insert(DocRowRole);
            }
            detail_changed.push_back(int(v));
        } else if (doc != ov.doc_row) {
            row_num_changed.push_back(int(v));
        }
    }

    emitDataChangedForVisibleRows(row_num_changed, {RowNumberRole, DocRowRole});
    if (!detail_changed.empty()) {
        QList<int> roles = detail_roles.values();
        std::sort(roles.begin(), roles.end());
        emitDataChangedForVisibleRows(detail_changed, roles);
    }

    if (lineCount() != old_line_count)
        emit lineCountChanged();
    if (folds_.hasMarkers() != old_has_folds || (commitType & AssFile::COMMIT_FOLD) != 0)
        emit foldsChanged();
    if (selectionHasFolds() != old_sel_has_folds || (commitType & AssFile::COMMIT_FOLD) != 0)
        emit selectionHasFoldsChanged();
    if (selectionCount() != old_selection_count)
        emit selectionCountChanged();
    if (active_row_ != old_active_row)
        emit activeRowChanged();
    if ((commitType & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_STYLES)) != 0)
        emit gridStructureUpdated();
    return true;
}

void SubtitleGridModel::syncIncrementalContent(int commitType, const AssDialogue *singleLine) {
    auto rolesForMask = [](bool timeChanged, bool textChanged, bool metaChanged) {
        QList<int> roles;
        if (timeChanged)
            roles << StartTimeRole << EndTimeRole << CpsRole << InFrameRole << CollisionRole;
        if (textChanged)
            roles << TextRole << DisplayTextRole << CpsRole;
        if (metaChanged)
            roles << LayerRole << CommentRole << StyleRole << ActorRole << EffectRole;
        return roles;
    };

    if (singleLine) {
        int row = -1;
        if (active_row_ >= 0 && active_row_ < int(all_rows_.size())
            && all_rows_[size_t(active_row_)] == singleLine)
            row = active_row_;
        else
            row = indexOf(singleLine);

        if (row >= 0) {
            const AssDialogue *line = all_rows_[size_t(row)];
            auto &cached = row_cache_[size_t(row)];
            const bool timeChanged = int(line->Start) != cached.start_ms || int(line->End) != cached.end_ms;
            const bool textChanged = line->Text.get() != cached.text;
            const bool metaChanged = line->Layer != cached.layer || line->Comment != cached.comment
                || line->Style.get() != cached.style || line->Actor.get() != cached.actor
                || line->Effect.get() != cached.effect;
            cached = CachedRow{
                int(line->Start), int(line->End), line->Layer, line->Comment,
                line->Style.get(), line->Actor.get(), line->Effect.get(), line->Text.get(),
            };
            QList<int> roles = rolesForMask(timeChanged, textChanged, metaChanged);
            if (roles.isEmpty()) {
                roles = rolesForMask((commitType & AssFile::COMMIT_DIAG_TIME) != 0,
                                     (commitType & AssFile::COMMIT_DIAG_TEXT) != 0,
                                     (commitType & AssFile::COMMIT_DIAG_META) != 0);
            }
            if (const int visible = visibleRowForDocRow(row); visible >= 0)
                emit dataChanged(index(visible), index(visible), roles);
            if ((commitType & AssFile::COMMIT_DIAG_TIME) != 0 && row == active_row_)
                notifyCollisionChanged();
            return;
        }
    }

    if ((commitType & AssFile::COMMIT_DIAG_FULL) == 0) {
        if ((commitType & AssFile::COMMIT_STYLES) != 0 && rowCount() > 0)
            emit dataChanged(index(0), index(rowCount() - 1), {StyleRole});
        return;
    }

    std::vector<int> changedVis;
    bool anyTime = false;
    bool anyText = false;
    bool anyMeta = false;
    bool activeTimeChanged = false;
    for (size_t doc = 0; doc < all_rows_.size(); ++doc) {
        const AssDialogue *line = all_rows_[doc];
        auto &cached = row_cache_[doc];
        const bool timeChanged = ((commitType & AssFile::COMMIT_DIAG_TIME) != 0)
            && (int(line->Start) != cached.start_ms || int(line->End) != cached.end_ms);
        const bool textChanged = ((commitType & AssFile::COMMIT_DIAG_TEXT) != 0)
            && (line->Text.get() != cached.text);
        const bool metaChanged = ((commitType & AssFile::COMMIT_DIAG_META) != 0)
            && (line->Layer != cached.layer || line->Comment != cached.comment
                || line->Style.get() != cached.style || line->Actor.get() != cached.actor
                || line->Effect.get() != cached.effect);
        if (!timeChanged && !textChanged && !metaChanged)
            continue;
        cached = CachedRow{
            int(line->Start), int(line->End), line->Layer, line->Comment,
            line->Style.get(), line->Actor.get(), line->Effect.get(), line->Text.get(),
        };
        anyTime |= timeChanged;
        anyText |= textChanged;
        anyMeta |= metaChanged;
        if (int(doc) == active_row_ && timeChanged)
            activeTimeChanged = true;
        if (const int vis = visibleRowForDocRow(int(doc)); vis >= 0)
            changedVis.push_back(vis);
    }
    if (!changedVis.empty())
        emitDataChangedForVisibleRows(changedVis, rolesForMask(anyTime, anyText, anyMeta));
    if (activeTimeChanged)
        notifyCollisionChanged();
}

void SubtitleGridModel::onFileCommitted(int type, const AssDialogue *single_line) {
    if (!file_)
        return;

    if (type == AssFile::COMMIT_NEW) {
        setLastSortField(-1);
        refreshPreservingActiveRow();
        return;
    }

    // Reorders preserve the selected dialogue identities and range anchor.
    if ((type & AssFile::COMMIT_ORDER) != 0) {
        if (!in_sort_all_)
            setLastSortField(-1);
        const int old_line_count = lineCount();
        const auto selection = selectedDialogues();
        auto *active = getActiveDialogue();
        auto *anchor = dialogueAt(anchor_row_);
        const int old_active = active_row_;
        const int old_count = selectionCount();
        beginResetModel();
        rebuildRows();
        selected_rows_.clear();
        for (int row = 0; row < lineCount(); ++row) {
            if (selection.contains(dialogueAt(row)))
                selected_rows_.insert(row);
        }
        active_row_ = indexOf(active);
        anchor_row_ = indexOf(anchor);
        moveActiveToVisibleFold();
        sanitizeSelection();
        endResetModel();
        if (lineCount() != old_line_count)
            emit lineCountChanged();
        emit foldsChanged();
        emit selectionHasFoldsChanged();
        if (old_count != selectionCount())
            emit selectionCountChanged();
        if (old_active != active_row_)
            emit activeRowChanged();
        return;
    }

    if ((type & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_FOLD)) != 0) {
        if ((type & AssFile::COMMIT_DIAG_ADDREM) != 0)
            setLastSortField(-1);
        if (!syncIncrementalStructureAndFolds(type))
            refreshPreservingActiveRow();
        return;
    }

    if ((type & (AssFile::COMMIT_DIAG_FULL | AssFile::COMMIT_STYLES)) == 0)
        return;

    syncIncrementalContent(type, single_line);
    if ((type & AssFile::COMMIT_STYLES) != 0)
        emit gridStructureUpdated();
}

void SubtitleGridModel::onRestored() {
    setLastSortField(-1);
    const int previous_active = active_row_;
    const int previous_count = selectionCount();
    const int old_vis_count = int(visible_to_doc_.size());

    std::vector<AssDialogue *> new_all_rows;
    std::vector<CachedRow> new_row_cache;
    if (file_) {
        new_all_rows.reserve(file_->Events.size());
        new_row_cache.reserve(file_->Events.size());
        for (auto &line : file_->Events) {
            new_all_rows.push_back(&line);
            new_row_cache.push_back(CachedRow{
                int(line.Start), int(line.End), line.Layer, line.Comment,
                line.Style.get(), line.Actor.get(), line.Effect.get(), line.Text.get(),
            });
        }
    }
    FoldState new_folds;
    if (file_)
        new_folds.rebuild(*file_, new_all_rows);
    std::vector<int> new_vis_to_doc;
    std::vector<int> new_doc_to_vis;
    new_folds.buildMappings(new_vis_to_doc, new_doc_to_vis);
    const int new_vis_count = int(new_vis_to_doc.size());

    all_rows_ = std::move(new_all_rows);
    folds_ = std::move(new_folds);
    doc_to_visible_ = std::move(new_doc_to_vis);
    row_cache_ = std::move(new_row_cache);
    active_row_ = all_rows_.empty() ? -1 : std::clamp(previous_active, 0, lineCount() - 1);
    moveActiveToVisibleFold();
    sanitizeSelection();

    if (new_vis_count > old_vis_count) {
        visible_to_doc_.assign(new_vis_to_doc.begin(), new_vis_to_doc.begin() + old_vis_count);
        beginInsertRows(QModelIndex(), old_vis_count, new_vis_count - 1);
        visible_to_doc_ = std::move(new_vis_to_doc);
        endInsertRows();
        if (old_vis_count > 0)
            emit dataChanged(index(0), index(old_vis_count - 1));
    } else if (new_vis_count < old_vis_count) {
        visible_to_doc_.assign(old_vis_count, 0);
        for (int i = 0; i < new_vis_count; ++i)
            visible_to_doc_[size_t(i)] = new_vis_to_doc[size_t(i)];
        beginRemoveRows(QModelIndex(), new_vis_count, old_vis_count - 1);
        visible_to_doc_ = std::move(new_vis_to_doc);
        endRemoveRows();
        if (new_vis_count > 0)
            emit dataChanged(index(0), index(new_vis_count - 1));
    } else {
        visible_to_doc_ = std::move(new_vis_to_doc);
        if (new_vis_count > 0)
            emit dataChanged(index(0), index(new_vis_count - 1));
    }

    emit lineCountChanged();
    emit foldsChanged();
    emit selectionHasFoldsChanged();
    if (previous_count != selectionCount())
        emit selectionCountChanged();
    emitActiveChanged(previous_active);
    emit gridStructureUpdated();
}

int SubtitleGridModel::activeRow() const {
    return active_row_;
}

int SubtitleGridModel::selectionCount() const {
    return int(selected_rows_.size());
}

int SubtitleGridModel::lineCount() const {
    return int(all_rows_.size());
}

int SubtitleGridModel::visibleRowForDocRow(int docRow) const {
    return docRow >= 0 && docRow < int(doc_to_visible_.size()) ? doc_to_visible_[docRow] : -1;
}

int SubtitleGridModel::docRowForVisibleRow(int visibleRow) const {
    return visibleRow >= 0 && visibleRow < rowCount() ? visible_to_doc_[visibleRow] : -1;
}

bool SubtitleGridModel::isRowSelected(int docRow) const {
    return selected_rows_.contains(docRow);
}

void SubtitleGridModel::beginDragSelection(int visibleRow, bool ctrl, bool shift) {
    const int doc = docRowForVisibleRow(visibleRow);
    if (doc < 0)
        return;

    if (shift) {
        drag_mode_ = ctrl ? DragRangeAdd : DragRangeReplace;
        drag_anchor_doc_row_ = (anchor_row_ >= 0 && anchor_row_ < lineCount()) ? anchor_row_ : doc;
        drag_base_selection_ = ctrl ? selected_rows_ : QSet<int>{};
        updateDragSelection(visibleRow);
        return;
    }

    if (ctrl) {
        toggleSelect(doc);
        drag_mode_ = DragRangeAdd;
        drag_anchor_doc_row_ = doc;
        drag_base_selection_ = selected_rows_;
        return;
    }

    selectOnly(doc);
    drag_mode_ = DragRangeReplace;
    drag_anchor_doc_row_ = doc;
    drag_base_selection_.clear();
}

void SubtitleGridModel::updateDragSelection(int visibleRow) {
    if (drag_mode_ == DragNone || rowCount() <= 0 || all_rows_.empty())
        return;

    visibleRow = std::clamp(visibleRow, 0, rowCount() - 1);
    const int doc = docRowForVisibleRow(visibleRow);
    if (doc < 0)
        return;

    const int anchor = std::clamp(drag_anchor_doc_row_, 0, int(all_rows_.size()) - 1);
    const int lo = std::min(anchor, doc);
    const int hi = std::max(anchor, doc);

    QSet<int> selection = (drag_mode_ == DragRangeAdd) ? drag_base_selection_ : QSet<int>{};
    for (int i = lo; i <= hi; ++i)
        selection.insert(i);

    anchor_row_ = anchor;
    applySelection(selection, doc);
}

void SubtitleGridModel::endDragSelection() {
    drag_mode_ = DragNone;
    drag_anchor_doc_row_ = -1;
    drag_base_selection_.clear();
}

void SubtitleGridModel::extendSelectionByVisibleRow(int direction) {
    if (!rowCount())
        return;
    const int representative = folds_.visibleRepresentative(active_row_);
    const int visible = std::max(0, visibleRowForDocRow(representative));
    selectRangeVisible(std::clamp(visible + direction, 0, rowCount() - 1));
}

void SubtitleGridModel::selectRangeVisible(int visibleRow) {
    // Like wx, select the document interval between the two visible rows.
    if (const int doc = docRowForVisibleRow(visibleRow); doc >= 0)
        selectRange(doc);
}

void SubtitleGridModel::restoreActiveRow(int docRow) {
    if (const int visible = folds_.visibleRepresentative(docRow); visible >= 0)
        selectOnly(visible);
}

bool SubtitleGridModel::hasFolds() const {
    return folds_.hasMarkers();
}

bool SubtitleGridModel::selectionHasFolds() const {
    return std::any_of(selected_rows_.begin(), selected_rows_.end(), [this](int doc) {
        const auto *row = folds_.row(doc);
        return row && row->innermost >= 0;
    });
}

std::vector<int> SubtitleGridModel::selectedFoldIndices() const {
    std::vector<int> result;
    for (int doc : selected_rows_) {
        if (const auto *row = folds_.row(doc); row && row->innermost >= 0)
            result.push_back(row->innermost);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

void SubtitleGridModel::commitFoldChange(const char *description) {
    aegisub_qt::commit(file_, description, AssFile::COMMIT_FOLD);
}

void SubtitleGridModel::ensureRowVisible(int docRow) {
    if (!file_ || !dialogueAt(docRow) || visibleRowForDocRow(docRow) >= 0)
        return;
    std::vector<int> targets;
    // A nested opener is itself visible when only its own fold is closed.
    for (int index = folds_.row(docRow)->parent; const auto *fold = folds_.fold(index); index = fold->parent) {
        if (fold->collapsed)
            targets.push_back(index);
    }
    if (folds_.setCollapsed(*file_, targets, false))
        commitFoldChange("Open folds");
}

bool SubtitleGridModel::createFoldFromSelection() {
    if (!file_ || selectionCount() < 2)
        return false;
    const auto first = *std::min_element(selected_rows_.begin(), selected_rows_.end());
    const auto last = *std::max_element(selected_rows_.begin(), selected_rows_.end());
    const bool changed = folds_.create(*file_, first, last);
    // Native Create selects the first endpoint even when the candidate is rejected.
    selectOnly(first);
    if (changed)
        commitFoldChange("Add fold");
    return changed;
}

void SubtitleGridModel::toggleFolds(const std::vector<int> &indices) {
    if (file_ && folds_.toggleCollapsed(*file_, indices))
        commitFoldChange("Toggle folds");
}

void SubtitleGridModel::toggleFoldsForSelection() {
    toggleFolds(selectedFoldIndices());
}

void SubtitleGridModel::toggleFoldAtDocRow(int docRow) {
    if (const auto *row = folds_.row(docRow); row && row->innermost >= 0)
        toggleFolds({row->innermost});
}

void SubtitleGridModel::clearFoldsForSelection() {
    if (file_ && folds_.clearAtRows(*file_, {selected_rows_.begin(), selected_rows_.end()}))
        commitFoldChange("Clear folds");
}

void SubtitleGridModel::openAllFolds() {
    if (file_ && folds_.setAllCollapsed(*file_, false))
        commitFoldChange("Open all folds");
}

void SubtitleGridModel::closeAllFolds() {
    if (file_ && folds_.setAllCollapsed(*file_, true))
        commitFoldChange("Close all folds");
}

void SubtitleGridModel::clearAllFolds() {
    if (file_ && folds_.clearAll(*file_))
        commitFoldChange("Clear all folds");
}

const QSet<int> &SubtitleGridModel::selectedRows() const {
    return selected_rows_;
}

QList<int> SubtitleGridModel::sortedSelectedRows() const {
    QList<int> rows = selected_rows_.values();
    std::sort(rows.begin(), rows.end());
    return rows;
}

AssDialogue *SubtitleGridModel::getActiveDialogue() {
    if (active_row_ < 0 || active_row_ >= int(all_rows_.size()))
        return nullptr;
    return all_rows_[size_t(active_row_)];
}

AssDialogue *SubtitleGridModel::dialogueAt(int row) const {
    if (row < 0 || row >= int(all_rows_.size()))
        return nullptr;
    return all_rows_[size_t(row)];
}

void SubtitleGridModel::applySelection(const QSet<int> &selection, int active) {
    const bool selection_changed = selected_rows_ != selection;
    std::vector<int> changed_vis;
    if (selection_changed && rowCount() > 0) {
        for (int doc : selected_rows_) {
            if (!selection.contains(doc)) {
                if (const int vis = visibleRowForDocRow(doc); vis >= 0)
                    changed_vis.push_back(vis);
            }
        }
        for (int doc : selection) {
            if (!selected_rows_.contains(doc)) {
                if (const int vis = visibleRowForDocRow(doc); vis >= 0)
                    changed_vis.push_back(vis);
            }
        }
    }
    selected_rows_ = selection;

    const int previous = active_row_;
    active_row_ = active;

    if (selection_changed) {
        emit selectionCountChanged();
        emitDataChangedForVisibleRows(changed_vis, {SelectedRole});
        emit selectionHasFoldsChanged();
    }
    emitActiveChanged(previous);
}

void SubtitleGridModel::setAutomationSelection(const QList<int> &rows, int active) {
    QSet<int> selection;
    for (int row : rows)
        if (row >= 0 && row < lineCount()) selection.insert(row);
    if (active < 0 || active >= lineCount())
        active = selection.isEmpty() ? (lineCount() ? 0 : -1) : *std::min_element(selection.begin(), selection.end());
    ensureRowVisible(active);
    if (active >= 0) selection.insert(active);
    anchor_row_ = active;
    applySelection(selection, active);
}

void SubtitleGridModel::setToolSelection(QSet<int> rows) {
    rows.removeIf([this](int row) { return row < 0 || row >= lineCount(); });
    int active = active_row_;
    if (!rows.isEmpty() && !rows.contains(active))
        active = *std::min_element(rows.cbegin(), rows.cend());
    ensureRowVisible(active);
    anchor_row_ = active;
    applySelection(rows, active);
}

void SubtitleGridModel::selectOnly(int row) {
    QSet<int> selection;
    if (row >= 0)
        selection.insert(row);
    anchor_row_ = row;
    applySelection(selection, row);
}

void SubtitleGridModel::selectSingle(int row) {
    if (row < -1 || row >= int(all_rows_.size()))
        row = -1;
    ensureRowVisible(row);
    selectOnly(row);
}

void SubtitleGridModel::toggleSelect(int row) {
    if (row < 0 || row >= int(all_rows_.size()))
        return;

    QSet<int> selection = selected_rows_;
    if (selection.contains(row))
        selection.remove(row);
    else
        selection.insert(row);

    // Keep at least one line selected while the grid has lines.
    if (selection.isEmpty())
        selection.insert(row);

    int active = row;
    if (!selection.contains(active))
        active = *std::min_element(selection.begin(), selection.end());

    ensureRowVisible(active);
    anchor_row_ = row;
    applySelection(selection, active);
}

void SubtitleGridModel::selectRange(int row) {
    if (all_rows_.empty())
        return;

    row = std::clamp(row, 0, int(all_rows_.size()) - 1);
    ensureRowVisible(row);
    const int anchor = (anchor_row_ >= 0 && anchor_row_ < int(all_rows_.size())) ? anchor_row_ : row;
    const int lo = std::min(anchor, row);
    const int hi = std::max(anchor, row);

    QSet<int> selection;
    for (int i = lo; i <= hi; ++i)
        selection.insert(i);

    // The anchor stays where the range started, so a further Shift+Click grows
    // or shrinks the same range.
    anchor_row_ = anchor;
    applySelection(selection, row);
}

void SubtitleGridModel::selectAll() {
    const int count = int(all_rows_.size());
    if (count == 0)
        return;

    QSet<int> selection;
    for (int i = 0; i < count; ++i)
        selection.insert(i);

    const int active = (active_row_ >= 0 && active_row_ < count) ? active_row_ : 0;
    if (anchor_row_ < 0 || anchor_row_ >= count)
        anchor_row_ = active;
    applySelection(selection, active);
}

void SubtitleGridModel::selectVisibleOnVideoFrame() {
    if (!video_vm_ || !video_vm_->hasVideo())
        return;
    video_vm_->stopPlayback();
    const int frame = video_vm_->currentFrame();
    if (frame < 0)
        return;

    QSet<int> selection;
    int first = -1;
    for (int row = 0; row < int(all_rows_.size()); ++row) {
        const AssDialogue *line = all_rows_[size_t(row)];
        if (video_vm_->frameAtTimeMs(int(line->Start), false) <= frame
            && video_vm_->frameAtTimeMs(int(line->End), true) >= frame) {
            if (first < 0)
                first = row;
            selection.insert(row);
        }
    }

    if (first >= 0) {
        ensureRowVisible(first);
        anchor_row_ = first;
        applySelection(selection, first);
    } else {
        applySelection(selection, active_row_);
    }
}

void SubtitleGridModel::setActiveRow(int row) {
    if (row < -1 || row >= int(all_rows_.size()))
        row = -1;

    selectSingle(row);
}

void SubtitleGridModel::notifyRowUpdated(int row) {
    const int visible = visibleRowForDocRow(row);
    if (visible >= 0)
        emit dataChanged(index(visible), index(visible));
}

int SubtitleGridModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(visible_to_doc_.size());
}

void SubtitleGridModel::setTagDisplayMode(int mode) {
    if (mode < ShowTags || mode > HideTags || tag_display_mode_ == mode)
        return;
    tag_display_mode_ = mode;
    emit tagDisplayModeChanged();
    notifyDisplayTextChanged();
}

void SubtitleGridModel::cycleTagDisplayMode() {
    setTagDisplayMode((tag_display_mode_ + 1) % 3);
}

void SubtitleGridModel::setHideOverridesChar(const QString &marker) {
    if (hide_overrides_char_ == marker)
        return;
    hide_overrides_char_ = marker;
    emit hideOverridesCharChanged();
    if (tag_display_mode_ == SimplifyTags)
        notifyDisplayTextChanged();
}

void SubtitleGridModel::notifyDisplayTextChanged() {
    if (rowCount())
        emit dataChanged(index(0), index(rowCount() - 1), {DisplayTextRole});
}

QString SubtitleGridModel::formatDisplayText(const QString &text) const {
    if (tag_display_mode_ == ShowTags)
        return text;

    QString display;
    display.reserve(text.size());
    qsizetype start = 0;
    while (true) {
        const auto open = text.indexOf(QLatin1Char('{'), start);
        const auto close = open < 0 ? -1 : text.indexOf(QLatin1Char('}'), open + 1);
        if (close < 0)
            break;
        display += QStringView(text).sliced(start, open - start);
        if (tag_display_mode_ == SimplifyTags)
            display += hide_overrides_char_;
        start = close + 1;
    }
    display += QStringView(text).sliced(start);
    return display;
}

QVariant SubtitleGridModel::data(const QModelIndex &index, int role) const {
    const int doc = index.isValid() ? docRowForVisibleRow(index.row()) : -1;
    const AssDialogue *line = dialogueAt(doc);
    if (!line)
        return {};
    switch (role) {
        case RowNumberRole:
            return doc + 1;
        case DocRowRole:
            return doc;
        case ActiveRole:
            return doc == active_row_;
        case FoldRole:
        case FoldDepthRole:
        case FoldedHiddenCountRole: {
            const auto *row = folds_.row(doc);
            if (!row)
                return 0;
            if (role == FoldDepthRole)
                return row->depth - int(row->start);
            const auto *fold = row->start ? folds_.fold(row->innermost) : nullptr;
            if (role == FoldedHiddenCountRole)
                return fold && fold->collapsed ? fold->end - fold->start : 0;
            if (fold)
                return fold->collapsed ? StartCollapsed : StartOpen;
            return row->end ? EndFold : row->parent >= 0 ? InsideFold : NoFold;
        }
        case LayerRole:
            return line->Layer;
        case StartTimeRole:
            return QString::fromStdString(line->Start.GetAssFormatted());
        case EndTimeRole:
            return QString::fromStdString(line->End.GetAssFormatted());
        case StyleRole:
            return QString::fromStdString(line->Style.get());
        case ActorRole:
            return QString::fromStdString(line->Actor.get());
        case EffectRole:
            return QString::fromStdString(line->Effect.get());
        case TextRole:
            return QString::fromStdString(line->Text.get());
        case DisplayTextRole:
            return formatDisplayText(QString::fromStdString(line->Text.get()));
        case CpsRole: {
            const int duration = line->End - line->Start;
            const auto &text = line->Text.get();
            // Match the original grid's short-duration, byte-count and display guards.
            if (duration <= 100 || text.size() > static_cast<size_t>(duration))
                return -1;
            int flags = agi::IGNORE_BLOCKS;
            if (cps_ignore_whitespace_) flags |= agi::IGNORE_WHITESPACE;
            if (cps_ignore_punctuation_) flags |= agi::IGNORE_PUNCTUATION;
            const auto cps = agi::CharacterCount(text, flags) * 1000 / duration;
            return cps > 100 ? -1 : static_cast<int>(cps);
        }
        case CommentRole:
            return line->Comment;
        case SelectedRole:
            return selected_rows_.contains(doc);
        case InFrameRole: {
            if (!highlight_in_frame_ || !video_vm_ || !video_vm_->hasVideo())
                return false;
            const int frame = video_vm_->currentFrame();
            if (frame < 0)
                return false;
            return video_vm_->frameAtTimeMs(int(line->Start), false) <= frame
                && video_vm_->frameAtTimeMs(int(line->End), true) >= frame;
        }
        case CollisionRole: {
            const AssDialogue *active = dialogueAt(active_row_);
            return active && line != active && line->CollidesWith(active);
        }
        default:
            return {};
    }
}

QHash<int, QByteArray> SubtitleGridModel::roleNames() const {
    return {
        { RowNumberRole, "rowNumber" },
        { LayerRole, "layer" },
        { StartTimeRole, "startTime" },
        { EndTimeRole, "endTime" },
        { StyleRole, "styleName" },
        { ActorRole, "actor" },
        { EffectRole, "effect" },
        { TextRole, "text" },
        { DisplayTextRole, "displayText" },
        { CommentRole, "isComment" },
        { SelectedRole, "isSelected" },
        { DocRowRole, "docRow" },
        { ActiveRole, "isActive" },
        { FoldRole, "foldRole" },
        { FoldDepthRole, "foldDepth" },
        { FoldedHiddenCountRole, "foldedHiddenCount" },
        { CpsRole, "cps" },
        { InFrameRole, "inFrame" },
        { CollisionRole, "isCollision" },
    };
}

// ---------------------------------------------------------------------------
// Row operations
// ---------------------------------------------------------------------------

void SubtitleGridModel::commitRowChange(const QString &description, AssDialogue *line) {
    if (!file_)
        return;
    // A fresh amend id (-1) for every operation: each insert/delete is its own
    // undo step, unlike the coalesced text edits of EditBoxViewModel.
    aegisub_qt::commit(file_, toUtf8StdString(description), AssFile::COMMIT_DIAG_ADDREM, -1, line);
}

int SubtitleGridModel::selectLine(AssDialogue *line) {
    const int index = indexOf(line);
    if (index >= 0)
        selectOnly(index);
    return index;
}

int SubtitleGridModel::appendDefaultLine() {
    if (!file_)
        return -1;
    auto *line = new AssDialogue;
    line->End = defaultDurationMs();
    file_->Events.push_back(*line);
    commitRowChange(QStringLiteral("Insert line"), line);
    return selectLine(line);
}

int SubtitleGridModel::insertAtVideoTime(bool after) {
    auto *current = getActiveDialogue();
    if (!file_ || !current || !video_vm_ || !video_vm_->hasVideo() || video_vm_->currentFrame() < 0)
        return -1;

    const int start = std::max(0, video_vm_->timeAtFrameMs(video_vm_->currentFrame(), false));
    auto *line = new AssDialogue;
    line->Style = current->Style;
    line->Start = start;
    line->End = start + defaultDurationMs();
    auto pos = file_->Events.iterator_to(*current);
    if (after)
        ++pos;
    file_->Events.insert(pos, *line);
    commitRowChange(QStringLiteral("Insert line"), line);
    return selectLine(line);
}

int SubtitleGridModel::insertBefore(int row) {
    if (!file_)
        return -1;
    if (all_rows_.empty())
        return appendDefaultLine();

    row = std::clamp(row, 0, int(all_rows_.size()) - 1);
    AssDialogue *current = all_rows_[size_t(row)];

    auto *line = new AssDialogue;
    line->Style = current->Style;
    // Same rule as subtitle/insert/before: end where the current line starts
    // and give it up to the default duration, but never overlap the previous
    // line and never go negative.
    line->End = current->Start;
    agi::Time start = line->End - defaultDurationMs();
    for (auto const &other : file_->Events) {
        if (other.End <= line->End)
            start = std::max<agi::Time>(start, other.End);
    }
    line->Start = std::max<agi::Time>(start, agi::Time(0));

    auto pos = file_->Events.iterator_to(*current);
    file_->Events.insert(pos, *line);

    commitRowChange(QStringLiteral("Insert line before"), line);
    return selectLine(line);
}

int SubtitleGridModel::insertAfter(int row, bool clampToFollowing) {
    if (!file_)
        return -1;
    if (all_rows_.empty())
        return appendDefaultLine();

    row = std::clamp(row, 0, int(all_rows_.size()) - 1);
    AssDialogue *current = all_rows_[size_t(row)];

    auto *line = new AssDialogue;
    line->Style = current->Style;
    // Same rule as subtitle/insert/after: start where the current line ends,
    // optionally limiting the duration so it does not run into a later line.
    line->Start = current->End;
    agi::Time end = line->Start + defaultDurationMs();
    if (clampToFollowing) {
        for (auto const &other : file_->Events) {
            if (other.Start >= line->Start)
                end = std::min<agi::Time>(end, other.Start);
        }
    }
    line->End = std::max<agi::Time>(end, line->Start);

    auto pos = file_->Events.iterator_to(*current);
    file_->Events.insert(++pos, *line);

    commitRowChange(QStringLiteral("Insert line after"), line);
    return selectLine(line);
}

int SubtitleGridModel::duplicateRow(int row) {
    if (!file_ || row < 0 || row >= int(all_rows_.size()))
        return -1;

    AssDialogue *source = all_rows_[size_t(row)];
    // Same as edit/line/duplicate: a plain deep copy inserted right after.
    auto *copy = new AssDialogue(*source);

    auto pos = file_->Events.iterator_to(*source);
    file_->Events.insert(++pos, *copy);

    commitRowChange(QStringLiteral("Duplicate line"), copy);
    return selectLine(copy);
}

int SubtitleGridModel::duplicateSelectedRows() {
    if (!file_ || all_rows_.empty())
        return 0;

    QList<int> selected = sortedSelectedRows();
    if (selected.isEmpty()) {
        if (active_row_ < 0)
            return 0;
        selected << active_row_;
    }

    // Take the pointers first: the row indices shift with every insert, the
    // AssDialogue pointers do not.
    std::vector<AssDialogue *> targets;
    for (int row : selected) {
        if (row >= 0 && row < int(all_rows_.size()))
            targets.push_back(all_rows_[size_t(row)]);
    }
    if (targets.empty())
        return 0;

    std::vector<AssDialogue *> copies;
    for (auto *source : targets) {
        auto *copy = new AssDialogue(*source);
        auto pos = file_->Events.iterator_to(*source);
        file_->Events.insert(++pos, *copy);
        copies.push_back(copy);
    }

    // One commit for the whole batch: a single Ctrl+Z undoes all copies.
    commitRowChange(QStringLiteral("Duplicate lines"));

    QSet<int> selection;
    for (auto *copy : copies) {
        const int index = indexOf(copy);
        if (index >= 0)
            selection.insert(index);
    }

    int active = -1;
    if (!selection.isEmpty())
        active = *std::min_element(selection.begin(), selection.end());
    anchor_row_ = active;
    applySelection(selection, active);

    return int(copies.size());
}

void SubtitleGridModel::deleteRow(int row) {
    if (!file_ || all_rows_.empty())
        return;

    row = std::clamp(row, 0, int(all_rows_.size()) - 1);
    AssDialogue *target = all_rows_[size_t(row)];

    // Unlink first and keep alive until commit listeners have processed the removal.
    file_->Events.erase(file_->Events.iterator_to(*target));
    std::unique_ptr<AssDialogue> removed(target);

    // edit/line/delete in the wx frontend always leaves at least one line.
    if (file_->Events.empty()) {
        auto *replacement = new AssDialogue;
        replacement->End = defaultDurationMs();
        file_->Events.push_back(*replacement);
    }

    commitRowChange(QStringLiteral("Delete line"));

    // Commit rebuilt all_rows_; land on the line which took the deleted one's place,
    // or on the previous line when the last row went away.
    selectOnly(all_rows_.empty() ? -1 : std::min(row, int(all_rows_.size()) - 1));
}

int SubtitleGridModel::deleteSelectedRows() {
    return deleteSelectedRows(QStringLiteral("Delete lines"));
}

int SubtitleGridModel::deleteSelectedRows(const QString &description) {
    if (!file_ || all_rows_.empty())
        return 0;

    QList<int> selected = sortedSelectedRows();
    if (selected.isEmpty()) {
        if (active_row_ < 0)
            return 0;
        selected << active_row_;
    }

    std::vector<AssDialogue *> targets;
    for (int row : selected) {
        if (row >= 0 && row < int(all_rows_.size()))
            targets.push_back(all_rows_[size_t(row)]);
    }
    if (targets.empty())
        return 0;

    // Keep removed rows alive until all commit listeners have seen the change.
    std::vector<std::unique_ptr<AssDialogue>> removed;
    removed.reserve(targets.size());
    for (auto *target : targets) {
        file_->Events.erase(file_->Events.iterator_to(*target));
        removed.emplace_back(target);
    }

    if (file_->Events.empty()) {
        auto *replacement = new AssDialogue;
        replacement->End = defaultDurationMs();
        file_->Events.push_back(*replacement);
    }

    commitRowChange(description);
    selectOnly(std::min(selected.first(), lineCount() - 1));
    return int(targets.size());
}

QSet<AssDialogue *> SubtitleGridModel::selectedDialogues() const {
    QSet<AssDialogue *> selection;
    for (int row : selected_rows_) {
        if (auto *line = dialogueAt(row))
            selection.insert(line);
    }
    return selection;
}

void SubtitleGridModel::selectDialogues(const QSet<AssDialogue *> &selection,
                                        AssDialogue *active, AssDialogue *anchor) {
    QSet<int> indices;
    for (int row = 0; row < lineCount(); ++row) {
        if (selection.contains(dialogueAt(row)))
            indices.insert(row);
    }
    const int active_index = indexOf(active);
    anchor_row_ = anchor ? indexOf(anchor) : active_index;
    applySelection(indices, active_index);
}

bool SubtitleGridModel::copySelectionToClipboard() const {
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;

    QStringList entries;
    for (int row : sortedSelectedRows()) {
        if (const auto *line = dialogueAt(row))
            entries.append(QString::fromStdString(line->GetEntryData()));
    }
    if (entries.isEmpty())
        return false;

    clipboard->setText(entries.join(QLatin1Char('\n')));
    return true;
}

void SubtitleGridModel::copySelectedRows() {
    copySelectionToClipboard();
}

void SubtitleGridModel::cutSelectedRows() {
    if (copySelectionToClipboard())
        deleteSelectedRows(QStringLiteral("Cut lines"));
}

void SubtitleGridModel::pasteRows() {
    auto *clipboard = QGuiApplication::clipboard();
    if (!file_ || !clipboard)
        return;

    QString data = clipboard->text();
    data.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    data.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const auto entries = data.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    auto pos = file_->Events.end();
    if (auto *active = getActiveDialogue()) {
        pos = file_->Events.iterator_to(*active);
        ++pos;
    }
    QSet<AssDialogue *> pasted;
    AssDialogue *first = nullptr;

    for (const auto &entry : entries) {
        const auto text = toUtf8StdString(entry);
        std::unique_ptr<AssDialogue> line;
        if (entry.startsWith(QLatin1String("Dialogue:")) || entry.startsWith(QLatin1String("Comment:"))) {
            auto raw = text;
            const auto field = raw.find(':') + 1;
            if (field == raw.size() || raw[field] != ' ')
                raw.insert(field, 1, ' ');
            try {
                line = std::make_unique<AssDialogue>(raw);
            } catch (const agi::Exception &) {
                // Keep malformed ASS clipboard entries as plain text.
            } catch (const std::bad_cast &) {
                // Numeric ASS fields use boost::lexical_cast.
            }
        }
        if (!line) {
            line = std::make_unique<AssDialogue>();
            line->End = 0;
            line->Text = text;
        }
        if (!first)
            first = line.get();
        pasted.insert(line.get());
        file_->Events.insert(pos, *line.release());
    }
    if (!first)
        return;

    commitRowChange(QStringLiteral("Paste lines"));
    selectDialogues(pasted, first);
}

void SubtitleGridModel::splitAtVideoFrame(bool keepBefore) {
    if (!file_ || !video_vm_ || !video_vm_->hasVideo())
        return;
    const int frame = video_vm_->currentFrame();
    if (frame < 0)
        return;

    const auto selected = sortedSelectedRows();
    QSet<AssDialogue *> copies;
    AssDialogue *first = nullptr;
    for (qsizetype begin = 0; begin < selected.size();) {
        qsizetype end = begin + 1;
        while (end < selected.size() && selected[end] == selected[end - 1] + 1)
            ++end;

        // Keep each contiguous block of copies after its original block.
        auto pos = file_->Events.iterator_to(*dialogueAt(selected[end - 1]));
        ++pos;
        for (; begin < end; ++begin) {
            auto *source = dialogueAt(selected[begin]);
            auto *copy = new AssDialogue(*source);
            const int start_frame = video_vm_->frameAtTimeMs(source->Start, false);
            const int end_frame = video_vm_->frameAtTimeMs(source->End, true);
            if (frame < start_frame || frame > end_frame) {
                copy->Start = video_vm_->timeAtFrameMs(frame, false);
                copy->End = video_vm_->timeAtFrameMs(frame, true);
            } else {
                source->End = video_vm_->timeAtFrameMs(frame - (keepBefore ? 1 : 0), true);
                copy->Start = video_vm_->timeAtFrameMs(frame + (keepBefore ? 0 : 1), false);
            }
            file_->Events.insert(pos, *copy);
            copies.insert(copy);
            if (!first)
                first = copy;
        }
    }
    if (!first)
        return;

    aegisub_qt::commit(file_, "Split lines", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_TIME);
    selectDialogues(copies, first);
}

void SubtitleGridModel::joinSelectedRows(bool concatenate) {
    const auto selected = sortedSelectedRows();
    if (!file_ || selected.size() < 2)
        return;

    auto *first = dialogueAt(selected.first());
    std::string text;
    if (concatenate)
        text = first->Text.get();
    std::vector<std::unique_ptr<AssDialogue>> removed;
    removed.reserve(size_t(selected.size() - 1));
    for (qsizetype i = 1; i < selected.size(); ++i) {
        auto *line = dialogueAt(selected[i]);
        if (concatenate) {
            text += "\\N";
            text += line->Text.get();
        }
        first->Start = std::min(first->Start, line->Start);
        first->End = std::max(first->End, line->End);
        file_->Events.erase(file_->Events.iterator_to(*line));
        removed.emplace_back(line);
    }
    if (concatenate)
        first->Text = text;

    aegisub_qt::commit(file_, "Join lines", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);
    selectLine(first);
}

void SubtitleGridModel::joinSelectedRowsAsKaraoke() {
    const auto rows = sortedSelectedRows();
    if (!file_ || rows.size() < 2)
        return;

    auto *first = dialogueAt(rows.front());
    auto end = first->End;
    std::string text;
    std::vector<std::unique_ptr<AssDialogue>> removed;
    for (const int row : rows) {
        auto *line = dialogueAt(row);
        text += "{\\k" + std::to_string((line->End - line->Start) / 10) + "}" + line->Text.get();
        end = std::max(end, line->End);
        if (line != first) {
            file_->Events.erase(file_->Events.iterator_to(*line));
            removed.emplace_back(line);
        }
    }
    first->Text = std::move(text);
    first->End = end;
    aegisub_qt::commit(file_, "join as karaoke", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);
    selectDialogues({first}, first);
}

void SubtitleGridModel::splitSelectedRowsByKaraoke() {
    const auto selected = sortedSelectedRows();
    if (!file_ || selected.isEmpty())
        return;

    std::vector<AssDialogue *> targets;
    targets.reserve(size_t(selected.size()));
    for (const int row : selected) {
        if (auto *line = dialogueAt(row))
            targets.push_back(line);
    }
    if (targets.empty())
        return;

    AssKaraoke kara;
    QSet<AssDialogue *> new_sel;
    AssDialogue *first_new = nullptr;
    std::vector<std::unique_ptr<AssDialogue>> to_delete;

    for (auto *line : targets) {
        kara.SetLine(line);
        if (kara.size() < 2)
            continue;

        for (auto const &syl : kara) {
            auto *new_line = new AssDialogue(*line);
            new_line->Start = syl.start_time;
            new_line->End = syl.start_time + syl.duration;
            new_line->Text = syl.GetText(false);
            file_->Events.insert(file_->Events.iterator_to(*line), *new_line);
            new_sel.insert(new_line);
            if (!first_new)
                first_new = new_line;
        }

        file_->Events.erase(file_->Events.iterator_to(*line));
        to_delete.emplace_back(line);
    }

    if (to_delete.empty())
        return;

    aegisub_qt::commit(file_, "splitting", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);
    selectDialogues(new_sel, first_new, first_new);
}

namespace {
std::string trimRecombineText(std::string text) {
    static const boost::regex edges(R"(^( |\t|\\[nNh])+|( |\t|\\[nNh])+$)");
    return boost::regex_replace(text, edges, "");
}

void expandRecombinedTime(AssDialogue *source, AssDialogue *target) {
    target->Start = std::min(target->Start, source->Start);
    target->End = std::max(target->End, source->End);
}

bool peelRecombineText(AssDialogue *whole, AssDialogue *part, bool prefix) {
    const auto &text = whole->Text.get();
    const auto &fragment = part->Text.get();
    if (prefix ? !boost::starts_with(text, fragment) : !boost::ends_with(text, fragment))
        return false;
    whole->Text = trimRecombineText(prefix ? text.substr(fragment.size())
                                          : text.substr(0, text.size() - fragment.size()));
    expandRecombinedTime(whole, part);
    return true;
}
}

void SubtitleGridModel::recombineSelectedRows() {
    if (!file_ || selectionCount() < 2)
        return;
    const auto selected = selectedDialogues();
    auto *active = getActiveDialogue();
    std::set<AssDialogue *> orderedSet(selected.begin(), selected.end());
    std::vector<AssDialogue *> lines(orderedSet.begin(), orderedSet.end());
    std::sort(lines.begin(), lines.end(), [](auto *a, auto *b) { return a->Start < b->Start; });

    std::vector<std::unique_ptr<AssDialogue>> removed;
    const auto remove = [&](AssDialogue *line) {
        file_->Events.erase(file_->Events.iterator_to(*line));
        removed.emplace_back(line);
    };
    for (auto *line : lines)
        line->Text = trimRecombineText(line->Text.get());

    const auto last = lines.end() - 1;
    for (auto current = lines.begin(); current != last; ++current) {
        auto *first = *current;
        auto next = current + 1;
        if (first->Text == (*next)->Text) {
            expandRecombinedTime(first, *next);
            remove(first);
            continue;
        }
        if (first->Text.get().empty()) {
            remove(first);
            continue;
        }
        if (next == last && (*next)->Text.get().empty()) {
            remove(*next);
            continue;
        }
        while (next <= last && peelRecombineText(*next, first, true)) ++next;
        while (next <= last && peelRecombineText(*next, first, false)) ++next;
        while (next <= last && peelRecombineText(first, *next, false)) ++next;
        while (next <= last && peelRecombineText(first, *next, true)) ++next;
    }

    std::set<AssDialogue *> surviving;
    QSet<AssDialogue *> selection;
    for (auto &line : file_->Events) {
        surviving.insert(&line);
        if (selected.contains(&line))
            selection.insert(&line);
    }
    if (selection.isEmpty() && !surviving.empty())
        selection.insert(*surviving.begin());
    if (!selection.contains(active))
        active = selection.isEmpty() ? nullptr : *std::min_element(selection.begin(), selection.end(), std::less<AssDialogue *>{});

    aegisub_qt::commit(file_, "combining", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);
    selectDialogues(selection, active);
}

void SubtitleGridModel::snapToVideo(bool start) {
    if (!file_ || !video_vm_ || !video_vm_->hasVideo())
        return;
    const int frame = video_vm_->currentFrame();
    if (frame < 0)
        return;

    const agi::Time frame_start = video_vm_->timeAtFrameMs(frame, false);
    const agi::Time frame_end = video_vm_->timeAtFrameMs(frame, true);
    bool changed = false;
    for (auto *line : selectedDialogues()) {
        const auto new_start = start ? frame_start : std::min(line->Start, frame_start);
        const auto new_end = start ? std::max(line->End, frame_end) : frame_end;
        if (line->Start != new_start || line->End != new_end) {
            line->Start = new_start;
            line->End = new_end;
            changed = true;
        }
    }
    if (changed)
        aegisub_qt::commit(file_, "Snap to video", AssFile::COMMIT_DIAG_TIME);
}

void SubtitleGridModel::snapSelectionToRange(int startMs, int endMs) {
    if (!file_ || endMs < startMs)
        return;

    // The wx command passes TimeAtFrame(0, START) through unchanged, which is
    // slightly negative; clamp it the way the keyframe millisecond table is
    // clamped so an ASS file never receives a negative time.
    const agi::Time start(std::max(0, startMs));
    const agi::Time end(std::max(startMs, endMs));
    bool changed = false;
    for (auto *line : selectedDialogues()) {
        if (line->Start != start || line->End != end) {
            line->Start = start;
            line->End = end;
            changed = true;
        }
    }
    if (changed)
        aegisub_qt::commit(file_, "snap to scene", AssFile::COMMIT_DIAG_TIME);
}

void SubtitleGridModel::makeTimesContinuous(bool changeStart) {
    const auto selected = sortedSelectedRows();
    if (!file_ || selected.size() < 2)
        return;
    // As in wx, adjoin only a contiguous selection.
    if (selected.last() - selected.first() + 1 != selected.size())
        return;

    bool changed = false;
    for (int row = selected.first() + 1; row <= selected.last(); ++row) {
        auto *previous = dialogueAt(row - 1);
        auto *current = dialogueAt(row);
        auto &target = changeStart ? current->Start : previous->End;
        const auto source = changeStart ? previous->End : current->Start;
        if (target != source) {
            target = source;
            changed = true;
        }
    }
    if (changed)
        aegisub_qt::commit(file_, "Make times continuous", AssFile::COMMIT_DIAG_TIME);
}

namespace {
AssFile::CompFunc lineComparator(int field) {
    switch (field) {
        case SubtitleGridModel::SortStart: return AssFile::CompStart;
        case SubtitleGridModel::SortEnd: return AssFile::CompEnd;
        case SubtitleGridModel::SortStyle: return AssFile::CompStyle;
        case SubtitleGridModel::SortActor: return AssFile::CompActor;
        case SubtitleGridModel::SortEffect: return AssFile::CompEffect;
        case SubtitleGridModel::SortLayer: return AssFile::CompLayer;
        case SubtitleGridModel::SortText: return AssFile::CompText;
        case SubtitleGridModel::SortStrippedText: return AssFile::CompTextStripped;
        default: return nullptr;
    }
}
} // namespace

void SubtitleGridModel::sortAllLines(int field) {
    const auto compare = lineComparator(field);
    if (!file_ || !compare || lineCount() < 2)
        return;
    setLastSortField(field);
    if (std::is_sorted(all_rows_.begin(), all_rows_.end(), [compare](auto *left, auto *right) {
            return compare(*left, *right);
        }))
        return;

    QScopedValueRollback<bool> guard(in_sort_all_, true);
    file_->Sort(compare);
    aegisub_qt::commit(file_, "Sort lines", AssFile::COMMIT_ORDER);
}

void SubtitleGridModel::sortSelectedLines(int field) {
    const auto compare = lineComparator(field);
    if (!file_ || !compare || selectionCount() < 2)
        return;

    std::vector<AssDialogue *> order;
    QHash<AssDialogue *, size_t> positions;
    for (const int row : sortedSelectedRows()) {
        auto *line = dialogueAt(row);
        positions.insert(line, order.size());
        order.push_back(line);
    }
    auto sorted = order;
    std::stable_sort(sorted.begin(), sorted.end(), [compare](auto *left, auto *right) {
        return compare(*left, *right);
    });
    if (sorted == order)
        return;

    // Swap only selected slots in the intrusive list, including across gaps.
    for (size_t i = 0; i < order.size(); ++i) {
        auto *wanted = sorted[i];
        if (wanted == order[i])
            continue;
        const size_t from = positions.value(wanted);
        order[i]->swap_nodes(*wanted);
        positions[order[i]] = from;
        positions[wanted] = i;
        std::swap(order[i], order[from]);
    }
    aegisub_qt::commit(file_, "Sort selected lines", AssFile::COMMIT_ORDER);
}

void SubtitleGridModel::swapSelectedLines() {
    if (!file_ || selectionCount() != 2)
        return;
    const auto selected = sortedSelectedRows();
    dialogueAt(selected.front())->swap_nodes(*dialogueAt(selected.back()));
    aegisub_qt::commit(file_, "Swap lines", AssFile::COMMIT_ORDER);
}

void SubtitleGridModel::shiftSelectionToCurrentFrame() {
    if (!file_ || !video_vm_ || !video_vm_->hasVideo() || video_vm_->currentFrame() < 0)
        return;
    const auto selected = sortedSelectedRows();
    if (selected.isEmpty())
        return;

    // Use the first selected row in script order, not the last focused row.
    const int target = agi::Time(video_vm_->currentTimeMs());
    const int delta = target - int(dialogueAt(selected.front())->Start);
    if (delta == 0)
        return;
    for (const int row : selected) {
        auto *line = dialogueAt(row);
        line->Start = int(line->Start) + delta;
        line->End = int(line->End) + delta;
    }
    aegisub_qt::commit(file_, "Shift to current frame", AssFile::COMMIT_DIAG_TIME);
}

void SubtitleGridModel::moveSelectedRows(int delta) {
    if (!file_ || delta == 0)
        return;

    bool moved = false;
    auto order = all_rows_;
    const auto selected = selectedDialogues();
    const int step = delta < 0 ? 1 : -1;
    for (int row = delta < 0 ? 1 : lineCount() - 2;
         row >= 0 && row < lineCount(); row += step) {
        auto *line = order[size_t(row)];
        auto *neighbor = order[size_t(row - step)];
        if (selected.contains(line) && !selected.contains(neighbor)) {
            line->swap_nodes(*neighbor);
            std::swap(order[size_t(row)], order[size_t(row - step)]);
            moved = true;
        }
    }
    if (moved)
        aegisub_qt::commit(file_, "Move lines", AssFile::COMMIT_ORDER);
}
