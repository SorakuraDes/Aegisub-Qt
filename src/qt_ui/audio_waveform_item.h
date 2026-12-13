#pragma once

// libaegisub first: agi::signal has a `slots` member, which Qt's macros would
// mangle if a Qt header were parsed first (same rule as undo_manager.h).
#include <libaegisub/signal.h>

#include <QElapsedTimer>
#include <QImage>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QVariantMap>

#include <vector>

class AudioViewModel;
class KaraokeViewModel;

/// Interactive waveform widget for the audio panel.
///
/// Paints the time ruler, the waveform peaks, the active line's selection and
/// its red/blue boundary lines, plus the playback head. Left/right click and
/// drag edit the active line timing: dragging only previews the lines and the
/// single commit is made on mouse release, so one gesture = one undo step.
class AudioWaveformItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *viewModel READ viewModel WRITE setViewModel NOTIFY viewModelChanged)
    Q_PROPERTY(QObject *karaokeViewModel READ karaokeViewModel WRITE setKaraokeViewModel
                   NOTIFY karaokeViewModelChanged)

    Q_PROPERTY(QVariantMap colors READ colors WRITE setColors NOTIFY colorsChanged)
    Q_PROPERTY(int rulerHeight READ rulerHeight CONSTANT)

public:
    static constexpr int kRulerHeight = 20;
    int rulerHeight() const { return kRulerHeight; }
    QVariantMap colors() const { return colors_; }
    void setColors(const QVariantMap &colors);
    explicit AudioWaveformItem(QQuickItem *parent = nullptr);

    QObject *viewModel() const;
    void setViewModel(QObject *view_model);
    QObject *karaokeViewModel() const;
    void setKaraokeViewModel(QObject *view_model);

    bool isZoomAnimating() const { return zoom_anim_active_; }
    double targetZoomPxPerSec() const;
    int fullRefreshCount() const { return full_refresh_count_; }

    void paint(QPainter *painter) override;
    void geometryChange(const QRectF &new_geometry, const QRectF &old_geometry) override;

signals:
    void viewModelChanged();
    void karaokeViewModelChanged();
    void colorsChanged();

protected:
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;

private:
    enum class DragMode { None, PlayheadScrub, Marker, ShiftLine, SyllableBoundary };

    /// Internal karaoke boundary whose separator line is within the grab
    /// radius of `x`, or -1. Boundary i sits between syllables i and i+1.
    int karaokeBoundaryAtX(double x) const;
    /// Index of the syllable containing `ms`, or -1 outside the active line.
    int karaokeSyllableAtMs(int ms) const;
    void updatePreviewFromMarkers();
    void updateHoverCursor(double x, double y, Qt::KeyboardModifiers modifiers);
    void resetDrag();
    void startOrExtendSmoothZoom(double factor, double anchorX);
    void stepZoomAnimation(double overrideDtMs = -1.0);
    void stopZoomAnimation(bool refreshNow);

    double xToMs(double x) const;
    double msToX(double ms) const;
    int visibleMs() const;
    /// Snap `ms` to the nearest video keyframe when snapping is enabled and
    /// Shift is not held (tolerance: 6 px converted to ms at the current zoom).
    int snappedMs(int ms, Qt::KeyboardModifiers modifiers) const;
    void updatePolish() override;
    void refreshPeaks();
    void refreshSpectrum();
    void rebuildSpectrumImage();
    void recolorSpectrum();
    QVariantMap colors_;
    QImage spectrum_;
    std::vector<float> spectrum_rows_;
    int spectrum_columns_ = 0;
    qint64 spectrum_start_ = -1;
    qint64 spectrum_end_ = -1;
    qint64 spectrum_decoded_ = -1;
    double spectrum_start_ms_ = 0.0;
    double spectrum_end_ms_ = 0.0;
    bool retry_pending_ = false;
    void invalidatePeaks();

    AudioViewModel *vm_ = nullptr;
    KaraokeViewModel *karaoke_ = nullptr;
    DragMode drag_mode_ = DragMode::None;
    Qt::MouseButton drag_button_ = Qt::NoButton;
    int drag_boundary_ = -1;
    int anchor_ms_ = 0;
    int dragged_ms_ = 0;
    int shift_press_ms_ = 0;
    int shift_orig_start_ms_ = 0;
    int shift_orig_end_ms_ = 0;
    double drag_press_x_ = 0.0;
    bool drag_deferred_ = false;
    double wheel_scroll_accum_ms_ = 0.0;
    double wheel_vzoom_accum_ = 0.0;
    bool pinch_active_ = false;
    bool zoom_anim_active_ = false;
    bool applying_zoom_anim_ = false;
    double zoom_anim_target_px_per_sec_ = 100.0;
    double zoom_anim_anchor_x_ = 0.0;
    double zoom_anim_anchor_ms_ = 0.0;
    QTimer zoom_anim_timer_;
    QElapsedTimer zoom_anim_clock_;
    bool force_full_refresh_ = true;
    int full_refresh_count_ = 0;
    QElapsedTimer last_heavy_refresh_;
    QTimer deferred_refresh_timer_;
    int preview_start_ms_ = 0;
    int preview_end_ms_ = 0;

    bool peaks_valid_ = false;
    int peaks_width_ = 0;
    int peaks_view_start_ = -1;
    double peaks_zoom_ = 0.0;
    double peaks_start_ms_ = 0.0;
    double peaks_end_ms_ = 0.0;
    std::vector<float> peak_min_;
    std::vector<float> peak_max_;
    std::vector<float> peak_rms_;
};
