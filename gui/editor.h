#pragma once
#include "brand.h"
#include "blocks.h"
#include "index.h"
#include "spell.h"
#include <QtWidgets>

// Markdown highlighting and a self-drawn caret, taken over from the writing test.
struct Markdown : QSyntaxHighlighter {
    using QSyntaxHighlighter::QSyntaxHighlighter;

    std::function<int()> typing;  // where a word is still being typed, or -1

    void highlightBlock(const QString &line) override {
        markdown(line);
        misspelled(line);
    }

    // Red waves under words neither language knows, on top of the Markdown colours.
    void misspelled(const QString &line) {
        if (!spell::on || !spell::available() || currentBlockState() != 0 || page::fenceAt(line)) return;
        const int caret = typing ? typing() : -1;
        for (const spell::Word &w : spell::words(line)) {
            if (currentBlock().position() + w.from + w.length == caret || !spell::wrong(line.mid(w.from, w.length))) continue;
            // Run by run of equal format, so that headings and bold keep theirs.
            for (qsizetype i = w.from, end = w.from + w.length; i < end;) {
                QTextCharFormat f = format(int(i));
                qsizetype n = 1;
                while (i + n < end && format(int(i + n)) == f) ++n;
                f.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                f.setUnderlineColor(QColor("#f87171"));
                setFormat(int(i), int(n), f);
                i += n;
            }
        }
    }

    void markdown(const QString &line) {
        const QColor text("#f5f5f5"), accent("#c2c2c2"), dim("#a8a8a8"), muted("#c2c2c2");
        // The block state holds the open fence: its length, negative for tildes, 0 for none.
        const int before = previousBlockState() == -1 ? 0 : previousBlockState();  // -1: no block before
        const auto fence = page::fenceAt(line);
        int after = before;
        if (before) {
            if (fence && fence->bare && fence->mark == (before < 0 ? '~' : '`') && fence->length >= qAbs(before)) after = 0;
        } else if (fence) {
            after = int(qMin(fence->length, qsizetype(1000))) * (fence->mark == '~' ? -1 : 1);
        }
        setCurrentBlockState(after);

        QTextCharFormat code;
        code.setForeground(muted);
        code.setBackground(QColor("#111111"));
        if (before || after) { setFormat(0, line.size(), code); return; }

        QTextCharFormat mark;
        mark.setForeground(dim);
        if (line.startsWith("<!--")) { setFormat(0, line.size(), mark); return; }

        static const QRegularExpression heading("^(#{1,6}) ");
        if (auto m = heading.match(line); m.hasMatch()) {
            const int level = m.capturedLength(1);
            QTextCharFormat h;
            const double base = document()->defaultFont().pointSizeF();  // grows with the zoom
            h.setFontPointSize((level == 1 ? 24 : level == 2 ? 19 : 15) * (base > 0 ? base / 12 : 1));
            h.setFontWeight(QFont::Bold);
            h.setForeground(text);
            setFormat(0, line.size(), h);
            h.setForeground(accent);
            setFormat(0, level, h);
            return;
        }

        QTextCharFormat bold, italic, link, done;
        bold.setFontWeight(QFont::Bold);
        italic.setFontItalic(true);
        link.setForeground(accent);
        link.setFontUnderline(true);
        done.setForeground(dim);
        done.setFontStrikeOut(true);

        const QString prose = page::withoutCode(line);  // nothing inside `code` is Markdown
        apply(prose, "^\\s*[-*] \\[[xX]\\] (.*)$", done, 1);
        apply(prose, "^\\s*([-*]( \\[[ xX]\\])?|\\d+\\.) ", link_mark(accent), 1);
        apply(prose, "\\*\\*([^*]+)\\*\\*", bold, 0);
        apply(prose, "(?<![*\\w])\\*([^*\\s][^*]*)\\*(?!\\*)", italic, 0);
        apply(prose, "\\[\\[[^\\]]+\\]\\]", link, 0);
        apply(prose, "\\*\\*|\\[\\[|\\]\\]", mark, 0);
        apply(line, "`[^`]+`", code, 0);
        apply(line, "`", mark, 0);
    }

    static QTextCharFormat link_mark(const QColor &c) {
        QTextCharFormat f;
        f.setForeground(c);
        return f;
    }

    void apply(const QString &line, const char *pattern, const QTextCharFormat &format, int group) {
        auto found = QRegularExpression(pattern).globalMatch(line);
        while (found.hasNext()) {
            auto m = found.next();
            setFormat(m.capturedStart(group), m.capturedLength(group), format);
        }
    }
};

