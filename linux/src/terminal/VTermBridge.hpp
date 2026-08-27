#pragma once

#include "terminal/Osc7Parser.hpp"
#include "terminal/Scrollback.hpp"
#include "terminal/XtermPalette.hpp"

#include <vterm.h>

#include <QByteArray>
#include <QObject>
#include <QString>

#include <optional>
#include <string>

namespace termix {

/// Convertit une couleur libvterm en RGB, en retombant sur `fallback` pour une couleur « par
/// défaut » (curseur hérité, jamais choisie explicitement par le flux) et sur `XtermPalette` pour
/// un indice — Termix ne synchronise pas la palette de `VTermState`, il lit la sienne directement.
[[nodiscard]] Rgb resolveVTermColor(const VTermColor& color, const Rgb& fallback);

/// Pilote libvterm : lui donne les octets reçus du PTY, en récupère les dégâts d'écran, le curseur,
/// le titre, la sonnerie et le contenu à faire défiler. Traduit dans l'autre sens le clavier et la
/// souris en séquences, via le callback de sortie de libvterm.
///
/// Type applicatif : `vterm.h` n'est pas un type pur au sens de la règle 6 (c'est une bibliothèque
/// C vendored, pas la logique de Termix), mais rien ici ne dépend de Qt pour son fonctionnement
/// interne — seuls les signaux exposent les événements à `TerminalWidget`.
class VTermBridge : public QObject {
    Q_OBJECT

public:
    VTermBridge(int rows, int columns, QObject* parent = nullptr);
    ~VTermBridge() override;

    VTermBridge(const VTermBridge&) = delete;
    VTermBridge& operator=(const VTermBridge&) = delete;

    /// Fait avancer l'automate avec des octets reçus du PTY, puis écoule les dégâts accumulés en
    /// un seul lot de signaux `damaged` — c'est l'usage recommandé de libvterm : fusionner les
    /// dégâts plutôt que repeindre à chaque caractère.
    void feed(std::string_view bytes);

    void resize(int rows, int columns);

    [[nodiscard]] int rows() const { return rows_; }
    [[nodiscard]] int columns() const { return columns_; }

    [[nodiscard]] VTermScreenCell cellAt(int row, int col) const;
    [[nodiscard]] VTermPos cursorPosition() const { return cursor_; }
    [[nodiscard]] bool cursorVisible() const { return cursorVisible_; }
    [[nodiscard]] QString title() const { return title_; }

    [[nodiscard]] Scrollback& scrollback() { return scrollback_; }
    [[nodiscard]] const Scrollback& scrollback() const { return scrollback_; }

    /// Couleurs par défaut du flux courant (`ESC ] 10/11`), pour peindre le fond et le texte des
    /// cellules qui n'en portent pas explicitement.
    [[nodiscard]] Rgb defaultForeground() const { return defaultForeground_; }
    [[nodiscard]] Rgb defaultBackground() const { return defaultBackground_; }

    // MARK: - Entrée

    void sendKey(VTermKey key, VTermModifier modifiers);
    void sendChar(uint32_t codepoint, VTermModifier modifiers);
    void sendMouseMove(int row, int col, VTermModifier modifiers);
    void sendMouseButton(int button, bool pressed, VTermModifier modifiers);

signals:
    /// Rectangle (en cellules) à repeindre.
    void damaged(int startRow, int endRow, int startCol, int endCol);
    void cursorMoved();
    void titleChanged(const QString& title);
    /// Répertoire annoncé par un OSC 7, décodé. `nullopt` si la charge utile était illisible.
    void directoryChanged(std::optional<HostDirectory> directory);
    void bellRang();
    void resized(int rows, int columns);
    /// Octets à écrire vers le PTY — traduction clavier/souris, ou réponse à une requête du flux
    /// (position du curseur, identité du terminal…).
    void outputReady(QByteArray data);

public:
    // MARK: - Trampolines C, appelées par libvterm
    //
    // Publiques par nécessité : les tables de callbacks qui les référencent vivent dans l'espace
    // de noms anonyme de VTermBridge.cpp, hors de la classe, et l'accès `private` les leur
    // interdirait. Pas une API destinée à être appelée directement ailleurs.
    static int onDamage(VTermRect rect, void* user);
    static int onMoveRect(VTermRect dest, VTermRect src, void* user);
    static int onMoveCursor(VTermPos pos, VTermPos oldPos, int visible, void* user);
    static int onSetTermProp(VTermProp prop, VTermValue* value, void* user);
    static int onBell(void* user);
    static int onResize(int rows, int cols, void* user);
    static int onScrollbackPushLine(int cols, const VTermScreenCell* cells, void* user);
    static int onScrollbackPopLine(int cols, VTermScreenCell* cells, void* user);
    static int onScrollbackClear(void* user);
    static int onUnrecognisedOsc(int command, VTermStringFragment fragment, void* user);
    static void onOutput(const char* bytes, size_t length, void* user);

private:
    VTerm* vterm_ = nullptr;
    VTermScreen* screen_ = nullptr;
    int rows_;
    int columns_;
    VTermPos cursor_{0, 0};
    bool cursorVisible_ = true;
    QString title_;
    Rgb defaultForeground_{0xE5, 0xE5, 0xE5};
    Rgb defaultBackground_{0x00, 0x00, 0x00};
    Scrollback scrollback_;
    /// Accumulateur de la charge utile d'un OSC 7 en cours, entre `frag.initial` et `frag.final`.
    std::string oscBuffer_;
};

}  // namespace termix
