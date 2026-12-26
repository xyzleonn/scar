#include "window.h"
#include <QtNetwork>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void put(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(bytes);
}
static QByteArray get(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<missing>");
}

static void storeTests() {
    QTemporaryDir tmp, outside;
    const QString root = tmp.path();
    put(root + "/p/a.md", "eins");
    put(root + "/p/b.txt", "x");
    put(root + "/p/.c.md", "x");
    put(root + "/lose.md", "x");
    put(root + "/.history/x.md", "x");
    put(outside.path() + "/geheim.md", "geheim");
    QFile::link(outside.path() + "/geheim.md", root + "/p/link.md");
    QFile::link(outside.path(), root + "/ordner");

    const store::Listing all = store::list(root);
    CHECK(all.keys() == QStringList{"p"});
    CHECK(all.value("p") == QStringList{"a"});
    CHECK(store::list(root + "/fehlt").isEmpty());

    QString err;
    for (const char *bad : {"", "a", "../x", "/etc/passwd", "p/.h", "p/a/b", "p/", ".p/a", "p\\a/b", "p/a\nb"})
        CHECK(!store::parse(bad).has_value());
    CHECK(store::parse("p/a.md") == std::optional<store::Ref>({"p", "a"}));

    store::Doc doc;
    CHECK(!store::load(root, {"p", "link"}, doc, err));
    CHECK(!store::load(root, {"ordner", "geheim"}, doc, err));
    CHECK(!store::create(root, {"ordner", "neu"}, "", err));
    CHECK(!store::create(root, {"p", "a"}, "zwei", err));
    CHECK(get(root + "/p/a.md") == "eins");
    CHECK(store::create(root, {"neu", "seite"}, "", err));
    CHECK(get(root + "/neu/seite.md") == "");

    // What the file had survives a save: byte order mark, CRLF, non-breaking space.
    const QByteArray original = "\xEF\xBB\xBF" "a\xC2\xA0" "b\r\nc\r\n";
    put(root + "/p/w.md", original);
    CHECK(store::load(root, {"p", "w"}, doc, err));
    CHECK(doc.text == QString::fromUtf8("a\xC2\xA0" "b\nc\n"));
    CHECK(store::save(root, {"p", "w"}, doc, doc.text, err) == store::Saved);
    CHECK(get(root + "/p/w.md") == original);

    put(root + "/p/kaputt.md", "\xff\xfe");
    CHECK(!store::load(root, {"p", "kaputt"}, doc, err));

    QFile::setPermissions(root + "/p/a.md", QFile::ReadOwner | QFile::WriteOwner);
    const auto mode = QFile::permissions(root + "/p/a.md");
    CHECK(store::load(root, {"p", "a"}, doc, err));
    CHECK(store::save(root, {"p", "a"}, doc, "neu", err) == store::Saved);
    CHECK(get(root + "/p/a.md") == "neu");
    CHECK(QFile::permissions(root + "/p/a.md") == mode);

    put(root + "/p/a.md", "von aussen");
    CHECK(store::save(root, {"p", "a"}, doc, "meins", err) == store::Conflict);
    CHECK(get(root + "/p/a.md") == "von aussen");
    QFile::remove(root + "/p/a.md");
    CHECK(store::save(root, {"p", "a"}, doc, "meins", err) == store::Conflict);
    CHECK(get(root + "/p/a.md") == "<missing>");

    put(root + "/p/ro.md", "fest");
    QFile::setPermissions(root + "/p/ro.md", QFile::ReadOwner);
    CHECK(store::load(root, {"p", "ro"}, doc, err));
    CHECK(store::save(root, {"p", "ro"}, doc, "x", err) == store::Failed);
    CHECK(get(root + "/p/ro.md") == "fest");

    const auto copy = store::saveCopy(root, {"p", "w"}, "mein stand", err);
    CHECK(copy && copy->page == "w (conflict)" && get(root + "/p/w (conflict).md") == "mein stand");
    const auto second = store::saveCopy(root, {"p", "w"}, "noch einer", err);
    CHECK(second && second->page == "w (conflict 2)");
}

static void windowTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "eins\r\n");
    put(root + "/p/b.md", "zwei");

    Window w(root);
    CHECK(w.open({"p", "a"}));
    CHECK(w.flush());
    CHECK(get(root + "/p/a.md") == "eins\r\n");  // opening never rewrites

    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText("x");
    CHECK(w.flush());
    CHECK(get(root + "/p/a.md") == "eins\r\nx");

    put(root + "/p/a.md", "frisch");  // nothing unsaved: take it
    w.tick();
    CHECK(w.editor->toPlainText() == "frisch");
    CHECK(!w.conflicted());

    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText(" meins");
    put(root + "/p/a.md", "fremd");
    w.tick();
    CHECK(w.conflicted());
    CHECK(!w.flush());
    CHECK(get(root + "/p/a.md") == "fremd");

    CHECK(w.open({"p", "b"}));  // leaving a conflict keeps my text in a copy
    CHECK(get(root + "/p/a.md") == "fremd");
    CHECK(get(root + "/p/a (conflict).md") == "frisch meins");
    CHECK(!w.conflicted());

    CHECK(w.open({"p", "a"}));
    w.editor->selectAll();
    w.editor->insertPlainText("mein neuer");
    put(root + "/p/a.md", "wieder fremd");
    w.tick();
    w.keepMine();
    CHECK(get(root + "/p/a.md") == "mein neuer");
    CHECK(!w.conflicted());

    w.editor->insertPlainText("!");
    put(root + "/p/a.md", "dritter");
    w.tick();
    w.takeTheirs();
    CHECK(w.editor->toPlainText() == "dritter");

    QFile::remove(root + "/p/a.md");
    w.tick();
    w.tick();
    CHECK(!w.current().has_value());
    CHECK(get(root + "/p/a.md") == "<missing>");

    CHECK(w.createPage("neu/seite"));
    CHECK(w.current() == std::optional<store::Ref>({"neu", "seite"}));
    CHECK(!w.createPage("p/b"));
    CHECK(get(root + "/p/b.md") == "zwei");
}

static void reviewTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path(), path = root + "/p/a.md";
    put(path, "eins\n");

    // An outside rewrite of a saved page can be taken back.
    Window w(root);
    CHECK(w.open({"p", "a"}));
    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText("mein Absatz");
    CHECK(w.flush());
    put(path, "eins\n");
    w.tick();
    CHECK(w.editor->toPlainText() == "eins\n");
    w.editor->undo();
    CHECK(w.editor->toPlainText() == "eins\nmein Absatz");
    CHECK(w.flush());
    CHECK(get(path) == "eins\nmein Absatz");

    // Typing goes on in the same sentence when text is added around it.
    put(path, "oben\nich will\nunten\n");
    w.tick();
    QTextCursor c = w.editor->textCursor();
    c.setPosition(QString("oben\nich will").size());
    w.editor->setTextCursor(c);
    put(path, "# Titel\noben\nich will\nunten\nneu am Ende\n");
    w.tick();
    w.editor->insertPlainText(" weiter");
    CHECK(w.editor->toPlainText() == "# Titel\noben\nich will weiter\nunten\nneu am Ende\n");
    CHECK(w.flush());

    // Moving through the list with the keyboard leaves the focus there.
    put(root + "/p/b.md", "zwei");
    w.tick();
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    w.tree->setFocus();
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(w.tree, &down);
    CHECK(w.current() == std::optional<store::Ref>({"p", "b"}));
    CHECK(QApplication::focusWidget() == w.tree);

    // A write error offers no way to throw the text away.
    QFile::setPermissions(root + "/p/b.md", QFile::ReadOwner);
    w.editor->insertPlainText("neu ");
    CHECK(!w.flush());
    CHECK(w.theirs->isHidden());
    w.takeTheirs();
    CHECK(w.editor->toPlainText().contains("neu "));
    QFile::setPermissions(root + "/p/b.md", QFile::ReadOwner | QFile::WriteOwner);
    w.keepMine();
    CHECK(!w.conflicted());
    CHECK(get(root + "/p/b.md").contains("neu "));

    // "Keep mine" does not overwrite a version that appeared after the question.
    w.editor->insertPlainText("noch ");
    put(root + "/p/b.md", "fremd eins");
    w.tick();
    CHECK(!w.theirs->isHidden());
    put(root + "/p/b.md", "fremd zwei");
    w.keepMine();
    CHECK(get(root + "/p/b.md") == "fremd zwei");
    CHECK(w.conflicted());
    w.keepMine();
    CHECK(get(root + "/p/b.md").contains("noch "));
}

