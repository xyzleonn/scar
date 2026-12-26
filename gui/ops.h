// Renaming and deleting pages, with the same rules as `notes move` and `notes delete`.
#pragma once
#include "history.h"
#include "index.h"

namespace ops {

// Where a page is after the move. A `from` without a page stands for its whole project.
inline store::Ref movedTo(const store::Ref &r, const store::Ref &from, const store::Ref &to) {
    if (from.page.isEmpty()) return r.project == from.project ? store::Ref{to.project, r.page} : r;
    return r == from ? to : r;
}

// The line with its links naming the same pages after `from` has become `to`.
inline QString relink(QString line, const store::Ref &source, const store::Listing &before, const store::Listing &after,
                      const store::Ref &from, const store::Ref &to) {
    // A bare name is read from the project of the page it stands on, after the move.
    const store::Ref reader = movedTo(source, from, to);
    const QList<page::Link> found = page::linksInLine(line);
    for (qsizetype i = found.size() - 1; i >= 0; --i) {
        const auto old = page::resolve(before, source, found[i].target);
        if (!old) continue;
        const store::Ref want = movedTo(*old, from, to);
        if (want == *old && page::resolve(after, reader, found[i].target) == std::optional<store::Ref>(want)) continue;
        QString name = want.project + "/" + want.page;
        if (!found[i].target.contains('/') && page::resolve(after, reader, want.page) == std::optional<store::Ref>(want)) name = want.page;
        const QString inner = line.mid(found[i].from, found[i].to - found[i].from);
        qsizetype end = inner.size();
        for (const QChar mark : {QChar('|'), QChar('#')})
            if (const qsizetype at = inner.indexOf(mark); at >= 0) end = qMin(end, at);
        if (end > 0 && end < inner.size() && inner[end - 1] == '\\') --end;  // [[page\|title]] in a table
        line.replace(found[i].from, end, name);
    }
    return line;
}

// Rewrites the links of every page that was there before a move.
inline int followLinks(const QString &root, const store::Listing &before, const store::Ref &from, const store::Ref &to, QStringList &missed) {
    int links = 0;
    const store::Listing after = store::list(root);
    for (auto it = before.begin(); it != before.end(); ++it)
        for (const QString &name : it.value()) {
            const store::Ref old{it.key(), name};
            const store::Ref now = movedTo(old, from, to);
            store::Doc doc;
            QString ignored;
            if (!store::load(root, now, doc, ignored)) {
                missed << now.project + "/" + now.page;
                continue;
            }
            QStringList lines = doc.text.split('\n');
            const QList<bool> prose = page::prose(lines);
            for (qsizetype i = 0; i < lines.size(); ++i)
                if (prose[i]) lines[i] = relink(lines[i], old, before, after, from, to);
            const QString next = lines.join('\n');
            if (next == doc.text) continue;
            history::keep(root, now, doc.disk);
            if (store::save(root, now, doc, next, ignored) == store::Saved) ++links;
            else missed << now.project + "/" + now.page;
        }
    return links;
}

// Renames or moves a page. `links` is set to the number of pages whose links followed,
// `missed` to the pages that could not be brought up to date.
inline bool move(const QString &root, const store::Ref &from, const store::Ref &to, int &links, QStringList &missed, QString &err) {
    links = 0;
    missed.clear();
    if (!store::linkable(to)) { err = lang::t("A link cannot name this: ", "Das kann kein Link benennen: ") + to.project + "/" + to.page; return false; }
    if (store::shellNotes(root, from.project) || store::shellNotes(root, to.project)) { err = store::keptInPlace(); return false; }
    const QString source = store::pathOf(root, from), target = store::pathOf(root, to);
    const store::Listing before = store::list(root);
    {
        store::Lock lock(root);
        if (!lock.held()) { err = lang::t("Cannot lock ", "Sperre nicht möglich in ") + root; return false; }
        if (!store::peek(root, from)) { err = lang::t("Cannot read page: ", "Seite lässt sich nicht lesen: ") + source; return false; }
        if (!QFileInfo(source).permission(QFile::WriteOwner)) { err = lang::t("Read-only: ", "Schreibgeschützt: ") + source; return false; }
        const QFileInfo dir(store::dirOf(root, to)), there(target);
        if (dir.isSymLink() || (dir.exists() && !dir.isDir())) { err = lang::t("Not a project folder: ", "Kein Projektordner: ") + to.project; return false; }
        if (there.exists() || there.isSymLink()) { err = lang::t("Page already exists: ", "Seite gibt es schon: ") + to.project + "/" + to.page; return false; }
        if (!QDir().mkpath(dir.filePath())) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + dir.filePath(); return false; }
        if (!QFile::rename(source, target)) { err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + target; return false; }
    }
    // The history goes along, unless the new name already has one.
    if (QFileInfo::exists(history::folder(root, from)) && !QFileInfo::exists(history::folder(root, to))) {
        QDir().mkpath(root + "/.history/" + to.project);
        QDir().rename(history::folder(root, from), history::folder(root, to));
    }
    links = followLinks(root, before, from, to, missed);
    return true;
}

