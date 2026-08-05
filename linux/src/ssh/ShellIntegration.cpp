#include "ssh/ShellIntegration.hpp"

namespace termix {
namespace {

std::string replaceAll(std::string text, std::string_view from, std::string_view to) {
    std::size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

/// Marqueurs échappés pour vivre dans une plage d'adresses `sed`.
std::string escapedForSed(const std::string& marker) { return replaceAll(marker, "/", "\\/"); }

}  // namespace

const std::string ShellIntegration::beginMarker = "# >>> termix osc7 >>>";
const std::string ShellIntegration::endMarker = "# <<< termix osc7 <<<";

const std::string ShellIntegration::snippet =
    ShellIntegration::beginMarker + "\n" +
    "# Annonce le répertoire courant à Termix (OSC 7). Sans effet hors d'un terminal.\n"
    "__termix_osc7() {\n"
    "  [ -t 1 ] || return\n"
    "  local path=\"$PWD\" encoded=\"\" i c\n"
    "  for (( i = 0; i < ${#path}; i++ )); do\n"
    "    c=\"${path:i:1}\"\n"
    "    case \"$c\" in\n"
    "      [-_.~a-zA-Z0-9/]) encoded+=\"$c\" ;;\n"
    "      *) encoded+=\"$(printf '%%%02X' \"'$c\")\" ;;\n"
    "    esac\n"
    "  done\n"
    "  printf '\\033]7;file://%s%s\\033\\\\' \"${HOSTNAME:-$(uname -n)}\" \"$encoded\"\n"
    "}\n"
    "if [ -n \"$ZSH_VERSION\" ]; then\n"
    "  autoload -Uz add-zsh-hook 2>/dev/null && add-zsh-hook precmd __termix_osc7\n"
    "elif [ -n \"$BASH_VERSION\" ]; then\n"
    "  case \"$PROMPT_COMMAND\" in\n"
    "    *__termix_osc7*) ;;\n"
    "    *) PROMPT_COMMAND=\"__termix_osc7${PROMPT_COMMAND:+;$PROMPT_COMMAND}\" ;;\n"
    "  esac\n"
    "fi\n" +
    ShellIntegration::endMarker;

const std::vector<std::string> ShellIntegration::targetFiles = {"~/.zshrc", "~/.bashrc"};

std::string ShellIntegration::installCommand(const std::vector<std::string>& files) {
    std::string joinedFiles;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (i > 0) joinedFiles += " ";
        joinedFiles += files[i];
    }

    const std::string heredoc = "cat <<'TERMIX_OSC7_EOF' > \"$__termix_tmp\"\n" + snippet + "\nTERMIX_OSC7_EOF";
    const std::string squeezed = replaceAll(heredoc, "\n", "; ");

    return "__termix_tmp=$(mktemp); " + squeezed + " " +
           "for f in " + joinedFiles + "; do " +
           "[ -e \"$f\" ] || continue; " +
           "cp \"$f\" \"$f.termix-backup\"; " +
           "sed -i.bak '/" + escapedForSed(beginMarker) + "/,/" + escapedForSed(endMarker) + "/d' \"$f\"; " +
           "cat \"$__termix_tmp\" >> \"$f\"; " +
           "rm -f \"$f.bak\"; " +
           "done; " +
           "rm -f \"$__termix_tmp\"; " +
           "echo \"Intégration Termix installée. Rouvrez la session pour l'activer.\"";
}

std::string ShellIntegration::resumeCommand(const std::string& directory) {
    return "cd -- " + singleQuoted(directory) + " 2>/dev/null; exec \"${SHELL:-/bin/sh}\" -l";
}

std::string ShellIntegration::atomicWriteCommand(const std::string& path) {
    const auto destination = singleQuoted(path);
    return "dst=" + destination + "; tmp=\"$dst.termix.$$\"; "
           "if [ -e \"$dst\" ]; then cp -p -- \"$dst\" \"$tmp\" || exit 1; "
           "else umask 077; : > \"$tmp\" || exit 1; fi; "
           "cat > \"$tmp\" && mv -f -- \"$tmp\" \"$dst\" || { rm -f -- \"$tmp\"; exit 1; }";
}

std::string ShellIntegration::singleQuoted(const std::string& value) {
    return "'" + replaceAll(value, "'", "'\\''") + "'";
}

}  // namespace termix
