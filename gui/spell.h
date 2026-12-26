// German and English spelling through enchant; a word is fine when either language has it.
#pragma once
#include "index.h"
#include <enchant.h>
#include <glib.h>
#include <numeric>

namespace spell {

inline bool on = true;
inline std::function<bool(const QString &)> known;                // unset: no dictionary
inline std::function<bool(const QString &)> german;               // the German ones alone
inline std::function<QStringList(const QString &)> suggestions;
inline QSet<QString> learned;  // own words, in <notes>/.words
inline QString file;

inline bool available() { return bool(known); }

// Opens the installed dictionaries. Without any, nothing is ever marked.
inline void start() {
    // enchant grumbles on stderr about every backend that is not installed.
    g_log_set_handler("libenchant", GLogLevelFlags(G_LOG_LEVEL_WARNING), [](const char *, GLogLevelFlags, const char *, void *) {}, nullptr);
    static EnchantBroker *broker = enchant_broker_init();
    static QList<EnchantDict *> books;
    if (books.isEmpty())
        for (const char *tag : {"de_DE", "de_AT", "de_CH", "en_US", "en_GB"})
            if (enchant_broker_dict_exists(broker, tag))
                if (EnchantDict *book = enchant_broker_request_dict(broker, tag)) books << book;
    if (books.isEmpty()) return;
    static QList<EnchantDict *> deutsch;
    if (deutsch.isEmpty())
        for (EnchantDict *book : books) {
            bool is = false;
            enchant_dict_describe(book, [](const char *tag, const char *, const char *, const char *, void *out) { *static_cast<bool *>(out) = QByteArray(tag).startsWith("de"); }, &is);
            if (is) deutsch << book;
        }
    static const auto check = [](const QList<EnchantDict *> &in, QHash<QString, bool> &seen, const QString &word) {
        const auto found = seen.constFind(word);
        if (found != seen.constEnd()) return *found;
        const QByteArray bytes = word.toUtf8();
        bool right = false;
        for (EnchantDict *book : in) right = right || enchant_dict_check(book, bytes.constData(), bytes.size()) == 0;
        if (seen.size() > 50000) seen.clear();
        seen.insert(word, right);
        return right;
    };
    known = [](const QString &word) {
        static QHash<QString, bool> seen;
        return check(books, seen, word);
    };
    german = [](const QString &word) {
        static QHash<QString, bool> seen;
        return check(deutsch, seen, word);
    };
    suggestions = [](const QString &word) {
        const QByteArray bytes = word.toUtf8();
        QList<QStringList> each;
        for (EnchantDict *book : books) {
            size_t n = 0;
            char **found = enchant_dict_suggest(book, bytes.constData(), bytes.size(), &n);
            QStringList list;
            for (size_t i = 0; i < n; ++i) list << QString::fromUtf8(found[i]);
            if (found) enchant_dict_free_string_list(book, found);
            each << list;
        }
        // All of both languages; suggest() puts the nearest first.
        QStringList out;
        for (int i = 0; i < 8; ++i)
            for (const QStringList &list : each)
                if (i < list.size() && !out.contains(list[i])) out << list[i];
        return out;
    };
}

inline bool wrong(const QString &word) {
    if (!known || learned.contains(word) || learned.contains(word.toLower())) return false;
    const QString plain = QString(word).replace(QChar(0x2019), '\'');
    // "geht's", "gibt's", "Anna's": fine when the word before the apostrophe is.
    if (known(word) || known(plain) || (plain.endsWith("'s") && known(plain.chopped(2)))) return false;
    // German glues nouns together, and no dictionary lists them all: "Notizordner".
    // Common slips that happen to split into two words stay marked.
    static const QRegularExpression slips("^(wieder(spr|stand)|gallerie|addresse)|standart", QRegularExpression::CaseInsensitiveOption);
    if (german && word.size() >= 8 && word.size() <= 60 && word[0].isUpper() && !slips.match(word).hasMatch())
        for (qsizetype i = 4; i <= word.size() - 4; ++i) {
            const QString head = word.left(i), tail = word[i].toUpper() + word.mid(i + 1);
            if (german(tail) && (german(head) || (head.endsWith('s') && german(head.chopped(1))))) return false;
        }
    return true;
}

// How many letters have to change to get from one word to the other.
inline int distance(const QString &a, const QString &b) {
    QList<int> row(b.size() + 1);
    std::iota(row.begin(), row.end(), 0);
    for (qsizetype i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = int(i);
        for (qsizetype j = 1; j <= b.size(); ++j) {
            const int above = row[j];
            row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (a[i - 1].toLower() != b[j - 1].toLower())});
            diagonal = above;
        }
    }
    return row[b.size()];
}

// Up to six, the nearest first.
inline QStringList suggest(const QString &word) {
    if (word.size() > 24) return {};  // the dictionaries would take seconds
    QStringList found = suggestions ? suggestions(word) : QStringList();
    std::stable_sort(found.begin(), found.end(), [&](const QString &a, const QString &b) { return distance(word, a) < distance(word, b); });
    return found.mid(0, 6);
}

inline void load(const QString &root) {
    file = root + "/.words";
    learned.clear();
    QFile words(file);
    if (words.open(QFile::ReadOnly))
        for (const QString &word : QString::fromUtf8(words.readAll()).split('\n', Qt::SkipEmptyParts)) learned.insert(word.trimmed());
}

inline void learn(const QString &word) {
    learned.insert(word);
    QDir().mkpath(QFileInfo(file).path());
    QFile words(file);
    if (!words.open(QFile::ReadWrite)) return;
    const QByteArray old = words.readAll();  // leaves the position at the end
    words.write((old.isEmpty() || old.endsWith('\n') ? "" : "\n") + word.toUtf8() + "\n");
}

struct Word {
    qsizetype from, length;
};

// The words of a line of prose that are worth checking: not code, comments, links,
// addresses, paths, identifiers or abbreviations.
inline QList<Word> words(const QString &line) {
    static const QRegularExpression hidden("<!--.*?(-->|$)|\\[\\[[^\\]]*(\\]\\]|$)|\\]\\([^)]*\\)?|<[^>]*>");
    static const QRegularExpression chunk("\\S+"), technical("[0-9_@/\\\\=]|[\\p{L}]\\.[\\p{L}]|:[^\\s]|^--"),
        word("\\p{L}+(['\\x{2019}]\\p{L}+)*");
    QString prose = page::withoutCode(line);
    auto masked = hidden.globalMatch(prose);
    while (masked.hasNext()) {
        const auto m = masked.next();
        for (qsizetype i = m.capturedStart(); i < m.capturedEnd(); ++i) prose[i] = ' ';
    }
    QList<Word> out;
    auto chunks = chunk.globalMatch(prose);
    while (chunks.hasNext()) {
        const auto c = chunks.next();
        if (technical.match(c.captured()).hasMatch()) continue;
        auto found = word.globalMatch(c.captured());
        while (found.hasNext()) {
            const auto m = found.next();
            const QString text = m.captured();
            const bool inner = std::any_of(text.begin() + 1, text.end(), [](QChar ch) { return ch.isUpper(); });
            if (text.size() > 1 && !inner) out << Word{c.capturedStart() + m.capturedStart(), m.capturedLength()};
        }
    }
    return out;
}

}  // namespace spell