static void minorTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path(), path = root + "/p/a.md";
    QString err;
    store::Doc doc;

    // Unusual line ends and a second byte order mark survive an edit elsewhere.
    const QByteArray odd = "\xEF\xBB\xBF\xEF\xBB\xBF" "a\r\nb\nc\rd\xE2\x80\xA8" "e\r\nf";
    put(path, odd);
    {
        Window w(root);
        CHECK(w.open({"p", "a"}));
        w.editor->moveCursor(QTextCursor::End);
        w.editor->insertPlainText("!");
        CHECK(w.flush());
        CHECK(get(path) == odd + "!");
        w.editor->insertPlainText("\ng");
        CHECK(w.flush());
        CHECK(get(path) == odd + "!\r\ng");
    }

    // A writer that deletes and recreates the file does not close the page.
    put(path, "eins");
    Window w(root);
    CHECK(w.open({"p", "a"}));
    QFile::remove(path);
    w.tick();
    CHECK(w.current().has_value());
    put(path, "zwei");
    w.tick();
    CHECK(w.editor->toPlainText() == "zwei");

    // The warning goes away when the file is back to what it was.
    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText(" meins");
    put(path, "fremd");
    w.tick();
    CHECK(w.conflicted());
    put(path, "zwei");
    w.tick();
    CHECK(!w.conflicted());
    CHECK(get(path) == "zwei meins");

    // A failed save is retried by itself.
    QFile::setPermissions(path, QFile::ReadOwner);
    w.editor->insertPlainText("!");
    CHECK(!w.flush());
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    w.tick();
    CHECK(!w.conflicted());
    CHECK(get(path) == "zwei meins!");

    // Text that could not be saved survives a crash.
    w.editor->insertPlainText(" lokal");
    put(path, "von aussen");
    w.tick();
    CHECK(w.conflicted());
    CHECK(!w.flush());
    {
        Window after(root);
        CHECK(after.open({"p", "a"}));
        CHECK(after.editor->toPlainText() == "zwei meins! lokal");
        CHECK(after.conflicted());
        CHECK(!after.flush());
        CHECK(get(path) == "von aussen");
        after.keepMine();
        CHECK(get(path) == "zwei meins! lokal");
        CHECK(!after.conflicted());
    }
    Window again(root);
    CHECK(again.open({"p", "a"}));
    CHECK(!again.conflicted());

    // After a copy of a deleted page the message still names the copy.
    again.editor->insertPlainText("rest ");
    QFile::remove(path);
    again.tick();
    again.keepCopy();
    CHECK(!again.current().has_value());
    CHECK(again.statusBar()->currentMessage().contains("a (conflict)"));

    // Very long names still get a copy.
    const QString longName(120, QChar(0x00e4));  // 240 bytes
    CHECK(store::create(root, {"p", longName}, "x", err));
    const auto copy = store::saveCopy(root, {"p", longName}, "mein", err);
    CHECK(copy && get(store::pathOf(root, *copy)) == "mein");

    // A lock held elsewhere does not freeze the window for good.
    CHECK(store::create(root, {"p", "l"}, "x", err));
    CHECK(store::load(root, {"p", "l"}, doc, err));
    {
        store::Lock other(root);
        QElapsedTimer t;
        t.start();
        CHECK(store::save(root, {"p", "l"}, doc, "y", err) == store::Failed);
        CHECK(t.elapsed() < 5000);
    }

    // A bare name lands in the current project.
    CHECK(again.open({"p", "l"}));
    CHECK(again.createPage("solo"));
    CHECK(again.current() == std::optional<store::Ref>({"p", "solo"}));

    // Leaving a page that cannot be saved keeps the text in a copy.
    QFile::setPermissions(root + "/p/solo.md", QFile::ReadOwner);
    again.editor->insertPlainText("nicht weg");
    CHECK(again.leave());
    CHECK(get(root + "/p/solo (conflict).md") == "nicht weg");
}

static void stage3Tests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "Hallo [[b]] und [[fehlt|neu]]\n- [ ] erledige `[[code]]`\n```\n[[zaun]]\n```\n");
    put(root + "/p/b.md", "Welt\nzweite Zeile mit Wort\n");
    put(root + "/q/b.md", "[[p/a]]\n");

    CHECK(page::links(QString::fromUtf8(get(root + "/p/a.md"))) == (QStringList{"b", "fehlt"}));
    CHECK(page::links("[[b.md]] [[b#x]] ``y [[z]]``") == QStringList{"b"});
    const store::Listing all = store::list(root);
    CHECK(page::resolve(all, {"p", "a"}, "b") == std::optional<store::Ref>({"p", "b"}));
    CHECK(page::resolve(all, {"q", "x"}, "b") == std::optional<store::Ref>({"q", "b"}));
    CHECK(page::resolve(all, {"p", "a"}, "q/b") == std::optional<store::Ref>({"q", "b"}));
    CHECK(!page::resolve(all, {"p", "a"}, "nix"));
    CHECK(page::backlinks(root, {"p", "a"}) == QStringList{"q/b"});

    Window w(root);
    CHECK(w.open({"p", "a"}));
    CHECK(w.back->text().contains("q/b"));

    // The search field finds page names and text; choosing a hit goes to its line.
    w.search->setText("wort");
    CHECK(w.results->count() == 1);
    CHECK(!w.results->isHidden());
    w.activate(0);
    CHECK(w.current() == std::optional<store::Ref>({"p", "b"}));
    CHECK(w.editor->textCursor().blockNumber() == 1);
    CHECK(w.search->text().isEmpty());
    CHECK(w.results->isHidden());
    w.search->setText("neu p/idee");  // a command: new page
    CHECK(w.results->count() >= 1);
    w.activate(0);
    CHECK(w.current() == std::optional<store::Ref>({"p", "idee"}));

    // Clicking a task's box ticks it; clicking a link follows it.
    CHECK(w.open({"p", "a"}));
    const QString text = w.editor->toPlainText();
    w.clickAt(text.indexOf("[ ]") + 1);
    CHECK(w.editor->toPlainText().contains("- [x] erledige"));
    w.clickAt(w.editor->toPlainText().indexOf("[x]") + 1);
    CHECK(w.editor->toPlainText() == text);
    w.clickAt(text.indexOf("erledige") + 2);  // ordinary text: nothing happens
    CHECK(w.editor->toPlainText() == text);
    w.clickAt(text.indexOf("code") + 1);  // inside code: nothing happens
    CHECK(w.current() == std::optional<store::Ref>({"p", "a"}));
    w.clickAt(text.indexOf("[[b]]") + 2);
    CHECK(w.current() == std::optional<store::Ref>({"p", "b"}));
    CHECK(w.open({"p", "a"}));
    w.clickAt(text.indexOf("fehlt") + 1);  // a missing page is created
    CHECK(w.current() == std::optional<store::Ref>({"p", "fehlt"}));
    CHECK(get(root + "/p/fehlt.md") == "");

    // `notes open` talks to the window through a socket only this user can use.
    CHECK(w.serve());
    CHECK((QFile::permissions(root + "/.socket") & (QFile::ReadOther | QFile::WriteOther)) == 0);
    QLocalSocket client;
    client.connectToServer(root + "/.socket");
    CHECK(client.waitForConnected(1000));
    client.write("q/b\n");
    client.flush();
    client.disconnectFromServer();
    for (int i = 0; i < 50 && w.current() != std::optional<store::Ref>({"q", "b"}); ++i) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    CHECK(w.current() == std::optional<store::Ref>({"q", "b"}));
    Window second(root);
    CHECK(!second.serve());  // the first window keeps the socket
}