// Qt's own caret leaves remnants behind when it blinks (suspected: fractional display scale),
// so draw it here and repaint the whole view on every change.
struct Editor : QTextEdit {
    QTimer blink;
    bool lit = true;

    std::function<void(int)> clicked;         // a plain click on text, with its position
    std::function<void(int)> controlClicked;  // a click with Ctrl held
    std::function<void(QMenu *)> extend;      // more entries for the right-click menu

    QString hint;               // shown, line by line, while there is no text
    Markdown *marks = nullptr;  // set by check()
    int watched = -1;           // the line the cursor was in last; a QTextBlock would not survive new text

    // The word the cursor stands behind is left alone until it is finished.
    void check(Markdown *highlighter) {
        marks = highlighter;
        marks->typing = [this] { return hasFocus() ? textCursor().position() : -1; };
        connect(this, &QTextEdit::cursorPositionChanged, this, [this] {
            const int before = watched;
            watched = textCursor().blockNumber();
            if (!spell::on || !spell::available()) return;
            const QSignalBlocker quiet(this);  // new colours are no new text
            if (before >= 0 && before != watched) recheck(before);
            recheck(watched);
        });
    }

    void recheck(int line) {
        if (const QTextBlock block = document()->findBlockByNumber(line); block.isValid()) marks->rehighlightBlock(block);
    }

    // The standard menu; on a marked word, suggestions and "add to dictionary" come first.
    QMenu *menuAt(int position) {
        QMenu *menu = spellingMenu(position);
        if (extend && !isReadOnly()) extend(menu);
        return menu;
    }

    QMenu *spellingMenu(int position) {
        QMenu *menu = createStandardContextMenu();
        const QTextBlock block = document()->findBlock(position);
        if (!spell::on || isReadOnly() || !block.isValid()) return menu;
        for (const spell::Word &w : spell::words(block.text())) {
            const int from = block.position() + int(w.from), length = int(w.length);
            const QString word = block.text().mid(w.from, w.length);
            if (position < from || position > from + length || !spell::wrong(word)) continue;
            QList<QAction *> actions;
            for (const QString &better : spell::suggest(word)) {
                auto *action = new QAction(better, menu);
                connect(action, &QAction::triggered, this, [this, from, length, word, better] {
                    QTextCursor c = textCursor();
                    c.setPosition(from);
                    c.setPosition(from + length, QTextCursor::KeepAnchor);
                    if (c.selectedText() == word) c.insertText(better);  // unless the text has moved on
                });
                actions << action;
            }
            auto *learn = new QAction(lang::t("Add \"%1\" to dictionary", "„%1“ ins Wörterbuch").arg(word), menu);
            learn->setObjectName("learn");
            connect(learn, &QAction::triggered, this, [this, word] {
                spell::learn(word);
                const QSignalBlocker quiet(this);
                if (marks) marks->rehighlight();
            });
            actions << learn;
            QAction *first = menu->actions().value(0);
            menu->insertActions(first, actions);
            menu->insertSeparator(first);
            break;
        }
        return menu;
    }

    void contextMenuEvent(QContextMenuEvent *e) override {
        std::unique_ptr<QMenu> menu(menuAt(cursorForPosition(viewport()->mapFrom(this, e->pos())).position()));
        menu->exec(e->globalPos());
    }

    void mouseReleaseEvent(QMouseEvent *e) override {
        QTextEdit::mouseReleaseEvent(e);
        if (e->button() == Qt::LeftButton && e->modifiers() == Qt::ControlModifier && controlClicked && !textCursor().hasSelection())
            controlClicked(cursorForPosition(e->position().toPoint()).position());
        if (e->button() != Qt::LeftButton || e->modifiers() || textCursor().hasSelection() || !clicked) return;
        const QTextCursor at = cursorForPosition(e->position().toPoint());
        const QPoint spot = e->position().toPoint(), found = cursorRect(at).center();
        // A click in the empty space beside a line is not a click on its last word.
        if (qAbs(spot.x() - found.x()) <= fontMetrics().horizontalAdvance('m') && qAbs(spot.y() - found.y()) <= cursorRect(at).height())
            clicked(at.position());
    }

    // A line separator would be a new line inside one block, and line numbers would no longer match.
    // Keeps pasted or dropped pictures and returns the Markdown for them, or nothing.
    std::function<std::optional<QString>(const QMimeData *)> attach;  // nothing: not a picture or file

