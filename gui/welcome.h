// The first page of the window: a few words and the choices worth making once.
#pragma once
#include "brand.h"
#include "lang.h"
#include <QtWidgets>

struct Welcome : QWidget {
    brand::Header *title = new brand::Header(80);
    QLabel *intro = new QLabel;
    QLabel *folderText = new QLabel;
    QPushButton *folder = new QPushButton;
    QLabel *languageText = new QLabel;
    QPushButton *english = new QPushButton("English");
    QPushButton *german = new QPushButton("Deutsch");
    QLabel *spellingText = new QLabel;
    QCheckBox *spelling = new QCheckBox;
    QLabel *sizeText = new QLabel;
    QSpinBox *size = new QSpinBox;
    QLabel *projectText = new QLabel;
    QLineEdit *project = new QLineEdit;
    QLabel *agentsText = new QLabel;
    QPushButton *copy = new QPushButton;
    QLabel *keys = new QLabel;
    QLabel *problem = new QLabel;
    QPushButton *start = new QPushButton;

    explicit Welcome(const QString &root) : root(root) {
        setObjectName("welcome");
        setAttribute(Qt::WA_StyledBackground);
        auto *column = new QWidget;
        column->setMaximumWidth(680);
        auto *form = new QVBoxLayout(column);
        form->setContentsMargins(32, 12, 32, 12);
        form->setSpacing(6);
        title->setObjectName("title");
        folder->setFocusPolicy(Qt::TabFocus);
        english->setCheckable(true);
        german->setCheckable(true);
        size->setRange(8, 28);
        size->setMinimumWidth(90);
        project->setMinimumWidth(320);
        start->setObjectName("start");
        problem->setObjectName("problem");
        keys->setObjectName("quiet");
        for (QLabel *label : {intro, folderText, agentsText, keys, problem}) label->setWordWrap(true);
        const auto row = [form](QLabel *label, std::initializer_list<QWidget *> fields) {
            auto *line = new QHBoxLayout;
            label->setMinimumWidth(170);
            line->addWidget(label);
            for (QWidget *field : fields) line->addWidget(field);
            line->addStretch(1);
            form->addLayout(line);
        };
        form->addWidget(title);
        form->addWidget(intro);
        form->addSpacing(12);
        form->addWidget(folderText);
        form->addWidget(folder, 0, Qt::AlignLeft);
        form->addSpacing(12);
        row(languageText, {english, german});
        row(spellingText, {spelling});
        row(sizeText, {size});
        row(projectText, {project});
        form->addSpacing(12);
        form->addWidget(agentsText);
        form->addWidget(copy, 0, Qt::AlignLeft);
        form->addSpacing(12);
        form->addWidget(keys);
        form->addWidget(problem);
        form->addWidget(start, 0, Qt::AlignLeft);
        form->addStretch(1);

        // Scrolls when the window is low.
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setAlignment(Qt::AlignHCenter);
        scroll->setWidget(column);
        auto *all = new QVBoxLayout(this);
        all->setContentsMargins(0, 0, 0, 0);
        all->addWidget(scroll);

        connect(folder, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(this->root)); });
        connect(copy, &QPushButton::clicked, this, [] { QGuiApplication::clipboard()->setText(forAgents()); });
        connect(project, &QLineEdit::returnPressed, start, &QPushButton::click);
    }

    // The one sentence an agent needs.
    static QString forAgents() {
        return lang::t("My notes: run `scar guide` and follow it.", "Meine Notizen: führe `scar guide` aus und halte dich daran.");
    }

    void retranslate() {
        intro->setText(lang::t("Markdown pages in project folders. You and your agents work on the same files. They stay on this computer; only \"Ask Claude\" sends the text you ask about to Claude.",
                               "Markdown-Seiten in Projektordnern. Du und deine Agents arbeiten an denselben Dateien. Sie bleiben auf diesem Rechner; nur „Claude fragen“ schickt den gefragten Text an Claude."));
        folderText->setText(lang::t("Your notes are in ", "Deine Notizen liegen in ") + root);
        folder->setText(lang::t("Open folder", "Ordner öffnen"));
        languageText->setText(lang::t("Language", "Sprache"));
        english->setChecked(!lang::german);
        german->setChecked(lang::german);
        spellingText->setText(lang::t("Spell check", "Rechtschreibprüfung"));
        spelling->setText(spelling->isEnabled() ? lang::t("German and English", "Deutsch und Englisch")
                                                : lang::t("no dictionary installed (hunspell-de, hunspell-en_us)", "kein Wörterbuch installiert (hunspell-de, hunspell-en_us)"));
        sizeText->setText(lang::t("Text size", "Schriftgröße"));
        projectText->setText(lang::t("Your first project", "Dein erstes Projekt"));
        project->setPlaceholderText(lang::t("e.g. garden (optional)", "z. B. garten (freiwillig)"));
        const bool found = !QStandardPaths::findExecutable("scar").isEmpty();
        agentsText->setText(lang::t("For agents such as Claude Code, give them this sentence:", "Für Agents wie Claude Code, gib ihnen diesen Satz:") + "\n" + forAgents() +
                            (found ? QString() : "\n" + lang::t("The `scar` command is not installed yet.", "Der Befehl `scar` ist noch nicht installiert.")));
        copy->setText(lang::t("Copy sentence", "Satz kopieren"));
        keys->setText(lang::t("Ctrl+N new page · Ctrl+Shift+N new project · Ctrl+K search · F1 cheat sheet\nThis page is in the menu ⋯ at any time.",
                              "Strg+N neue Seite · Strg+Umschalt+N neues Projekt · Strg+K suchen · F1 Spickzettel\nDiese Seite steht jederzeit im Menü ⋯."));
        start->setText(lang::t("Start writing", "Los geht's"));
    }

private:
    const QString root;
};