static void stage4Tests() {
    QTextEdit e;
    const auto run = [&](const QString &before, int from, int to, const QString &block) {
        e.setPlainText(before);
        QTextCursor c = e.textCursor();
        c.setPosition(from);
        c.setPosition(to, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        blocks::insert(&e, block);
        return e.toPlainText();
    };
    CHECK(run("Titel", 2, 2, "Überschrift") == "# Titel");
    CHECK(run("# Titel", 3, 3, "Überschrift") == "## Titel");
    CHECK(run("a\nb\nc", 0, 3, "Liste") == "- a\n- b\nc");
    CHECK(run("", 0, 0, "Aufgabe") == "- [ ] ");
    CHECK(run("a", 0, 0, "Zitat") == "> a");
    CHECK(run("siehe Ziel jetzt", 6, 10, "Link") == "siehe [[Ziel]] jetzt");
    CHECK(run("ab", 0, 2, "Fett") == "**ab**");
    CHECK(run("ab", 0, 2, "Kursiv") == "*ab*");
    CHECK(run("x = 1", 0, 5, "Code") == "```\nx = 1\n```");
    CHECK(run("vorher", 6, 6, "Trennlinie") == "vorher\n\n---\n");
    CHECK(run("", 0, 0, "Tabelle") == "| Column | Column |\n| --- | --- |\n|  |  |\n");
    CHECK(run("text", 4, 4, "Tabelle") == "text\n\n| Column | Column |\n| --- | --- |\n|  |  |\n");

    // With nothing selected the cursor lands where the text goes.
    CHECK(run("", 0, 0, "Link") == "[[]]" && e.textCursor().position() == 2);
    CHECK(run("", 0, 0, "Fett") == "****" && e.textCursor().position() == 2);
    CHECK(run("", 0, 0, "Code") == "```\n\n```" && e.textCursor().position() == 4);

    // One undo takes a whole block back.
    run("a\nb", 0, 3, "Liste");
    e.undo();
    CHECK(e.toPlainText() == "a\nb");

    for (const QString &name : blocks::names()) CHECK(blocks::cheatSheet().contains(blocks::label(name)));

    QTemporaryDir tmp;
    Window w(tmp.path());
    CHECK(w.sheet->isHidden());
    w.search->setText("spick");
    CHECK(w.results->count() == 1);
    w.activate(0);
    CHECK(!w.sheet->isHidden());

    // Blocks do nothing while no page is open.
    w.insertBlock("Liste");
    CHECK(w.editor->toPlainText().isEmpty());
    CHECK(w.createPage("p/a"));
    w.insertBlock("Liste");
    CHECK(w.editor->toPlainText() == "- ");
}

static void stage5Tests() {
    const QStringList lines{"Text", "<!-- notes:widths=8,20 -->", "| Name | Wert |", "|:-----|-----:|", "| a \\| b | 2 |", "| c |", "", "```", "| x |", "| - |", "```"};
    const auto t = table::find(lines, 4);
    CHECK(t && t->first == 1 && t->last == 5);
    CHECK(t && t->widths == (QList<int>{8, 20}));
    CHECK(t && t->rows == (QList<QStringList>{{"Name", "Wert"}, {"a | b", "2"}, {"c", ""}}));
    CHECK(t && t->aligns == (QStringList{":-----", "-----:"}));
    CHECK(table::find(lines, 1).has_value());
    CHECK(!table::find(lines, 0));
    CHECK(!table::find(lines, 8));  // inside a code block
    CHECK(!table::find({"| no separator |", "| x |"}, 0));
    if (t) CHECK(table::format(*t) == (QStringList{"<!-- notes:widths=8,20 -->", "| Name   | Wert |", "| :----- | ---: |", "| a \\| b | 2    |", "| c      |      |"}));

    QTemporaryDir tmp;
    const QString root = tmp.path(), path = root + "/p/t.md";
    put(path, "davor\n\n| Name | Wert |\n| --- | --- |\n| a | 1 |\n\ndanach\n");
    Window w(root);
    w.show();
    CHECK(w.open({"p", "t"}));
    CHECK(w.grid->isHidden());
    w.goToLine(2);
    CHECK(!w.grid->isHidden());
    CHECK(w.grid->grid->rowCount() == 2 && w.grid->grid->columnCount() == 2);
    const auto text = [&] { return w.editor->toPlainText(); };
    const QString before = text();
    CHECK(before == "davor\n\n| Name | Wert |\n| --- | --- |\n| a | 1 |\n\ndanach\n");  // looking changes nothing

    // Typing in a cell changes the page; one undo takes it back.
    w.grid->grid->item(1, 1)->setText("7|8");
    CHECK(text().contains("| a    | 7\\|8 |"));
    CHECK(text().startsWith("davor\n\n|") && text().endsWith("\n\ndanach\n"));
    w.editor->undo();
    CHECK(text() == before);
    CHECK(!w.grid->isHidden());
    CHECK(w.grid->grid->item(1, 1)->text() == "1");

    // A dragged width is remembered above the table and comes back.
    const int character = QFontMetrics(w.grid->grid->font()).horizontalAdvance('m');
    w.grid->grid->setColumnWidth(0, 25 * character);
    w.grid->grid->setColumnWidth(0, 30 * character);
    CHECK(text().contains("<!-- notes:widths=30,"));
    CHECK(text().count("notes:widths") == 1);
    CHECK(w.flush());
    {
        Window other(root);
        other.show();
        CHECK(other.open({"p", "t"}));
        other.goToLine(3);
        CHECK(other.grid->grid->columnWidth(0) == 30 * character);
    }

    // Dragging a column or a row header reorders them.
    w.grid->grid->horizontalHeader()->moveSection(0, 1);
    CHECK(text().contains("| Wert | Name"));
    CHECK(text().contains("notes:widths=") && !text().contains("notes:widths=30,"));
    CHECK(w.grid->grid->horizontalHeader()->visualIndex(0) == 0);
    CHECK(w.grid->grid->item(0, 0)->text() == "Wert");

    w.grid->grid->setCurrentCell(1, 0);
    w.grid->addRow();
    CHECK(w.grid->grid->rowCount() == 3);
    w.grid->grid->item(2, 0)->setText("neu");
    w.grid->grid->verticalHeader()->moveSection(2, 1);
    CHECK(text().indexOf("neu") < text().indexOf("| 1"));
    w.grid->grid->setCurrentCell(1, 0);
    w.grid->removeRow();
    CHECK(!text().contains("neu"));
    w.grid->grid->setCurrentCell(0, 0);
    w.grid->removeRow();  // the header stays
    CHECK(w.grid->grid->rowCount() == 2);
    w.grid->addColumn();
    CHECK(w.grid->grid->columnCount() == 3);
    w.grid->removeColumn();
    w.grid->removeColumn();
    w.grid->removeColumn();  // one column stays
    CHECK(w.grid->grid->columnCount() == 1);
    CHECK(text().startsWith("davor\n\n") && text().endsWith("\n\ndanach\n"));

    w.goToLine(0);
    CHECK(w.grid->isHidden());
}

static void stage6Tests() {
    using history::merge;
    const auto is = [](std::optional<QString> got, const char *want) { return got && *got == QString(want); };
    CHECK(is(merge("a\nb\nc", "A\nb\nc", "a\nb\nC"), "A\nb\nC"));
    CHECK(is(merge("a\nb\n", "a\nb\n", "a\nx\nb\n"), "a\nx\nb\n"));
    CHECK(is(merge("a", "b", "b"), "b"));
    // One side only added lines next to the line the other one changed.
    CHECK(is(merge("a\n", "a mein\n", "a\nneu\n"), "a mein\nneu\n"));
    CHECK(is(merge("a\nb\n", "a\nb mein\n", "a\nneu\nb\n"), "a\nneu\nb mein\n"));
    CHECK(!merge("a", "b", "c"));
    CHECK(!merge("a\nb\n", "a\n", "a\nb!\n"));  // deleted here, changed there
    CHECK(!merge("", "x", "y"));

    QTemporaryDir tmp;
    const QString root = tmp.path(), path = root + "/p/a.md";
    const store::Ref a{"p", "a"};
    history::keep(root, a, "eins");
    history::keep(root, a, "eins");
    history::keep(root, a, "zwei");
    CHECK(history::states(root, a).size() == 2);
    CHECK(history::read(root, a, history::states(root, a).value(0)) == std::optional<QByteArray>("zwei"));
    CHECK(!history::read(root, a, "../../x"));
    QDir(root + "/.history").removeRecursively();

    const auto kept = [&](const QByteArray &bytes) {
        for (const QString &id : history::states(root, a))
            if (history::read(root, a, id) == std::optional<QByteArray>(bytes)) return true;
        return false;
    };
    put(path, "eins\nzwei\ndrei\n");
    Window w(root);
    CHECK(w.open(a));
    const auto type = [&](const char *after, const char *what) {
        QTextCursor c = w.editor->textCursor();
        c.setPosition(w.editor->toPlainText().indexOf(after) + int(qstrlen(after)));
        w.editor->setTextCursor(c);
        w.editor->insertPlainText(what);
    };

    // Typing in one place while someone else changes another: both stay.
    type("eins", " meins");
    put(path, "eins\nzwei\ndrei fremd\n");
    w.tick();
    CHECK(!w.conflicted());
    CHECK(get(path) == "eins meins\nzwei\ndrei fremd\n");
    CHECK(w.editor->toPlainText() == "eins meins\nzwei\ndrei fremd\n");
    CHECK(kept("eins\nzwei\ndrei\n"));
    CHECK(kept("eins\nzwei\ndrei fremd\n"));

    // The same when the save notices it first.
    type("zwei", " auch");
    put(path, "eins meins\nzwei\ndrei fremd\nvier\n");
    CHECK(w.flush());
    CHECK(get(path) == "eins meins\nzwei auch\ndrei fremd\nvier\n");

    // Overwriting a conflicting version keeps it in the history.
    type("vier", " mein");
    put(path, "eins meins\nzwei auch\ndrei fremd\nvier sein\n");
    w.tick();
    CHECK(w.conflicted());
    w.keepMine();
    CHECK(get(path) == "eins meins\nzwei auch\ndrei fremd\nvier mein\n");
    CHECK(kept("eins meins\nzwei auch\ndrei fremd\nvier sein\n"));

    // The history is offered in the search field and brings a state back.
    w.search->setText("verlauf");
    CHECK(w.results->count() >= 3);
    w.restoreState(history::states(root, a).value(0));
    CHECK(w.editor->toPlainText() == "eins meins\nzwei auch\ndrei fremd\nvier sein\n");
    w.editor->undo();
    CHECK(w.editor->toPlainText() == "eins meins\nzwei auch\ndrei fremd\nvier mein\n");
}

static void finalTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path(), path = root + "/p/a.md";
    const QByteArray table = "oben\n\n| A | B |\n| --- | --- |\n| 1 | 2 |\n\nwichtig danach\nzweite\n";
    const store::Ref a{"p", "a"};
    const auto kept = [&](const store::Ref &r, const QByteArray &bytes) {
        for (const QString &id : history::states(root, r))
            if (history::read(root, r, id) == std::optional<QByteArray>(bytes)) return true;
        return false;
    };

    // Shift+Enter and pasted line separators do not shift the table editor's lines.
    put(path, table);
    Window w(root);
    w.show();
    CHECK(w.open(a));
    w.editor->moveCursor(QTextCursor::Start);
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::ShiftModifier, "\r");
    QApplication::sendEvent(w.editor, &enter);
    QMimeData pasted;
    pasted.setText(QString("x") + QChar(0x2028) + "y");
    w.editor->insertFromMimeData(&pasted);
    w.goToLine(w.editor->document()->findBlock(w.editor->toPlainText().indexOf("| 1")).blockNumber());
    CHECK(!w.grid->isHidden());
    w.grid->grid->item(1, 0)->setText("neu");
    CHECK(w.editor->toPlainText().contains("wichtig danach\nzweite"));
    CHECK(w.editor->toPlainText().count("| A") == 1);
    CHECK(w.editor->toPlainText().contains("| neu |"));

    // Text in a cell that is still open is saved on leaving, and merged with an outside change.
    const auto typeInCell = [&](int row, int column, const char *what) {
        w.grid->grid->setCurrentCell(row, column);
        w.grid->grid->editItem(w.grid->grid->item(row, column));
        auto *cell = qobject_cast<QLineEdit *>(w.grid->grid->indexWidget(w.grid->grid->currentIndex()));
        CHECK(cell);
        if (cell) cell->setText(what);
    };
    put(root + "/p/b.md", "leer");
    CHECK(w.flush());
    typeInCell(1, 1, "offen");
    CHECK(w.open({"p", "b"}));
    CHECK(get(path).contains("offen"));
    put(path, table);
    CHECK(w.open(a));
    w.goToLine(4);
    typeInCell(1, 1, "getippt");
    put(path, table + "von aussen\n");
    w.tick();
    CHECK(get(path).contains("getippt") && get(path).contains("von aussen"));

    // The last typing before leaving is in the history, also for a fresh page.
    CHECK(w.createPage("p/neu"));
    w.editor->insertPlainText("erster Absatz");
    CHECK(w.flush());
    w.editor->insertPlainText(" und zweiter");
    CHECK(w.open({"p", "b"}));
    CHECK(kept({"p", "neu"}, "erster Absatz und zweiter"));

    // An empty first state can be brought back.
    CHECK(w.open({"p", "neu"}));
    CHECK(kept({"p", "neu"}, ""));
    w.restoreState(history::states(root, {"p", "neu"}).last());
    CHECK(w.editor->toPlainText().isEmpty());

    // Tables keep their indentation; what the grid would damage gets no grid.
    const QStringList inner{"- Punkt", "", "  | A | B |", "  | - | - |", "  | 1 | 2 |"};
    const auto t = table::find(inner, 2);
    CHECK(t && table::format(*t).value(0).startsWith("  | A"));
    CHECK(t && table::format(*t).value(2).startsWith("  | 1"));
    CHECK(!table::find({"    | A | B |", "    | - | - |"}, 0));
    CHECK(!table::find({"  | A |", "| - |"}, 0));
    CHECK(!table::find({"| A | B |", "| - | - |", "| 1 | 2 |", "3 | 4"}, 0));

    // The cursor's row is the one that goes, without a click into the grid.
    put(root + "/p/r.md", "| A |\n| --- |\n| eins |\n| zwei |\n");
    CHECK(w.open({"p", "r"}));
    w.goToLine(2);
    w.grid->removeRow();
    CHECK(!w.editor->toPlainText().contains("eins"));
    CHECK(w.editor->toPlainText().contains("zwei"));

    // "Code" inside a line stays inside the line.
    QTextEdit e;
    e.setPlainText("ein wort hier\n[[x]]");
    QTextCursor c = e.textCursor();
    c.setPosition(4);
    c.setPosition(8, QTextCursor::KeepAnchor);
    e.setTextCursor(c);
    blocks::insert(&e, "Code");
    CHECK(e.toPlainText() == "ein `wort` hier\n[[x]]");
    e.setPlainText("eins\nzwei");
    c = e.textCursor();
    c.setPosition(2);
    c.setPosition(7, QTextCursor::KeepAnchor);
    e.setTextCursor(c);
    blocks::insert(&e, "Code");
    CHECK(e.toPlainText() == "```\neins\nzwei\n```");

    // A backlink from a page with an apostrophe can be followed.
    QString err;
    CHECK(store::create(root, {"p", "Leon's Plan"}, "[[b]]", err));
    CHECK(w.open({"p", "b"}));
    CHECK(w.back->text().contains("href=\"p/Leon's Plan\""));

    // A link name with a non-breaking space is read as `notes` reads it.
    CHECK(page::links(QString::fromUtf8("[[\xC2\xA0" "b]]")) == QStringList{QString::fromUtf8("\xC2\xA0" "b")});

    // Words that start like a command can still be searched for.
    put(root + "/p/s.md", "neu gedacht\nverlauf der Dinge");
    w.search->setText("neu gedacht");
    CHECK(w.results->count() >= 2);
    w.search->setText("verlauf der");
    CHECK(w.results->count() >= 1);
    w.search->clear();

    // `notes open` hears whether the page was shown.
    CHECK(w.serve());
    const auto ask = [&](const char *name) {
        QLocalSocket client;
        client.connectToServer(root + "/.socket");
        client.waitForConnected(1000);
        client.write(name);
        client.write("\n");
        client.flush();
        for (int i = 0; i < 100 && !client.canReadLine(); ++i) {
            QApplication::processEvents();
            client.waitForReadyRead(10);
        }
        return client.readLine().trimmed();
    };
    CHECK(ask("p/s") == "ok");
    CHECK(ask("p/gibtsnicht") != "ok");

    // Without a copy of the outside version, "keep mine" does not overwrite it.
    CHECK(w.open({"p", "b"}));
    w.editor->selectAll();
    w.editor->insertPlainText("mein");
    put(root + "/p/b.md", "fremd");
    w.tick();
    CHECK(w.conflicted());
    QDir(root + "/.history/p/b").removeRecursively();
    put(root + "/.history/p/b", "im Weg");
    w.keepMine();
    CHECK(get(root + "/p/b.md") == "fremd");
}

