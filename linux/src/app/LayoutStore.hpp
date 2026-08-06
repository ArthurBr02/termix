#pragma once

#include "grid/GridLayout.hpp"
#include "support/JsonStore.hpp"
#include "support/Uuid.hpp"

#include <QObject>
#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace termix {

/// Les dispositions enregistrées, partagées par toutes les fenêtres.
class LayoutStore : public QObject {
    Q_OBJECT

public:
    explicit LayoutStore(JsonStore store = JsonStore(), QObject* parent = nullptr);

    /// Idempotent : plusieurs fenêtres appellent `load` en parallèle au démarrage.
    void load();

    [[nodiscard]] const std::vector<GridLayout>& layouts() const { return layouts_; }
    /// Dernière erreur de lecture ou d'écriture, à présenter à l'utilisateur.
    [[nodiscard]] const std::optional<QString>& lastError() const { return lastError_; }

    /// Enregistre une copie de la disposition courante sous un nom.
    void save(GridLayout layout, const std::string& name);
    void rename(const Uuid& layoutID, const std::string& name);
    void remove(const Uuid& layoutID);

    [[nodiscard]] LayoutsDocument snapshot() const;
    void adopt(LayoutsDocument document);

signals:
    void layoutsChanged();

private:
    void persist();

    JsonStore store_;
    std::vector<GridLayout> layouts_;
    std::optional<QString> lastError_;
    bool hasLoaded_ = false;
};

}  // namespace termix
