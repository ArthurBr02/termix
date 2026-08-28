#pragma once

#include <QDialog>

#include <functional>

namespace termix {

/// Propose d'installer sur un hôte distant le snippet qui lui fait annoncer son répertoire courant.
///
/// Rien n'est exécuté par Termix. La commande est **insérée dans le terminal sans être validée** :
/// l'utilisateur la lit, la modifie s'il veut, et décide d'appuyer sur Entrée. Sur un serveur qu'on
/// administre, une app ne modifie pas des fichiers d'initialisation dans le dos de son propriétaire.
class ShellIntegrationDialog : public QDialog {
    Q_OBJECT

public:
    /// - Parameter insertInPane: insère du texte dans le pane, sans le valider.
    ShellIntegrationDialog(
        const QString& hostName, std::function<void(const QString&)> insertInPane, QWidget* parent = nullptr
    );

private:
    std::function<void(const QString&)> insertInPane_;
};

}  // namespace termix
