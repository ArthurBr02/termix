# Termix — Linux

Installer, compiler, lancer. Pour le *pourquoi* du port, voir `../specs/PLAN_LINUX.md` ; pour les
conventions de code, `CLAUDE.md`.

## Prérequis

| | |
|---|---|
| Compilateur | GCC 12+ ou Clang 15+ (C++20) |
| CMake | 3.24 ou plus récent |
| Qt6 | modules `Widgets` et `DBus` |
| OpenGL | en-têtes de développement, exigées par Qt |

```sh
# Debian, Ubuntu
sudo apt install build-essential cmake ninja-build qt6-base-dev libgl1-mesa-dev

# Fedora
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel mesa-libGL-devel

# Arch
sudo pacman -S base-devel cmake ninja qt6-base
```

libvterm est embarqué dans `third_party/` ; nlohmann/json et Catch2 sont récupérés par CMake au
moment de la configuration — la première compilation a donc besoin du réseau.

**Facultatif mais recommandé** : `qt6-translations` (Debian/Ubuntu), pour que les boutons standard
de Qt — « Annuler », « Fermer », « Oui » — s'affichent en français. Sans lui, ces boutons-là restent
en anglais ; tout le reste de l'interface est traduit dans Termix même.

## Compiler et lancer

```sh
cd linux
cmake --preset debug && cmake --build --preset debug
./build/debug/src/termix
```

Pour une version optimisée, remplacer `debug` par `release` partout.

Termix n'a besoin d'aucun privilège et ne s'installe pas : le binaire se lance depuis l'arbre de
compilation. `cmake --install build/release --prefix ~/.local` le pose dans `~/.local/bin` si vous
préférez.

## Premier lancement

L'application s'ouvre sur un shell local. Pour ajouter un hôte SSH :

1. **« + Nouvel hôte »** en bas de la barre latérale, ou `Ctrl+Maj+H`.
2. Renseigner au minimum l'adresse. Les réglages avancés — clé, rebond, transfert d'agent, options
   `ssh` brutes — se déplient au besoin.
3. Double-cliquer sur l'hôte, ou `Entrée`, pour ouvrir une session dans le pane courant.

**Termix ne lit ni n'écrit `~/.ssh/config`.** Ses hôtes sont un concept à part : tout ce qu'il faut
pour se connecter vit dans sa fiche, et passe en clair sur la ligne de commande de `ssh`. Termix ne
manipule aucun secret — agent, clé matérielle, 2FA, `ProxyCommand` et rebonds fonctionnent parce que
c'est `ssh` qui s'en charge.

**Le transfert de fichiers a besoin d'une session ouverte.** Le SFTP se greffe sur la connexion du
terminal (`ssh -s hôte sftp`) : ouvrez d'abord l'hôte dans un pane, sinon le navigateur répond
« aucune session ouverte ». C'est délibéré — ouvrir une connexion neuve rejouerait la 2FA ou ferait
clignoter une clé FIDO sur un simple clic.

## Raccourcis

`⌘X` de macOS devient `Ctrl+Maj+X`, **sans exception** : `Ctrl+C`, `Ctrl+D`, `Ctrl+Z` et `Ctrl+L`
partent toujours au processus et ne sont jamais capturés par l'application.

| | |
|---|---|
| `Ctrl+Maj+D` / `Ctrl+Maj+Alt+D` | Scinder verticalement / horizontalement |
| `Ctrl+Maj+W` | Fermer le pane |
| `Ctrl+Maj+Entrée` | Zoomer le pane |
| `Ctrl+Maj+Alt+←↑↓→` | Déplacer le focus |
| `Ctrl+Maj+N` | Nouvel onglet |
| `Ctrl+Maj+S` / `Ctrl+Maj+Alt+S` | Enregistrer la disposition / le workspace |
| `Ctrl+Maj+H` | Nouvel hôte |
| `Ctrl+Maj+E` | Explorer les fichiers de l'hôte sélectionné |
| `Ctrl+Maj+B` | Afficher ou masquer la barre latérale |
| `Ctrl+Maj+,` | Réglages |

## Où vivent les données

| | |
|---|---|
| Configuration | `$XDG_CONFIG_HOME/termix`, sinon `~/.config/termix` |
| Copies d'édition distante | `$XDG_CACHE_HOME/termix`, sinon `~/.cache/termix` |
| Sockets de multiplexage | `~/.termix/cm`, repli `/tmp/.termix-<uid>/cm` |

Le dossier de configuration contient des JSON versionnés, écrits triés et indentés. Il se copie
d'une machine Linux vers un Mac et revient : les deux implémentations lisent et écrivent exactement
les mêmes fichiers. Le cache, lui, est jetable et propre à la machine.

## Tests

```sh
ctest --preset debug --output-on-failure
ctest --preset debug -R GridEngine        # une seule suite
```

Certaines suites s'éprouvent contre de vrais programmes et **se sautent d'elles-mêmes** si ceux-ci
manquent :

| Suite | Ce qu'il faut |
|---|---|
| `SFTPTransport`, `SFTPService`, `RemoteEditSession`, `FileBrowserModel` | `sftp-server` d'OpenSSH (paquet `openssh-server`) |
| `SSHIntegration` | un `ssh localhost` qui aboutit **sans mot de passe** |

Pour les activer :

```sh
sudo apt install openssh-server
ssh-keygen -t ed25519 -N "" -f ~/.ssh/id_ed25519
cat ~/.ssh/id_ed25519.pub >> ~/.ssh/authorized_keys
chmod 700 ~/.ssh && chmod 600 ~/.ssh/authorized_keys
ssh -o StrictHostKeyChecking=accept-new localhost true
```

C'est ce que fait la CI : ces suites y tournent au lieu de s'y sauter.

## En cas de problème

**`Could NOT find Qt6`** — le paquet de développement manque, ou CMake ne le trouve pas. Passer le
préfixe explicitement : `cmake --preset debug -DCMAKE_PREFIX_PATH=/chemin/vers/qt6`.

**Le canal de contrôle répond « aucune session ouverte »** — c'est le comportement attendu quand
aucun pane n'est connecté à cet hôte. Ouvrez-en un.

**Le répertoire distant ne suit pas les `cd`** — l'hôte n'annonce pas sa position. Menu
**Hôtes → Suivi du répertoire distant…** propose le snippet OSC 7 à installer ; Termix l'insère dans
le terminal **sans le valider**, à vous de le lire et de l'exécuter.

**Aucune reconnexion après une coupure** — la reconnexion automatique ne concerne que les sessions
SSH tombées d'elles-mêmes. Une sortie propre (`exit`) laisse le pane terminé, relançable depuis son
lanceur.
