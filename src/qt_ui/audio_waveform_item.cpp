#include "audio_waveform_item.h"

#include "viewmodels/audio_vm.h"
#include "viewmodels/karaoke_vm.h"

#include <QColor>
#include <QCursor>
#include <QFont>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {
constexpr double kGrabRadiusPx = 6.0;
constexpr double kDragTimingThresholdPx = 3.0;

QColor blend(const QColor &a, const QColor &b, float t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

QString formatTick(double milliseconds, double step_ms) {
    const int ms = int(std::max(0.0, milliseconds));
    const int total_seconds = ms / 1000;
    const int minutes = total_seconds / 60;
    const int seconds = total_seconds % 60;
    if (total_seconds >= 3600) {
        const int hours = total_seconds / 3600;
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    if (step_ms < 1000.0) {
        return QStringLiteral("%1:%2.%3")
            .arg(minutes)
            .arg(seconds, 2, 10, QLatin1Char('0'))
            .arg((ms % 1000) / 100);
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
}

} // namespace

AudioWaveformItem::AudioWaveformItem(QQuickItem *parent)
: QQuickPaintedItem(parent)
{
    setOpaquePainting(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    deferred_refresh_timer_.setSingleShot(true);
    connect(&deferred_refresh_timer_, &QTimer::timeout, this, [this] {
        force_full_refresh_ = true;
        polish();
    });
    zoom_anim_timer_.setTimerType(Qt::PreciseTimer);
    zoom_anim_timer_.setInterval(16);
    connect(&zoom_anim_timer_, &QTimer::timeout, this, [this] { stepZoomAnimation(); });
}

double AudioWaveformItem::targetZoomPxPerSec() const {
    if (zoom_anim_active_)
        return zoom_anim_target_px_per_sec_;
    return vm_ ? vm_->zoomPxPerSec() : 100.0;
}

void AudioWaveformItem::stopZoomAnimation(bool refreshNow) {
    const bool wasActive = zoom_anim_active_;
    zoom_anim_timer_.stop();
    zoom_anim_active_ = false;
    if (refreshNow && (wasActive || deferred_refresh_timer_.isActive())) {
        deferred_refresh_timer_.stop();
        force_full_refresh_ = true;
        polish();
        update();
    }
}

void AudioWaveformItem::startOrExtendSmoothZoom(double factor, double anchorX) {
    if (!vm_ || !vm_->hasAudio() || !std::isfinite(factor) || factor <= 0.0)
        return;

    const double clampedAnchorX = std::clamp(anchorX, 0.0, std::max(1.0, width()));
    const double currentZoom = std::max(1.0, vm_->zoomPxPerSec());
    const double baseZoom = zoom_anim_active_ ? zoom_anim_target_px_per_sec_ : currentZoom;
    const double targetZoom = std::clamp(baseZoom * factor, 20.0, 800.0);

    if (!zoom_anim_active_ || std::abs(clampedAnchorX - zoom_anim_anchor_x_) > 2.0) {
        zoom_anim_anchor_x_ = clampedAnchorX;
        zoom_anim_anchor_ms_ = xToMs(clampedAnchorX);
    }
    zoom_anim_target_px_per_sec_ = targetZoom;

    if (std::abs(std::log(targetZoom) - std::log(currentZoom)) < 0.0015) {
        stopZoomAnimation(true);
        return;
    }

    zoom_anim_active_ = true;
    zoom_anim_clock_.restart();
    if (!zoom_anim_timer_.isActive())
        zoom_anim_timer_.start();
    // Advance one small initial slice for immediate zero-latency visual response,
    // leaving the remainder to ease smoothly over subsequent 16 ms frames.
    stepZoomAnimation(8.0);
}

void AudioWaveformItem::stepZoomAnimation(double overrideDtMs) {
    if (!zoom_anim_active_ || !vm_ || !vm_->hasAudio()) {
        stopZoomAnimation(false);
        return;
    }

    constexpr double kTauMs = 55.0;
    const double dtMs = overrideDtMs > 0.0
        ? overrideDtMs
        : std::clamp(double(zoom_anim_clock_.restart()), 1.0, 50.0);
    const double currentZoom = std::max(1.0, vm_->zoomPxPerSec());
    const double targetZoom = std::clamp(zoom_anim_target_px_per_sec_, 20.0, 800.0);
    const double logCurrent = std::log(currentZoom);
    const double logTarget = std::log(targetZoom);
    const double logDiff = logTarget - logCurrent;

    if (std::abs(logDiff) < 0.0015) {
        applying_zoom_anim_ = true;
        vm_->setZoomAtAnchor(targetZoom, zoom_anim_anchor_x_, zoom_anim_anchor_ms_);
        applying_zoom_anim_ = false;
        stopZoomAnimation(true);
        return;
    }

    const double alpha = 1.0 - std::exp(-dtMs / kTauMs);
    const double nextZoom = std::exp(logCurrent + logDiff * alpha);
    applying_zoom_anim_ = true;
    vm_->setZoomAtAnchor(nextZoom, zoom_anim_anchor_x_, zoom_anim_anchor_ms_);
    applying_zoom_anim_ = false;
}

QObject *AudioWaveformItem::karaokeViewModel() const { return karaoke_; }

void AudioWaveformItem::setKaraokeViewModel(QObject *view_model) {
    KaraokeViewModel *vm = qobject_cast<KaraokeViewModel *>(view_model);
    if (karaoke_ == vm)
        return;

    if (karaoke_)
        disconnect(karaoke_, nullptr, this, nullptr);
    karaoke_ = vm;

    if (karaoke_) {
        connect(karaoke_, &KaraokeViewModel::syllablesChanged, this, [this] { update(); });
        connect(karaoke_, &KaraokeViewModel::activeSyllableChanged, this, [this] { update(); });
        connect(karaoke_, &KaraokeViewModel::karaokeModeChanged, this, [this] {
            // Leaving karaoke mode must restore ordinary red/blue dragging with
            // no stale boundary drag holding the mouse grab.
            if (!karaoke_ || !karaoke_->karaokeMode())
                resetDrag();
            update();
        });
    }

    resetDrag();
    update();
    emit karaokeViewModelChanged();
}

QObject *AudioWaveformItem::viewModel() const { return vm_; }

void AudioWaveformItem::setViewModel(QObject *view_model) {
    AudioViewModel *vm = qobject_cast<AudioViewModel *>(view_model);
    if (vm_ == vm)
        return;

    if (vm_)
        disconnect(vm_, nullptr, this, nullptr);
    vm_ = vm;

    if (vm_) {
        // Only audio or viewport changes can require new peaks/spectrum.
        // Ordinary playhead ticks just repaint the overlay.
        connect(vm_, &AudioViewModel::audioChanged, this, [this] {
            stopZoomAnimation(false);
            invalidatePeaks();
            update();
        });
        connect(vm_, &AudioViewModel::viewChanged, this, [this] {
            if (!applying_zoom_anim_)
                stopZoomAnimation(false);
            polish();
            update();
        });
        connect(vm_, &AudioViewModel::spectrumModeChanged, this, [this] {
            force_full_refresh_ = true;
            polish();
            update();
        });
        connect(vm_, &AudioViewModel::verticalZoomChanged, this, [this] {
            if (vm_ && vm_->spectrumMode() && !spectrum_rows_.empty())
                rebuildSpectrumImage();
            update();
        });
        connect(vm_, &AudioViewModel::activeTimesChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::playbackTimeChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::playingChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::keyframeTimesChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::snapToKeyframesChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::renderOptionsChanged, this, [this] { update(); });
        connect(vm_, &AudioViewModel::videoTimeChanged, this, [this] { update(); });

        vm_->setViewportWidthPx(width());
    }

    invalidatePeaks();
    update();
    emit viewModelChanged();
}

void AudioWaveformItem::geometryChange(const QRectF &new_geometry,
                                       const QRectF &old_geometry) {
    QQuickPaintedItem::geometryChange(new_geometry, old_geometry);
    if (new_geometry.width() != old_geometry.width()) {
        if (vm_)
            vm_->setViewportWidthPx(new_geometry.width());
        force_full_refresh_ = true;
        polish();
    } else if (old_geometry.height() <= kRulerHeight && new_geometry.height() > kRulerHeight) {
        force_full_refresh_ = true;
        polish();
    }
}

double AudioWaveformItem::xToMs(double x) const {
    if (!vm_)
        return 0.0;
    const double zoom = std::max(1.0, vm_->zoomPxPerSec());
    return vm_->viewStartMsF() + x * 1000.0 / zoom;
}

double AudioWaveformItem::msToX(double ms) const {
    if (!vm_)
        return 0.0;
    const double zoom = std::max(1.0, vm_->zoomPxPerSec());
    return (ms - vm_->viewStartMsF()) * zoom / 1000.0;
}

int AudioWaveformItem::visibleMs() const {
    return vm_ ? vm_->visibleMs() : 1000;
}

int AudioWaveformItem::snappedMs(int ms, Qt::KeyboardModifiers modifiers) const {
    if (!vm_ || !vm_->snapToKeyframes())
        return ms;
    if (modifiers.testFlag(Qt::ShiftModifier))
        return ms;

    const double zoom = std::max(1.0, vm_->zoomPxPerSec());
    const int radius = vm_->snapDistancePx();
    if (radius == 0)
        return ms;
    const int tolerance_ms = int(std::floor(radius * 1000.0 / zoom));
    const int nearest = vm_->nearestKeyframeMs(ms, tolerance_ms);
    return nearest >= 0 ? nearest : ms;
}

int AudioWaveformItem::karaokeSyllableAtMs(int ms) const {
    if (!karaoke_ || !karaoke_->karaokeMode())
        return -1;
    const auto &syllables = karaoke_->syllableInfos();
    for (size_t i = 0; i < syllables.size(); ++i) {
        const auto &syllable = syllables[i];
        if (ms >= syllable.start_ms && ms < syllable.start_ms + syllable.duration_ms)
            return int(i);
    }
    // A zero-length syllable at the click position still counts as a hit.
    for (size_t i = 0; i < syllables.size(); ++i) {
        if (syllables[i].duration_ms == 0 && ms == syllables[i].start_ms)
            return int(i);
    }
    return -1;
}

int AudioWaveformItem::karaokeBoundaryAtX(double x) const {
    if (!karaoke_ || !karaoke_->karaokeMode())
        return -1;
    const auto &syllables = karaoke_->syllableInfos();
    int best = -1;
    double best_distance = kGrabRadiusPx + 1.0;
    // Boundary i separates syllable i and i+1, so the first syllable's start is
    // the immobile line start and is not an internal boundary.
    for (size_t i = 1; i < syllables.size(); ++i) {
        const double distance = std::abs(msToX(syllables[i].start_ms) - x);
        if (distance <= kGrabRadiusPx && distance < best_distance) {
            best = int(i) - 1;
            best_distance = distance;
        }
    }
    return best;
}

void AudioWaveformItem::updatePreviewFromMarkers() {
    preview_start_ms_ = std::min(anchor_ms_, dragged_ms_);
    preview_end_ms_ = std::max(anchor_ms_, dragged_ms_);
}

void AudioWaveformItem::updateHoverCursor(double x, double y, Qt::KeyboardModifiers modifiers) {
    if (!vm_ || !vm_->hasAudio()) {
        unsetCursor();
        return;
    }

    if (y < kRulerHeight) {
        setCursor(Qt::PointingHandCursor);
        return;
    }

    if (karaoke_ && karaoke_->karaokeMode()) {
        if (karaokeBoundaryAtX(x) >= 0)
            setCursor(Qt::SizeHorCursor);
        else
            unsetCursor();
        return;
    }

    if (modifiers.testFlag(Qt::AltModifier)) {
        setCursor(Qt::SizeHorCursor);
        return;
    }

    const int duration = std::max(1, vm_->durationMs());
    const int hover_ms = int(std::clamp(xToMs(x), 0.0, double(duration)));
    const double grab_ms =
        std::max(1, vm_->dragSensitivityPx()) * 1000.0 / std::max(1.0, vm_->zoomPxPerSec());
    const bool near_marker = std::abs(double(hover_ms) - double(vm_->activeStartMs())) <= grab_ms ||
                             std::abs(double(hover_ms) - double(vm_->activeEndMs())) <= grab_ms;
    if (near_marker)
        setCursor(Qt::SizeHorCursor);
    else
        unsetCursor();
}

void AudioWaveformItem::resetDrag() {
    if (drag_mode_ != DragMode::None)
        setKeepMouseGrab(false);
    drag_mode_ = DragMode::None;
    drag_button_ = Qt::NoButton;
    drag_boundary_ = -1;
    drag_deferred_ = false;
}

void AudioWaveformItem::setColors(const QVariantMap &colors) {
    if (colors_ == colors) return;
    colors_ = colors;
    recolorSpectrum();
    update();
    emit colorsChanged();
}

void AudioWaveformItem::recolorSpectrum() {
    if (spectrum_.isNull()) return;
    const auto low = colors_.value("background").value<QColor>();
    const auto mid = colors_.value("primary").value<QColor>();
    const auto high = colors_.value("foreground").value<QColor>();
    QList<QRgb> table;
    table.reserve(256);
    for (int i = 0; i < 256; ++i)
        table.append((i < 160 ? blend(low, mid, i / 160.f)
                              : blend(mid, high, (i - 160) / 95.f)).rgb());
    spectrum_.setColorTable(table);
}

void AudioWaveformItem::invalidatePeaks() {
    deferred_refresh_timer_.stop();
    force_full_refresh_ = true;
    peaks_valid_ = false;
    peaks_start_ms_ = 0.0;
    peaks_end_ms_ = 0.0;
    spectrum_ = {};
    spectrum_rows_.clear();
    spectrum_columns_ = 0;
    spectrum_start_ = -1;
    spectrum_end_ = -1;
    spectrum_decoded_ = -1;
    spectrum_start_ms_ = 0.0;
    spectrum_end_ms_ = 0.0;
    polish();
}

void AudioWaveformItem::updatePolish() {
    if (!vm_ || !vm_->hasAudio()) return;
    const bool show_spectrum = vm_->spectrumMode();
    const bool has_cache = show_spectrum ? (!spectrum_.isNull() && spectrum_end_ms_ > spectrum_start_ms_)
                                         : (peaks_valid_ && peaks_end_ms_ > peaks_start_ms_);
    if (!force_full_refresh_ && has_cache && zoom_anim_active_) {
        const double current_span_ms = width() * 1000.0 / std::max(1.0, vm_->zoomPxPerSec());
        const double cached_span_ms = show_spectrum ? (spectrum_end_ms_ - spectrum_start_ms_)
                                                    : (peaks_end_ms_ - peaks_start_ms_);
        const double scale_ratio = (cached_span_ms > 1.0 && current_span_ms > 1.0)
            ? std::max(current_span_ms / cached_span_ms, cached_span_ms / current_span_ms)
            : 1.0;
        if (scale_ratio < 2.2 || !last_heavy_refresh_.isValid() || last_heavy_refresh_.elapsed() < 120) {
            update();
            return;
        }
    }
    const qint64 throttle_ms = pinch_active_ ? 90 : 55;
    if (!force_full_refresh_ && has_cache && last_heavy_refresh_.isValid()
        && last_heavy_refresh_.elapsed() < throttle_ms) {
        deferred_refresh_timer_.start(int(throttle_ms));
        update();
        return;
    }
    deferred_refresh_timer_.stop();
    if (show_spectrum) refreshSpectrum();
    else refreshPeaks();
    ++full_refresh_count_;
    last_heavy_refresh_.restart();
    force_full_refresh_ = false;
    update();
}

void AudioWaveformItem::refreshSpectrum() {
    if (width() < 1 || height() <= kRulerHeight) return;
    constexpr int bins = aegisub_qt::AudioBridge::spectrumBins;
    const int columns = std::clamp(int(std::ceil(width())), 1, 2048);
    const double start_ms = vm_->viewStartMsF();
    const double span_ms = width() * 1000.0 / std::max(1.0, vm_->zoomPxPerSec());
    const int start = int(std::lround(start_ms));
    const auto end = vm_->msToSample(int(std::lround(start_ms + span_ms)));
    const auto first = vm_->msToSample(start);
    const auto needed = std::min<int64_t>(end + bins, vm_->msToSample(vm_->durationMs()));
    const auto decoded = std::min(vm_->decodedSamples(), needed);
    if (decoded < needed && !retry_pending_) {
        retry_pending_ = true;
        QTimer::singleShot(250, this, [this] { retry_pending_ = false; force_full_refresh_ = true; polish(); });
    }
    if (spectrum_.width() == columns && first == spectrum_start_ && end == spectrum_end_
        && decoded == spectrum_decoded_) {
        spectrum_start_ms_ = start_ms;
        spectrum_end_ms_ = start_ms + span_ms;
        return;
    }
    spectrum_start_ = first;
    spectrum_end_ = end;
    spectrum_decoded_ = decoded;
    spectrum_start_ms_ = start_ms;
    spectrum_end_ms_ = start_ms + span_ms;
    std::vector<float> levels;
    vm_->computeSpectrum(first, end, columns, levels);
    if (levels.size() != size_t(columns) * bins) {
        spectrum_ = {};
        spectrum_rows_.clear();
        spectrum_columns_ = 0;
        return;
    }
    spectrum_rows_.resize(size_t(bins) * size_t(columns));
    spectrum_columns_ = columns;
    // A logarithmic vertical scale gives speech and the 440 Hz test tone room.
    for (int y = 0; y < bins; ++y) {
        const auto binAt = [bins](double row) {
            return std::pow(double(bins), 1.0 - row / (bins - 1)) - 1.0;
        };
        const int low = std::clamp(int(std::lround(binAt(y + 0.5))), 0, bins - 1);
        const int high = std::clamp(int(std::lround(binAt(y - 0.5))), low, bins - 1);
        float *dest = spectrum_rows_.data() + size_t(y) * size_t(columns);
        for (int x = 0; x < columns; ++x) {
            const float *base = levels.data() + size_t(x) * bins;
            dest[x] = *std::max_element(base + low, base + high + 1);
        }
    }
    rebuildSpectrumImage();
}

void AudioWaveformItem::rebuildSpectrumImage() {
    constexpr int bins = aegisub_qt::AudioBridge::spectrumBins;
    if (spectrum_columns_ <= 0 ||
        spectrum_rows_.size() != size_t(bins) * size_t(spectrum_columns_)) {
        spectrum_ = {};
        return;
    }
    if (spectrum_.width() != spectrum_columns_ || spectrum_.height() != bins ||
        spectrum_.format() != QImage::Format_Indexed8) {
        spectrum_ = QImage(spectrum_columns_, bins, QImage::Format_Indexed8);
        if (spectrum_.isNull())
            return;
    }
    // Match src/audio_renderer_spectrum.cpp: vertical zoom scales normalized
    // log-spectrum intensity before clamping to [0, 1] and palette mapping.
    const float scale = float(vm_ ? vm_->amplitudeScale() : 1.0);
    for (int y = 0; y < bins; ++y) {
        const float *src = spectrum_rows_.data() + size_t(y) * size_t(spectrum_columns_);
        uchar *row = spectrum_.scanLine(y);
        for (int x = 0; x < spectrum_columns_; ++x) {
            const float scaled = std::clamp(src[x] * scale, 0.0f, 1.0f);
            row[x] = uchar(std::lround(scaled * 255.0f));
        }
    }
    recolorSpectrum();
}

void AudioWaveformItem::refreshPeaks() {
    if (!vm_ || !vm_->hasAudio()) {
        peaks_valid_ = false;
        return;
    }

    const int columns = int(width());
    if (columns <= 0)
        return;

    const double view_start_f = vm_->viewStartMsF();
    const int view_start = int(std::lround(view_start_f));
    const double zoom = vm_->zoomPxPerSec();
    const double span_ms = width() * 1000.0 / std::max(1.0, zoom);
    if (peaks_valid_ && peaks_width_ == columns && peaks_view_start_ == view_start
        && qFuzzyCompare(peaks_zoom_, zoom)) {
        peaks_start_ms_ = view_start_f;
        peaks_end_ms_ = view_start_f + span_ms;
        return;
    }

    const int end_ms = int(std::lround(view_start_f + span_ms));
    vm_->computePeaks(vm_->msToSample(view_start), vm_->msToSample(end_ms), columns,
                      peak_min_, peak_max_, &peak_rms_);
    peaks_valid_ = true;
    peaks_width_ = columns;
    peaks_view_start_ = view_start;
    peaks_zoom_ = zoom;
    peaks_start_ms_ = view_start_f;
    peaks_end_ms_ = view_start_f + span_ms;
}

void AudioWaveformItem::paint(QPainter *painter) {
    const double w = width();
    const double h = height();
    const auto color = [this](const char *key) { return colors_.value(QLatin1String(key)).value<QColor>(); };
    const auto kBackground = color("background"), kRulerBackground = color("surface");
    const auto kTickMajor = color("outline"), kTickText = color("muted");
    const auto kWaveOutside = color("secondary"), kWaveInside = color("primary");
    auto kSelection = kWaveInside;
    kSelection.setAlpha(40);
    const auto kStartLine = color("start"), kEndLine = color("end");
    const auto playhead = color("playhead");
    const auto kPlayhead = playhead.isValid() ? playhead : color("foreground");
    const auto kKeyframeLine = color("keyframe");
    const auto kSyllableLine = color("syllable").isValid() ? color("syllable") : kWaveInside;
    const auto kActiveSyllable = kWaveInside;
    painter->fillRect(QRectF(0, 0, w, h), kBackground);
    if (w <= 0 || h <= 0)
        return;

    if (!vm_ || !vm_->hasAudio()) {
        painter->setPen(kTickText);
        painter->drawText(QRectF(0, 0, w, h), Qt::AlignCenter, "No audio loaded");
        return;
    }

    int start_ms = vm_->activeStartMs();
    int end_ms = vm_->activeEndMs();
    if (drag_mode_ == DragMode::Marker || drag_mode_ == DragMode::ShiftLine) {
        start_ms = preview_start_ms_;
        end_ms = preview_end_ms_;
    }

    // ---- Time ruler ------------------------------------------------------
    painter->fillRect(QRectF(0, 0, w, kRulerHeight), kRulerBackground);

    const double zoom = std::max(1.0, vm_->zoomPxPerSec());
    const double view_start = vm_->viewStartMsF();
    const double seconds_visible = w * 1000.0 / zoom;
    const double line_width = std::max(1.0, double(vm_->lineThickness()));

    static const double candidates[] = {100, 200, 500, 1000, 2000, 5000, 10000,
                                        15000, 30000, 60000, 120000, 300000,
                                        600000, 1800000, 3600000};
    double step_ms = 3600000;
    for (double candidate : candidates) {
        if (candidate * zoom / 1000.0 >= 70.0) {
            step_ms = candidate;
            break;
        }
    }

    QFont ruler_font = painter->font();
    ruler_font.setPixelSize(9);
    painter->setFont(ruler_font);

    const double first_tick = std::floor(view_start / step_ms) * step_ms;
    for (double tick = first_tick; tick <= view_start + seconds_visible; tick += step_ms) {
        if (tick < 0)
            continue;
        const double x = (tick - view_start) * zoom / 1000.0;
        if (x < 0 || x > w)
            continue;
        painter->setPen(kTickMajor);
        painter->drawLine(QPointF(x, 0), QPointF(x, kRulerHeight));
        painter->setPen(kTickText);
        painter->drawText(QRectF(x + 3, 2, 110, kRulerHeight - 2),
                          Qt::AlignLeft | Qt::AlignVCenter, formatTick(tick, step_ms));
    }
    painter->setPen(kTickMajor);
    painter->drawLine(QPointF(0, kRulerHeight - 0.5), QPointF(w, kRulerHeight - 0.5));

    // Waveform and spectrogram share the same time coordinates and overlays.
    const bool show_spectrum = vm_->spectrumMode();

    const double wave_top = kRulerHeight;
    const double wave_height = h - kRulerHeight;
    const double center_y = wave_top + wave_height / 2.0;
    const double amplitude = std::max(1.0, wave_height / 2.0 - 2.0);

    const double start_x = msToX(start_ms);
    const double end_x = msToX(end_ms);

    if (show_spectrum && !spectrum_.isNull() && spectrum_end_ms_ > spectrum_start_ms_) {
        const double left_x = msToX(spectrum_start_ms_);
        const double right_x = msToX(spectrum_end_ms_);
        if (right_x > left_x)
            painter->drawImage(QRectF(left_x, wave_top, right_x - left_x, wave_height), spectrum_);
    }
    const double sel_left = std::clamp(start_x, 0.0, w);
    const double sel_right = std::clamp(end_x, 0.0, w);
    if (sel_right > sel_left)
        painter->fillRect(QRectF(sel_left, wave_top, sel_right - sel_left, wave_height), kSelection);

    if (!show_spectrum) {
        painter->setPen(kTickMajor);
        painter->drawLine(QPointF(0, center_y), QPointF(w, center_y));
    }

    if (!show_spectrum && peaks_valid_) {
        const int columns = std::min<int>(peaks_width_, int(peak_min_.size()));
        const int screen_columns = int(std::ceil(w));
        const double view_end = view_start + seconds_visible;
        const bool exact_peaks = peaks_end_ms_ > peaks_start_ms_
            && columns == int(w)
            && std::abs(peaks_start_ms_ - view_start) < 0.5
            && std::abs(peaks_end_ms_ - view_end) < 0.5;
        const bool show_average = vm_->waveformStyle() == 1;
        const double amp_scale = vm_->amplitudeScale();
        QPen outside_pen(kWaveOutside);
        outside_pen.setWidthF(1.0);
        QPen inside_pen(kWaveInside);
        inside_pen.setWidthF(1.0);
        QPen rms_outside_pen(kWaveOutside.lighter(135));
        rms_outside_pen.setWidthF(1.0);
        QPen rms_inside_pen(kWaveInside.lighter(135));
        rms_inside_pen.setWidthF(1.0);
        bool inside = false;
        painter->setPen(outside_pen);
        const int loop_count = exact_peaks ? columns : screen_columns;
        const double cached_span = std::max(1e-6, peaks_end_ms_ - peaks_start_ms_);
        for (int x = 0; x < loop_count; ++x) {
            int src = x;
            if (!exact_peaks) {
                const double t = view_start + (x + 0.5) * 1000.0 / zoom;
                src = int(std::floor((t - peaks_start_ms_) * columns / cached_span));
                if (src < 0 || src >= columns)
                    continue;
            }
            const double column_x = x + 0.5;
            const bool selected = column_x >= sel_left && column_x < sel_right;
            if (selected != inside) {
                painter->setPen(selected ? inside_pen : outside_pen);
                inside = selected;
            }
            const double low = std::clamp(double(peak_min_[size_t(src)]) * amp_scale, -1.0, 1.0);
            const double high = std::clamp(double(peak_max_[size_t(src)]) * amp_scale, -1.0, 1.0);
            double y_top = center_y - high * amplitude;
            double y_bottom = center_y - low * amplitude;
            if (y_bottom - y_top < 1.0)
                y_bottom = y_top + 1.0;
            painter->drawLine(QPointF(column_x, y_top), QPointF(column_x, y_bottom));
            if (show_average && size_t(src) < peak_rms_.size()) {
                const double rms = std::clamp(double(peak_rms_[size_t(src)]) * amp_scale, 0.0, 1.0);
                if (rms > 0.0) {
                    const double rms_top = center_y - rms * amplitude;
                    const double rms_bottom = std::max(rms_top + 1.0, center_y + rms * amplitude);
                    painter->setPen(selected ? rms_inside_pen : rms_outside_pen);
                    painter->drawLine(QPointF(column_x, rms_top), QPointF(column_x, rms_bottom));
                    painter->setPen(selected ? inside_pen : outside_pen);
                }
            }
        }
    }

    const bool dark_bg = kBackground.lightnessF() < 0.5;
    const QColor marker_backdrop = dark_bg ? QColor(0, 0, 0, 190) : QColor(255, 255, 255, 200);
    constexpr double kFootSize = 7.0;
    const auto drawBoundary = [&](double x, const QColor &line_color, int foot_dir, bool with_backdrop) {
        if (x < 0.0 || x > w)
            return;
        if (with_backdrop) {
            QPen back_pen(marker_backdrop);
            back_pen.setWidthF(line_width + 2.0);
            back_pen.setCapStyle(Qt::FlatCap);
            painter->setPen(back_pen);
            painter->drawLine(QPointF(x, wave_top), QPointF(x, h));
        }
        QPen pen(line_color);
        pen.setWidthF(line_width);
        pen.setCapStyle(Qt::FlatCap);
        painter->setPen(pen);
        painter->drawLine(QPointF(x, wave_top), QPointF(x, h));

        // Top and bottom directional corner feet matching AudioDisplay::PaintFoot
        // (foot_dir = +1 points right for Start; -1 points left for End).
        if (foot_dir != 0 && wave_height >= kFootSize * 2.0) {
            const double base_x = x + foot_dir * (line_width * 0.5);
            const QPolygonF top_foot({
                QPointF(base_x, wave_top),
                QPointF(base_x + foot_dir * kFootSize, wave_top),
                QPointF(base_x, wave_top + kFootSize),
            });
            const QPolygonF bot_foot({
                QPointF(base_x, h),
                QPointF(base_x + foot_dir * kFootSize, h),
                QPointF(base_x, h - kFootSize),
            });
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            painter->setBrush(line_color);
            painter->setPen(with_backdrop ? QPen(marker_backdrop, 1.0) : QPen(Qt::NoPen));
            painter->drawPolygon(top_foot);
            painter->drawPolygon(bot_foot);
            painter->restore();
        }
    };

    // ---- Inactive lines --------------------------------------------------
    const auto inactive_ranges = vm_->inactiveLineRanges(int(view_start),
                                                         int(view_start + seconds_visible));
    if (!inactive_ranges.empty()) {
        const QColor default_inactive = dark_bg ? QColor(0xD0, 0xD7, 0xDE) : QColor(0x47, 0x55, 0x69);
        const auto kInactiveLine = color("inactive").isValid() ? color("inactive") : default_inactive;
        QColor inactive_fill = kInactiveLine;
        inactive_fill.setAlpha(show_spectrum ? 48 : 38);
        for (const auto &range : inactive_ranges) {
            const double rx1 = msToX(range.start_ms);
            const double rx2 = msToX(range.end_ms);
            const double fill_left = std::clamp(rx1, 0.0, w);
            const double fill_right = std::clamp(rx2, 0.0, w);
            if (fill_right > fill_left)
                painter->fillRect(QRectF(fill_left, wave_top, fill_right - fill_left, wave_height),
                                  inactive_fill);
            drawBoundary(rx1, kInactiveLine, +1, show_spectrum);
            drawBoundary(rx2, kInactiveLine, -1, show_spectrum);
        }
    }

    // ---- Karaoke syllables ----------------------------------------------
    // The ordinary start/end lines stay visible, but in karaoke mode the
    // internal boundaries are the draggable parts and the active syllable gets
    // a soft selection tint. Keyframes are still painted below, yet they are
    // never used for snapping while editing a syllable boundary.
    const bool karaoke_mode = karaoke_ && karaoke_->karaokeMode();
    if (karaoke_mode) {
        const auto &syllables = karaoke_->syllableInfos();
        const int active = karaoke_->activeSyllableIndex();
        if (active >= 0 && active < int(syllables.size())) {
            const auto &syllable = syllables[size_t(active)];
            const double left = std::clamp(msToX(syllable.start_ms), 0.0, w);
            const double right = std::clamp(
                msToX(syllable.start_ms + syllable.duration_ms), 0.0, w);
            QColor tint = kActiveSyllable;
            tint.setAlpha(96);
            if (right > left) {
                painter->fillRect(QRectF(left, wave_top, right - left, wave_height), tint);
            } else {
                QPen marker(kActiveSyllable);
                marker.setWidthF(2.0);
                painter->setPen(marker);
                painter->drawLine(QPointF(left, wave_top), QPointF(left, h));
            }
        }

        QPen separator_pen(kSyllableLine);
        separator_pen.setStyle(Qt::DotLine);
        separator_pen.setWidthF(line_width);
        separator_pen.setCosmetic(true);
        painter->setPen(separator_pen);
        for (size_t i = 1; i < syllables.size(); ++i) {
            const double x = msToX(syllables[i].start_ms);
            if (x < 0 || x > w)
                continue;
            painter->drawLine(QPointF(x, kRulerHeight), QPointF(x, h));
        }
    }

    // ---- Seconds boundaries ---------------------------------------------
    if (vm_->drawSeconds()) {
        const auto custom_seconds = color("seconds");
        QColor tick = custom_seconds.isValid() ? custom_seconds : kTickMajor;
        if (!custom_seconds.isValid())
            tick.setAlpha(110);
        QPen seconds_pen(tick, 1.0, Qt::DotLine);
        painter->setPen(seconds_pen);
        const double view_end = view_start + seconds_visible;
        for (double tick_ms = (std::floor(view_start / 1000.0) + 1.0) * 1000.0;
             tick_ms <= view_end; tick_ms += 1000.0) {
            if (tick_ms < 0) continue;
            const double x = (tick_ms - view_start) * zoom / 1000.0;
            painter->drawLine(QPointF(x, kRulerHeight), QPointF(x, h));
        }
    }

    // ---- Keyframes -------------------------------------------------------
    // Only the keyframes inside the visible range are drawn; the list is sorted
    // so a binary search finds the first visible one in O(log N).
    const bool show_keyframes = karaoke_mode ? vm_->showKaraokeKeyframes() : vm_->showDialogueKeyframes();
    if (show_keyframes && vm_->keyframeCount() > 0) {
        const auto &keyframes = vm_->keyframeTimesMs();
        const int view_begin = vm_->viewStartMs();
        const int view_end = view_begin + visibleMs();
        auto it = std::lower_bound(keyframes.begin(), keyframes.end(), view_begin);
        QPen keyframe_pen(kKeyframeLine);
        keyframe_pen.setWidthF(1.0);
        keyframe_pen.setCosmetic(true);
        painter->setPen(keyframe_pen);
        for (; it != keyframes.end() && *it <= view_end; ++it) {
            const double x = msToX(*it);
            if (x < 0 || x > w)
                continue;
            painter->drawLine(QPointF(x, kRulerHeight), QPointF(x, h));
        }
    }

    // ---- Start / End lines ----------------------------------------------
    drawBoundary(start_x, kStartLine, +1, show_spectrum);
    drawBoundary(end_x, kEndLine, -1, show_spectrum);

    // ---- Video position --------------------------------------------------
    const int playhead_ms = std::clamp(vm_->playbackTimeMs(), 0, std::max(0, vm_->durationMs()));
    const double playhead_x = msToX(playhead_ms);
    if (vm_->drawVideoPosition()) {
        const int video_ms = vm_->videoTimeMs();
        const double x = msToX(video_ms);
        if (video_ms >= 0 && x >= 0 && x <= w
            && std::abs(video_ms - playhead_ms) >= 50
            && std::abs(x - playhead_x) >= 4.0) {
            QPen video_pen(kPlayhead);
            video_pen.setStyle(Qt::DashLine);
            video_pen.setWidthF(1.0);
            painter->setPen(video_pen);
            painter->drawLine(QPointF(x, kRulerHeight), QPointF(x, h));
        }
    }

    // ---- Persistent playhead (ruler cap + vertical line) -----------------
    if (playhead_x >= -8.0 && playhead_x <= w + 8.0) {
        const bool light_playhead = kPlayhead.lightnessF() >= 0.5;
        const QColor playhead_backdrop = light_playhead
            ? QColor(0, 0, 0, show_spectrum ? 225 : 175)
            : QColor(255, 255, 255, show_spectrum ? 235 : 190);

        painter->save();
        painter->setClipRect(QRectF(0.0, 0.0, w, h));

        if (playhead_x >= 0.0 && playhead_x <= w) {
            QPen back_pen(playhead_backdrop);
            back_pen.setWidthF(show_spectrum ? 3.5 : 3.0);
            back_pen.setCapStyle(Qt::FlatCap);
            painter->setPen(back_pen);
            painter->drawLine(QPointF(playhead_x, wave_top), QPointF(playhead_x, h));

            QPen core_pen(kPlayhead);
            core_pen.setWidthF(1.5);
            core_pen.setCapStyle(Qt::FlatCap);
            painter->setPen(core_pen);
            painter->drawLine(QPointF(playhead_x, wave_top), QPointF(playhead_x, h));
        }

        // Downward-pointing indicator cap seated inside the top time ruler.
        constexpr double kCapHalfW = 5.5;
        constexpr double kCapTopY = 2.0;
        constexpr double kCapShoulderY = 11.0;
        const QPolygonF cap({
            QPointF(playhead_x - kCapHalfW, kCapTopY),
            QPointF(playhead_x + kCapHalfW, kCapTopY),
            QPointF(playhead_x + kCapHalfW, kCapShoulderY),
            QPointF(playhead_x, double(kRulerHeight)),
            QPointF(playhead_x - kCapHalfW, kCapShoulderY),
        });
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setBrush(kPlayhead);
        QPen cap_pen(playhead_backdrop, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter->setPen(cap_pen);
        painter->drawPolygon(cap);
        painter->restore();
    }

    // ---- Cursor time -----------------------------------------------------
    if (vm_->drawCursorTime()) {
        const double x = playhead_x;
        if (x >= -20 && x <= w + 20) {
            QFont cursor_font = painter->font();
            cursor_font.setPixelSize(9);
            painter->setFont(cursor_font);
            painter->setPen(kTickText);
            const double label_x = std::clamp(x + 6.0, 0.0, std::max(0.0, w - 110.0));
            painter->drawText(QRectF(label_x, kRulerHeight + 2, 110, 14),
                              Qt::AlignLeft | Qt::AlignVCenter, vm_->formatTime(playhead_ms));
        }
    }
}

void AudioWaveformItem::hoverEnterEvent(QHoverEvent *event) {
    if (vm_ && vm_->autoFocus())
        forceActiveFocus(Qt::MouseFocusReason);
    updateHoverCursor(event->position().x(), event->position().y(), event->modifiers());
    QQuickPaintedItem::hoverEnterEvent(event);
}

void AudioWaveformItem::hoverMoveEvent(QHoverEvent *event) {
    if (drag_mode_ == DragMode::None)
        updateHoverCursor(event->position().x(), event->position().y(), event->modifiers());
    QQuickPaintedItem::hoverMoveEvent(event);
}

void AudioWaveformItem::hoverLeaveEvent(QHoverEvent *event) {
    if (drag_mode_ == DragMode::None)
        unsetCursor();
    QQuickPaintedItem::hoverLeaveEvent(event);
}

void AudioWaveformItem::mousePressEvent(QMouseEvent *event) {
    if (!vm_ || !vm_->hasAudio()) {
        QQuickPaintedItem::mousePressEvent(event);
        return;
    }
    stopZoomAnimation(false);

    if (drag_mode_ != DragMode::None) {
        event->accept();
        return;
    }

    forceActiveFocus(Qt::MouseFocusReason);
    const double x = event->position().x();
    const double y = event->position().y();
    const int duration = std::max(1, vm_->durationMs());
    const int clicked_ms = int(std::clamp(xToMs(x), 0.0, double(duration)));

    // Top time ruler zone (y < kRulerHeight): click/drag scrubs the playhead
    // (and syncs video frame) without ever touching active line Start/End or
    // karaoke boundaries.
    if (y < kRulerHeight) {
        if (event->button() == Qt::LeftButton) {
            const int scrub_ms = int(std::lround(std::clamp(xToMs(x), 0.0, double(vm_->durationMs()))));
            drag_mode_ = DragMode::PlayheadScrub;
            drag_button_ = Qt::LeftButton;
            setKeepMouseGrab(true);
            setCursor(Qt::ClosedHandCursor);
            vm_->seekPlayhead(scrub_ms);
            event->accept();
            update();
            return;
        }
        event->accept();
        return;
    }

    // Karaoke mode completely replaces the dialogue Start/End gesture: left
    // click selects a syllable or grabs an internal boundary, right click
    // auditions the syllable under the cursor. Boundary dragging never snaps to
    // video keyframes (AudioTimingControllerKaraoke does not either).
    const bool karaoke_mode = karaoke_ && karaoke_->karaokeMode();
    if (karaoke_mode) {
        if (event->button() == Qt::RightButton) {
            const int syllable = karaokeSyllableAtMs(clicked_ms);
            if (syllable >= 0)
                karaoke_->selectAndPlaySyllable(syllable);
            event->accept();
            update();
            return;
        }
        if (event->button() == Qt::LeftButton) {
            const int boundary = karaokeBoundaryAtX(x);
            if (boundary >= 0) {
                drag_mode_ = DragMode::SyllableBoundary;
                drag_button_ = Qt::LeftButton;
                drag_boundary_ = boundary;
                setKeepMouseGrab(true);
                event->accept();
                update();
                return;
            }
            const int syllable = karaokeSyllableAtMs(clicked_ms);
            if (syllable >= 0)
                karaoke_->selectSyllable(syllable);
            event->accept();
            update();
            return;
        }
        QQuickPaintedItem::mousePressEvent(event);
        return;
    }

    // Snapping only affects the value that will be written, not the hit test
    // against the existing red/blue lines.
    const int snapped_clicked_ms = std::clamp(snappedMs(clicked_ms, event->modifiers()), 0, duration);
    const int active_start = vm_->activeStartMs();
    const int active_end = vm_->activeEndMs();

    if (event->button() == Qt::RightButton) {
        drag_mode_ = DragMode::Marker;
        drag_button_ = Qt::RightButton;
        anchor_ms_ = active_start;
        dragged_ms_ = snapped_clicked_ms;
        drag_deferred_ = false;
        updatePreviewFromMarkers();
    } else if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::AltModifier)) {
        drag_mode_ = DragMode::ShiftLine;
        drag_button_ = Qt::LeftButton;
        shift_press_ms_ = clicked_ms;
        shift_orig_start_ms_ = active_start;
        shift_orig_end_ms_ = active_end;
        preview_start_ms_ = active_start;
        preview_end_ms_ = active_end;
    } else if (event->button() == Qt::LeftButton) {
        const double grab_ms =
            std::max(1, vm_->dragSensitivityPx()) * 1000.0 / std::max(1.0, vm_->zoomPxPerSec());
        const double dist_l = std::abs(double(clicked_ms) - double(active_start));
        const double dist_r = std::abs(double(clicked_ms) - double(active_end));

        drag_mode_ = DragMode::Marker;
        drag_button_ = Qt::LeftButton;
        drag_press_x_ = x;
        drag_deferred_ = false;

        if (dist_l <= grab_ms || dist_r <= grab_ms) {
            if (dist_l <= dist_r) {
                anchor_ms_ = active_end;
                dragged_ms_ = snapped_clicked_ms;
            } else {
                anchor_ms_ = active_start;
                dragged_ms_ = active_end;
            }
        } else if (vm_->dragMovesEnd()) {
            // Original AudioTimingControllerDialogue::OnLeftClick:
            // clicking empty space immediately sets Start to the clicked position
            // and drags End once the pointer moves past the jitter threshold.
            anchor_ms_ = snapped_clicked_ms;
            dragged_ms_ = active_end;
            drag_deferred_ = true;
        } else {
            anchor_ms_ = active_end;
            dragged_ms_ = snapped_clicked_ms;
        }
        updatePreviewFromMarkers();
    } else {
        QQuickPaintedItem::mousePressEvent(event);
        return;
    }

    event->accept();
    setKeepMouseGrab(true);
    if (vm_->autoCommit())
        vm_->autoCommitLineTiming(preview_start_ms_, preview_end_ms_, false);
    update();
}

void AudioWaveformItem::mouseMoveEvent(QMouseEvent *event) {
    if (drag_mode_ == DragMode::PlayheadScrub && vm_) {
        const int scrub_ms = int(std::lround(std::clamp(xToMs(event->position().x()), 0.0, double(vm_->durationMs()))));
        vm_->seekPlayhead(scrub_ms);
        event->accept();
        update();
        return;
    }

    if (drag_mode_ == DragMode::SyllableBoundary && vm_ && karaoke_ &&
        karaoke_->karaokeMode()) {
        const int duration = std::max(1, vm_->durationMs());
        const int ms = int(std::clamp(xToMs(event->position().x()), 0.0, double(duration)));
        // `shiftFollowing` is evaluated on every move so the user can press or
        // release Ctrl mid-drag; no keyframe snapping takes place here.
        karaoke_->moveBoundary(drag_boundary_, ms,
                               event->modifiers().testFlag(Qt::ControlModifier));
        event->accept();
        update();
        return;
    }

    if (drag_mode_ == DragMode::None || !vm_) {
        QQuickPaintedItem::mouseMoveEvent(event);
        return;
    }

    const double x = event->position().x();
    const int duration = std::max(1, vm_->durationMs());

    if (drag_mode_ == DragMode::ShiftLine) {
        const int length = std::max(0, shift_orig_end_ms_ - shift_orig_start_ms_);
        const int max_end = std::max(duration, shift_orig_end_ms_);
        const int raw_ms = int(std::clamp(xToMs(x), 0.0, double(duration)));
        const int delta = std::clamp(raw_ms - shift_press_ms_,
                                     -shift_orig_start_ms_,
                                     max_end - shift_orig_end_ms_);
        int shifted_start = shift_orig_start_ms_ + delta;
        const int shifted_end = shifted_start + length;

        const int snapped_start = snappedMs(shifted_start, event->modifiers());
        const int snapped_end = snappedMs(shifted_end, event->modifiers());
        const int start_diff = std::abs(snapped_start - shifted_start);
        const int end_diff = std::abs(snapped_end - shifted_end);
        int snap_shift = 0;
        if (snapped_start != shifted_start &&
            (snapped_end == shifted_end || start_diff <= end_diff)) {
            snap_shift = snapped_start - shifted_start;
        } else if (snapped_end != shifted_end) {
            snap_shift = snapped_end - shifted_end;
        }
        shifted_start = std::clamp(shifted_start + snap_shift, 0, std::max(0, max_end - length));
        preview_start_ms_ = shifted_start;
        preview_end_ms_ = shifted_start + length;

        if (vm_->autoCommit())
            vm_->autoCommitLineTiming(preview_start_ms_, preview_end_ms_, false);
        event->accept();
        update();
        return;
    }

    if (drag_deferred_) {
        if (std::abs(x - drag_press_x_) < kDragTimingThresholdPx) {
            event->accept();
            return;
        }
        drag_deferred_ = false;
    }

    int ms = int(std::clamp(xToMs(x), 0.0, double(duration)));
    ms = std::clamp(snappedMs(ms, event->modifiers()), 0, duration);
    dragged_ms_ = ms;
    updatePreviewFromMarkers();

    if (vm_->autoCommit())
        vm_->autoCommitLineTiming(preview_start_ms_, preview_end_ms_, false);
    event->accept();
    update();
}

void AudioWaveformItem::mouseReleaseEvent(QMouseEvent *event) {
    if (drag_mode_ == DragMode::None || !vm_) {
        QQuickPaintedItem::mouseReleaseEvent(event);
        return;
    }

    if (drag_button_ != Qt::NoButton && event->button() != drag_button_) {
        event->accept();
        return;
    }

    if (drag_mode_ == DragMode::PlayheadScrub) {
        const int scrub_ms = int(std::lround(std::clamp(xToMs(event->position().x()), 0.0, double(vm_->durationMs()))));
        resetDrag();
        vm_->seekPlayhead(scrub_ms);
        event->accept();
        update();
        updateHoverCursor(event->position().x(), event->position().y(), event->modifiers());
        return;
    }

    if (drag_mode_ == DragMode::SyllableBoundary) {
        KaraokeViewModel *karaoke = karaoke_;
        resetDrag();
        event->accept();
        update();
        // The drag only previewed the draft unless auto-commit is active;
        // commitTiming() flushes manual drafts and finishAutoCommitGesture()
        // closes the coalescing window.
        if (karaoke) {
            karaoke->commitTiming();
            karaoke->finishAutoCommitGesture();
        }
        updateHoverCursor(event->position().x(), event->position().y(), event->modifiers());
        return;
    }

    const int start = preview_start_ms_;
    const int end = preview_end_ms_;
    resetDrag();
    event->accept();
    update();

    // One gesture = one commit = one undo step.
    if (vm_->autoCommit())
        vm_->autoCommitLineTiming(start, end, true);
    else
        vm_->commitLineTiming(start, end);
    updateHoverCursor(event->position().x(), event->position().y(), event->modifiers());
}

void AudioWaveformItem::mouseUngrabEvent() {
    if (drag_mode_ != DragMode::None) {
        resetDrag();
        unsetCursor();
        update();
    }
    if (vm_)
        vm_->resetAutoCommit();
    if (karaoke_)
        karaoke_->finishAutoCommitGesture();
    QQuickPaintedItem::mouseUngrabEvent();
}

void AudioWaveformItem::wheelEvent(QWheelEvent *event) {
    if (!vm_ || !vm_->hasAudio()) {
        QQuickPaintedItem::wheelEvent(event);
        return;
    }

    const QPoint pixelDelta = event->pixelDelta();
    const QPoint angleDelta = event->angleDelta();
    if (pixelDelta.isNull() && angleDelta.isNull())
        return;

    const auto zoomSteps = [&](double pxDivisor) -> double {
        if (!pixelDelta.isNull())
            return double(pixelDelta.y() != 0 ? pixelDelta.y() : pixelDelta.x()) / pxDivisor;
        return double(angleDelta.y() != 0 ? angleDelta.y() : angleDelta.x()) / 120.0;
    };

    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        stopZoomAnimation(false);
        wheel_scroll_accum_ms_ = 0.0;
        const double steps = zoomSteps(40.0);
        if ((wheel_vzoom_accum_ > 0.0 && steps < 0.0) || (wheel_vzoom_accum_ < 0.0 && steps > 0.0))
            wheel_vzoom_accum_ = 0.0;
        wheel_vzoom_accum_ += steps * 3.0;
        const int whole = int(std::trunc(wheel_vzoom_accum_));
        if (whole != 0) {
            wheel_vzoom_accum_ -= whole;
            vm_->setVerticalZoom(vm_->verticalZoom() + whole);
        }
    } else if (event->modifiers().testFlag(Qt::ControlModifier) != vm_->wheelDefaultsToZoom()) {
        wheel_scroll_accum_ms_ = 0.0;
        wheel_vzoom_accum_ = 0.0;
        if (!pixelDelta.isNull()) {
            stopZoomAnimation(false);
            const double steps = double(pixelDelta.y() != 0 ? pixelDelta.y() : pixelDelta.x()) / 80.0;
            if (steps != 0.0)
                vm_->zoomByAt(std::pow(1.25, steps), event->position().x());
        } else {
            const double steps = double(angleDelta.y() != 0 ? angleDelta.y() : angleDelta.x()) / 120.0;
            if (steps != 0.0)
                startOrExtendSmoothZoom(std::pow(1.16, steps), event->position().x());
        }
    } else {
        stopZoomAnimation(false);
        wheel_vzoom_accum_ = 0.0;
        double deltaMs = 0.0;
        if (!pixelDelta.isNull()) {
            const int px = std::abs(pixelDelta.x()) >= std::abs(pixelDelta.y())
                ? pixelDelta.x() : pixelDelta.y();
            const double msPerPx = width() > 1.0 ? (double(visibleMs()) / width()) : 1.0;
            deltaMs = -double(px) * msPerPx;
        } else {
            const int raw = std::abs(angleDelta.x()) >= std::abs(angleDelta.y())
                ? angleDelta.x() : angleDelta.y();
            const double stepMs = std::max(100.0, double(visibleMs()) / 8.0);
            deltaMs = -(double(raw) / 120.0) * stepMs;
        }
        if ((wheel_scroll_accum_ms_ > 0.0 && deltaMs < 0.0) ||
            (wheel_scroll_accum_ms_ < 0.0 && deltaMs > 0.0)) {
            wheel_scroll_accum_ms_ = 0.0;
        }
        wheel_scroll_accum_ms_ += deltaMs;
        const int wholeMs = int(std::trunc(wheel_scroll_accum_ms_));
        if (wholeMs != 0) {
            wheel_scroll_accum_ms_ -= wholeMs;
            vm_->scrollByMs(wholeMs);
        }
    }

    event->accept();
}

bool AudioWaveformItem::event(QEvent *event) {
    if (event->type() == QEvent::NativeGesture && vm_ && vm_->hasAudio()) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        switch (gesture->gestureType()) {
        case Qt::BeginNativeGesture:
            stopZoomAnimation(false);
            pinch_active_ = true;
            event->accept();
            return true;
        case Qt::ZoomNativeGesture: {
            stopZoomAnimation(false);
            const double v = gesture->value();
            if (std::isfinite(v) && std::abs(v) > 1e-9) {
                const double factor = std::exp(std::clamp(v, -1.0, 1.0));
                vm_->zoomByAt(factor, gesture->position().x());
            }
            event->accept();
            return true;
        }
        case Qt::EndNativeGesture:
            pinch_active_ = false;
            force_full_refresh_ = true;
            polish();
            event->accept();
            return true;
        default:
            break;
        }
    }
    return QQuickPaintedItem::event(event);
}
