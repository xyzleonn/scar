// The notes on disk, without any window. Same rules as the `notes` command.
#pragma once
#include "lang.h"
#include <QtCore>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <optional>

namespace store {

struct Ref {
    QString project, page;
    bool operator==(const Ref &) const = default;
};

// A page as it was last read or written.
struct Doc {
    QString text;      // with "\n" line ends and no byte order mark
    QByteArray disk;   // the file's exact bytes
    QStringList ends;  // the line end that stood after each line but the last
    bool bom = false;
};

using Listing = QMap<QString, QStringList>;  // project -> page names
enum Result { Saved, Conflict, Failed };

inline bool plainName(const QString &s) {
    if (s.isEmpty() || s.startsWith('.') || s.contains('/') || s.contains('\\')) return false;
    for (const QChar c : s)
        if (c.category() == QChar::Other_Control) return false;
    return true;
}

// True when `[[project/page]]` can say this name; new names have to be like that.
inline bool linkable(const Ref &r) {
    for (const QString &part : {r.project, r.page}) {
        if (part != part.trimmed()) return false;
        for (const char *mark : {"#", "|", "[[", "]]"})
            if (part.contains(mark)) return false;
    }
    return true;
}

inline std::optional<Ref> parse(const QString &name) {
    const QStringList parts = name.split('/');
    if (parts.size() != 2) return {};
    QString page = parts[1];
    if (page.endsWith(".md")) page.chop(3);
    if (!plainName(parts[0]) || !plainName(page)) return {};
    return Ref{parts[0], page};
}

// The user's shell keeps notes as .txt files straight in the folder. They show as the
// project "shell", unless a real folder has that name, and stay where they are.
inline bool shellNotes(const QString &root, const QString &project) {
    const QFileInfo folder(root + "/shell");
    return project == "shell" && !folder.exists() && !folder.isSymLink();
}
inline QString keptInPlace() {
    return lang::t("The shell's notes stay where they are: they cannot be made, renamed or moved here.",
                   "Die Notizen der Shell bleiben, wo sie sind: Hier lassen sie sich nicht anlegen, umbenennen oder verschieben.");
}

inline QString dirOf(const QString &root, const Ref &r) { return shellNotes(root, r.project) ? root : root + "/" + r.project; }
inline QString pathOf(const QString &root, const Ref &r) {
    return dirOf(root, r) + "/" + r.page + (shellNotes(root, r.project) ? ".txt" : ".md");
}

inline bool realDir(const QString &path) {
    const QFileInfo i(path);
    return !i.isSymLink() && i.isDir();
}
inline bool realFile(const QString &path) {
    const QFileInfo i(path);
    return !i.isSymLink() && i.isFile();
}

inline Listing list(const QString &root) {
    Listing out;
    const auto dirs = QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    for (const QFileInfo &dir : dirs) {
        if (!plainName(dir.fileName())) continue;
        QStringList pages;
        const auto files = QDir(dir.filePath()).entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name);
        for (const QFileInfo &f : files) {
            const QString name = f.fileName();
            if (name.endsWith(".md") && plainName(name.chopped(3))) pages << name.chopped(3);
        }
        pages.sort();
        out.insert(dir.fileName(), pages);
    }
    if (shellNotes(root, "shell")) {
        QStringList pages;
        for (const QFileInfo &f : QDir(root).entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name)) {
            const QString name = f.fileName();
            if (name.endsWith(".txt") && plainName(name.chopped(4))) pages << name.chopped(4);
        }
        pages.sort();
        if (!pages.isEmpty()) out.insert("shell", pages);
    }
    return out;
}

// The page's bytes, or nothing when there is no such regular file to read.
inline std::optional<QByteArray> peek(const QString &root, const Ref &r) {
    // The notes folder itself may be a link.
    if (!(shellNotes(root, r.project) || realDir(dirOf(root, r))) || !realFile(pathOf(root, r))) return {};
    QFile f(pathOf(root, r));
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

// The lock `notes` takes while it writes (flock on <root>/.lock).
class Lock {
    int fd;
public:
    // Waits two seconds at most: the window must not freeze on someone else's lock.
    explicit Lock(const QString &root)
        : fd(::open(QFile::encodeName(root + "/.lock").constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644)) {
        QElapsedTimer waited;
        waited.start();
        while (fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) != 0) {
            if (waited.elapsed() > 2000) { ::close(fd); fd = -1; }
            else ::usleep(20000);
        }
    }
    ~Lock() { if (fd >= 0) ::close(fd); }
    Lock(const Lock &) = delete;
    bool held() const { return fd >= 0; }
};

inline bool isLineEnd(QChar c) {
    const char16_t u = c.unicode();
    return u == '\n' || u == '\r' || u == 0x2028 || u == 0x2029 || u == 0xFDD0 || u == 0xFDD1;
}

// Reads bytes as the editor will show them and remembers every line end.
inline bool decode(const QByteArray &bytes, Doc &doc) {
    QByteArray body = bytes;
    const bool bom = body.startsWith("\xEF\xBB\xBF");
    if (bom) body.remove(0, 3);
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    const QString raw = utf8(body);
    if (utf8.hasError()) return false;
    QString text;
    QStringList ends;
    text.reserve(raw.size());
    for (qsizetype i = 0; i < raw.size(); ++i) {
        if (!isLineEnd(raw[i])) { text += raw[i]; continue; }
        const int width = raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n' ? 2 : 1;
        ends << raw.mid(i, width);
        text += '\n';
        i += width - 1;
    }
    doc = Doc{text, bytes, ends, bom};
    return true;
}

