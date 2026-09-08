#pragma once

#include "terminal/Osc7Parser.hpp"
#include "terminal/Pty.hpp"
#include "terminal/VTermBridge.hpp"

#include <QFont>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace termix {

/// Rendu et pilotage d'un terminal : un PTY, un `VTermBridge`, et tout ce qui va de l'un à l'autre.
///
/// Équivalent de `TermixTerminalView` côté macOS (qui enveloppe `LocalProcessTerminalView` de
/// SwiftTerm) — mais ici sans bibliothèque toute faite : le rendu, le défilement et la sélection
/// sont à nous. Type applicatif, pas un type pur : `QPainter`, `QWidget`, tout son métier en dépend.
class TerminalWidget : public QWidget {
    Q_OBJECT

public:
    explicit TerminalWidget(QWidget* parent = nullptr);

    /// Lance le processus. Sans effet s'il tourne déjà.
    [[nodiscard]] std::optional<std::string> startProcess(
        const std::string& executable, const std::string& argv0, const std::vector<std::string>& arguments,
        const std::string& workingDirectory, const std::vector<std::string>& environment
    );
    void terminateProcess();
    [[nodiscard]] bool isRunning() const { return pty_.isRunning(); }
    [[nodiscard]] pid_t shellPID() const { return pty_.childPID(); }

    /// Envoi décidé par Termix — diffusion, snippet, commande confirmée. Contourne délibérément
    /// `onUserInput` : le repasser dedans le ferait rediffuser, ou revérifier ce qui vient
    /// justement d'être confirmé.
    void forward(std::string_view bytes);

    void focusTerminal();

    /// Invoqué avec ce que l'utilisateur vient de taper, avant que ça parte vers le processus.
    /// Renvoyer `false` retient la frappe — c'est ainsi qu'une commande dangereuse attend sa
    /// confirmation, le texte déjà tapé restant à l'écran pour être corrigé ou validé.
    std::function<bool(std::string_view)> onUserInput;

    [[nodiscard]] int columns() const { return columns_; }
    [[nodiscard]] int rows() const { return rows_; }

    /// Faux rend Alt à la disposition clavier : la frappe part telle que le système l'a composée,
    /// sans l'ESC que Meta préfixe.
    void setOptionAsMeta(bool enabled) { optionAsMeta_ = enabled; }

signals:
    void activated();
    void titleChanged(const QString& title);
    void directoryChanged(std::optional<HostDirectory> directory);
    void processExited(std::optional<int> exitCode);
    void bellRang();
    void sizeChanged(int columns, int rows);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    struct CellPos {
        int row = 0;  // Coordonnée absolue : ≥ 0 sur l'écran courant, < 0 dans l'historique.
        int col = 0;
        friend bool operator==(const CellPos&, const CellPos&) = default;
    };

    void handleDamage(int startRow, int endRow, int startCol, int endCol);
    void handleCursorMoved();
    void handleGeneratedOutput(const QByteArray& data);
    void sendToProcess(std::string_view bytes);

    [[nodiscard]] QRect cellRect(int screenRow, int col) const;
    [[nodiscard]] VTermScreenCell cellAtAbsolute(int absoluteRow, int col) const;
    void paintCell(class QPainter& painter, int screenRow, int col, const VTermScreenCell& cell);
    [[nodiscard]] const QImage& glyphMask(uint32_t codepoint, bool bold, bool italic);

    [[nodiscard]] CellPos cellPosAt(QPoint pixel) const;
    [[nodiscard]] bool isSelected(int absoluteRow, int col) const;
    void copySelection() const;
    void clampScrollOffset();

    Pty pty_;
    std::unique_ptr<VTermBridge> vterm_;

    QFont font_;
    QSize cellSize_;
    int columns_ = 80;
    int rows_ = 24;

    /// Lignes d'historique affichées au-dessus de l'écran courant. `0` : au ras du direct.
    int scrollOffset_ = 0;

    bool optionAsMeta_ = true;

    std::unordered_map<uint64_t, QImage> glyphMasks_;
    QRect previousCursorRect_;

    bool selecting_ = false;
    CellPos selectionStart_;
    CellPos selectionEnd_;
    [[nodiscard]] bool hasSelection() const { return selectionStart_ != selectionEnd_; }
};

}  // namespace termix
