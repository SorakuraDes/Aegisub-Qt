// Must come before any Qt header: agi::signal (via ass_file.h) has members
// named `slots`, and Qt defines `signals`/`slots` as macros.
#include "../../ass_file.h"
#include "../../options.h"
#include <libaegisub/character_count.h>

#include "edit_box_vm.h"

#include "../commit_bridge.h"
#include "styles_vm.h"
#include "subtitle_grid_model.h"
#include "undo_manager.h"
#include "video_vm.h"

#include "../../ass_dialogue.h"
#include "../../ass_style.h"

#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/ass/time.h>
#include <libaegisub/calltip_provider.h>
#include <libaegisub/color.h>
#include <libaegisub/format.h>
#include <libaegisub/vfr.h>

#include <QClipboard>
#include <QColor>
#include <QGuiApplication>
#include <QRegularExpression>

#include <algorithm>
#include <boost/algorithm/string/trim.hpp>
#include <cctype>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace {

QString toQString(std::string const &s) {
    return QString::fromUtf8(s.data(), int(s.size()));
}

std::string toStdString(QString const &s) {
    const QByteArray utf8 = s.toUtf8();
    return std::string(utf8.constData(), size_t(utf8.size()));
}

/// UTF-16 cursor index (what QML's TextEdit reports) -> UTF-8 byte offset. A
/// caret inside a surrogate pair is snapped to the start of that code point.
int utf16ToByteOffset(QString const &text, int cursor) {
    cursor = std::clamp(cursor, 0, int(text.size()));
    if (cursor > 0 && cursor < int(text.size()) && text.at(cursor - 1).isHighSurrogate()
        && text.at(cursor).isLowSurrogate())
        --cursor;
    return text.left(cursor).toUtf8().size();
}

int byteOffsetToUtf16(QString const &text, int offset) {
    const QByteArray bytes = text.toUtf8();
    offset = std::clamp(offset, 0, int(bytes.size()));
    while (offset > 0 && offset < int(bytes.size())
           && (static_cast<unsigned char>(bytes.at(offset)) & 0xC0) == 0x80) {
        --offset;
    }
    return QString::fromUtf8(bytes.left(offset)).size();
}

int normalizePos(std::string const &text, int pos) {
    int plain_len = 0;
    bool in_block = false;
    const int limit = std::clamp(pos, 0, int(text.size()));
    for (int i = 0; i < limit; ++i) {
        if (text[size_t(i)] == '{')
            in_block = true;
        if (!in_block)
            ++plain_len;
        if (text[size_t(i)] == '}' && in_block)
            in_block = false;
    }
    return plain_len;
}

/// Mirror of src/command/edit.cpp's parsed_line for override tag lookup and
/// insertion/toggling without wxWidgets dependencies.
struct ParsedLine {
    AssDialogue *line;
    std::vector<std::unique_ptr<AssDialogueBlock>> blocks;

    explicit ParsedLine(AssDialogue *line)
    : line(line)
    , blocks(line ? line->ParseTags() : std::vector<std::unique_ptr<AssDialogueBlock>>{}) {}

    const AssOverrideTag *findTag(int blockn, std::string const &tag_name,
                                  std::string const &alt = {}) const {
        if (blocks.empty() || blockn < 0)
            return nullptr;
        const int clamped = std::min(blockn, int(blocks.size()) - 1);
        for (int i = clamped; i >= 0; --i) {
            if (blocks[size_t(i)]->GetType() != AssBlockType::OVERRIDE)
                continue;
            const auto *ovr = static_cast<const AssDialogueBlockOverride *>(blocks[size_t(i)].get());
            for (auto it = ovr->Tags.rbegin(); it != ovr->Tags.rend(); ++it) {
                if (it->Name == tag_name || (!alt.empty() && it->Name == alt))
                    return &(*it);
            }
        }
        return nullptr;
    }

    template <typename T>
    T getValue(int blockn, T initial, std::string const &tag_name,
               std::string const &alt = {}) const {
        if (const auto *tag = findTag(blockn, tag_name, alt)) {
            if (!tag->Params.empty())
                return tag->Params[0].template Get<T>(initial);
        }
        return initial;
    }

    int blockAtPos(int pos) const {
        if (!line)
            return 0;
        auto const &text = line->Text.get();
        int n = 0;
        const int max = int(text.size()) - 1;
        bool in_block = false;

        for (int i = 0; i <= max; ++i) {
            if (text[size_t(i)] == '{') {
                if (!in_block && i > 0 && pos >= 0)
                    ++n;
                in_block = true;
            } else if (text[size_t(i)] == '}' && in_block) {
                in_block = false;
                if (pos > 0 && (i + 1 == max || text[size_t(i + 1)] != '{'))
                    ++n;
            } else if (!in_block) {
                if (--pos == 0)
                    return n + (i < max && text[size_t(i + 1)] == '{');
            }
        }
        return n - (in_block ? 1 : 0);
    }

    int setTag(std::string const &tag, std::string const &value, int norm_pos,
               int orig_pos, std::string const &alt = {}) {
        if (!line)
            return 0;
        if (blocks.empty())
            blocks = line->ParseTags();
        if (blocks.empty())
            return 0;

        int blockn = std::clamp(blockAtPos(norm_pos), 0, int(blocks.size()) - 1);
        AssDialogueBlockPlain *plain = nullptr;
        AssDialogueBlockOverride *ovr = nullptr;
        while (blockn >= 0 && !plain && !ovr) {
            AssDialogueBlock *block = blocks[size_t(blockn)].get();
            switch (block->GetType()) {
            case AssBlockType::PLAIN:
                plain = static_cast<AssDialogueBlockPlain *>(block);
                break;
            case AssBlockType::DRAWING:
                --blockn;
                break;
            case AssBlockType::COMMENT: {
                --blockn;
                const size_t open = line->Text.get().rfind('{', size_t(std::max(0, orig_pos)));
                orig_pos = open == std::string::npos ? 0 : int(open);
                break;
            }
            case AssBlockType::OVERRIDE:
                ovr = static_cast<AssDialogueBlockOverride *>(block);
                break;
            }
        }

        if (blockn < 0)
            orig_pos = 0;

        const std::string insert = tag + value;
        if (plain || blockn < 0) {
            const std::string &cur = line->Text.get();
            const size_t pos = std::min(size_t(std::max(0, orig_pos)), cur.size());
            line->Text = cur.substr(0, pos) + "{" + insert + "}" + cur.substr(pos);
            blocks = line->ParseTags();
            return int(insert.size()) + 2;
        }

        std::string resolved_alt = alt;
        if (resolved_alt.empty() && tag == "\\c")
            resolved_alt = "\\1c";
        else if (resolved_alt.empty() && tag == "\\1c")
            resolved_alt = "\\c";

        const size_t before_len = line->Text.get().size();
        bool found = false;
        for (size_t i = 0; i < ovr->Tags.size(); ++i) {
            std::string const &name = ovr->Tags[i].Name;
            if (tag == name || (!resolved_alt.empty() && resolved_alt == name)) {
                if (found) {
                    ovr->Tags.erase(ovr->Tags.begin() + ptrdiff_t(i));
                    --i;
                } else {
                    if (!ovr->Tags[i].Params.empty())
                        ovr->Tags[i].Params[0].Set(value);
                    found = true;
                }
            }
        }
        if (!found)
            ovr->AddTag(insert);

        line->UpdateText(blocks);
        blocks = line->ParseTags();
        return int(line->Text.get().size()) - int(before_len);
    }
};