    bool canInsertFromMimeData(const QMimeData *source) const override {
        return source->hasText() || source->hasImage() || source->hasUrls();
    }
    void paste(const QMimeData *source) { insertFromMimeData(source); }
    using QTextEdit::paste;

    void insertFromMimeData(const QMimeData *source) override {
        if (isReadOnly()) return;
        if (attach && (source->hasImage() || source->hasUrls()))
            if (const auto markdown = attach(source)) {
                if (!markdown->isEmpty()) textCursor().insertText(*markdown);
                ensureCursorVisible();
                return;
            }
        if (!source->hasText()) return;
        QString text = source->text();
        // A web address pasted over words makes them a link.
        static const QRegularExpression address("^https?://\\S+$");
        const QString chosen = textCursor().selectedText();
        static const QRegularExpression target("\\]\\([^)]*$");  // inside the () of a link
        const QString before = textCursor().block().text().left(textCursor().selectionStart() - textCursor().block().position());
        if (!chosen.isEmpty() && !chosen.contains(QChar(0x2029)) && !chosen.contains('[') && !chosen.contains(']') && !chosen.contains("://")
            && !inCode() && !target.match(before).hasMatch() && address.match(text.trimmed()).hasMatch())
            text = "[" + chosen + "](" + text.trimmed() + ")";
        text.replace("\r\n", "\n").replace('\r', '\n').replace(QChar(0x2028), '\n').replace(QChar(0x2029), '\n');
        textCursor().insertText(text);
        ensureCursorVisible();
    }
    // Page names offered after "[[", for what has been typed so far.
    std::function<QStringList(const QString &)> names;
    bool completing() const { return !offer->isHidden(); }

    bool event(QEvent *e) override {
        // Keys that belong to the window must not be taken by the text.
        if (e->type() == QEvent::ShortcutOverride) {
            const auto *k = static_cast<QKeyEvent *>(e);
            const int key = k->key();
            const bool ctrl = k->modifiers() == Qt::ControlModifier && (key == Qt::Key_K || key == Qt::Key_D || key == Qt::Key_E || key == Qt::Key_N || key == Qt::Key_Backslash);
            const bool alt = k->modifiers() == Qt::AltModifier && (key == Qt::Key_Left || key == Qt::Key_Right);
            if (ctrl || alt) {
                e->ignore();
                return false;
            }
        }
        return QTextEdit::event(e);
    }

    void keyPressEvent(QKeyEvent *e) override {
        const int key = e->key();
        const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
        if (completing()) {
            if (key == Qt::Key_Up || key == Qt::Key_Down) {
                const int next = offer->currentRow() + (key == Qt::Key_Down ? 1 : -1);
                if (next >= 0 && next < offer->count()) offer->setCurrentRow(next);
                return;
            }
            if (enter || key == Qt::Key_Tab) { accept(); return; }
            if (key == Qt::Key_Escape) { offer->hide(); return; }
        }
        if (!isReadOnly()) {
            const bool ctrl = e->modifiers() & Qt::ControlModifier;
            if (!ctrl && wrapSelection(e->text())) return;
            if (enter && ctrl) { toggleTask(); return; }
            if (ctrl && (key == Qt::Key_B || key == Qt::Key_I)) {
                blocks::insert(this, key == Qt::Key_B ? "Fett" : "Kursiv");
                return;
            }
            if (enter && (e->modifiers() & Qt::ShiftModifier)) {
                textCursor().insertBlock();
                ensureCursorVisible();
                return;
            }
            if (enter && continueList()) return;
            if ((key == Qt::Key_Tab || key == Qt::Key_Backtab) && indent(key == Qt::Key_Tab)) return;
        }
        QTextEdit::keyPressEvent(e);
        if (!isReadOnly() && (!e->text().isEmpty() || key == Qt::Key_Backspace)) suggest();
        else if (completing() && key != Qt::Key_Shift) offer->hide();
    }

