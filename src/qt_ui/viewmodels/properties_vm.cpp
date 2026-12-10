// Must come before any Qt header: agi::signal (via ass_file.h) has members
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../../ass_file.h"

#include "properties_vm.h"

#include "../commit_bridge.h"
#include "undo_manager.h"
#include "video_vm.h"

#include "../../ass_dialogue.h"
#include "../../ass_info.h"
#include "../../ass_style.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

constexpr const char *kStylesFormatLine =
    "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, "
    "BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, "
    "BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding";
constexpr const char *kEventsFormatLine =
    "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text";

std::string toUtf8StdString(const QString &s) {
    const QByteArray utf8 = s.toUtf8();
    return std::string(utf8.constData(), size_t(utf8.size()));
}

constexpr int kCoalesceWindowMs = 1000;

/// Every field the wx dialog writes, in the order the form presents them.
const char *const kEditableInfoKeys[] = {
    "Title", "Original Script", "Original Translation", "Original Editing",
    "Original Timing", "Synch Point", "Script Updated By", "Update Details",
    "PlayResX", "PlayResY", "LayoutResX", "LayoutResY", "WrapStyle",
    "ScaledBorderAndShadow", "YCbCr Matrix",
};

bool isEditableInfoKey(const QString &key) {
    for (const char *candidate : kEditableInfoKeys) {
        if (key == QLatin1String(candidate))
            return true;
    }
    return false;
}

} // namespace

PropertiesViewModel::PropertiesViewModel(AssFile *file, TranslationService *i18n,
                                         UndoManager *undoManager, QObject *parent)
: QObject(parent)
, file_(file)
, i18n_(i18n)
, undo_manager_(undoManager)
, coalesce_timer_(this)
{
    coalesce_timer_.setSingleShot(true);
    coalesce_timer_.setInterval(kCoalesceWindowMs);
    connect(&coalesce_timer_, &QTimer::timeout, this, [this] { commit_id_ = -1; });

    if (file_)
        commit_connection_ = file_->AddCommitListener(&PropertiesViewModel::onFileCommitted, this);
    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &PropertiesViewModel::onRestored);
}

void PropertiesViewModel::notifyScriptInfoChanged() {
    emit scriptTitleChanged();
    emit playResXChanged();
    emit playResYChanged();
    emit layoutResXChanged();
    emit layoutResYChanged();
    emit scriptInfoChanged();
}

void PropertiesViewModel::onFileCommitted(int type) {
    if ((type & (AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_NEW)) == 0)
        return;
    notifyScriptInfoChanged();
}

void PropertiesViewModel::onRestored() {
    // Undo/redo may have replaced the whole [Script Info] section.
    commit_id_ = -1;
    notifyScriptInfoChanged();
}

void PropertiesViewModel::handleDocumentReload() {
    coalesce_timer_.stop();
    commit_id_ = -1;
    notifyScriptInfoChanged();
}

void PropertiesViewModel::commitScriptInfo(const QString &description) {
    if (!file_)
        return;
    commit_id_ =
        aegisub_qt::commit(file_, toUtf8StdString(description), AssFile::COMMIT_SCRIPTINFO, commit_id_);
    coalesce_timer_.start();
}

QString PropertiesViewModel::scriptTitle() const {
    return file_ ? QString::fromUtf8(file_->GetScriptInfo("Title").c_str()) : QString();
}

void PropertiesViewModel::setScriptTitle(const QString &title) {
    if (!file_ || scriptTitle() == title)
        return;
    file_->SetScriptInfo("Title", title.toUtf8().toStdString());
    commitScriptInfo(QStringLiteral("Edit script title"));
    emit scriptTitleChanged();
}

int PropertiesViewModel::playResX() const {
    return file_ ? file_->GetScriptInfoAsInt("PlayResX") : 0;
}

void PropertiesViewModel::setPlayResX(int value) {
    if (!file_ || playResX() == value)
        return;
    file_->SetScriptInfo("PlayResX", std::to_string(value));
    commitScriptInfo(QStringLiteral("Edit PlayResX"));
    emit playResXChanged();
}

int PropertiesViewModel::playResY() const {
    return file_ ? file_->GetScriptInfoAsInt("PlayResY") : 0;
}

void PropertiesViewModel::setPlayResY(int value) {
    if (!file_ || playResY() == value)
        return;
    file_->SetScriptInfo("PlayResY", std::to_string(value));
    commitScriptInfo(QStringLiteral("Edit PlayResY"));
    emit playResYChanged();
}

int PropertiesViewModel::layoutResX() const {
    return file_ ? file_->GetScriptInfoAsInt("LayoutResX") : 0;
}

void PropertiesViewModel::setLayoutResX(int value) {
    if (!file_ || layoutResX() == value)
        return;
    file_->SetScriptInfo("LayoutResX", value > 0 ? std::to_string(value) : std::string());
    commitScriptInfo(QStringLiteral("Edit LayoutResX"));
    if (value > 0 && layoutResY() > 0)
        emit layoutResExplicitlyClearedChanged(false);
    else if (value <= 0 && layoutResY() <= 0)
        emit layoutResExplicitlyClearedChanged(true);
    emit layoutResXChanged();
}

