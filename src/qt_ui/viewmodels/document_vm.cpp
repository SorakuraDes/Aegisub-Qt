// Must come before any Qt header: agi::signal (via ass_file.h) has members
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../../ass_file.h"
// For the blank default line added when a .srt has no cues at all.
#include "../../ass_dialogue.h"
#include "../../options.h"
#include <libaegisub/path.h>

#include "../aegisub_core.h"
#include "../mkv_subtitle_reader.cpp"
#include "../qt_background_runner.h"
#include "../qt_path.h"

#include "document_vm.h"
#include "subtitle_grid_model.h"
#include "styles_vm.h"
#include "undo_manager.h"

#include "../subtitle_format_ass.h"
#include "../subtitle_format_srt.h"

#include <libaegisub/charset.h>
#include <libaegisub/charset_conv.h>
#include <libaegisub/exception.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/vfr.h>

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QSet>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopedValueRollback>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <exception>
#include <string>
#include <unordered_set>
#include <utility>

namespace {

/// SubRip import/export is selected purely by the file name suffix; matching is
/// case-insensitive so `Movie.SRT` opens in the SRT reader too.
bool isSrtPath(const QString &path) {
    return QFileInfo(path).suffix().compare("srt", Qt::CaseInsensitive) == 0;
}

bool isMkvPath(const QString &path) {
    const auto suffix = QFileInfo(path).suffix();
    return suffix.compare("mkv", Qt::CaseInsensitive) == 0
        || suffix.compare("mka", Qt::CaseInsensitive) == 0
        || suffix.compare("mks", Qt::CaseInsensitive) == 0;
}

std::string resolveCharsetName(const QString &charset) {
    const std::string input = charset.trimmed().toStdString();
    if (input.empty())
        return {};
    struct Pair { const char *pretty; const char *real; };
    static constexpr Pair kMap[] = {
#define ADD(pretty, real) Pair{pretty, real},
#include <libaegisub/charsets.def>
#undef ADD
    };
    for (const auto &entry : kMap) {
        if (input == entry.pretty)
            return entry.real;
    }
    return input;
}

QString localPath(const std::string &path, const QDir &base) {
    if (path.empty()) return {};
    auto result = QString::fromStdString(path);
    if (result == QStringLiteral("?script")) return base.absolutePath();
    if (result.startsWith(QStringLiteral("?script/")) || result.startsWith(QStringLiteral("?script\\")))
        result = result.mid(8);
    else if (result.startsWith(QLatin1Char('?')) && config::path) {
        result.replace(QLatin1Char('\\'), QLatin1Char('/'));
        const auto relative = result.indexOf(QLatin1Char('/'));
        // Decode only the token; preserve Unicode in the remainder of the path.
        const auto token = result.left(relative < 0 ? result.size() : relative);
        const auto tokenPath = config::path->Decode(token.toStdString());
#ifdef _WIN32
        const auto dir = QString::fromStdWString(tokenPath.wstring());
#else
        const auto dir = QString::fromStdString(tokenPath.string());
#endif
        if (QDir::isAbsolutePath(dir))
            result = relative < 0 ? dir : QDir(dir).absoluteFilePath(result.mid(relative + 1));
    }
    if (result.startsWith(QLatin1Char('?'))) return {};
    return QDir::cleanPath(base.absoluteFilePath(result));
}

struct RecoverySource {
    const char *option;
    const char *suffix;
    const char *kind;
};

constexpr RecoverySource recoverySources[] = {
    {"Path/Auto/Save", ".AUTOSAVE.ass", "autosave"},
    {"Path/Auto/Backup", ".ORIGINAL.ass", "backup"},
    {nullptr, ".ass", "recovered"},
};

QString recoveryDirectory(const RecoverySource &source, const QString &scriptPath) {
    const QDir base = QFileInfo(scriptPath.isEmpty() ? aegisub_qt::OptionsFilePath()
                                                     : scriptPath).absoluteDir();
    if (!source.option)
        return localPath("?user/recovered", base);
    if (!config::opt) return {};
    const auto configured = OPT_GET(source.option)->GetString();
    return configured.empty() ? base.absolutePath() : localPath(configured, base);
}

struct RecoveryName {
    QString script;
    QDateTime timestamp;
};

RecoveryName parseRecoveryName(QString filename, const RecoverySource &source) {
    filename.chop(qsizetype(std::char_traits<char>::length(source.suffix)));
    QDateTime timestamp;
    static const QRegularExpression pattern(
        QStringLiteral(R"(\.(\d{4}-\d{2}-\d{2}-\d{2}-\d{2}-\d{2})(?:-(\d{3}))?$)"));
    const auto match = pattern.match(filename);
    if (match.hasMatch()) {
        timestamp = QDateTime::fromString(match.captured(1), QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
        if (timestamp.isValid()) {
            timestamp = timestamp.addMSecs(match.captured(2).toInt());
            filename.truncate(match.capturedStart());
        }
    }

    if (filename.isEmpty()) filename = QStringLiteral("Untitled");
    if (!filename.endsWith(QStringLiteral(".ass"), Qt::CaseInsensitive) &&
        !filename.endsWith(QStringLiteral(".ssa"), Qt::CaseInsensitive) &&
        !filename.endsWith(QStringLiteral(".srt"), Qt::CaseInsensitive))
        filename += QStringLiteral(".ass");
    return {filename, timestamp};
}

QString formatFileSize(qint64 bytes) {
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 2);
}

// Omit obsolete fold values from the save copy, not from the undo snapshots.
void pruneUnusedFolds(AssFile &file) {
    std::unordered_set<uint32_t> referenced;
    for (const auto &line : file.Events)
        for (auto id : line.ExtradataIds.get())
            referenced.insert(id);
    auto &entries = file.Extradata;
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const auto &entry) {
        return entry.key == "_aegi_folddata" && !referenced.count(entry.id);
    }), entries.end());
}

} // namespace