    // A mark typed over selected words goes around them; the words stay selected.
    bool wrapSelection(const QString &typed) {
        static const QString open = "*`_~([\"", close = "*`_~)]\"";
        const qsizetype at = typed.size() == 1 ? open.indexOf(typed[0]) : -1;
        QTextCursor c = textCursor();
        // "]" or ")" typed where the wrapping already put one: step over it.
        if ((typed == "]" || typed == ")") && c.hasSelection() && document()->characterAt(c.selectionEnd()) == typed[0]) {
            int to = c.selectionEnd() + 1;
            c.setPosition(to);
            setTextCursor(c);
            steppedOver = to;
            return true;
        }
        if (!c.hasSelection() && (typed == "]" || typed == ")") && steppedOver == c.position() && document()->characterAt(c.position()) == typed[0]) {
            c.movePosition(QTextCursor::Right);
            setTextCursor(c);
            steppedOver = c.position();
            return true;
        }
        if (at < 0 || !c.hasSelection() || c.selectedText().contains(QChar(0x2029)) || inCode()) return false;
        const int from = c.selectionStart(), to = c.selectionEnd();
        c.beginEditBlock();
        c.setPosition(to);
        c.insertText(close[at]);
        c.setPosition(from);
        c.insertText(open[at]);
        c.endEditBlock();
        c.setPosition(from + 1);
        c.setPosition(to + 1, QTextCursor::KeepAnchor);
        setTextCursor(c);
        return true;
    }

    int steppedOver = -1;  // where the last closing mark was stepped over

    void inputMethodEvent(QInputMethodEvent *e) override {
        // Dead keys (the backtick on a German keyboard) arrive here, not as key presses.
        if (!isReadOnly() && e->preeditString().isEmpty() && wrapSelection(e->commitString())) return;
        QTextEdit::inputMethodEvent(e);
    }

    bool inCode() const {
        const QStringList lines = toPlainText().split('\n');
        return !page::prose(lines).value(textCursor().blockNumber(), true);
    }

    // Enter on a list item, task or quote starts the next one; on an empty one it ends the list.
    bool continueList() {
        QTextCursor c = textCursor();
        static const QRegularExpression mark("^(\\s*)(?:([-*+]) |(\\d{1,9})([.)]) |(>) ?)(\\[[ xX]\\] )?");
        const QString line = c.block().text();
        const auto m = mark.match(line);
        static const QRegularExpression divider("^\\s*([-*_])(\\s*\\1){2,}\\s*$");
        if (!m.hasMatch() || c.hasSelection() || c.positionInBlock() < m.capturedLength() || inCode() || divider.match(line).hasMatch()) return false;
        c.beginEditBlock();
        if (line.mid(m.capturedLength()).trimmed().isEmpty()) {
            c.movePosition(QTextCursor::StartOfBlock);
            c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        } else {
            QString next = m.captured(1);
            if (!m.captured(2).isEmpty()) next += m.captured(2) + " ";
            else if (!m.captured(3).isEmpty()) next += QString::number(m.captured(3).toLongLong() + 1) + m.captured(4) + " ";
            else next += "> ";
            if (!m.captured(6).isEmpty()) next += "[ ] ";
            c.insertBlock();
            c.insertText(next);
        }
        c.endEditBlock();
        setTextCursor(c);
        ensureCursorVisible();
        return true;
    }

    // Tab and Shift+Tab move list items in and out by two spaces.
    bool indent(bool in) {
        static const QRegularExpression item("^\\s*([-*+]|\\d+[.)]) ");
        QTextCursor c = textCursor();
        const QTextBlock first = document()->findBlock(c.selectionStart());
        // A selection that ends at the start of a line does not take that line along.
        const QTextBlock last = document()->findBlock(c.hasSelection() ? c.selectionEnd() - 1 : c.position());
        const bool lines = c.hasSelection() && first != last;  // Tab must not replace whole lines
        if ((!lines && !item.match(first.text()).hasMatch()) || inCode()) return false;
        c.beginEditBlock();
        for (QTextBlock block = first; block.isValid() && block.blockNumber() <= last.blockNumber(); block = block.next()) {
            QTextCursor line(block);
            if (in) line.insertText("  ");
            else
                for (int i = 0; i < 2 && line.block().text().startsWith(' '); ++i) line.deleteChar();
        }
        c.endEditBlock();
        return true;
    }

    // Ticks or unticks the line's task; a line that is none becomes one.
    void toggleTask() {
        static const QRegularExpression task("^\\s*[-*+] \\[([ xX])\\](?=\\s|$)"), item("^(\\s*)([-*+] |\\d+[.)] )?");
        if (inCode()) return;
        QTextCursor c(textCursor().block());
        const QString line = c.block().text();
        c.beginEditBlock();
        if (const auto m = task.match(line); m.hasMatch()) {
            c.setPosition(c.block().position() + m.capturedStart(1));
            c.deleteChar();
            c.insertText(m.captured(1) == " " ? "x" : " ");
        } else {
            const auto at = item.match(line);
            const bool bullet = !at.captured(2).isEmpty() && !at.captured(2)[0].isDigit();
            if (!bullet) {  // a task is a "-" item: a number gives way to it
                c.setPosition(c.block().position() + at.capturedLength(1));
                c.setPosition(c.block().position() + at.capturedLength(), QTextCursor::KeepAnchor);
                c.insertText("- [ ] ");
            } else {
                c.setPosition(c.block().position() + at.capturedLength());
                c.insertText("[ ] ");
            }
        }
        c.endEditBlock();
    }