QString colorToHex(agi::Color const &c) {
    return QStringLiteral("#%1%2%3")
        .arg(int(c.r), 2, 16, QChar('0'))
        .arg(int(c.g), 2, 16, QChar('0'))
        .arg(int(c.b), 2, 16, QChar('0'))
        .toUpper();
}

agi::Color styleColorForKind(AssStyle const &style, int kind) {
    switch (kind) {
    case 0: return style.primary;
    case 1: return style.secondary;
    case 2: return style.outline;
    default: return style.shadow;
    }
}

const char *colorTagForKind(int kind) {
    static constexpr const char *kTags[4] = {"\\1c", "\\2c", "\\3c", "\\4c"};
    return kTags[std::clamp(kind, 0, 3)];
}

const char *colorAltTagForKind(int kind) {
    return kind == 0 ? "\\c" : "";
}

const char *alphaTagForKind(int kind) {
    static constexpr const char *kTags[4] = {"\\1a", "\\2a", "\\3a", "\\4a"};
    return kTags[std::clamp(kind, 0, 3)];
}

/// Keeps in_self_commit_ balanced even if Commit ever throws.
struct SelfCommitFlag {
    bool &flag;
    explicit SelfCommitFlag(bool &flag) : flag(flag) { flag = true; }
    ~SelfCommitFlag() { flag = false; }
};

/// How long consecutive edits of the same field keep folding into one undo step.
constexpr int kCoalesceWindowMs = 1000;

/// Coalescing groups. Metadata fields all commit COMMIT_DIAG_META, so they need
/// their own key to avoid merging two different fields into one undo step.
enum Field : int {
    kFieldText = 1,
    kFieldStart,
    kFieldEnd,
    kFieldDuration,
    kFieldComment,
    kFieldLayer,
    kFieldStyle,
    kFieldActor,
    kFieldEffect,
    kFieldMarginL,
    kFieldMarginR,
    kFieldMarginV,
};

/// Parse an integer frame number. The wx TimeEdit only accepts digits, so an
/// empty or malformed value falls back to frame 0 like its ToLong() failure.
int parseFrameNumber(QString const &value) {
    bool ok = false;
    const int frame = value.trimmed().toInt(&ok);
    return ok ? std::max(0, frame) : 0;
}

/// True when the field getter returns different values for the selected rows.
template <typename Getter>
bool mixedField(QList<AssDialogue *> const &targets, Getter getter) {
    if (targets.size() < 2)
        return false;
    const auto first = getter(targets.first());
    for (int i = 1; i < targets.size(); ++i) {
        if (getter(targets.at(i)) != first)
            return true;
    }
    return false;
}

} // namespace

EditBoxViewModel::EditBoxViewModel(SubtitleGridModel *model, AssFile *file,
                                   UndoManager *undoManager, QObject *parent)
: QObject(parent)
, model_(model)
, file_(file)
, undo_manager_(undoManager)
, coalesce_timer_(this)
{
    coalesce_timer_.setSingleShot(true);
    coalesce_timer_.setInterval(kCoalesceWindowMs);
    connect(&coalesce_timer_, &QTimer::timeout, this, [this] { commit_id_ = -1; });

    if (model_) {
        connect(model_, &SubtitleGridModel::activeRowChanged, this, [this] {
            resetCoalescing();
            reload();
        });
        // Opening a new file resets the model; make sure the editors reload
        // instead of showing a line from the previous document.
        connect(model_, &QAbstractItemModel::modelReset, this, [this] {
            resetCoalescing();
            refreshAvailableStyles();
            reload();
        });
        connect(model_, &SubtitleGridModel::gridStructureUpdated, this, [this] {
            resetCoalescing();
            refreshAvailableStyles();
            reload();
            emit externalReload();
        });
    }

    if (file_)
        commit_connection_ = file_->AddCommitListener(&EditBoxViewModel::onFileCommitted, this);

    if (undo_manager_)
        connect(undo_manager_, &UndoManager::restored, this, &EditBoxViewModel::onRestored);

    // A Ctrl+Click changes the batch targets without moving the active line;
    // mixed-value placeholders must follow the selection.
    if (model_) {
        connect(model_, &SubtitleGridModel::selectionCountChanged, this, [this] {
            resetCoalescing();
            emit mixChanged();
            emit externalReload();
        });
    }

    if (config::opt) {
        show_original_ = OPT_GET("Subtitle/Show Original")->GetBool();
        call_tips_enabled_ = OPT_GET("App/Call Tips")->GetBool();
        call_tips_connection_ = OPT_SUB("App/Call Tips", [this](agi::OptionValue const &opt) {
            if (call_tips_enabled_ == opt.GetBool()) return;
            call_tips_enabled_ = opt.GetBool();
            emit callTipsEnabledChanged();
        });
        time_edit_overwrite_ = OPT_GET("Subtitle/Time Edit/Insert Mode")->GetBool();
        time_insert_connection_ = OPT_SUB("Subtitle/Time Edit/Insert Mode", [this](agi::OptionValue const &opt) {
            if (time_edit_overwrite_ == opt.GetBool()) return;
            time_edit_overwrite_ = opt.GetBool();
            emit timeEditOverwriteChanged();
        });
    }

    refreshAvailableStyles();
    captureOriginalText(true);
}

