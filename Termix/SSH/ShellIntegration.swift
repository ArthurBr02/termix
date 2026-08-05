import Foundation

/// Le bout de configuration shell qui fait annoncer son répertoire courant à un hôte distant.
///
/// En local, Termix lit le répertoire dans le noyau et n'a besoin de rien. À distance c'est
/// impossible : seul le shell de l'hôte sait où il est, et le seul moyen de le faire dire est
/// l'OSC 7. D'où ce snippet, que l'utilisateur installe s'il le souhaite.
///
/// Type pur : ce texte finit dans le `.zshrc` d'un serveur, il doit pouvoir être relu et éprouvé
/// sans rien exécuter.
enum ShellIntegration {
    /// Marqueur encadrant le bloc installé, pour pouvoir le retrouver et le remplacer sans
    /// toucher au reste du fichier.
    static let beginMarker = "# >>> termix osc7 >>>"
    static let endMarker = "# <<< termix osc7 <<<"

    /// Corps du snippet, compatible bash et zsh.
    ///
    /// Le chemin est pourcent-encodé caractère par caractère : un répertoire contenant une espace
    /// ou un accent produirait sinon une URL invalide, que `OSC7Parser` rejetterait — à raison.
    static let snippet = """
    \(beginMarker)
    # Annonce le répertoire courant à Termix (OSC 7). Sans effet hors d'un terminal.
    __termix_osc7() {
      [ -t 1 ] || return
      local path="$PWD" encoded="" i c
      for (( i = 0; i < ${#path}; i++ )); do
        c="${path:i:1}"
        case "$c" in
          [-_.~a-zA-Z0-9/]) encoded+="$c" ;;
          *) encoded+="$(printf '%%%02X' "'$c")" ;;
        esac
      done
      printf '\\033]7;file://%s%s\\033\\\\' "${HOSTNAME:-$(uname -n)}" "$encoded"
    }
    if [ -n "$ZSH_VERSION" ]; then
      autoload -Uz add-zsh-hook 2>/dev/null && add-zsh-hook precmd __termix_osc7
    elif [ -n "$BASH_VERSION" ]; then
      case "$PROMPT_COMMAND" in
        *__termix_osc7*) ;;
        *) PROMPT_COMMAND="__termix_osc7${PROMPT_COMMAND:+;$PROMPT_COMMAND}" ;;
      esac
    fi
    \(endMarker)
    """

    /// Fichiers d'initialisation visés, dans l'ordre.
    static let targetFiles = ["~/.zshrc", "~/.bashrc"]

    /// Commande à exécuter sur l'hôte pour installer le snippet.
    ///
    /// Rejouable sans risque : le bloc existant est retiré avant d'être réécrit, donc réinstaller
    /// ne l'empile pas. Le reste du fichier n'est jamais réordonné ni reformaté.
    static func installCommand(files: [String] = targetFiles) -> String {
        let heredoc = """
        cat <<'TERMIX_OSC7_EOF' > "$__termix_tmp"
        \(snippet)
        TERMIX_OSC7_EOF
        """

        return """
        __termix_tmp=$(mktemp); \
        \(heredoc.replacingOccurrences(of: "\n", with: "; ")) \
        for f in \(files.joined(separator: " ")); do \
        [ -e "$f" ] || continue; \
        cp "$f" "$f.termix-backup"; \
        sed -i.bak '/\(escapedForSed(beginMarker))/,/\(escapedForSed(endMarker))/d' "$f"; \
        cat "$__termix_tmp" >> "$f"; \
        rm -f "$f.bak"; \
        done; \
        rm -f "$__termix_tmp"; \
        echo "Intégration Termix installée. Rouvrez la session pour l'activer."
        """
    }

    /// Commande jouée à la reconnexion pour retrouver le répertoire de travail.
    ///
    /// Le chemin part vers un shell distant : c'est une surface d'injection, et la seule protection
    /// est le quoting. On enferme le chemin entre apostrophes simples, en refermant et rouvrant la
    /// citation autour de chaque apostrophe qu'il contiendrait — la forme `'\''`, seule façon sûre
    /// en shell POSIX.
    static func resumeCommand(in directory: String) -> String {
        "cd -- \(singleQuoted(directory)) 2>/dev/null; exec \"${SHELL:-/bin/sh}\" -l"
    }

    /// Écrit un fichier distant depuis l'entrée standard, sans jamais laisser le fichier cible à
    /// moitié écrit.
    ///
    /// Un simple `cat > fichier` tronquerait la cible dès l'ouverture : réseau coupé au milieu du
    /// transfert, et il reste une crontab amputée que le démon lira dans la minute. On passe donc
    /// par un temporaire dans le **même dossier** — condition pour que `mv` soit un renommage
    /// atomique — et on ne remplace la cible qu'une fois le contenu entièrement écrit.
    ///
    /// Le temporaire est une copie de la cible quand elle existe (`cp -p`), pas un fichier neuf :
    /// c'est ce qui préserve droits, propriétaire et horodatage. Sans ça, un `/etc/cron.d/quelque
    /// chose` sorti à 0600 pour root serait silencieusement ignoré par cron.
    static func atomicWriteCommand(to path: String) -> String {
        let destination = singleQuoted(path)
        return """
        dst=\(destination); tmp="$dst.termix.$$"; \
        if [ -e "$dst" ]; then cp -p -- "$dst" "$tmp" || exit 1; \
        else umask 077; : > "$tmp" || exit 1; fi; \
        cat > "$tmp" && mv -f -- "$tmp" "$dst" || { rm -f -- "$tmp"; exit 1; }
        """
    }

    /// Enferme une valeur entre apostrophes simples, à l'épreuve de tout contenu.
    static func singleQuoted(_ value: String) -> String {
        "'" + value.replacingOccurrences(of: "'", with: "'\\''") + "'"
    }

    private static func escapedForSed(_ marker: String) -> String {
        marker.replacingOccurrences(of: "/", with: "\\/")
    }
}