static QString visibleTexts(Window &w) {
    QStringList out;
    for (QAbstractButton *b : w.findChildren<QAbstractButton *>()) out << b->text();
    for (QLabel *l : w.findChildren<QLabel *>()) out << l->text();
    for (QAction *a : w.findChildren<QAction *>()) out << a->text();
    out << w.search->placeholderText() << w.sheet->toPlainText();
    return out.join('\n');
}

static void languageTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "one");
    put(root + "/p/b.md", "[[a]]");
    const QRegularExpression german("[ÄÖÜäöüß]|\\b(Neue|Seite|Spalte|Zeile|Verlauf|Suchen|Meinen|Verlinkt|Strg|Liste|Aufgabe|Zitat|Tabelle)\\b");
    {
        Window w(root);
        CHECK(w.open({"p", "a"}));
        CHECK(w.search->placeholderText().startsWith("Search"));
        CHECK(!visibleTexts(w).contains(german));
        CHECK(visibleTexts(w).contains("Linked from: "));
        w.search->setText("new p/idea");
        CHECK(w.results->count() > 0 && w.results->item(0)->text() == "New page: p/idea");
        w.search->setText("history");
        CHECK(w.results->count() > 0 && w.results->item(0)->text().contains("lines)"));
        w.search->clear();

        auto *language = w.findChild<QAction *>("language");
        CHECK(language && language->text() == "Deutsch");
        if (language) language->trigger();
        CHECK(get(root + "/.lang") == "de\n");
        CHECK(w.search->placeholderText().startsWith("Suchen"));
        CHECK(visibleTexts(w).contains("Verlinkt von: ") && visibleTexts(w).contains("+ Spalte"));
        CHECK(visibleTexts(w).contains("Überschrift") && visibleTexts(w).contains("Meinen als Kopie"));
    }
    {
        Window w(root);  // the setting is remembered
        auto *language = w.findChild<QAction *>("language");
        CHECK(language && language->text() == "English");
        CHECK(w.search->placeholderText().startsWith("Suchen"));
        CHECK(w.open({"p", "a"}));
        w.editor->setPlainText("");
        w.insertBlock("Tabelle");
        CHECK(w.editor->toPlainText().startsWith("| Spalte |"));
        if (language) language->trigger();
        CHECK(get(root + "/.lang") == "en\n");
        CHECK(!visibleTexts(w).contains(german));
        w.editor->setPlainText("");
        w.insertBlock("Tabelle");
        CHECK(w.editor->toPlainText().startsWith("| Column |"));
    }
}

// True when some part of the highlighted line is bold.
static bool boldIn(const QString &text, int line) {
    QTextDocument doc;
    Markdown marks(&doc);
    doc.setPlainText(text);
    marks.rehighlight();
    for (const auto &range : doc.findBlockByNumber(line).layout()->formats())
        if (range.format.fontWeight() == QFont::Bold) return true;
    return false;
}

static void polishBugTests() {
    // A wikilink with a title stays one cell, and survives a rewrite of the table.
    const QStringList lines{"| a | b |", "| --- | --- |", "| [[x|name]] | 2 |"};
    const auto t = table::find(lines, 0);
    CHECK(t && t->aligns.size() == 2 && t->rows[1][0] == "[[x|name]]");
    if (t) {
        const QStringList out = table::format(*t);
        CHECK(out[2].contains("[[x\\|name]]"));
        const auto again = table::find(out, 0);
        CHECK(again && again->aligns.size() == 2 && again->rows[1][0] == "[[x|name]]");
        CHECK(page::linksInLine(out[2]).value(0).target == "x");
    }
    CHECK(page::linksInLine("[[x\\|name]]").value(0).target == "x");

    CHECK(boldIn("**x**", 0));
    CHECK(!boldIn("~~~\n**x**\n~~~", 1));
    CHECK(!boldIn("  ```\n**x**\n  ```", 1));
    CHECK(!boldIn("````\n```\n**x**\n````", 2));
    CHECK(boldIn("```\ncode\n```\n**x**", 3));
    CHECK(!boldIn("say `**x**` here", 0));

    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "needle");
    CHECK(!Window::raiseRunning(root));
    Window w(root);
    CHECK(w.serve());
    CHECK(Window::raiseRunning(root));

    // Going back to the text closes the hits.
    CHECK(w.open({"p", "a"}));
    w.search->setText("needle");
    CHECK(w.results->count() > 0);
    QFocusEvent focus(QEvent::FocusIn);
    QApplication::sendEvent(w.editor, &focus);
    CHECK(w.results->count() == 0 && w.search->text().isEmpty());
}

static void key(QWidget *to, int code, Qt::KeyboardModifiers mods = {}, const QString &text = {}) {
    QKeyEvent press(QEvent::KeyPress, code, mods, text);
    QApplication::sendEvent(to, &press);
}
// The editor's text after one key at the end of `before`.
static QString afterKey(const QString &before, int code, Qt::KeyboardModifiers mods = {}) {
    Editor e;
    e.setAcceptRichText(false);
    e.setPlainText(before);
    e.moveCursor(QTextCursor::End);
    key(&e, code, mods, code == Qt::Key_Return ? "\r" : code == Qt::Key_Tab ? "\t" : "");
    return e.toPlainText();
}
static QStringList labels(QListWidget *list) {
    QStringList out;
    for (int i = 0; i < list->count(); ++i) out << list->item(i)->text();
    return out;
}

static void editingKeyTests() {
    CHECK(afterKey("- a", Qt::Key_Return) == "- a\n- ");
    CHECK(afterKey("  * a", Qt::Key_Return) == "  * a\n  * ");
    CHECK(afterKey("9. a", Qt::Key_Return) == "9. a\n10. ");
    CHECK(afterKey("- [x] a", Qt::Key_Return) == "- [x] a\n- [ ] ");
    CHECK(afterKey("> a", Qt::Key_Return) == "> a\n> ");
    CHECK(afterKey("- [ ] ", Qt::Key_Return) == "");  // an empty item ends the list
    CHECK(afterKey("```\n- a", Qt::Key_Return) == "```\n- a\n");
    CHECK(afterKey("plain", Qt::Key_Return) == "plain\n");
    CHECK(afterKey("- a", Qt::Key_Tab) == "  - a");
    CHECK(afterKey("    - a", Qt::Key_Backtab, Qt::ShiftModifier) == "  - a");
    CHECK(afterKey("a", Qt::Key_Tab) == "a\t");
    CHECK(afterKey("- [ ] a", Qt::Key_Return, Qt::ControlModifier) == "- [x] a");
    CHECK(afterKey("- [x] a", Qt::Key_Return, Qt::ControlModifier) == "- [ ] a");
    CHECK(afterKey("- a", Qt::Key_Return, Qt::ControlModifier) == "- [ ] a");
    CHECK(afterKey("a", Qt::Key_Return, Qt::ControlModifier) == "- [ ] a");
    CHECK(afterKey("", Qt::Key_B, Qt::ControlModifier) == "****");

    Editor e;
    e.setAcceptRichText(false);
    // The window's shortcuts are not eaten by the text.
    for (const int code : {Qt::Key_K, Qt::Key_D, Qt::Key_E, Qt::Key_N}) {
        QKeyEvent override(QEvent::ShortcutOverride, code, Qt::ControlModifier);
        override.ignore();
        QApplication::sendEvent(&e, &override);
        CHECK(!override.isAccepted());
    }
    e.setPlainText("see docs");
    QTextCursor c = e.textCursor();
    c.setPosition(4);
    c.setPosition(8, QTextCursor::KeepAnchor);
    e.setTextCursor(c);
    QGuiApplication::clipboard()->setText("https://example.org/x");
    e.paste();
    CHECK(e.toPlainText() == "see [docs](https://example.org/x)");
}