AssDialogue *EditBoxViewModel::active() const {
    return model_ ? model_->getActiveDialogue() : nullptr;
}

void EditBoxViewModel::reload() {
    captureOriginalText(false);
    // Every property is derived from the active dialogue, so re-emit them all
    // and let QML reload the edit box.
    emit textChanged();
    emit startTimeChanged();
    emit endTimeChanged();
    emit durationChanged();
    emit commentChanged();
    emit layerChanged();
    emit styleChanged();
    emit actorChanged();
    emit effectChanged();
    emit spellTemplateLineChanged();
    emit marginLChanged();
    emit marginRChanged();
    emit marginVChanged();
    emit mixChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
}

void EditBoxViewModel::resetCoalescing() {
    commit_id_ = -1;
    last_type_ = 0;
    last_row_ = -1;
    last_field_ = 0;
    initial_times_.clear();
    coalesce_timer_.stop();
}

void EditBoxViewModel::refreshAvailableStyles() {
    QStringList styles;
    if (file_) {
        for (auto const &style : file_->Styles) {
            const QString name = QString::fromStdString(style.name);
            if (!name.isEmpty() && !styles.contains(name))
                styles << name;
        }
    }
    if (styles.isEmpty())
        styles << QStringLiteral("Default");

    if (styles == available_styles_)
        return;
    available_styles_ = styles;
    emit availableStylesChanged();
}

QStringList EditBoxViewModel::availableStyles() const {
    return available_styles_;
}

void EditBoxViewModel::onFileCommitted(int type, const AssDialogue *) {
    if (in_self_commit_)
        return;

    // Style names may have changed even though the line list did not.
    if (type == AssFile::COMMIT_NEW || (type & AssFile::COMMIT_STYLES)) {
        refreshAvailableStyles();
        ++formatting_revision_;
        emit formattingStateChanged();
    }

    // Structural changes (line inserted/deleted/reordered) invalidate the grid
    // model's row index. The grid rebuilds it in its own AnnounceCommit slot,
    // but agi::signal invokes slots in reverse connection order, so this slot
    // can run first -- reading the active line here would dereference a line
    // that deleteRow() already freed. The model reset the grid emits right
    // afterwards is what refreshes the editor instead.
    if (type == AssFile::COMMIT_NEW
        || (type & (AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_ORDER)) != 0)
        return;

    // Only commits that can change the active line's content matter here;
    // script-info edits must not reset the field the user is typing in.
    if ((type & AssFile::COMMIT_DIAG_FULL) == 0)
        return;

    resetCoalescing();
    reload();
    emit externalReload();
}

void EditBoxViewModel::refreshAfterExternalChange() {
    refreshAvailableStyles();
    reload();
    emit externalReload();
}

void EditBoxViewModel::onRestored() {
    resetCoalescing();
    // The grid model rebuilds rows_ inside its own restored handler. Defer the
    // reload by one event loop iteration so it can never read a dangling line,
    // regardless of which order Qt happens to invoke the slots in.
    QMetaObject::invokeMethod(this, &EditBoxViewModel::refreshAfterExternalChange,
                              Qt::QueuedConnection);
}

void EditBoxViewModel::commitEdit(const QString &description, int type, AssDialogue *line,
                                  int field_key) {
    if (!file_)
        return;

    // Switching line or field starts a new undo step even inside the timer
    // window; staying on the same field keeps amending the current one.
    const int row = model_ ? model_->activeRow() : -1;
    if (last_type_ != type || last_row_ != row || last_field_ != field_key)
        commit_id_ = -1;
    last_type_ = type;
    last_row_ = row;
    last_field_ = field_key;

    SelfCommitFlag guard(in_self_commit_);
    commit_id_ = aegisub_qt::commit(file_, toStdString(description), type, commit_id_, line);

    coalesce_timer_.start();
}

QList<AssDialogue *> EditBoxViewModel::metadataTargets() const {
    QList<AssDialogue *> targets;
    if (model_ && file_ && model_->selectionCount() > 1) {
        for (int row : model_->sortedSelectedRows()) {
            if (auto *line = model_->dialogueAt(row))
                targets << line;
        }
    }
    if (targets.isEmpty()) {
        if (auto *line = active())
            targets << line;
    }
    return targets;
}

void EditBoxViewModel::commitMetadata(const QString &description, int field_key,
                                      const QList<AssDialogue *> &targets) {
    if (targets.isEmpty())
        return;
    // A batch edit is a single commit with no single_line, so the grid rebuilds
    // and every selected row repaints; one Ctrl+Z undoes all of them.
    commitEdit(description, AssFile::COMMIT_DIAG_META,
               targets.size() > 1 ? nullptr : targets.first(), field_key);
}

void EditBoxViewModel::commitAndNextLine() {
    if (!model_)
        return;

    // Do not fold the next line's first edit into this one.
    resetCoalescing();

    const int row = model_->activeRow();
    if (row + 1 < model_->lineCount())
        model_->setActiveRow(row + 1);
    else
        model_->insertAfter(row);
}

void EditBoxViewModel::handleEnterKey(bool shift) {
    if (shift) {
        emit lineBreakRequested();
        return;
    }

    commitAndNextLine();
    emit bodyEditorFocusRequested();
}

// ---------------------------------------------------------------------------
// Body text
// ---------------------------------------------------------------------------

int EditBoxViewModel::longestVisibleLineLength(const QString &value) const {
    int flags = agi::IGNORE_BLOCKS;
    if (config::opt && OPT_GET("Subtitle/Character Counter/Ignore Whitespace")->GetBool()) flags |= agi::IGNORE_WHITESPACE;
    if (config::opt && OPT_GET("Subtitle/Character Counter/Ignore Punctuation")->GetBool()) flags |= agi::IGNORE_PUNCTUATION;
    return int(agi::MaxLineLength(toStdString(value), flags));
}

bool EditBoxViewModel::spellTemplateLine() const {
    const auto *line = active();
    if (!line || !line->Comment)
        return false;
    const auto effect = toQString(line->Effect.get());
    return effect.startsWith(QStringLiteral("template"), Qt::CaseInsensitive)
        || effect.startsWith(QStringLiteral("mixin"), Qt::CaseInsensitive);
}