int PropertiesViewModel::layoutResY() const {
    return file_ ? file_->GetScriptInfoAsInt("LayoutResY") : 0;
}

void PropertiesViewModel::setLayoutResY(int value) {
    if (!file_ || layoutResY() == value)
        return;
    file_->SetScriptInfo("LayoutResY", value > 0 ? std::to_string(value) : std::string());
    commitScriptInfo(QStringLiteral("Edit LayoutResY"));
    if (value > 0 && layoutResX() > 0)
        emit layoutResExplicitlyClearedChanged(false);
    else if (value <= 0 && layoutResX() <= 0)
        emit layoutResExplicitlyClearedChanged(true);
    emit layoutResYChanged();
}

QVariantMap PropertiesViewModel::scriptInfoValues() const {
    QVariantMap values;
    if (!file_)
        return values;
    for (const char *key : kEditableInfoKeys)
        values.insert(QString::fromLatin1(key),
                      QString::fromUtf8(file_->GetScriptInfo(key).c_str()));
    return values;
}

QStringList PropertiesViewModel::ycbcrMatrixOptions() const {
    // Copied from src/resolution_resampler.cpp MatrixNames(); that translation
    // unit also contains wx dialogs and is deliberately not linked here.
    return {QStringLiteral("None"), QStringLiteral("TV.601"), QStringLiteral("PC.601"),
            QStringLiteral("TV.709"), QStringLiteral("PC.709"), QStringLiteral("TV.FCC"),
            QStringLiteral("PC.FCC"), QStringLiteral("TV.240M"), QStringLiteral("PC.240M")};
}

bool PropertiesViewModel::hasVideo() const {
    return video_ && video_->hasVideo();
}

QString PropertiesViewModel::videoResolutionText() const {
    if (!hasVideo())
        return QString();
    return QStringLiteral("%1 x %2").arg(video_->displayWidth()).arg(video_->displayHeight());
}

QVariantList PropertiesViewModel::videoResolution() const {
    QVariantList result;
    if (!hasVideo())
        return result;
    result.append(video_->displayWidth());
    result.append(video_->displayHeight());
    return result;
}

int PropertiesViewModel::applyScriptInfo(const QVariantMap &values) {
    if (!file_)
        return 0;

    const int prevLayoutX = file_->GetScriptInfoAsInt("LayoutResX");
    const int prevLayoutY = file_->GetScriptInfoAsInt("LayoutResY");
    int count = 0;
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        if (!isEditableInfoKey(it.key()))
            continue;
        const std::string key = it.key().toStdString();
        const std::string value = it.value().toString().toStdString();
        if (file_->GetScriptInfo(key) == value)
            continue;
        file_->SetScriptInfo(key, value);
        ++count;
    }

    if (count == 0)
        return 0;

    const int nextLayoutX = file_->GetScriptInfoAsInt("LayoutResX");
    const int nextLayoutY = file_->GetScriptInfoAsInt("LayoutResY");
    if (nextLayoutX > 0 && nextLayoutY > 0)
        emit layoutResExplicitlyClearedChanged(false);
    else if ((prevLayoutX > 0 || prevLayoutY > 0) && nextLayoutX <= 0 && nextLayoutY <= 0)
        emit layoutResExplicitlyClearedChanged(true);

    // A form OK is one undo step even when several fields changed. The dialog
    // also closes the coalescing window so a following edit starts a new step.
    coalesce_timer_.stop();
    commit_id_ = aegisub_qt::commit(file_, "property changes", AssFile::COMMIT_SCRIPTINFO, -1);

    notifyScriptInfoChanged();
    return count;
}

void PropertiesViewModel::setVideoViewModel(VideoViewModel *video) {
    if (video_ == video)
        return;
    if (video_) {
        disconnect(video_, nullptr, this, nullptr);
    }
    video_ = video;
    if (video_) {
        connect(video_, &VideoViewModel::hasVideoChanged, this,
                &PropertiesViewModel::videoAvailabilityChanged);
        connect(video_, &VideoViewModel::videoInfoChanged, this,
                &PropertiesViewModel::videoAvailabilityChanged);
    }
    emit videoAvailabilityChanged();
}

void PropertiesViewModel::dumpAss() {
    if (!file_) {
        std::printf("[dumpAss] no AssFile\n");
        std::fflush(stdout);
        return;
    }

    std::string out = "[Script Info]\n";
    for (auto const &info : file_->Info)
        out += info.GetEntryData() + "\n";

    out += "\n[V4+ Styles]\n";
    out += std::string(kStylesFormatLine) + "\n";
    for (auto const &style : file_->Styles)
        out += style.GetEntryData() + "\n";

    out += "\n[Events]\n";
    out += std::string(kEventsFormatLine) + "\n";
    for (auto const &line : file_->Events)
        out += line.GetEntryData() + "\n";

    std::printf("%s", out.c_str());
    std::fflush(stdout);
}
