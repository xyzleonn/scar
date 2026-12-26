// What a page's Markdown means: the same reading of links and tasks as `notes` has.
#pragma once
#include "store.h"

namespace page {

// A line that opens or closes a code fence.
struct Fence {
    QChar mark;
    qsizetype length;
    bool bare;  // nothing follows, so it can close a block
};

inline std::optional<Fence> fenceAt(const QString &raw) {
    qsizetype indent = 0;
    while (indent < raw.size() && raw[indent] == ' ') ++indent;
    const QChar c = indent < raw.size() ? raw[indent] : QChar();
    if (indent > 3 || (c != '`' && c != '~')) return {};
    qsizetype end = indent;
    while (end < raw.size() && raw[end] == c) ++end;
    const QString rest = raw.mid(end).trimmed();
    if (end - indent < 3 || (c == '`' && rest.contains('`'))) return {};
    return Fence{c, end - indent, rest.isEmpty()};
}

// For every line: true when it is prose, false inside a code fence.
inline QList<bool> prose(const QStringList &lines) {
    QList<bool> out;
    QChar mark;  // of the open fence
    qsizetype length = 0;
    for (const QString &raw : lines) {
        const auto fence = fenceAt(raw);
        if (length) {
            if (fence && fence->bare && fence->mark == mark && fence->length >= length) length = 0;
            out << false;
        } else if (fence) {
            mark = fence->mark;
            length = fence->length;
            out << false;
        } else {
            out << true;
        }
    }
    return out;
}

// The line with its inline code blanked out; every position stays where it was.
inline QString withoutCode(QString line) {
    static const QRegularExpression code("(?<!`)(`+)(?!`).*?(?<!`)\\1(?!`)");
    auto found = code.globalMatch(line);
    while (found.hasNext()) {
        const auto m = found.next();
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i) line[i] = ' ';
    }
    return line;
}

struct Link {
    qsizetype from, to;  // the text between the brackets, inside its line
    QString target;
};

inline QList<Link> linksInLine(const QString &line) {
    QList<Link> out;
    static const QRegularExpression link("\\[\\[((?:(?!\\[\\[|\\]\\]).)*)\\]\\]");
    auto found = link.globalMatch(withoutCode(line));
    while (found.hasNext()) {
        const auto m = found.next();
        QString name = m.captured(1).section('|', 0, 0).section('#', 0, 0);
        // Only plain spaces and tabs are trimmed, as `notes` does it.
        const auto blank = [](QChar ch) { return ch == ' ' || ch == '\t' || ch == '\r'; };
        while (!name.isEmpty() && blank(name.front())) name.remove(0, 1);
        while (!name.isEmpty() && blank(name.back())) name.chop(1);
        if (name.endsWith('\\')) name.chop(1);  // [[page\|title]], as written in a table
        if (name.endsWith(".md")) name.chop(3);
        if (!name.isEmpty()) out << Link{m.capturedStart(1), m.capturedEnd(1), name};
    }
    return out;
}

// Link targets in order of appearance, each once.
inline QStringList links(const QString &text) {
    const QStringList lines = text.split('\n');
    const QList<bool> read = prose(lines);
    QStringList out;
    for (qsizetype i = 0; i < lines.size(); ++i)
        if (read[i])
            for (const Link &l : linksInLine(lines[i]))
                if (!out.contains(l.target)) out << l.target;
    return out;
}

// Page names are sorted.
inline bool has(const store::Listing &all, const QString &project, const QString &name) {
    const auto found = all.constFind(project);
    return found != all.constEnd() && std::binary_search(found->begin(), found->end(), name);
}

// `project/page` as written; a bare name means the page in `from`'s project,
// else the one in the alphabetically first project.
inline std::optional<store::Ref> resolve(const store::Listing &all, const store::Ref &from, const QString &target) {
    if (target.contains('/')) {
        const QString project = target.section('/', 0, 0), name = target.section('/', 1);
        if (has(all, project, name)) return store::Ref{project, name};
        return {};
    }
    if (has(all, from.project, target)) return store::Ref{from.project, target};
    for (auto it = all.begin(); it != all.end(); ++it)
        if (std::binary_search(it->begin(), it->end(), target)) return store::Ref{it.key(), target};
    return {};
}

