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
    if (code == simplifiedChinese) {
        // Labels used by the Qt windows and their option and tool lists.
        addQtLabel("  decimal (e.g. 2.35)", QStringLiteral("  小数（例如 2.35）"));
        addQtLabel("  fractional (e.g. 16:9)", QStringLiteral("  比例（例如 16:9）"));
        addQtLabel("  specific resolution (e.g. 853x480)", QStringLiteral("  指定分辨率（例如 853×480）"));
        addQtLabel("(Dummy video)", QStringLiteral("（虚拟视频）"));
        addQtLabel("Accent color", QStringLiteral("强调色"));
        addQtLabel("Add File...", QStringLiteral("添加文件…"));
        addQtLabel("Add shortcut", QStringLiteral("添加快捷键"));
        addQtLabel("Advanced (FFMS2)", QStringLiteral("高级（FFMS2）"));
        addQtLabel("All contexts", QStringLiteral("全部作用域"));
        addQtLabel("Alpha", QStringLiteral("不透明度"));
        addQtLabel("Always", QStringLiteral("总是"));
        addQtLabel("Animate subtitle position", QStringLiteral("设置字幕移动"));
        addQtLabel("Appearance", QStringLiteral("外观"));
        addQtLabel("Apply 3D perspective", QStringLiteral("应用三维透视"));
        addQtLabel("Aspect ratio", QStringLiteral("宽高比"));
        addQtLabel("ASS transparency", QStringLiteral("ASS 透明度"));
        addQtLabel("Audio", QStringLiteral("音频"));
        addQtLabel("Audio (FFmpegSource)", QStringLiteral("音频（FFmpegSource）"));
        addQtLabel("Audio labels", QStringLiteral("音频标签"));
        addQtLabel("Audio waveform", QStringLiteral("音频波形"));
        addQtLabel("Automatic subtitle resolution", QStringLiteral("自动设置字幕分辨率"));
        addQtLabel("Autosave path", QStringLiteral("自动保存路径"));
        addQtLabel("Backup path", QStringLiteral("备份路径"));
        addQtLabel("bez", QStringLiteral("贝塞尔"));
        addQtLabel("Bias", QStringLiteral("偏向"));
        addQtLabel("Bottom center", QStringLiteral("底部居中"));
        addQtLabel("Bottom left", QStringLiteral("底部靠左"));
        addQtLabel("Bottom right", QStringLiteral("底部靠右"));
        addQtLabel("Built-in", QStringLiteral("内置"));
        addQtLabel("Case sensitive", QStringLiteral("区分大小写"));
        addQtLabel("Change shortcut", QStringLiteral("更改快捷键"));
        addQtLabel("Characters in longest line", QStringLiteral("最长行的字符数"));
        addQtLabel("chars", QStringLiteral("字符"));
        addQtLabel("Clear rectangular clip", QStringLiteral("清除矩形裁剪"));
        addQtLabel("clear", QStringLiteral("清除"));
        addQtLabel("Close Fold", QStringLiteral("收起折叠"));
        addQtLabel("Color space", QStringLiteral("色彩空间"));
        addQtLabel("Configure...", QStringLiteral("配置…"));
        addQtLabel("Conflict", QStringLiteral("冲突"));
        addQtLabel("Context", QStringLiteral("作用域"));
        addQtLabel("conv", QStringLiteral("转换"));
        addQtLabel("Copied to clipboard", QStringLiteral("已复制到剪贴板"));
        addQtLabel("Copy image to Clipboard (only subtitles)", QStringLiteral("复制图像到剪贴板（仅字幕）"));
        addQtLabel("Copy style", QStringLiteral("复制样式"));
        addQtLabel("Could not change shortcut", QStringLiteral("无法更改快捷键"));
        addQtLabel("Could not restore default shortcuts", QStringLiteral("无法恢复默认快捷键"));
        addQtLabel("Could not save preferences", QStringLiteral("无法保存偏好设置"));
        addQtLabel("Could not start shortcut recording", QStringLiteral("无法开始录制快捷键"));
        addQtLabel("CPS error threshold", QStringLiteral("每秒字符数错误阈值"));
        addQtLabel("CPS warning threshold", QStringLiteral("每秒字符数警告阈值"));
        addQtLabel("Custom color", QStringLiteral("自定义颜色"));
        addQtLabel("Custom override", QStringLiteral("使用自定义颜色"));
        addQtLabel("Custom shortcuts for commands available in Qt will be replaced.", QStringLiteral("Qt 支持的命令所使用的自定义快捷键将被替换。"));
        addQtLabel("Dark mode", QStringLiteral("深色模式"));
        addQtLabel("Dark Mode", QStringLiteral("深色模式"));
        addQtLabel("Debug", QStringLiteral("调试"));
        addQtLabel("Default subtitle height", QStringLiteral("默认字幕高度"));
        addQtLabel("Default subtitle width", QStringLiteral("默认字幕宽度"));
        addQtLabel("del", QStringLiteral("删除"));
        addQtLabel("Delete style", QStringLiteral("删除样式"));
        addQtLabel("Destination Height", QStringLiteral("目标高度"));
        addQtLabel("Destination Width", QStringLiteral("目标宽度"));
        addQtLabel("Dismiss error", QStringLiteral("关闭错误提示"));
        addQtLabel("Display size", QStringLiteral("显示尺寸"));
        addQtLabel("drag", QStringLiteral("拖动"));
        addQtLabel("Dump ASS", QStringLiteral("导出 ASS 调试信息"));
        addQtLabel("Duration (frames)", QStringLiteral("时长（帧）"));
        addQtLabel("Duration", QStringLiteral("时长"));
        addQtLabel("Edit box font face", QStringLiteral("编辑框字体"));
        addQtLabel("Edit box font size", QStringLiteral("编辑框字号"));
        addQtLabel("Edit style", QStringLiteral("编辑样式"));
        addQtLabel("Edit Style", QStringLiteral("编辑样式"));
        addQtLabel("Editing", QStringLiteral("编辑"));
        addQtLabel("Enable Medusa timing hotkeys", QStringLiteral("启用 Medusa 时间轴快捷键"));
        addQtLabel("End-of-line word wrapping, only \\N breaks", QStringLiteral("在行尾自动换行，仅以 \\N 强制换行"));
        addQtLabel("Enter aspect ratio in either:", QStringLiteral("可用以下格式输入宽高比："));
        addQtLabel("Fatal", QStringLiteral("致命错误"));
        addQtLabel("Field", QStringLiteral("字段"));
        addQtLabel("Fields", QStringLiteral("字段"));
        addQtLabel("File name", QStringLiteral("文件名"));
        addQtLabel("Find & Replace", QStringLiteral("查找和替换"));
        addQtLabel("Find Prev", QStringLiteral("查找上一个"));
        addQtLabel("Fit", QStringLiteral("适应窗口"));
        addQtLabel("Follow Monet theme", QStringLiteral("跟随 Monet 主题"));
        addQtLabel("Follow Playhead", QStringLiteral("跟随播放位置"));
        addQtLabel("Font Files", QStringLiteral("字体文件"));
        addQtLabel("Frame or H:MM:SS.CC", QStringLiteral("帧号或 H:MM:SS.CC"));
        addQtLabel("Frame rate (fps)", QStringLiteral("帧率（帧/秒）"));
        addQtLabel("Frame rate", QStringLiteral("帧率"));
        addQtLabel("Frames", QStringLiteral("帧"));
        addQtLabel("From Video", QStringLiteral("从视频读取"));
        addQtLabel("Graphic Files", QStringLiteral("图像文件"));
        addQtLabel("Hard Disk (not available)", QStringLiteral("硬盘缓存（本版不可用）"));
        addQtLabel("Hex", QStringLiteral("十六进制"));
        addQtLabel("Import", QStringLiteral("导入"));
        addQtLabel("In selection", QStringLiteral("在选区内"));
        addQtLabel("Info", QStringLiteral("信息"));
        addQtLabel("ins", QStringLiteral("插入"));
        addQtLabel("Invalid frame or timecode", QStringLiteral("帧号或时间码无效"));
        addQtLabel("Invalid resolution.", QStringLiteral("分辨率无效。"));
        addQtLabel("Jump", QStringLiteral("跳转"));
        addQtLabel("Karaoke", QStringLiteral("卡拉 OK"));
        addQtLabel("Keyframes file", QStringLiteral("关键帧文件"));
        addQtLabel("Keyframes", QStringLiteral("关键帧"));
        addQtLabel("Language is set by AEGISUB_QT_LANGUAGE.", QStringLiteral("语言由 AEGISUB_QT_LANGUAGE 设置。"));
        addQtLabel("Layout", QStringLiteral("布局"));
        addQtLabel("line", QStringLiteral("直线"));
        addQtLabel("lines", QStringLiteral("行"));
        addQtLabel("Load Linked Files?", QStringLiteral("加载关联文件？"));
        addQtLabel("Log Window", QStringLiteral("日志窗口"));
        addQtLabel("Middle center", QStringLiteral("中央"));
        addQtLabel("Middle left", QStringLiteral("中部靠左"));
        addQtLabel("Middle right", QStringLiteral("中部靠右"));
        addQtLabel("Move subtitles", QStringLiteral("移动字幕"));
        addQtLabel("New style", QStringLiteral("新建样式"));
        addQtLabel("Next frame", QStringLiteral("下一帧"));
        addQtLabel("No cache", QStringLiteral("不使用缓存"));
        addQtLabel("No line selected", QStringLiteral("未选中字幕行"));
        addQtLabel("No matching shortcuts", QStringLiteral("没有匹配的快捷键"));
        addQtLabel("No word wrapping, both \\n and \\N break", QStringLiteral("禁用自动换行，\\n 和 \\N 均可强制换行"));
        addQtLabel("Not available in Qt", QStringLiteral("Qt 界面暂不支持"));
        addQtLabel("Old", QStringLiteral("原色"));
        addQtLabel("Open Fold", QStringLiteral("展开折叠"));
        addQtLabel("Original script", QStringLiteral("原作脚本"));
        addQtLabel("Panic", QStringLiteral("紧急错误"));
        addQtLabel("Path separator", QStringLiteral("路径分隔符"));
        addQtLabel("Pause", QStringLiteral("暂停"));
        addQtLabel("Play Line", QStringLiteral("播放当前字幕行"));
        addQtLabel("Press a key combination", QStringLiteral("请按下组合键"));
        addQtLabel("Previous frame", QStringLiteral("上一帧"));
        addQtLabel("Provider", QStringLiteral("提供程序"));
        addQtLabel("Quiet", QStringLiteral("静默"));
        addQtLabel("R", QStringLiteral("右"));
        addQtLabel("RAM cache", QStringLiteral("内存缓存"));
        addQtLabel("Real color space", QStringLiteral("实际色彩空间"));
        addQtLabel("Recent colors", QStringLiteral("最近使用的颜色"));
        addQtLabel("Recently used files", QStringLiteral("最近使用的文件"));
        addQtLabel("Rectangular clip", QStringLiteral("矩形裁剪"));
        addQtLabel("Redo", QStringLiteral("重做"));
        addQtLabel("Regex", QStringLiteral("正则表达式"));
        addQtLabel("Remove shortcut", QStringLiteral("移除快捷键"));
        addQtLabel("Replace All", QStringLiteral("全部替换"));
        addQtLabel("Replace override tags with", QStringLiteral("将覆写标签替换为"));
        addQtLabel("Reset Video Pan", QStringLiteral("重置视频平移"));
        addQtLabel("Restore default shortcuts?", QStringLiteral("恢复默认快捷键？"));
        addQtLabel("Resulting duration", QStringLiteral("生成视频时长"));
        addQtLabel("Retry Save", QStringLiteral("重试保存"));
        addQtLabel("Rotate subtitles around Z axis", QStringLiteral("绕 Z 轴旋转字幕"));
        addQtLabel("Rotate subtitles on the X and Y axes", QStringLiteral("绕 X 轴和 Y 轴旋转字幕"));
        addQtLabel("Save PNG snapshot (only subtitles)", QStringLiteral("保存 PNG 截图（仅字幕）"));
        addQtLabel("Scale border and shadow together with script/render resolution.", QStringLiteral("随脚本与渲染分辨率的比例缩放边框和阴影。"));
        addQtLabel("Scale subtitles", QStringLiteral("缩放字幕"));
        addQtLabel("Search shortcuts", QStringLiteral("搜索快捷键"));
        addQtLabel("Select Audio Track...", QStringLiteral("选择音轨…"));
        addQtLabel("Select Audio Track", QStringLiteral("选择音轨"));
        addQtLabel("Select Video Track", QStringLiteral("选择视频轨道"));
        addQtLabel("selected", QStringLiteral("已选"));
        addQtLabel("Shift+Enter adds \\n", QStringLiteral("Shift+Enter 插入 \\n"));
        addQtLabel("Skip over whitespace", QStringLiteral("跳过空白"));
        addQtLabel("Smart wrapping, bottom line is wider", QStringLiteral("智能换行，下行较宽"));
        addQtLabel("Smart wrapping, top line is wider", QStringLiteral("智能换行，上行较宽"));
        addQtLabel("Snap KF", QStringLiteral("吸附到关键帧"));
        addQtLabel("Spec", QStringLiteral("频谱"));
        addQtLabel("Standard tool", QStringLiteral("标准工具"));
        addQtLabel("Start and End", QStringLiteral("开始和结束"));
        addQtLabel("Styling Assistant", QStringLiteral("样式助手"));
        addQtLabel("Subtitle Edit Box", QStringLiteral("字幕编辑框"));
        addQtLabel("Subtitle Grid", QStringLiteral("字幕栏"));
        addQtLabel("Subtitle grid font face", QStringLiteral("字幕网格字体"));
        addQtLabel("Subtitle grid font size", QStringLiteral("字幕网格字号"));
        addQtLabel("Suggestions", QStringLiteral("建议"));
        addQtLabel("Sync", QStringLiteral("同步"));
        addQtLabel("Synch point", QStringLiteral("同步点"));
        addQtLabel("System default", QStringLiteral("系统默认"));
        addQtLabel("The document or selection has changed.", QStringLiteral("文档或选区已变更。"));
        addQtLabel("Time fields", QStringLiteral("时间字段"));
        addQtLabel("Timecodes", QStringLiteral("时间码"));
        addQtLabel("Title", QStringLiteral("标题"));
        addQtLabel("Top center", QStringLiteral("顶部居中"));
        addQtLabel("Top left", QStringLiteral("顶部靠左"));
        addQtLabel("Top right", QStringLiteral("顶部靠右"));
        addQtLabel("Trace", QStringLiteral("跟踪"));
        addQtLabel("Translation Assistant", QStringLiteral("翻译助手"));
        addQtLabel("Unassigned", QStringLiteral("未分配"));
        addQtLabel("Undo", QStringLiteral("撤销"));
        addQtLabel("Update details", QStringLiteral("更新详情"));
        addQtLabel("Updated by", QStringLiteral("更新者"));
        addQtLabel("Use Dummy Audio", QStringLiteral("使用虚拟音频"));
        addQtLabel("V", QStringLiteral("垂直"));
        addQtLabel("Verbose", QStringLiteral("详细"));
        addQtLabel("Video", QStringLiteral("视频"));
        addQtLabel("Video (FFmpegSource)", QStringLiteral("视频（FFmpegSource）"));
        addQtLabel("Video display size", QStringLiteral("视频显示尺寸"));
        addQtLabel("Video preview", QStringLiteral("视频预览"));
        addQtLabel("Video resolution", QStringLiteral("视频分辨率"));
        addQtLabel("Volume", QStringLiteral("音量"));
        addQtLabel("Warning", QStringLiteral("警告"));
        addQtLabel("Wave", QStringLiteral("波形"));
        addQtLabel("Wrap Style", QStringLiteral("换行方式"));
        addQtLabel("Timing", QStringLiteral("时间"));
        addQtLabel("View", QStringLiteral("视图"));
        addQtLabel("Stripped Text", QStringLiteral("去除标签的文本"));
        addQtLabel("Create new Fold", QStringLiteral("新建折叠"));
        addQtLabel("Toggle Folds", QStringLiteral("切换折叠"));
        addQtLabel("Clear Folds", QStringLiteral("清除折叠"));
        addQtLabel("Open all Folds", QStringLiteral("展开所有折叠"));
        addQtLabel("Close all Folds", QStringLiteral("收起所有折叠"));
        addQtLabel("Clear all Folds", QStringLiteral("清除所有折叠"));
        addQtLabel("OK", QStringLiteral("确定"));
        addQtLabel("Apply", QStringLiteral("应用"));
        addQtLabel("Open subtitle file", QStringLiteral("打开字幕文件"));
        addQtLabel("Save subtitle file as", QStringLiteral("字幕文件另存为"));
        addQtLabel("Open video file", QStringLiteral("打开视频文件"));
        addQtLabel("Open audio file", QStringLiteral("打开音频文件"));
        addQtLabel("Open timecodes file", QStringLiteral("打开时间码文件"));
        addQtLabel("Save timecodes file", QStringLiteral("保存时间码文件"));
        addQtLabel("Open keyframes file", QStringLiteral("打开关键帧文件"));
        addQtLabel("Save keyframes file", QStringLiteral("保存关键帧文件"));
        addQtLabel("Save audio clip", QStringLiteral("保存音频片段"));
        addQtLabel("Select File", QStringLiteral("选择文件"));
        addQtLabel("Add Automation script", QStringLiteral("添加自动化脚本"));
        addQtLabel("Export subtitles file", QStringLiteral("导出字幕文件"));
        addQtLabel("Choose Graphics to Attach", QStringLiteral("选择要附加的图形"));
        addQtLabel("Choose Fonts to Attach", QStringLiteral("选择要附加的字体"));
        addQtLabel("Select folder to save fonts on", QStringLiteral("选择保存字体的文件夹"));
        addQtLabel("Select archive file name", QStringLiteral("选择压缩文件名"));
        addQtLabel("Subtitle files", QStringLiteral("字幕文件"));
        addQtLabel("ASS subtitles", QStringLiteral("ASS 字幕"));
        addQtLabel("SRT subtitles", QStringLiteral("SRT 字幕"));
        addQtLabel("Video files", QStringLiteral("视频文件"));
        addQtLabel("Audio/Video files", QStringLiteral("音频或视频文件"));
        addQtLabel("Timecodes files", QStringLiteral("时间码文件"));
        addQtLabel("Keyframe files", QStringLiteral("关键帧文件"));
        addQtLabel("WAV audio", QStringLiteral("WAV 音频"));
        addQtLabel("Lua scripts", QStringLiteral("Lua 脚本"));
        addQtLabel("All Files", QStringLiteral("所有文件"));
        addQtLabel("Matched %1 line(s); selected %2 line(s)", QStringLiteral("匹配 %1 行；已选中 %2 行"));
        addQtLabel("The document or selection has changed.", QStringLiteral("文档或选区已更改。"));
        addQtLabel("Attach Fonts", QStringLiteral("附加字体"));
        addQtLabel("Encoded size", QStringLiteral("编码后大小"));
        addQtLabel("No attachments", QStringLiteral("无附件"));
        addQtLabel("bytes", QStringLiteral("字节"));
        addQtLabel("Extract Attachment", QStringLiteral("提取附件"));
        addQtLabel("Extract Attachments to Folder", QStringLiteral("提取附件到文件夹"));
        addQtLabel("Copy Log", QStringLiteral("复制日志"));
        addQtLabel("Collecting fonts...", QStringLiteral("正在收集字体…"));
        addQtLabel("Font collection failed", QStringLiteral("字体收集失败"));
        addQtLabel("Font files found: %1; missing: %2", QStringLiteral("找到 %1 个字体文件；缺失 %2 项"));
        addQtLabel("Zip Archives (*.zip)", QStringLiteral("ZIP 压缩文件 (*.zip)"));
        addQtLabel("Align to Video by Key Point...", QStringLiteral("按关键点对齐到视频..."));
        addQtLabel("Align subtitle to video by key point", QStringLiteral("按关键点将字幕对齐到视频"));
        addQtLabel("Aligning subtitle to video...", QStringLiteral("正在将字幕对齐到视频…"));
        addQtLabel("Could not decode the video frame.", QStringLiteral("无法解码视频帧。"));
        addQtLabel("Selected position and color are not within tolerance!", QStringLiteral("所选位置的像素颜色超出容差。"));
        addQtLabel("Color", QStringLiteral("颜色"));
        addQtLabel("Tolerance", QStringLiteral("容差"));
    } else if (code == QStringLiteral("zh_TW")) {
        addQtLabel("Align to Video by Key Point...", QStringLiteral("依關鍵點對齊至影片..."));
        addQtLabel("Align subtitle to video by key point", QStringLiteral("依關鍵點將字幕對齊至影片"));
        addQtLabel("Aligning subtitle to video...", QStringLiteral("正在將字幕對齊至影片…"));
        addQtLabel("Could not decode the video frame.", QStringLiteral("無法解碼影片影格。"));
        addQtLabel("Selected position and color are not within tolerance!", QStringLiteral("所選位置的像素色彩超出容差。"));
        addQtLabel("Color", QStringLiteral("色彩"));
        addQtLabel("Tolerance", QStringLiteral("容差"));
    }
    if (code == simplifiedChinese || code == QStringLiteral("zh_TW")) {
        const bool traditional = code == QStringLiteral("zh_TW");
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