bool EditBoxViewModel::replaceSpelling(int start, int length, const QString &word,
                                      const QString &replacement) {
    auto *line = active();
    auto value = text();
    if (!line || start < 0 || length <= 0 || start > value.size()
        || length > value.size() - start || value.mid(start, length) != word)
        return false;
    if (word != replacement) {
        value.replace(start, length, replacement);
        line->Text = toStdString(value);
        commit_id_ = -1;
        aegisub_qt::commit(file_, "spell check replace", AssFile::COMMIT_DIAG_TEXT, -1, line);
        emit textChanged();
    }
    return true;
}

void EditBoxViewModel::splitAtCursor(int position, int timing) {
    auto *line = active();
    if (!line || !model_ || !model_->selectionCount() || timing < 0 || timing > 2
        || (timing != 0 && (!video_vm_ || !video_vm_->hasVideo())))
        return;

    const auto original = line->Text.get();
    const auto offset = utf16ToByteOffset(text(), position);
    auto left = boost::trim_right_copy(original.substr(0, offset));
    auto right = boost::trim_left_copy(original.substr(offset));
    auto *second = new AssDialogue(*line);
    auto next = file_->Events.iterator_to(*line);
    file_->Events.insert(++next, *second);
    if (timing == 1 && (!left.empty() || !right.empty())) {
        const auto ratio = double(left.size()) / (left.size() + right.size());
        second->Start = line->End = int(ratio * (line->End - line->Start)) + int(line->Start);
    }
    if (timing == 2) {
        const int startFrame = video_vm_->frameAtTimeMs(line->Start, false);
        const int endFrame = video_vm_->frameAtTimeMs(line->End, true);
        const int frame = std::max(startFrame, std::min(video_vm_->currentFrame(), endFrame));
        second->Start = line->End = video_vm_->timeAtFrameMs(frame, true);
    }
    line->Text = std::move(left);
    second->Text = std::move(right);
    aegisub_qt::commit(file_, "split", AssFile::COMMIT_DIAG_ADDREM | AssFile::COMMIT_DIAG_FULL);
}

QString EditBoxViewModel::text() const {
    const AssDialogue *line = active();
    return line ? toQString(line->Text.get()) : QString();
}

void EditBoxViewModel::setText(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    if (targets.isEmpty())
        return;
    const std::string new_text = toStdString(value);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Text.get() != new_text) {
            line->Text = new_text;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitEdit(QStringLiteral("Edit text"), AssFile::COMMIT_DIAG_TEXT,
               targets.size() > 1 ? nullptr : targets.first(), kFieldText);
    emit textChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
}

int EditBoxViewModel::editorCursorByteOffset() const {
    return utf16ToByteOffset(text(), editor_cursor_position_);
}

std::pair<int, int> EditBoxViewModel::editorSelectionByteRange() const {
    const QString current = text();
    const int start = utf16ToByteOffset(current, editor_selection_start_);
    const int end = utf16ToByteOffset(current, editor_selection_end_);
    return {std::min(start, end), std::max(start, end)};
}

void EditBoxViewModel::setEditorCursorPosition(int position) {
    position = std::max(0, position);
    if (position == editor_cursor_position_)
        return;
    editor_cursor_position_ = position;
    emit editorCursorPositionChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
}

void EditBoxViewModel::setEditorSelection(int start, int end) {
    const int limit = int(text().size());
    const int normStart = std::clamp(std::min(start, end), 0, limit);
    const int normEnd = std::clamp(std::max(start, end), 0, limit);
    if (normStart == editor_selection_start_ && normEnd == editor_selection_end_)
        return;
    editor_selection_start_ = normStart;
    editor_selection_end_ = normEnd;
    emit editorSelectionChanged();
}

void EditBoxViewModel::setAutomationTextSelection(int anchorByte, int cursorByte) {
    const QString current = text();
    const int utf16Anchor = byteOffsetToUtf16(current, anchorByte);
    const int utf16Cursor = byteOffsetToUtf16(current, cursorByte);
    setEditorSelection(utf16Anchor, utf16Cursor);
    setEditorCursorPosition(utf16Cursor);
    emit textSelectionRequested(utf16Anchor, utf16Cursor);
}

QVariantMap EditBoxViewModel::formattingStateAt(int selStart) const {
    AssDialogue *line = active();
    AssStyle defaultStyle;
    const AssStyle *style = (line && file_) ? file_->GetStyle(line->Style) : nullptr;
    if (!style)
        style = &defaultStyle;

    bool bold = style->bold;
    bool italic = style->italic;
    bool underline = style->underline;
    bool strikeout = style->strikeout;
    std::string fontName = style->font;
    double fontSize = style->fontsize;
    agi::Color colors[4] = {style->primary, style->secondary, style->outline, style->shadow};

    if (line) {
        const QString lineQ = toQString(line->Text.get());
        const int bytePos = utf16ToByteOffset(lineQ, selStart);
        const int normPos = normalizePos(line->Text.get(), bytePos);
        ParsedLine parsed(line);
        const int blockn = parsed.blockAtPos(normPos);
        bold = parsed.getValue(blockn, bold, "\\b");
        italic = parsed.getValue(blockn, italic, "\\i");
        underline = parsed.getValue(blockn, underline, "\\u");
        strikeout = parsed.getValue(blockn, strikeout, "\\s");
        fontName = parsed.getValue(blockn, fontName, "\\fn");
        fontSize = parsed.getValue(blockn, fontSize, "\\fs");
        for (int kind = 0; kind < 4; ++kind) {
            agi::Color c = parsed.getValue(blockn, colors[kind],
                                           colorTagForKind(kind), colorAltTagForKind(kind));
            const int a = parsed.getValue(blockn, int(colors[kind].a),
                                          alphaTagForKind(kind), "\\alpha");
            c.a = static_cast<unsigned char>(std::clamp(a, 0, 255));
            colors[kind] = c;
        }
    }

    return QVariantMap{
        {QStringLiteral("bold"), bold},
        {QStringLiteral("italic"), italic},
        {QStringLiteral("underline"), underline},
        {QStringLiteral("strikeout"), strikeout},
        {QStringLiteral("fontName"), toQString(fontName)},
        {QStringLiteral("fontSize"), int(std::lround(fontSize))},
        {QStringLiteral("color0Hex"), colorToHex(colors[0])},
        {QStringLiteral("color1Hex"), colorToHex(colors[1])},
        {QStringLiteral("color2Hex"), colorToHex(colors[2])},
        {QStringLiteral("color3Hex"), colorToHex(colors[3])},
        {QStringLiteral("color0Opacity"), 255 - int(colors[0].a)},
        {QStringLiteral("color1Opacity"), 255 - int(colors[1].a)},
        {QStringLiteral("color2Opacity"), 255 - int(colors[2].a)},
        {QStringLiteral("color3Opacity"), 255 - int(colors[3].a)},
    };
}

