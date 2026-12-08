#pragma once

#include <QString>

struct AsrPersistedSettings {
    int backendMode = 0; // 0 = CloudApi, 1 = LocalCli
    QString baseUrl = QStringLiteral("https://api.openai.com/v1");
    bool saveApiKey = false;
    QString apiKey; // Decrypted in-memory value when loaded; never written plaintext
    QString model = QStringLiteral("whisper-1");
    QString language = QStringLiteral("auto");
    QString prompt;
    int cliPreset = 0; // 0 = WhisperCpp, 1 = CustomCli
    QString whisperExePath;
    QString whisperModelPath;
    QString whisperExtraArgs;
    QString customExePath;
    QString customModelPath;
    QString customArgsTemplate =
        QStringLiteral("\"{audio}\" --model \"{model}\" --language {lang} --output_json \"{out_json}\"");
    int audioRange = 0; // 0 = FullAudio, 1 = Selection
    int writeMode = 0;  // 0 = Append, 1 = InsertAfterActive, 2 = ReplaceSelection
    QString targetStyle = QStringLiteral("Default");
};

class AsrSecretStore final {
public:
    static QString settingsFilePath();
    static bool load(AsrPersistedSettings &out, QString *error = nullptr);
    static bool save(const AsrPersistedSettings &in, QString *error = nullptr);

    /// Low-level DPAPI helpers (exposed for unit verification in stage41_integration_test).
    static QString protectSecret(const QString &plaintext, bool *ok = nullptr);
    static QString unprotectSecret(const QString &encoded, bool *ok = nullptr);
};