static void featureTests() {
    lang::german = false;
    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/alpha.md", "# Head\n\n## Second part\n- [ ] open one\n- [x] shut\n");
    put(root + "/p/beta.md", "[[alpha]] [[alpha|A]] `[[alpha]]`\r\nend\r\n");
    put(root + "/q/gamma.md", "[[alpha]] [[p/alpha#Head]]\n");
    {
        Window w(root);
        CHECK(w.open({"p", "beta"}));
        CHECK(w.open({"p", "alpha"}));

        // Recent pages, loose names, tasks and headings from the search field.
        w.jump();
        CHECK(labels(w.results).value(0) == "p/beta");
        w.search->setText("qgm");
        CHECK(labels(w.results).contains("q/gamma"));
        w.search->setText("tasks");
        CHECK(labels(w.results).filter("open one").size() == 1 && labels(w.results).filter("shut").isEmpty());
        w.search->setText("#");
        CHECK(labels(w.results) == QStringList({"# Head", "## Second part"}));
        w.search->setText("#sec");
        CHECK(labels(w.results) == QStringList{"## Second part"});
        w.activate(0);
        CHECK(w.editor->textCursor().blockNumber() == 2);

        // Back and forward.
        w.goBack();
        CHECK(w.current() == std::optional<store::Ref>({"p", "beta"}));
        w.goForward();
        CHECK(w.current() == std::optional<store::Ref>({"p", "alpha"}));

        // A short list of hits takes little room.
        w.search->setText("tasks");
        CHECK(w.results->maximumHeight() < 80);
        w.search->clear();

        // [[ completes page names, those of the same project first.
        CHECK(w.open({"p", "alpha"}));
        CHECK(w.editor->names("").value(0) == "beta");

        CHECK(w.open({"q", "gamma"}));
        w.editor->moveCursor(QTextCursor::End);
        for (const QChar ch : QString("[[bet")) key(w.editor, 0, {}, ch);
        CHECK(w.editor->completing());
        key(w.editor, Qt::Key_Return);
        CHECK(!w.editor->completing());
        CHECK(w.editor->toPlainText().endsWith("[[p/beta]]") || w.editor->toPlainText().endsWith("[[beta]]"));
        w.editor->undo();
        CHECK(w.flush());

        // Renaming takes links and history along.
        CHECK(w.open({"p", "alpha"}));
        CHECK(w.renamePage({"p", "alpha"}, "p/omega"));
        CHECK(w.current() == std::optional<store::Ref>({"p", "omega"}));
        CHECK(get(root + "/p/alpha.md") == "<missing>");
        CHECK(get(root + "/p/beta.md") == "[[omega]] [[omega|A]] `[[alpha]]`\r\nend\r\n");
        CHECK(get(root + "/q/gamma.md").startsWith("[[omega]] [[p/omega#Head]]"));
        CHECK(!history::states(root, {"p", "omega"}).isEmpty());
        CHECK(!w.renamePage({"p", "omega"}, "p/beta"));

        // Deleting keeps the page in .trash.
        CHECK(w.deletePage({"p", "omega"}));
        CHECK(!w.current().has_value());
        CHECK(get(root + "/p/omega.md") == "<missing>");
        CHECK(QDir(root + "/.trash/p").entryList(QDir::Files).size() == 1);

        // Today's page.
        const QString today = QDate::currentDate().toString("yyyy-MM-dd");
        w.daily();
        CHECK(w.current() == std::optional<store::Ref>({"journal", today}));
        CHECK(get(root + "/journal/" + today + ".md").startsWith("# " + today.toUtf8()));

        // Reading view: rendered, not editable, wikilinks become links.
        put(root + "/p/read.md", "# Big\n\n[[beta|to beta]] and `[[raw]]`\n<!-- notes:widths=3 -->\n");
        CHECK(w.open({"p", "read"}));
        w.toggleReading();
        CHECK(w.reading());
        const QString seen = w.reader->toPlainText();
        CHECK(seen.contains("Big") && !seen.contains("# Big") && seen.contains("to beta") && seen.contains("[[raw]]") && !seen.contains("widths"));
        CHECK(w.reader->toHtml().contains("notes:beta"));
        for (QTextBlock b = w.reader->document()->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isAnchor()) CHECK(it.fragment().charFormat().foreground().color() == QColor("#dc1f3a"));
        w.follow(QUrl("notes:beta"));
        CHECK(w.current() == std::optional<store::Ref>({"p", "beta"}));
        CHECK(w.reader->toPlainText().contains("end"));
        w.toggleReading();
        CHECK(!w.reading());

        // Zoom and focus mode are remembered with the last page.
        const int size = w.editor->font().pointSize();
        w.zoom(1);
        CHECK(w.editor->font().pointSize() == size + 1);
        w.toggleFocus();
        w.saveSession();
    }
    {
        Window w(root);
        CHECK(!w.current().has_value());
        w.restoreSession();
        CHECK(w.current() == std::optional<store::Ref>({"p", "beta"}));
        CHECK(w.editor->font().pointSize() == 13);
        CHECK(w.focusMode());
        w.zoom(0);
        CHECK(w.editor->font().pointSize() == 12);
    }
}

static void reviewerTests() {
    lang::german = false;
    // Only a real wikilink keeps its bar inside a table.
    const auto code = table::find({"| a | b | c |", "| --- | --- | --- |", "| `[[` | `]]` | z |"}, 0);
    CHECK(code && code->rows[1] == QStringList({"`[[`", "`]]`", "z"}));
    const auto across = table::find({"| a | b |", "| --- | --- |", "| [[1,2 | 3,4]] |"}, 0);
    CHECK(across && across->rows[1] == QStringList({"[[1,2", "3,4]]"}));

    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "[[b]]");
    put(root + "/p/b.md", "");
    put(root + "/q/b.md", "");
    put(root + "/q/x.md", "");
    put(root + "/p/n.md", "[[x]]");
    put(root + "/a/y.md", "");
    {
        Window w(root);
        CHECK(w.renamePage({"p", "a"}, "q/a"));
        CHECK(get(root + "/q/a.md") == "[[p/b]]");
        CHECK(w.renamePage({"a", "y"}, "a/x"));
        CHECK(get(root + "/p/n.md") == "[[q/x]]");
        for (const char *bad : {"p/C# tips", "p/a|b", "p/x]]y", "p/end "}) {
            CHECK(!w.renamePage({"p", "b"}, bad));
            CHECK(!w.createPage(bad));
        }

        // A linking page that cannot be written is named.
        put(root + "/p/ro.md", "[[b]]");
        QFile::setPermissions(root + "/p/ro.md", QFile::ReadOwner);
        CHECK(w.renamePage({"p", "b"}, "p/c"));
        CHECK(w.statusBar()->currentMessage().contains("p/ro"));
        QFile::setPermissions(root + "/p/ro.md", QFile::ReadOwner | QFile::WriteOwner);

        // Ctrl+K's list closes again and never doubles.
        CHECK(w.open({"p", "c"}));
        CHECK(w.open({"p", "n"}));
        w.jump();
        const int shownRows = w.results->count();
        w.jump();
        CHECK(shownRows > 0 && w.results->count() == shownRows);
        key(w.search, Qt::Key_Escape);
        CHECK(w.results->count() == 0 && w.results->isHidden());
        w.jump();
        w.activate(0);
        CHECK(w.results->count() == 0);
        w.jump();
        QFocusEvent focus(QEvent::FocusIn);
        QApplication::sendEvent(w.editor, &focus);
        CHECK(w.results->count() == 0);

        // Renaming or deleting waits for an open conflict.
        CHECK(w.open({"p", "c"}));
        w.editor->insertPlainText("mine");
        put(root + "/p/c.md", "theirs");
        w.tick();
        CHECK(w.conflicted());
        CHECK(!w.renamePage({"p", "c"}, "p/d"));
        CHECK(!w.deletePage({"p", "c"}));
        CHECK(w.editor->toPlainText() == "mine");
        w.takeTheirs();

        // The reading view shows everything and loads only harmless pictures.
        put(root + "/p/tags.md", "a <b and c> d\n\n<div>\nList<String> x\n\nafter\n");
        CHECK(w.open({"p", "tags"}));
        w.toggleReading();
        const QString seen = w.reader->toPlainText();
        CHECK(seen.contains("<b and c>") && seen.contains("List<String>") && seen.contains("after"));
        for (const char *bad : {"/dev/zero", "/etc/hostname", "http://example.org/x.png"})
            CHECK(w.reader->loadResource(QTextDocument::ImageResource, QUrl(bad)).value<QImage>().size() == QSize(1, 1));

        // A heading picked in the reading view is scrolled to.
        put(root + "/p/long.md", "# Top\n\n" + QByteArray("line\n\n").repeated(200) + "## Far\n");
        w.show();
        CHECK(w.open({"p", "long"}));
        QApplication::processEvents();
        w.search->setText("#Far");
        w.activate(0);
        CHECK(w.reader->verticalScrollBar()->value() > 0);
        w.toggleReading();

        // "#tag" still searches the text.
        put(root + "/p/tag.md", "see #todo here");
        w.search->setText("#todo");
        CHECK(labels(w.results).filter("see #todo here").size() == 1);
        w.search->clear();
    }

    // Completing inside a link keeps what is there.
    const auto complete = [](const QString &before, int at) {
        Editor e;
        e.names = [](const QString &) { return QStringList{"alpha"}; };
        e.setPlainText(before);
        QTextCursor c = e.textCursor();
        c.setPosition(at);
        e.setTextCursor(c);
        key(&e, 0, {}, "l");
        key(&e, Qt::Key_Return);
        return e.toPlainText();
    };
    CHECK(complete("[[a|Title]]", 3) == "[[alpha|Title]]");
    CHECK(complete("[[axyz]]", 3) == "[[alpha]]");
    CHECK(complete("[[a and [[b]]", 3) == "[[alpha]] and [[b]]");

    // A pasted address stays plain where a link would be wrong.
    const auto paste = [](const QString &before, int from, int to) {
        Editor e;
        e.setAcceptRichText(false);
        e.setPlainText(before);
        QTextCursor c = e.textCursor();
        c.setPosition(from);
        c.setPosition(to, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        QGuiApplication::clipboard()->setText("http://n.org");
        e.paste();
        return e.toPlainText();
    };
    CHECK(paste("[d](http://o.org)", 4, 16) == "[d](http://n.org)");
    CHECK(paste("[d](old)", 4, 7) == "[d](http://n.org)");
    CHECK(paste("```\ncurl HOST\n```", 9, 13) == "```\ncurl http://n.org\n```");

    CHECK(afterKey("- [x](http://u)", Qt::Key_Return, Qt::ControlModifier) == "- [ ] [x](http://u)");
    CHECK(afterKey("1. a", Qt::Key_Return, Qt::ControlModifier) == "- [ ] a");
    CHECK(afterKey("```\na", Qt::Key_Return, Qt::ControlModifier) == "```\na");
    CHECK(afterKey("- - -", Qt::Key_Return) == "- - -\n");
    CHECK(afterKey("* * *", Qt::Key_Return) == "* * *\n");
    const auto tab = [](const QString &before, int from, int to) {
        Editor e;
        e.setPlainText(before);
        QTextCursor c = e.textCursor();
        c.setPosition(from);
        c.setPosition(to, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        key(&e, Qt::Key_Tab, {}, "\t");
        return e.toPlainText();
    };
    CHECK(tab("- a\n- b", 0, 4) == "  - a\n- b");
    CHECK(tab("one\ntwo", 0, 7) == "  one\n  two");

    // The window's keys work from the search field and from a table cell.
    Window w(root);
    w.show();
    QLineEdit cell(&w);
    for (QWidget *from : {static_cast<QWidget *>(w.search), static_cast<QWidget *>(&cell)}) {
        QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_E, Qt::ControlModifier);
        override.ignore();
        QApplication::sendEvent(from, &override);
        CHECK(!override.isAccepted());
    }
    w.showMinimized();
    w.toFront({});
    CHECK(!w.isMinimized());
}

