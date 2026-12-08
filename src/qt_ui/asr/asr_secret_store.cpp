#include "asr_secret_store.h"
#include "../aegisub_core.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {

constexpr char kDpapiPrefix[] = "dpapi:v1:";
constexpr char kDpapiEntropy[] = "aegisub-qt-asr-v1";

} // namespace

QString AsrSecretStore::settingsFilePath() {
    const QString configPath = aegisub_qt::OptionsFilePath();
    if (configPath.isEmpty())
        return QString();
    return QFileInfo(configPath).dir().filePath(QStringLiteral("qt-asr.json"));
}

QString AsrSecretStore::protectSecret(const QString &plaintext, bool *ok) {
    if (ok)
        *ok = false;

#ifdef _WIN32
    const QByteArray utf8 = plaintext.toUtf8();
    BYTE emptyByte = 0;
    DATA_BLOB inBlob{};
    inBlob.cbData = static_cast<DWORD>(utf8.size());
    inBlob.pbData = utf8.isEmpty()
        ? &emptyByte
        : reinterpret_cast<BYTE *>(const_cast<char *>(utf8.constData()));

    DATA_BLOB entropyBlob{};
    entropyBlob.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1);
    entropyBlob.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(kDpapiEntropy));

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob,
                          L"Aegisub Qt ASR API Key",
                          &entropyBlob,
                          nullptr,
                          nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN,
                          &outBlob)) {
        return QString();
    }

    const QByteArray cipher(reinterpret_cast<const char *>(outBlob.pbData),
                            static_cast<qsizetype>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);

    if (ok)
        *ok = true;
    return QString::fromLatin1(kDpapiPrefix) + QString::fromLatin1(cipher.toBase64());
#else
    Q_UNUSED(plaintext);
    return QString();
#endif
}

QString AsrSecretStore::unprotectSecret(const QString &encoded, bool *ok) {
    if (ok)
        *ok = false;

#ifdef _WIN32
    const QString prefix = QString::fromLatin1(kDpapiPrefix);
    if (!encoded.startsWith(prefix))
        return QString();

    const QByteArray b64 = encoded.mid(prefix.size()).toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(
        b64, QByteArray::Base64Option::AbortOnBase64DecodingErrors);
    if (decoded.decodingStatus != QByteArray::Base64DecodingStatus::Ok)
        return QString();

    const QByteArray &cipher = *decoded;
    if (cipher.isEmpty())
        return QString();

    DATA_BLOB inBlob{};
    inBlob.cbData = static_cast<DWORD>(cipher.size());
    inBlob.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(cipher.constData()));

    DATA_BLOB entropyBlob{};
    entropyBlob.cbData = static_cast<DWORD>(sizeof(kDpapiEntropy) - 1);
    entropyBlob.pbData = reinterpret_cast<BYTE *>(const_cast<char *>(kDpapiEntropy));

    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob,
                            nullptr,
                            &entropyBlob,
                            nullptr,
                            nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN,
                            &outBlob)) {
        return QString();
    }

    const QString plaintext = QString::fromUtf8(
        reinterpret_cast<const char *>(outBlob.pbData),
        static_cast<qsizetype>(outBlob.cbData));
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);

    if (ok)
        *ok = true;
    return plaintext;
#else
    Q_UNUSED(encoded);
    return QString();
#endif
}

