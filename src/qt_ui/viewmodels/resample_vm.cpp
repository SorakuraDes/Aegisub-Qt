// The ASS headers must precede Qt's signals/slots macros.
#include "../../ass_file.h"
#include "../../resolution_resampler.h"

#include "resample_vm.h"
#include "video_vm.h"

#include <algorithm>

namespace {

constexpr int kMatrixCount = 9; // None, TV.601, PC.601, TV.709, PC.709, TV.FCC, PC.FCC, TV.240M, PC.240M

} // namespace

ResampleViewModel::ResampleViewModel(AssFile *file, VideoViewModel *videoVM, QObject *parent)
: QObject(parent)
, file_(file)
, video_vm_(videoVM) {
    if (video_vm_) {
        connect(video_vm_, &VideoViewModel::videoInfoChanged,
                this, &ResampleViewModel::videoDimensionsChanged);
        connect(video_vm_, &VideoViewModel::videoDetailsChanged,
                this, &ResampleViewModel::videoDimensionsChanged);
    }
    refreshSource();
}

int ResampleViewModel::videoWidth() const {
    return video_vm_ && video_vm_->hasVideo() ? video_vm_->videoWidth() : 0;
}

int ResampleViewModel::videoHeight() const {
    return video_vm_ && video_vm_->hasVideo() ? video_vm_->videoHeight() : 0;
}

int ResampleViewModel::videoMatrixIndex() const {
    if (!video_vm_ || !video_vm_->hasVideo())
        return static_cast<int>(YCbCrMatrix::rgb);
    return static_cast<int>(MatrixFromString(video_vm_->realColorSpace().toStdString()));
}

QStringList ResampleViewModel::matrixNames() const {
    QStringList names;
    for (const auto &name : MatrixNames())
        names.append(QString::fromStdString(name));
    return names;
}

void ResampleViewModel::refreshSource() {
    int width = 384;
    int height = 288;
    int matrixIndex = static_cast<int>(YCbCrMatrix::tv_709);
    if (file_) {
        file_->GetResolution(width, height);
        matrixIndex = static_cast<int>(MatrixFromString(file_->GetScriptInfo("YCbCr Matrix")));
    }
    if (width == source_width_ && height == source_height_ && matrixIndex == script_matrix_index_)
        return;
    source_width_ = width;
    source_height_ = height;
    script_matrix_index_ = matrixIndex;
    emit sourceChanged();
}

bool ResampleViewModel::apply(const QString &width, const QString &height) {
    bool validWidth = false;
    bool validHeight = false;
    const int targetWidth = width.toInt(&validWidth);
    const int targetHeight = height.toInt(&validHeight);
    if (!file_ || !validWidth || !validHeight || targetWidth < 1 || targetHeight < 1)
        return false;

    refreshSource();
    if (source_width_ < 1 || source_height_ < 1)
        return false;
    if (targetWidth == file_->GetScriptInfoAsInt("PlayResX") &&
        targetHeight == file_->GetScriptInfoAsInt("PlayResY") &&
        targetWidth == file_->GetScriptInfoAsInt("LayoutResX") &&
        targetHeight == file_->GetScriptInfoAsInt("LayoutResY"))
        return true;

    return applyWithArMode(targetWidth, targetHeight, static_cast<int>(ResampleARMode::Stretch));
}

bool ResampleViewModel::applyWithArMode(int destWidth, int destHeight, int arMode) {
    if (!file_ || destWidth < 1 || destHeight < 1)
        return false;
    refreshSource();
    if (source_width_ < 1 || source_height_ < 1)
        return false;
    return applyFull(source_width_, source_height_, destWidth, destHeight, arMode,
                     0, 0, 0, 0,
                     static_cast<int>(YCbCrMatrix::rgb),
                     static_cast<int>(YCbCrMatrix::rgb));
}

bool ResampleViewModel::applyFull(int sourceX, int sourceY, int destX, int destY, int arMode,
                                  int marginLeft, int marginRight, int marginTop, int marginBottom,
                                  int sourceMatrixIndex, int destMatrixIndex) {
    if (!file_ || sourceX < 1 || sourceY < 1 || destX < 1 || destY < 1)
        return false;
    if (arMode < 0 || arMode > static_cast<int>(ResampleARMode::Manual))
        return false;
    if (sourceMatrixIndex < 0 || sourceMatrixIndex >= kMatrixCount ||
        destMatrixIndex < 0 || destMatrixIndex >= kMatrixCount)
        return false;

    const auto mode = static_cast<ResampleARMode>(arMode);
    ResampleSettings settings{};
    settings.source_x = sourceX;
    settings.source_y = sourceY;
    settings.dest_x = destX;
    settings.dest_y = destY;
    settings.ar_mode = mode;
    settings.source_matrix = static_cast<YCbCrMatrix>(sourceMatrixIndex);
    settings.dest_matrix = static_cast<YCbCrMatrix>(destMatrixIndex);

    if (mode == ResampleARMode::Manual) {
        if (sourceX + marginLeft + marginRight < 1 || sourceY + marginTop + marginBottom < 1)
            return false;
        settings.margin[0] = marginLeft;
        settings.margin[1] = marginRight;
        settings.margin[2] = marginTop;
        settings.margin[3] = marginBottom;
    }

    // Keep LayoutResX/Y aligned with PlayResX/Y in the exact same undo commit
    // produced by ResampleResolution() so saved scripts never trigger the
    // upstream arch1t3cht "LayoutRes not set" warning.
    const std::string previousLayoutX = file_->GetScriptInfo("LayoutResX");
    const std::string previousLayoutY = file_->GetScriptInfo("LayoutResY");
    file_->SetScriptInfo("LayoutResX", std::to_string(destX));
    file_->SetScriptInfo("LayoutResY", std::to_string(destY));
    try {
        ResampleResolution(file_, settings);
    } catch (...) {
        file_->SetScriptInfo("LayoutResX", previousLayoutX);
        file_->SetScriptInfo("LayoutResY", previousLayoutY);
        throw;
    }
    refreshSource();
    return true;
}