DocumentViewModel::DocumentViewModel(AssFile *file, SubtitleGridModel *gridModel,
                                     UndoManager *undoManager, QObject *parent)
: QObject(parent)
, file_(file)
, gridModel_(gridModel)
, undoManager_(undoManager)
{
    if (undoManager_) {
        // dirty is defined as "the undo position differs from the saved one",
        // so undo/redo update the title bar without any extra bookkeeping.
        connect(undoManager_, &UndoManager::isModifiedChanged,
                this, &DocumentViewModel::dirtyChanged);
        connect(undoManager_, &UndoManager::contentEdited, this, [this] {
            autosave_pending_ = true;
            if (config::opt && OPT_GET("App/Auto/Save on Every Change")->GetBool() && !file_path_.isEmpty())
                save_change_timer_.start();
        });
        connect(undoManager_, &UndoManager::restored, this, [this] {
            autosave_pending_ = dirty();
            if (file_) updateSaveProperties(*file_, file_path_);
        });
    }
    save_change_timer_.setSingleShot(true);
    save_change_timer_.setInterval(0);
    connect(&save_change_timer_, &QTimer::timeout, this, [this] {
        // Do not write the file from inside AssFile::Commit's callbacks.
        if (!file_ || !dirty() || !config::opt || !OPT_GET("App/Auto/Save on Every Change")->GetBool()) return;
        // Other formats may discard ASS data even when their writer accepts it.
        AssSubtitleFormat format;
        if (QFileInfo(file_path_).suffix().compare("ass", Qt::CaseInsensitive) == 0 && format.CanSave(file_))
            saveFile();
        else
            writeAutosave();
    });
    connect(&autosave_timer_, &QTimer::timeout, this, &DocumentViewModel::writeAutosave);
    if (config::opt) {
        autosave_enabled_subscription_ = OPT_SUB("App/Auto/Save", &DocumentViewModel::updateAutosaveTimer, this);
        autosave_interval_subscription_ = OPT_SUB("App/Auto/Save Every Seconds", &DocumentViewModel::updateAutosaveTimer, this);
        updateAutosaveTimer();
    }
}

void DocumentViewModel::updateAutosaveTimer() {
    if (!config::opt || !OPT_GET("App/Auto/Save")->GetBool()) {
        autosave_timer_.stop();
        return;
    }
    const auto seconds = std::clamp<int64_t>(OPT_GET("App/Auto/Save Every Seconds")->GetInt(), 1, 2147483);
    autosave_timer_.start(int(seconds * 1000));
}

void DocumentViewModel::writeAutosave() {
    if (!file_ || !dirty() || !autosave_pending_) return;
    try {
        const auto dir = recoveryDirectory(recoverySources[0], file_path_);
        if (dir.isEmpty()) return;
        if (!QDir().mkpath(dir)) {
            qWarning() << "[autosave] Could not create" << dir;
            return;
        }
        const auto stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss-zzz"));
        const auto path = QDir(dir).filePath(displayName() + QLatin1Char('.') + stamp + QStringLiteral(".AUTOSAVE.ass"));
        AssSubtitleFormat format;
        AssFile copy(*file_);
        copy.Properties = file_->Properties;
        ensureEffectiveLayoutResolution(copy);
        updateSaveProperties(copy, path);
        pruneUnusedFolds(copy);
        format.WriteFile(&copy, aegisub_qt::ToNativePath(path), agi::vfr::Framerate(), "UTF-8");
        autosave_pending_ = false;
        qInfo() << "[autosave] saved" << path;
    } catch (const agi::Exception &e) {
        qWarning() << "[autosave]" << QString::fromStdString(e.GetMessage());
    } catch (const std::exception &e) {
        qWarning() << "[autosave]" << e.what();
    }
}

void DocumentViewModel::backupOriginal(const QString &path) {
    if (!config::opt || !OPT_GET("App/Auto/Backup")->GetBool()) return;
    const QFileInfo original(path);
    const auto dir = recoveryDirectory(recoverySources[1], path);
    if (dir.isEmpty()) return;
    const auto target = QDir(dir).filePath(original.completeBaseName() + QStringLiteral(".ORIGINAL.") + original.suffix());
    QFile input(path);
    QSaveFile output(target);
    if (!QDir().mkpath(dir) || !input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
        qWarning() << "[backup] Could not create" << target;
        return;
    }
    while (!input.atEnd()) {
        const auto chunk = input.read(65536);
        if (chunk.isEmpty() || output.write(chunk) != chunk.size()) {
            qWarning() << "[backup] Could not copy" << target;
            return;
        }
    }
    if (!output.commit()) qWarning() << "[backup] Could not save" << target;
}

