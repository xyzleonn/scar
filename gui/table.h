// Markdown tables, and the grid under the editor that changes them with the mouse.
#pragma once
#include "index.h"
#include "lang.h"
#include <QtWidgets>

namespace table {

struct Table {
    int first = 0, last = -1;  // lines in the page, the widths comment included
    QList<QStringList> rows;   // the first is the header
    QStringList aligns;        // the separator cells, such as "---" or "--:"
    QList<int> widths;         // in characters; empty when the page says nothing
    QString indent;            // what stands before every line, as in a list item
};

// The cells of one table line; "\|" is a bar inside a cell.
inline QStringList cells(const QString &line, bool links = true) {
    QString body = line.trimmed();
    if (body.startsWith('|')) body.remove(0, 1);
    const QString prose = page::withoutCode(body);  // "[[" inside `code` is no link
    QStringList out;
    QString cell;
    for (qsizetype i = 0; i < body.size(); ++i) {
        // The bar in [[page|title]] belongs to the link, not to the table.
        if (links && prose.mid(i, 2) == "[[") {
            const qsizetype end = prose.indexOf("]]", i + 2);
            if (end >= 0) {
                cell += body.mid(i, end + 2 - i).replace("\\|", "|");
                i = end + 1;
                continue;
            }
        }
        if (body[i] == '\\' && i + 1 < body.size() && body[i + 1] == '|') cell += body[++i];
        else if (body[i] == '|') { out << cell.trimmed(); cell.clear(); }
        else cell += body[i];
    }
    if (!cell.trimmed().isEmpty()) out << cell.trimmed();
    return out;
}

inline bool separator(const QString &line) {
    static const QRegularExpression cell("^:?-+:?$");
    const QStringList all = cells(line);
    for (const QString &c : all)
        if (!cell.match(c).hasMatch()) return false;
    return line.trimmed().startsWith('|') && !all.isEmpty();
}

// The table that line `at` belongs to.
inline std::optional<Table> find(const QStringList &lines, int at) {
    static const QRegularExpression comment("^\\s*<!-- notes:widths=([0-9,]+) -->\\s*$");
    const QList<bool> read = page::prose(lines);
    const auto row = [&](int i) { return i >= 0 && i < lines.size() && read[i] && lines[i].trimmed().startsWith('|'); };
    if (at >= 0 && at < lines.size() && read[at] && comment.match(lines[at]).hasMatch()) ++at;
    if (!row(at)) return {};
    Table t;
    t.first = t.last = at;
    while (row(t.first - 1)) --t.first;
    while (row(t.last + 1)) ++t.last;
    if (t.last == t.first || !separator(lines[t.first + 1])) return {};
    // What rewriting would damage gets no grid: indented code, uneven indentation,
    // and rows that go on without a leading bar.
    const auto indentOf = [](const QString &line) {
        qsizetype n = 0;
        while (n < line.size() && (line[n] == ' ' || line[n] == '\t')) ++n;
        return line.left(n);
    };
    t.indent = indentOf(lines[t.first]);
    if (t.indent.size() >= 4 || t.indent.contains('\t')) return {};
    for (int i = t.first; i <= t.last; ++i)
        if (indentOf(lines[i]) != t.indent) return {};
    if (t.last + 1 < lines.size() && read[t.last + 1] && lines[t.last + 1].contains('|')) return {};

    t.aligns = cells(lines[t.first + 1]);
    for (int i = t.first; i <= t.last; ++i)
        if (i != t.first + 1) {
            QStringList row = cells(lines[i]);
            // "[[" and "]]" that stand in two cells are not one link.
            if (row.size() < t.aligns.size()) {
                const QStringList apart = cells(lines[i], false);
                if (apart.size() == t.aligns.size()) row = apart;
            }
            t.rows << row;
        }
    qsizetype columns = t.aligns.size();
    for (const QStringList &r : t.rows) columns = qMax(columns, r.size());
    while (t.aligns.size() < columns) t.aligns << "---";
    for (QStringList &r : t.rows)
        while (r.size() < columns) r << "";

    if (t.first > 0 && read[t.first - 1])
        if (const auto m = comment.match(lines[t.first - 1]); m.hasMatch()) {
            for (const QString &w : m.captured(1).split(',', Qt::SkipEmptyParts)) t.widths << qBound(1, w.toInt(), 500);
            --t.first;
        }
    return t;
}

// The table as Markdown, padded so that it also reads well as plain text.
inline QStringList format(const Table &t) {
    const auto escaped = [](QString c) { return c.replace("|", "\\|"); };
    QList<int> size(t.aligns.size(), 3);
    for (const QStringList &r : t.rows)
        for (int c = 0; c < r.size(); ++c) size[c] = qMax(size[c], int(escaped(r[c]).size()));
    QStringList out;
    if (!t.widths.isEmpty()) {
        QStringList w;
        for (int width : t.widths) w << QString::number(width);
        out << t.indent + "<!-- notes:widths=" + w.join(',') + " -->";
    }
    for (int i = 0; i < t.rows.size(); ++i) {
        QString line = t.indent + "|";
        for (int c = 0; c < t.rows[i].size(); ++c) line += " " + escaped(t.rows[i][c]).leftJustified(size[c]) + " |";
        out << line;
        if (i > 0) continue;
        line = t.indent + "|";
        for (int c = 0; c < t.aligns.size(); ++c) {
            const bool left = t.aligns[c].startsWith(':'), right = t.aligns[c].endsWith(':');
            line += " " + QString(left ? ":" : "") + QString(size[c] - left - right, '-') + (right ? ":" : "") + " |";
        }
        out << line;
    }
    return out;
}

struct Grid : QTableWidget {
    bool editing() const { return state() == EditingState; }
    // Takes over what is typed into an open cell.
    void commit() {
        if (!editing()) return;
        if (QWidget *cell = indexWidget(currentIndex())) {
            commitData(cell);
            closeEditor(cell, QAbstractItemDelegate::NoHint);
        }
    }
};

// Shows the table around the cursor; every change is written back into the page.
struct Panel : QWidget {
    Grid *grid = new Grid;

