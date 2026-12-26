// Earlier states of a page, and putting two changes of one page together.
#pragma once
#include "store.h"

namespace history {

// `<root>/.history/<project>/<page>/<milliseconds>.md`, the same place `notes` uses.
inline QString folder(const QString &root, const store::Ref &r) { return root + "/.history/" + r.project + "/" + r.page; }

inline bool isId(const QString &id) {
    static const QRegularExpression digits("^[0-9]+$");
    return digits.match(id).hasMatch();
}

// Newest first.
inline QStringList states(const QString &root, const store::Ref &r) {
    QStringList out;
    for (const QString &name : QDir(folder(root, r)).entryList(QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed))
        if (name.endsWith(".md") && isId(name.chopped(3))) out << name.chopped(3);
    return out;
}

inline std::optional<QByteArray> read(const QString &root, const store::Ref &r, const QString &id) {
    QFile f(folder(root, r) + "/" + id + ".md");
    if (!isId(id) || !f.open(QIODevice::ReadOnly)) return {};
    return f.readAll();
}

// Keeps `bytes`, unless the newest state already holds them. The newest 200 stay.
inline bool keep(const QString &root, const store::Ref &r, const QByteArray &bytes) {
    store::Lock lock(root);
    if (!lock.held() || !QDir().mkpath(folder(root, r))) return false;
    QStringList kept = states(root, r);
    if (!kept.isEmpty() && read(root, r, kept.first()) == std::optional<QByteArray>(bytes)) return true;
    qint64 id = QDateTime::currentMSecsSinceEpoch();
    if (!kept.isEmpty()) id = qMax(id, kept.first().toLongLong() + 1);
    QSaveFile out(folder(root, r) + "/" + QString::number(id).rightJustified(14, '0') + ".md");
    if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) return false;
    while (kept.size() >= 200) QFile::remove(folder(root, r) + "/" + kept.takeLast() + ".md");
    return true;
}

// For every line of `base` the line of `other` that carries it on, else -1.
// False when the changed part is too large to compare.
inline bool match(const QStringList &base, const QStringList &other, QList<int> &to) {
    const int n = base.size(), m = other.size();
    to = QList<int>(n, -1);
    int head = 0, tail = 0;
    while (head < qMin(n, m) && base[head] == other[head]) { to[head] = head; ++head; }
    while (tail < qMin(n, m) - head && base[n - 1 - tail] == other[m - 1 - tail]) { to[n - 1 - tail] = m - 1 - tail; ++tail; }
    const qint64 rows = n - head - tail, columns = m - head - tail;
    if (rows == 0 || columns == 0) return true;
    if (rows * columns > 4000000) return false;
    QList<int> length((rows + 1) * (columns + 1), 0);
    const auto at = [&](qint64 i, qint64 j) -> int & { return length[i * (columns + 1) + j]; };
    for (qint64 i = rows - 1; i >= 0; --i)
        for (qint64 j = columns - 1; j >= 0; --j)
            at(i, j) = base[head + i] == other[head + j] ? at(i + 1, j + 1) + 1 : qMax(at(i + 1, j), at(i, j + 1));
    for (qint64 i = 0, j = 0; i < rows && j < columns;) {
        if (base[head + i] == other[head + j]) to[head + i++] = head + j++;
        else if (at(i + 1, j) >= at(i, j + 1)) ++i;
        else ++j;
    }
    return true;
}

// Both changes applied to `base`, or nothing when they touch the same lines.
inline std::optional<QString> merge(const QString &base, const QString &mine, const QString &theirs) {
    const QStringList b = base.split('\n'), m = mine.split('\n'), t = theirs.split('\n');
    QList<int> toMine, toTheirs;
    if (!match(b, m, toMine) || !match(b, t, toTheirs)) return {};
    QStringList out;
    int ib = 0, im = 0, it = 0;
    for (int anchor = 0; anchor <= b.size(); ++anchor) {
        const bool end = anchor == b.size();
        if (!end && (toMine[anchor] < 0 || toTheirs[anchor] < 0)) continue;
        const int am = end ? m.size() : toMine[anchor], at = end ? t.size() : toTheirs[anchor];
        const QStringList old = b.mid(ib, anchor - ib), a = m.mid(im, am - im), c = t.mid(it, at - it);
        const auto before = [&](const QStringList &x) { return x.size() >= old.size() && x.mid(x.size() - old.size()) == old; };
        const auto after = [&](const QStringList &x) { return x.size() >= old.size() && x.mid(0, old.size()) == old; };
        if (a == old) out += c;
        else if (c == old || a == c) out += a;
        // One side only added lines below or above what the other one changed.
        else if (!old.isEmpty() && after(c)) out += a + c.mid(old.size());
        else if (!old.isEmpty() && before(c)) out += c.mid(0, c.size() - old.size()) + a;
        else if (!old.isEmpty() && after(a)) out += c + a.mid(old.size());
        else if (!old.isEmpty() && before(a)) out += a.mid(0, a.size() - old.size()) + c;
        else return {};
        if (!end) out << b[anchor];
        ib = anchor + 1;
        im = am + 1;
        it = at + 1;
    }
    return out.join('\n');
}

}  // namespace history