void DocumentViewModel::requestLinkedMedia(const QString &path) {
    if (!config::opt || isSrtPath(path)) return;
    const auto mode = OPT_GET("App/Auto/Load Linked Files")->GetInt();
    if (mode != 1 && mode != 2) return;
    const auto base = QFileInfo(path).absoluteDir();
    const auto video = localPath(file_->Properties.video_file, base);
    const auto audio = localPath(file_->Properties.audio_file, base);
    const auto timecodes = localPath(file_->Properties.timecodes_file, base);
    const auto keyframes = localPath(file_->Properties.keyframes_file, base);
    const bool restoreUi = OPT_GET("App/Save UI State")->GetBool();
    const int savedZoom = restoreUi && std::isfinite(video_zoom_)
        ? int(std::lround(std::clamp(video_zoom_, 0., 2.) * 100)) : 0;
    const int zoomPercent = savedZoom == 50 || savedZoom == 100 || savedZoom == 200 ? savedZoom : 0;
    emit linkedMediaRequested(video, audio, timecodes, keyframes, mode == 2, zoomPercent,
                              restoreUi ? video_frame_ : -1);
}

void DocumentViewModel::setLinkedVideoPath(const QString &path) {
    if (loading_document_) return;
    linked_video_path_ = path;
    if (file_) updateSaveProperties(*file_, file_path_);
}

void DocumentViewModel::setLinkedAudioPath(const QString &path) {
    if (loading_document_) return;
    linked_audio_path_ = path;
    if (file_) updateSaveProperties(*file_, file_path_);
}

void DocumentViewModel::setLinkedTimecodesPath(const QString &path) {
    if (loading_document_) return;
    linked_timecodes_path_ = path;
    if (file_) updateSaveProperties(*file_, file_path_);
}

void DocumentViewModel::setLinkedKeyframesPath(const QString &path) {
    if (loading_document_) return;
    linked_keyframes_path_ = path;
    if (file_) updateSaveProperties(*file_, file_path_);
}

void DocumentViewModel::setVideoUiState(double zoom, int frame) {
    if (!file_ || loading_document_) return;
    file_->Properties.video_zoom = video_zoom_ = zoom;
    file_->Properties.video_position = video_frame_ = frame;
}

void DocumentViewModel::setVideoResolutionProvider(std::function<QSize()> provider) {
    video_resolution_provider_ = std::move(provider);
}

void DocumentViewModel::setVideoDisplayResolutionProvider(std::function<QSize()> provider) {
    video_display_resolution_provider_ = std::move(provider);
}

void DocumentViewModel::setLayoutResExplicitlyCleared(bool cleared) {
    layout_res_explicitly_cleared_ = cleared;
}

bool DocumentViewModel::ensureEffectiveLayoutResolution(AssFile &file) const {
    if (layout_res_explicitly_cleared_)
        return false;
    const int lx = file.GetScriptInfoAsInt("LayoutResX");
    const int ly = file.GetScriptInfoAsInt("LayoutResY");
    if (lx > 0 && ly > 0)
        return false;

    int targetX = 0;
    int targetY = 0;
    // Match AssFile::GetEffectiveLayoutResolution() in src/ass_file.cpp: prefer
    // the open video's display resolution, falling back to PlayRes when set.
    if (video_display_resolution_provider_) {
        const QSize displaySize = video_display_resolution_provider_();
        if (displaySize.width() > 0 && displaySize.height() > 0) {
            targetX = displaySize.width();
            targetY = displaySize.height();
        }
    }
    if ((targetX <= 0 || targetY <= 0) && video_resolution_provider_) {
        const QSize storageSize = video_resolution_provider_();
        if (storageSize.width() > 0 && storageSize.height() > 0) {
            targetX = storageSize.width();
            targetY = storageSize.height();
        }
    }
    if (targetX <= 0 || targetY <= 0) {
        const int playX = file.GetScriptInfoAsInt("PlayResX");
        const int playY = file.GetScriptInfoAsInt("PlayResY");
        if (playX > 0 && playY > 0) {
            targetX = playX;
            targetY = playY;
        }
    }
    if (targetX <= 0 || targetY <= 0)
        return false;

    bool changed = false;
    if (lx <= 0) {
        file.SetScriptInfo("LayoutResX", std::to_string(targetX));
        changed = true;
    }
    if (ly <= 0) {
        file.SetScriptInfo("LayoutResY", std::to_string(targetY));
        changed = true;
    }
    return changed;
}

