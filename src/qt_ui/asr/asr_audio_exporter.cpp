#include "asr_audio_exporter.h"
#include "../audio_bridge.h"

#include <QDir>
#include <QFile>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace {

AsrAudioExportResult makeError(const QString &key, const QString &detail = QString()) {
    AsrAudioExportResult res;
    res.ok = false;
    res.errorKey = key;
    res.errorDetail = detail;
    res.errorMessage = detail.isEmpty() ? key : key.arg(detail);
    return res;
}

bool writeLe16(QFile &file, quint16 value) {
    uchar buf[2];
    qToLittleEndian(value, buf);
    return file.write(reinterpret_cast<const char *>(buf), 2) == 2;
}

bool writeLe32(QFile &file, quint32 value) {
    uchar buf[4];
    qToLittleEndian(value, buf);
    return file.write(reinterpret_cast<const char *>(buf), 4) == 4;
}

bool writeWavHeaderPlaceholder(QFile &file) {
    constexpr quint32 sampleRate = AsrAudioExporter::kTargetSampleRate;
    constexpr quint16 channels = AsrAudioExporter::kTargetChannels;
    constexpr quint16 bitsPerSample = AsrAudioExporter::kTargetBitsPerSample;
    constexpr quint16 blockAlign = channels * (bitsPerSample / 8);
    constexpr quint32 byteRate = sampleRate * blockAlign;

    if (file.write("RIFF", 4) != 4)
        return false;
    if (!writeLe32(file, 36))
        return false;
    if (file.write("WAVE", 4) != 4)
        return false;
    if (file.write("fmt ", 4) != 4)
        return false;
    if (!writeLe32(file, 16))
        return false;
    if (!writeLe16(file, 1)) // PCM
        return false;
    if (!writeLe16(file, channels))
        return false;
    if (!writeLe32(file, sampleRate))
        return false;
    if (!writeLe32(file, byteRate))
        return false;
    if (!writeLe16(file, blockAlign))
        return false;
    if (!writeLe16(file, bitsPerSample))
        return false;
    if (file.write("data", 4) != 4)
        return false;
    if (!writeLe32(file, 0))
        return false;
    return true;
}

bool writeSamplesLittleEndian(QFile &file, const std::vector<int16_t> &samples, qint64 &dataBytesOut) {
    if (samples.empty())
        return true;

    const qint64 byteCount = qint64(samples.size() * sizeof(int16_t));
    if (dataBytesOut + byteCount > qint64(std::numeric_limits<quint32>::max() - 36))
        return false;

#if Q_BYTE_ORDER == Q_LITTLE_ENDIAN
    if (file.write(reinterpret_cast<const char *>(samples.data()), byteCount) != byteCount)
        return false;
#else
    std::vector<uchar> encoded(size_t(byteCount));
    for (size_t i = 0; i < samples.size(); ++i)
        qToLittleEndian<qint16>(samples[i], encoded.data() + i * 2);
    if (file.write(reinterpret_cast<const char *>(encoded.data()), byteCount) != byteCount)
        return false;
#endif

    dataBytesOut += byteCount;
    return true;
}

} // namespace

