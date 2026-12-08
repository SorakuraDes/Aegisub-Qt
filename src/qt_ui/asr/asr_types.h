#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>

enum class AsrBackendMode {
    CloudApi = 0,
    LocalCli = 1,
};

enum class AsrAudioRange {
    FullAudio = 0,
    Selection = 1,
};

enum class AsrWriteMode {
    Append = 0,
    InsertAfterActive = 1,
    ReplaceSelection = 2,
};

enum class AsrCliPreset {
    WhisperCpp = 0,
    CustomCli = 1,
};

struct AsrSegment {
    qint64 startMs = 0;
    qint64 endMs = 0;
    QString text;
};

struct AsrRequestConfig {
    AsrBackendMode backend = AsrBackendMode::CloudApi;
    QString wavPath;
    QString language = QStringLiteral("auto");
    QString prompt;
    qint64 audioDurationMs = 0;

    // Cloud API fields
    QString baseUrl = QStringLiteral("https://api.openai.com/v1");
    QString apiKey;
    QString model = QStringLiteral("whisper-1");

    // Local CLI fields
    AsrCliPreset cliPreset = AsrCliPreset::WhisperCpp;
    QString whisperExePath;
    QString whisperModelPath;
    QString whisperExtraArgs;
    QString customExePath;
    QString customModelPath;
    QString customArgsTemplate =
        QStringLiteral("\"{audio}\" --model \"{model}\" --language {lang} --output_json \"{out_json}\"");
};

struct AsrResult {
    bool success = false;
    bool cancelled = false;
    QVector<AsrSegment> segments;
    qint64 elapsedMs = 0;
    QString errorKey;
    QString errorDetail;
    QString errorMessage;
    QString logOutput;
};

Q_DECLARE_METATYPE(AsrSegment)
Q_DECLARE_METATYPE(AsrResult)