void DocumentViewModel::populateDefaultResolutions(AssFile &file) const {
    int playX = file.GetScriptInfoAsInt("PlayResX");
    int playY = file.GetScriptInfoAsInt("PlayResY");
    int layoutX = file.GetScriptInfoAsInt("LayoutResX");
    int layoutY = file.GetScriptInfoAsInt("LayoutResY");
    if (playX <= 0 && playY <= 0 && video_resolution_provider_) {
        const QSize storageSize = video_resolution_provider_();
        const QSize displaySize = video_display_resolution_provider_
            ? video_display_resolution_provider_()
            : storageSize;
        if (storageSize.width() > 0 && storageSize.height() > 0) {
            playX = storageSize.width();
            playY = storageSize.height();
            file.SetScriptInfo("PlayResX", std::to_string(playX));
            file.SetScriptInfo("PlayResY", std::to_string(playY));
            const int lx = displaySize.width() > 0 ? displaySize.width() : playX;
            const int ly = displaySize.height() > 0 ? displaySize.height() : playY;
            if (layoutX <= 0)
                file.SetScriptInfo("LayoutResX", std::to_string(lx));
            if (layoutY <= 0)
                file.SetScriptInfo("LayoutResY", std::to_string(ly));
            return;
        }
    }
    if (playX > 0 && playY > 0) {
        if (layoutX <= 0)
            file.SetScriptInfo("LayoutResX", std::to_string(playX));
        if (layoutY <= 0)
            file.SetScriptInfo("LayoutResY", std::to_string(playY));
    }
}

void DocumentViewModel::setGridScrollPosition(int row) {
    if (file_ && !loading_document_)
        file_->Properties.scroll_position = grid_scroll_position_ = std::max(0, row);
}

void DocumentViewModel::updateSaveProperties(AssFile &file, const QString &path) {
    if (gridModel_) file.Properties.active_row = std::max(0, gridModel_->activeRow());
    file.Properties.video_zoom = video_zoom_;
    file.Properties.video_position = video_frame_;
    file.Properties.scroll_position = grid_scroll_position_;
    const auto base = QFileInfo(path).absoluteDir();
    const auto relative = [&](const QString &value) {
        if (value.isEmpty()) return std::string();
        return (path.isEmpty() ? value : base.relativeFilePath(value)).toStdString();
    };
    file.Properties.video_file = relative(linked_video_path_);
    file.Properties.audio_file = relative(linked_audio_path_);
    file.Properties.timecodes_file = relative(linked_timecodes_path_);
    file.Properties.keyframes_file = relative(linked_keyframes_path_);
}

QString DocumentViewModel::filePath() const {
    return file_path_;
}

QString DocumentViewModel::displayName() const {
    if (file_path_.isEmpty())
        return recovered_name_.isEmpty() ? QStringLiteral("Untitled") : recovered_name_;
    return QFileInfo(file_path_).fileName();
}

bool DocumentViewModel::dirty() const {
    return undoManager_ ? undoManager_->isModified() : false;
}

QString DocumentViewModel::lastError() const {
    return last_error_;
}

QString DocumentViewModel::encoding() const {
    return encoding_;
}

QStringList DocumentViewModel::availableCharsets() const {
    const auto &list = agi::charset::GetEncodingsList<std::vector<std::string>>();
    QStringList result;
    result.reserve(int(list.size()));
    for (const auto &entry : list)
        result.append(QString::fromStdString(entry));
    return result;
}

void DocumentViewModel::setEncoding(const QString &encoding) {
    if (encoding_ == encoding)
        return;
    encoding_ = encoding;
    emit encodingChanged();
}

void DocumentViewModel::setFilePath(const QString &path) {
    if (file_path_ == path)
        return;
    file_path_ = path;
    if (!path.isEmpty()) {
        recovered_name_.clear();
        recovery_source_.clear();
    }
    emit filePathChanged();
    emit displayNameChanged();
}

void DocumentViewModel::setError(const QString &message) {
    last_error_ = message;
    emit lastErrorChanged();
    qWarning() << "[document]" << message;
}

void DocumentViewModel::clearErrorIfNeeded() {
    if (last_error_.isEmpty())
        return;
    last_error_.clear();
    emit lastErrorChanged();
}

void DocumentViewModel::clearError() {
    clearErrorIfNeeded();
}

bool DocumentViewModel::newDocument() {
    if (!file_)
        return false;
    try {
        AssFile tmp;
        const auto catalog = config::opt
            ? OPT_GET("Subtitle Format/ASS/Default Style Catalog")->GetString() : std::string{};
        tmp.LoadDefault();
        populateDefaultResolutions(tmp);
        StylesViewModel::loadDefaultCatalog(tmp, QString::fromStdString(catalog));
        QScopedValueRollback<bool> rebuilding(loading_document_, true);
        emit documentAboutToReload();
        file_->swap(tmp);
        save_change_timer_.stop();
        autosave_pending_ = false;
        layout_res_explicitly_cleared_ = false;
        // A new script starts with the currently open workspace media.
        grid_scroll_position_ = 0;
        setFilePath(QString());
        recovery_source_.clear();
        if (!recovered_name_.isEmpty()) {
            recovered_name_.clear();
            emit displayNameChanged();
        }
        clearErrorIfNeeded();
        if (gridModel_)
            gridModel_->refresh();
        updateSaveProperties(*file_, file_path_);
        // A brand new document is clean: the current contents are the baseline
        // every future undo returns to.
        if (undoManager_)
            undoManager_->resetToClean();
        setEncoding(QStringLiteral("UTF-8"));
        emit documentReloaded();
        return true;
    } catch (agi::Exception const &e) {
        setError(QString::fromStdString(e.GetMessage()));
        return false;
    } catch (std::exception const &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    }
}