bool EditBoxViewModel::toggleFormattingTag(const QString &tag, int selStart, int selEnd) {
    AssDialogue *line = active();
    if (!line)
        return false;

    bool AssStyle::*field = nullptr;
    QString desc;
    if (tag == QLatin1String("\\b")) {
        field = &AssStyle::bold;
        desc = QStringLiteral("toggle bold");
    } else if (tag == QLatin1String("\\i")) {
        field = &AssStyle::italic;
        desc = QStringLiteral("toggle italic");
    } else if (tag == QLatin1String("\\u")) {
        field = &AssStyle::underline;
        desc = QStringLiteral("toggle underline");
    } else if (tag == QLatin1String("\\s")) {
        field = &AssStyle::strikeout;
        desc = QStringLiteral("toggle strikeout");
    } else {
        return false;
    }

    const QString oldQ = toQString(line->Text.get());
    int u16Start = std::clamp(selStart, 0, int(oldQ.size()));
    int u16End = std::clamp(selEnd, 0, int(oldQ.size()));
    if (u16Start > u16End)
        std::swap(u16Start, u16End);

    const int selStartBytes = utf16ToByteOffset(oldQ, u16Start);
    const int selEndBytes = utf16ToByteOffset(oldQ, u16End);
    const int normStart = normalizePos(line->Text.get(), selStartBytes);
    const int normEnd = normalizePos(line->Text.get(), selEndBytes);

    AssStyle const *const style = file_ ? file_->GetStyle(line->Style) : nullptr;
    bool state = style ? style->*field : AssStyle().*field;

    ParsedLine parsed(line);
    const int blockn = parsed.blockAtPos(normStart);
    const std::string tagStr = toStdString(tag);
    state = parsed.getValue(blockn, state, tagStr);

    const int shift = parsed.setTag(tagStr, state ? "0" : "1", normStart, selStartBytes);
    if (selStartBytes != selEndBytes)
        parsed.setTag(tagStr, state ? "1" : "0", normEnd, selEndBytes + shift);

    resetCoalescing();
    commitEdit(desc, AssFile::COMMIT_DIAG_TEXT, line, kFieldText);
    resetCoalescing();

    const QString result = toQString(line->Text.get());
    const int newStart = byteOffsetToUtf16(result, selStartBytes + shift);
    const int newEnd = byteOffsetToUtf16(result, selEndBytes + shift);
    editor_cursor_position_ = newEnd;
    emit editorCursorPositionChanged();
    emit textChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
    emit textFormattingApplied(result, newStart, newEnd);
    return true;
}

bool EditBoxViewModel::applyFontTags(const QString &fontName, int fontSize,
                                     int selStart, int selEnd) {
    AssDialogue *line = active();
    if (!line)
        return false;

    const QString trimmedFamily = fontName.trimmed();
    const QString oldQ = toQString(line->Text.get());
    int u16Start = std::clamp(selStart, 0, int(oldQ.size()));
    int u16End = std::clamp(selEnd, 0, int(oldQ.size()));
    if (u16Start > u16End)
        std::swap(u16Start, u16End);

    const int selStartBytes = utf16ToByteOffset(oldQ, u16Start);
    const int selEndBytes = utf16ToByteOffset(oldQ, u16End);
    const int normStart = normalizePos(line->Text.get(), selStartBytes);

    AssStyle defaultStyle;
    const AssStyle *style = file_ ? file_->GetStyle(line->Style) : nullptr;
    if (!style)
        style = &defaultStyle;

    ParsedLine parsed(line);
    const int blockn = parsed.blockAtPos(normStart);
    const std::string currentFont = parsed.getValue(blockn, style->font, "\\fn");
    const int currentSize = int(std::lround(parsed.getValue(blockn, style->fontsize, "\\fs")));

    const std::string beforeText = line->Text.get();
    int shift = 0;
    if (!trimmedFamily.isEmpty() && toStdString(trimmedFamily) != currentFont)
        shift += parsed.setTag("\\fn", toStdString(trimmedFamily), normStart, selStartBytes + shift);
    if (fontSize > 0 && fontSize != currentSize)
        shift += parsed.setTag("\\fs", std::to_string(fontSize), normStart, selStartBytes + shift);

    if (line->Text.get() == beforeText)
        return false;

    resetCoalescing();
    commitEdit(QStringLiteral("set font"), AssFile::COMMIT_DIAG_TEXT, line, kFieldText);
    resetCoalescing();

    const QString result = toQString(line->Text.get());
    const int newStart = byteOffsetToUtf16(result, selStartBytes + shift);
    const int newEnd = byteOffsetToUtf16(result, selEndBytes + shift);
    editor_cursor_position_ = newEnd;
    emit editorCursorPositionChanged();
    emit textChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
    emit textFormattingApplied(result, newStart, newEnd);
    return true;
}

