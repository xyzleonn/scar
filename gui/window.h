#pragma once
#include "ask.h"
#include "blocks.h"
#include "editor.h"
#include "history.h"
#include "index.h"
#include "lang.h"
#include "ops.h"
#include <QtNetwork>
#include "store.h"
#include "table.h"
#include "welcome.h"

// Shows a rendered page. Pictures come only from ordinary files inside the notes.
struct Reader : QTextBrowser {
    QString base, folder;  // the notes, and the page's project in them

    QVariant loadResource(int type, const QUrl &url) override {
        if (type != QTextDocument::ImageResource) return {};
        const QString name = url.isLocalFile() ? url.toLocalFile() : url.scheme().isEmpty() ? url.path() : QString();
        const QFileInfo file(QDir(folder).absoluteFilePath(name));
        const QString real = file.canonicalFilePath();
        QImage picture;
        if (!name.isEmpty() && file.isFile() && file.size() < 20000000 && real.startsWith(QDir(base).canonicalPath() + "/")) {
            QImageReader read(real);
            const QSize size = read.size();
            if (size.isValid() && qint64(size.width()) * size.height() < 40000000) picture = read.read();
        }
        // Never nothing: Qt would then go and open the name itself.
        if (picture.isNull()) {
            picture = QImage(1, 1, QImage::Format_ARGB32);
            picture.fill(Qt::transparent);
        }
        return picture;
    }
};

// The page an entry of the list stands for; its text may be a title instead.
inline QString pageOf(const QTreeWidgetItem *item) { return item->data(0, Qt::UserRole).toString(); }

// The pages of all projects; a page can be dragged onto another project.
struct Tree : QTreeWidget {
    std::function<void(const QString &project, const QString &page, const QString &to)> moved;
    QString project, page;  // what is being dragged; the items may be rebuilt meanwhile

    void startDrag(Qt::DropActions actions) override {
        const QTreeWidgetItem *item = currentItem();
        if (!item || !item->parent()) return;
        project = item->parent()->text(0);
        page = item->data(0, Qt::UserRole).toString();
        QTreeWidget::startDrag(actions);
    }
    void dropEvent(QDropEvent *e) override {
        QTreeWidgetItem *target = itemAt(e->position().toPoint());
        e->setDropAction(Qt::IgnoreAction);  // the files move, the list is rebuilt from them
        e->accept();
        if (!target || e->source() != this || !moved) return;
        const QString to = (target->parent() ? target->parent() : target)->text(0);
        // After the drag has ended, so that rebuilding the list is safe.
        if (to != project) QTimer::singleShot(0, this, [this, from = project, name = page, to] { moved(from, name, to); });
    }
};

struct Window : QMainWindow {
    Editor *editor = new Editor;
    Tree *tree = new Tree;
    Welcome *welcome = nullptr;
    QPushButton *theirs = new QPushButton;
    QPushButton *mine = new QPushButton;