bool DocumentViewModel::loadFromPath(const QString &rawPath, const QString &recoveryName,
                                     const QString &explicitCharset, int mkvTrackId) {
    if (!file_)
        return false;
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    const bool asAutosave = !recoveryName.isEmpty();
    if (!QFileInfo(path).isFile()) {
        setError(QStringLiteral("File not found: ") + path);
        return false;
    }

    try {
        const agi::fs::path native = aegisub_qt::ToNativePath(path);
        const bool fromMkv = !asAutosave && isMkvPath(path);
        std::string encoding;
        AssFile tmp;

        if (fromMkv) {
            if (mkvTrackId < 0) {
                std::string probeErr;
                const auto tracks = aegisub_qt::ProbeMkvSubtitleTracks(native, &probeErr);
                if (tracks.empty()) {
                    setError(probeErr.empty()
                        ? QStringLiteral("File has no recognised subtitle tracks.")
                        : QString::fromStdString(probeErr));
                    return false;
                }
                if (tracks.size() > 1) {
                    QVariantList list;
                    list.reserve(int(tracks.size()));
                    for (const auto &t : tracks) {
                        list.append(QVariantMap{
                            {QStringLiteral("id"), t.id},
                            {QStringLiteral("label"), QString::fromStdString(t.label)},
                            {QStringLiteral("description"), QString::fromStdString(t.codec)},
                        });
                    }
                    emit subtitleTrackSelectionRequired(path, list);
                    return false;
                }
                mkvTrackId = tracks.front().id;
            }
            std::string mkvErr;
            aegisub_qt::QtBackgroundRunner runner;
            if (!aegisub_qt::ReadMkvSubtitles(native, &tmp, mkvTrackId, &runner, &mkvErr)) {
                if (!mkvErr.empty())
                    setError(QString::fromStdString(mkvErr));
                return false;
            }
            if (tmp.Events.empty())
                tmp.Events.push_back(*new AssDialogue);
            if (tmp.GetScriptInfoAsInt("PlayResX") <= 0 && tmp.GetScriptInfoAsInt("PlayResY") <= 0)
                populateDefaultResolutions(tmp);
            encoding = "UTF-8";
        } else {
            // TextFileReader treats an empty encoding as a literal charset name
            // (not auto-detect), so detect it the same way the wx frontend does
            // and fall back to UTF-8 when detection is inconclusive.
            encoding = resolveCharsetName(explicitCharset);
            if (encoding.empty())
                encoding = agi::charset::Detect(native);
            if (encoding.empty())
                encoding = "UTF-8";

            // Parse into a temporary file first; only swap it in on success so a
            // broken file can never destroy the currently open document.
            if (isSrtPath(path)) {
                SRTSubtitleFormat format;
                format.ReadFile(&tmp, native, agi::vfr::Framerate(), encoding);
                if (tmp.Events.empty())
                    tmp.Events.push_back(*new AssDialogue);
                populateDefaultResolutions(tmp);
            }
            else {
                AssSubtitleFormat format;
                format.ReadFile(&tmp, native, agi::vfr::Framerate(), encoding);
            }
        }

        QScopedValueRollback<bool> rebuilding(loading_document_, true);
        emit documentAboutToReload();
        file_->swap(tmp);
        save_change_timer_.stop();
        autosave_pending_ = false;
        layout_res_explicitly_cleared_ = false;
        const auto base = QFileInfo(path).absoluteDir();
        linked_video_path_ = localPath(file_->Properties.video_file, base);
        linked_audio_path_ = localPath(file_->Properties.audio_file, base);
        linked_timecodes_path_ = localPath(file_->Properties.timecodes_file, base);
        linked_keyframes_path_ = localPath(file_->Properties.keyframes_file, base);
        const bool restoreUi = config::opt && OPT_GET("App/Save UI State")->GetBool();
        video_zoom_ = restoreUi ? file_->Properties.video_zoom : 0.;
        video_frame_ = restoreUi ? file_->Properties.video_position : 0;
        grid_scroll_position_ = restoreUi ? std::max(0, file_->Properties.scroll_position) : 0;
        if (asAutosave || fromMkv) {
            // Keep autosaves and MKV-extracted subtitles as unnamed documents so
            // Ctrl+S goes through Save As and never overwrites the source container.
            setFilePath(QString());
            recovery_source_ = asAutosave ? QFileInfo(path).canonicalFilePath() : QString();
            recovered_name_ = asAutosave
                ? recoveryName + QStringLiteral(" [Autosaved]")
                : QFileInfo(path).fileName() + QStringLiteral(" [MKV]");
            emit displayNameChanged();
        } else {
            setFilePath(path);
        }
        clearErrorIfNeeded();
        if (gridModel_) {
            gridModel_->refresh();
            const int activeRow = file_->Properties.active_row;
            if (restoreUi) gridModel_->restoreActiveRow(activeRow);
        }
        // The freshly loaded contents are the clean baseline: undo stops here.
        if (undoManager_)
            undoManager_->resetToClean();
        setEncoding(QString::fromStdString(encoding));
        if (!asAutosave && !fromMkv) {
            backupOriginal(path);
            emit fileOpened(QFileInfo(path).absoluteFilePath());
            requestLinkedMedia(path);
        }
        emit documentReloaded();
        loading_document_ = false;
        qInfo() << "[document]" << (asAutosave ? "recovered autosave" : (fromMkv ? "extracted mkv" : "loaded"))
                << path << "encoding" << QString::fromStdString(encoding)
                << "lines" << int(file_->Events.size());
        return true;
    } catch (agi::Exception const &e) {
        setError(QString::fromStdString(e.GetMessage()));
        return false;
    } catch (std::exception const &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    }
}