static QStringList flagged(Editor &e) {
    QStringList out;
    for (QTextBlock b = e.document()->begin(); b.isValid(); b = b.next())
        for (const QTextLayout::FormatRange &r : b.layout()->formats())
            if (r.format.underlineStyle() == QTextCharFormat::WaveUnderline) out << b.text().mid(r.start, r.length);
    return out;
}

static void spellTests() {
    const auto picked = [](const QString &line) {
        QStringList out;
        for (const spell::Word &w : spell::words(line)) out << line.mid(w.from, w.length);
        return out;
    };
    CHECK(picked("Hallo schöne Welt, don't stop!") == QStringList({"Hallo", "schöne", "Welt", "don't", "stop"}));
    CHECK(picked("see `codez` and https://exmpl.org/pth or a@bcd.ef") == QStringList({"see", "and", "or"}));
    CHECK(picked("[[projekt/seit|titel]] [text](pfad) <!-- notiz --> <br>") == QStringList({"text"}));
    CHECK(picked("API CamelCase v2x foo_bar main.cpp a --flag E-Mail") == QStringList({"Mail"}));

    QTemporaryDir tmp;
    const QString root = tmp.path();
    const QSet<QString> right = {"hello", "world", "Haus", "Titel", "the"};
    spell::known = [right](const QString &w) { return right.contains(w); };
    spell::suggestions = [](const QString &) { return QStringList{"hello", "Haus"}; };
    spell::load(root);

    // "geht's" is as right as "geht"; the nearest suggestion comes first.
    CHECK(!spell::wrong("world's") && !spell::wrong(QString("world") + QChar(0x2019) + "s"));
    CHECK(spell::wrong("wrold's"));
    spell::suggestions = [](const QString &) { return QStringList{"lispeln", "spieling", "spelling"}; };
    CHECK(spell::suggest("speling").value(2) == "lispeln");
    spell::suggestions = [](const QString &) { return QStringList{"hello", "Haus"}; };

    Editor e;
    Markdown marks(e.document());
    e.check(&marks);
    e.setPlainText("# hello wrold\n**Haus** xqz the\n```\nxqz\n```\n");
    CHECK(flagged(e) == QStringList({"wrold", "xqz"}));

    // The word still being typed waits; moving on marks it. Nothing counts as a change.
    e.setPlainText("");
    e.show();
    e.setFocus();
    e.activateWindow();
    QApplication::processEvents();
    CHECK(e.hasFocus());
    for (const QChar c : QString("helo")) key(&e, 0, {}, QString(c));
    CHECK(flagged(e).isEmpty());
    key(&e, 0, {}, " ");
    CHECK(flagged(e) == QStringList({"helo"}));
    int changes = 0;
    const auto counting = QObject::connect(&e, &QTextEdit::textChanged, [&] { ++changes; });
    e.moveCursor(QTextCursor::Start);
    e.moveCursor(QTextCursor::End);
    CHECK(changes == 0);
    QObject::disconnect(counting);  // the editor outlives the counter

    // Right click: suggestions replace the word; the word can be learned.
    e.setPlainText("say helo now");
    std::unique_ptr<QMenu> menu(e.menuAt(6));
    CHECK(menu->actions().value(0)->text() == "hello");
    menu->actions().value(0)->trigger();
    CHECK(e.toPlainText() == "say hello now");
    e.setPlainText("Leon");
    menu.reset(e.menuAt(1));
    for (QAction *a : menu->actions())
        if (a->objectName() == "learn") a->trigger();
    CHECK(flagged(e).isEmpty());
    CHECK(get(root + "/.words").contains("Leon"));
    spell::load(root);
    CHECK(!spell::wrong("Leon"));

    // Switched off in the menu, and remembered.
    put(root + "/p/a.md", "wrold");
    {
        Window w(root);
        QAction *toggle = w.findChild<QAction *>("spell");
        CHECK(toggle && toggle->isEnabled() && toggle->isChecked());
        CHECK(w.open({"p", "a"}));
        CHECK(flagged(*w.editor) == QStringList({"wrold"}));
        toggle->trigger();
        CHECK(flagged(*w.editor).isEmpty());
        w.saveSession();
    }
    {
        Window w(root);
        w.restoreSession();
        CHECK(!spell::on);
        w.findChild<QAction *>("spell")->trigger();
    }
    spell::known = nullptr;
    spell::suggestions = nullptr;
    {
        Window w(root);
        CHECK(!w.findChild<QAction *>("spell")->isEnabled());
    }

    // With the real dictionaries, where they are installed.
    spell::start();
    if (spell::available()) {
        CHECK(!spell::wrong("Straße") && !spell::wrong("window"));
        CHECK(spell::wrong("Strase") && spell::wrong("wndow"));
        CHECK(!spell::suggest("wndow").isEmpty());
    } else {
        fprintf(stderr, "note: no dictionaries installed, real spelling not tested\n");
    }
    spell::known = nullptr;
    spell::suggestions = nullptr;
}

static void roundTwoTests() {
    lang::german = false;
    QTemporaryDir tmp;
    const QString root = tmp.path();
    put(root + "/p/a.md", "banana Ananas\nsee http://ex.org/x (and [d](https://y.org)).\n");
    put(root + "/p/b.md", "older");
    put(root + "/q/c.md", "[[p/b]]");
    {
        QFile old(root + "/p/b.md");
        CHECK(old.open(QIODevice::ReadWrite) && old.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime));
    }
    Window w(root);
    w.show();

    // "recent" lists the pages changed last first.
    w.search->setText("recent");
    CHECK(labels(w.results).size() == 3 && labels(w.results).last().startsWith("p/b"));
    w.search->clear();

    // Deleted pages come back from the search field.
    CHECK(w.deletePage({"p", "b"}));
    w.search->setText("trash");
    CHECK(labels(w.results).value(0).startsWith("p/b"));
    w.activate(0);
    CHECK(get(root + "/p/b.md") == "older" && w.current() == std::optional<store::Ref>({"p", "b"}));
    CHECK(w.deletePage({"p", "b"}));
    put(root + "/p/b.md", "newer");
    w.search->setText("trash");
    w.activate(0);
    CHECK(get(root + "/p/b.md") == "newer");  // never overwritten

    // Ctrl+F: every match is marked, Enter walks through them.
    CHECK(w.open({"p", "a"}));
    w.find();
    CHECK(w.search->text() == "/");
    w.search->setText("/ana");
    CHECK(w.editor->extraSelections().size() == 2 && w.results->isHidden());
    key(w.search, Qt::Key_Return, {}, "\r");
    CHECK(w.editor->textCursor().selectedText() == "ana" && w.editor->textCursor().selectionStart() == 1);
    key(w.search, Qt::Key_Return, {}, "\r");
    CHECK(w.editor->textCursor().selectionStart() == 7);
    key(w.search, Qt::Key_Return, Qt::ShiftModifier, "\r");
    CHECK(w.editor->textCursor().selectionStart() == 1);
    key(w.search, Qt::Key_Escape);
    CHECK(w.editor->extraSelections().isEmpty() && w.search->text().isEmpty());

    // Ctrl+click opens web addresses and nothing else.
    const int line = w.editor->document()->findBlockByNumber(1).position();
    CHECK(w.webLinkAt(line + 6) == QUrl("http://ex.org/x"));
    CHECK(w.webLinkAt(line + 30) == QUrl("https://y.org"));
    CHECK(w.webLinkAt(line).isEmpty());

    // Typing a mark over a selection wraps it.
    const auto wrap = [](const QString &before, const QString &typed) {
        Editor e;
        e.setPlainText(before);
        QTextCursor c = e.textCursor();
        c.setPosition(2);
        c.setPosition(5, QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        for (const QChar ch : typed) key(&e, 0, {}, QString(ch));
        return e.toPlainText();
    };
    CHECK(wrap("a bcd e", "**") == "a **bcd** e");
    CHECK(wrap("a bcd e", "[") == "a [bcd] e");
    CHECK(wrap("a bcd e", "(") == "a (bcd) e");
    CHECK(wrap("a bcd e", "x") == "a x e");

    // Pictures pasted or dropped are kept in the notes and linked.
    QImage picture(4, 3, QImage::Format_ARGB32);
    picture.fill(Qt::red);
    w.editor->moveCursor(QTextCursor::End);
    QMimeData mime;
    mime.setImageData(picture);
    w.editor->paste(&mime);
    static const QRegularExpression link("!\\[image\\]\\(\\.\\./\\.files/([A-Za-z0-9._-]+\\.png)\\)");
    const auto made = link.match(w.editor->toPlainText());
    CHECK(made.hasMatch() && QImage(root + "/.files/" + made.captured(1)).size() == QSize(4, 3));
    w.reader->base = root;
    w.reader->folder = root + "/p";
    CHECK(w.reader->loadResource(QTextDocument::ImageResource, QUrl("../.files/" + made.captured(1))).value<QImage>().size() == QSize(4, 3));
    put(root + "/shot one.jpg", get(root + "/.files/" + made.captured(1)));
    QMimeData dropped;
    dropped.setUrls({QUrl::fromLocalFile(root + "/shot one.jpg")});
    w.editor->paste(&dropped);
    CHECK(w.editor->toPlainText().contains("](../.files/shot-one.jpg)"));
    CHECK(QFileInfo::exists(root + "/.files/shot-one.jpg"));
    CHECK(!store::list(root).contains(".files"));

    // Dragging a page onto a project moves it; links follow.
    w.dropPage({"p", "b"}, "q");
    CHECK(QFileInfo::exists(root + "/q/b.md") && !QFileInfo::exists(root + "/p/b.md"));
    CHECK(get(root + "/q/c.md") == "[[q/b]]");

    // German compounds made of two known nouns are not marked.
    const QSet<QString> nouns = {"Notiz", "Ordner", "Arbeit", "Plan"};
    spell::known = [nouns](const QString &x) { return nouns.contains(x); };
    spell::german = spell::known;
    CHECK(!spell::wrong("Notizordner") && !spell::wrong("Arbeitsordner"));
    CHECK(spell::wrong("Notizordnre") && spell::wrong("notizordner") && spell::wrong("Ordnerxy"));
    spell::known = nullptr;
    spell::german = nullptr;
}