    // What stands between the last "[[" and the cursor.
    std::optional<QString> partial() const {
        static const QRegularExpression open("\\[\\[([^\\]\\[|#]*)$");
        const QTextCursor c = textCursor();
        const auto m = open.match(c.block().text().left(c.positionInBlock()));
        if (!m.hasMatch() || c.hasSelection() || inCode()) return {};
        return m.captured(1);
    }

    void suggest() {
        const auto typed = names ? partial() : std::nullopt;
        const QStringList found = typed ? names(*typed) : QStringList();
        offer->clear();
        if (found.isEmpty()) {
            offer->hide();
            return;
        }
        offer->addItems(found);
        offer->setCurrentRow(0);
        const QPoint below = viewport()->mapTo(this, cursorRect().bottomLeft());
        const int height = qMin(8, int(found.size())) * (offer->fontMetrics().height() + 8) + 4;
        const int y = below.y() + height > this->height() ? below.y() - height - cursorRect().height() : below.y() + 2;
        offer->setGeometry(qMax(0, qMin(below.x(), width() - 340)), qMax(0, y), 340, height);
        offer->show();
        offer->raise();
    }

    void accept() {
        const auto typed = partial();
        const QListWidgetItem *item = offer->currentItem();
        offer->hide();
        if (!typed || !item) return;
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.setPosition(c.position() - typed->size(), QTextCursor::KeepAnchor);
        c.insertText(item->text());
        // A link that is closed further along keeps its brackets and title.
        const QString rest = c.block().text().mid(c.positionInBlock());
        const qsizetype close = rest.indexOf("]]"), another = rest.indexOf("[[");
        if (close >= 0 && (another < 0 || close < another)) {
            qsizetype name = close;
            for (const QChar mark : {QChar('|'), QChar('#')})
                if (const qsizetype at = rest.indexOf(mark); at >= 0) name = qMin(name, at);
            c.setPosition(c.position() + name, QTextCursor::KeepAnchor);
            c.removeSelectedText();
            if (rest.mid(name, 2) == "]]") c.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, 2);
        } else {
            c.insertText("]]");
        }
        c.endEditBlock();
        setTextCursor(c);
    }

    QListWidget *offer = new QListWidget(this);

    Editor() {
        offer->setObjectName("offer");
        offer->setFocusPolicy(Qt::NoFocus);
        offer->hide();
        connect(offer, &QListWidget::itemClicked, this, [this] { accept(); });
        setCursorWidth(0);
        connect(&blink, &QTimer::timeout, this, [this] { lit = !lit; viewport()->update(); });
        connect(this, &QTextEdit::cursorPositionChanged, this, [this] { restart(); });
        restart();
    }
    void restart() {
        lit = true;
        const int half = QApplication::cursorFlashTime() / 2;
        if (half > 0) blink.start(half);
        viewport()->update();
    }
    std::function<void()> focused;  // the text got the keyboard back

    void focusInEvent(QFocusEvent *e) override {
        QTextEdit::focusInEvent(e);
        restart();
        if (focused) focused();
    }
    void focusOutEvent(QFocusEvent *e) override {
        QTextEdit::focusOutEvent(e);
        offer->hide();
        viewport()->update();
        if (marks && spell::on && spell::available() && watched >= 0) {
            const QSignalBlocker quiet(this);
            recheck(watched);  // the last word is finished now
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        offer->hide();
        QTextEdit::mousePressEvent(e);
    }
    void paintEvent(QPaintEvent *e) override {
        QTextEdit::paintEvent(e);
        // Qt's own placeholder stops after the first line.
        if (document()->isEmpty() && !hint.isEmpty()) {
            QPainter p(viewport());
            brand::drawEmptyPage(p, viewport()->size());
            p.setPen(QColor("#a8a8a8"));
            const int margin = int(document()->documentMargin());
            p.drawText(viewport()->rect().adjusted(margin, margin, -margin, 0), Qt::AlignTop | Qt::TextWordWrap, hint);
        }
        if (!lit || !hasFocus()) return;
        const QRect at = cursorRect();
        QPainter(viewport()).fillRect(at.x(), at.y(), 2, at.height(), QColor("#f5f5f5"));
    }
};