bool EditBoxViewModel::setColorTag(int kind, const QString &hex, int opacity,
                                   int selStart, int selEnd) {
    AssDialogue *line = active();
    if (!line || kind < 0 || kind >= 4)
        return false;

    const QColor qcolor(hex);
    if (!qcolor.isValid())
        return false;

    const int assAlpha = std::clamp(255 - opacity, 0, 255);
    const agi::Color newColor(static_cast<unsigned char>(qcolor.red()),
                              static_cast<unsigned char>(qcolor.green()),
                              static_cast<unsigned char>(qcolor.blue()),
                              static_cast<unsigned char>(assAlpha));

    const QString oldQ = toQString(line->Text.get());
    int u16Start = std::clamp(selStart, 0, int(oldQ.size()));
    int u16End = std::clamp(selEnd, 0, int(oldQ.size()));
    if (u16Start > u16End)
        std::swap(u16Start, u16End);

    const int selStartBytes = utf16ToByteOffset(oldQ, u16Start);
    const int selEndBytes = utf16ToByteOffset(oldQ, u16End);
    const int normStart = normalizePos(line->Text.get(), selStartBytes);

    AssStyle defaultStyle;
    const AssStyle *style = file_ ? file_->GetStyle(line->Style) : nullptr;
    if (!style)
        style = &defaultStyle;

    ParsedLine parsed(line);
    const int blockn = parsed.blockAtPos(normStart);
    const int initialAlpha = parsed.getValue(blockn, int(styleColorForKind(*style, kind).a),
                                             alphaTagForKind(kind), "\\alpha");

    const std::string beforeText = line->Text.get();
    int shift = parsed.setTag(colorTagForKind(kind), newColor.GetAssOverrideFormatted(),
                              normStart, selStartBytes, colorAltTagForKind(kind));
    if (int(newColor.a) != initialAlpha) {
        shift += parsed.setTag(alphaTagForKind(kind), agi::format("&H%02X&", int(newColor.a)),
                               normStart, selStartBytes + shift);
    }

    if (line->Text.get() == beforeText)
        return false;

    resetCoalescing();
    commitEdit(QStringLiteral("set color"), AssFile::COMMIT_DIAG_TEXT, line, kFieldText);
    resetCoalescing();

    const QString result = toQString(line->Text.get());
    const int newStart = byteOffsetToUtf16(result, selStartBytes + shift);
    const int newEnd = byteOffsetToUtf16(result, selEndBytes + shift);
    editor_cursor_position_ = newEnd;
    emit editorCursorPositionChanged();
    emit textChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
    emit colorTagInserted(result, newEnd);
    emit textFormattingApplied(result, newStart, newEnd);
    return true;
}

void EditBoxViewModel::insertColorTag(int kind) {
    AssDialogue *line = active();
    if (!line || kind < 0 || kind >= 4)
        return;

    AssStyle defaultStyle;
    AssStyle const *style = file_ ? file_->GetStyle(line->Style) : nullptr;
    if (!style)
        style = &defaultStyle;

    const agi::Color color = styleColorForKind(*style, kind);
    const QString old_text = toQString(line->Text.get());
    const int cursorBytes = utf16ToByteOffset(old_text, editor_cursor_position_);
    const int normPos = normalizePos(line->Text.get(), cursorBytes);

    ParsedLine parsed(line);
    const std::string beforeText = line->Text.get();
    const int shift = parsed.setTag(colorTagForKind(kind), color.GetAssOverrideFormatted(),
                                    normPos, cursorBytes, colorAltTagForKind(kind));
    if (line->Text.get() == beforeText)
        return;

    // A colour command is always its own undo step, not folded into the text
    // edit that happened just before it.
    resetCoalescing();
    commitEdit(QStringLiteral("set color"), AssFile::COMMIT_DIAG_TEXT, line, kFieldText);
    resetCoalescing();

    const QString result = toQString(line->Text.get());
    const int new_position = byteOffsetToUtf16(result, cursorBytes + shift);
    editor_cursor_position_ = new_position;
    emit editorCursorPositionChanged();
    emit textChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
    emit colorTagInserted(result, new_position);
}

// ---------------------------------------------------------------------------
// Times
// ---------------------------------------------------------------------------

int EditBoxViewModel::frameForTime(int ms, bool end) const {
    if (!video_vm_)
        return 0;
    return video_vm_->framerateSnapshot().FrameAtTime(
        ms, end ? agi::vfr::END : agi::vfr::START);
}

int EditBoxViewModel::timeForFrame(int frame, bool end) const {
    if (!video_vm_)
        return 0;
    return video_vm_->framerateSnapshot().TimeAtFrame(
        frame, end ? agi::vfr::END : agi::vfr::START);
}

void EditBoxViewModel::emitTimeFieldsChanged() {
    emit startTimeChanged();
    emit endTimeChanged();
    emit durationChanged();
}

bool EditBoxViewModel::frameModeAvailable() const {
    if (!video_vm_ || !video_vm_->framerateSnapshot().IsLoaded())
        return false;
    // A provider timebase (any open video, including Dummy) or external
    // timecodes are both usable; without either the frame radio stays disabled.
    return video_vm_->hasVideo() || video_vm_->hasExternalTimecodes();
}

void EditBoxViewModel::refreshFrameModeAvailability() {
    const bool available = frameModeAvailable();
    if (available != frame_mode_available_) {
        frame_mode_available_ = available;
        emit frameModeAvailableChanged();
    }
    if (!available && by_frame_)
        setByFrame(false);
    else if (by_frame_)
        emitTimeFieldsChanged();
}

void EditBoxViewModel::setVideoViewModel(VideoViewModel *video) {
    video_vm_ = video;
    if (video_vm_) {
        connect(video_vm_, &VideoViewModel::hasVideoChanged,
                this, &EditBoxViewModel::refreshFrameModeAvailability);
        connect(video_vm_, &VideoViewModel::timecodesChanged,
                this, &EditBoxViewModel::refreshFrameModeAvailability);
        connect(video_vm_, &VideoViewModel::videoInfoChanged,
                this, &EditBoxViewModel::refreshFrameModeAvailability);
    }
    refreshFrameModeAvailability();
}

void EditBoxViewModel::setByFrame(bool value) {
    if (value && !frame_mode_available_)
        value = false;
    if (value == by_frame_)
        return;
    // Display-only switch: no AssFile change, no commit, no dirty flag.
    by_frame_ = value;
    emit byFrameChanged();
    emitTimeFieldsChanged();
}

QString EditBoxViewModel::startTime() const {
    const AssDialogue *line = active();
    if (!line)
        return {};
    if (by_frame_)
        return QString::number(frameForTime(int(line->Start), false));
    return QString::fromStdString(line->Start.GetAssFormatted());
}

void EditBoxViewModel::setStartTime(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    if (targets.isEmpty())
        return;
    const int new_start = by_frame_ ? timeForFrame(parseFrameNumber(value), false)
                                    : int(agi::Time(toStdString(value)));
    if (last_field_ != kFieldStart || commit_id_ == -1)
        initial_times_.clear();
    bool changed = false;
    for (auto *line : targets) {
        if (!initial_times_.contains(line))
            initial_times_.insert(line, {int(line->Start), int(line->End)});
        auto &initial = initial_times_[line];
        initial.first = new_start;
        // Matches SubsEditBox::CommitTimes(TIME_START): a start pushed past the
        // end also moves the end so the line can never become inverted.
        const int new_end = std::max(new_start, initial.second);
        if (int(line->Start) != new_start || int(line->End) != new_end) {
            line->Start = agi::Time(new_start);
            line->End = agi::Time(new_end);
            changed = true;
        }
    }
    if (!changed)
        return;
    commitEdit(QStringLiteral("Edit start time"), AssFile::COMMIT_DIAG_TIME,
               targets.size() > 1 ? nullptr : targets.first(), kFieldStart);
    emitTimeFieldsChanged();
}