static void roundTwoReviewTests() {
    lang::german = false;
    QTemporaryDir tmp, elsewhere;
    const QString root = tmp.path();
    spell::known = [](const QString &x) { return x != "wrold"; };
    put(root + "/p/long.md", QByteArray("some words here and there\n").repeated(300));
    put(root + "/p/short.md", "x");
    put(root + "/p/x.md", "das papier liegt hier");
    put(root + "/p/y.md", "gone");
    put(root + "/p/needles.md", "needle\n\n" + QByteArray("filler\n\n").repeated(100) + "needle\n");
    {
        Window w(root);
        w.show();
        // Leaving a long page with the cursor at its end must not touch freed blocks.
        for (int i = 0; i < 12; ++i) {
            CHECK(w.open({"p", "long"}));
            w.editor->moveCursor(QTextCursor::End);
            CHECK(w.open({"p", "short"}));
        }

        // Only the whole word lists deleted pages: Enter on "papier" stays harmless.
        CHECK(w.deletePage({"p", "y"}));
        w.search->setText("papier");
        CHECK(!labels(w.results).value(0).startsWith("p/y"));
        w.activate(0);
        CHECK(!QFileInfo::exists(root + "/p/y.md"));
        w.search->setText("papierkorb");
        CHECK(labels(w.results).value(0).startsWith("p/y"));
        w.search->clear();

        // Find walks through the reading view too, and follows changes of the text.
        CHECK(w.open({"p", "needles"}));
        w.toggleReading();
        QApplication::processEvents();
        w.find();
        w.search->setText("/needle");
        key(w.search, Qt::Key_Return, {}, "\r");
        const int first = w.reader->textCursor().selectionStart();
        CHECK(w.reader->textCursor().selectedText() == "needle");
        key(w.search, Qt::Key_Return, {}, "\r");
        CHECK(w.reader->textCursor().selectionStart() > first && w.reader->verticalScrollBar()->value() > 0);
        key(w.search, Qt::Key_Return, {}, "\r");
        CHECK(w.reader->textCursor().selectionStart() == first);
        key(w.search, Qt::Key_Escape);
        w.toggleReading();
        w.search->setText("/needle");
        CHECK(w.editor->extraSelections().size() == 2);
        w.editor->textCursor().insertText("needle ");
        CHECK(w.editor->extraSelections().size() == 3);
        w.search->clear();

        // Files that are no pictures are not inserted as paths.
        put(root + "/note.txt", "t");
        CHECK(w.open({"p", "short"}));
        QMimeData text;
        text.setUrls({QUrl::fromLocalFile(root + "/note.txt")});
        text.setText("file://" + root + "/note.txt");
        w.editor->paste(&text);
        CHECK(w.editor->toPlainText() == "x");

        // Pictures are not written through a link.
        CHECK(QFile::link(elsewhere.path(), root + "/.files"));
        QImage picture(2, 2, QImage::Format_ARGB32);
        picture.fill(Qt::red);
        QMimeData image;
        image.setImageData(picture);
        w.editor->paste(&image);
        CHECK(w.editor->toPlainText() == "x" && QDir(elsewhere.path()).isEmpty());

        put(root + "/p/url.md", "https://en.wikipedia.org/wiki/Foo_(bar) **https://x.org** |https://y.org| (https://z.org/a).");
        CHECK(w.open({"p", "url"}));
        const QString line = w.editor->toPlainText();
        CHECK(w.webLinkAt(line.indexOf("wiki")) == QUrl("https://en.wikipedia.org/wiki/Foo_(bar)"));
        CHECK(w.webLinkAt(line.indexOf("x.org")) == QUrl("https://x.org"));
        CHECK(w.webLinkAt(line.indexOf("y.org")) == QUrl("https://y.org"));
        CHECK(w.webLinkAt(line.indexOf("z.org")) == QUrl("https://z.org/a"));
    }

    // A word list without a last newline stays readable.
    put(root + "/.words", "Blood");
    spell::load(root);
    spell::learn("Leonx");
    CHECK(get(root + "/.words") == "Blood\nLeonx\n");

    // A mark that arrives through the input method wraps as well; the closing one is stepped over.
    Editor e;
    e.setPlainText("a bcd e");
    QTextCursor c = e.textCursor();
    c.setPosition(2);
    c.setPosition(5, QTextCursor::KeepAnchor);
    e.setTextCursor(c);
    QInputMethodEvent commit;
    commit.setCommitString("`");
    QApplication::sendEvent(&e, &commit);
    CHECK(e.toPlainText() == "a `bcd` e");
    e.setPlainText("a bcd e");
    c = e.textCursor();
    c.setPosition(2);
    c.setPosition(5, QTextCursor::KeepAnchor);
    e.setTextCursor(c);
    for (const QChar ch : QString("[[]]")) key(&e, 0, {}, QString(ch));
    CHECK(e.toPlainText() == "a [[bcd]] e");

    // Real German words are still found wrong although they split into known halves.
    spell::known = nullptr;
    spell::german = nullptr;
    spell::start();
    if (spell::available()) {
        for (const char *bad : {"Standart", "Wiederspruch", "Wiederstand", "Gallerie", "Zeitshrift", "Meetting"}) CHECK(spell::wrong(bad));
        CHECK(!spell::wrong("Notizordner") && !spell::wrong("Widerspruch"));
        CHECK(spell::wrong("A" + QString(3000, 'b')));
    }
    spell::known = nullptr;
    spell::german = nullptr;
    spell::suggestions = nullptr;
}

// Projects can be made, filled and removed, and the empty window says how.
static void projectTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    lang::german = false;
    Window w(root);
    const auto tool = [&w] { return w.findChild<QPushButton *>("tool"); };

    CHECK(w.editor->hint.contains("Ctrl+Shift+N"));
    {
        // All of the hint is drawn, not only its first line.
        w.resize(1000, 680);
        const QImage shot = w.editor->viewport()->grab().toImage();
        int lowest = 0;
        for (int y = 0; y < shot.height(); ++y)
            for (int x = 0; x < shot.width(); ++x)
                if (shot.pixelColor(x, y).lightness() > 60) lowest = y;
        CHECK(lowest > 150);
    }
    CHECK(tool() && !tool()->isEnabled());
    CHECK(w.findChild<QPushButton *>("addProject") && w.findChild<QPushButton *>("addPage"));
    CHECK(w.projectForNew().isEmpty());

    CHECK(w.createProject("garden"));
    CHECK(get(root + "/garden/start.md") == "# garden\n\n");
    CHECK(w.current() == std::optional<store::Ref>({"garden", "start"}));
    CHECK(w.editor->textCursor().atEnd() && tool()->isEnabled());
    CHECK(w.tree->topLevelItemCount() == 1 && w.tree->topLevelItem(0)->font(0).bold());
    CHECK(!w.createProject("garden"));
    for (const char *bad : {"", "a/b", ".x", "a#b", "  "}) CHECK(!w.createProject(bad));
    CHECK(QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot) == QStringList{"garden"});

    // A selected project takes the next page, the open page's project otherwise.
    CHECK(w.createProject("house"));
    CHECK(w.projectForNew() == "house");
    w.tree->setCurrentItem(w.tree->topLevelItem(0));
    CHECK(w.projectForNew() == "garden");

    // Only an empty project can be removed.
    CHECK(!w.removeProject("garden"));
    CHECK(QFileInfo::exists(root + "/garden/start.md"));
    CHECK(w.deletePage({"garden", "start"}));
    CHECK(w.removeProject("garden"));
    CHECK(!QFileInfo::exists(root + "/garden") && w.tree->topLevelItemCount() == 1);

    // The search field offers both, a page here and a project of that name.
    w.search->setText("new shed");
    const QStringList offered = labels(w.results);
    CHECK(offered.value(0) == "New page: shed" && offered.value(1) == "New project: shed");
    w.activate(1);
    CHECK(w.current() == std::optional<store::Ref>({"shed", "start"}));
    w.search->setText("new project barn");
    CHECK(labels(w.results).value(0) == "New project: barn");
    w.activate(0);
    CHECK(QFileInfo::exists(root + "/barn/start.md"));

    w.setGerman(true);
    CHECK(w.findChild<QPushButton *>("addProject")->text().contains("Projekt"));
    CHECK(blocks::cheatSheet().contains("Strg+Umschalt+N"));
    w.setGerman(false);
}