bool DocumentViewModel::openFile(const QUrl &url) {
    return openFileWithCharset(url, {});
}

bool DocumentViewModel::openFileWithCharset(const QUrl &url, const QString &charset) {
    if (!url.isLocalFile()) {
        setError(QStringLiteral("Only local files are supported"));
        return false;
    }
    return loadFromPath(aegisub_qt::normalizeLocalFilePath(url), {}, charset);
}

bool DocumentViewModel::openLocalPath(const QString &path) {
    return loadFromPath(path);
}

bool DocumentViewModel::openLocalPathWithCharset(const QString &path, const QString &charset) {
    return loadFromPath(path, {}, charset);
}

bool DocumentViewModel::saveToPath(const QString &rawPath, const QString &explicitCharset) {
    if (!file_)
        return false;
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (!recovery_source_.isEmpty() && QFileInfo(path).canonicalFilePath() == recovery_source_) {
        setError(QStringLiteral("Choose a different file name to save this recovered copy."));
        return false;
    }
    try {
        std::string outEncoding = resolveCharsetName(explicitCharset);
        if (outEncoding.empty())
            outEncoding = "UTF-8";
        bool syncedLayoutRes = false;
        if (isSrtPath(path)) {
            SRTSubtitleFormat format;
            format.WriteFile(file_, aegisub_qt::ToNativePath(path), agi::vfr::Framerate(), outEncoding);
        }
        else {
            AssSubtitleFormat format;
            AssFile copy(*file_);
            copy.Properties = file_->Properties;
            syncedLayoutRes = ensureEffectiveLayoutResolution(copy);
            updateSaveProperties(copy, path);
            pruneUnusedFolds(copy);
            format.WriteFile(&copy, aegisub_qt::ToNativePath(path), agi::vfr::Framerate(), outEncoding);
            if (syncedLayoutRes) {
                ensureEffectiveLayoutResolution(*file_);
                if (undoManager_)
                    undoManager_->refreshCurrentSnapshot();
            }
        }
        setFilePath(path);
        updateSaveProperties(*file_, path);
        autosave_pending_ = false;
        save_change_timer_.stop();
        // The undo position at save time becomes the "clean" reference, so the
        // title bar drops the '*' and undoing back here clears it again.
        if (undoManager_)
            undoManager_->markSaved();
        if (syncedLayoutRes)
            emit scriptInfoUpdated();
        setEncoding(QString::fromStdString(outEncoding));
        clearErrorIfNeeded();
        qInfo() << "[document] saved" << path << "encoding" << QString::fromStdString(outEncoding);
        return true;
    } catch (agi::Exception const &e) {
        setError(QString::fromStdString(e.GetMessage()));
        return false;
    } catch (std::exception const &e) {
        setError(QString::fromUtf8(e.what()));
        return false;
    }
}

bool DocumentViewModel::saveFile() {
    if (file_path_.isEmpty())
        return false;
    return saveToPath(file_path_);
}

bool DocumentViewModel::saveFileAs(const QUrl &url) {
    return saveFileAsWithCharset(url, {});
}

bool DocumentViewModel::saveFileAsWithCharset(const QUrl &url, const QString &charset) {
    if (!url.isLocalFile()) {
        setError(QStringLiteral("Only local files are supported"));
        return false;
    }
    return saveToPath(aegisub_qt::normalizeLocalFilePath(url), charset);
}

bool DocumentViewModel::saveLocalPath(const QString &path) {
    return saveToPath(path);
}

bool DocumentViewModel::saveLocalPathWithCharset(const QString &path, const QString &charset) {
    return saveToPath(path, charset);
}

bool DocumentViewModel::canSaveAsSrt() const {
    if (!file_)
        return true;
    SRTSubtitleFormat format;
    return format.CanSave(file_);
}

bool DocumentViewModel::hasMkvSubtitles(const QString &rawPath) const {
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    if (path.isEmpty() || !QFileInfo(path).isFile())
        return false;
    return aegisub_qt::HasMkvSubtitles(aegisub_qt::ToNativePath(path));
}

bool DocumentViewModel::openSubtitlesFromVideo(const QString &videoPath) {
    if (videoPath.isEmpty())
        return false;
    return loadFromPath(videoPath);
}

bool DocumentViewModel::openLocalPathWithSubtitleTrack(const QString &path, int trackId) {
    return loadFromPath(path, {}, {}, trackId);
}

void DocumentViewModel::cancelPendingTrackSelection() {
    clearErrorIfNeeded();
}

