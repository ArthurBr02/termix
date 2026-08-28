#pragma once

#include "ssh/TermixHost.hpp"

#include <QDialog>

#include <optional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

namespace termix {

class HostStore;

/// Création et modification d'une fiche d'hôte.
///
/// Le dialogue n'enregistre rien : il rend la fiche validée, l'appelant décide quoi en faire. C'est
/// ce qui permet de garder au même endroit le `-O exit` que certaines modifications imposent.
class HostEditor : public QDialog {
    Q_OBJECT

public:
    HostEditor(const HostStore& store, std::optional<TermixHost> existing, QWidget* parent = nullptr);

    /// La fiche saisie, disponible après un `exec()` accepté.
    [[nodiscard]] const TermixHost& host() const { return host_; }

private:
    void fill();
    void submit();
    [[nodiscard]] TermixHost collect() const;
    [[nodiscard]] bool hasAdvancedSettings() const;

    const HostStore& store_;
    std::optional<TermixHost> existing_;
    TermixHost host_;

    QLineEdit* name_ = nullptr;
    QLineEdit* hostName_ = nullptr;
    QLineEdit* user_ = nullptr;
    QLineEdit* port_ = nullptr;
    QLineEdit* category_ = nullptr;
    QCheckBox* isProduction_ = nullptr;

    QCheckBox* showsAdvanced_ = nullptr;
    QWidget* advanced_ = nullptr;
    QLineEdit* identityFile_ = nullptr;
    QComboBox* proxyJump_ = nullptr;
    QCheckBox* forwardAgent_ = nullptr;
    QPlainTextEdit* extraOptions_ = nullptr;
    QLineEdit* note_ = nullptr;

    QLabel* validationError_ = nullptr;
    QPushButton* submitButton_ = nullptr;
};

}  // namespace termix
