// Before Qt headers: libaegisub's signal header uses `slots` as a member name.
#include "../../options.h"
#include <libaegisub/path.h>

#include "translation_service.h"
#include "../aegisub_core.h"
#include "acconf.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QVariantMap>
#include <QtEndian>

#include <exception>
#include <utility>

namespace {
constexpr auto languageOption = "App/Language";
const auto english = QStringLiteral("en_US");
const auto simplifiedChinese = QStringLiteral("zh_CN");
const auto catalogSuffix = QStringLiteral("/LC_MESSAGES/aegisub.mo");

QStringList translationRoots() {
    const QString fromEnv = qEnvironmentVariable("AEGISUB_PO_DIR");
    if (!fromEnv.isEmpty())
        return {fromEnv};

    const QDir app(QCoreApplication::applicationDirPath());
    QStringList roots;
    // Prefer catalogs beside the executable, then the build and install trees.
    for (const auto *relative : {"po", "locale", "../../po", "../po", "../share/locale"})
        roots << QDir::cleanPath(app.filePath(QString::fromLatin1(relative)));
    if (config::path)
        roots << QString::fromStdWString(config::path->Decode("?data/locale/").wstring());
#ifdef P_LOCALE
    roots << QStringLiteral(P_LOCALE);
#endif
    roots.removeDuplicates();
    return roots;
}

QLocale catalogLocale(QString code) {
    if (code.endsWith(QLatin1String("@latin")))
        code = code.section(QLatin1Char('@'), 0, 0).section(QLatin1Char('_'), 0, 0)
             + QStringLiteral("_Latn_") + code.section(QLatin1Char('@'), 0, 0).section(QLatin1Char('_'), 1, 1);
    return QLocale(code);
}

QString displayName(const QString &code) {
    const auto locale = catalogLocale(code);
    QString name = locale.nativeLanguageName();
    if (name.isEmpty())
        return code;
    const QString territory = locale.nativeTerritoryName();
    if (code.contains(QLatin1Char('_')) && !territory.isEmpty())
        name += QStringLiteral(" (%1)").arg(territory);
    return QStringLiteral("%1 [%2]").arg(name, code);
}
QString withoutMnemonics(QString text) {
    // Consume escaped ampersands before matching single mnemonic markers.
    static const QRegularExpression markers(QStringLiteral(R"(\(&[^&()]\)|&&|&)"));
    QString result;
    qsizetype offset = 0;
    auto matches = markers.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        result += QStringView(text).mid(offset, match.capturedStart() - offset);
        if (match.capturedLength() == 2)
            result += QLatin1Char('&');
        offset = match.capturedEnd();
    }
    result += QStringView(text).mid(offset);
    return result;
}
} // namespace

TranslationService::TranslationService(QObject *parent) : QObject(parent) {
    const QRegularExpression localeCode(QStringLiteral("^[A-Za-z]{2,3}(?:_[A-Za-z0-9]+)*(?:@[A-Za-z0-9_-]+)?$"));
    for (const auto &root : translationRoots()) {
        const QDir dir(root);
        for (const auto &code : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (code == english || catalog_paths_.contains(code) || !localeCode.match(code).hasMatch())
                continue;
            const QFileInfo catalog(dir.filePath(code + catalogSuffix));
            if (catalog.isFile() && catalog.isReadable())
                catalog_paths_.insert(code, catalog.absoluteFilePath());
        }
    }
    catalog_order_ = catalog_paths_.keys();
    if (!catalog_paths_.contains(simplifiedChinese))
        catalog_order_.append(simplifiedChinese);
    catalog_order_.sort(Qt::CaseInsensitive);
    catalog_order_.prepend(english);

    if (config::opt) {
        try {
            preference_ = QString::fromStdString(OPT_GET(languageOption)->GetString());
        } catch (const agi::Exception &e) {
            qWarning("Could not read App/Language: %s", e.GetMessage().c_str());
        }
    }
    forced_ = qEnvironmentVariable("AEGISUB_QT_LANGUAGE").trimmed();
    if (forced())
        activate(candidates(forced_) << english);
    else
        activate(candidates(preference_) + systemCandidates());
}

void TranslationService::setQmlEngine(QQmlEngine *engine) {
    engine_ = engine;
}

QVariantList TranslationService::availableLanguages() const {
    QVariantList list;
    for (const auto &code : catalog_order_)
        list.append(QVariantMap{{QStringLiteral("code"), code}, {QStringLiteral("name"), displayName(code)}});
    return list;
}

QStringList TranslationService::candidates(const QString &requested) const {
    if (requested.isEmpty())
        return {};
    // Accept POSIX/BCP47 spellings while retaining gettext's exact directory id.
    QString code = requested;
    code.replace(QLatin1Char('-'), QLatin1Char('_'));
    const int dot = code.indexOf(QLatin1Char('.'));
    if (dot >= 0) {
        const int modifier = code.indexOf(QLatin1Char('@'), dot);
        code.remove(dot, modifier < 0 ? code.size() - dot : modifier - dot);
    }
    const QLocale locale = catalogLocale(code);
    if (locale.language() == QLocale::English)
        return {english};
    QStringList codes{code};
    if (code.startsWith(QLatin1String("sr_Latn"), Qt::CaseInsensitive))
        codes << QStringLiteral("sr_RS@latin");
    if (locale.language() != QLocale::C)
        codes << locale.name() << locale.name().section(QLatin1Char('_'), 0, 0);
    codes.removeDuplicates();
    return codes;
}

QStringList TranslationService::systemCandidates() const {
    QStringList codes;
    for (const auto &language : QLocale::system().uiLanguages())
        codes += candidates(language);
    codes << english;
    codes.removeDuplicates();
    return codes;
}