QString EditBoxViewModel::endTime() const {
    const AssDialogue *line = active();
    if (!line)
        return {};
    if (by_frame_)
        return QString::number(frameForTime(int(line->End), true));
    return QString::fromStdString(line->End.GetAssFormatted());
}

void EditBoxViewModel::setEndTime(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    if (targets.isEmpty())
        return;
    const int new_end = by_frame_ ? timeForFrame(parseFrameNumber(value), true)
                                  : int(agi::Time(toStdString(value)));
    if (last_field_ != kFieldEnd || commit_id_ == -1)
        initial_times_.clear();
    bool changed = false;
    for (auto *line : targets) {
        if (!initial_times_.contains(line))
            initial_times_.insert(line, {int(line->Start), int(line->End)});
        auto &initial = initial_times_[line];
        initial.second = new_end;
        // SubsEditBox::CommitTimes(TIME_END) drags the start back when the new end
        // would be before it.
        const int new_start = std::min(new_end, initial.first);
        if (int(line->Start) != new_start || int(line->End) != new_end) {
            line->End = agi::Time(new_end);
            line->Start = agi::Time(new_start);
            changed = true;
        }
    }
    if (!changed)
        return;
    commitEdit(QStringLiteral("Edit end time"), AssFile::COMMIT_DIAG_TIME,
               targets.size() > 1 ? nullptr : targets.first(), kFieldEnd);
    emitTimeFieldsChanged();
}

QString EditBoxViewModel::duration() const {
    const AssDialogue *line = active();
    if (!line)
        return {};
    if (by_frame_) {
        // SubsEditBox::SetDurationField(): endFrame - startFrame + 1.
        return QString::number(frameForTime(int(line->End), true)
                               - frameForTime(int(line->Start), false) + 1);
    }
    const int ms = std::max(0, int(line->End) - int(line->Start));
    return QString::fromStdString(agi::Time(ms).GetAssFormatted());
}

void EditBoxViewModel::setDuration(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    if (targets.isEmpty())
        return;

    if (last_field_ != kFieldDuration || commit_id_ == -1)
        initial_times_.clear();

    const int frames = by_frame_ ? parseFrameNumber(value) : 0;
    const int dur_ms = by_frame_ ? 0 : std::max(0, int(agi::Time(toStdString(value))));

    bool changed = false;
    for (auto *line : targets) {
        if (!initial_times_.contains(line))
            initial_times_.insert(line, {int(line->Start), int(line->End)});
        const int start_ms = int(line->Start);
        int new_end = int(line->End);
        if (by_frame_) {
            // SubsEditBox::CommitTimes(TIME_DURATION): frame count N means the end
            // lands on startFrame + N - 1, so duration stays end - start + 1.
            const int start_frame = frameForTime(start_ms, false);
            new_end = timeForFrame(start_frame + frames - 1, true);
        } else {
            new_end = start_ms + dur_ms;
        }
        initial_times_[line].second = new_end;
        if (new_end != int(line->End)) {
            line->End = agi::Time(new_end);
            changed = true;
        }
    }
    if (!changed)
        return;

    commitEdit(QStringLiteral("Edit duration"), AssFile::COMMIT_DIAG_TIME,
               targets.size() > 1 ? nullptr : targets.first(), kFieldDuration);
    emitTimeFieldsChanged();
}

// ---------------------------------------------------------------------------
// Metadata
// ---------------------------------------------------------------------------

bool EditBoxViewModel::comment() const {
    const AssDialogue *line = active();
    return line ? line->Comment : false;
}

void EditBoxViewModel::setComment(bool value) {
    const QList<AssDialogue *> targets = metadataTargets();
    bool changed = false;
    for (auto *line : targets) {
        if (line->Comment != value) {
            line->Comment = value;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitMetadata(QStringLiteral("Toggle comment"), kFieldComment, targets);
    emit commentChanged();
    emit spellTemplateLineChanged();
}

int EditBoxViewModel::layer() const {
    const AssDialogue *line = active();
    return line ? line->Layer : 0;
}

void EditBoxViewModel::setLayer(int value) {
    const QList<AssDialogue *> targets = metadataTargets();
    const int clamped = std::max(0, value);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Layer != clamped) {
            line->Layer = clamped;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitMetadata(QStringLiteral("Edit layer"), kFieldLayer, targets);
    emit layerChanged();
    emit mixChanged();
}

QString EditBoxViewModel::style() const {
    const AssDialogue *line = active();
    return line ? toQString(line->Style.get()) : QString();
}

void EditBoxViewModel::setStyle(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    const std::string new_style = toStdString(value);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Style.get() != new_style) {
            line->Style = new_style;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitMetadata(QStringLiteral("Edit style"), kFieldStyle, targets);
    emit styleChanged();
    emit mixChanged();
    ++formatting_revision_;
    emit formattingStateChanged();
}

QString EditBoxViewModel::actor() const {
    const AssDialogue *line = active();
    return line ? toQString(line->Actor.get()) : QString();
}

void EditBoxViewModel::setActor(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    const std::string new_actor = toStdString(value);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Actor.get() != new_actor) {
            line->Actor = new_actor;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitMetadata(QStringLiteral("Edit actor"), kFieldActor, targets);
    emit actorChanged();
    emit mixChanged();
}

QString EditBoxViewModel::effect() const {
    const AssDialogue *line = active();
    return line ? toQString(line->Effect.get()) : QString();
}

void EditBoxViewModel::setEffect(const QString &value) {
    const QList<AssDialogue *> targets = metadataTargets();
    const std::string new_effect = toStdString(value);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Effect.get() != new_effect) {
            line->Effect = new_effect;
            changed = true;
        }
    }
    if (!changed)
        return;
    commitMetadata(QStringLiteral("Edit effect"), kFieldEffect, targets);
    emit effectChanged();
    emit spellTemplateLineChanged();
    emit mixChanged();
}

// ---------------------------------------------------------------------------
// Margins
// ---------------------------------------------------------------------------

namespace {
constexpr int kMinMargin = 0;
constexpr int kMaxMargin = 9999;
}