bool AsrSecretStore::load(AsrPersistedSettings &out, QString *error) {
    out = AsrPersistedSettings{};
    const QString path = settingsFilePath();
    if (path.isEmpty())
        return true;

    QFile file(path);
    if (!file.exists())
        return true;

    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = parseError.error != QJsonParseError::NoError
                ? parseError.errorString()
                : QStringLiteral("Invalid qt-asr.json root object.");
        return false;
    }

    const QJsonObject obj = doc.object();
    const AsrPersistedSettings defaults;

    out.backendMode = obj.value(QStringLiteral("backendMode")).toInt(defaults.backendMode);
    if (obj.contains(QStringLiteral("baseUrl")) && obj.value(QStringLiteral("baseUrl")).isString())
        out.baseUrl = obj.value(QStringLiteral("baseUrl")).toString();
    if (obj.contains(QStringLiteral("model")) && obj.value(QStringLiteral("model")).isString())
        out.model = obj.value(QStringLiteral("model")).toString();
    if (obj.contains(QStringLiteral("language")) && obj.value(QStringLiteral("language")).isString())
        out.language = obj.value(QStringLiteral("language")).toString();
    if (obj.contains(QStringLiteral("prompt")) && obj.value(QStringLiteral("prompt")).isString())
        out.prompt = obj.value(QStringLiteral("prompt")).toString();

    out.cliPreset = obj.value(QStringLiteral("cliPreset")).toInt(defaults.cliPreset);
    if (obj.contains(QStringLiteral("whisperExePath")) && obj.value(QStringLiteral("whisperExePath")).isString())
        out.whisperExePath = obj.value(QStringLiteral("whisperExePath")).toString();
    if (obj.contains(QStringLiteral("whisperModelPath")) && obj.value(QStringLiteral("whisperModelPath")).isString())
        out.whisperModelPath = obj.value(QStringLiteral("whisperModelPath")).toString();
    if (obj.contains(QStringLiteral("whisperExtraArgs")) && obj.value(QStringLiteral("whisperExtraArgs")).isString())
        out.whisperExtraArgs = obj.value(QStringLiteral("whisperExtraArgs")).toString();
    if (obj.contains(QStringLiteral("customExePath")) && obj.value(QStringLiteral("customExePath")).isString())
        out.customExePath = obj.value(QStringLiteral("customExePath")).toString();
    if (obj.contains(QStringLiteral("customModelPath")) && obj.value(QStringLiteral("customModelPath")).isString())
        out.customModelPath = obj.value(QStringLiteral("customModelPath")).toString();
    if (obj.contains(QStringLiteral("customArgsTemplate")) && obj.value(QStringLiteral("customArgsTemplate")).isString())
        out.customArgsTemplate = obj.value(QStringLiteral("customArgsTemplate")).toString();

    out.audioRange = obj.value(QStringLiteral("audioRange")).toInt(defaults.audioRange);
    out.writeMode = obj.value(QStringLiteral("writeMode")).toInt(defaults.writeMode);
    if (obj.contains(QStringLiteral("targetStyle")) && obj.value(QStringLiteral("targetStyle")).isString())
        out.targetStyle = obj.value(QStringLiteral("targetStyle")).toString();

    const QString encryptedKey = obj.value(QStringLiteral("apiKeyEncrypted")).toString();
    if (!encryptedKey.isEmpty()) {
        bool ok = false;
        const QString decrypted = unprotectSecret(encryptedKey, &ok);
        if (ok) {
            out.apiKey = decrypted;
            out.saveApiKey = true;
        } else {
            out.apiKey.clear();
            out.saveApiKey = false;
        }
    } else {
        out.apiKey.clear();
        out.saveApiKey = false;
    }

    return true;
}

bool AsrSecretStore::save(const AsrPersistedSettings &in, QString *error) {
    const QString path = settingsFilePath();
    if (path.isEmpty()) {
        if (error)
            *error = QStringLiteral("ASR settings path is unavailable.");
        return false;
    }

    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error)
            *error = QStringLiteral("Failed to create ASR settings directory.");
        return false;
    }

    const bool persistKey = in.saveApiKey && !in.apiKey.isEmpty();

    QJsonObject obj;
    obj.insert(QStringLiteral("backendMode"), in.backendMode);
    obj.insert(QStringLiteral("baseUrl"), in.baseUrl);
    obj.insert(QStringLiteral("saveApiKey"), persistKey);
    obj.insert(QStringLiteral("model"), in.model);
    obj.insert(QStringLiteral("language"), in.language);
    obj.insert(QStringLiteral("prompt"), in.prompt);
    obj.insert(QStringLiteral("cliPreset"), in.cliPreset);
    obj.insert(QStringLiteral("whisperExePath"), in.whisperExePath);
    obj.insert(QStringLiteral("whisperModelPath"), in.whisperModelPath);
    obj.insert(QStringLiteral("whisperExtraArgs"), in.whisperExtraArgs);
    obj.insert(QStringLiteral("customExePath"), in.customExePath);
    obj.insert(QStringLiteral("customModelPath"), in.customModelPath);
    obj.insert(QStringLiteral("customArgsTemplate"), in.customArgsTemplate);
    obj.insert(QStringLiteral("audioRange"), in.audioRange);
    obj.insert(QStringLiteral("writeMode"), in.writeMode);
    obj.insert(QStringLiteral("targetStyle"), in.targetStyle);

    if (persistKey) {
        bool ok = false;
        const QString encrypted = protectSecret(in.apiKey, &ok);
        if (!ok || encrypted.isEmpty()) {
            if (error)
                *error = QStringLiteral("Failed to protect API key with Windows DPAPI.");
            return false;
        }
        obj.insert(QStringLiteral("apiKeyEncrypted"), encrypted);
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }

    const QByteArray jsonBytes = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    if (file.write(jsonBytes) != jsonBytes.size()) {
        if (error)
            *error = file.errorString();
        file.cancelWriting();
        return false;
    }

    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }

    return true;
}
