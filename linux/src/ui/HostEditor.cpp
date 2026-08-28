#include "ui/HostEditor.hpp"

#include "ssh/HostStore.hpp"
#include "ssh/SSHCommandBuilder.hpp"
#include "ui/Theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

namespace termix {

namespace {

QString trimmed(const QString& text) { return text.trimmed(); }

std::optional<std::string> nonEmpty(const QString& text) {
    const auto clean = trimmed(text);
    if (clean.isEmpty()) return std::nullopt;
    return clean.toStdString();
}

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

HostEditor::HostEditor(const HostStore& store, std::optional<TermixHost> existing, QWidget* parent)
    : QDialog(parent), store_(store), existing_(std::move(existing)) {
    setWindowTitle(existing_ ? "Modifier l'hôte" : "Nouvel hôte");
    setMinimumWidth(480);

    auto* outer = new QVBoxLayout(this);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    name_ = new QLineEdit(this);
    name_->setPlaceholderText("Serveur web");
    form->addRow("Nom", name_);

    hostName_ = new QLineEdit(this);
    hostName_->setPlaceholderText("192.168.1.10 ou web.example.com");
    form->addRow("Adresse", hostName_);

    user_ = new QLineEdit(this);
    user_->setPlaceholderText("root");
    form->addRow("Utilisateur", user_);

    port_ = new QLineEdit(this);
    port_->setPlaceholderText("22");
    form->addRow("Port", port_);

    category_ = new QLineEdit(this);
    category_->setPlaceholderText("aucune");
    QStringList knownCategories;
    for (const auto& name : store_.categories()) knownCategories << QString::fromStdString(name);
    auto* completer = new QCompleter(knownCategories, category_);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    category_->setCompleter(completer);
    form->addRow("Catégorie", category_);

    outer->addLayout(form);

    isProduction_ = new QCheckBox("Serveur de production", this);
    outer->addWidget(isProduction_);
    outer->addWidget(caption(
        "Bordure rouge en permanence, et confirmation avant toute commande jugée dangereuse.", this
    ));

    showsAdvanced_ = new QCheckBox("Réglages avancés", this);
    outer->addSpacing(6);
    outer->addWidget(showsAdvanced_);

    advanced_ = new QWidget(this);
    auto* advancedLayout = new QVBoxLayout(advanced_);
    advancedLayout->setContentsMargins(0, 0, 0, 0);

    auto* advancedForm = new QFormLayout;
    advancedForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    identityFile_ = new QLineEdit(advanced_);
    identityFile_->setPlaceholderText("par défaut : vos clés habituelles");
    advancedForm->addRow("Clé privée", identityFile_);

    proxyJump_ = new QComboBox(advanced_);
    proxyJump_->addItem("Aucun", QVariant());
    advancedForm->addRow("Rebond", proxyJump_);

    advancedLayout->addLayout(advancedForm);

    forwardAgent_ = new QCheckBox("Transférer l'agent SSH", advanced_);
    forwardAgent_->setChecked(true);
    advancedLayout->addWidget(forwardAgent_);
    advancedLayout->addWidget(caption(
        "Les clés de votre agent local servent aussi depuis ce serveur, pour rebondir vers un "
        "autre. À décocher sur une machine dont vous n'avez pas le contrôle.",
        advanced_
    ));

    auto* tailForm = new QFormLayout;
    tailForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    extraOptions_ = new QPlainTextEdit(advanced_);
    extraOptions_->setPlaceholderText("ServerAliveInterval=30");
    extraOptions_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    extraOptions_->setFixedHeight(84);
    tailForm->addRow("Options ssh", extraOptions_);

    note_ = new QLineEdit(advanced_);
    note_->setPlaceholderText("facultatif");
    tailForm->addRow("Note", note_);

    advancedLayout->addLayout(tailForm);
    outer->addWidget(advanced_);

    validationError_ = new QLabel(this);
    validationError_->setWordWrap(true);
    validationError_->setVisible(false);
    outer->addWidget(validationError_);

    outer->addSpacing(4);
    outer->addWidget(caption("Enregistré dans hosts.json. Votre ~/.ssh/config n'est ni lu ni modifié.", this));

    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton("Annuler", QDialogButtonBox::RejectRole);
    submitButton_ = buttons->addButton(existing_ ? "Enregistrer" : "Créer", QDialogButtonBox::AcceptRole);
    submitButton_->setDefault(true);
    outer->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(submitButton_, &QPushButton::clicked, this, &HostEditor::submit);
    connect(showsAdvanced_, &QCheckBox::toggled, this, [this](bool shown) {
        advanced_->setVisible(shown);
        adjustSize();
    });
    connect(hostName_, &QLineEdit::textChanged, this, [this](const QString& text) {
        submitButton_->setEnabled(!trimmed(text).isEmpty());
    });

    fill();
}

void HostEditor::fill() {
    // Le rebond ne se propose qu'entre hôtes existants, et jamais s'il refermait un cycle.
    const TermixHost reference = existing_.value_or(TermixHost{});
    for (const auto& candidate : store_.possibleJumpHosts(reference)) {
        proxyJump_->addItem(
            QString::fromStdString(candidate.name), QString::fromStdString(candidate.id.string())
        );
    }

    if (existing_) {
        name_->setText(QString::fromStdString(existing_->name));
        hostName_->setText(QString::fromStdString(existing_->hostName));
        user_->setText(QString::fromStdString(existing_->user.value_or("")));
        port_->setText(existing_->port ? QString::number(*existing_->port) : QString());
        category_->setText(QString::fromStdString(existing_->category.value_or("")));
        isProduction_->setChecked(existing_->isProduction);
        identityFile_->setText(QString::fromStdString(existing_->identityFile.value_or("")));
        forwardAgent_->setChecked(existing_->forwardAgent);
        note_->setText(QString::fromStdString(existing_->note.value_or("")));

        QStringList options;
        for (const auto& option : existing_->extraOptions) options << QString::fromStdString(option);
        extraOptions_->setPlainText(options.join('\n'));

        if (existing_->proxyJumpID) {
            const int index = proxyJump_->findData(QString::fromStdString(existing_->proxyJumpID->string()));
            if (index >= 0) proxyJump_->setCurrentIndex(index);
        }
    }

    showsAdvanced_->setChecked(hasAdvancedSettings());
    advanced_->setVisible(showsAdvanced_->isChecked());
    submitButton_->setEnabled(!trimmed(hostName_->text()).isEmpty());
}

bool HostEditor::hasAdvancedSettings() const {
    if (!existing_) return false;
    return existing_->identityFile || existing_->proxyJumpID || !existing_->extraOptions.empty() ||
           existing_->note || !existing_->forwardAgent;
}

TermixHost HostEditor::collect() const {
    const auto address = trimmed(hostName_->text()).toStdString();

    TermixHost host;
    host.id = existing_ ? existing_->id : Uuid::random();
    host.name = nonEmpty(name_->text()).value_or(address);
    host.hostName = address;
    host.user = nonEmpty(user_->text());
    if (const auto port = nonEmpty(port_->text())) {
        bool valid = false;
        const int value = QString::fromStdString(*port).toInt(&valid);
        if (valid) host.port = value;
    }
    host.identityFile = nonEmpty(identityFile_->text());
    if (const auto data = proxyJump_->currentData(); data.isValid()) {
        host.proxyJumpID = Uuid::parse(data.toString().toStdString());
    }
    for (const auto& line : extraOptions_->toPlainText().split('\n')) {
        const auto option = trimmed(line);
        if (!option.isEmpty()) host.extraOptions.push_back(option.toStdString());
    }
    host.forwardAgent = forwardAgent_->isChecked();
    host.isProduction = isProduction_->isChecked();
    host.symbolName = existing_ ? existing_->symbolName : std::nullopt;
    host.lastConnected = existing_ ? existing_->lastConnected : std::nullopt;
    host.note = nonEmpty(note_->text());
    host.category = nonEmpty(category_->text());
    return host;
}

void HostEditor::submit() {
    const auto host = collect();

    // On valide en construisant vraiment la ligne de commande : l'utilisateur doit voir son erreur
    // ici, le champ fautif sous les yeux, pas au moment où ssh refusera de démarrer.
    const auto arguments = SSHCommandBuilder::arguments(host, [this](const Uuid& id) -> std::optional<TermixHost> {
        const auto* found = store_.find(id);
        if (!found) return std::nullopt;
        return *found;
    });
    if (!arguments.ok()) {
        validationError_->setText(QString::fromStdString(arguments.error().message()));
        validationError_->setVisible(true);
        // Une erreur sur un réglage replié serait incompréhensible : on déplie.
        if (!showsAdvanced_->isChecked()) showsAdvanced_->setChecked(true);
        return;
    }

    host_ = host;
    accept();
}

}  // namespace termix
