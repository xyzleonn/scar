#include "window.h"

// Minimal floating quick-capture input (--capture) styled to match hyprland-rice-blood and Vell.
static int runCapture(QApplication &app, const QString &root) {
    QWidget box;
    box.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    box.setStyleSheet(
        "QWidget { background: #111111; border: 2px solid #242424; border-radius: 10px; color: #f5f5f5; }"
        "QLabel { border: none; color: #a8a8a8; font-size: 9pt; font-weight: 600; letter-spacing: 0.5px; }"
        "QLineEdit { background: #000000; color: #f5f5f5; border: 1px solid #242424; border-radius: 8px; padding: 10px 12px; font-size: 12pt; }"
        "QLineEdit:focus { border-color: #f5f5f5; }");
    QFont font;
    font.setFamilies({"Inter", "Segoe UI", "Adwaita Sans", "sans-serif"});
    box.setFont(font);
    box.setFixedWidth(560);

    auto *lay = new QVBoxLayout(&box);
    lay->setContentsMargins(16, 14, 16, 16);
    lay->setSpacing(10);
    auto *head = new QLabel("QUICK CAPTURE · INBOX");
    auto *input = new QLineEdit;
    input->setPlaceholderText(lang::t("Capture a note or task — Enter saves, Esc closes", "Notiz oder Aufgabe — Enter speichert, Esc schließt"));
    lay->addWidget(head);
    lay->addWidget(input);

    QObject::connect(input, &QLineEdit::returnPressed, &box, [&] {
        const QString text = input->text().trimmed();
        if (!text.isEmpty()) {
            const store::Ref r{"inbox", QDate::currentDate().toString(Qt::ISODate)};
            QString err;
            if (store::peek(root, r)) {
                store::Doc doc;
                if (store::load(root, r, doc, err)) {
                    QString body = doc.text;
                    if (!body.isEmpty() && !body.endsWith('\n')) body += '\n';
                    body += "- " + text + "\n";
                    store::save(root, r, doc, body, err);
                }
            } else {
                store::create(root, r, "# " + r.page + "\n\n- " + text + "\n", err);
            }
        }
        app.quit();
    });
    auto *esc = new QShortcut(QKeySequence(Qt::Key_Escape), &box);
    QObject::connect(esc, &QShortcut::activated, &box, [&] { app.quit(); });

    box.show();
    input->setFocus();
    return app.exec();
}

// scar-window [--picture FILE [projekt/seite] | --capture]
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("scar");
    app.setDesktopFileName("scar");
    QString root = qEnvironmentVariable("NOTES_DIR");
    if (root.isEmpty()) root = QDir::homePath() + "/Documents/Notes";
    const QStringList args = app.arguments();
    if (args.size() > 1 && args[1] == "--capture") return runCapture(app, root);
    const bool picture = args.size() > 2 && args[1] == "--picture";
    if (!picture && Window::raiseRunning(root)) return 0;  // one window per notes folder
    spell::start();
    Window window(root);
    QObject::connect(&app, &QApplication::aboutToQuit, &window, [&] {
        if (!picture) window.saveSession();
        window.leave();
    });
    if (!picture) window.restoreSession();
    if (!picture && window.needsWelcome()) window.showWelcome();
    window.show();
    const bool listening = window.serve();
    if (!listening) window.statusBar()->showMessage(lang::t("`scar open` goes to another window or is not possible here.", "`scar open` geht an ein anderes Fenster oder ist hier nicht möglich."), 8000);

    if (picture) {
        if (args.value(3) == "welcome") window.showWelcome();
        else if (args.size() > 3)
            if (const auto ref = store::parse(args[3])) window.open(*ref);
        QTimer::singleShot(500, &window, [&] {
            window.grab().save(args[2]);
            app.quit();
        });
    }
    return app.exec();
}
