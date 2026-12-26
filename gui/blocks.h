// The Markdown building blocks behind the buttons, and the cheat sheet that shows them.
#pragma once
#include <QtWidgets>
#include "lang.h"

namespace blocks {

inline QStringList names() {
    return {"Überschrift", "Liste", "Aufgabe", "Link", "Code", "Zitat", "Trennlinie", "Tabelle", "Fett", "Kursiv"};
}

// The name shown on a block's button; the names above identify the blocks.
inline QString label(const QString &name) {
    static const QStringList english = {"Heading", "List", "Task", "Link", "Code", "Quote", "Divider", "Table", "Bold", "Italic"};
    return lang::german ? name : english.value(names().indexOf(name));
}

// Puts a block at the cursor or around the selection, as one undoable step.
inline void insert(QTextEdit *editor, const QString &name) {
    QTextCursor c = editor->textCursor();
    const int from = c.selectionStart(), to = c.selectionEnd();
    const QString selected = c.selectedText().replace(QChar(0x2029), '\n');
    int back = 0;  // how far the cursor steps back to where the text goes
    c.beginEditBlock();

    const auto prefix = [&](const QString &mark) {
        QTextDocument *doc = editor->document();
        const int first = doc->findBlock(from).blockNumber();
        // A selection that ends at the start of a line does not take that line along.
        const int last = doc->findBlock(to > from ? to - 1 : to).blockNumber();
        for (int i = first; i <= last; ++i) {
            QTextCursor line(doc->findBlockByNumber(i));
            if (mark == "# " && line.block().text().startsWith('#')) line.insertText("#");
            else line.insertText(mark);
        }
    };
    const auto wrap = [&](const QString &open, const QString &close) {
        c.insertText(open + selected + close);
        if (selected.isEmpty()) back = close.size();
    };
    // On a line of its own, with an empty line before it when text comes first.
    const auto standalone = [&](const QString &block) {
        c.setPosition(to);
        c.movePosition(QTextCursor::EndOfBlock);
        const bool empty = c.block().text().isEmpty();
        const bool below = c.block().previous().isValid() && !c.block().previous().text().isEmpty();
        c.insertText((!empty ? "\n\n" : below ? "\n" : "") + block);
    };

    if (name == "Überschrift") prefix("# ");
    else if (name == "Liste") prefix("- ");
    else if (name == "Aufgabe") prefix("- [ ] ");
    else if (name == "Zitat") prefix("> ");
    else if (name == "Link") wrap("[[", "]]");
    else if (name == "Fett") wrap("**", "**");
    else if (name == "Kursiv") wrap("*", "*");
    else if (name == "Code") {
        QTextDocument *doc = editor->document();
        const QTextBlock first = doc->findBlock(from), last = doc->findBlock(to > from ? to - 1 : to);
        const bool lines = first != last
                           || (from == first.position() && (from == to ? first.text().isEmpty() : to >= last.position() + last.length() - 1));
        if (!lines) wrap("`", "`");
        else {  // a fence only works on lines of its own
            c.setPosition(first.position());
            c.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
            const QString body = c.selectedText().replace(QChar(0x2029), '\n');
            c.insertText("```\n" + body + "\n```");
            if (body.isEmpty()) back = 4;
        }
    }
    else if (name == "Trennlinie") standalone("---\n");
    else if (name == "Tabelle") standalone(lang::t("| Column | Column |\n| --- | --- |\n|  |  |\n", "| Spalte | Spalte |\n| --- | --- |\n|  |  |\n"));

    c.endEditBlock();
    if (back) c.setPosition(c.position() - back);
    // After a prefix on the cursor's own line the editor's cursor is already right.
    if (!(name == "Überschrift" || name == "Liste" || name == "Aufgabe" || name == "Zitat")) editor->setTextCursor(c);
}

inline QString cheatSheet() {
    if (!lang::german)
        return QString::fromUtf8("Heading       # Title   ## smaller   ### smaller still\n"
               "List          - item         1. numbered\n"
               "Task          - [ ] open     - [x] done       (click the box)\n"
               "Link          [[page]]   [[project/page]]   [[page|name]]\n"
               "Bold          **important**\n"
               "Italic        *stressed*\n"
               "Code          `inline`   or a block between ``` and ```\n"
               "Quote         > said\n"
               "Divider       ---\n"
               "Table         | a | b |\n"
               "              | --- | --- |\n"
               "              | 1 | 2 |\n\n"
               "Find          Ctrl+K pages and text   Ctrl+F in page   \"#\" headings   Alt+←/→ back, forward\n"
               "Lists         \"tasks\" open   \"recent\" changed last   \"trash\" deleted   \"history\" states\n"
               "Pages         Ctrl+N new page   Ctrl+Shift+N new project   Ctrl+D today   F2 rename\n"
               "Projects      right-click the list: new, rename (F2), remove empty project\n"
               "Write         Enter continues lists   Tab indents   Ctrl+Enter ticks\n"
               "              Ctrl+B bold   Ctrl+I italic   [[ completes   paste a URL on words\n"
               "              * ` ( [ around a selection   paste or drop pictures   Ctrl+click opens a URL\n"
               "Spelling      right-click a red word: suggestions, add to dictionary\n"
               "Claude        Ctrl+J or right-click: translate, shorten, explain, correct, ask\n"
               "View          Ctrl+E reading   Ctrl+\\ focus   Ctrl +/−/0 size   F1 this sheet\n"
               "History       menu ⋯ or \"history\": earlier states\n");
    return QString::fromUtf8("Überschrift   # Titel   ## kleiner   ### noch kleiner\n"
           "Liste         - Punkt        1. nummeriert\n"
           "Aufgabe       - [ ] offen    - [x] erledigt   (Klick auf das Kästchen)\n"
           "Link          [[Seite]]   [[projekt/seite]]   [[Seite|Name]]\n"
           "Fett          **wichtig**\n"
           "Kursiv        *betont*\n"
           "Code          `im Satz`   oder ein Block zwischen ``` und ```\n"
           "Zitat         > gesagt\n"
           "Trennlinie    ---\n"
           "Tabelle       | a | b |\n"
           "              | --- | --- |\n"
           "              | 1 | 2 |\n\n"
           "Finden        Strg+K Seiten und Text   Strg+F in der Seite   „#“ Überschriften   Alt+←/→\n"
           "Listen        „aufgaben“ offen   „zuletzt“ geändert   „papierkorb“ gelöscht   „verlauf“\n"
           "Seiten        Strg+N neue Seite   Strg+Umschalt+N neues Projekt   Strg+D heute   F2 umbenennen\n"
           "Projekte      Rechtsklick in die Liste: neu, umbenennen (F2), leeres Projekt entfernen\n"
           "Schreiben     Enter führt Listen fort   Tab rückt ein   Strg+Enter hakt ab\n"
           "              Strg+B fett   Strg+I kursiv   [[ ergänzt   URL auf Wörter einfügen\n"
           "              * ` ( [ um Markiertes   Bilder einfügen oder ziehen   Strg+Klick öffnet URL\n"
           "Rechtschreib. Rechtsklick auf rotes Wort: Vorschläge, ins Wörterbuch\n"
           "Claude        Strg+J oder Rechtsklick: übersetzen, kürzen, erklären, korrigieren, fragen\n"
           "Ansicht       Strg+E lesen   Strg+\\ Fokus   Strg +/−/0 Größe   F1 dieser Zettel\n"
           "Verlauf       Menü ⋯ oder „verlauf“: frühere Stände\n");
}

}  // namespace blocks