inline bool load(const QString &root, const Ref &r, Doc &doc, QString &err) {
    const auto bytes = peek(root, r);
    if (!bytes) { err = lang::t("Cannot read page: ", "Seite lässt sich nicht lesen: ") + pathOf(root, r); return false; }
    if (!decode(*bytes, doc)) { err = lang::t("Not valid UTF-8, not opened: ", "Kein gültiges UTF-8, nicht geöffnet: ") + pathOf(root, r); return false; }
    return true;
}

// The line end the page mostly uses.
inline QString usualEnd(const Doc &doc) {
    const qsizetype crlf = doc.ends.count("\r\n");
    return crlf > 0 && crlf >= doc.ends.count("\n") ? "\r\n" : "\n";
}

// Lines that did not change keep the line end they had.
inline QByteArray encode(const Doc &doc, const QString &text) {
    const QStringList before = doc.text.split('\n'), after = text.split('\n');
    const qsizetype limit = qMin(before.size(), after.size());
    qsizetype head = 0, tail = 0;
    while (head < limit && before[head] == after[head]) ++head;
    while (tail < limit - head && before[before.size() - 1 - tail] == after[after.size() - 1 - tail]) ++tail;
    const QString usual = usualEnd(doc);
    QString out;
    for (qsizetype i = 0; i < after.size(); ++i) {
        out += after[i];
        if (i + 1 == after.size()) break;
        qsizetype old = -1;
        if (i < head || before.size() == after.size()) old = i;
        else if (i >= after.size() - tail) old = i - after.size() + before.size();
        out += old >= 0 && old < doc.ends.size() ? doc.ends[old] : usual;
    }
    return (doc.bom ? QByteArray("\xEF\xBB\xBF") : QByteArray()) + out.toUtf8();
}

// Writes `text` over the page. Unless `force`, only if the file is still what `doc` says.
inline Result save(const QString &root, const Ref &r, Doc &doc, const QString &text, QString &err, bool force = false) {
    const QString path = pathOf(root, r);
    Lock lock(root);
    if (!lock.held()) { err = lang::t("Cannot lock ", "Sperre nicht möglich in ") + root; return Failed; }
    const QFileInfo dir(dirOf(root, r)), file(path);
    if ((!shellNotes(root, r.project) && dir.isSymLink()) || file.isSymLink()) { err = lang::t("Link, not written to: ", "Verknüpfung, wird nicht beschrieben: ") + path; return Failed; }
    if (!force) {
        const auto now = peek(root, r);
        if (!now || *now != doc.disk) { err = lang::t("The file was changed outside.", "Die Datei wurde außerhalb geändert."); return Conflict; }
    }
    if (file.exists() && !file.permission(QFile::WriteOwner)) { err = lang::t("Read-only: ", "Schreibgeschützt: ") + path; return Failed; }
    if (!QDir().mkpath(dir.filePath())) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + dir.filePath(); return Failed; }
    const QByteArray bytes = encode(doc, text);
    QSaveFile out(path);
    bool written = out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size();
    if (written && !force) {  // writers that ignore the lock: look once more, right before replacing
        const auto now = peek(root, r);
        if (!now || *now != doc.disk) {
            out.cancelWriting();
            err = lang::t("The file was changed outside.", "Die Datei wurde außerhalb geändert.");
            return Conflict;
        }
    }
    if (!written || !out.commit()) {
        err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + out.errorString();
        return Failed;
    }
    decode(bytes, doc);
    return Saved;
}

// Never replaces anything that is already there.
// `conflictCopy`: the one kind of new file the shell's notes may get.
inline bool create(const QString &root, const Ref &r, const QString &text, QString &err, bool conflictCopy = false) {
    if (!conflictCopy && shellNotes(root, r.project)) { err = keptInPlace(); return false; }
    const QString name = r.project + "/" + r.page;
    if (!QDir().mkpath(root)) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + root; return false; }
    Lock lock(root);
    if (!lock.held()) { err = lang::t("Cannot lock ", "Sperre nicht möglich in ") + root; return false; }
    const QFileInfo dir(dirOf(root, r));
    if (!shellNotes(root, r.project) && (dir.isSymLink() || (dir.exists() && !dir.isDir()))) { err = lang::t("Not a project folder: ", "Kein Projektordner: ") + r.project; return false; }
    if (!QDir().mkpath(dir.filePath())) { err = lang::t("Cannot create folder: ", "Ordner nicht anlegbar: ") + dir.filePath(); return false; }
    QFile f(pathOf(root, r));
    const QFileInfo target(f);
    if (target.isSymLink() || target.exists()) { err = lang::t("Page already exists: ", "Seite gibt es schon: ") + name; return false; }
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        err = lang::t("Cannot create page (", "Seite nicht anlegbar (") + f.errorString() + "): " + name;
        return false;
    }
    const QByteArray bytes = text.toUtf8();
    if (f.write(bytes) != bytes.size() || !f.flush()) { err = lang::t("Saving failed: ", "Speichern fehlgeschlagen: ") + name; return false; }
    return true;
}

// Puts `text` next to the page under a new name.
inline std::optional<Ref> saveCopy(const QString &root, const Ref &r, const QString &text, QString &err) {
    for (int n = 1; n < 100; ++n) {
        const QString suffix = n == 1 ? lang::t(" (conflict)", " (Konflikt)") : lang::t(" (conflict %1)", " (Konflikt %1)").arg(n);
        QString base = r.page;  // file names end at 255 bytes, saving needs a few spare
        while (!base.isEmpty() && (base + suffix).toUtf8().size() > 240) base.chop(1);
        const Ref copy{r.project, base + suffix};
        if (QFileInfo::exists(pathOf(root, copy))) continue;
        if (create(root, copy, text, err, true)) return copy;
        return {};
    }
    err = lang::t("Too many conflict copies of ", "Zu viele Konfliktkopien von ") + r.page;
    return {};
}

}  // namespace store