    explicit Panel(QTextEdit *editor) : editor(editor) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(8, 4, 8, 4);
        layout->setSpacing(4);
        auto *buttons = new QHBoxLayout;
        const auto button = [&](const char *en, const char *de, auto action) {
            auto *b = new QPushButton;
            texts.push_back([b, en, de] { b->setText(lang::t(en, de)); });
            b->setObjectName("tool");
            b->setFocusPolicy(Qt::NoFocus);
            buttons->addWidget(b);
            connect(b, &QPushButton::clicked, this, action);
        };
        button("+ Column", "+ Spalte", [this] { addColumn(); });
        button("− Column", "− Spalte", [this] { removeColumn(); });
        button("+ Row", "+ Zeile", [this] { addRow(); });
        button("− Row", "− Zeile", [this] { removeRow(); });
        buttons->addStretch(1);
        auto *hint = new QLabel;
        texts.push_back([hint] { hint->setText(lang::t("drag headers: move · drag edges: width", "Köpfe ziehen: verschieben · Rand ziehen: Breite")); });
        buttons->addWidget(hint);
        retranslate();
        layout->addLayout(buttons);
        layout->addWidget(grid);
        grid->horizontalHeader()->setSectionsMovable(true);
        grid->verticalHeader()->setSectionsMovable(true);
        setFixedHeight(260);
        hide();

        connect(editor, &QTextEdit::cursorPositionChanged, this, [this] { sync(); });
        connect(editor, &QTextEdit::textChanged, this, [this] { sync(); });
        connect(grid, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
            change([&](Table &t) { t.rows[item->row()][item->column()] = item->text().replace('\n', ' '); });
        });
        connect(grid->horizontalHeader(), &QHeaderView::sectionResized, this, [this](int column, int, int pixels) {
            const int width = qMax(3, qRound(double(pixels) / character()));
            change([&](Table &t) {
                while (t.widths.size() < t.aligns.size()) t.widths << qRound(double(grid->columnWidth(t.widths.size())) / character());
                t.widths[column] = width;
            }, false, column);
        });
        connect(grid->horizontalHeader(), &QHeaderView::sectionMoved, this, [this](int, int from, int to) {
            if (busy) return;
            put(grid->horizontalHeader(), from, to);
            change([&](Table &t) {
                for (QStringList &r : t.rows) r.move(from, to);
                t.aligns.move(from, to);
                if (from < t.widths.size() && to < t.widths.size()) t.widths.move(from, to);
            }, true);
        });
        connect(grid->verticalHeader(), &QHeaderView::sectionMoved, this, [this](int, int from, int to) {
            if (busy) return;
            put(grid->verticalHeader(), from, to);
            change([&](Table &t) { t.rows.move(from, to); }, true);
        });
    }

    // Sets the panel's texts in the chosen language.
    void retranslate() {
        for (const auto &text : texts) text();
    }

    void sync() {
        if (busy) return;
        const QStringList lines = text();
        const auto found = editor->isReadOnly() ? std::optional<Table>() : table::find(lines, editor->textCursor().blockNumber());
        if (!found) {
            shown.reset();
            hide();
            return;
        }
        const QStringList source = lines.mid(found->first, found->last - found->first + 1);
        const bool same = shown && shown->first == found->first && this->source == source;
        shown = found;
        this->source = source;
        if (!same) fill();
        if (!grid->hasFocus() && !grid->editing()) follow();
        show();
    }

    void addColumn() {
        const int at = grid->currentColumn() < 0 ? grid->columnCount() : grid->currentColumn() + 1;
        change([&](Table &t) {
            for (int i = 0; i < t.rows.size(); ++i) t.rows[i].insert(at, i == 0 ? lang::t("Column", "Spalte") : QString());
            t.aligns.insert(at, "---");
            if (!t.widths.isEmpty()) t.widths.insert(qMin(at, int(t.widths.size())), 10);
        }, true);
    }
    void removeColumn() {
        const int at = grid->currentColumn() < 0 ? grid->columnCount() - 1 : grid->currentColumn();
        change([&](Table &t) {
            if (t.aligns.size() < 2) return;
            for (QStringList &r : t.rows) r.removeAt(at);
            t.aligns.removeAt(at);
            if (at < t.widths.size()) t.widths.removeAt(at);
        }, true);
    }
    void addRow() {
        const int at = grid->currentRow() < 0 ? grid->rowCount() : grid->currentRow() + 1;
        change([&](Table &t) { t.rows.insert(at, QStringList(t.aligns.size(), "")); }, true);
    }
    void removeRow() {
        const int at = grid->currentRow() < 0 ? grid->rowCount() - 1 : grid->currentRow();
        change([&](Table &t) {
            if (at > 0) t.rows.removeAt(at);
        }, true);
    }

