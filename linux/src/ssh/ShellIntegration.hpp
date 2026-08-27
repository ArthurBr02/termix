#pragma once

#include <string>
#include <vector>

namespace termix {

/// Le bout de configuration shell qui fait annoncer son répertoire courant à un hôte distant.
///
/// En local, Termix lit le répertoire dans `/proc/<pid>/cwd` et n'a besoin de rien. À distance
/// c'est impossible : seul le shell de l'hôte sait où il est, et le seul moyen de le faire dire est
/// l'OSC 7. D'où ce snippet, que l'utilisateur installe s'il le souhaite.
///
/// Type pur : ce texte finit dans le `.zshrc` d'un serveur, il doit pouvoir être relu et éprouvé
/// sans rien exécuter.
namespace ShellIntegration {

/// Marqueurs encadrant le bloc installé, pour pouvoir le retrouver et le remplacer sans toucher au
/// reste du fichier.
extern const std::string beginMarker;
extern const std::string endMarker;

/// Corps du snippet, compatible bash et zsh.
extern const std::string snippet;

/// Fichiers d'initialisation visés, dans l'ordre.
extern const std::vector<std::string> targetFiles;

/// Commande à exécuter sur l'hôte pour installer le snippet.
///
/// Rejouable sans risque : le bloc existant est retiré avant d'être réécrit, donc réinstaller ne
/// l'empile pas. Le reste du fichier n'est jamais réordonné ni reformaté.
std::string installCommand(const std::vector<std::string>& files = targetFiles);

/// Commande jouée à la reconnexion pour retrouver le répertoire de travail.
///
/// Le chemin part vers un shell distant : c'est une surface d'injection, et la seule protection est
/// le quoting. On enferme le chemin entre apostrophes simples, en refermant et rouvrant la citation
/// autour de chaque apostrophe qu'il contiendrait — la forme `'\''`, seule façon sûre en shell
/// POSIX.
std::string resumeCommand(const std::string& directory);

/// Écrit un fichier distant depuis l'entrée standard, sans jamais laisser le fichier cible à moitié
/// écrit.
///
/// Un simple `cat > fichier` tronquerait la cible dès l'ouverture : réseau coupé au milieu du
/// transfert, et il reste une crontab amputée que le démon lira dans la minute. On passe donc par
/// un temporaire dans le **même dossier** — condition pour que `mv` soit un renommage atomique — et
/// on ne remplace la cible qu'une fois le contenu entièrement écrit.
///
/// Le temporaire est une copie de la cible quand elle existe (`cp -p`), pas un fichier neuf : c'est
/// ce qui préserve droits, propriétaire et horodatage. Sans ça, un `/etc/cron.d/quelque chose` sorti
/// à 0600 pour root serait silencieusement ignoré par cron.
std::string atomicWriteCommand(const std::string& path);

/// Enferme une valeur entre apostrophes simples, à l'épreuve de tout contenu.
std::string singleQuoted(const std::string& value);

}  // namespace ShellIntegration

}  // namespace termix