QVariantList DocumentViewModel::autosaveFiles() const {
    QVariantList result;
    QSet<QString> seen;
    for (const auto &source : recoverySources) {
        const auto directory = recoveryDirectory(source, file_path_);
        if (directory.isEmpty() || !QDir(directory).exists()) continue;
        const QDir dir(directory);
        const auto suffix = QString::fromLatin1(source.suffix);
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name);
        for (const auto &entry : entries) {
            const auto filename = entry.fileName();
            if (!filename.endsWith(suffix, Qt::CaseInsensitive)) continue;
            // An overlapping recovered root can also contain classified files.
            const auto canonical = entry.canonicalFilePath();
            if (canonical.isEmpty() || seen.contains(canonical)) continue;
            seen.insert(canonical);
            const auto parsed = parseRecoveryName(filename, source);
            const auto time = parsed.timestamp.isValid() ? parsed.timestamp : entry.lastModified();
            result.append(QVariantMap{
                {QStringLiteral("name"), parsed.script},
                {QStringLiteral("fileName"), filename},
                {QStringLiteral("path"), entry.absoluteFilePath()},
                {QStringLiteral("canonicalPath"), canonical},
                {QStringLiteral("source"), QString::fromLatin1(source.kind)},
                {QStringLiteral("modified"), time.toString(time.time().msec()
                    ? QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz") : QStringLiteral("yyyy-MM-dd HH:mm:ss"))},
                {QStringLiteral("modifiedMs"), time.toMSecsSinceEpoch()},
                {QStringLiteral("size"), formatFileSize(entry.size())},
                {QStringLiteral("sizeBytes"), entry.size()},
            });
        }
    }
    std::sort(result.begin(), result.end(), [](const QVariant &a, const QVariant &b) {
        const auto left = a.toMap();
        const auto right = b.toMap();
        const auto leftTime = left.value(QStringLiteral("modifiedMs")).toLongLong();
        const auto rightTime = right.value(QStringLiteral("modifiedMs")).toLongLong();
        if (leftTime != rightTime) return leftTime > rightTime;
        return left.value(QStringLiteral("path")).toString() < right.value(QStringLiteral("path")).toString();
    });
    return result;
}

QVariantList DocumentViewModel::autosaveGroups() const {
    struct Group { QString name; QVariantList versions; };
    QList<Group> groups;
    QHash<QString, qsizetype> indexes;
    for (const auto &version : autosaveFiles()) {
        const auto name = version.toMap().value(QStringLiteral("name")).toString();
#ifdef _WIN32
        const auto key = name.toCaseFolded();
#else
        const auto &key = name;
#endif
        auto it = indexes.constFind(key);
        if (it == indexes.cend()) {
            const auto index = groups.size();
            groups.append({name, {version}});
            indexes.insert(key, index);
        } else {
            groups[*it].versions.append(version);
        }
    }
    QVariantList result;
    for (const auto &group : groups)
        result.append(QVariantMap{{QStringLiteral("name"), group.name},
                                  {QStringLiteral("versions"), group.versions}});
    return result;
}

bool DocumentViewModel::openAutosave(const QString &path) {
    return selectAutosave(path) && openSelectedAutosave();
}

bool DocumentViewModel::selectAutosave(const QString &rawPath) {
    clearSelectedAutosave();
    const QString path = aegisub_qt::normalizeLocalFilePath(rawPath);
    const QFileInfo requested(path);
    if (requested.isAbsolute()) {
        const auto absolute = QDir::cleanPath(requested.absoluteFilePath());
        for (const auto &item : autosaveFiles()) {
            auto version = item.toMap();
            if (version.value(QStringLiteral("path")).toString() == absolute) {
                selected_recovery_ = std::move(version);
                return true;
            }
        }
    }
    setError(QStringLiteral("Recovery file is no longer available: ") + path);
    return false;
}

bool DocumentViewModel::openSelectedAutosave() {
    const auto version = std::exchange(selected_recovery_, {});
    const auto path = version.value(QStringLiteral("path")).toString();
    const QFileInfo file(path);
    // The dirty guard can Save As into a different directory. Validate the
    // selected entry against the canonical path captured before that save.
    if (!path.isEmpty() && file.isFile() && file.isReadable() && !file.isSymLink() &&
        file.canonicalFilePath() == version.value(QStringLiteral("canonicalPath")).toString())
        return loadFromPath(path, version.value(QStringLiteral("name")).toString());
    setError(QStringLiteral("Recovery file is no longer available: ") + path);
    return false;
}

void DocumentViewModel::clearSelectedAutosave() {
    selected_recovery_.clear();
}

bool DocumentViewModel::hasLocalFileUrls(const QList<QUrl> &urls) const {
    for (const QUrl &url : urls) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())
            return true;
    }
    return false;
}

QVariantMap DocumentViewModel::classifyDroppedUrls(const QList<QUrl> &urls) const {
    QStringList paths;
    paths.reserve(urls.size());
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    }
    return classifyLocalPaths(paths);
}

