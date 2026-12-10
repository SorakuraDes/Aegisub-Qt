// Must come before any Qt header: agi::signal (via ass_file.h) has members
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../../ass_file.h"

#include "styles_vm.h"
#include "undo_manager.h"

#include "../commit_bridge.h"
#include "../qt_path.h"

#include "../../ass_dialogue.h"
// ass_override.h is already pulled in by ass_dialogue.h and has no include
// guard, so it must not be included again here.
#include "../../ass_style.h"
#include "../../ass_style_storage.h"
#include "../../options.h"
#include "../../subtitle_format_ass.h"
#include "../../subtitle_format_srt.h"

#include <libaegisub/charset.h>
#include <libaegisub/color.h>
#include <libaegisub/exception.h>
#include <libaegisub/path.h>
#include <libaegisub/vfr.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopedValueRollback>

#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <string>

namespace {

QString toQString(std::string const &s) {
    return QString::fromUtf8(s.data(), int(s.size()));
}

std::string toStdString(QString const &s) {
    const QByteArray utf8 = s.toUtf8();
    return std::string(utf8.constData(), size_t(utf8.size()));
}

QString colorToHex(const agi::Color &color) {
    return QStringLiteral("#%1%2%3")
        .arg(int(color.r), 2, 16, QChar('0'))
        .arg(int(color.g), 2, 16, QChar('0'))
        .arg(int(color.b), 2, 16, QChar('0'));
}

/// ASS stores alpha inverted (0 = opaque); the UI exposes an opacity instead.
int colorToOpacity(const agi::Color &color) {
    return 255 - int(color.a);
}

void setColorHex(agi::Color &color, const QString &hex) {
    const QColor parsed(hex.trimmed());
    if (!parsed.isValid())
        return;
    color.r = (unsigned char)parsed.red();
    color.g = (unsigned char)parsed.green();
    color.b = (unsigned char)parsed.blue();
}

void setColorOpacity(agi::Color &color, int opacity) {
    color.a = (unsigned char)(255 - std::clamp(opacity, 0, 255));
}

struct TagRenameData {
    const std::string *old_name = nullptr;
    const std::string *new_name = nullptr;
    bool changed = false;
};

/// Callback for AssDialogueBlockOverride::ProcessParameters: rewrites \r<name>.
void renameTag(std::string const &tag, AssOverrideParameter *param, void *user_data) {
    auto *data = static_cast<TagRenameData *>(user_data);
    if (tag != "\\r" || param->GetType() != VariableDataType::TEXT)
        return;
    if (param->Get<std::string>() != *data->old_name)
        return;
    param->Set(*data->new_name);
    data->changed = true;
}

QDir catalogDirectory() {
    return QDir(QString::fromStdWString(config::path->Decode("?user/catalog").wstring()));
}

QString cleanCatalogName(QString name) {
    static const QRegularExpression invalid(QStringLiteral(R"([<>:"/\\|?*\x00-\x1f])"));
    static const QRegularExpression trailing(QStringLiteral(R"([. ]+$)"));
    static const QRegularExpression device(QStringLiteral(
        R"(^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9\x{B9}\x{B2}\x{B3}]|LPT[1-9\x{B9}\x{B2}\x{B3}])(?:\.|$))"),
        QRegularExpression::CaseInsensitiveOption);
    name = name.trimmed();
    name.replace(invalid, QStringLiteral("_"));
    const auto ending = trailing.match(name);
    if (ending.hasMatch())
        name.replace(ending.capturedStart(), ending.capturedLength(), QString(ending.capturedLength(), '_'));
    if (device.match(name).hasMatch()) name.prepend('_');
    return name;
}

std::unique_ptr<AssStyleStorage> readCatalog(const QString &name) {
    auto storage = std::make_unique<AssStyleStorage>();
    storage->Load(aegisub_qt::ToNativePath(catalogDirectory().filePath(name + QStringLiteral(".sty"))));
    return storage;
}

QStringList catalogNames() {
    QStringList result;
    for (const auto &file : catalogDirectory().entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name)) {
        const auto name = file.completeBaseName();
        if (file.suffix() == QStringLiteral("sty") && cleanCatalogName(name) == name)
            result.append(name);
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

bool sameName(const AssStyle &style, const QString &name) {
    return toQString(style.name).compare(name, Qt::CaseInsensitive) == 0;
}

bool styleBefore(const AssStyle &left, const AssStyle &right) {
    return toQString(left.name).compare(toQString(right.name), Qt::CaseInsensitive) < 0;
}

std::vector<int> selectionRows(const QVariantList &selection, size_t size) {
    std::vector<int> result;
    for (const auto &value : selection) {
        bool ok;
        const auto index = value.toInt(&ok);
        if (ok && index >= 0 && size_t(index) < size)
            result.push_back(index);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

constexpr int kCoalesceWindowMs = 1000;

} // namespace

StylesViewModel::StylesViewModel(AssFile *file, UndoManager *undoManager, QObject *parent)
: QObject(parent)
, file_(file)
, undo_manager_(undoManager)
, coalesce_timer_(this)
{
    coalesce_timer_.setSingleShot(true);
    coalesce_timer_.setInterval(kCoalesceWindowMs);
    connect(&coalesce_timer_, &QTimer::timeout, this, [this] { commit_id_ = -1; });

    if (file_)
        commit_connection_ = file_->AddCommitListener(&StylesViewModel::onFileCommitted, this);
    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &StylesViewModel::onRestored);

    refreshStyles(true);
}

StylesViewModel::~StylesViewModel() = default;

void StylesViewModel::loadDefaultCatalog(AssFile &file, const QString &name) {
    if (!config::path || name.isEmpty()) return;
    const auto names = catalogNames();
    for (const auto &existing : names) {
        if (existing.compare(name, Qt::CaseInsensitive) != 0) continue;
        readCatalog(existing)->ReplaceIntoFile(file);
        file.Properties.style_storage = toStdString(existing);
        return;
    }
}

QStringList StylesViewModel::storageNames() const {
    QStringList result;
    if (storage_)
        for (const auto &style : *storage_) result.append(toQString(style->name));
    return result;
}

bool StylesViewModel::openCatalogs() {
    if (!file_ || !config::path) return false;
    catalogs_ = catalogNames();
    if (catalogs_.isEmpty()) return createCatalog(QStringLiteral("Default"));
    const auto saved = toQString(file_->Properties.style_storage);
    for (const auto &name : catalogs_)
        if (name.compare(saved.isEmpty() ? QStringLiteral("Default") : saved, Qt::CaseInsensitive) == 0)
            return selectCatalog(name);
    return selectCatalog(catalogs_.front());
}

bool StylesViewModel::selectCatalog(const QString &name) {
    if (!file_ || !catalogs_.contains(name)) return false;
    try {
        auto loaded = readCatalog(name);
        resetEditing();
        storage_ = std::move(loaded);
        catalog_ = name;
        file_->Properties.style_storage = toStdString(name);
        clearError();
        emit catalogChanged();
        emit storageChanged();
        return true;
    } catch (const agi::Exception &e) {
        setError(toQString(e.GetMessage()));
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
    }
    return false;
}

bool StylesViewModel::createCatalog(const QString &requested) {
    if (!file_ || !config::path) return false;
    const auto name = cleanCatalogName(requested);
    if (name.isEmpty()) {
        setError(QStringLiteral("Storage name cannot be empty"));
        return false;
    }
    const auto names = catalogNames();
    for (const auto &existing : names) {
        if (existing.compare(name, Qt::CaseInsensitive) != 0) continue;
        setError(QStringLiteral("A catalog with that name already exists."));
        return false;
    }
    const auto path = catalogDirectory().filePath(name + QStringLiteral(".sty"));
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink()) {
        setError(QStringLiteral("A catalog with that name already exists."));
        return false;
    }

    try {
        auto created = readCatalog(name);
        if (names.isEmpty() && name == QStringLiteral("Default"))
            created->push_back(std::make_unique<AssStyle>());
        created->Save();
        catalogs_ = catalogNames();
        return selectCatalog(name);
    } catch (const agi::Exception &e) {
        setError(toQString(e.GetMessage()));
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
    }
    return false;
}

bool StylesViewModel::deleteCatalog() {
    if (catalogs_.size() <= 1 || !catalogs_.contains(catalog_)) return false;
    const auto name = catalog_;
    if (!QFile::remove(catalogDirectory().filePath(name + QStringLiteral(".sty")))) {
        setError(QStringLiteral("Could not delete the style storage"));
        return false;
    }
    return openCatalogs();
}

bool StylesViewModel::saveStorage(const std::function<void(AssStyleStorage &)> &edit) {
    if (!storage_) return false;
    try {
        const auto path = catalogDirectory().filePath(catalog_ + QStringLiteral(".sty"));
        if (QFileInfo(path).isSymLink()) {
            setError(QStringLiteral("Could not save the style storage"));
            return false;
        }
        auto next = std::make_unique<AssStyleStorage>();
        next->Load(aegisub_qt::ToNativePath(path));
        next->clear();
        for (const auto &style : *storage_) next->push_back(std::make_unique<AssStyle>(*style));
        edit(*next);
        next->Save();
        storage_ = std::move(next);
        clearError();
        emit storageChanged();
        return true;
    } catch (const agi::Exception &e) {
        setError(toQString(e.GetMessage()));
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
    }
    return false;
}

AssStyle *StylesViewModel::styleAt(bool storage, int index) const {
    if (!storage) return styleAt(index);
    return storage_ && index >= 0 && size_t(index) < storage_->size() ? (*storage_)[size_t(index)] : nullptr;
}

AssStyle *StylesViewModel::findStyle(bool storage, const QString &name) const {
    const size_t size = storage ? (storage_ ? storage_->size() : 0) : styles_.size();
    for (size_t i = 0; i < size; ++i) {
        auto *style = styleAt(storage, int(i));
        if (sameName(*style, name)) return style;
    }
    return nullptr;
}

QString StylesViewModel::uniqueName(bool storage, const QString &base) const {
    if (!findStyle(storage, base)) return base;
    for (int i = 2;; ++i) {
        const auto name = QStringLiteral("%1 %2").arg(base).arg(i);
        if (!findStyle(storage, name)) return name;
    }
}

bool StylesViewModel::beginEdit(bool storage, int index, bool copy) {
    if (!file_ || (storage && !storage_) || editing() || !conflict_name_.isEmpty() || (copy && index < 0)) return false;
    auto *source = styleAt(storage, index);
    if (index >= 0 && !source) return false;

    clearError();
    resetCoalescing();
    draft_storage_ = storage;
    draft_source_ = copy ? nullptr : source;
    draft_ = source ? std::make_unique<AssStyle>(*source) : std::make_unique<AssStyle>();
    if (!draft_source_) {
        const auto base = copy ? QStringLiteral("%1 copy").arg(toQString(source->name)) : QStringLiteral("New Style");
        draft_->name = toStdString(uniqueName(storage, base));
        draft_->UpdateData();
    }
    emit editStateChanged();
    emit styleChanged();
    emit reloadForm();
    return true;
}

void StylesViewModel::cancelEdit() {
    if (!draft_) return;
    draft_.reset();
    draft_source_ = nullptr;
    clearError();
    emit editStateChanged();
    emit styleChanged();
    emit reloadForm();
}

bool StylesViewModel::applyEdit() {
    if (!draft_) return false;
    const auto existing = findStyle(draft_storage_, toQString(draft_->name));
    if (existing && existing != draft_source_) {
        setError(QStringLiteral("A style with this name already exists"));
        return false;
    }
    draft_->UpdateData();
    if (draft_source_ && draft_source_->GetEntryData() == draft_->GetEntryData()) {
        cancelEdit();
        return true;
    }
    if (draft_storage_) {
        const auto source = draft_source_;
        if (!saveStorage([&](AssStyleStorage &next) {
            if (!source) {
                next.push_back(std::make_unique<AssStyle>(*draft_));
                return;
            }
            const auto index = std::find_if(storage_->begin(), storage_->end(),
                [&](const auto &style) { return style.get() == source; }) - storage_->begin();
            *next[size_t(index)] = *draft_;
        })) return false;
        cancelEdit();
        return true;
    }

    const auto name = toQString(draft_->name);
    const auto old = draft_source_ ? draft_source_->name : std::string{};
    const bool renamed = draft_source_ && old != draft_->name;
    if (draft_source_)
        *draft_source_ = *draft_;
    else
        file_->Styles.push_back(*new AssStyle(*draft_));
    if (renamed) renameLineReferences(old, draft_->name);
    cancelEdit();
    commitStyles(QStringLiteral("Edit style"), renamed ? AssFile::COMMIT_DIAG_META : 0);
    setCurrentIndex(style_names_.indexOf(name));
    return true;
}

bool StylesViewModel::deleteStyles(bool storage, const QVariantList &rows) {
    if (!file_ || editing() || !conflict_name_.isEmpty() || (storage && !storage_)) return false;
    const auto selected = selectionRows(rows, storage ? storage_->size() : styles_.size());
    if (selected.empty()) return false;
    if (storage)
        return saveStorage([&](AssStyleStorage &next) {
            for (auto it = selected.rbegin(); it != selected.rend(); ++it) next.Delete(*it);
        });
    if (selected.size() == styles_.size()) {
        setError(QStringLiteral("Cannot delete the last style"));
        return false;
    }
    for (int index : selected) delete styleAt(index);
    commitStyles(QStringLiteral("Delete styles"));
    clearError();
    return true;
}

bool StylesViewModel::sortStyles(bool storage) {
    if (!file_ || editing() || !conflict_name_.isEmpty() || (storage && !storage_)) return false;
    if (storage) {
        const auto compare = [](const auto &a, const auto &b) { return styleBefore(*a, *b); };
        if (std::is_sorted(storage_->begin(), storage_->end(), compare)) return true;
        return saveStorage([&](AssStyleStorage &next) { std::stable_sort(next.begin(), next.end(), compare); });
    }
    if (!std::is_sorted(file_->Styles.begin(), file_->Styles.end(), styleBefore)) {
        file_->Styles.sort(styleBefore);
        commitStyles(QStringLiteral("Sort styles"));
    }
    return true;
}

bool StylesViewModel::copyStyles(bool fromStorage, const QVariantList &rows) {
    if (!storage_) return false;
    StyleCopies copies;
    for (int index : selectionRows(rows, fromStorage ? storage_->size() : styles_.size()))
        copies.push_back(std::make_unique<AssStyle>(*styleAt(fromStorage, index)));
    return startTransfer(!fromStorage, std::move(copies), QStringLiteral("Copy styles"));
}

QStringList StylesViewModel::importNames() const {
    QStringList names;
    for (const auto &style : imported_) names.append(toQString(style->name));
    return names;
}

bool StylesViewModel::prepareImport(const QUrl &url) {
    if (!url.isLocalFile() || editing() || !conflict_name_.isEmpty()) return false;
    imported_.clear();
    emit importChanged();
    try {
        const auto path = aegisub_qt::ToNativePath(aegisub_qt::normalizeLocalFilePath(url));
        const AssSubtitleFormat ass;
        const SRTSubtitleFormat srt;
        const SubtitleFormat *format = &ass;
        if (!ass.CanReadFile(path, {})) {
            if (!srt.CanReadFile(path, {})) {
                setError(QStringLiteral("Unsupported subtitle format"));
                return false;
            }
            format = &srt;
        }
        auto encoding = agi::charset::Detect(path);
        AssFile input;
        format->ReadFile(&input, path, agi::vfr::Framerate(), encoding.empty() ? "UTF-8" : encoding);
        for (const auto &style : input.Styles)
            imported_.push_back(std::make_unique<AssStyle>(style));
        if (imported_.empty()) {
            setError(QStringLiteral("The selected file has no available styles."));
            return false;
        }
        clearError();
        emit importChanged();
        return true;
    } catch (const agi::Exception &e) {
        setError(toQString(e.GetMessage()));
    } catch (const std::exception &e) {
        setError(QString::fromUtf8(e.what()));
    }
    return false;
}

bool StylesViewModel::importStyles(const QVariantList &rows) {
    StyleCopies copies;
    for (int index : selectionRows(rows, imported_.size()))
        copies.push_back(std::move(imported_[size_t(index)]));
    imported_.clear();
    emit importChanged();
    return startTransfer(false, std::move(copies), QStringLiteral("Import styles"));
}

bool StylesViewModel::startTransfer(bool toStorage, StyleCopies styles, const QString &description) {
    if (!file_ || editing() || !conflict_name_.isEmpty() || styles.empty()) return false;
    clearError();
    transfer_to_storage_ = toStorage;
    transfer_description_ = description;
    transfer_index_ = 0;
    transfer_ = std::move(styles);
    accepted_.clear();
    return advanceTransfer();
}

bool StylesViewModel::resolveConflict(bool overwrite) {
    if (conflict_name_.isEmpty()) return false;
    auto &style = transfer_[transfer_index_++];
    if (overwrite) accepted_.push_back(std::move(style));
    conflict_name_.clear();
    return advanceTransfer();
}

bool StylesViewModel::advanceTransfer() {
    while (transfer_index_ < transfer_.size()) {
        auto &style = transfer_[transfer_index_];
        const auto name = toQString(style->name);
        const bool alreadyAccepted = std::any_of(accepted_.begin(), accepted_.end(),
            [&](const auto &entry) { return sameName(*entry, name); });
        if (alreadyAccepted || findStyle(transfer_to_storage_, name)) {
            conflict_name_ = name;
            emit conflictChanged();
            return true;
        }
        accepted_.push_back(std::move(style));
        ++transfer_index_;
    }

    auto accepted = std::move(accepted_);
    auto description = transfer_description_;
    const bool storage = transfer_to_storage_;
    cancelTransfer();
    if (accepted.empty()) return true;

    if (storage) return saveStorage([&](AssStyleStorage &next) {
        for (auto &style : accepted) {
            const auto name = toQString(style->name);
            const auto existing = std::find_if(next.begin(), next.end(),
                [&](const auto &entry) { return sameName(*entry, name); });
            if (existing != next.end()) {
                // Retain the destination spelling when names differ only in case.
                style->name = (*existing)->name;
                style->UpdateData();
                **existing = *style;
            } else {
                next.push_back(std::move(style));
            }
        }
    });

    for (auto &style : accepted) {
        const auto name = toQString(style->name);
        const auto match = std::find_if(file_->Styles.begin(), file_->Styles.end(),
            [&](const auto &entry) { return sameName(entry, name); });
        if (match != file_->Styles.end()) {
            auto *existing = &*match;
            style->name = existing->name;
            style->UpdateData();
            *existing = *style;
        } else {
            file_->Styles.push_back(*style.release());
        }
    }
    commitStyles(description);
    return true;
}

void StylesViewModel::cancelTransfer() {
    transfer_.clear();
    accepted_.clear();
    conflict_name_.clear();
    emit conflictChanged();
}

void StylesViewModel::resetEditing() {
    cancelEdit();
    cancelTransfer();
    if (!imported_.empty()) {
        imported_.clear();
        emit importChanged();
    }
}

AssStyle *StylesViewModel::current() const {
    return draft_ ? draft_.get() : styleAt(current_index_);
}

AssStyle *StylesViewModel::styleAt(int index) const {
    if (index < 0 || index >= int(styles_.size()))
        return nullptr;
    return styles_[size_t(index)];
}

void StylesViewModel::refreshStyles(bool force_reload) {
    // The name is cached as a string: after a file swap the old AssStyle
    // pointers are dangling, so they must not be dereferenced here.
    const QString previous_name = style_names_.value(current_index_);
    const int previous_index = current_index_;

    styles_.clear();
    QStringList names;
    if (file_) {
        styles_.reserve(file_->Styles.size());
        for (auto &style : file_->Styles) {
            styles_.push_back(&style);
            names << QString::fromStdString(style.name);
        }
    }

    const bool names_changed = names != style_names_;
    style_names_ = names;

    int index = names.indexOf(previous_name);
    if (index < 0)
        index = names.isEmpty() ? -1 : std::clamp(previous_index, 0, int(names.size()) - 1);
    if (style_names_.isEmpty())
        index = -1;

    const bool index_changed = index != current_index_;
    current_index_ = index;
    if (names_changed)
        emit styleNamesChanged();
    if (index_changed)
        emit currentIndexChanged();

    if (names_changed || index_changed || force_reload) {
        emit styleChanged();
        emit reloadForm();
    }
}

void StylesViewModel::onFileCommitted(int type, const AssDialogue *) {
    if (type != AssFile::COMMIT_NEW && !(type & AssFile::COMMIT_STYLES))
        return;

    // Continuous edits already came from the form. Reloading it on every
    // keystroke or spin step would overwrite the controls being edited.
    const bool reload = type == AssFile::COMMIT_NEW || !committing_form_edit_;
    if (reload && draft_ && !draft_storage_) resetEditing();
    if (reload)
        resetCoalescing();
    refreshStyles(reload);
}

void StylesViewModel::onRestored() {
    resetEditing();
    // The snapshot was swapped in: every AssStyle pointer is new and every value
    // may have changed, so the form has to be refilled even if nothing moved.
    refreshStyles(true);
}

void StylesViewModel::handleDocumentReload() {
    resetEditing();
    refreshStyles(true);
    if (storage_) openCatalogs();
}

QStringList StylesViewModel::styleNames() const {
    return style_names_;
}

int StylesViewModel::currentIndex() const {
    return current_index_;
}

void StylesViewModel::setCurrentIndex(int index) {
    if (style_names_.isEmpty())
        index = -1;
    else
        index = std::clamp(index, 0, int(style_names_.size()) - 1);
    if (index == current_index_)
        return;
    current_index_ = index;
    resetCoalescing();
    emit currentIndexChanged();
    emit styleChanged();
    emit reloadForm();
}

QString StylesViewModel::lastError() const {
    return last_error_;
}

void StylesViewModel::setError(const QString &message) {
    if (last_error_ == message)
        return;
    last_error_ = message;
    emit lastErrorChanged();
}

void StylesViewModel::clearError() {
    setError(QString());
}

void StylesViewModel::resetCoalescing() {
    commit_id_ = -1;
    coalesce_timer_.stop();
}

void StylesViewModel::commitStyles(const QString &description, int extra_type) {
    if (!file_)
        return;
    aegisub_qt::commit(file_, toStdString(description), AssFile::COMMIT_STYLES | extra_type, -1,
                       nullptr);
}

void StylesViewModel::finishChange(const QString &description) {
    if (!file_)
        return;
    if (AssStyle *style = current())
        style->UpdateData();
    if (draft_) {
        emit styleChanged();
        return;
    }
    // Coalesce rapid edits (typing a size, dragging a spin box) into one step.
    {
        const QScopedValueRollback<bool> form_edit(committing_form_edit_, true);
        commit_id_ = aegisub_qt::commit(file_, toStdString(description), AssFile::COMMIT_STYLES,
                                        commit_id_, nullptr);
    }
    coalesce_timer_.start();
    emit styleChanged();
}

bool StylesViewModel::nameTaken(const QString &name, const AssStyle *except) const {
    for (const AssStyle *style : styles_) {
        if (style == except)
            continue;
        if (QString::fromStdString(style->name).compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

void StylesViewModel::renameLineReferences(const std::string &old_name,
                                           const std::string &new_name) {
    if (!file_)
        return;

    TagRenameData tag_data{&old_name, &new_name, false};
    for (auto &line : file_->Events) {
        if (line.Style.get() == old_name)
            line.Style = new_name;

        // Also rewrite override tags that force this style: {\rOldName}.
        tag_data.changed = false;
        auto blocks = line.ParseTags();
        for (auto &block : blocks) {
            auto *override_block = dynamic_cast<AssDialogueBlockOverride *>(block.get());
            if (!override_block)
                continue;
            override_block->ProcessParameters(&renameTag, &tag_data);
        }
        if (tag_data.changed)
            line.UpdateText(blocks);
    }
}

// ---------------------------------------------------------------------------
// Style identity and lifetime
// ---------------------------------------------------------------------------

QString StylesViewModel::name() const {
    const AssStyle *style = current();
    return style ? QString::fromStdString(style->name) : QString();
}

void StylesViewModel::setName(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;

    const QString new_name = value.trimmed();
    const QString old_name = QString::fromStdString(style->name);
    if (new_name == old_name) {
        clearError();
        return;
    }
    if (new_name.isEmpty()) {
        setError(QStringLiteral("Style name cannot be empty"));
        emit reloadForm();
        return;
    }
    if (new_name.contains(',') || new_name.contains('\n') || new_name.contains('\r')) {
        setError(QStringLiteral("Style names cannot contain commas or line breaks"));
        emit reloadForm();
        return;
    }
    const auto *existing = draft_ ? findStyle(draft_storage_, new_name) : nullptr;
    if (draft_ ? existing && existing != draft_source_ : nameTaken(new_name, style)) {
        setError(QStringLiteral("A style with this name already exists"));
        emit reloadForm();
        return;
    }

    const std::string old_std = style->name;
    const std::string new_std = toStdString(new_name);

    style->name = new_std;
    style->UpdateData();
    if (draft_) {
        clearError();
        emit styleChanged();
        return;
    }
    renameLineReferences(old_std, new_std);

    resetCoalescing();
    commitStyles(QStringLiteral("Rename style"), AssFile::COMMIT_DIAG_META);
    clearError();
}

// ---------------------------------------------------------------------------
// Typography
// ---------------------------------------------------------------------------

QString StylesViewModel::fontName() const {
    const AssStyle *style = current();
    return style ? QString::fromStdString(style->font) : QString();
}

void StylesViewModel::setFontName(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;
    const std::string font = toStdString(value);
    if (style->font == font)
        return;
    style->font = font;
    finishChange(QStringLiteral("Edit style font"));
}

double StylesViewModel::fontSize() const {
    const AssStyle *style = current();
    return style ? style->fontsize : 0.;
}

void StylesViewModel::setFontSize(double value) {
    AssStyle *style = current();
    if (!style || style->fontsize == value)
        return;
    style->fontsize = value;
    finishChange(QStringLiteral("Edit style font size"));
}

bool StylesViewModel::bold() const {
    const AssStyle *style = current();
    return style ? style->bold : false;
}

void StylesViewModel::setBold(bool value) {
    AssStyle *style = current();
    if (!style || style->bold == value)
        return;
    style->bold = value;
    finishChange(QStringLiteral("Toggle bold"));
}

bool StylesViewModel::italic() const {
    const AssStyle *style = current();
    return style ? style->italic : false;
}

void StylesViewModel::setItalic(bool value) {
    AssStyle *style = current();
    if (!style || style->italic == value)
        return;
    style->italic = value;
    finishChange(QStringLiteral("Toggle italic"));
}

bool StylesViewModel::underline() const {
    const AssStyle *style = current();
    return style ? style->underline : false;
}

void StylesViewModel::setUnderline(bool value) {
    AssStyle *style = current();
    if (!style || style->underline == value)
        return;
    style->underline = value;
    finishChange(QStringLiteral("Toggle underline"));
}

bool StylesViewModel::strikeout() const {
    const AssStyle *style = current();
    return style ? style->strikeout : false;
}

void StylesViewModel::setStrikeout(bool value) {
    AssStyle *style = current();
    if (!style || style->strikeout == value)
        return;
    style->strikeout = value;
    finishChange(QStringLiteral("Toggle strikeout"));
}

// ---------------------------------------------------------------------------
// Colors
// ---------------------------------------------------------------------------

QString StylesViewModel::primaryColor() const {
    const AssStyle *style = current();
    return style ? colorToHex(style->primary) : QString();
}

void StylesViewModel::setPrimaryColor(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->primary;
    setColorHex(color, value);
    if (color == style->primary)
        return;
    style->primary = color;
    finishChange(QStringLiteral("Edit primary color"));
}

QString StylesViewModel::secondaryColor() const {
    const AssStyle *style = current();
    return style ? colorToHex(style->secondary) : QString();
}

void StylesViewModel::setSecondaryColor(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->secondary;
    setColorHex(color, value);
    if (color == style->secondary)
        return;
    style->secondary = color;
    finishChange(QStringLiteral("Edit secondary color"));
}

QString StylesViewModel::outlineColor() const {
    const AssStyle *style = current();
    return style ? colorToHex(style->outline) : QString();
}

void StylesViewModel::setOutlineColor(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->outline;
    setColorHex(color, value);
    if (color == style->outline)
        return;
    style->outline = color;
    finishChange(QStringLiteral("Edit outline color"));
}

QString StylesViewModel::shadowColor() const {
    const AssStyle *style = current();
    return style ? colorToHex(style->shadow) : QString();
}

void StylesViewModel::setShadowColor(const QString &value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->shadow;
    setColorHex(color, value);
    if (color == style->shadow)
        return;
    style->shadow = color;
    finishChange(QStringLiteral("Edit shadow color"));
}

int StylesViewModel::primaryAlpha() const {
    const AssStyle *style = current();
    return style ? colorToOpacity(style->primary) : 255;
}

void StylesViewModel::setPrimaryAlpha(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->primary;
    setColorOpacity(color, value);
    if (color == style->primary)
        return;
    style->primary = color;
    finishChange(QStringLiteral("Edit primary alpha"));
}

int StylesViewModel::secondaryAlpha() const {
    const AssStyle *style = current();
    return style ? colorToOpacity(style->secondary) : 255;
}

void StylesViewModel::setSecondaryAlpha(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->secondary;
    setColorOpacity(color, value);
    if (color == style->secondary)
        return;
    style->secondary = color;
    finishChange(QStringLiteral("Edit secondary alpha"));
}

int StylesViewModel::outlineAlpha() const {
    const AssStyle *style = current();
    return style ? colorToOpacity(style->outline) : 255;
}

void StylesViewModel::setOutlineAlpha(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->outline;
    setColorOpacity(color, value);
    if (color == style->outline)
        return;
    style->outline = color;
    finishChange(QStringLiteral("Edit outline alpha"));
}

int StylesViewModel::shadowAlpha() const {
    const AssStyle *style = current();
    return style ? colorToOpacity(style->shadow) : 255;
}

void StylesViewModel::setShadowAlpha(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color color = style->shadow;
    setColorOpacity(color, value);
    if (color == style->shadow)
        return;
    style->shadow = color;
    finishChange(QStringLiteral("Edit shadow alpha"));
}

void StylesViewModel::setStyleColor(int which, const QString &hex, int opacity) {
    AssStyle *style = current();
    if (!style)
        return;
    agi::Color *target = nullptr;
    const char *description = nullptr;
    switch (which) {
    case 0: target = &style->primary; description = "Edit primary color"; break;
    case 1: target = &style->secondary; description = "Edit secondary color"; break;
    case 2: target = &style->outline; description = "Edit outline color"; break;
    case 3: target = &style->shadow; description = "Edit shadow color"; break;
    default: return;
    }
    agi::Color color = *target;
    setColorHex(color, hex);
    setColorOpacity(color, opacity);
    if (color == *target)
        return;
    *target = color;
    finishChange(QString::fromLatin1(description));
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

int StylesViewModel::alignment() const {
    const AssStyle *style = current();
    return style ? style->alignment : 2;
}

void StylesViewModel::setAlignment(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    const int clamped = std::clamp(value, 1, 9);
    if (style->alignment == clamped)
        return;
    style->alignment = clamped;
    finishChange(QStringLiteral("Edit style alignment"));
}

double StylesViewModel::outlineWidth() const {
    const AssStyle *style = current();
    return style ? style->outline_w : 0.;
}

void StylesViewModel::setOutlineWidth(double value) {
    AssStyle *style = current();
    if (!style || style->outline_w == value)
        return;
    style->outline_w = value;
    finishChange(QStringLiteral("Edit outline width"));
}

double StylesViewModel::shadowDepth() const {
    const AssStyle *style = current();
    return style ? style->shadow_w : 0.;
}

void StylesViewModel::setShadowDepth(double value) {
    AssStyle *style = current();
    if (!style || style->shadow_w == value)
        return;
    style->shadow_w = value;
    finishChange(QStringLiteral("Edit shadow depth"));
}

int StylesViewModel::borderStyle() const {
    const AssStyle *style = current();
    return style ? style->borderstyle : 1;
}

void StylesViewModel::setBorderStyle(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    const int clamped = value == 3 ? 3 : 1;
    if (style->borderstyle == clamped)
        return;
    style->borderstyle = clamped;
    finishChange(QStringLiteral("Edit border style"));
}

int StylesViewModel::marginL() const {
    const AssStyle *style = current();
    return style ? style->Margin[0] : 0;
}

void StylesViewModel::setMarginL(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    const int clamped = std::max(0, value);
    if (style->Margin[0] == clamped)
        return;
    style->Margin[0] = clamped;
    finishChange(QStringLiteral("Edit left margin"));
}

int StylesViewModel::marginR() const {
    const AssStyle *style = current();
    return style ? style->Margin[1] : 0;
}

void StylesViewModel::setMarginR(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    const int clamped = std::max(0, value);
    if (style->Margin[1] == clamped)
        return;
    style->Margin[1] = clamped;
    finishChange(QStringLiteral("Edit right margin"));
}

int StylesViewModel::marginV() const {
    const AssStyle *style = current();
    return style ? style->Margin[2] : 0;
}

void StylesViewModel::setMarginV(int value) {
    AssStyle *style = current();
    if (!style)
        return;
    const int clamped = std::max(0, value);
    if (style->Margin[2] == clamped)
        return;
    style->Margin[2] = clamped;
    finishChange(QStringLiteral("Edit vertical margin"));
}

double StylesViewModel::scaleX() const {
    const AssStyle *style = current();
    return style ? style->scalex : 100.;
}

void StylesViewModel::setScaleX(double value) {
    AssStyle *style = current();
    if (!style || !std::isfinite(value))
        return;
    const double clamped = std::clamp(value, 0.0, 10000.0);
    if (style->scalex == clamped)
        return;
    style->scalex = clamped;
    finishChange(QStringLiteral("Edit scale X"));
}

double StylesViewModel::scaleY() const {
    const AssStyle *style = current();
    return style ? style->scaley : 100.;
}

void StylesViewModel::setScaleY(double value) {
    AssStyle *style = current();
    if (!style || !std::isfinite(value))
        return;
    const double clamped = std::clamp(value, 0.0, 10000.0);
    if (style->scaley == clamped)
        return;
    style->scaley = clamped;
    finishChange(QStringLiteral("Edit scale Y"));
}

double StylesViewModel::spacing() const {
    const AssStyle *style = current();
    return style ? style->spacing : 0.;
}

void StylesViewModel::setSpacing(double value) {
    AssStyle *style = current();
    if (!style || !std::isfinite(value))
        return;
    const double clamped = std::clamp(value, 0.0, 1000.0);
    if (style->spacing == clamped)
        return;
    style->spacing = clamped;
    finishChange(QStringLiteral("Edit character spacing"));
}

double StylesViewModel::angle() const {
    const AssStyle *style = current();
    return style ? style->angle : 0.;
}

void StylesViewModel::setAngle(double value) {
    AssStyle *style = current();
    if (!style || !std::isfinite(value))
        return;
    const double clamped = std::clamp(value, -360.0, 360.0);
    if (style->angle == clamped)
        return;
    style->angle = clamped;
    finishChange(QStringLiteral("Edit rotation angle"));
}

int StylesViewModel::encoding() const {
    const AssStyle *style = current();
    return style ? style->encoding : 1;
}

void StylesViewModel::setEncoding(int value) {
    AssStyle *style = current();
    if (!style || style->encoding == value)
        return;
    style->encoding = value;
    finishChange(QStringLiteral("Edit style encoding"));
}

QVariantList StylesViewModel::encodingOptions() const {
    struct Entry {
        int code;
        const char *label;
    };
    static constexpr Entry kEncodings[] = {
        {-1, "Auto-detect base direction (libass only)"},
        {0, "ANSI"},
        {1, "Default"},
        {2, "Symbol"},
        {77, "Mac"},
        {128, "Shift_JIS"},
        {129, "Hangeul"},
        {130, "Johab"},
        {134, "GB2312"},
        {136, "Chinese BIG5"},
        {161, "Greek"},
        {162, "Turkish"},
        {163, "Vietnamese"},
        {177, "Hebrew"},
        {178, "Arabic"},
        {186, "Baltic"},
        {204, "Russian"},
        {222, "Thai"},
        {238, "East European"},
        {255, "OEM"},
    };
    QVariantList result;
    result.reserve(int(std::size(kEncodings)));
    for (const auto &entry : kEncodings) {
        QVariantMap item;
        item.insert(QStringLiteral("code"), entry.code);
        item.insert(QStringLiteral("label"), QString::fromLatin1(entry.label));
        result.append(item);
    }
    return result;
}