    explicit Window(const QString &root) : root(root) {
        lang::load(root);
        auto *side = new QWidget;
        auto *sideLayout = new QVBoxLayout(side);
        sideLayout->setContentsMargins(0, 0, 0, 0);
        sideLayout->setSpacing(0);
        auto *add = new QPushButton;
        auto *addProject = new QPushButton;
        add->setObjectName("addPage");
        addProject->setObjectName("addProject");
        add->setCursor(Qt::PointingHandCursor);
        addProject->setCursor(Qt::PointingHandCursor);
        sideLayout->addWidget(tree, 1);
        auto *sideFoot = new QWidget;
        sideFoot->setObjectName("sideFoot");
        sideFoot->setAttribute(Qt::WA_StyledBackground);
        auto *footLayout = new QVBoxLayout(sideFoot);
        footLayout->setContentsMargins(8, 8, 8, 8);
        footLayout->setSpacing(2);
        footLayout->addWidget(add);
        footLayout->addWidget(addProject);
        sideLayout->addWidget(sideFoot);
        tree->setHeaderHidden(true);
        tree->setFrameShape(QFrame::NoFrame);
        tree->setIndentation(14);
        tree->setUniformRowHeights(false);
        tree->setDragDropMode(QAbstractItemView::InternalMove);
        tree->moved = [this](const QString &project, const QString &page, const QString &to) { dropPage({project, page}, to); };

        auto *main = new QWidget;
        auto *mainLayout = new QVBoxLayout(main);
        mainLayout->setContentsMargins(0, 0, 0, 0);
        mainLayout->setSpacing(0);
        auto *barLayout = new QHBoxLayout(bar);
        barText->setWordWrap(true);
        barLayout->addWidget(barText, 1);
        auto *both = new QPushButton;
        for (QPushButton *b : {theirs, mine, both}) barLayout->addWidget(b);
        bar->setObjectName("bar");
        bar->setAttribute(Qt::WA_StyledBackground);
        bar->hide();
        results->setFrameShape(QFrame::NoFrame);
        results->setMaximumHeight(260);
        results->hide();
        back->setObjectName("back");
        back->setTextFormat(Qt::RichText);
        back->setWordWrap(true);
        back->hide();
        auto *searchRow = new QWidget;
        auto *searchLayout = new QHBoxLayout(searchRow);
        searchLayout->setContentsMargins(12, 12, 12, 4);
        searchLayout->addWidget(search);
        mainLayout->addWidget(searchRow);
        mainLayout->addWidget(results);
        mainLayout->addWidget(bar);
        auto *tools = new QWidget;
        tools->setObjectName("tools");
        tools->setAttribute(Qt::WA_StyledBackground);
        auto *toolLayout = new QHBoxLayout(tools);
        toolLayout->setContentsMargins(12, 4, 12, 10);
        toolLayout->setSpacing(6);
        for (const QString &name : blocks::names()) {
            auto *button = new QPushButton;
            texts.push_back([button, name] { button->setText(blocks::label(name)); });
            button->setObjectName("tool");
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::NoFocus);
            button->setEnabled(false);  // until a page is open
            inserting << button;
            connect(button, &QPushButton::clicked, this, [this, name] { insertBlock(name); });
            toolLayout->addWidget(button);
        }
        toolLayout->addStretch(1);
        auto *more = new QPushButton("\u22ef");
        more->setObjectName("tool");
        more->setCursor(Qt::PointingHandCursor);
        more->setFocusPolicy(Qt::NoFocus);
        toolLayout->addWidget(more);
        auto *menu = new QMenu(this);
        connect(more, &QPushButton::clicked, this, [menu, more] { menu->popup(more->mapToGlobal(QPoint(0, more->height()))); });
        const auto entry = [this, menu](const char *en, const char *de, const char *keys, auto run) {
            QAction *action = menu->addAction(QString());
            texts.push_back([action, en, de, keys] { action->setText(lang::t(en, de) + (*keys ? "   " + lang::t(keys, keys) : QString())); });
            connect(action, &QAction::triggered, this, run);
            return action;
        };
        entry("Reading view", "Leseansicht", "Ctrl+E", [this] { toggleReading(); });
        entry("Focus", "Fokus", "Ctrl+\\", [this] { toggleFocus(); });
        entry("Today", "Heute", "Ctrl+D", [this] { daily(); });
        entry("Ask Claude", "Claude fragen", "Ctrl+J", [this] { askMenu(); });
        entry("Rename page", "Seite umbenennen", "F2", [this] { askForName(); });
        entry("Rename project", "Projekt umbenennen", "", [this] {
            if (const QString project = projectForNew(); !project.isEmpty()) askForProjectName(project);
        });
        entry("History", "Verlauf", "", [this] {
            search->setFocus();
            search->setText(lang::t("history", "verlauf"));
        });
        entry("Cheat sheet", "Spickzettel", "F1", [this] { sheet->setVisible(sheet->isHidden()); });
        entry("Welcome and setup", "Willkommen und Einrichten", "", [this] { showWelcome(); });
        QAction *spelling = menu->addAction(QString());
        spelling->setObjectName("spell");
        spelling->setCheckable(true);
        texts.push_back([spelling] {
            spelling->setEnabled(spell::available());
            spelling->setText(spell::available() ? lang::t("Spell check", "Rechtschreibprüfung")
                                                 : lang::t("Spell check (no dictionary installed)", "Rechtschreibprüfung (kein Wörterbuch installiert)"));
            spelling->setChecked(spell::on && spell::available());
        });
        connect(spelling, &QAction::triggered, this, [this](bool checked) { setSpelling(checked); });
        menu->addSeparator();
        QAction *language = menu->addAction(QString());
        language->setObjectName("language");
        connect(language, &QAction::triggered, this, [this] { setGerman(!lang::german); });
        connect(new QShortcut(QKeySequence("F1"), this), &QShortcut::activated, this, [this] { sheet->setVisible(sheet->isHidden()); });
        sheet->setReadOnly(true);
        sheet->setFrameShape(QFrame::NoFrame);
        sheet->setLineWrapMode(QTextEdit::NoWrap);
        sheet->setFixedHeight(300);
        sheet->setObjectName("sheet");
        sheet->hide();
        texts.push_back([=, this] {
            add->setText(lang::t("+ New page   Ctrl+N", "+ Neue Seite   Strg+N"));
            addProject->setText(lang::t("+ New project", "+ Neues Projekt"));
            addProject->setToolTip(lang::t("Ctrl+Shift+N", "Strg+Umschalt+N"));
            showHint();
            theirs->setText(lang::t("Load outside version", "Außen-Stand laden"));
            both->setText(lang::t("Keep mine as copy", "Meinen als Kopie"));
            search->setPlaceholderText(lang::t("Search, \"tasks\", \"#\" or \"new project/page\"   Ctrl+K", "Suchen, „aufgaben“, „#“ oder „neu projekt/seite“   Strg+K"));
            sheet->setPlainText(blocks::cheatSheet());
            language->setText(lang::german ? "English" : "Deutsch");  // the one it switches to
        });
        mainLayout->addWidget(tools);
        auto *writingLayout = new QVBoxLayout(writing);
        writingLayout->setContentsMargins(0, 0, 0, 0);
        writingLayout->setSpacing(0);
        writingLayout->addWidget(editor, 1);
        writingLayout->addWidget(grid);
        writingLayout->addWidget(ask);
        mainLayout->addWidget(writing, 1);
        mainLayout->addWidget(reader, 1);
        reader->hide();
        reader->setObjectName("reader");
        reader->setFrameShape(QFrame::NoFrame);
        reader->setOpenLinks(false);
        reader->document()->setDocumentMargin(32);
        connect(reader, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) { follow(url); });
        mainLayout->addWidget(sheet);
        mainLayout->addWidget(back);
        editor->setAcceptRichText(false);
        editor->setFrameShape(QFrame::NoFrame);
        editor->document()->setDocumentMargin(32);
        markdown = new Markdown(editor->document());  // owned by the document
        spell::on = true;
        spell::load(root);
        editor->check(markdown);

        this->side = side;
        this->tools = tools;
        split->addWidget(side);
        split->addWidget(main);
        split->setStretchFactor(1, 1);
        split->setSizes({240, 760});
        split->setHandleWidth(5);  // wide enough to take hold of
        split->setChildrenCollapsible(false);
        welcome = new Welcome(root);
        pages->addWidget(split);
        pages->addWidget(welcome);
        pages->setObjectName("pages");
        setCentralWidget(pages);
        texts.push_back([this] { welcome->retranslate(); });
        connect(welcome->english, &QPushButton::clicked, this, [this] { setGerman(false); });
        connect(welcome->german, &QPushButton::clicked, this, [this] { setGerman(true); });
        connect(welcome->spelling, &QCheckBox::clicked, this, [this](bool on) {
            setSpelling(on);
            findChild<QAction *>("spell")->setChecked(on);
        });
        connect(welcome->size, &QSpinBox::valueChanged, this, [this](int size) { setTextSize(size); });
        connect(welcome->start, &QPushButton::clicked, this, [this] { finishWelcome(); });
        statusBar();
        resize(1000, 680);

        QFont uiFont;
        uiFont.setFamilies({"Inter", "Segoe UI", "Adwaita Sans", "sans-serif"});
        uiFont.setPointSize(11);
        setFont(uiFont);
        QFont font;
        font.setFamilies({"JetBrainsMono Nerd Font", "FiraCode Nerd Font", "Hack Nerd Font", "CaskaydiaCove Nerd Font", "MesloLGS Nerd Font", "OpenMono", "monospace"});
        font.setStyleHint(QFont::Monospace);
        font.setPointSize(12);
        editor->setFont(font);
        reader->setFont(uiFont);
        setStyleSheet(
            "QMainWindow, QTextEdit, QTextBrowser, QStatusBar, QDialog { background: #000000; color: #f5f5f5; }"
            "#pages { background: #000000; border-right: 1px solid #242424; }"
            "QLabel { color: #f5f5f5; }"
            "QTextEdit, QLineEdit { selection-background-color: #2e2e2e; selection-color: #f5f5f5; }"
            "QLineEdit { background: #111111; color: #f5f5f5; border: 1px solid #242424; border-radius: 10px; padding: 0 12px; min-height: 34px; max-height: 34px; }"
            "QLineEdit:hover { border-color: #383838; }"
            "QLineEdit:focus { border-color: #f5f5f5; }"
            "QTreeWidget { background: #000000; color: #a8a8a8; padding: 8px 8px 4px; border: none; outline: none; }"
            "QTreeWidget::branch { background: #000000; }"
            "QTreeWidget::branch:selected, QTreeWidget::branch:hover { background: #000000; }"
            "QTreeWidget::item { padding: 4px 10px; margin: 1px 0; border-radius: 8px; }"
            "QTreeWidget::item:hover { background: #141414; color: #f5f5f5; }"
            "QTreeWidget::item:selected { background: #1e1e1e; color: #f5f5f5; }"
            "#sideFoot { background: #000000; border-top: 1px solid #242424; }"
            "#tools { background: #000000; border-bottom: 1px solid #242424; }"
            "QPushButton { background: transparent; color: #a8a8a8; border: 1px solid transparent; border-radius: 8px; padding: 6px 12px; }"
            "QPushButton:hover { background: #1e1e1e; color: #f5f5f5; }"
            "#bar { background: #111111; border-bottom: 1px solid #242424; }"
            "QStatusBar { color: #a8a8a8; background: #000000; border-top: 1px solid #242424; padding: 0 12px; min-height: 26px; }"
            "QSplitter::handle { background: #242424; }"
            "QSplitter::handle:hover { background: #f5f5f5; }"
            "QListWidget { background: #111111; color: #a8a8a8; border: none; border-bottom: 1px solid #242424; padding: 6px; }"
            "QListWidget::item { padding: 6px 10px; border-radius: 8px; }"
            "QListWidget::item:hover { background: #1e1e1e; color: #f5f5f5; }"
            "QListWidget::item:selected { background: #262626; color: #f5f5f5; }"
            "#tool { background: #111111; border: 1px solid #242424; padding: 0 11px; min-height: 30px; max-height: 30px; color: #f5f5f5; font-size: 9.5pt; border-radius: 8px; }"
            "#tool:hover { background: #1e1e1e; border-color: #383838; color: #f5f5f5; }"
            "#tool:pressed { background: #262626; }"
            "#tool:disabled { background: #0a0a0a; border-color: #1c1c1c; color: #787878; }"
            "#addPage, #addProject { border: none; border-radius: 8px; text-align: left; padding: 0 10px; min-height: 32px; max-height: 32px; font-weight: 500; }"
            "#addPage { color: #f5f5f5; }"
            "#addProject { color: #a8a8a8; }"
            "QTableWidget { background: #111111; color: #f5f5f5; gridline-color: #242424; border: 1px solid #242424; border-radius: 8px; }"
            "QTableWidget::item:selected { background: #1e1e1e; color: #f5f5f5; }"
            "QHeaderView::section { background: #000000; color: #a8a8a8; border: 1px solid #242424; padding: 4px 8px; }"
            "QTableCornerButton::section { background: #000000; border: 1px solid #242424; }"
            "QTableWidget QLineEdit { border: 1px solid #f5f5f5; border-radius: 4px; padding: 0; }"
            "#sheet { background: #111111; color: #a8a8a8; border-top: 1px solid #242424; }"
            "#back { color: #a8a8a8; padding: 8px 32px; border-top: 1px solid #242424; }"
            "#reader { padding: 0; }"
            "#ask { background: #111111; border-top: 1px solid #242424; }"
            "#ask QPlainTextEdit { background: #000000; color: #f5f5f5; border: 1px solid #242424; border-radius: 8px; }"
            "#ask QPushButton:disabled { color: #525252; }"
            "#welcome, #welcome QScrollArea, #welcome QScrollArea > QWidget > QWidget { background: #000000; }"
            "#title { color: #f5f5f5; font-size: 30pt; font-weight: 600; }"
            "#quiet { color: #a8a8a8; }" "#problem { color: #f87171; }"
            "#welcome QPushButton { border: 1px solid #242424; background: #111111; color: #f5f5f5; }"
            "#welcome QPushButton:hover { border-color: #383838; background: #1e1e1e; }"
            "#welcome QPushButton:checked { border-color: #f5f5f5; color: #000000; background: #f5f5f5; }"
            "#welcome QPushButton:focus { border-color: #f5f5f5; }"
            "#welcome QPushButton#start, #start { background: #f5f5f5; color: #000000; border: 1px solid #f5f5f5; border-radius: 10px; padding: 10px 24px; font-weight: 600; }"
            "#welcome QPushButton#start:hover, #start:hover { background: #ffffff; border-color: #ffffff; }"
            "QSpinBox { background: #111111; color: #f5f5f5; border: 1px solid #242424; border-radius: 8px; padding: 5px 10px; }"
            "QSpinBox:hover { border-color: #383838; }"
            "QSpinBox:focus { border-color: #f5f5f5; }"
            "QCheckBox { color: #f5f5f5; spacing: 8px; }"
            "QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid #383838; border-radius: 4px; background: #111111; }"
            "QCheckBox::indicator:checked { background: #f5f5f5; border-color: #f5f5f5; }"
            "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
            "QScrollBar::handle:vertical { background: #242424; min-height: 24px; border-radius: 5px; margin: 2px; }"
            "QScrollBar::handle:vertical:hover { background: #383838; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
            "QListWidget#offer { border: 1px solid #383838; border-radius: 10px; }"
            "QMenu { background: #111111; color: #f5f5f5; border: 1px solid #242424; border-radius: 10px; padding: 4px; }"
            "QMenu::item { padding: 6px 14px; border-radius: 6px; }"
            "QMenu::item:selected { background: #1e1e1e; color: #f5f5f5; }");
        QPalette colors = reader->palette();
        colors.setColor(QPalette::Link, QColor("#f5f5f5"));
        reader->setPalette(colors);

        // Live outline panel (Ctrl+O)
        outlineList->setObjectName("outline");
        outlineList->setMaximumWidth(220);
        outlineList->setMinimumWidth(160);
        outlineList->setFrameShape(QFrame::NoFrame);
        outlineList->hide();
        connect(outlineList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            if (!item) return;
            const int line = item->data(Qt::UserRole).toInt();
            if (line > 0) goToLine(line);
        });
        connect(new QShortcut(QKeySequence("Ctrl+O"), this), &QShortcut::activated, this, [this] {
            outlineList->setVisible(outlineList->isHidden());
            if (outlineList->isVisible()) updateOutline();
        });
        // Add outline seamlessly above the editor
        if (auto *vlay = qobject_cast<QVBoxLayout *>(writing->parentWidget()->layout())) {
            vlay->insertWidget(0, outlineList);
            outlineList->setMaximumWidth(QWIDGETSIZE_MAX);
            outlineList->setMaximumHeight(160);
        }
        // Slash-command popup (Ctrl+/)
        connect(new QShortcut(QKeySequence("Ctrl+/"), this), &QShortcut::activated, this, [this] { showSlashMenu(); });

        saveLater.setSingleShot(true);
        saveLater.setInterval(400);
        connect(&saveLater, &QTimer::timeout, this, [this] { flush(); });
        connect(editor, &QTextEdit::textChanged, this, [this] {
            if (!loading) saveLater.start();
            render();
            if (outlineList->isVisible()) updateOutline();
            if (finding() || !editor->extraSelections().isEmpty()) markMatches();
        });
        connect(&watch, &QTimer::timeout, this, [this] { tick(); });
        watch.start(1000);
        connect(add, &QPushButton::clicked, this, [this] { askForPage(); });
        connect(new QShortcut(QKeySequence("Ctrl+N"), this), &QShortcut::activated, this, [this] { askForPage(); });
        connect(addProject, &QPushButton::clicked, this, [this] { askForProject(); });
        connect(new QShortcut(QKeySequence("Ctrl+Shift+N"), this), &QShortcut::activated, this, [this] { askForProject(); });
        connect(new QShortcut(QKeySequence("Ctrl+S"), this), &QShortcut::activated, this, [this] {
            grid->grid->commit();
            flush();
        });
        connect(theirs, &QPushButton::clicked, this, [this] { takeTheirs(); });
        connect(mine, &QPushButton::clicked, this, [this] { keepMine(); });
        connect(both, &QPushButton::clicked, this, [this] { keepCopy(); });
        connect(tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
            if (!item || !item->parent()) return;
            if (!open({item->parent()->text(0), pageOf(item)}, false)) select();
        });

        const auto enter = [this](QTreeWidgetItem *item) { if (item->parent() && ref) editor->setFocus(); };
        connect(tree, &QTreeWidget::itemClicked, this, enter);
        connect(tree, &QTreeWidget::itemActivated, this, enter);

        editor->clicked = [this](int position) { clickAt(position); };
        editor->focused = [this] { closeHits(); };
        editor->extend = [this](QMenu *menu) {
            if (!ref || ask->program.isEmpty()) return;
            menu->addSeparator();
            fillAskMenu(menu->addMenu(lang::t("Ask Claude", "Claude fragen")));
        };
        texts.push_back([this] { ask->retranslate(); });
        editor->attach = [this](const QMimeData *source) { return attach(source); };
        editor->controlClicked = [this](int position) {
            if (const QUrl url = webLinkAt(position); !url.isEmpty()) QDesktopServices::openUrl(url);
        };
        connect(search, &QLineEdit::textChanged, this, [this](const QString &query) { showResults(query.trimmed()); });
        connect(search, &QLineEdit::returnPressed, this, [this] { activate(qMax(0, results->currentRow())); });
        connect(results, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { activate(results->row(item)); });
        const auto shortcut = [this](const char *keys, auto run) {
            connect(new QShortcut(QKeySequence(keys), this), &QShortcut::activated, this, run);
        };
        shortcut("Ctrl+K", [this] { jump(); });
        shortcut("Ctrl+E", [this] { toggleReading(); });
        shortcut("Ctrl+D", [this] { daily(); });
        shortcut("Ctrl+J", [this] { askMenu(); });
        shortcut("Ctrl+\\", [this] { toggleFocus(); });
        shortcut("Alt+Left", [this] { goBack(); });
        shortcut("Alt+Right", [this] { goForward(); });
        shortcut("Ctrl+=", [this] { zoom(1); });
        shortcut("Ctrl++", [this] { zoom(1); });
        shortcut("Ctrl+-", [this] { zoom(-1); });
        shortcut("Ctrl+0", [this] { zoom(0); });
        shortcut("F2", [this] {
            // On a project in the list F2 renames the project.
            if (const QTreeWidgetItem *item = tree->currentItem(); tree->hasFocus() && item && !item->parent()) askForProjectName(item->text(0));
            else askForName();
        });
        shortcut("Ctrl+F", [this] { find(); });
        editor->names = [this](const QString &typed) {
            QStringList out;
            const store::Listing all = store::list(this->root);
            QStringList found = page::fitting(all, typed);
            if (ref)
                std::stable_partition(found.begin(), found.end(), [this](const QString &full) { return full.startsWith(ref->project + "/"); });
            for (const QString &full : found.mid(0, 30)) {
                if (const auto r = store::parse(full); !r || !store::linkable(*r)) continue;
                const QString project = full.section('/', 0, 0), name = full.section('/', 1);
                if (ref && full == ref->project + "/" + ref->page) continue;
                // The short name where it leads to this very page.
                const bool bare = ref && page::resolve(all, *ref, name) == std::optional<store::Ref>({project, name});
                out << (bare ? name : full);
            }
            return out;
        };
        tree->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &at) { treeMenu(at); });
        auto *remove = new QShortcut(QKeySequence(Qt::Key_Delete), tree);
        remove->setContext(Qt::WidgetShortcut);
        connect(remove, &QShortcut::activated, this, [this] {
            QTreeWidgetItem *item = tree->currentItem();
            if (item && item->parent()) askToDelete({item->parent()->text(0), pageOf(item)});
            else if (item) removeProject(item->text(0));  // only an empty one goes
        });
        search->installEventFilter(this);
        reader->installEventFilter(this);
        qApp->installEventFilter(this);
        connect(back, &QLabel::linkActivated, this, [this](const QString &name) {
            if (const auto next = store::parse(name)) open(*next);
        });

        retranslate();
        closePage();
        refresh();
    }

    // Switches the window between English and German and remembers the choice.
    void setGerman(bool on) {
        lang::german = on;
        lang::save(root);
        retranslate();
    }

    // Arrow keys in the search field move through its hits, Escape closes them.
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::ShortcutOverride && watched->isWidgetType() && static_cast<QWidget *>(watched)->window() == this) {
            const auto *k = static_cast<QKeyEvent *>(event);
            if (k->modifiers() == Qt::ControlModifier && (k->key() == Qt::Key_E || k->key() == Qt::Key_D || k->key() == Qt::Key_J || k->key() == Qt::Key_K)) {
                event->ignore();
                return true;  // left unaccepted, so the shortcut fires
            }
        }
        if (watched == reader && event->type() == QEvent::FocusIn) closeHits();
        if (watched == search && event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if ((key == Qt::Key_Return || key == Qt::Key_Enter) && finding()) {
                findStep(static_cast<QKeyEvent *>(event)->modifiers() & Qt::ShiftModifier ? -1 : 1);
                return true;
            }
            if (key == Qt::Key_Down || key == Qt::Key_Up) {
                const int next = results->currentRow() + (key == Qt::Key_Down ? 1 : -1);
                if (next >= 0 && next < results->count()) results->setCurrentRow(next);
                return true;
            }
            if (key == Qt::Key_Escape) {
                closeHits();
                if (ref) editor->setFocus();
                return true;
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }

    Reader *reader = new Reader;
    QLineEdit *search = new QLineEdit;
    QListWidget *results = new QListWidget;
    QLabel *back = new QLabel;
    QTextEdit *sheet = new QTextEdit;
    table::Panel *grid = new table::Panel(editor);
    AskPanel *ask = new AskPanel(editor);

    // Sends the marked text, or the page, to Claude with this question.
    void askClaude(const QString &question) {
        if (!ref || readingOn) {
            say(lang::t("Open a page for writing first.", "Erst eine Seite zum Schreiben öffnen."));
            return;
        }
        grid->grid->commit();
        QString err;
        if (!ask->start(question, err)) say(err);
    }

    // The same four tasks as the shell's "Ask", and a question of one's own.
    void fillAskMenu(QMenu *menu) {
        const auto task = [this, menu](const char *en, const char *de, const char *question) {
            menu->addAction(lang::t(en, de), this, [this, question] { askClaude(question); });
        };
        task("Translate", "Übersetzen", "Translate the text into English. If it is English already, translate it into German.");
        task("Shorten", "Kürzen", "Sum up the text in a few sentences, in its own language.");
        task("Explain", "Erklären", "Explain the text in simple words. Use German unless the text is English.");
        task("Correct", "Korrigieren", "Correct spelling and grammar. Keep language, tone, format and Markdown marks. Keep [[links]] as they are.");
        menu->addAction(lang::t("Own question…", "Eigene Frage…"), this, [this] {
            bool ok = false;
            const QString question = QInputDialog::getText(this, lang::t("Ask Claude", "Claude fragen"), lang::t("Question about the marked text or page:", "Frage zum markierten Text oder zur Seite:"), QLineEdit::Normal, {}, &ok).trimmed();
            if (ok && !question.isEmpty()) askClaude(question);
        });
    }

    void askMenu() {
        if (!ref || readingOn) return;
        QMenu menu(this);
        fillAskMenu(&menu);
        menu.exec(editor->viewport()->mapToGlobal(editor->cursorRect().bottomLeft()));
    }

    // Puts an earlier state back into the page, as an edit that can be undone.
    void restoreState(const QString &id) {
        if (!ref || !flush()) return;
        store::Doc old;
        const auto bytes = history::read(root, *ref, id);
        if (!bytes || !store::decode(*bytes, old)) {
            say(lang::t("Cannot read state: ", "Stand lässt sich nicht lesen: ") + id);
            return;
        }
        history::keep(root, *ref, doc.disk);
        replaceText(old.text);
        say(lang::t("Earlier state inserted. Ctrl+Z takes it back.", "Früherer Stand eingesetzt. Strg+Z nimmt ihn zurück."));
    }

    // Ctrl+K: an empty search field with the pages seen last.
    void jump() {
        search->setFocus();
        closeHits();
        const store::Listing all = store::list(root);
        for (const QString &name : recent) {
            const auto r = store::parse(name);
            if (!r || r == ref || !page::has(all, r->project, r->page)) continue;
            auto *item = new QListWidgetItem(name, results);
            item->setData(Qt::UserRole, "page");
            item->setData(Qt::UserRole + 1, name);
            item->setData(Qt::UserRole + 2, -1);
        }
        if (results->count()) results->setCurrentRow(0);
        showHits();
    }

    // Ctrl+F: the search field then looks only at the open page.
    void find() {
        if (!ref) return;
        search->setFocus();
        search->setText("/");
    }

    void dropPage(const store::Ref &from, const QString &project) {
        if (!renamePage(from, project + "/" + from.page)) say(statusBar()->currentMessage());
    }

    // The web address at this place of the page, if there is one.
    QUrl webLinkAt(int position) const {
        static const QRegularExpression address("https?://[^\\s<>\"'`|\\[\\]]+");
        const QTextBlock block = editor->document()->findBlock(position);
        const QString line = block.text();
        const qsizetype column = position - block.position();
        auto found = address.globalMatch(line);
        while (found.hasNext()) {
            const auto m = found.next();
            QString url = m.captured();
            // Punctuation and marks after it are not part of it, nor a ")" it never opened.
            while (!url.isEmpty()) {
                const QChar last = url.back();
                if (QString(".,;:!?*_~").contains(last) || (last == ')' && url.count(')') > url.count('('))) url.chop(1);
                else break;
            }
            // "[title](address)": a click on the title counts too.
            qsizetype from = m.capturedStart();
            if (line.left(from).endsWith("](")) {
                const qsizetype open = line.lastIndexOf('[', from - 2);
                if (open >= 0) from = open;
            }
            if (column >= from && column < m.capturedStart() + url.size()) return QUrl(url);
        }
        return {};
    }

    // Keeps pictures from the clipboard or a drop in <root>/.files and returns the Markdown.
    std::optional<QString> attach(const QMimeData *source) {
        if (!ref) return {};
        const QString dir = root + "/.files";
        const QString up = store::shellNotes(root, ref->project) ? QString() : QString("../");
        const auto link = [up](const QString &name) { return "![image](" + up + ".files/" + name + ")"; };
        const auto free = [&dir](const QString &base, const QString &end) {
            QString name = base + "." + end;
            for (int n = 2; QFileInfo::exists(dir + "/" + name); ++n) name = base + "-" + QString::number(n) + "." + end;
            return name;
        };
        const QList<QUrl> urls = source->urls();
        const bool files = std::any_of(urls.begin(), urls.end(), [](const QUrl &url) { return url.isLocalFile(); });
        const bool picture = source->hasImage() && !source->hasText();
        if (!files && !picture) return {};  // ordinary text
        if (QFileInfo(dir).isSymLink()) {
            say(lang::t("Not a folder of the notes: ", "Kein Ordner der Notizen: ") + dir);
            return QString();
        }
        QStringList made;
        int skipped = 0;
        for (const QUrl &url : urls) {
            static const QStringList pictures = {"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp"};
            const QFileInfo file(url.toLocalFile());
            const QString end = file.suffix().toLower();
            if (!url.isLocalFile() || !file.isFile() || file.size() >= 20000000 || !pictures.contains(end)) {
                ++skipped;
                continue;
            }
            QString base = file.completeBaseName();
            base.replace(QRegularExpression("[^A-Za-z0-9._-]+"), "-");
            if (base.isEmpty() || base.startsWith('.')) base = "image" + base;
            const QString name = free(base, end);
            if (QDir().mkpath(dir) && QFile::copy(file.filePath(), dir + "/" + name)) made << link(name);
        }
        if (skipped) say(lang::t("Only pictures up to 20 MB are taken.", "Nur Bilder bis 20 MB werden übernommen."));
        if (made.isEmpty() && picture && !files) {
            const QImage image = source->imageData().value<QImage>();
            const QString name = free(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"), "png");
            if (!image.isNull() && QDir().mkpath(dir) && image.save(dir + "/" + name, "PNG")) made << link(name);
            else say(lang::t("Cannot keep the picture in ", "Bild lässt sich nicht ablegen in ") + dir);
        }
        return made.join('\n');
    }

    void goBack() { travel(behind, ahead); }
    void goForward() { travel(ahead, behind); }

    bool renamePage(const store::Ref &from, const QString &name) {
        const auto to = store::parse(name.contains('/') ? name : from.project + "/" + name);
        if (!to) {
            say(lang::t("Please write it as project/page: ", "Bitte als projekt/seite angeben: ") + name);
            return false;
        }
        const auto was = ref;
        if (!settled() || !leave()) return false;
        closePage();
        QString err;
        int links = 0;
        QStringList missed;
        const bool moved = ops::move(root, from, *to, links, missed, err);
        refresh();
        if (was) {
            navigating = true;
            open(moved && *was == from ? *to : *was);
            navigating = false;
        }
        if (!moved) say(err);
        else {
            recent.replaceInStrings(QRegularExpression("^" + QRegularExpression::escape(from.project + "/" + from.page) + "$"), to->project + "/" + to->page);
            for (auto *trail : {&behind, &ahead})
                for (store::Ref &r : *trail)
                    if (r == from) r = *to;
            QString done = lang::t("Renamed. Links followed in %1 pages.", "Umbenannt. Links in %1 Seiten angepasst.").arg(links);
            if (!missed.isEmpty()) done += lang::t(" NOT updated: ", " NICHT angepasst: ") + missed.join(", ");
            say(done);
        }
        return moved;
    }

    bool renameProject(const QString &from, const QString &to) {
        const auto was = ref;
        if (!settled() || !leave()) return false;
        closePage();
        QString err;
        int links = 0;
        QStringList missed;
        const bool moved = ops::renameProject(root, from, to, links, missed, err);
        const auto now = [&](const store::Ref &r) { return moved ? ops::movedTo(r, {from, {}}, {to, {}}) : r; };
        refresh();
        if (was) {
            navigating = true;
            open(now(*was));
            navigating = false;
        }
        if (!moved) {
            say(err);
            return false;
        }
        recent.replaceInStrings(QRegularExpression("^" + QRegularExpression::escape(from + "/")), to + "/");
        for (auto *trail : {&behind, &ahead})
            for (store::Ref &r : *trail) r = now(r);
        QString done = lang::t("Renamed. Links followed in %1 pages.", "Umbenannt. Links in %1 Seiten angepasst.").arg(links);
        if (!missed.isEmpty()) done += lang::t(" NOT updated: ", " NICHT angepasst: ") + missed.join(", ");
        say(done);
        return true;
    }

    bool deletePage(const store::Ref &r) {
        if (ref == r) {
            if (!settled() || !leave()) return false;
            closePage();
        }
        QString err;
        if (!ops::trash(root, r, err)) {
            say(err);
            return false;
        }
        refresh();
        say(lang::t("Deleted. Type \"trash\" in the search field to get it back.", "Gelöscht. „papierkorb“ im Suchfeld holt sie zurück."));
        return true;
    }

    // Today's page in the project "journal".
    void daily() {
        const QString today = QDate::currentDate().toString("yyyy-MM-dd");
        const store::Ref r{"journal", today};
        QString err;
        if (!store::peek(root, r) && !store::create(root, r, "# " + today + "\n\n", err)) {
            say(err);
            return;
        }
        refresh();
        if (open(r)) editor->moveCursor(QTextCursor::End);
    }

    bool reading() const { return readingOn; }
    // Cycles Edit (0) -> Split (1) -> Read (2) -> Edit (0)
    void toggleReading() {
        grid->grid->commit();
        viewMode = (viewMode + 1) % 3;
        readingOn = (viewMode == 2);
        writing->setVisible(viewMode != 2);
        reader->setVisible(viewMode != 0);
        render();
        if (viewMode == 2) reader->setFocus();
        else if (ref) editor->setFocus();
        static const char *namesEn[] = {"Edit view", "Split view", "Reading view"};
        static const char *namesDe[] = {"Bearbeiten", "Geteilte Ansicht", "Leseansicht"};
        say(lang::t(namesEn[viewMode], namesDe[viewMode]));
    }

    void updateOutline() {
        outlineList->clear();
        const QStringList lines = text().split('\n');
        bool inCode = false;
        for (int i = 0; i < lines.size(); i++) {
            const QString t = lines[i].trimmed();
            if (t.startsWith("```") || t.startsWith("~~~")) { inCode = !inCode; continue; }
            if (inCode || !t.startsWith('#')) continue;
            int lvl = 0;
            while (lvl < t.size() && t[lvl] == '#') lvl++;
            if (lvl == 0 || lvl > 6 || lvl >= t.size() || t[lvl] != ' ') continue;
            auto *item = new QListWidgetItem(QString(lvl - 1, ' ') + "▸ " + t.mid(lvl).trimmed());
            item->setData(Qt::UserRole, i + 1);
            outlineList->addItem(item);
        }
    }

    void showSlashMenu() {
        if (!ref) return;
        QMenu menu(this);
        const QDate today = QDate::currentDate();
        const QList<QPair<QString, QString>> cmds = {
            {"/h1  Heading 1", "# "},
            {"/h2  Heading 2", "## "},
            {"/task  Task item", "- [ ] "},
            {"/table  Table", "| Col 1 | Col 2 |\n| --- | --- |\n|  |  |\n"},
            {"/code  Code block", "```\n\n```\n"},
            {"/quote  Quote", "> "},
            {"/date  Today's date", today.toString(Qt::ISODate)},
            {"/hr  Divider", "\n---\n\n"},
        };
        for (const auto &[label, snippet] : cmds) {
            menu.addAction(label, this, [this, snippet] { editor->insertPlainText(snippet); });
        }
        menu.addSeparator();
        menu.addAction("/ask  Ask Claude…", this, [this] { askMenu(); });
        menu.exec(editor->mapToGlobal(editor->cursorRect().bottomLeft()));
    }

    // A link clicked in the reading view.
    void follow(const QUrl &url) {
        if (url.scheme() == "notes") {
            if (!ref) return;
            const QString target = url.path(QUrl::FullyDecoded);
            if (const auto found = page::resolve(store::list(root), *ref, target)) open(*found);
            else createPage(target);
        } else if (url.scheme() == "http" || url.scheme() == "https" || url.scheme() == "mailto") {
            QDesktopServices::openUrl(url);  // nothing else leaves the window
        }
    }

    // One step bigger or smaller; 0 goes back to the usual size.
    void zoom(int step) { setTextSize(step ? editor->font().pointSize() + step : 12); }

    bool focusMode() const { return focused; }
    void toggleFocus() {
        focused = !focused;
        side->setVisible(!focused);
        tools->setVisible(!focused);
        showBacklinks();
    }

    void setSpelling(bool wanted) {
        spell::on = wanted;
        const QSignalBlocker quiet(editor);
        markdown->rehighlight();
    }

    void saveSession() {
        QSettings s(root + "/.window", QSettings::IniFormat);
        s.setValue("geometry", saveGeometry());
        s.setValue("split", split->saveState());
        s.setValue("last", ref ? ref->project + "/" + ref->page : QString());
        s.setValue("recent", recent);
        QStringList folded;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (!tree->topLevelItem(i)->isExpanded()) folded << tree->topLevelItem(i)->text(0);
        s.setValue("folded", folded);
        s.setValue("size", editor->font().pointSize());
        s.setValue("focus", focused);
        s.setValue("spell", spell::on);
    }

    void restoreSession() {
        const QSettings s(root + "/.window", QSettings::IniFormat);
        restoreGeometry(s.value("geometry").toByteArray());
        split->restoreState(s.value("split").toByteArray());
        setTextSize(s.value("size", 12).toInt());
        if (s.value("focus").toBool() != focused) toggleFocus();
        setSpelling(s.value("spell", true).toBool());
        findChild<QAction *>("spell")->setChecked(spell::on && spell::available());
        const QStringList folded = s.value("folded").toStringList();
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            tree->topLevelItem(i)->setExpanded(!folded.contains(tree->topLevelItem(i)->text(0)));
        const QStringList seen = s.value("recent").toStringList();
        const auto last = store::parse(s.value("last").toString());
        if (last && store::peek(root, *last)) open(*last);
        for (const QString &name : seen)
            if (!recent.contains(name)) recent << name;
    }

    void insertBlock(const QString &name) {
        if (!ref) return;
        if (readingOn) toggleReading();
        blocks::insert(editor, name);
        editor->setFocus();
    }

    // Carries out the chosen entry of the search field.
    void activate(int row) {
        QListWidgetItem *item = results->item(row);
        if (!item) return;
        const QString kind = item->data(Qt::UserRole).toString();
        const QString name = item->data(Qt::UserRole + 1).toString();
        const int line = item->data(Qt::UserRole + 2).toInt();
        closeHits();
        if (kind == "sheet") {
            sheet->show();
            return;
        }
        if (kind == "state") {
            restoreState(name);
            return;
        }
        if (kind == "trash") {
            const auto r = store::parse(item_ref(name));
            QString err;
            if (r && ops::untrash(root, name, *r, err)) {
                refresh();
                open(*r);
            } else {
                say(err);
            }
            return;
        }
        if (kind == "project") {
            createProject(name);
            return;
        }
        if (kind == "new") {
            createPage(name);
            return;
        }
        const auto next = store::parse(name);
        if (next && open(*next) && line >= 0) goToLine(line);
    }

    void goToLine(int line) {
        const QTextBlock block = editor->document()->findBlockByNumber(line);
        if (!block.isValid()) return;
        QTextCursor cursor(block);
        editor->setTextCursor(cursor);
        editor->ensureCursorVisible();
        if (readingOn) showInReader(line);
    }

    // A click on a task's box ticks it, a click on a link follows it.
    void clickAt(int position) {
        if (!ref) return;
        const QTextBlock block = editor->document()->findBlock(position);
        const QString line = block.text();
        const qsizetype column = position - block.position();
        if (!page::prose(text().split('\n')).value(block.blockNumber())) return;

        static const QRegularExpression task("^\\s*[-*] (\\[[ xX]\\])( |$)");
        if (const auto m = task.match(line); m.hasMatch() && column >= m.capturedStart(1) && column <= m.capturedEnd(1)) {
            QTextCursor mark(editor->document());
            mark.setPosition(block.position() + m.capturedStart(1) + 1);
            mark.setPosition(mark.position() + 1, QTextCursor::KeepAnchor);
            mark.insertText(line[m.capturedStart(1) + 1] == ' ' ? "x" : " ");
            return;
        }
        for (const page::Link &link : page::linksInLine(line)) {
            if (column < link.from || column > link.to) continue;
            if (const auto found = page::resolve(store::list(root), *ref, link.target)) open(*found);
            else createPage(link.target);
            return;
        }
    }

    // Listens for `notes open`. False when it cannot, or another window already does.
    bool serve() {
        const QString path = root + "/.socket";
        QDir().mkpath(root);
        QLocalSocket probe;
        probe.connectToServer(path);
        if (probe.waitForConnected(200)) return false;
        QLocalServer::removeServer(path);
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!server.listen(path)) return false;
        connect(&server, &QLocalServer::newConnection, this, [this] {
            while (QLocalSocket *socket = server.nextPendingConnection()) {
                const auto answer = [this, socket] {
                    if (!socket->canReadLine()) return;
                    const QString line = QString::fromUtf8(socket->readLine(4096)).trimmed();
                    const bool raise = line == "!raise" || line.startsWith("!raise ");
                    const auto next = raise ? std::nullopt : store::parse(line);
                    const bool shownNow = raise || (next && open(*next));
                    if (shownNow) toFront(line.section(' ', 1));
                    socket->write(shownNow ? "ok\n" : "nein\n");
                    socket->flush();
                };
                connect(socket, &QLocalSocket::readyRead, this, answer);
                connect(socket, &QLocalSocket::disconnected, this, [answer, socket] {
                    answer();
                    socket->deleteLater();
                });
                answer();
            }
        });
        return true;
    }

    // Asks a window that already runs on these notes to come forward. True when it did.
    static bool raiseRunning(const QString &root) {
        QLocalSocket socket;
        socket.connectToServer(root + "/.socket");
        if (!socket.waitForConnected(200)) return false;
        const QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");  // lets Wayland hand over the focus
        socket.write(token.isEmpty() ? QByteArray("!raise\n") : "!raise " + token + "\n");
        socket.flush();
        QElapsedTimer waited;
        waited.start();
        while (!socket.canReadLine() && waited.elapsed() < 1000) {
            QCoreApplication::processEvents();
            socket.waitForReadyRead(10);
        }
        return socket.readLine().trimmed() == "ok";
    }

    void toFront(const QString &token) {
        if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
        setWindowState(windowState() & ~Qt::WindowMinimized);
        show();
        raise();
        activateWindow();
        // Hyprland does not let a window take the focus on its own.
        if (qEnvironmentVariableIsSet("HYPRLAND_INSTANCE_SIGNATURE") && QGuiApplication::platformName() != "offscreen")
            QProcess::startDetached("hyprctl", {"dispatch", "focuswindow", "class:scar"});
    }

    std::optional<store::Ref> current() const { return ref; }
    bool conflicted() const { return conflict; }

    bool open(const store::Ref &next, bool focus = true) {
        if (ref == next) {
            pages->setCurrentWidget(split);
            return true;
        }
        const auto before = ref;
        if (!leave()) return false;
        gone = 0;
        store::Doc loaded;
        QString err;
        if (!store::load(root, next, loaded, err)) {
            closePage();
            say(err);
            return false;
        }
        ref = next;
        ask->dismiss();
        pages->setCurrentWidget(split);
        fill(loaded);
        restoreDraft();
        refresh();
        select();
        showBacklinks();
        render();
        if (before && !navigating) {
            behind << *before;
            ahead.clear();
        }
        const QString name = next.project + "/" + next.page;
        recent.removeAll(name);
        recent.prepend(name);
        if (recent.size() > 10) recent.removeLast();
        if (focus && !readingOn) editor->setFocus();
        return true;
    }

    // Saves unsaved typing. False when it could not be saved.
    bool flush() {
        saveLater.stop();
        if (!ref || !dirty()) return true;
        return write(false);
    }

    void keepMine() {
        if (!ref) return;
        grid->grid->commit();
        if (!outside) {  // a write error: try again, still checking the file
            held = false;
            write(false);
            return;
        }
        if (store::peek(root, *ref) != seen) {
            warnOutside(lang::t("The file has changed again.", "Die Datei hat sich noch einmal geändert."));
            return;
        }
        write(true);
    }

    // Takes the outside version; Ctrl+Z brings the own text back.
    void takeTheirs() {
        if (!ref || !outside) return;
        grid->grid->commit();
        reload();
    }

    void keepCopy() {
        if (!leave() || !ref) return;
        if (store::peek(root, *ref)) reload();
        else {  // nothing to load; the message that names the copy stays
            const QString message = statusBar()->currentMessage();
            closePage();
            say(message);
        }
    }

    // Looks for changes made outside this window.
    void tick() {
        refresh();
        if (++ticks % 5 == 0) showBacklinks();
        if (!ref) return;
        const auto now = store::peek(root, *ref);
        if (now) gone = 0;
        if (now && *now == doc.disk) {
            if (conflict && !held) {  // the reason may be gone: try the save again
                if (dirty()) write(false);
                else settle();
            }
            return;
        }
        grid->grid->commit();  // before anything from outside replaces the table under it
        if (dirty()) {
            if (now && !held && now != seen && tryMerge()) {
                flush();
                return;
            }
            if (!outside || now != seen)
                warnOutside(now ? lang::t("The file was changed outside.", "Die Datei wurde außerhalb geändert.") : lang::t("The file was deleted outside.", "Die Datei wurde außerhalb gelöscht."));
        } else if (now) {
            reload();
            say(lang::t("Changed outside and reloaded. Ctrl+Z brings the previous version back.", "Außerhalb geändert und nachgeladen. Strg+Z holt den vorigen Stand zurück."));
        } else if (++gone >= 2) {  // some writers delete the file and create it anew
            history::keep(root, *ref, doc.disk);
            closePage();
            say(lang::t("The page was deleted outside.", "Die Seite wurde außerhalb gelöscht."));
        }
    }

    bool createPage(const QString &name) {
        // A bare name goes next to the open page, but not among the shell's notes.
        const QString here = !ref ? QString() : store::shellNotes(root, ref->project) ? projectForNew() : ref->project;
        const auto next = store::parse(!name.contains('/') && !here.isEmpty() ? here + "/" + name : name);
        if (!next) {
            say(lang::t("Please write it as project/page: ", "Bitte als projekt/seite angeben: ") + name);
            return false;
        }
        if (!store::linkable(*next)) {
            say(lang::t("A link cannot name this: ", "Das kann kein Link benennen: ") + name);
            return false;
        }
        QString err;
        if (!store::create(root, *next, "", err)) {
            say(err);
            return false;
        }
        refresh();
        return open(*next);
    }

    // Where Ctrl+N puts a page: the selected project, else the open page's, else the first.
    // Never the shell's notes, which get no new pages.
    QString projectForNew() const {
        const auto takes = [this](const QString &project) { return !store::shellNotes(root, project); };
        if (const QTreeWidgetItem *item = tree->currentItem(); item && !item->parent() && takes(item->text(0))) return item->text(0);
        if (ref && takes(ref->project)) return ref->project;
        for (auto it = listing.begin(); it != listing.end(); ++it)
            if (takes(it.key())) return it.key();
        return {};
    }

    // A project is a folder; it starts with one page, so that one can write at once.
    bool createProject(const QString &name) {
        const store::Ref first{name, "start"};
        if (name != name.trimmed() || !store::plainName(name) || !store::linkable(first)) {
            say(lang::t("Not a project name: ", "Kein Projektname: ") + name);
            return false;
        }
        if (!store::list(root).value(name).isEmpty()) {
            say(lang::t("This project exists already: ", "Das Projekt gibt es schon: ") + name);
            return false;
        }
        QString err;
        if (!store::create(root, first, "# " + name + "\n\n", err)) {
            say(err);
            return false;
        }
        refresh();
        if (!open(first)) return false;
        editor->moveCursor(QTextCursor::End);
        return true;
    }

    // Removes a project folder that holds nothing; rmdir refuses anything else.
    bool removeProject(const QString &name) {
        if (!store::plainName(name) || !store::realDir(root + "/" + name) || !QDir(root).rmdir(name)) {
            say(lang::t("Only an empty project can be removed: ", "Nur ein leeres Projekt lässt sich entfernen: ") + name);
            return false;
        }
        refresh();
        return true;
    }

    // True until the welcome page was finished once for these notes.
    bool needsWelcome() const { return !QFileInfo::exists(root + "/.setup"); }
    bool welcoming() const { return pages->currentWidget() == welcome; }

    void showWelcome() {
        const QSignalBlocker quiet(welcome->size);
        welcome->size->setValue(editor->font().pointSize());
        welcome->spelling->setEnabled(spell::available());
        welcome->spelling->setChecked(spell::on && spell::available());
        store::Listing own = store::list(root);
        if (store::shellNotes(root, "shell")) own.remove("shell");
        const bool none = own.isEmpty();
        welcome->project->clear();
        welcome->project->setVisible(none);
        welcome->projectText->setVisible(none);
        welcome->problem->clear();
        welcome->retranslate();
        pages->setCurrentWidget(welcome);
        welcome->start->setFocus();
    }

    void finishWelcome() {
        const QString name = welcome->project->isHidden() ? QString() : welcome->project->text().trimmed();
        if (!name.isEmpty() && !createProject(name)) {
            welcome->problem->setText(statusBar()->currentMessage());
            return;
        }
        QDir().mkpath(root);
        QSaveFile done(root + "/.setup");
        if (done.open(QIODevice::WriteOnly) && done.write("done\n") > 0) done.commit();
        saveSession();
        pages->setCurrentWidget(split);
        if (ref) editor->setFocus();
    }

    // Saves before the page is left; what cannot be saved goes into a copy.
    bool leave() {
        if (!ref) return true;
        grid->grid->commit();
        if (flush()) {
            history::keep(root, *ref, doc.disk);  // the last typing belongs in the history
            return true;
        }
        QString err;
        const auto copy = store::saveCopy(root, *ref, text(), err);
        if (!copy) {
            fail(err);
            writeDraft();
            return false;
        }
        shown = text();
        dropDraft();
        settle();
        say(lang::t("Your text is saved as a copy in ", "Dein Stand liegt als Kopie in ") + copy->project + "/" + copy->page);
        refresh();
        return true;
    }

protected:
    void closeEvent(QCloseEvent *e) override {
        saveSession();
        if (leave() || bloodConfirm(lang::t("UNSAVED", "UNGESPEICHERT"), lang::t("The text is not saved. Close anyway?", "Der Text ist nicht gespeichert. Trotzdem schließen?")))
            e->accept();
        else
            e->ignore();
    }

private:
    const QString root;
    QSplitter *split = new QSplitter;
    QStackedWidget *pages = new QStackedWidget;
    QWidget *writing = new QWidget, *side = nullptr, *tools = nullptr;
    Markdown *markdown = nullptr;
    QList<store::Ref> behind, ahead;  // for Alt+Left and Alt+Right
    QList<QPushButton *> inserting;   // the block buttons
    QStringList recent;               // pages seen last, newest first
    QListWidget *outlineList = new QListWidget;
    int viewMode = 0; // 0: Edit, 1: Split, 2: Read
    bool navigating = false, readingOn = false, focused = false;
    QWidget *bar = new QWidget;
    QLabel *barText = new QLabel;
    QTimer saveLater, watch;
    std::optional<store::Ref> ref;
    store::Doc doc;
    QString shown;  // the editor's text as last loaded or saved
    store::Listing listing;
    QStringList titles;  // of the shell's notes, as the list shows them
    std::vector<std::function<void()>> texts;  // each sets one group of texts
    bool loading = false, conflict = false;
    bool outside = false;            // the warning is about a change made elsewhere
    std::optional<QByteArray> seen;  // the file as it was when that warning appeared
    bool held = false;               // restored text that waits for a decision
    int gone = 0;                    // looks in a row that found no file
    int ticks = 0;
    QElapsedTimer recorded;          // since the last state kept while typing
    QLocalServer server;

    void retranslate() {
        for (const auto &text : texts) text();
        grid->retranslate();
        statusBar()->clearMessage();
        if (conflict) {
            barText->setText(lang::t("This page is not saved.", "Diese Seite ist nicht gespeichert."));
            mine->setText(outside ? lang::t("Save mine", "Meinen speichern") : lang::t("Try again", "Erneut versuchen"));
        }
        showBacklinks();
        showResults(search->text().trimmed());
    }

    // What an empty editor says, and whether there is a page to put blocks into.
    void showHint() {
        QString hint = ref ? lang::t("Write here.\n[[ links to a page, F1 shows everything.", "Hier schreiben.\n[[ verlinkt eine Seite, F1 zeigt alles.")
                                       : lang::t("Pick a page on the left, or:\n\nCtrl+N         new page\nCtrl+Shift+N   new project\nCtrl+K         search\nCtrl+D         today's page\nF1             cheat sheet",
                                                 "Links eine Seite wählen, oder:\n\nStrg+N           neue Seite\nStrg+Umschalt+N  neues Projekt\nStrg+K           suchen\nStrg+D           heutige Seite\nF1               Spickzettel");
        editor->hint = hint;
        editor->viewport()->update();
        for (QPushButton *b : inserting) b->setEnabled(ref.has_value());
    }

    // False while the open page has something unsaved that needs a decision first.
    bool settled() {
        grid->grid->commit();
        if (flush()) return true;
        say(lang::t("This page is not saved yet. Solve that first.", "Diese Seite ist noch nicht gespeichert. Bitte erst das klären."));
        return false;
    }

    // Takes the hit list away, also when the field was empty already.
    void closeHits() {
        search->clear();
        results->clear();
        showHits();
    }

    void travel(QList<store::Ref> &from, QList<store::Ref> &back) {
        const store::Listing all = store::list(root);
        while (!from.isEmpty()) {
            const store::Ref next = from.takeLast();
            if (ref == next || !page::has(all, next.project, next.page)) continue;  // gone meanwhile
            const auto here = ref;
            navigating = true;
            const bool there = open(next);
            navigating = false;
            if (there && here) back << *here;
            return;
        }
    }

    void setTextSize(int size) {
        QFont font = editor->font();
        font.setPointSize(qBound(8, size, 28));
        editor->setFont(font);
        editor->document()->setDefaultFont(font);
        reader->setFont(font);
        reader->document()->setDefaultFont(font);
        markdown->rehighlight();
        render();
    }

    // Scrolls the reading view to what stands on a line of the page.
    void showInReader(int line) {
        QTextDocument *doc = reader->document();
        const QList<page::Heading> headings = page::headings(text());
        QTextCursor at;
        for (int i = 0; i < headings.size(); ++i)
            if (headings[i].line == line) {
                int seen = 0;
                for (QTextBlock b = doc->begin(); b.isValid() && at.isNull(); b = b.next())
                    if (b.blockFormat().headingLevel() && seen++ == i) at = QTextCursor(b);
            }
        if (at.isNull()) {
            static const QRegularExpression marks("^\\s*([-*+>#|]|\\d+\\.)?\\s*(\\[[ xX]\\])?\\s*");
            const QString words = text().section('\n', line, line).remove(marks).left(30);
            if (!words.isEmpty()) at = doc->find(words);
        }
        if (at.isNull()) return;
        reader->moveCursor(QTextCursor::End);  // so that the wanted line ends up on top
        at.clearSelection();
        reader->setTextCursor(at);
    }

    // The page as rendered text, for the reading view.
    void render() {
        if (viewMode == 0) return;
        if (!ref) {
            reader->clear();
            return;
        }
        QStringList lines = text().split('\n');
        const QList<bool> prose = page::prose(lines);
        QStringList out;
        for (qsizetype i = 0; i < lines.size(); ++i) {
            QString line = lines[i];
            if (prose[i]) {
                if (line.trimmed().startsWith("<!--")) continue;
                const QList<page::Link> found = page::linksInLine(line);
                for (qsizetype n = found.size() - 1; n >= 0; --n) {
                    const QString inner = line.mid(found[n].from, found[n].to - found[n].from);
                    const qsizetype bar = inner.indexOf('|');
                    const QString title = bar < 0 ? found[n].target : inner.mid(bar + 1);
                    line.replace(found[n].from - 2, found[n].to - found[n].from + 4,
                                 "[" + title + "](notes:" + QString::fromUtf8(QUrl::toPercentEncoding(found[n].target, "/")) + ")");
                }
            }
            out << line;
        }
        const int scroll = reader->verticalScrollBar()->value();
        reader->base = root;
        reader->folder = store::dirOf(root, *ref);
        reader->document()->setMarkdown(out.join('\n'), QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML);
        dress();
        reader->verticalScrollBar()->setValue(scroll);
        if (finding()) markMatches();
    }

    bool bloodConfirm(const QString &tag, const QString &message) {
        QDialog dlg(this);
        dlg.setWindowTitle("scar");
        dlg.setStyleSheet(
            "QDialog { background: #111111; border: 1px solid #242424; border-radius: 10px; color: #f5f5f5; }"
            "QLabel { border: none; color: #f5f5f5; }"
            "QPushButton { background: transparent; color: #a8a8a8; border: 1px solid #242424; border-radius: 8px; padding: 7px 18px; }"
            "QPushButton:hover { background: #1e1e1e; color: #f5f5f5; border-color: #383838; }"
            "QPushButton#yes { background: #f5f5f5; color: #000000; border: 1px solid #f5f5f5; font-weight: 600; }"
            "QPushButton#yes:hover { background: #ffffff; }");
        auto *lay = new QVBoxLayout(&dlg);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(14);
        auto *top = new QHBoxLayout;
        top->setSpacing(14);
        auto *badge = new QLabel("?");
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(36, 36);
        badge->setStyleSheet("background: #1e1e1e; color: #f5f5f5; border-radius: 10px; font-size: 16pt; font-weight: 600;");
        auto *col = new QVBoxLayout;
        col->setSpacing(4);
        auto *head = new QLabel(tag.toUpper());
        head->setStyleSheet("color: #a8a8a8; font-size: 10pt; font-weight: 600; letter-spacing: 0.5px;");
        auto *msg = new QLabel(message);
        msg->setWordWrap(true);
        col->addWidget(head);
        col->addWidget(msg);
        top->addWidget(badge, 0, Qt::AlignTop);
        top->addLayout(col, 1);
        lay->addLayout(top);
        auto *btns = new QHBoxLayout;
        btns->addStretch(1);
        auto *no = new QPushButton(lang::t("No", "Nein"));
        auto *yes = new QPushButton(lang::t("Yes", "Ja"));
        yes->setObjectName("yes");
        yes->setDefault(true);
        btns->addWidget(no);
        btns->addWidget(yes);
        lay->addLayout(btns);
        connect(no, &QPushButton::clicked, &dlg, &QDialog::reject);
        connect(yes, &QPushButton::clicked, &dlg, &QDialog::accept);
        dlg.setMinimumWidth(380);
        return dlg.exec() == QDialog::Accepted;
    }

    void bloodWarn(const QString &title, const QString &message) {
        QDialog dlg(this);
        dlg.setWindowTitle(title);
        dlg.setStyleSheet(
            "QDialog { background: #111111; border: 1px solid #f87171; border-radius: 10px; color: #f5f5f5; }"
            "QLabel { border: none; color: #f5f5f5; }"
            "QPushButton { background: #f5f5f5; color: #000000; border: none; border-radius: 8px; padding: 7px 20px; font-weight: 600; }"
            "QPushButton:hover { background: #ffffff; }");
        auto *lay = new QVBoxLayout(&dlg);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(14);
        auto *top = new QHBoxLayout;
        top->setSpacing(14);
        auto *badge = new QLabel("!");
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(36, 36);
        badge->setStyleSheet("background: #2b1616; color: #f87171; border-radius: 10px; font-size: 16pt; font-weight: 600;");
        auto *col = new QVBoxLayout;
        col->setSpacing(4);
        auto *head = new QLabel(title.toUpper());
        head->setStyleSheet("color: #f87171; font-size: 10pt; font-weight: 600; letter-spacing: 0.5px;");
        auto *msg = new QLabel(message);
        msg->setWordWrap(true);
        col->addWidget(head);
        col->addWidget(msg);
        top->addWidget(badge, 0, Qt::AlignTop);
        top->addLayout(col, 1);
        lay->addLayout(top);
        auto *btns = new QHBoxLayout;
        btns->addStretch(1);
        auto *ok = new QPushButton("OK");
        ok->setDefault(true);
        btns->addWidget(ok);
        lay->addLayout(btns);
        connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
        dlg.setMinimumWidth(360);
        dlg.exec();
    }

    void askForName() {
        if (!ref) return;
        if (grid->grid->hasFocus()) {  // F2 in a table edits the cell
            grid->grid->edit(grid->grid->currentIndex());
            return;
        }
        const store::Ref from = *ref;
        bool ok = false;
        const QString name = QInputDialog::getText(this, lang::t("Rename page", "Seite umbenennen"), lang::t("project/page", "projekt/seite"),
                                                   QLineEdit::Normal, from.project + "/" + from.page, &ok);
        if (ok && !name.isEmpty() && name != from.project + "/" + from.page && !renamePage(from, name.trimmed()))
            bloodWarn(lang::t("Rename page", "Seite umbenennen"), statusBar()->currentMessage());
    }

    void askForProjectName(const QString &from) {
        bool ok = false;
        const QString name = QInputDialog::getText(this, lang::t("Rename project", "Projekt umbenennen"), lang::t("New name:", "Neuer Name:"), QLineEdit::Normal, from, &ok).trimmed();
        if (ok && !name.isEmpty() && name != from && !renameProject(from, name))
            bloodWarn(lang::t("Rename project", "Projekt umbenennen"), statusBar()->currentMessage());
    }

    void askToDelete(const store::Ref &r) {
        if (bloodConfirm(lang::t("DELETE PAGE", "SEITE LÖSCHEN"), lang::t("Delete %1? It goes to .trash.", "%1 löschen? Sie kommt in .trash.").arg(r.project + "/" + r.page)))
            deletePage(r);
    }

    void treeMenu(const QPoint &at) {
        QTreeWidgetItem *item = tree->itemAt(at);
        QMenu menu(this);
        if (item && item->parent()) {
            const store::Ref r{item->parent()->text(0), pageOf(item)};
            if (!store::shellNotes(root, r.project))
                menu.addAction(lang::t("Rename   F2", "Umbenennen   F2"), this, [this, r] {
                    if (open(r)) askForName();
                });
            menu.addAction(lang::t("Delete", "Löschen"), this, [this, r] { askToDelete(r); });
            menu.addSeparator();
        }
        const QString project = !item ? projectForNew() : (item->parent() ? item->parent() : item)->text(0);
        if (item && !item->parent() && !store::shellNotes(root, project))
            menu.addAction(lang::t("Rename project   F2", "Projekt umbenennen   F2"), this, [this, project] { askForProjectName(project); });
        if (!project.isEmpty() && !store::shellNotes(root, project))
            menu.addAction(lang::t("New page in %1", "Neue Seite in %1").arg(project), this, [this, project] { askForPage(project); });
        menu.addAction(lang::t("New project", "Neues Projekt"), this, [this] { askForProject(); });
        if (item && !item->parent() && item->childCount() == 0)
            menu.addAction(lang::t("Remove empty project", "Leeres Projekt entfernen"), this, [this, project] { removeProject(project); });
        menu.exec(tree->viewport()->mapToGlobal(at));
    }

    void showHits() {
        const int rows = results->count();
        if (rows) results->setFixedHeight(qMin(260, rows * results->sizeHintForRow(0) + 4));
        results->setVisible(rows > 0);
    }

    // Spacing and colours of the rendered page.
    void dress() {
        QTextDocument *doc = reader->document();
        for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
            QTextCursor c(block);
            QTextBlockFormat format = block.blockFormat();
            const bool code = format.hasProperty(QTextFormat::BlockCodeFence) || format.hasProperty(QTextFormat::BlockCodeLanguage);
            if (code) format.setBackground(QColor("#111111"));
            else if (!c.currentTable()) {
                if (format.headingLevel()) format.setTopMargin(18);
                format.setBottomMargin(block.textList() && block.next().textList() ? 2 : 10);
            }
            c.setBlockFormat(format);
            QList<std::pair<int, int>> links;
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isAnchor()) links << std::pair{it.fragment().position(), it.fragment().length()};
            for (const auto &[at, length] : links) {
                QTextCursor link(doc);
                link.setPosition(at);
                link.setPosition(at + length, QTextCursor::KeepAnchor);
                QTextCharFormat accent;
                accent.setForeground(QColor("#f5f5f5"));
                link.mergeCharFormat(accent);
            }
        }
    }

    // "p/a" for a file in the trash.
    static QString item_ref(const QString &path) {
        const QFileInfo file(path);
        const QString name = file.completeBaseName();  // without ".md"
        return file.dir().dirName() + "/" + name.left(name.lastIndexOf('.'));
    }

    bool finding() const { return ref && search->text().startsWith('/'); }

    QList<QTextCursor> matches() const {
        QList<QTextCursor> out;
        const QString needle = search->text().mid(1);
        QTextDocument *doc = view()->document();
        if (!finding() || needle.isEmpty()) return out;
        for (QTextCursor at = doc->find(needle); !at.isNull(); at = doc->find(needle, at)) out << at;
        return out;
    }

    // What is on screen: the text, or the rendered page.
    QTextEdit *view() const { return readingOn ? static_cast<QTextEdit *>(reader) : editor; }

    void markMatches() {
        QList<QTextEdit::ExtraSelection> marked;
        for (const QTextCursor &at : matches()) {
            QTextEdit::ExtraSelection one;
            one.cursor = at;
            one.format.setBackground(QColor("#2e2e2e"));
            marked << one;
        }
        view()->setExtraSelections(marked);
    }

    // To the next match after the cursor, or the one before it; around the ends.
    void findStep(int way) {
        const QList<QTextCursor> all = matches();
        if (all.isEmpty()) return;
        const QTextCursor here = view()->textCursor();
        int next = way > 0 ? 0 : int(all.size()) - 1;
        if (way > 0) {
            for (int i = 0; i < all.size(); ++i)
                if (all[i].selectionStart() >= here.selectionEnd()) { next = i; break; }
        } else {
            for (int i = int(all.size()) - 1; i >= 0; --i)
                if (all[i].selectionEnd() <= here.selectionStart()) { next = i; break; }
        }
        view()->setTextCursor(all[next]);
        view()->ensureCursorVisible();
        say(QString::number(next + 1) + "/" + QString::number(all.size()));
    }

    void showResults(const QString &query) {
        results->clear();
        markMatches();
        if (finding()) {
            if (const qsizetype n = view()->extraSelections().size(); search->text().size() > 1)
                say(lang::t("%1 matches, Enter for the next", "%1 Treffer, Enter zum nächsten").arg(n));
            showHits();
            return;
        }
        const auto add = [this](const QString &label, const QString &kind, const QString &name, int line) {
            auto *item = new QListWidgetItem(label, results);
            item->setData(Qt::UserRole, kind);
            item->setData(Qt::UserRole + 1, name);
            item->setData(Qt::UserRole + 2, line);
        };
        if (query.startsWith("new ", Qt::CaseInsensitive) || query.startsWith("neu ", Qt::CaseInsensitive)) {
            QString name = query.mid(4).trimmed();
            static const QRegularExpression asProject("^(project|projekt)\\s+", QRegularExpression::CaseInsensitiveOption);
            const bool onlyProject = name.contains(asProject);
            if (onlyProject) name.remove(asProject);
            const QString into = projectForNew();
            if (!name.isEmpty() && !onlyProject && (name.contains('/') || !into.isEmpty()))
                add(lang::t("New page: ", "Neue Seite: ") + name, "new", name.contains('/') ? name : into + "/" + name, -1);
            if (!name.isEmpty() && !name.contains('/')) add(lang::t("New project: ", "Neues Projekt: ") + name, "project", name, -1);
        }
        const auto command = [&query](const char *en, const char *de) {
            return QString(en).startsWith(query, Qt::CaseInsensitive) || QString(de).startsWith(query, Qt::CaseInsensitive);
        };
        if (query.startsWith('#') && ref) {
            const QString wanted = query.mid(1).trimmed();
            for (const page::Heading &h : page::headings(text()))
                if (h.text.contains(wanted, Qt::CaseInsensitive))
                    add(QString(h.level, '#') + " " + h.text, "page", ref->project + "/" + ref->page, h.line);
            if (query == "#") {
                if (results->count()) results->setCurrentRow(0);
                showHits();
                return;
            }
        }
        if (query.size() >= 4 && (command("tasks", "aufgaben") || query.compare("todo", Qt::CaseInsensitive) == 0)) {
            for (const page::Hit &hit : page::openTasks(root)) {
                const QString name = hit.ref.project + "/" + hit.ref.page;
                add("[ ] " + hit.text + "   " + name + ":" + QString::number(hit.line + 1), "page", name, hit.line);
            }
        }
        // The whole word: Enter here moves a file, so a search for "papier" must not end up here.
        if (query.compare("trash", Qt::CaseInsensitive) == 0 || query.compare("papierkorb", Qt::CaseInsensitive) == 0) {
            for (const ops::Trashed &gone : ops::trashed(root).mid(0, 30)) {
                const QString when = QDateTime::fromMSecsSinceEpoch(gone.when).toString(lang::t("yyyy-MM-dd HH:mm", "dd.MM. HH:mm"));
                add(gone.ref.project + "/" + gone.ref.page + "   " + lang::t("deleted ", "gelöscht ") + when + lang::t("   Enter brings it back", "   Enter holt sie zurück"), "trash", gone.path, -1);
            }
        }
        if (query.size() >= 4 && command("recent", "zuletzt")) {
            QList<std::pair<QDateTime, QString>> changed;
            const store::Listing all = store::list(root);
            for (auto it = all.begin(); it != all.end(); ++it)
                for (const QString &name : it.value())
                    changed << std::pair{QFileInfo(store::pathOf(root, {it.key(), name})).lastModified(), it.key() + "/" + name};
            std::stable_sort(changed.begin(), changed.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
            for (const auto &[when, name] : changed.mid(0, 15))
                add(name + "   " + when.toString(lang::t("yyyy-MM-dd HH:mm", "dd.MM. HH:mm")), "page", name, -1);
        }
        if (ref && query.size() >= 4 && command("history", "verlauf")) {
            for (const QString &id : history::states(root, *ref)) {
                const QString when = QDateTime::fromMSecsSinceEpoch(id.toLongLong()).toString(lang::t("yyyy-MM-dd HH:mm:ss", "dd.MM. HH:mm:ss"));
                const QString body = QString::fromUtf8(history::read(root, *ref, id).value_or(QByteArray()));
                add(when + "   " + body.section('\n', 0, 0).left(60) + "   (" + QString::number(body.count('\n') + 1) + lang::t(" lines)", " Zeilen)"), "state", id, -1);
            }
        }
        if (!query.isEmpty()) {
            if (command("cheat sheet", "spickzettel")) add(lang::t("Show cheat sheet (F1)", "Spickzettel zeigen (F1)"), "sheet", {}, -1);
            for (const page::Hit &hit : page::search(root, query)) {
                const QString name = hit.ref.project + "/" + hit.ref.page;
                add(hit.line < 0 ? name : name + ":" + QString::number(hit.line + 1) + "   " + hit.text, "page", name, hit.line);
            }
        }
        if (results->count()) results->setCurrentRow(0);
        showHits();
    }

    void showBacklinks() {
        QStringList anchors;
        if (ref)
            for (const QString &name : page::backlinks(root, *ref))
                anchors << "<a style='color:#f5f5f5' href=\"" + name.toHtmlEscaped() + "\">" + name.toHtmlEscaped() + "</a>";
        back->setText(lang::t("Linked from: ", "Verlinkt von: ") + anchors.join(", "));
        back->setVisible(!anchors.isEmpty() && !focused);
    }

    // The editor's text. toPlainText() would turn non-breaking spaces into plain ones.
    QString text() const {
        QString t = editor->document()->toRawText();
        t.replace(QChar(0x2029), '\n');
        t.replace(QChar(0x2028), '\n');
        return t;
    }
    bool dirty() const { return text() != shown; }

    void say(const QString &message) { statusBar()->showMessage(message, 8000); }
    void warn(const QString &message) {
        conflict = true;
        barText->setText(message);
        theirs->setVisible(outside && seen.has_value());
        mine->setText(outside ? lang::t("Save mine", "Meinen speichern") : lang::t("Try again", "Erneut versuchen"));
        bar->show();
    }
    void warnOutside(const QString &message) {
        outside = true;
        seen = store::peek(root, *ref);
        warn(message);
        writeDraft();
    }
    void fail(const QString &message) {
        outside = false;
        warn(message);
    }
    void settle() {
        conflict = outside = held = false;
        bar->hide();
    }

    // Text that cannot be saved is also kept in <root>/.draft, in case the window dies.
    QString draftPath() const { return root + "/.draft/" + ref->project + "/" + ref->page + ".md"; }
    void writeDraft() {
        if (!ref || !dirty()) return;
        QDir().mkpath(QFileInfo(draftPath()).path());
        QSaveFile out(draftPath());
        if (out.open(QIODevice::WriteOnly) && out.write(text().toUtf8()) >= 0) out.commit();
    }
    void dropDraft() {
        if (ref) QFile::remove(draftPath());
    }
    void restoreDraft() {
        QFile draft(draftPath());
        if (!draft.open(QIODevice::ReadOnly)) return;
        const QString mine = QString::fromUtf8(draft.readAll());
        if (mine == shown) {
            dropDraft();
            return;
        }
        replaceText(mine);
        held = true;
        warnOutside(lang::t("Restored unsaved text from before.", "Ungespeicherter Text von vorher wiederhergestellt."));
    }

    // Puts my unsaved text and an outside change together when they touch different lines.
    bool tryMerge() {
        store::Doc theirs;
        QString err;
        if (!store::load(root, *ref, theirs, err)) return false;
        const auto merged = history::merge(doc.text, text(), theirs.text);
        if (!merged) return false;
        history::keep(root, *ref, doc.disk);
        history::keep(root, *ref, theirs.disk);
        doc = theirs;
        loading = true;
        replaceText(*merged);
        loading = false;
        shown = theirs.text;
        dropDraft();
        settle();
        say(lang::t("Merged an outside change. Ctrl+Z takes it back.", "Änderung von außen eingefügt. Strg+Z nimmt sie zurück."));
        return true;
    }

    bool write(bool force, bool merged = false) {
        if (held && !force) {
            writeDraft();
            return false;
        }
        // Before a page is replaced, what it held is kept: after loading, and every two minutes of typing.
        if (force && seen && !history::keep(root, *ref, *seen)) {
            fail(lang::t("Cannot back up the outside version, not overwritten.", "Der Stand von außen lässt sich nicht sichern, nicht überschrieben."));
            return false;
        }
        if (!recorded.isValid() || recorded.elapsed() > 120000) {
            history::keep(root, *ref, doc.disk);
            recorded.start();
        }
        const QString now = text();
        QString err;
        const store::Result result = store::save(root, *ref, doc, now, err, force);
        if (result != store::Saved) {
            if (result == store::Conflict && !merged && tryMerge()) return write(false, true);
            if (result == store::Conflict) warnOutside(err);
            else {
                fail(err);
                writeDraft();
            }
            return false;
        }
        shown = now;
        dropDraft();
        settle();
        return true;
    }

    void fill(const store::Doc &loaded) {
        doc = loaded;
        history::keep(root, *ref, doc.disk);
        recorded.invalidate();
        loading = true;
        editor->setReadOnly(false);
        editor->setPlainText(doc.text);
        editor->document()->clearUndoRedoStacks();
        shown = text();
        loading = false;
        settle();
        showHint();
        setWindowTitle("scar – " + ref->project + "/" + ref->page);
    }

    // Puts `next` into the editor as one edit that can be undone. Only the part
    // that differs is replaced, so the cursor stays with its text.
    void replaceText(const QString &next) {
        const QString now = text();
        qsizetype head = 0, tail = 0;
        const qsizetype limit = qMin(now.size(), next.size());
        while (head < limit && now[head] == next[head]) ++head;
        while (tail < limit - head && now[now.size() - 1 - tail] == next[next.size() - 1 - tail]) ++tail;
        if (head > 0 && now[head - 1].isHighSurrogate()) --head;
        if (tail > 0 && now[now.size() - tail].isLowSurrogate()) --tail;

        const QTextCursor before = editor->textCursor();
        const QString line = before.block().text();
        const int number = before.blockNumber(), column = before.positionInBlock();

        QTextCursor edit(editor->document());
        edit.beginEditBlock();
        edit.setPosition(head);
        edit.setPosition(now.size() - tail, QTextCursor::KeepAnchor);
        edit.insertText(next.mid(head, next.size() - head - tail));
        edit.endEditBlock();

        // Changes above and below the cursor can put it inside the replaced part:
        // go back to the line it was on, wherever that is now.
        QTextBlock found;
        for (QTextBlock block = editor->document()->begin(); block.isValid(); block = block.next())
            if (block.text() == line && (!found.isValid() || qAbs(block.blockNumber() - number) < qAbs(found.blockNumber() - number)))
                found = block;
        if (found.isValid() && !line.isEmpty()) {
            QTextCursor cursor = editor->textCursor();
            cursor.setPosition(found.position() + column);
            editor->setTextCursor(cursor);
        }
    }

    void reload() {
        store::Doc loaded;
        QString err;
        if (!store::load(root, *ref, loaded, err)) {
            if (dirty()) fail(err);
            else {
                closePage();
                say(err);
            }
            return;
        }
        const int scroll = editor->verticalScrollBar()->value();
        history::keep(root, *ref, doc.disk);
        history::keep(root, *ref, loaded.disk);
        recorded.invalidate();
        doc = loaded;
        loading = true;
        replaceText(doc.text);
        shown = text();
        loading = false;
        dropDraft();
        settle();
        editor->verticalScrollBar()->setValue(scroll);
    }

    void closePage() {
        saveLater.stop();
        ask->dismiss();
        ref.reset();
        doc = {};
        loading = true;
        editor->clear();
        editor->setReadOnly(true);
        shown = text();
        loading = false;
        settle();
        showHint();
        setWindowTitle("scar");
        tree->setCurrentItem(nullptr);
        back->clear();
        back->hide();
    }

    void select() {
        const QSignalBlocker quiet(tree);
        tree->setCurrentItem(nullptr);
        if (!ref) return;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *project = tree->topLevelItem(i);
            if (project->text(0) != ref->project) continue;
            for (int j = 0; j < project->childCount(); ++j)
                if (pageOf(project->child(j)) == ref->page) tree->setCurrentItem(project->child(j));
        }
    }

    void refresh() {
        const store::Listing now = store::list(root);
        const QStringList named = shellTitles(now);
        if (now == listing && named == titles) return;
        titles = named;
        QSet<QString> closed;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            if (!tree->topLevelItem(i)->isExpanded()) closed.insert(tree->topLevelItem(i)->text(0));
        listing = now;
        {
            const QSignalBlocker quiet(tree);
            tree->clear();
            for (auto it = listing.begin(); it != listing.end(); ++it) {
                auto *project = new QTreeWidgetItem(tree, {it.key()});
                QFont bold = tree->font();
                bold.setWeight(QFont::DemiBold);
                project->setFont(0, bold);
                project->setForeground(0, QColor("#f5f5f5"));
                project->setSizeHint(0, QSize(0, 34));
                const bool shell = store::shellNotes(root, it.key());
                for (qsizetype i = 0; i < it.value().size(); ++i) {
                    auto *item = new QTreeWidgetItem(project, {shell ? titles.value(i) : it.value()[i]});
                    item->setData(0, Qt::UserRole, it.value()[i]);
                    item->setSizeHint(0, QSize(0, 30));
                    if (shell) item->setToolTip(0, it.value()[i]);
                }
                project->setExpanded(!closed.contains(it.key()));
            }
        }
        select();
    }

    // The first line of each of the shell's notes: their file names say little.
    QStringList shellTitles(const store::Listing &all) const {
        QStringList out;
        if (!store::shellNotes(root, "shell")) return out;
        static const QRegularExpression marks("^\\s*(#+\\s+|[-*] (\\[[ xX]\\] )?|>\\s*)");
        for (const QString &name : all.value("shell")) {
            QString title = name;
            for (const QString &line : page::textOf(root, {"shell", name}).left(2000).split('\n'))
                if (const QString words = QString(line).remove(marks).trimmed(); !words.isEmpty()) {
                    title = words.left(60);
                    break;
                }
            out << title;
        }
        return out;
    }

    void askForPage() { askForPage(projectForNew()); }

    // Asks only for the name; "other/page" still puts it elsewhere.
    void askForPage(const QString &project) {
        if (project.isEmpty()) {
            askForProject();
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(this, lang::t("New page", "Neue Seite"), lang::t("New page in %1:", "Neue Seite in %1:").arg(project), QLineEdit::Normal, {}, &ok).trimmed();
        if (ok && !name.isEmpty() && !createPage(name.contains('/') ? name : project + "/" + name))
            bloodWarn(lang::t("New page", "Neue Seite"), statusBar()->currentMessage());
    }

    void askForProject() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, lang::t("New project", "Neues Projekt"), lang::t("Name of the project:", "Name des Projekts:"), QLineEdit::Normal, {}, &ok).trimmed();
        if (ok && !name.isEmpty() && !createProject(name))
            bloodWarn(lang::t("New project", "Neues Projekt"), statusBar()->currentMessage());
    }
};