QVariantMap DocumentViewModel::classifyLocalPaths(const QStringList &paths) {
    // Keep these lists sorted (aligned with Project::LoadList in src/project.cpp).
    static constexpr const char *kVideoExts[] = {
        ".asf", ".avi", ".avs", ".d2v", ".h264", ".hevc", ".m2ts",
        ".m4v", ".mkv", ".mov", ".mp4", ".mpeg", ".mpg", ".ogm",
        ".rm", ".rmvb", ".ts", ".webm", ".wmv", ".y4m", ".yuv"
    };
    static constexpr const char *kSubsExts[] = {
        ".ass", ".mks", ".srt", ".ssa"
    };
    static constexpr const char *kAudioExts[] = {
        ".aac", ".ac3", ".ape", ".dts", ".eac3", ".flac", ".m4a",
        ".mka", ".mp3", ".ogg", ".opus", ".w64", ".wav", ".wma"
    };
    const auto matches = [](const char *const *begin, const char *const *end, const QString &ext) {
        const QByteArray utf8 = ext.toUtf8();
        return std::binary_search(begin, end, utf8.constData(), [](const char *a, const char *b) {
            return std::strcmp(a, b) < 0;
        });
    };

    QString subtitle;
    QString video;
    QString audio;
    QString timecodes;
    QString keyframes;

    for (const QString &rawPath : paths) {
        const QString normalizedPath = aegisub_qt::normalizeLocalFilePath(rawPath);
        const QFileInfo info(normalizedPath);
        if (!info.isFile())
            continue;
        const QString absPath = info.absoluteFilePath();
        const QString ext = QLatin1Char('.') + info.suffix().toLower();

        if (ext == QLatin1String(".txt")) {
            const auto native = aegisub_qt::ToNativePath(absPath);
            if (timecodes.isEmpty()) {
                try {
                    const agi::vfr::Framerate tc(native);
                    if (tc.IsLoaded()) {
                        timecodes = absPath;
                        continue;
                    }
                } catch (...) {
                }
            }
            if (keyframes.isEmpty()) {
                try {
                    (void)agi::keyframe::Load(native);
                    keyframes = absPath;
                    continue;
                } catch (...) {
                }
            }
            continue;
        }
        if (ext == QLatin1String(".log") || ext == QLatin1String(".pass")
            || ext == QLatin1String(".stats")) {
            if (keyframes.isEmpty()) {
                try {
                    (void)agi::keyframe::Load(aegisub_qt::ToNativePath(absPath));
                    keyframes = absPath;
                    continue;
                } catch (...) {
                }
            }
            continue;
        }

        if (subtitle.isEmpty() && matches(std::begin(kSubsExts), std::end(kSubsExts), ext))
            subtitle = absPath;
        if (video.isEmpty() && matches(std::begin(kVideoExts), std::end(kVideoExts), ext))
            video = absPath;
        if (audio.isEmpty() && matches(std::begin(kAudioExts), std::end(kAudioExts), ext))
            audio = absPath;
    }

    const bool hasSupported = !subtitle.isEmpty() || !video.isEmpty() || !audio.isEmpty()
                              || !timecodes.isEmpty() || !keyframes.isEmpty();
    return QVariantMap{
        {QStringLiteral("subtitle"), subtitle},
        {QStringLiteral("video"), video},
        {QStringLiteral("videoUrl"), video.isEmpty() ? QUrl{} : QUrl::fromLocalFile(video)},
        {QStringLiteral("audio"), audio},
        {QStringLiteral("audioUrl"), audio.isEmpty() ? QUrl{} : QUrl::fromLocalFile(audio)},
        {QStringLiteral("timecodes"), timecodes},
        {QStringLiteral("keyframes"), keyframes},
        {QStringLiteral("hasSupported"), hasSupported},
    };
}

QVariantMap DocumentViewModel::parseCommandLineFiles(const QStringList &args) {
    QString explicitVideo;
    QString explicitAudio;
    QStringList positional;
    for (int i = 1; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        if (arg == QLatin1String("--video") && i + 1 < args.size()) {
            explicitVideo = args.at(++i);
            continue;
        }
        if (arg == QLatin1String("--audio") && i + 1 < args.size()) {
            explicitAudio = args.at(++i);
            continue;
        }
        if (arg.startsWith(QLatin1Char('-')))
            continue;
        positional.append(arg);
    }

    QVariantMap result = classifyLocalPaths(positional);
    if (!explicitVideo.isEmpty()) {
        result.insert(QStringLiteral("video"), explicitVideo);
        result.insert(QStringLiteral("videoUrl"), QUrl::fromLocalFile(explicitVideo));
    }
    if (!explicitAudio.isEmpty()) {
        result.insert(QStringLiteral("audio"), explicitAudio);
        result.insert(QStringLiteral("audioUrl"), QUrl::fromLocalFile(explicitAudio));
    }
    const bool hasSupported = !result.value(QStringLiteral("subtitle")).toString().isEmpty()
                              || !result.value(QStringLiteral("video")).toString().isEmpty()
                              || !result.value(QStringLiteral("audio")).toString().isEmpty()
                              || !result.value(QStringLiteral("timecodes")).toString().isEmpty()
                              || !result.value(QStringLiteral("keyframes")).toString().isEmpty();
    result.insert(QStringLiteral("hasSupported"), hasSupported);
    return result;
}