// A page's text, read again only when the file changed.
inline QString textOf(const QString &root, const store::Ref &r) {
    struct Entry { qint64 changed, size; QString text; };
    static QHash<QString, Entry> cache;
    const QString path = store::pathOf(root, r);
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isFile()) {
        cache.remove(path);
        return {};
    }
    const qint64 changed = info.lastModified().toMSecsSinceEpoch(), size = info.size();
    const auto found = cache.constFind(path);
    if (found != cache.constEnd() && found->changed == changed && found->size == size) return found->text;
    store::Doc doc;
    QString err;
    const QString read = store::load(root, r, doc, err) ? doc.text : QString();
    cache.insert(path, {changed, size, read});
    return read;
}

// A page's links.
inline QStringList linksOf(const QString &root, const store::Ref &r) { return links(textOf(root, r)); }

// The pages that link to `target`, as project/page.
inline QStringList backlinks(const QString &root, const store::Ref &target) {
    const store::Listing all = store::list(root);
    QStringList out;
    for (auto it = all.begin(); it != all.end(); ++it)
        for (const QString &name : it.value()) {
            const store::Ref from{it.key(), name};
            if (from == target) continue;
            for (const QString &link : linksOf(root, from))
                if (resolve(all, from, link) == std::optional<store::Ref>(target)) {
                    out << it.key() + "/" + name;
                    break;
                }
        }
    return out;
}

struct Hit {
    store::Ref ref;
    int line;  // from 0; -1 for a match on the page's name
    QString text;
};

// How well a page name fits what was typed: lower is better, -1 not at all.
// The typed letters only have to appear in that order.
inline int fit(const QString &name, const QString &query) {
    if (const qsizetype at = name.indexOf(query, 0, Qt::CaseInsensitive); at >= 0) return int(at);
    if (query.size() < 2 || query.contains(' ')) return -1;
    qsizetype at = 0, gaps = 0;
    for (const QChar c : query) {
        const qsizetype found = name.indexOf(c, at, Qt::CaseInsensitive);
        if (found < 0) return -1;
        gaps += found - at;
        at = found + 1;
    }
    return int(1000 + gaps);
}

// Every page as project/page, those that fit `query` first.
inline QStringList fitting(const store::Listing &all, const QString &query) {
    QList<std::pair<int, QString>> found;
    for (auto it = all.begin(); it != all.end(); ++it)
        for (const QString &name : it.value()) {
            const QString full = it.key() + "/" + name;
            if (const int score = fit(full, query); score >= 0) found << std::pair{score, full};
        }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QStringList out;
    for (const auto &entry : found) out << entry.second;
    return out;
}

struct Heading {
    int line, level;  // line from 0
    QString text;
};

inline QList<Heading> headings(const QString &text) {
    static const QRegularExpression heading("^ {0,3}(#{1,6}) +(.*)$");
    const QStringList lines = text.split('\n');
    const QList<bool> read = prose(lines);
    QList<Heading> out;
    for (qsizetype i = 0; i < lines.size(); ++i)
        if (read[i])
            if (const auto m = heading.match(lines[i]); m.hasMatch())
                out << Heading{int(i), int(m.capturedLength(1)), m.captured(2).trimmed()};
    return out;
}

// Pages whose name fits `query`, then matching lines; at most 50.
inline QList<Hit> search(const QString &root, const QString &query) {
    const store::Listing all = store::list(root);
    QList<Hit> names, lines;
    for (const QString &full : fitting(all, query)) names << Hit{{full.section('/', 0, 0), full.section('/', 1)}, -1, {}};
    for (auto it = all.begin(); it != all.end(); ++it)
        for (const QString &name : it.value()) {
            const store::Ref r{it.key(), name};
            const QStringList body = textOf(root, r).split('\n');
            for (qsizetype i = 0; i < body.size() && lines.size() < 50; ++i)
                if (body[i].contains(query, Qt::CaseInsensitive)) lines << Hit{r, int(i), body[i].trimmed()};
        }
    return (names + lines).mid(0, 50);
}

// Open tasks of all pages, at most 100.
inline QList<Hit> openTasks(const QString &root) {
    static const QRegularExpression task("^[ \\t]*[-*] \\[ \\]( |$)");
    const store::Listing all = store::list(root);
    QList<Hit> out;
    for (auto it = all.begin(); it != all.end(); ++it)
        for (const QString &name : it.value()) {
            const store::Ref r{it.key(), name};
            const QStringList body = textOf(root, r).split('\n');
            const QList<bool> read = prose(body);
            for (qsizetype i = 0; i < body.size() && out.size() < 100; ++i)
                if (read[i])
                    if (const auto m = task.match(body[i]); m.hasMatch()) out << Hit{r, int(i), body[i].mid(m.capturedEnd()).trimmed()};
        }
    return out;
}

}  // namespace page