bool TranslationService::readCatalog(const QString &code, Catalog &catalog) const {
    const auto path = catalog_paths_.constFind(code);
    if (path == catalog_paths_.cend())
        return false;
    QFile file(*path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = file.readAll();
    if (data.size() < 28 || file.error() != QFileDevice::NoError)
        return false;

    // GNU MO revision 0/1 originals and translations tables. Treat all
    // offsets as untrusted and check bounds before taking a pointer or slice.
    constexpr quint32 magic = 0x950412de;
    const bool little = qFromLittleEndian<quint32>(data.constData()) == magic;
    if (!little && qFromBigEndian<quint32>(data.constData()) != magic)
        return false;
    auto u32 = [&](quint64 offset) {
        const auto *p = data.constData() + offset;
        return little ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
    };
    const quint64 size = data.size();
    const quint64 count = u32(8);
    const quint64 originals = u32(12);
    const quint64 translations = u32(16);
    if (originals + count * 8 > size || translations + count * 8 > size)
        return false;

    Catalog next;
    for (quint64 i = 0; i < count; ++i) {
        const quint64 olen = u32(originals + i * 8);
        const quint64 ooff = u32(originals + i * 8 + 4);
        const quint64 tlen = u32(translations + i * 8);
        const quint64 toff = u32(translations + i * 8 + 4);
        if (ooff + olen > size || toff + tlen > size)
            return false;
        if (olen && tlen) {
            const auto id = data.mid(ooff, olen);
            if (id.contains('\0'))
                continue;
            const auto value = withoutMnemonics(QString::fromUtf8(data.constData() + toff, tlen));
            next.exact.insert(id, value);
            if (id.contains('&')) {
                const auto plain = withoutMnemonics(QString::fromUtf8(id)).toUtf8();
                // In case of collisions keep the first entry in catalog order.
                if (!next.withoutMnemonics.contains(plain))
                    next.withoutMnemonics.insert(plain, value);
            }
        }
    }
    catalog = std::move(next);
    return true;
}

bool TranslationService::load(const QString &code, Catalog &catalog) const {
    Catalog next;
    if (code != english && !readCatalog(code, next) && code != simplifiedChinese)
        return false;

    // Supplement the upstream catalog with Qt-specific wording. These labels
    // are also available in a zh_CN installation without a readable MO file.
    const auto addQtLabel = [&next](const QByteArray &id, const QString &value) {
        if (!next.exact.contains(id))
            next.exact.insert(id, value);
    };
    if (code == simplifiedChinese || code == QStringLiteral("zh_TW")) {
        const bool traditional = code == QStringLiteral("zh_TW");
        // Labels used by the Qt windows and their option, menu, undo, and tool lists.
        addQtLabel("  decimal (e.g. 2.35)",
                   traditional ? QStringLiteral("  小數（例如 2.35）") : QStringLiteral("  小数（例如 2.35）"));
        addQtLabel("  fractional (e.g. 16:9)",
                   traditional ? QStringLiteral("  比例（例如 16:9）") : QStringLiteral("  比例（例如 16:9）"));
        addQtLabel("  specific resolution (e.g. 853x480)",
                   traditional ? QStringLiteral("  指定解析度（例如 853×480）") : QStringLiteral("  指定分辨率（例如 853×480）"));
        addQtLabel("(Dummy video)",
                   traditional ? QStringLiteral("（空白視訊）") : QStringLiteral("（虚拟视频）"));
        addQtLabel("Accent color",
                   traditional ? QStringLiteral("強調色") : QStringLiteral("强调色"));
        addQtLabel("Add File...",
                   traditional ? QStringLiteral("新增檔案…") : QStringLiteral("添加文件…"));
        addQtLabel("Add shortcut",
                   traditional ? QStringLiteral("新增快捷鍵") : QStringLiteral("添加快捷键"));
        addQtLabel("Advanced (FFMS2)",
                   traditional ? QStringLiteral("進階（FFMS2）") : QStringLiteral("高级（FFMS2）"));
        addQtLabel("All contexts",
                   traditional ? QStringLiteral("全部作用域") : QStringLiteral("全部作用域"));
        addQtLabel("Alpha",
                   traditional ? QStringLiteral("不透明度") : QStringLiteral("不透明度"));
        addQtLabel("Always",
                   traditional ? QStringLiteral("總是") : QStringLiteral("总是"));
        addQtLabel("Animate subtitle position",
                   traditional ? QStringLiteral("設定字幕移動") : QStringLiteral("设置字幕移动"));
        addQtLabel("Appearance",
                   traditional ? QStringLiteral("外觀") : QStringLiteral("外观"));
        addQtLabel("Apply 3D perspective",
                   traditional ? QStringLiteral("套用立體透視") : QStringLiteral("应用三维透视"));
        addQtLabel("Aspect ratio",
                   traditional ? QStringLiteral("長寬比") : QStringLiteral("宽高比"));
        addQtLabel("ASS transparency",
                   traditional ? QStringLiteral("ASS 透明度") : QStringLiteral("ASS 透明度"));
        addQtLabel("Audio",
                   traditional ? QStringLiteral("音訊") : QStringLiteral("音频"));
        addQtLabel("Audio (FFmpegSource)",
                   traditional ? QStringLiteral("音訊（FFmpegSource）") : QStringLiteral("音频（FFmpegSource）"));
        addQtLabel("Audio labels",
                   traditional ? QStringLiteral("音訊標籤") : QStringLiteral("音频标签"));
        addQtLabel("Audio waveform",
                   traditional ? QStringLiteral("音訊波形") : QStringLiteral("音频波形"));
        addQtLabel("Automatic subtitle resolution",
                   traditional ? QStringLiteral("自動設定字幕解析度") : QStringLiteral("自动设置字幕分辨率"));
        addQtLabel("Autosave path",
                   traditional ? QStringLiteral("自動儲存路徑") : QStringLiteral("自动保存路径"));
        addQtLabel("Backup path",
                   traditional ? QStringLiteral("備份路徑") : QStringLiteral("备份路径"));
        addQtLabel("bez",
                   traditional ? QStringLiteral("貝茲") : QStringLiteral("贝塞尔"));
        addQtLabel("Bias", QStringLiteral("偏向"));
        addQtLabel("Bottom center",
                   traditional ? QStringLiteral("底部置中") : QStringLiteral("底部居中"));
        addQtLabel("Bottom left",
                   traditional ? QStringLiteral("底部靠左") : QStringLiteral("底部靠左"));
        addQtLabel("Bottom right",
                   traditional ? QStringLiteral("底部靠右") : QStringLiteral("底部靠右"));
        addQtLabel("Built-in",
                   traditional ? QStringLiteral("內建") : QStringLiteral("内置"));
        addQtLabel("Case sensitive",
                   traditional ? QStringLiteral("區分大小寫") : QStringLiteral("区分大小写"));
        addQtLabel("Change shortcut",
                   traditional ? QStringLiteral("變更快捷鍵") : QStringLiteral("更改快捷键"));
        addQtLabel("Characters in longest line",
                   traditional ? QStringLiteral("最長行的字元數") : QStringLiteral("最长行的字符数"));
        addQtLabel("chars",
                   traditional ? QStringLiteral("字元") : QStringLiteral("字符"));
        addQtLabel("Clear rectangular clip",
                   traditional ? QStringLiteral("清除矩形裁剪") : QStringLiteral("清除矩形裁剪"));
        addQtLabel("clear",
                   traditional ? QStringLiteral("清除") : QStringLiteral("清除"));
        addQtLabel("Close Fold",
                   traditional ? QStringLiteral("收起摺疊") : QStringLiteral("收起折叠"));
        addQtLabel("Color space",
                   traditional ? QStringLiteral("色彩空間") : QStringLiteral("色彩空间"));
        addQtLabel("Configure...",
                   traditional ? QStringLiteral("設定…") : QStringLiteral("配置…"));
        addQtLabel("Conflict",
                   traditional ? QStringLiteral("衝突") : QStringLiteral("冲突"));
        addQtLabel("Context", QStringLiteral("作用域"));
        addQtLabel("conv",
                   traditional ? QStringLiteral("轉換") : QStringLiteral("转换"));
        addQtLabel("Copied to clipboard",
                   traditional ? QStringLiteral("已複製到剪貼簿") : QStringLiteral("已复制到剪贴板"));
        addQtLabel("Copy image to Clipboard (only subtitles)",
                   traditional ? QStringLiteral("複製圖像到剪貼簿（僅字幕）") : QStringLiteral("复制图像到剪贴板（仅字幕）"));
        addQtLabel("Copy style",
                   traditional ? QStringLiteral("複製樣式") : QStringLiteral("复制样式"));
        addQtLabel("Could not change shortcut",
                   traditional ? QStringLiteral("無法變更快捷鍵") : QStringLiteral("无法更改快捷键"));
        addQtLabel("Could not restore default shortcuts",
                   traditional ? QStringLiteral("無法還原預設快捷鍵") : QStringLiteral("无法恢复默认快捷键"));
        addQtLabel("Could not save preferences",
                   traditional ? QStringLiteral("無法儲存偏好設定") : QStringLiteral("无法保存偏好设置"));
        addQtLabel("Could not start shortcut recording",
                   traditional ? QStringLiteral("無法開始錄製快捷鍵") : QStringLiteral("无法开始录制快捷键"));
        addQtLabel("CPS error threshold",
                   traditional ? QStringLiteral("每秒字元數錯誤閾值") : QStringLiteral("每秒字符数错误阈值"));
        addQtLabel("CPS warning threshold",
                   traditional ? QStringLiteral("每秒字元數警告閾值") : QStringLiteral("每秒字符数警告阈值"));
        addQtLabel("Custom color",
                   traditional ? QStringLiteral("自訂色彩") : QStringLiteral("自定义颜色"));
        addQtLabel("Custom override",
                   traditional ? QStringLiteral("使用自訂色彩") : QStringLiteral("使用自定义颜色"));
        addQtLabel("Custom shortcuts for commands available in Qt will be replaced.",
                   traditional ? QStringLiteral("Qt 支援的命令所使用的自訂快捷鍵將被替換。") : QStringLiteral("Qt 支持的命令所使用的自定义快捷键将被替换。"));
        addQtLabel("Dark mode", QStringLiteral("深色模式"));
        addQtLabel("Dark Mode", QStringLiteral("深色模式"));
        addQtLabel("Debug",
                   traditional ? QStringLiteral("偵錯") : QStringLiteral("调试"));
        addQtLabel("Default subtitle height",
                   traditional ? QStringLiteral("預設字幕高度") : QStringLiteral("默认字幕高度"));
        addQtLabel("Default subtitle width",
                   traditional ? QStringLiteral("預設字幕寬度") : QStringLiteral("默认字幕宽度"));
        addQtLabel("del",
                   traditional ? QStringLiteral("刪除") : QStringLiteral("删除"));
        addQtLabel("Delete style",
                   traditional ? QStringLiteral("刪除樣式") : QStringLiteral("删除样式"));
        addQtLabel("Destination Height",
                   traditional ? QStringLiteral("目標高度") : QStringLiteral("目标高度"));
        addQtLabel("Destination Width",
                   traditional ? QStringLiteral("目標寬度") : QStringLiteral("目标宽度"));
        addQtLabel("Dismiss error",
                   traditional ? QStringLiteral("關閉錯誤提示") : QStringLiteral("关闭错误提示"));
        addQtLabel("Display size",
                   traditional ? QStringLiteral("顯示尺寸") : QStringLiteral("显示尺寸"));
        addQtLabel("drag",
                   traditional ? QStringLiteral("拖動") : QStringLiteral("拖动"));
        addQtLabel("Dump ASS",
                   traditional ? QStringLiteral("匯出 ASS 偵錯資訊") : QStringLiteral("导出 ASS 调试信息"));
        addQtLabel("Duration (frames)",
                   traditional ? QStringLiteral("時長（影格）") : QStringLiteral("时长（帧）"));
        addQtLabel("Duration",
                   traditional ? QStringLiteral("時長") : QStringLiteral("时长"));
        addQtLabel("Edit box font face",
                   traditional ? QStringLiteral("編輯框字型") : QStringLiteral("编辑框字体"));
        addQtLabel("Edit box font size",
                   traditional ? QStringLiteral("編輯框字號") : QStringLiteral("编辑框字号"));
        addQtLabel("Edit style",
                   traditional ? QStringLiteral("編輯樣式") : QStringLiteral("编辑样式"));
        addQtLabel("Edit Style",
                   traditional ? QStringLiteral("編輯樣式") : QStringLiteral("编辑样式"));
        addQtLabel("Editing",
                   traditional ? QStringLiteral("編輯") : QStringLiteral("编辑"));
        addQtLabel("Enable Medusa timing hotkeys",
                   traditional ? QStringLiteral("啟用 Medusa 時間軸快捷鍵") : QStringLiteral("启用 Medusa 时间轴快捷键"));
        addQtLabel("End-of-line word wrapping, only \\N breaks",
                   traditional ? QStringLiteral("在行尾自動換行，僅以 \\N 強制換行") : QStringLiteral("在行尾自动换行，仅以 \\N 强制换行"));
        addQtLabel("Enter aspect ratio in either:",
                   traditional ? QStringLiteral("可用以下格式輸入長寬比：") : QStringLiteral("可用以下格式输入宽高比："));
        addQtLabel("Fatal",
                   traditional ? QStringLiteral("嚴重錯誤") : QStringLiteral("致命错误"));
        addQtLabel("Field",
                   traditional ? QStringLiteral("欄位") : QStringLiteral("字段"));
        addQtLabel("Fields",
                   traditional ? QStringLiteral("欄位") : QStringLiteral("字段"));
        addQtLabel("File name",
                   traditional ? QStringLiteral("檔案名稱") : QStringLiteral("文件名"));
        addQtLabel("Find & Replace",
                   traditional ? QStringLiteral("尋找與取代") : QStringLiteral("查找和替换"));
        addQtLabel("Find Prev",
                   traditional ? QStringLiteral("尋找上一個") : QStringLiteral("查找上一个"));
        addQtLabel("Fit",
                   traditional ? QStringLiteral("符合視窗") : QStringLiteral("适应窗口"));
        addQtLabel("Follow Monet theme",
                   traditional ? QStringLiteral("跟隨 Monet 主題") : QStringLiteral("跟随 Monet 主题"));
        addQtLabel("Follow Playhead",
                   traditional ? QStringLiteral("跟隨播放位置") : QStringLiteral("跟随播放位置"));
        addQtLabel("Font Files",
                   traditional ? QStringLiteral("字型檔案") : QStringLiteral("字体文件"));
        addQtLabel("Frame or H:MM:SS.CC",
                   traditional ? QStringLiteral("影格數或 H:MM:SS.CC") : QStringLiteral("帧号或 H:MM:SS.CC"));
        addQtLabel("Frame rate (fps)",
                   traditional ? QStringLiteral("影格率（fps）") : QStringLiteral("帧率（帧/秒）"));
        addQtLabel("Frame rate",
                   traditional ? QStringLiteral("影格率") : QStringLiteral("帧率"));
        addQtLabel("Frames",
                   traditional ? QStringLiteral("影格") : QStringLiteral("帧"));
        addQtLabel("From Video",
                   traditional ? QStringLiteral("從視訊讀取") : QStringLiteral("从视频读取"));
        addQtLabel("Graphic Files",
                   traditional ? QStringLiteral("圖像檔案") : QStringLiteral("图像文件"));
        addQtLabel("Hard Disk (not available)",
                   traditional ? QStringLiteral("硬碟快取（本版不可用）") : QStringLiteral("硬盘缓存（本版不可用）"));
        addQtLabel("Hex",
                   traditional ? QStringLiteral("十六進位") : QStringLiteral("十六进制"));
        addQtLabel("Import",
                   traditional ? QStringLiteral("匯入") : QStringLiteral("导入"));
        addQtLabel("In selection",
                   traditional ? QStringLiteral("在選區內") : QStringLiteral("在选区内"));
        addQtLabel("Info",
                   traditional ? QStringLiteral("資訊") : QStringLiteral("信息"));
        addQtLabel("ins", QStringLiteral("插入"));
        addQtLabel("Invalid frame or timecode",
                   traditional ? QStringLiteral("影格數或時間碼無效") : QStringLiteral("帧号或时间码无效"));
        addQtLabel("Invalid resolution.",
                   traditional ? QStringLiteral("解析度無效。") : QStringLiteral("分辨率无效。"));
        addQtLabel("Jump",
                   traditional ? QStringLiteral("跳轉") : QStringLiteral("跳转"));
        addQtLabel("Karaoke", QStringLiteral("卡拉 OK"));
        addQtLabel("Keyframes file",
                   traditional ? QStringLiteral("關鍵影格檔案") : QStringLiteral("关键帧文件"));
        addQtLabel("Keyframes",
                   traditional ? QStringLiteral("關鍵影格") : QStringLiteral("关键帧"));
        addQtLabel("Language is set by AEGISUB_QT_LANGUAGE.",
                   traditional ? QStringLiteral("語言由 AEGISUB_QT_LANGUAGE 設定。") : QStringLiteral("语言由 AEGISUB_QT_LANGUAGE 设置。"));
        addQtLabel("Layout", QStringLiteral("布局"));
        addQtLabel("line",
                   traditional ? QStringLiteral("直線") : QStringLiteral("直线"));
        addQtLabel("lines", QStringLiteral("行"));
        addQtLabel("Load Linked Files?",
                   traditional ? QStringLiteral("載入關聯檔案？") : QStringLiteral("加载关联文件？"));
        addQtLabel("Log Window",
                   traditional ? QStringLiteral("日誌視窗") : QStringLiteral("日志窗口"));
        addQtLabel("Middle center", QStringLiteral("中央"));
        addQtLabel("Middle left", QStringLiteral("中部靠左"));
        addQtLabel("Middle right", QStringLiteral("中部靠右"));
        addQtLabel("Move subtitles",
                   traditional ? QStringLiteral("移動字幕") : QStringLiteral("移动字幕"));
        addQtLabel("New style",
                   traditional ? QStringLiteral("新增樣式") : QStringLiteral("新建样式"));
        addQtLabel("Next frame",
                   traditional ? QStringLiteral("下一影格") : QStringLiteral("下一帧"));
        addQtLabel("No cache",
                   traditional ? QStringLiteral("不使用快取") : QStringLiteral("不使用缓存"));
        addQtLabel("No line selected",
                   traditional ? QStringLiteral("未選取字幕行") : QStringLiteral("未选中字幕行"));
        addQtLabel("No matching shortcuts",
                   traditional ? QStringLiteral("沒有相符的快捷鍵") : QStringLiteral("没有匹配的快捷键"));
        addQtLabel("No word wrapping, both \\n and \\N break",
                   traditional ? QStringLiteral("停用自動換行，\\n 和 \\N 均可強制換行") : QStringLiteral("禁用自动换行，\\n 和 \\N 均可强制换行"));
        addQtLabel("Not available in Qt",
                   traditional ? QStringLiteral("Qt 介面暫不支援") : QStringLiteral("Qt 界面暂不支持"));
        addQtLabel("Old", QStringLiteral("原色"));
        addQtLabel("Open Fold",
                   traditional ? QStringLiteral("展開摺疊") : QStringLiteral("展开折叠"));
        addQtLabel("Original script",
                   traditional ? QStringLiteral("原作腳本") : QStringLiteral("原作脚本"));
        addQtLabel("Panic",
                   traditional ? QStringLiteral("緊急錯誤") : QStringLiteral("紧急错误"));
        addQtLabel("Path separator",
                   traditional ? QStringLiteral("路徑分隔符") : QStringLiteral("路径分隔符"));
        addQtLabel("Pause",
                   traditional ? QStringLiteral("暫停") : QStringLiteral("暂停"));
        addQtLabel("Play Line",
                   traditional ? QStringLiteral("播放目前字幕行") : QStringLiteral("播放当前字幕行"));
        addQtLabel("Press a key combination",
                   traditional ? QStringLiteral("請按下組合鍵") : QStringLiteral("请按下组合键"));
        addQtLabel("Previous frame",
                   traditional ? QStringLiteral("上一影格") : QStringLiteral("上一帧"));
        addQtLabel("Provider",
                   traditional ? QStringLiteral("提供程式") : QStringLiteral("提供程序"));
        addQtLabel("Quiet",
                   traditional ? QStringLiteral("靜默") : QStringLiteral("静默"));
        addQtLabel("R", QStringLiteral("右"));
        addQtLabel("RAM cache",
                   traditional ? QStringLiteral("記憶體快取") : QStringLiteral("内存缓存"));
        addQtLabel("Real color space",
                   traditional ? QStringLiteral("實際色彩空間") : QStringLiteral("实际色彩空间"));
        addQtLabel("Recent colors",
                   traditional ? QStringLiteral("最近使用的色彩") : QStringLiteral("最近使用的颜色"));
        addQtLabel("Recently used files",
                   traditional ? QStringLiteral("最近使用的檔案") : QStringLiteral("最近使用的文件"));
        addQtLabel("Rectangular clip", QStringLiteral("矩形裁剪"));
        addQtLabel("Redo", QStringLiteral("重做"));
        addQtLabel("Regex",
                   traditional ? QStringLiteral("正規表示式") : QStringLiteral("正则表达式"));
        addQtLabel("Remove shortcut",
                   traditional ? QStringLiteral("移除快捷鍵") : QStringLiteral("移除快捷键"));
        addQtLabel("Replace All",
                   traditional ? QStringLiteral("全部取代") : QStringLiteral("全部替换"));
        addQtLabel("Replace override tags with",
                   traditional ? QStringLiteral("將覆寫標籤取代為") : QStringLiteral("将覆写标签替换为"));
        addQtLabel("Reset Video Pan",
                   traditional ? QStringLiteral("重設視訊平移") : QStringLiteral("重置视频平移"));
        addQtLabel("Restore default shortcuts?",
                   traditional ? QStringLiteral("還原預設快捷鍵？") : QStringLiteral("恢复默认快捷键？"));
        addQtLabel("Resulting duration",
                   traditional ? QStringLiteral("產生視訊時長") : QStringLiteral("生成视频时长"));
        addQtLabel("Retry Save",
                   traditional ? QStringLiteral("重試儲存") : QStringLiteral("重试保存"));
        addQtLabel("Rotate subtitles around Z axis",
                   traditional ? QStringLiteral("繞 Z 軸旋轉字幕") : QStringLiteral("绕 Z 轴旋转字幕"));
        addQtLabel("Rotate subtitles on the X and Y axes",
                   traditional ? QStringLiteral("繞 X 軸與 Y 軸旋轉字幕") : QStringLiteral("绕 X 轴和 Y 轴旋转字幕"));
        addQtLabel("Save PNG snapshot (only subtitles)",
                   traditional ? QStringLiteral("儲存 PNG 擷圖（僅字幕）") : QStringLiteral("保存 PNG 截图（仅字幕）"));
        addQtLabel("Save Subtitles with Charset...",
                   traditional ? QStringLiteral("儲存字幕並指定編碼…") : QStringLiteral("保存字幕并指定编码…"));
        addQtLabel("Save Subtitles with Charset",
                   traditional ? QStringLiteral("儲存字幕並指定編碼") : QStringLiteral("保存字幕并指定编码"));
        addQtLabel("Open Subtitles with Charset",
                   traditional ? QStringLiteral("開啟字幕並指定編碼") : QStringLiteral("打开字幕并指定编码"));
        addQtLabel("Choose character encoding:",
                   traditional ? QStringLiteral("選擇字元編碼：") : QStringLiteral("选择字符编码："));
        addQtLabel("Save as SubRip (.srt)?",
                   traditional ? QStringLiteral("另存為 SubRip (.srt)？") : QStringLiteral("另存为 SubRip (.srt)？"));
        addQtLabel("This script uses ASS styles, attachments, or override tags that cannot be represented in SubRip (.srt) and will be lost on save. Save anyway?",
                   traditional ? QStringLiteral("此腳本包含 SubRip (.srt) 無法表示的 ASS 樣式、附件或覆寫標籤，儲存時將會遺失。確定仍要儲存嗎？")
                               : QStringLiteral("此脚本包含 SubRip (.srt) 无法表示的 ASS 样式、附件或覆写标签，保存时将会丢失。确定仍要保存吗？"));
        addQtLabel("Scale border and shadow together with script/render resolution.",
                   traditional ? QStringLiteral("隨腳本與算圖解析度的比例縮放邊框和陰影。") : QStringLiteral("随脚本与渲染分辨率的比例缩放边框和阴影。"));
        addQtLabel("Scale subtitles",
                   traditional ? QStringLiteral("縮放字幕") : QStringLiteral("缩放字幕"));
        addQtLabel("Search shortcuts",
                   traditional ? QStringLiteral("搜尋快捷鍵") : QStringLiteral("搜索快捷键"));
        addQtLabel("Select Audio Track...",
                   traditional ? QStringLiteral("選擇音軌…") : QStringLiteral("选择音轨…"));
        addQtLabel("Select Audio Track",
                   traditional ? QStringLiteral("選擇音軌") : QStringLiteral("选择音轨"));
        addQtLabel("Select Subtitle Track",
                   traditional ? QStringLiteral("選擇字幕軌道") : QStringLiteral("选择字幕轨道"));
        addQtLabel("Select Video Track",
                   traditional ? QStringLiteral("選擇視訊軌道") : QStringLiteral("选择视频轨道"));
        addQtLabel("Multiple subtitle tracks detected, please choose the one you wish to load:",
                   traditional ? QStringLiteral("偵測到多個字幕軌道，請選擇要載入的軌道：") : QStringLiteral("检测到多个字幕轨道，请选择要加载的轨道："));
        addQtLabel("selected",
                   traditional ? QStringLiteral("已選") : QStringLiteral("已选"));
        addQtLabel("Shift+Enter adds \\n",
                   traditional ? QStringLiteral("Shift+Enter 插入 \\n") : QStringLiteral("Shift+Enter 插入 \\n"));
        addQtLabel("Skip over whitespace",
                   traditional ? QStringLiteral("略過空白") : QStringLiteral("跳过空白"));
        addQtLabel("Smart wrapping, bottom line is wider",
                   traditional ? QStringLiteral("智慧換行，下行較寬") : QStringLiteral("智能换行，下行较宽"));
        addQtLabel("Smart wrapping, top line is wider",
                   traditional ? QStringLiteral("智慧換行，上行較寬") : QStringLiteral("智能换行，上行较宽"));
        addQtLabel("Snap KF",
                   traditional ? QStringLiteral("吸附至關鍵影格") : QStringLiteral("吸附到关键帧"));
        addQtLabel("Spec",
                   traditional ? QStringLiteral("頻譜") : QStringLiteral("频谱"));
        addQtLabel("Standard tool",
                   traditional ? QStringLiteral("標準工具") : QStringLiteral("标准工具"));
        addQtLabel("Start and End",
                   traditional ? QStringLiteral("開始與結束") : QStringLiteral("开始和结束"));
        addQtLabel("Styling Assistant",
                   traditional ? QStringLiteral("樣式助手") : QStringLiteral("样式助手"));
        addQtLabel("Subtitle Edit Box",
                   traditional ? QStringLiteral("字幕編輯框") : QStringLiteral("字幕编辑框"));
        addQtLabel("Subtitle Grid",
                   traditional ? QStringLiteral("字幕欄") : QStringLiteral("字幕栏"));
        addQtLabel("Subtitle grid font face",
                   traditional ? QStringLiteral("字幕欄字型") : QStringLiteral("字幕网格字体"));
        addQtLabel("Subtitle grid font size",
                   traditional ? QStringLiteral("字幕欄字號") : QStringLiteral("字幕网格字号"));
        addQtLabel("Suggestions",
                   traditional ? QStringLiteral("建議") : QStringLiteral("建议"));
        addQtLabel("Sync", QStringLiteral("同步"));
        addQtLabel("Synch point",
                   traditional ? QStringLiteral("同步點") : QStringLiteral("同步点"));
        addQtLabel("System default",
                   traditional ? QStringLiteral("系統預設") : QStringLiteral("系统默认"));
        addQtLabel("The document or selection has changed.",
                   traditional ? QStringLiteral("文件或選區已變更。") : QStringLiteral("文档或选区已变更。"));
        addQtLabel("Time fields",
                   traditional ? QStringLiteral("時間欄位") : QStringLiteral("时间字段"));
        addQtLabel("Timecodes",
                   traditional ? QStringLiteral("時間碼") : QStringLiteral("时间码"));
        addQtLabel("Title",
                   traditional ? QStringLiteral("標題") : QStringLiteral("标题"));
        addQtLabel("Top center",
                   traditional ? QStringLiteral("頂部置中") : QStringLiteral("顶部居中"));
        addQtLabel("Top left",
                   traditional ? QStringLiteral("頂部靠左") : QStringLiteral("顶部靠左"));
        addQtLabel("Top right",
                   traditional ? QStringLiteral("頂部靠右") : QStringLiteral("顶部靠右"));
        addQtLabel("Trace",
                   traditional ? QStringLiteral("追蹤") : QStringLiteral("跟踪"));
        addQtLabel("Translation Assistant",
                   traditional ? QStringLiteral("翻譯助手") : QStringLiteral("翻译助手"));
        addQtLabel("Unassigned",
                   traditional ? QStringLiteral("未指定") : QStringLiteral("未分配"));
        addQtLabel("Undo",
                   traditional ? QStringLiteral("復原") : QStringLiteral("撤销"));
        addQtLabel("Update details",
                   traditional ? QStringLiteral("更新詳情") : QStringLiteral("更新详情"));
        addQtLabel("Updated by", QStringLiteral("更新者"));
        addQtLabel("Use Dummy Audio",
                   traditional ? QStringLiteral("使用虛擬音訊") : QStringLiteral("使用虚拟音频"));
        addQtLabel("V", QStringLiteral("垂直"));
        addQtLabel("Verbose",
                   traditional ? QStringLiteral("詳細") : QStringLiteral("详细"));
        addQtLabel("Video",
                   traditional ? QStringLiteral("視訊") : QStringLiteral("视频"));
        addQtLabel("Video (FFmpegSource)",
                   traditional ? QStringLiteral("視訊（FFmpegSource）") : QStringLiteral("视频（FFmpegSource）"));
        addQtLabel("Video display size",
                   traditional ? QStringLiteral("視訊顯示尺寸") : QStringLiteral("视频显示尺寸"));
        addQtLabel("Video preview",
                   traditional ? QStringLiteral("視訊預覽") : QStringLiteral("视频预览"));
        addQtLabel("Video resolution",
                   traditional ? QStringLiteral("視訊解析度") : QStringLiteral("视频分辨率"));
        addQtLabel("Volume", QStringLiteral("音量"));
        addQtLabel("Warning", QStringLiteral("警告"));
        addQtLabel("Wave", QStringLiteral("波形"));
        addQtLabel("Wrap Style",
                   traditional ? QStringLiteral("換行方式") : QStringLiteral("换行方式"));
        addQtLabel("Timing",
                   traditional ? QStringLiteral("計時") : QStringLiteral("时间"));
        addQtLabel("View",
                   traditional ? QStringLiteral("檢視") : QStringLiteral("视图"));
        addQtLabel("Stripped Text",
                   traditional ? QStringLiteral("去除標籤的文字") : QStringLiteral("去除标签的文本"));
        addQtLabel("Create new Fold",
                   traditional ? QStringLiteral("新建摺疊") : QStringLiteral("新建折叠"));
        addQtLabel("Toggle Folds",
                   traditional ? QStringLiteral("切換摺疊") : QStringLiteral("切换折叠"));
        addQtLabel("Clear Folds",
                   traditional ? QStringLiteral("清除摺疊") : QStringLiteral("清除折叠"));
        addQtLabel("Open all Folds",
                   traditional ? QStringLiteral("展開所有摺疊") : QStringLiteral("展开所有折叠"));
        addQtLabel("Close all Folds",
                   traditional ? QStringLiteral("收起所有摺疊") : QStringLiteral("收起所有折叠"));
        addQtLabel("Clear all Folds",
                   traditional ? QStringLiteral("清除所有摺疊") : QStringLiteral("清除所有折叠"));
        addQtLabel("OK",
                   traditional ? QStringLiteral("確定") : QStringLiteral("确定"));
        addQtLabel("Apply",
                   traditional ? QStringLiteral("套用") : QStringLiteral("应用"));
        addQtLabel("Open subtitle file",
                   traditional ? QStringLiteral("開啟字幕檔") : QStringLiteral("打开字幕文件"));
        addQtLabel("Save subtitle file as",
                   traditional ? QStringLiteral("字幕檔另存新檔") : QStringLiteral("字幕文件另存为"));
        addQtLabel("Open video file",
                   traditional ? QStringLiteral("開啟視訊檔") : QStringLiteral("打开视频文件"));
        addQtLabel("Open audio file",
                   traditional ? QStringLiteral("開啟音訊檔") : QStringLiteral("打开音频文件"));
        addQtLabel("Open timecodes file",
                   traditional ? QStringLiteral("開啟時間碼檔案") : QStringLiteral("打开时间码文件"));
        addQtLabel("Save timecodes file",
                   traditional ? QStringLiteral("儲存時間碼檔案") : QStringLiteral("保存时间码文件"));
        addQtLabel("Open keyframes file",
                   traditional ? QStringLiteral("開啟關鍵影格檔案") : QStringLiteral("打开关键帧文件"));
        addQtLabel("Save keyframes file",
                   traditional ? QStringLiteral("儲存關鍵影格檔案") : QStringLiteral("保存关键帧文件"));
        addQtLabel("Save audio clip",
                   traditional ? QStringLiteral("儲存音訊片段") : QStringLiteral("保存音频片段"));
        addQtLabel("Select File",
                   traditional ? QStringLiteral("選擇檔案") : QStringLiteral("选择文件"));
        addQtLabel("Add Automation script",
                   traditional ? QStringLiteral("新增自動化腳本") : QStringLiteral("添加自动化脚本"));
        addQtLabel("Export subtitles file",
                   traditional ? QStringLiteral("匯出字幕檔") : QStringLiteral("导出字幕文件"));
        addQtLabel("Choose Graphics to Attach",
                   traditional ? QStringLiteral("選擇要附加的圖形") : QStringLiteral("选择要附加的图形"));
        addQtLabel("Choose Fonts to Attach",
                   traditional ? QStringLiteral("選擇要附加的字體") : QStringLiteral("选择要附加的字体"));
        addQtLabel("Select folder to save fonts on",
                   traditional ? QStringLiteral("選擇儲存字體的資料夾") : QStringLiteral("选择保存字体的文件夹"));
        addQtLabel("Select archive file name",
                   traditional ? QStringLiteral("選擇壓縮檔名稱") : QStringLiteral("选择压缩文件名"));
        addQtLabel("Subtitle files",
                   traditional ? QStringLiteral("字幕檔案") : QStringLiteral("字幕文件"));
        addQtLabel("ASS subtitles",
                   traditional ? QStringLiteral("ASS 字幕") : QStringLiteral("ASS 字幕"));
        addQtLabel("SRT subtitles",
                   traditional ? QStringLiteral("SRT 字幕") : QStringLiteral("SRT 字幕"));
        addQtLabel("Matroska subtitles", QStringLiteral("Matroska 字幕"));
        addQtLabel("Video files",
                   traditional ? QStringLiteral("視訊檔案") : QStringLiteral("视频文件"));
        addQtLabel("Audio/Video files",
                   traditional ? QStringLiteral("音訊或視訊檔案") : QStringLiteral("音频或视频文件"));
        addQtLabel("Timecodes files",
                   traditional ? QStringLiteral("時間碼檔案") : QStringLiteral("时间码文件"));
        addQtLabel("Keyframe files",
                   traditional ? QStringLiteral("關鍵影格檔案") : QStringLiteral("关键帧文件"));
        addQtLabel("WAV audio",
                   traditional ? QStringLiteral("WAV 音訊") : QStringLiteral("WAV 音频"));
        addQtLabel("Lua scripts",
                   traditional ? QStringLiteral("Lua 腳本") : QStringLiteral("Lua 脚本"));
        addQtLabel("All Files",
                   traditional ? QStringLiteral("所有檔案") : QStringLiteral("所有文件"));
        addQtLabel("Matched %1 line(s); selected %2 line(s)",
                   traditional ? QStringLiteral("符合 %1 行；已選取 %2 行") : QStringLiteral("匹配 %1 行；已选中 %2 行"));
        addQtLabel("Attach Fonts",
                   traditional ? QStringLiteral("附加字體") : QStringLiteral("附加字体"));
        addQtLabel("Encoded size",
                   traditional ? QStringLiteral("編碼後大小") : QStringLiteral("编码后大小"));
        addQtLabel("No attachments",
                   traditional ? QStringLiteral("無附件") : QStringLiteral("无附件"));
        addQtLabel("bytes",
                   traditional ? QStringLiteral("位元組") : QStringLiteral("字节"));
        addQtLabel("Extract Attachment",
                   traditional ? QStringLiteral("擷取附件") : QStringLiteral("提取附件"));
        addQtLabel("Extract Attachments to Folder",
                   traditional ? QStringLiteral("擷取附件至資料夾") : QStringLiteral("提取附件到文件夹"));
        addQtLabel("Copy Log",
                   traditional ? QStringLiteral("複製日誌") : QStringLiteral("复制日志"));
        addQtLabel("Collecting fonts...",
                   traditional ? QStringLiteral("正在收集字體…") : QStringLiteral("正在收集字体…"));
        addQtLabel("Font collection failed",
                   traditional ? QStringLiteral("字體收集失敗") : QStringLiteral("字体收集失败"));
        addQtLabel("Font files found: %1; missing: %2",
                   traditional ? QStringLiteral("找到 %1 個字體檔案；缺少 %2 項") : QStringLiteral("找到 %1 个字体文件；缺失 %2 项"));
        addQtLabel("Zip Archives (*.zip)",
                   traditional ? QStringLiteral("ZIP 壓縮檔案 (*.zip)") : QStringLiteral("ZIP 压缩文件 (*.zip)"));
        addQtLabel("Working...",
                   traditional ? QStringLiteral("處理中…") : QStringLiteral("处理中…"));
        addQtLabel("The resolution of the loaded video and the resolution specified for the subtitles don't match.",
                   traditional ? QStringLiteral("載入的視訊解析度與字幕指定的腳本解析度不一致。") : QStringLiteral("加载的视频分辨率与字幕指定的脚本分辨率不一致。"));
        addQtLabel("Video resolution:",
                   traditional ? QStringLiteral("視訊解析度：") : QStringLiteral("视频分辨率："));
        addQtLabel("Script resolution:",
                   traditional ? QStringLiteral("腳本解析度：") : QStringLiteral("脚本分辨率："));
        addQtLabel("Set to video resolution",
                   traditional ? QStringLiteral("設為視訊解析度") : QStringLiteral("设为视频分辨率"));
        addQtLabel("Resample script (stretch to new aspect ratio)",
                   traditional ? QStringLiteral("重設腳本解析度（拉伸至新長寬比）") : QStringLiteral("重设脚本分辨率（拉伸到新宽高比）"));
        addQtLabel("Resample script",
                   traditional ? QStringLiteral("重設腳本解析度") : QStringLiteral("重设脚本分辨率"));
        addQtLabel("Resample script (add borders)",
                   traditional ? QStringLiteral("重設腳本解析度（新增黑邊）") : QStringLiteral("重设脚本分辨率（添加黑边）"));
        addQtLabel("Resample script (remove borders)",
                   traditional ? QStringLiteral("重設腳本解析度（裁切黑邊）") : QStringLiteral("重设脚本分辨率（裁剪黑边）"));
        addQtLabel("Align to Video by Key Point...",
                   traditional ? QStringLiteral("依關鍵點對齊至影片...") : QStringLiteral("按关键点对齐到视频..."));
        addQtLabel("Align subtitle to video by key point",
                   traditional ? QStringLiteral("依關鍵點將字幕對齊至影片") : QStringLiteral("按关键点将字幕对齐到视频"));
        addQtLabel("Aligning subtitle to video...",
                   traditional ? QStringLiteral("正在將字幕對齊至影片…") : QStringLiteral("正在将字幕对齐到视频…"));
        addQtLabel("Could not decode the video frame.",
                   traditional ? QStringLiteral("無法解碼影片影格。") : QStringLiteral("无法解码视频帧。"));
        addQtLabel("Selected position and color are not within tolerance!",
                   traditional ? QStringLiteral("所選位置的像素色彩超出容差。") : QStringLiteral("所选位置的像素颜色超出容差。"));
        addQtLabel("Color",
                   traditional ? QStringLiteral("色彩") : QStringLiteral("颜色"));
        addQtLabel("Tolerance", QStringLiteral("容差"));
        // Dynamic Undo / Redo commit descriptions.
        addQtLabel("Set line timing",
                   traditional ? QStringLiteral("設定行時間") : QStringLiteral("设置行时间"));
        addQtLabel("Align to video by key point",
                   traditional ? QStringLiteral("依關鍵點對齊至視訊") : QStringLiteral("按关键点对齐到视频"));
        addQtLabel("Duplicate line",
                   traditional ? QStringLiteral("重複行") : QStringLiteral("重复行"));
        addQtLabel("Duplicate lines",
                   traditional ? QStringLiteral("重複行") : QStringLiteral("重复行"));
        addQtLabel("Insert line", QStringLiteral("插入行"));
        addQtLabel("Insert line before",
                   traditional ? QStringLiteral("在目前行前插入") : QStringLiteral("在当前行前插入"));
        addQtLabel("Insert line after",
                   traditional ? QStringLiteral("在目前行後插入") : QStringLiteral("在当前行后插入"));
        addQtLabel("Join lines",
                   traditional ? QStringLiteral("合併行") : QStringLiteral("合并行"));
        addQtLabel("Make times continuous",
                   traditional ? QStringLiteral("使時間連續") : QStringLiteral("使时间连续"));
        addQtLabel("Move lines",
                   traditional ? QStringLiteral("移動行") : QStringLiteral("移动行"));
        addQtLabel("Paste lines",
                   traditional ? QStringLiteral("貼上行") : QStringLiteral("粘贴行"));
        addQtLabel("Shift to current frame",
                   traditional ? QStringLiteral("平移至目前影格") : QStringLiteral("平移到当前帧"));
        addQtLabel("Snap to video",
                   traditional ? QStringLiteral("吸附至視訊") : QStringLiteral("吸附到视频"));
        addQtLabel("Sort lines", QStringLiteral("排序行"));
        addQtLabel("Sort selected lines",
                   traditional ? QStringLiteral("排序所選行") : QStringLiteral("排序所选行"));
        addQtLabel("Split lines", QStringLiteral("分割行"));
        addQtLabel("Swap lines",
                   traditional ? QStringLiteral("互換行") : QStringLiteral("互换行"));
        addQtLabel("Edit text",
                   traditional ? QStringLiteral("編輯文字") : QStringLiteral("编辑文本"));
        addQtLabel("Edit start time",
                   traditional ? QStringLiteral("編輯開始時間") : QStringLiteral("编辑开始时间"));
        addQtLabel("Edit end time",
                   traditional ? QStringLiteral("編輯結束時間") : QStringLiteral("编辑结束时间"));
        addQtLabel("Edit duration",
                   traditional ? QStringLiteral("編輯持續時間") : QStringLiteral("编辑持续时间"));
        addQtLabel("Toggle comment",
                   traditional ? QStringLiteral("切換註解") : QStringLiteral("切换注释"));
        addQtLabel("Edit layer",
                   traditional ? QStringLiteral("編輯圖層") : QStringLiteral("编辑图层"));
        addQtLabel("Edit actor",
                   traditional ? QStringLiteral("編輯說話人") : QStringLiteral("编辑说话人"));
        addQtLabel("Edit effect",
                   traditional ? QStringLiteral("編輯特效") : QStringLiteral("编辑特效"));
        addQtLabel("Edit left margin",
                   traditional ? QStringLiteral("編輯左邊距") : QStringLiteral("编辑左边距"));
        addQtLabel("Edit right margin",
                   traditional ? QStringLiteral("編輯右邊距") : QStringLiteral("编辑右边距"));
        addQtLabel("Edit vertical margin",
                   traditional ? QStringLiteral("編輯垂直邊距") : QStringLiteral("编辑垂直边距"));
        addQtLabel("toggle bold",
                   traditional ? QStringLiteral("切換粗體") : QStringLiteral("切换粗体"));
        addQtLabel("toggle italic",
                   traditional ? QStringLiteral("切換斜體") : QStringLiteral("切换斜体"));
        addQtLabel("toggle underline",
                   traditional ? QStringLiteral("切換底線") : QStringLiteral("切换下划线"));
        addQtLabel("toggle strikeout",
                   traditional ? QStringLiteral("切換刪除線") : QStringLiteral("切换删除线"));
        addQtLabel("Delete styles",
                   traditional ? QStringLiteral("刪除樣式") : QStringLiteral("删除样式"));
        addQtLabel("Sort styles",
                   traditional ? QStringLiteral("排序樣式") : QStringLiteral("排序样式"));
        addQtLabel("Copy styles",
                   traditional ? QStringLiteral("複製樣式") : QStringLiteral("复制样式"));
        addQtLabel("Import styles",
                   traditional ? QStringLiteral("匯入樣式") : QStringLiteral("导入样式"));
        addQtLabel("Rename style",
                   traditional ? QStringLiteral("重新命名樣式") : QStringLiteral("重命名样式"));
        addQtLabel("attach",
                   traditional ? QStringLiteral("附加檔案") : QStringLiteral("附加文件"));
        addQtLabel("delete attachment",
                   traditional ? QStringLiteral("刪除附件") : QStringLiteral("删除附件"));
        addQtLabel("paste over",
                   traditional ? QStringLiteral("選擇性貼上") : QStringLiteral("选择性粘贴"));
        addQtLabel("set script resolution from video",
                   traditional ? QStringLiteral("將腳本解析度設為視訊解析度") : QStringLiteral("将脚本分辨率设为视频分辨率"));
        addQtLabel("set layout resolution from video",
                   traditional ? QStringLiteral("將版面解析度設為視訊解析度") : QStringLiteral("将布局分辨率设为视频分辨率"));
        addQtLabel("set layout resolution",
                   traditional ? QStringLiteral("設定版面解析度") : QStringLiteral("设置布局分辨率"));
        addQtLabel("position subtitle",
                   traditional ? QStringLiteral("定位字幕") : QStringLiteral("定位字幕"));
        addQtLabel("move subtitle",
                   traditional ? QStringLiteral("移動字幕") : QStringLiteral("移动字幕"));
        addQtLabel("move rotation origin",
                   traditional ? QStringLiteral("移動旋轉原點") : QStringLiteral("移动旋转原点"));
        addQtLabel("rotate subtitle",
                   traditional ? QStringLiteral("旋轉字幕") : QStringLiteral("旋转字幕"));
        addQtLabel("rotate subtitle on X/Y",
                   traditional ? QStringLiteral("沿 X/Y 軸旋轉字幕") : QStringLiteral("沿 X/Y 轴旋转字幕"));
        addQtLabel("scale subtitle",
                   traditional ? QStringLiteral("縮放字幕") : QStringLiteral("缩放字幕"));
        addQtLabel("set rectangular clip",
                   traditional ? QStringLiteral("設定矩形裁剪") : QStringLiteral("设置矩形裁剪"));
        addQtLabel("edit vector clip",
                   traditional ? QStringLiteral("編輯向量裁剪") : QStringLiteral("编辑矢量裁剪"));
        addQtLabel("insert control point",
                   traditional ? QStringLiteral("插入控制點") : QStringLiteral("插入控制点"));
        addQtLabel("delete control point",
                   traditional ? QStringLiteral("刪除控制點") : QStringLiteral("删除控制点"));
        addQtLabel("convert control point",
                   traditional ? QStringLiteral("轉換控制點") : QStringLiteral("转换控制点"));
        addQtLabel("draw vector clip",
                   traditional ? QStringLiteral("繪製向量裁剪") : QStringLiteral("绘制矢量裁剪"));
        addQtLabel("apply perspective",
                   traditional ? QStringLiteral("套用透視") : QStringLiteral("应用透视"));
        addQtLabel("clear vector clip",
                   traditional ? QStringLiteral("清除向量裁剪") : QStringLiteral("清除矢量裁剪"));
        addQtLabel("invert vector clip",
                   traditional ? QStringLiteral("反轉向量裁剪") : QStringLiteral("反转矢量裁剪"));
        addQtLabel("un-invert vector clip",
                   traditional ? QStringLiteral("取消反轉向量裁剪") : QStringLiteral("取消反转矢量裁剪"));
        addQtLabel("Unsaved Changes", traditional ? QStringLiteral("未儲存的變更") : QStringLiteral("未保存的更改"));
        addQtLabel("The current subtitle file has unsaved changes.\nDo you want to save them before continuing?",
                   traditional ? QStringLiteral("目前字幕檔有未儲存的變更。\n是否先儲存變更再繼續？")
                               : QStringLiteral("当前字幕文件有未保存的更改。\n是否先保存更改再继续？"));
        addQtLabel("Save", traditional ? QStringLiteral("儲存") : QStringLiteral("保存"));
        addQtLabel("Discard", traditional ? QStringLiteral("放棄") : QStringLiteral("放弃"));
        addQtLabel("Cancel", QStringLiteral("取消"));
        addQtLabel("New storage", traditional ? QStringLiteral("新增樣式庫") : QStringLiteral("新建样式库"));
        addQtLabel("Delete storage", traditional ? QStringLiteral("刪除樣式庫") : QStringLiteral("删除样式库"));
        addQtLabel("Storage name cannot be empty", traditional ? QStringLiteral("樣式庫名稱不能留空") : QStringLiteral("样式库名称不能为空"));
        addQtLabel("Could not delete the style storage", traditional ? QStringLiteral("無法刪除樣式庫") : QStringLiteral("无法删除样式库"));
        addQtLabel("Could not save the style storage", traditional ? QStringLiteral("無法儲存樣式庫") : QStringLiteral("无法保存样式库"));
        addQtLabel("Delete storage \u201c%1\u201d?", traditional ? QStringLiteral("刪除樣式庫「%1」？") : QStringLiteral("删除样式库“%1”？"));
        addQtLabel("Delete the selected styles?", traditional ? QStringLiteral("刪除所選的樣式？") : QStringLiteral("删除所选样式？"));
        addQtLabel("A style named \u201c%1\u201d already exists. Overwrite it?", traditional ? QStringLiteral("樣式「%1」已存在。要覆寫嗎？") : QStringLiteral("样式“%1”已存在。要覆盖吗？"));
        addQtLabel("Skip", traditional ? QStringLiteral("跳過") : QStringLiteral("跳过"));
        addQtLabel("Overwrite", traditional ? QStringLiteral("覆寫") : QStringLiteral("覆盖"));
        addQtLabel("Sort", traditional ? QStringLiteral("排序") : QStringLiteral("排序"));
        addQtLabel("Import styles...", traditional ? QStringLiteral("匯入樣式...") : QStringLiteral("导入样式..."));
        addQtLabel("Copy to current script", traditional ? QStringLiteral("複製到目前腳本") : QStringLiteral("复制到当前脚本"));
        addQtLabel("Copy to storage", traditional ? QStringLiteral("複製到樣式庫") : QStringLiteral("复制到样式库"));
        addQtLabel("Storage", traditional ? QStringLiteral("樣式庫") : QStringLiteral("样式库"));
        addQtLabel("Current Script", traditional ? QStringLiteral("目前腳本") : QStringLiteral("当前脚本"));
        addQtLabel("No recovery files found.", traditional ? QStringLiteral("找不到復原檔案。") : QStringLiteral("未找到恢复文件。"));
        addQtLabel("Recovery files open as editable copies. Use Save As to keep your changes.", traditional ? QStringLiteral("復原檔案會以可編輯的副本開啟。請使用另存新檔儲存變更。") : QStringLiteral("恢复文件以可编辑的副本打开。请使用另存为保存更改。"));
        addQtLabel("Style names cannot contain commas or line breaks", traditional ? QStringLiteral("樣式名稱不能包含逗號或換行") : QStringLiteral("样式名称不能包含逗号或换行"));
        addQtLabel("Style name cannot be empty", traditional ? QStringLiteral("樣式名稱不能留空") : QStringLiteral("样式名称不能为空"));
        addQtLabel("A style with this name already exists", traditional ? QStringLiteral("已有同名樣式") : QStringLiteral("已有同名样式"));
        addQtLabel("%1 [ORIGINAL BACKUP]", traditional ? QStringLiteral("%1 [原始備份]") : QStringLiteral("%1 [原件备份]"));
        addQtLabel("%1 [RECOVERED]", traditional ? QStringLiteral("%1 [已復原]") : QStringLiteral("%1 [已恢复]"));
        addQtLabel("Border", traditional ? QStringLiteral("邊框") : QStringLiteral("边框"));
        addQtLabel("Outline width", traditional ? QStringLiteral("描邊寬度") : QStringLiteral("描边宽度"));
        addQtLabel("Shadow depth", traditional ? QStringLiteral("陰影深度") : QStringLiteral("阴影深度"));
        addQtLabel("Outline + Shadow", traditional ? QStringLiteral("描邊和陰影") : QStringLiteral("描边和阴影"));
        addQtLabel("Opaque Box", traditional ? QStringLiteral("不透明方框") : QStringLiteral("不透明方框"));
        addQtLabel("Preview Text", traditional ? QStringLiteral("預覽文字") : QStringLiteral("预览文字"));
        addQtLabel("Catalog", traditional ? QStringLiteral("選擇樣式庫") : QStringLiteral("选择样式库"));
        addQtLabel("Show Toolbar", traditional ? QStringLiteral("顯示工具列") : QStringLiteral("显示工具栏"));
        addQtLabel("Hide Toolbar", traditional ? QStringLiteral("隱藏工具列") : QStringLiteral("隐藏工具栏"));
        addQtLabel("Show main toolbar", traditional ? QStringLiteral("顯示主工具列") : QStringLiteral("显示主工具栏"));
        addQtLabel("Toolbar Icon Size", traditional ? QStringLiteral("工具列圖示大小") : QStringLiteral("工具栏图标大小"));
        addQtLabel("Main toolbar", traditional ? QStringLiteral("主工具列") : QStringLiteral("主工具栏"));
        addQtLabel("New subtitles", traditional ? QStringLiteral("新增字幕") : QStringLiteral("新建字幕"));
        addQtLabel("Open a subtitles file", traditional ? QStringLiteral("開啟字幕檔") : QStringLiteral("打开字幕文件"));
        addQtLabel("Save the current subtitles", traditional ? QStringLiteral("儲存目前字幕") : QStringLiteral("保存当前字幕"));
        addQtLabel("Jump to frame or time", traditional ? QStringLiteral("跳至影格或時間") : QStringLiteral("跳转到指定帧或时间"));
        addQtLabel("Zoom video in", traditional ? QStringLiteral("放大視訊") : QStringLiteral("放大视频"));
        addQtLabel("Zoom video out", traditional ? QStringLiteral("縮小視訊") : QStringLiteral("缩小视频"));
        addQtLabel("Jump the video to the start frame of current subtitle", traditional ? QStringLiteral("將視訊跳至目前字幕的起始影格") : QStringLiteral("将视频跳转到当前字幕的起始帧"));
        addQtLabel("Jump the video to the end frame of current subtitle", traditional ? QStringLiteral("將視訊跳至目前字幕的結束影格") : QStringLiteral("将视频跳转到当前字幕的结束帧"));
        addQtLabel("Set start of selected subtitles to current video frame", traditional ? QStringLiteral("將所選字幕的開始時間設為目前視訊影格") : QStringLiteral("将所选字幕的开始时间设为当前视频帧"));
        addQtLabel("Set end of selected subtitles to current video frame", traditional ? QStringLiteral("將所選字幕的結束時間設為目前視訊影格") : QStringLiteral("将所选字幕的结束时间设为当前视频帧"));
        addQtLabel("Select all dialogue lines that are visible on the current video frame", traditional ? QStringLiteral("選取目前視訊影格上所有可見的字幕行") : QStringLiteral("选中当前视频帧上所有可见的字幕行"));
        addQtLabel("Set start and end of subtitles to the keyframes around current video frame", traditional ? QStringLiteral("將字幕起止時間吸附至目前視訊影格前後的關鍵影格") : QStringLiteral("将字幕起止时间吸附到当前视频帧前后的关键帧"));
        addQtLabel("Shift selection so that the active line starts at current frame", traditional ? QStringLiteral("平移所選字幕使作用中行從目前影格開始") : QStringLiteral("平移所选字幕使活动行从当前帧开始"));
        addQtLabel("Align subtitle to video by key points", traditional ? QStringLiteral("依關鍵點將字幕對齊至影片") : QStringLiteral("按关键点将字幕对齐到视频"));
        addQtLabel("Open the styles manager", traditional ? QStringLiteral("開啟樣式管理器") : QStringLiteral("打开样式管理器"));
        addQtLabel("Open script properties window", traditional ? QStringLiteral("開啟腳本屬性視窗") : QStringLiteral("打开脚本属性窗口"));
        addQtLabel("Open the attachment manager dialog", traditional ? QStringLiteral("開啟附件管理器對話方塊") : QStringLiteral("打开附件管理器对话框"));
        addQtLabel("Open fonts collector", traditional ? QStringLiteral("開啟字體收集器") : QStringLiteral("打开字体收集器"));
        addQtLabel("Open automation manager. Ctrl: Rescan autoload folder. Ctrl+Shift: Rescan autoload folder and reload all automation scripts",
                   traditional ? QStringLiteral("開啟自動化管理器。Ctrl：重新掃描自動載入資料夾。Ctrl+Shift：重新掃描自動載入資料夾並重新載入所有自動化腳本")
                               : QStringLiteral("打开自动化管理器。Ctrl：重新扫描自动加载目录。Ctrl+Shift：重新扫描自动加载目录并重新加载所有自动化脚本"));
        addQtLabel("Shift subtitles by time or frames", traditional ? QStringLiteral("依時間或影格平移字幕") : QStringLiteral("按时间或帧平移字幕"));
        addQtLabel("Open styling assistant", traditional ? QStringLiteral("開啟樣式助手") : QStringLiteral("打开样式助手"));
        addQtLabel("Open translation assistant", traditional ? QStringLiteral("開啟翻譯助手") : QStringLiteral("打开翻译助手"));
        addQtLabel("Resample subtitles to maintain their current appearance at a different script resolution",
                   traditional ? QStringLiteral("重設字幕解析度以在不同腳本解析度下保持原有外觀")
                               : QStringLiteral("重设字幕分辨率以在不同脚本分辨率下保持原有外观"));
        addQtLabel("Post-process the subtitle timing to add lead-ins and lead-outs, snap timing to scene changes, etc.",
                   traditional ? QStringLiteral("對字幕時間進行後處理以新增前後延時、吸附至鏡頭切換等")
                               : QStringLiteral("对字幕时间进行后处理以添加前后延时、吸附到镜头切换等"));
        addQtLabel("Open spell checker", traditional ? QStringLiteral("開啟拼寫檢查器") : QStringLiteral("打开拼写检查器"));
        addQtLabel("Configure Aegisub", traditional ? QStringLiteral("設定 Aegisub") : QStringLiteral("配置 Aegisub"));
        addQtLabel("Cycle through tag hiding modes", traditional ? QStringLiteral("循環切換標籤隱藏模式") : QStringLiteral("循环切换标签隐藏模式"));
        addQtLabel("Minimize", QStringLiteral("最小化"));
        addQtLabel("Maximize", QStringLiteral("最大化"));
        addQtLabel("Restore", traditional ? QStringLiteral("還原") : QStringLiteral("还原"));
        addQtLabel("Close", traditional ? QStringLiteral("關閉") : QStringLiteral("关闭"));
        addQtLabel("Drop files to open", traditional ? QStringLiteral("拖放檔案以開啟") : QStringLiteral("拖放文件以打开"));
        addQtLabel("Select Font", traditional ? QStringLiteral("選擇字型") : QStringLiteral("选择字体"));
        addQtLabel("Font Size", traditional ? QStringLiteral("字型大小") : QStringLiteral("字体大小"));
        addQtLabel("As Karaoke", traditional ? QStringLiteral("視為卡拉OK") : QStringLiteral("视为卡拉OK"));
        addQtLabel("Recombine Lines", traditional ? QStringLiteral("重組行") : QStringLiteral("重组行"));
        addQtLabel("Toggle Bold", traditional ? QStringLiteral("粗體") : QStringLiteral("加粗"));
        addQtLabel("Toggle Italics", traditional ? QStringLiteral("斜體") : QStringLiteral("斜体"));
        addQtLabel("Toggle Underline", traditional ? QStringLiteral("底線") : QStringLiteral("下划线"));
        addQtLabel("Toggle Strikeout", traditional ? QStringLiteral("刪除線") : QStringLiteral("删除线"));
        addQtLabel("Font Face", traditional ? QStringLiteral("字型") : QStringLiteral("字体"));
        addQtLabel("Primary Color", traditional ? QStringLiteral("主要色彩") : QStringLiteral("主要颜色"));
        addQtLabel("Secondary Color", traditional ? QStringLiteral("次要色彩") : QStringLiteral("次要颜色"));
        addQtLabel("Outline Color", traditional ? QStringLiteral("邊框色彩") : QStringLiteral("边框颜色"));
        addQtLabel("Shadow Color", traditional ? QStringLiteral("陰影色彩") : QStringLiteral("阴影颜色"));
        addQtLabel("Top", traditional ? QStringLiteral("上邊距") : QStringLiteral("上边距"));
        addQtLabel("Bottom", traditional ? QStringLiteral("下邊距") : QStringLiteral("下边距"));
        addQtLabel("Invalid resolution or margin offset.",
                   traditional ? QStringLiteral("無效的解析度或邊距偏移。") : QStringLiteral("无效的分辨率或边距偏移。"));
        addQtLabel("Invalid input framerate.",
                   traditional ? QStringLiteral("無效的輸入影格率。") : QStringLiteral("无效的输入帧率。"));
        addQtLabel("Invalid output framerate.",
                   traditional ? QStringLiteral("無效的輸出影格率。") : QStringLiteral("无效的输出帧率。"));
        addQtLabel("No variable framerate timecodes are loaded.",
                   traditional ? QStringLiteral("未載入可變影格率時間碼。") : QStringLiteral("未加载可变帧率时间码。"));
        addQtLabel("Open the Kanji timer copier",
                   traditional ? QStringLiteral("打開漢字計時器") : QStringLiteral("打开汉字计时器"));
        addQtLabel("Select style...",
                   traditional ? QStringLiteral("選擇樣式…") : QStringLiteral("选择样式…"));
        addQtLabel("Press Start! to begin matching.",
                   traditional ? QStringLiteral("點擊「開始！」開始配對。") : QStringLiteral("点击“开始！”开始配对。"));
        addQtLabel("Queued lines:",
                   traditional ? QStringLiteral("待提交行數：") : QStringLiteral("待提交行数："));
        addQtLabel("No matching line pairs found.",
                   traditional ? QStringLiteral("未找到可配對的字幕行。") : QStringLiteral("未找到可配对的字幕行。"));
        addQtLabel("No more matching lines.",
                   traditional ? QStringLiteral("沒有更多可配對的字幕行。") : QStringLiteral("没有更多可配对的字幕行。"));
        addQtLabel("Text",
                   traditional ? QStringLiteral("文字") : QStringLiteral("文本"));
        addQtLabel("Source: ",
                   traditional ? QStringLiteral("來源：") : QStringLiteral("源："));
        addQtLabel("Dest: ",
                   traditional ? QStringLiteral("目標：") : QStringLiteral("目标："));
        // Stage 41: Experimental AI Auto-Timing.
        addQtLabel("AI Auto-Timing (Experimental)...",
                   traditional ? QStringLiteral("AI 自動打軸（實驗性）...") : QStringLiteral("AI 自动打轴（实验性）..."));
        addQtLabel("AI Auto-Timing (Experimental)",
                   traditional ? QStringLiteral("AI 自動打軸（實驗性）") : QStringLiteral("AI 自动打轴（实验性）"));
        addQtLabel("AI Auto-Timing",
                   traditional ? QStringLiteral("AI 自動打軸") : QStringLiteral("AI 自动打轴"));
        addQtLabel("Experimental",
                   traditional ? QStringLiteral("實驗性") : QStringLiteral("实验性"));
        addQtLabel("Open AI Auto-Timing (Experimental)",
                   traditional ? QStringLiteral("開啟 AI 自動打軸（實驗性）") : QStringLiteral("打开 AI 自动打轴（实验性）"));
        addQtLabel("Cloud / Compatible API",
                   traditional ? QStringLiteral("雲端 / 相容 API") : QStringLiteral("云端 / 兼容 API"));
        addQtLabel("Local CLI Engine",
                   traditional ? QStringLiteral("本機 CLI 引擎") : QStringLiteral("本地 CLI 引擎"));
        addQtLabel("Load an audio or video file first to enable AI Auto-Timing.",
                   traditional ? QStringLiteral("請先載入音訊或視訊檔案以啟用 AI 自動打軸。") : QStringLiteral("请先加载音频或视频文件以启用 AI 自动打轴。"));
        addQtLabel("No audio loaded",
                   traditional ? QStringLiteral("未載入音訊") : QStringLiteral("未加载音频"));
        addQtLabel("No valid selection",
                   traditional ? QStringLiteral("無有效選區") : QStringLiteral("无有效选区"));
        addQtLabel("Base URL",
                   traditional ? QStringLiteral("介面網址 (Base URL)") : QStringLiteral("接口地址 (Base URL)"));
        addQtLabel("API Key",
                   traditional ? QStringLiteral("API 金鑰") : QStringLiteral("API 密钥"));
        addQtLabel("Show",
                   traditional ? QStringLiteral("顯示") : QStringLiteral("显示"));
        addQtLabel("Hide",
                   traditional ? QStringLiteral("隱藏") : QStringLiteral("隐藏"));
        addQtLabel("Save API key (Windows DPAPI encrypted)",
                   traditional ? QStringLiteral("儲存 API 金鑰（Windows DPAPI 加密）") : QStringLiteral("保存 API 密钥（Windows DPAPI 加密）"));
        addQtLabel("Session-only by default; saved keys are encrypted with Windows DPAPI.",
                   traditional ? QStringLiteral("預設僅於目前工作階段保留；勾選儲存後將使用 Windows DPAPI 加密儲存。") : QStringLiteral("默认仅在当前会话保留；勾选保存后将使用 Windows DPAPI 加密存储。"));
        addQtLabel("Model", QStringLiteral("模型"));
        addQtLabel("Prompt",
                   traditional ? QStringLiteral("提示詞") : QStringLiteral("提示词"));
        addQtLabel("Optional context or glossary hint",
                   traditional ? QStringLiteral("可選上下文或術語表提示") : QStringLiteral("可选上下文或术语表提示"));
        addQtLabel("CLI Preset",
                   traditional ? QStringLiteral("CLI 預設") : QStringLiteral("CLI 预设"));
        addQtLabel("whisper.cpp (whisper-cli)", QStringLiteral("whisper.cpp (whisper-cli)"));
        addQtLabel("Custom CLI",
                   traditional ? QStringLiteral("自訂 CLI") : QStringLiteral("自定义 CLI"));
        addQtLabel("Executable",
                   traditional ? QStringLiteral("可執行檔") : QStringLiteral("可执行文件"));
        addQtLabel("Browse...",
                   traditional ? QStringLiteral("瀏覽...") : QStringLiteral("浏览..."));
        addQtLabel("Model File",
                   traditional ? QStringLiteral("模型檔案") : QStringLiteral("模型文件"));
        addQtLabel("Extra Arguments",
                   traditional ? QStringLiteral("額外參數") : QStringLiteral("附加参数"));
        addQtLabel("Arguments Template",
                   traditional ? QStringLiteral("參數範本") : QStringLiteral("参数模板"));
        addQtLabel("Placeholders: {audio}, {model}, {lang}, {out_json}, {out_srt}, {out_dir}",
                   traditional ? QStringLiteral("可用預留位置：{audio}, {model}, {lang}, {out_json}, {out_srt}, {out_dir}") : QStringLiteral("可用占位符：{audio}, {model}, {lang}, {out_json}, {out_srt}, {out_dir}"));
        addQtLabel("Show Log",
                   traditional ? QStringLiteral("顯示日誌") : QStringLiteral("显示日志"));
        addQtLabel("Hide Log",
                   traditional ? QStringLiteral("隱藏日誌") : QStringLiteral("隐藏日志"));
        addQtLabel("Process Log",
                   traditional ? QStringLiteral("行程日誌") : QStringLiteral("进程日志"));
        addQtLabel("Clear Log",
                   traditional ? QStringLiteral("清除日誌") : QStringLiteral("清空日志"));
        addQtLabel("Select ASR Executable",
                   traditional ? QStringLiteral("選擇 ASR 可執行檔") : QStringLiteral("选择 ASR 可执行文件"));
        addQtLabel("Select ASR Model",
                   traditional ? QStringLiteral("選擇 ASR 模型檔案") : QStringLiteral("选择 ASR 模型文件"));
        addQtLabel("Executable files",
                   traditional ? QStringLiteral("可執行檔") : QStringLiteral("可执行文件"));
        addQtLabel("Model files",
                   traditional ? QStringLiteral("模型檔案") : QStringLiteral("模型文件"));
        addQtLabel("Audio Range",
                   traditional ? QStringLiteral("音訊範圍") : QStringLiteral("音频范围"));
        addQtLabel("Full Audio",
                   traditional ? QStringLiteral("全部音訊") : QStringLiteral("全部音频"));
        addQtLabel("Selection",
                   traditional ? QStringLiteral("目前選區") : QStringLiteral("当前选区"));
        addQtLabel("Language",
                   traditional ? QStringLiteral("語言") : QStringLiteral("语言"));
        addQtLabel("Write Mode",
                   traditional ? QStringLiteral("寫入方式") : QStringLiteral("写入方式"));
        addQtLabel("Append to script",
                   traditional ? QStringLiteral("附加至腳本末尾") : QStringLiteral("追加到脚本末尾"));
        addQtLabel("Insert after active line",
                   traditional ? QStringLiteral("插入至目前行之後") : QStringLiteral("插入到当前行之后"));
        addQtLabel("Replace selection",
                   traditional ? QStringLiteral("取代選取行") : QStringLiteral("替换选中行"));
        addQtLabel("Target Style",
                   traditional ? QStringLiteral("目標樣式") : QStringLiteral("目标样式"));
        addQtLabel("Start Recognition",
                   traditional ? QStringLiteral("開始辨識") : QStringLiteral("开始识别"));
        addQtLabel("Exporting audio...",
                   traditional ? QStringLiteral("正在匯出音訊…") : QStringLiteral("正在导出音频…"));
        addQtLabel("Starting recognition...",
                   traditional ? QStringLiteral("正在啟動辨識…") : QStringLiteral("正在启动识别…"));
        addQtLabel("Uploading audio...",
                   traditional ? QStringLiteral("正在上傳音訊…") : QStringLiteral("正在上传音频…"));
        addQtLabel("Waiting for transcription...",
                   traditional ? QStringLiteral("正在等待轉錄結果…") : QStringLiteral("正在等待转写结果…"));
        addQtLabel("Running local ASR engine...",
                   traditional ? QStringLiteral("正在執行本機 ASR 引擎…") : QStringLiteral("正在运行本地 ASR 引擎…"));
        addQtLabel("Recognizing speech...",
                   traditional ? QStringLiteral("正在辨識語音…") : QStringLiteral("正在识别语音…"));
        addQtLabel("Cancelling...",
                   traditional ? QStringLiteral("正在取消…") : QStringLiteral("正在取消…"));
        addQtLabel("Cancelled.",
                   traditional ? QStringLiteral("已取消。") : QStringLiteral("已取消。"));
        addQtLabel("Recognized %1 line(s) in %2 s.",
                   traditional ? QStringLiteral("已辨識 %1 行，耗時 %2 秒。") : QStringLiteral("已识别 %1 行，耗时 %2 秒。"));
        addQtLabel("No speech segments were recognized.",
                   traditional ? QStringLiteral("未辨識到有效語音片段。") : QStringLiteral("未识别到有效语音片段。"));
        addQtLabel("Failed to write recognized lines to subtitle script.",
                   traditional ? QStringLiteral("無法將辨識結果寫入字幕腳本。") : QStringLiteral("无法将识别结果写入字幕脚本。"));
        addQtLabel("No audio is loaded.",
                   traditional ? QStringLiteral("未載入音訊。") : QStringLiteral("未加载音频。"));
        addQtLabel("The loaded audio stream is empty.",
                   traditional ? QStringLiteral("目前音訊串流為空。") : QStringLiteral("当前音频流为空。"));
        addQtLabel("Selected audio range is empty.",
                   traditional ? QStringLiteral("所選音訊範圍為空。") : QStringLiteral("所选音频范围为空。"));
        addQtLabel("Selected audio range contains no samples.",
                   traditional ? QStringLiteral("所選音訊範圍不包含任何取樣。") : QStringLiteral("所选音频范围不包含任何采样。"));
        addQtLabel("Audio is still decoding. Please wait until decoding finishes.",
                   traditional ? QStringLiteral("音訊仍在解碼中，請等待解碼完成後重試。") : QStringLiteral("音频仍在解码中，请等待解码完成后重试。"));
        addQtLabel("Failed to create temporary directory for ASR audio export.",
                   traditional ? QStringLiteral("無法建立用於匯出 ASR 音訊的暫存目錄。") : QStringLiteral("无法创建用于导出 ASR 音频的临时目录。"));
        addQtLabel("Failed to write temporary WAV file: %1",
                   traditional ? QStringLiteral("寫入暫存 WAV 檔案失敗：%1") : QStringLiteral("写入临时 WAV 文件失败：%1"));
        addQtLabel("Failed to read decoded audio samples.",
                   traditional ? QStringLiteral("讀取已解碼的音訊取樣失敗。") : QStringLiteral("读取已解码的音频采样失败。"));
        addQtLabel("Failed to finalize WAV header: %1",
                   traditional ? QStringLiteral("寫入 WAV 檔頭失敗：%1") : QStringLiteral("写入 WAV 文件头失败：%1"));
        addQtLabel("Input WAV file does not exist or cannot be read.",
                   traditional ? QStringLiteral("輸入 WAV 檔案不存在或無法讀取。") : QStringLiteral("输入 WAV 文件不存在或无法读取。"));
        addQtLabel("Invalid API Base URL. Please enter an http:// or https:// URL.",
                   traditional ? QStringLiteral("無效的 API 網址，請輸入 http:// 或 https:// URL。") : QStringLiteral("无效的 API 地址，请输入 http:// 或 https:// URL。"));
        addQtLabel("Please enter a model name.",
                   traditional ? QStringLiteral("請輸入模型名稱。") : QStringLiteral("请输入模型名称。"));
        addQtLabel("Failed to read WAV file: %1",
                   traditional ? QStringLiteral("讀取 WAV 檔案失敗：%1") : QStringLiteral("读取 WAV 文件失败：%1"));
        addQtLabel("ASR HTTP error: %1",
                   traditional ? QStringLiteral("ASR HTTP 錯誤：%1") : QStringLiteral("ASR HTTP 错误：%1"));
        addQtLabel("ASR network error: %1",
                   traditional ? QStringLiteral("ASR 網路錯誤：%1") : QStringLiteral("ASR 网络错误：%1"));
        addQtLabel("Failed to parse ASR response: %1",
                   traditional ? QStringLiteral("解析 ASR 回應失敗：%1") : QStringLiteral("解析 ASR 响应失败：%1"));
        addQtLabel("Failed to create temporary directory for ASR CLI output.",
                   traditional ? QStringLiteral("無法建立用於 ASR CLI 輸出的暫存目錄。") : QStringLiteral("无法创建用于 ASR CLI 输出的临时目录。"));
        addQtLabel("ASR executable not found: %1",
                   traditional ? QStringLiteral("找不到 ASR 可執行檔：%1") : QStringLiteral("未找到 ASR 可执行文件：%1"));
        addQtLabel("Whisper model file not found: %1",
                   traditional ? QStringLiteral("找不到 Whisper 模型檔案：%1") : QStringLiteral("未找到 Whisper 模型文件：%1"));
        addQtLabel("Failed to start ASR process: %1",
                   traditional ? QStringLiteral("啟動 ASR 行程失敗：%1") : QStringLiteral("启动 ASR 进程失败：%1"));
        addQtLabel("ASR process crashed or exited abnormally (%1)",
                   traditional ? QStringLiteral("ASR 行程當機或異常結束（%1）") : QStringLiteral("ASR 进程崩溃或异常退出（%1）"));
        addQtLabel("ASR process exited with code %1",
                   traditional ? QStringLiteral("ASR 行程已結束，結束代碼 %1") : QStringLiteral("ASR 进程退出，返回码 %1"));
        addQtLabel("Failed to parse ASR CLI output: %1",
                   traditional ? QStringLiteral("解析 ASR CLI 輸出失敗：%1") : QStringLiteral("解析 ASR CLI 输出失败：%1"));
        // Stage 42: Audio vertical zoom / spectrum intensity & link toggle.
        addQtLabel("Vertical zoom",
                   traditional ? QStringLiteral("垂直縮放 / 頻譜強度") : QStringLiteral("垂直缩放 / 频谱强度"));
        addQtLabel("Audio Volume",
                   traditional ? QStringLiteral("音訊音量") : QStringLiteral("音频音量"));
        addQtLabel("Link vertical zoom and volume sliders",
                   traditional ? QStringLiteral("聯動垂直縮放與音量滑塊") : QStringLiteral("联动垂直缩放与音量滑块"));
    }
    catalog = std::move(next);
    return true;
}

void TranslationService::activate(const QStringList &codes) {
    for (const auto &code : codes) {
        if (!load(code, catalog_))
            continue;
        language_ = code;
        return;
    }
}

QString TranslationService::t(const QString &msgid) const {
    // Register every use in a live QML binding, including nested JS calls,
    // with the engine's translation dependency. C++ callers still use t().
    if (engine_)
        engine_->markCurrentFunctionAsTranslationBinding();
    const auto key = msgid.toUtf8();
    if (const auto exact = catalog_.exact.constFind(key); exact != catalog_.exact.cend())
        return *exact;
    if (const auto plain = catalog_.withoutMnemonics.constFind(key); plain != catalog_.withoutMnemonics.cend())
        return *plain;
    return msgid;
}

void TranslationService::clearError() {
    if (error_.isEmpty())
        return;
    error_.clear();
    emit errorChanged();
}

bool TranslationService::fail(const QString &error) {
    if (error_ != error) {
        error_ = error;
        emit errorChanged();
    }
    return false;
}

bool TranslationService::setLanguage(const QString &code) {
    if (forced())
        return fail(t(QStringLiteral("Language is set by AEGISUB_QT_LANGUAGE.")));

    QString nextLanguage = code;
    Catalog nextCatalog;
    if (code.isEmpty()) {
        for (const auto &candidate : systemCandidates()) {
            if (load(candidate, nextCatalog)) {
                nextLanguage = candidate;
                break;
            }
        }
    } else if (!load(code, nextCatalog)) {
        return fail(t(QStringLiteral("Could not load the selected language catalog.")));
    }

    if (!config::opt)
        return fail(t(QStringLiteral("The shared configuration is unavailable.")));
    QString saveError;
    try {
        auto *option = OPT_SET(languageOption);
        const auto previous = option->GetString();
        if (const auto requested = code.toStdString(); requested != previous) {
            option->SetString(requested);
            if (!aegisub_qt::FlushOptions(&saveError)) {
                option->SetString(previous);
                return fail(saveError.isEmpty() ? t(QStringLiteral("Could not write the configuration file.")) : saveError);
            }
        }
    } catch (const agi::Exception &e) {
        return fail(QString::fromStdString(e.GetMessage()));
    } catch (const std::exception &e) {
        return fail(QString::fromUtf8(e.what()));
    } catch (...) {
        return fail(t(QStringLiteral("Could not write the configuration file.")));
    }

    const bool preferenceChanged = preference_ != code;
    const bool languageChanged = language_ != nextLanguage || catalog_ != nextCatalog;
    preference_ = code;
    language_ = nextLanguage;
    catalog_ = std::move(nextCatalog);
    clearError();
    if (preferenceChanged)
        emit this->preferenceChanged();
    if (languageChanged)
        emit this->languageChanged();
    return true;
}