// Renames a project folder; its history and trash come along and links follow.
inline bool renameProject(const QString &root, const QString &from, const QString &to, int &links, QStringList &missed, QString &err) {
    links = 0;
    missed.clear();
    if (!store::plainName(to) || to != to.trimmed() || !store::linkable({to, "x"})) { err = lang::t("Not a project name: ", "Kein Projektname: ") + to; return false; }
    if (store::shellNotes(root, from) || store::shellNotes(root, to)) { err = store::keptInPlace(); return false; }
    const store::Listing before = store::list(root);
    {
        store::Lock lock(root);
        if (!lock.held()) { err = lang::t("Cannot lock ", "Sperre nicht möglich in ") + root; return false; }
        if (!before.contains(from) || !store::realDir(root + "/" + from)) { err = lang::t("Not a project folder: ", "Kein Projektordner: ") + from; return false; }
        const QFileInfo there(root + "/" + to);
        if (there.exists() || there.isSymLink()) { err = lang::t("This project exists already: ", "Das Projekt gibt es schon: ") + to; return false; }
        if (!QDir(root).rename(from, to)) { err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + root + "/" + to; return false; }
        for (const char *store : {"/.history/", "/.trash/"})
            if (QFileInfo::exists(root + store + from) && !QFileInfo::exists(root + store + to)) QDir().rename(root + store + from, root + store + to);
    }
    links = followLinks(root, before, {from, {}}, {to, {}}, missed);
    return true;
}

// Puts a page into <root>/.trash; its history stays.
inline bool trash(const QString &root, const store::Ref &r, QString &err) {
    const QString source = store::pathOf(root, r);
    const auto bytes = store::peek(root, r);
    if (!bytes) { err = lang::t("Cannot read page: ", "Seite lässt sich nicht lesen: ") + source; return false; }
    if (!QFileInfo(source).permission(QFile::WriteOwner)) { err = lang::t("Read-only: ", "Schreibgeschützt: ") + source; return false; }
    history::keep(root, r, *bytes);
    store::Lock lock(root);
    const QString dir = root + "/.trash/" + r.project;
    if (!lock.held() || !QDir().mkpath(dir)) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + dir; return false; }
    qint64 id = QDateTime::currentMSecsSinceEpoch();
    QString kept;
    do kept = dir + "/" + r.page + "." + QString::number(id++) + ".md";
    while (QFileInfo::exists(kept));
    if (!QFile::rename(source, kept)) { err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + kept; return false; }
    return true;
}

struct Trashed {
    store::Ref ref;
    qint64 when;  // milliseconds
    QString path;
};

// Deleted pages, the one deleted last first.
inline QList<Trashed> trashed(const QString &root) {
    static const QRegularExpression entry("^(.+)\\.(\\d+)\\.md$");
    QList<Trashed> out;
    const QDir trash(root + "/.trash");
    for (const QString &project : trash.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        for (const QFileInfo &file : QDir(trash.filePath(project)).entryInfoList(QDir::Files | QDir::NoSymLinks))
            if (const auto m = entry.match(file.fileName()); m.hasMatch() && store::parse(project + "/" + m.captured(1)))
                out << Trashed{{project, m.captured(1)}, m.captured(2).toLongLong(), file.filePath()};
    std::stable_sort(out.begin(), out.end(), [](const Trashed &a, const Trashed &b) { return a.when > b.when; });
    return out;
}

// Puts a deleted page back where it was. Never over a page that is there now.
inline bool untrash(const QString &root, const QString &path, const store::Ref &to, QString &err) {
    store::Lock lock(root);
    const QString target = store::pathOf(root, to);
    const QFileInfo dir(store::dirOf(root, to)), there(target);
    if (!lock.held() || (!store::shellNotes(root, to.project) && dir.isSymLink()) || !QDir().mkpath(dir.filePath())) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + dir.filePath(); return false; }
    if (there.exists() || there.isSymLink()) { err = lang::t("Page already exists: ", "Seite gibt es schon: ") + to.project + "/" + to.page; return false; }
    if (!QFile::rename(path, target)) { err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + target; return false; }
    return true;
}

}  // namespace ops