int EditBoxViewModel::marginL() const {
    const AssDialogue *line = active();
    return line ? line->Margin[0] : 0;
}

int EditBoxViewModel::marginR() const {
    const AssDialogue *line = active();
    return line ? line->Margin[1] : 0;
}

int EditBoxViewModel::marginV() const {
    const AssDialogue *line = active();
    return line ? line->Margin[2] : 0;
}

void EditBoxViewModel::applyMargin(int index, int value, int field_key,
                                   const QString &description) {
    if (index < 0 || index > 2)
        return;
    const QList<AssDialogue *> targets = metadataTargets();
    const int clamped = std::clamp(value, kMinMargin, kMaxMargin);
    bool changed = false;
    for (auto *line : targets) {
        if (line->Margin[size_t(index)] != clamped) {
            line->Margin[size_t(index)] = clamped;
            changed = true;
        }
    }
    if (!changed) {
        // The QML field may still show an out-of-range value that was clamped
        // back to the current one; refresh it without touching the document.
        switch (index) {
        case 0: emit marginLChanged(); break;
        case 1: emit marginRChanged(); break;
        default: emit marginVChanged(); break;
        }
        return;
    }
    commitMetadata(description, field_key, targets);
    switch (index) {
    case 0: emit marginLChanged(); break;
    case 1: emit marginRChanged(); break;
    default: emit marginVChanged(); break;
    }
    emit mixChanged();
}

void EditBoxViewModel::setMarginL(int value) {
    applyMargin(0, value, kFieldMarginL, QStringLiteral("Edit left margin"));
}

void EditBoxViewModel::setMarginR(int value) {
    applyMargin(1, value, kFieldMarginR, QStringLiteral("Edit right margin"));
}

void EditBoxViewModel::setMarginV(int value) {
    applyMargin(2, value, kFieldMarginV, QStringLiteral("Edit vertical margin"));
}

// ---------------------------------------------------------------------------
// Multi-selection mixed-value indicators
// ---------------------------------------------------------------------------

bool EditBoxViewModel::styleMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Style.get();
    });
}

bool EditBoxViewModel::actorMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Actor.get();
    });
}

bool EditBoxViewModel::effectMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Effect.get();
    });
}

bool EditBoxViewModel::layerMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Layer;
    });
}

bool EditBoxViewModel::marginLMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Margin[0];
    });
}

bool EditBoxViewModel::marginRMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Margin[1];
    });
}

bool EditBoxViewModel::marginVMixed() const {
    return mixedField(metadataTargets(), [](AssDialogue *line) {
        return line->Margin[2];
    });
}

// ---------------------------------------------------------------------------
// Show Original
// ---------------------------------------------------------------------------

void EditBoxViewModel::captureOriginalText(bool force) {
    AssDialogue *line = active();
    if (!line) {
        original_line_id_ = -1;
        if (!original_text_.isEmpty()) {
            original_text_.clear();
            emit originalTextChanged();
        }
        return;
    }

    // SubsEditBox uses Project's InitialLineState: the text is captured when a
    // different line becomes active and is not touched while that line is
    // edited. Line Ids are globally unique, so they identify the capture even
    // after an undo swapped in fresh AssDialogue copies.
    if (!force && line->Id == original_line_id_)
        return;
    original_line_id_ = line->Id;
    const QString text = toQString(line->Text.get());
    if (text == original_text_)
        return;
    original_text_ = text;
    emit originalTextChanged();
}

void EditBoxViewModel::setShowOriginal(bool value) {
    if (value == show_original_)
        return;
    show_original_ = value;
    // The wx frontend stores this outside the Edit Box group.
    if (config::opt)
        OPT_SET("Subtitle/Show Original")->SetBool(value);
    emit showOriginalChanged();
}

void EditBoxViewModel::handleDocumentReload() {
    resetCoalescing();
    refreshAvailableStyles();
    captureOriginalText(true);
    refreshFrameModeAvailability();
}

// ---------------------------------------------------------------------------
// Edit Style
// ---------------------------------------------------------------------------

void EditBoxViewModel::editActiveStyle() {
    AssDialogue *line = active();
    if (!line || !styles_vm_)
        return;
    const QString style_name = toQString(line->Style.get());
    const int index = styles_vm_->styleNames().indexOf(style_name);
    if (index < 0)
        return;
    styles_vm_->setCurrentIndex(index);
    emit styleEditorRequested(style_name);
}

QVariantMap EditBoxViewModel::calltipAt(const QString &text, int cursorPosition) const {
    if (!call_tips_enabled_ || text.isEmpty())
        return {{QStringLiteral("visible"), false}};
    const std::string bytes = toStdString(text);
    const int bytePos = utf16ToByteOffset(text, cursorPosition);
    const auto tokens = agi::ass::TokenizeDialogueBody(bytes, spellTemplateLine());
    const agi::Calltip tip = agi::GetCalltip(tokens, bytes, static_cast<size_t>(bytePos));
    if (!tip.text)
        return {{QStringLiteral("visible"), false}};
    return {
        {QStringLiteral("visible"), true},
        {QStringLiteral("text"), QString::fromUtf8(tip.text)},
        {QStringLiteral("highlightStart"), static_cast<int>(tip.highlight_start)},
        {QStringLiteral("highlightEnd"), static_cast<int>(tip.highlight_end)},
        {QStringLiteral("tagPosition"), byteOffsetToUtf16(text, static_cast<int>(tip.tag_position))},
    };
}

QString EditBoxViewModel::normalizeTimeText(const QString &value) const {
    return toQString(agi::Time(toStdString(value)).GetAssFormatted());
}

QString EditBoxViewModel::parsePasteTime(const QString &raw) const {
    const QString text = raw.trimmed();
    if (text.isEmpty())
        return {};
    static const QRegularExpression pattern(
        QStringLiteral("^[0-9]+(?::[0-9]+){0,2}(?:[.,][0-9]+)?$"));
    if (!pattern.match(text).hasMatch())
        return {};
    try {
        return toQString(agi::Time(toStdString(text)).GetAssFormatted());
    } catch (const std::exception &) {
        return {};
    }
}

QString EditBoxViewModel::clipboardText() const {
    if (QClipboard *cb = QGuiApplication::clipboard())
        return cb->text();
    return {};
}

void EditBoxViewModel::setClipboardText(const QString &text) const {
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
}