private:
    QTextEdit *editor;
    std::vector<std::function<void()>> texts;
    std::optional<Table> shown;
    QStringList source;  // the page's lines that `shown` was read from
    bool busy = false;
    int resized = -1, revision = -1;  // the last width change, so one drag is one undo step

    // Which cell the editor's cursor stands in.
    void follow() {
        const QTextCursor at = editor->textCursor();
        int row = at.blockNumber() - shown->first - (shown->widths.isEmpty() ? 0 : 1);
        if (row < 0) return;
        row = row < 2 ? 0 : row - 1;  // the separator line belongs to the header
        static const QRegularExpression bar("(?<!\\\\)\\|");
        static const QRegularExpression link("\\[\\[[^\\]]*\\]\\]");  // its bar is not a cell border
        const int column = at.block().text().left(at.positionInBlock()).remove(link).count(bar) - 1;
        const bool was = busy;
        busy = true;
        grid->setCurrentCell(qMin(row, grid->rowCount() - 1), qBound(0, column, grid->columnCount() - 1));
        busy = was;
    }

    int character() const { return qMax(1, QFontMetrics(grid->font()).horizontalAdvance('m')); }

    QStringList text() const {
        QString t = editor->document()->toRawText();
        t.replace(QChar(0x2029), '\n');
        t.replace(QChar(0x2028), '\n');
        return t.split('\n');
    }

    // The header shows the new order already; take it back so that the refilled cells are not moved twice.
    void put(QHeaderView *header, int from, int to) {
        busy = true;
        header->moveSection(to, from);
        busy = false;
    }

    template <class Edit>
    void change(Edit edit, bool refill = false, int column = -1) {
        if (busy || !shown) return;
        Table next = *shown;
        edit(next);
        const QStringList lines = format(next);
        if (lines == source) return;
        if (text().mid(shown->first, source.size()) != source) {  // the page moved on: look again
            sync();
            return;
        }
        busy = true;
        QTextDocument *doc = editor->document();
        const QTextBlock first = doc->findBlockByNumber(shown->first);
        const QTextBlock last = doc->findBlockByNumber(shown->first + source.size() - 1);
        QTextCursor c(doc);
        c.setPosition(first.position());  // where an undo puts the cursor back
        if (column >= 0 && column == resized && doc->revision() == revision) c.joinPreviousEditBlock();
        else c.beginEditBlock();
        c.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
        c.insertText(lines.join('\n'));
        c.endEditBlock();
        resized = column;
        revision = doc->revision();

        next.last = next.first + lines.size() - 1;
        shown = next;
        source = lines;
        // Keep the editor's cursor inside the table, so that the grid stays.
        QTextCursor inside(doc->findBlockByNumber(next.first + (next.widths.isEmpty() ? 0 : 1)));
        editor->setTextCursor(inside);
        if (refill) fill();
        busy = false;
    }

    void fill() {
        const bool was = busy;
        busy = true;
        const int row = grid->currentRow(), column = grid->currentColumn();
        grid->setCurrentCell(-1, -1);
        const Table &t = *shown;
        grid->setRowCount(t.rows.size());
        grid->setColumnCount(t.aligns.size());
        for (int r = 0; r < t.rows.size(); ++r)
            for (int c = 0; c < t.aligns.size(); ++c) grid->setItem(r, c, new QTableWidgetItem(t.rows[r][c]));
        for (int c = 0; c < t.aligns.size(); ++c)
            grid->setColumnWidth(c, character() * (c < t.widths.size() ? t.widths[c] : 14));
        if (row >= 0 && column >= 0) grid->setCurrentCell(qMin(row, grid->rowCount() - 1), qMin(column, grid->columnCount() - 1));
        busy = was;
    }
};

}  // namespace table
