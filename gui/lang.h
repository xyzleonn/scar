// The window's language: English unless <root>/.lang says "de".
#pragma once
#include <QtWidgets>

namespace lang {

inline bool german = false;

// Picks the text in the chosen language.
inline QString t(const char *en, const char *de) { return QString::fromUtf8(german ? de : en); }

inline void load(const QString &root) {
    QFile f(root + "/.lang");
    german = f.open(QIODevice::ReadOnly) && f.read(16).trimmed() == "de";
}

inline void save(const QString &root) {
    QDir().mkpath(root);
    QSaveFile f(root + "/.lang");
    if (f.open(QIODevice::WriteOnly) && f.write(german ? "de\n" : "en\n") > 0) f.commit();
}

}  // namespace lang