// A project can be renamed; pages, links, history and trash come along.
static void renameProjectTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    lang::german = false;
    put(root + "/old/a.md", "[[b]] [[old/b|B]] [[other/c]]");
    put(root + "/old/b.md", "[[a]]");
    put(root + "/other/c.md", "[[old/a#x]] [[b]] `[[old/a]]`");
    put(root + "/old/gone.md", "g");
    Window w(root);
    CHECK(w.open({"old", "a"}));
    CHECK(w.deletePage({"old", "gone"}));
    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText("!");

    CHECK(w.renameProject("old", "new"));
    CHECK(!QFileInfo::exists(root + "/old"));
    CHECK(get(root + "/new/a.md") == "[[b]] [[new/b|B]] [[other/c]]!");
    CHECK(get(root + "/new/b.md") == "[[a]]");
    CHECK(get(root + "/other/c.md") == "[[new/a#x]] [[b]] `[[old/a]]`");
    CHECK(w.current() == std::optional<store::Ref>({"new", "a"}));
    CHECK(!history::states(root, {"new", "a"}).isEmpty());
    CHECK(ops::trashed(root).value(0).ref == (store::Ref{"new", "gone"}));
    CHECK(w.tree->topLevelItem(0)->text(0) == "new");

    // Never onto something that is there, never a name a link cannot say.
    CHECK(!w.renameProject("new", "other"));
    for (const char *bad : {"", "a/b", ".x", "a#b"}) CHECK(!w.renameProject("new", bad));
    CHECK(!w.renameProject("nothing", "x"));
    CHECK(get(root + "/new/b.md") == "[[a]]");
}

// The welcome page sets the window up and does not come back by itself.
static void welcomeTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path();
    lang::german = false;
    Window w(root);
    CHECK(w.needsWelcome());
    w.showWelcome();
    CHECK(w.welcoming());
    Welcome *page = w.welcome;
    page->german->click();
    CHECK(lang::german && page->start->text().contains("Los"));
    page->english->click();
    CHECK(!lang::german);
    page->size->setValue(15);
    CHECK(w.editor->font().pointSize() == 15);
    CHECK(!page->project->isHidden());
    page->project->setText("a/b");
    page->start->click();
    CHECK(w.welcoming() && w.needsWelcome());  // a bad name is not dropped silently
    page->project->setText("garden");
    page->start->click();
    CHECK(!w.welcoming() && !w.needsWelcome());
    CHECK(w.current() == std::optional<store::Ref>({"garden", "start"}));

    // It can be asked for again; with projects there is nothing to name.
    w.showWelcome();
    CHECK(w.welcoming() && page->project->isHidden() && page->size->value() == 15);
    page->start->click();
    CHECK(!w.welcoming());
    w.showWelcome();
    CHECK(w.open({"garden", "start"}) && !w.welcoming());  // `notes open` gets through
    w.zoom(0);
}

// Claude is asked about marked text; the page changes only on a click.
static void askTests() {
    QTemporaryDir tmp, bin;
    const QString root = tmp.path(), fake = bin.path() + "/claude";
    lang::german = false;
    put(fake, "#!/bin/sh\nd=$(dirname \"$0\")\nprintf '%s\\n' \"$@\" > $d/args\ncat > $d/stdin\n"
              "[ -e $d/fail ] && { echo boom >&2; exit 1; }\nprintf 'ANSWER\\n'\n");
    QFile::setPermissions(fake, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    put(root + "/p/a.md", "hallo welt\nzwei\n");
    put(root + "/p/b.md", "b");
    Window w(root);
    w.ask->program = fake;
    CHECK(w.open({"p", "a"}));
    {
        QScopedPointer<QMenu> menu(w.editor->menuAt(0));
        CHECK(!menu->actions().isEmpty() && menu->actions().last()->menu() && menu->actions().last()->text() == "Ask Claude");
    }
    const auto select = [&w](int from, int to) {
        QTextCursor c = w.editor->textCursor();
        c.setPosition(from);
        c.setPosition(to, QTextCursor::KeepAnchor);
        w.editor->setTextCursor(c);
    };
    const auto wait = [&w] {
        QElapsedTimer t;
        t.start();
        while (w.ask->busy() && t.elapsed() < 5000) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    };

    select(6, 10);
    w.askClaude("Translate it.");
    CHECK(!w.ask->isHidden() && !w.ask->replace->isEnabled());
    wait();
    CHECK(get(bin.path() + "/stdin") == "Translate it.\n\n<text>\nwelt\n</text>\n");
    const QString args = QString::fromUtf8(get(bin.path() + "/args"));
    CHECK(args.startsWith("-p\n") && args.contains("--tools\n\n") && args.contains("--strict-mcp-config\n") && args.contains("--no-session-persistence\n"));
    CHECK(w.ask->answer->toPlainText() == "ANSWER");
    CHECK(w.editor->toPlainText() == "hallo welt\nzwei\n");  // nothing changes by itself
    w.ask->replace->click();
    CHECK(w.editor->toPlainText() == "hallo ANSWER\nzwei\n" && w.ask->isHidden());
    w.editor->undo();
    CHECK(w.editor->toPlainText() == "hallo welt\nzwei\n");

    select(0, 5);
    w.askClaude("x");
    wait();
    w.ask->below->click();
    CHECK(w.editor->toPlainText() == "hallo welt\n\nANSWER\nzwei\n");
    w.editor->undo();

    // Without a selection the whole page goes; a line end stays where it was.
    select(0, 0);
    w.askClaude("x");
    wait();
    CHECK(get(bin.path() + "/stdin").contains("hallo welt\nzwei\n</text>"));
    w.ask->replace->click();
    CHECK(w.editor->toPlainText() == "ANSWER\n");
    w.editor->undo();

    // Text that changed meanwhile is not overwritten.
    select(6, 10);
    w.askClaude("x");
    wait();
    w.editor->textCursor().insertText("erde");
    w.ask->replace->click();
    CHECK(w.editor->toPlainText() == "hallo erde\nzwei\n" && !w.ask->isHidden());

    // Leaving the page drops the question.
    w.askClaude("x");
    CHECK(w.open({"p", "b"}));
    CHECK(w.ask->isHidden() && !w.ask->busy());

    put(bin.path() + "/fail", "");
    w.askClaude("x");
    wait();
    CHECK(w.ask->answer->toPlainText().contains("boom") && !w.ask->replace->isEnabled());
    w.ask->close->click();

    // A whole book is not sent by accident.
    QFile::remove(bin.path() + "/stdin");
    w.editor->setPlainText(QString(30000, 'a'));
    w.askClaude("x");
    wait();
    CHECK(w.ask->isHidden() && !QFileInfo::exists(bin.path() + "/stdin"));
    w.editor->undo();
}

// The shell's own notes (.txt straight in the folder) show as the project "shell", in place.
static void shellNotesTests() {
    QTemporaryDir tmp;
    const QString root = tmp.path(), a = "2026-12-25 101500 001", b = "2026-12-26 090000 002";
    lang::german = false;
    put(root + "/" + a + ".txt", "# Einkauf\nMilch\n");
    put(root + "/" + b + ".txt", "- [ ] Brot holen");
    put(root + "/p/x.md", "x");
    CHECK(store::list(root).value("shell") == (QStringList{a, b}));
    Window w(root);
    QTreeWidgetItem *shell = w.tree->topLevelItem(1);
    CHECK(shell && shell->text(0) == "shell" && shell->child(0)->text(0) == "Einkauf" && shell->child(1)->text(0) == "Brot holen");

    w.tree->setCurrentItem(shell->child(0));
    CHECK(w.current() == std::optional<store::Ref>({"shell", a}));
    w.editor->moveCursor(QTextCursor::End);
    w.editor->insertPlainText("Eier");
    CHECK(w.flush());
    CHECK(get(root + "/" + a + ".txt") == "# Einkauf\nMilch\nEier" && !QFileInfo::exists(root + "/shell"));
    CHECK(page::search(root, "Milch").value(0).ref == (store::Ref{"shell", a}));
    CHECK(page::openTasks(root).value(0).ref == (store::Ref{"shell", b}));

    // They stay where they are: nothing new, nothing renamed or moved.
    CHECK(w.projectForNew() == "p");
    CHECK(!w.createPage("shell/neu"));
    CHECK(!w.createProject("shell"));
    CHECK(!w.renamePage({"shell", a}, "p/a"));
    CHECK(!w.renamePage({"p", "x"}, "shell/x"));
    CHECK(!w.renameProject("shell", "other"));
    CHECK(!w.renameProject("p", "shell"));
    CHECK(QFileInfo::exists(root + "/" + a + ".txt") && !QFileInfo::exists(root + "/shell"));

    // Deleted goes to the trash and comes back to the same place.
    CHECK(w.deletePage({"shell", a}) && !QFileInfo::exists(root + "/" + a + ".txt"));
    const ops::Trashed gone = ops::trashed(root).value(0);
    QString err;
    CHECK(ops::untrash(root, gone.path, gone.ref, err));
    CHECK(get(root + "/" + a + ".txt").startsWith("# Einkauf") && !QFileInfo::exists(root + "/shell"));

    // A note the shell writes shows up, with its title.
    put(root + "/2026-12-26 120000 003.txt", "Neu aus der Shell");
    w.tick();
    CHECK(w.tree->topLevelItem(1)->childCount() == 3 && w.tree->topLevelItem(1)->child(2)->text(0) == "Neu aus der Shell");

    // A real folder of that name is an ordinary project.
    QTemporaryDir other;
    put(other.path() + "/shell/real.md", "r");
    put(other.path() + "/loose.txt", "t");
    CHECK(store::list(other.path()).value("shell") == QStringList{"real"});
}

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    storeTests();
    windowTests();
    reviewTests();
    minorTests();
    stage3Tests();
    stage4Tests();
    stage5Tests();
    stage6Tests();
    finalTests();
    languageTests();
    polishBugTests();
    editingKeyTests();
    featureTests();
    reviewerTests();
    spellTests();
    roundTwoTests();
    roundTwoReviewTests();
    projectTests();
    renameProjectTests();
    welcomeTests();
    askTests();
    shellNotesTests();
    fprintf(stderr, failures ? "%d checks failed\n" : "all checks passed (%d failed)\n", failures);
    return failures ? 1 : 0;
}
