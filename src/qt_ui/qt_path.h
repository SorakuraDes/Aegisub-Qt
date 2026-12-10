#pragma once

#include <libaegisub/fs_fwd.h>
#include <boost/filesystem/path.hpp>
#include <QFileInfo>
#include <QString>
#include <QUrl>

namespace aegisub_qt {

/// Normalize a user/QML path entry into a plain local file path.
/// Accepts either an ordinary local path or a `file://` URL (including paths
/// containing spaces, square brackets like `[SubsPlease]`, CJK characters, and
/// percent-encoding) and decodes `file://` URLs via `QUrl::toLocalFile()`.
inline QString normalizeLocalFilePath(const QString &input) {
    if (input.isEmpty())
        return {};
    if (input.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
        const QUrl url(input);
        if (url.isValid() && url.isLocalFile()) {
            const QString local = url.toLocalFile();
            if (!local.isEmpty()) {
                if (url.hasFragment()) {
                    const QString withFragment =
                        local + QLatin1Char('#') + url.fragment(QUrl::FullyDecoded);
                    if (!QFileInfo::exists(local) && QFileInfo::exists(withFragment))
                        return withFragment;
                }
                return local;
            }
        }
        QString stripped = input.mid(5);
        if (stripped.startsWith(QLatin1String("///"))) {
            stripped = stripped.mid(3);
#ifndef _WIN32
            stripped.prepend(QLatin1Char('/'));
#endif
        }
        return QUrl::fromPercentEncoding(stripped.toUtf8());
    }
    return input;
}

inline QString normalizeLocalFilePath(const QUrl &url) {
    if (url.isEmpty())
        return {};
    if (url.isLocalFile())
        return url.toLocalFile();
    return normalizeLocalFilePath(url.toString());
}

inline agi::fs::path ToNativePath(QString const &path) {
    const QString local = normalizeLocalFilePath(path);
#ifdef _WIN32
    return agi::fs::path(local.toStdWString());
#else
    return agi::fs::path(local.toStdString());
#endif
}

} // namespace aegisub_qt
