#pragma once

#include <QString>
#include <QTemporaryDir>

#include <memory>

namespace aegisub_qt {
class AudioBridge;
}

struct AsrAudioExportResult {
    bool ok = false;
    QString wavPath;
    std::unique_ptr<QTemporaryDir> tempDir;
    qint64 offsetMs = 0;
    qint64 durationMs = 0;
    QString errorKey;
    QString errorDetail;
    QString errorMessage;
};

class AsrAudioExporter final {
public:
    static constexpr int kTargetSampleRate = 16000;
    static constexpr int kTargetChannels = 1;
    static constexpr int kTargetBitsPerSample = 16;

    /// Export `[startMs, endMs)` from `bridge` as 16 kHz, mono, 16-bit PCM WAV
    /// into a fresh RAII `QTemporaryDir`. Pass `endMs < 0` for full audio.
    static AsrAudioExportResult exportWav(const aegisub_qt::AudioBridge &bridge,
                                          qint64 startMs = 0,
                                          qint64 endMs = -1);
};
