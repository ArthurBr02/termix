#include "ui/ShellIntegrationDialog.hpp"

#include "ssh/ShellIntegration.hpp"
#include "ui/Theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

namespace termix {

namespace {

QLabel* caption(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setFont(Theme::captionFont(label->font()));
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, Theme::captionText(label->palette()));
    label->setPalette(palette);
    return label;
}

}  // namespace

ShellIntegrationDialog::ShellIntegrationDialog(
    const QString& hostName, std::function<void(const QString&)> insertInPane, QWidget* parent
)
    : QDialog(parent), insertInPane_(std::move(insertInPane)) {
    setWindowTitle("Intégration shell");
    setMinimumWidth(560);

    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(12);

    auto* title = new QLabel("Suivi du répertoire sur « " + hostName + " »", this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    layout->addWidget(title);

    auto* explanation = new QLabel(
        "Termix lit le répertoire courant d'un shell <b>local</b> directement dans le noyau. Sur un "
        "hôte distant, c'est impossible : seul le shell de la machine sait où il est. Le snippet "
        "ci-dessous le lui fait annoncer par une séquence OSC 7.",
        this
    );
    explanation->setWordWrap(true);
    layout->addWidget(explanation);

    layout->addWidget(caption(
        "Ce qu'il apporte : le répertoire dans l'en-tête du pane, le retour au bon endroit après "
        "une reconnexion, et la cible des dépôts de fichiers à venir.",
        this
    ));

    auto* snippet = new QPlainTextEdit(QString::fromStdString(ShellIntegration::snippet), this);
    snippet->setReadOnly(true);
    QFont monospace = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    monospace.setPointSizeF(monospace.pointSizeF() * 0.85);
    snippet->setFont(monospace);
    snippet->setFixedHeight(190);
    layout->addWidget(snippet);

    QStringList files;
    for (const auto& file : ShellIntegration::targetFiles) files << QString::fromStdString(file);
    layout->addWidget(caption(
        "L'installation ajoute ce bloc à " + files.join(" et ") +
            " après en avoir fait une copie, et remplace un bloc Termix déjà présent au lieu de "
            "l'empiler.",
        this
    ));

    auto* buttons = new QDialogButtonBox(this);
    auto* copy = buttons->addButton("Copier le snippet", QDialogButtonBox::ActionRole);
    buttons->addButton("Fermer", QDialogButtonBox::RejectRole);
    auto* insert = buttons->addButton("Insérer la commande", QDialogButtonBox::AcceptRole);
    insert->setDefault(true);
    layout->addWidget(buttons);

    connect(copy, &QPushButton::clicked, this, [copy] {
        QApplication::clipboard()->setText(QString::fromStdString(ShellIntegration::snippet));
        copy->setText("Copié");
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(insert, &QPushButton::clicked, this, [this] {
        // Sans retour chariot : la commande s'affiche dans le terminal, prête, et c'est
        // l'utilisateur qui décide de l'exécuter.
        if (insertInPane_) insertInPane_(QString::fromStdString(ShellIntegration::installCommand()));
        accept();
    });
}

}  // namespace termix