AsrAudioExportResult AsrAudioExporter::exportWav(const aegisub_qt::AudioBridge &bridge,
                                                 qint64 startMs,
                                                 qint64 endMs) {
    if (!bridge.IsOpen())
        return makeError(QStringLiteral("No audio is loaded."));

    const int srcRate = bridge.SampleRate();
    const int64_t totalSamples = bridge.SampleCount();
    const qint64 totalDurationMs = bridge.DurationMs();
    if (srcRate <= 0 || totalSamples <= 0 || totalDurationMs <= 0)
        return makeError(QStringLiteral("The loaded audio stream is empty."));

    const qint64 clampedStartMs = std::clamp<qint64>(startMs, 0, totalDurationMs);
    const qint64 clampedEndMs = (endMs < 0)
        ? totalDurationMs
        : std::clamp<qint64>(endMs, clampedStartMs, totalDurationMs);

    if (clampedEndMs <= clampedStartMs)
        return makeError(QStringLiteral("Selected audio range is empty."));

    const int64_t srcStart = std::clamp<int64_t>(clampedStartMs * srcRate / 1000, 0, totalSamples);
    const int64_t srcEnd = std::clamp<int64_t>((clampedEndMs * srcRate + 999) / 1000, srcStart, totalSamples);
    if (srcEnd <= srcStart)
        return makeError(QStringLiteral("Selected audio range contains no samples."));

    if (bridge.DecodedSamples() < srcEnd) {
        return makeError(
            QStringLiteral("Audio is still decoding. Please wait until decoding finishes."));
    }

    auto tempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/aegisub-asr-XXXXXX"));
    tempDir->setAutoRemove(true);
    if (!tempDir->isValid())
        return makeError(QStringLiteral("Failed to create temporary directory for ASR audio export."));

    const QString wavPath = QDir(tempDir->path()).filePath(QStringLiteral("audio.wav"));
    QFile outFile(wavPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return makeError(QStringLiteral("Failed to write temporary WAV file: %1"), outFile.errorString());

    if (!writeWavHeaderPlaceholder(outFile))
        return makeError(QStringLiteral("Failed to write temporary WAV file: %1"), outFile.errorString());

    const int64_t srcCount = srcEnd - srcStart;
    qint64 totalDataBytes = 0;

    if (srcRate == kTargetSampleRate) {
        constexpr int64_t kChunkSamples = 65536;
        std::vector<int16_t> chunk;
        for (int64_t offset = 0; offset < srcCount; offset += kChunkSamples) {
            const int64_t count = std::min<int64_t>(kChunkSamples, srcCount - offset);
            if (!bridge.ReadInt16Mono(srcStart + offset, count, chunk))
                return makeError(QStringLiteral("Failed to read decoded audio samples."));
            if (!writeSamplesLittleEndian(outFile, chunk, totalDataBytes))
                return makeError(QStringLiteral("Failed to write temporary WAV file: %1"), outFile.errorString());
        }
    } else {
        const double step = double(srcRate) / double(kTargetSampleRate);
        const int64_t outCount = std::max<int64_t>(
            1, int64_t((double(srcCount) * double(kTargetSampleRate)) / double(srcRate) + 0.5));
        constexpr int64_t kOutChunkSize = 16384;

        std::vector<int16_t> winBuf;
        std::vector<int16_t> outBuf;

        for (int64_t outStart = 0; outStart < outCount; outStart += kOutChunkSize) {
            const int64_t outEnd = std::min<int64_t>(outCount, outStart + kOutChunkSize);
            const int64_t winStart = std::max<int64_t>(0, int64_t(std::floor(double(outStart) * step)));
            const int64_t winEnd = std::min<int64_t>(srcCount, int64_t(std::ceil(double(outEnd) * step)) + 1);
            const int64_t winCount = std::max<int64_t>(1, winEnd - winStart);

            if (!bridge.ReadInt16Mono(srcStart + winStart, winCount, winBuf))
                return makeError(QStringLiteral("Failed to read decoded audio samples."));
            if (winBuf.empty())
                return makeError(QStringLiteral("Failed to read decoded audio samples."));

            const int64_t bufSize = int64_t(winBuf.size());
            outBuf.resize(size_t(outEnd - outStart));

            for (int64_t idx = outStart; idx < outEnd; ++idx) {
                double sampleValue = 0.0;
                if (srcRate > kTargetSampleRate) {
                    const double left = double(idx) * step - double(winStart);
                    const double right = double(idx + 1) * step - double(winStart);
                    const int64_t i0 = std::clamp<int64_t>(int64_t(std::floor(left)), 0, bufSize - 1);
                    const int64_t i1 = std::clamp<int64_t>(int64_t(std::ceil(right)) - 1, i0, bufSize - 1);

                    if (i0 == i1) {
                        sampleValue = double(winBuf[size_t(i0)]);
                    } else {
                        double weightedSum = 0.0;
                        double weightSum = 0.0;
                        for (int64_t k = i0; k <= i1; ++k) {
                            double w = 1.0;
                            if (k == i0)
                                w = std::min(double(k + 1), right) - left;
                            else if (k == i1)
                                w = right - std::max(double(k), left);
                            w = std::max(0.0, w);
                            weightedSum += double(winBuf[size_t(k)]) * w;
                            weightSum += w;
                        }
                        sampleValue = (weightSum > 0.0)
                            ? (weightedSum / weightSum)
                            : double(winBuf[size_t(i0)]);
                    }
                } else {
                    const double pos = double(idx) * step - double(winStart);
                    const int64_t i0 = std::clamp<int64_t>(int64_t(std::floor(pos)), 0, bufSize - 1);
                    const int64_t i1 = std::min<int64_t>(i0 + 1, bufSize - 1);
                    const double frac = std::clamp(pos - double(i0), 0.0, 1.0);
                    sampleValue = double(winBuf[size_t(i0)]) * (1.0 - frac)
                        + double(winBuf[size_t(i1)]) * frac;
                }

                const long long rounded = std::llround(sampleValue);
                outBuf[size_t(idx - outStart)] = static_cast<int16_t>(
                    std::clamp<long long>(rounded, -32768, 32767));
            }

            if (!writeSamplesLittleEndian(outFile, outBuf, totalDataBytes))
                return makeError(QStringLiteral("Failed to write temporary WAV file: %1"), outFile.errorString());
        }
    }

    if (!outFile.flush())
        return makeError(QStringLiteral("Failed to write temporary WAV file: %1"), outFile.errorString());

    const quint32 dataSize32 = static_cast<quint32>(totalDataBytes);
    const quint32 riffSize32 = static_cast<quint32>(36 + totalDataBytes);

    if (!outFile.seek(4) || !writeLe32(outFile, riffSize32) ||
        !outFile.seek(40) || !writeLe32(outFile, dataSize32) ||
        !outFile.flush()) {
        return makeError(QStringLiteral("Failed to finalize WAV header: %1"), outFile.errorString());
    }

    outFile.close();

    AsrAudioExportResult result;
    result.ok = true;
    result.wavPath = wavPath;
    result.tempDir = std::move(tempDir);
    result.offsetMs = clampedStartMs;
    result.durationMs = clampedEndMs - clampedStartMs;
    return result;
}
