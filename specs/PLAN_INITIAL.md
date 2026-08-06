# Termix — Plan d'implémentation initial

## Contexte

`specs/idee.md` décrit une app macOS native (Swift/SwiftUI) inspirée de tmux et Termius, en trois
parties : (1) plusieurs terminaux dans une interface malléable avec dispositions enregistrables,
(2) gestion d'hôtes SSH, (3) gestion FTP/SFTP. Le dépôt est vide — projet greenfield.

Le besoin réel derrière l'idée : administrer plusieurs serveurs en parallèle sans repayer à chaque
fois le coût de reconstruction de l'environnement de travail (ouvrir N terminaux, se reconnecter à N
machines, se replacer dans les bons répertoires). Le résultat attendu est qu'ouvrir un workspace
enregistré remette en place, en un clic, la grille *et* les sessions.

Trois corrections apportées à l'idée initiale pendant la phase de conception :

- **« Utiliser le terminal macOS »** n'est pas réalisable littéralement : Terminal.app n'a pas d'API
  d'embarquement. L'équivalent fonctionnel retenu est un PTY vers `$SHELL` (donc `.zshrc`, alias et
  prompt de l'utilisateur intacts) rendu par un émulateur VT embarqué.
- **FTP simple est abandonné** au profit de SFTP seul : non chiffré, refusé par la plupart des
  hébergeurs, et il partage déjà l'authentification SSH dont on a besoin.
- **Le périmètre est complet mais séquencé** en quatre jalons, chacun livrant une app utilisable.

## Décisions d'architecture

| Sujet | Décision | Conséquence principale |
|---|---|---|
| Émulateur terminal | **SwiftTerm** (SPM) | `TerminalView` (NSView) enveloppé en `NSViewRepresentable` ; `LocalProcessTerminalView` gère le PTY local |
| Sessions SSH | **`/usr/bin/ssh` dans un PTY** | ssh-agent, FIDO et 2FA fonctionnent jour 1 ; options passées en clair sur la ligne de commande |
| SFTP | **Citadel** (swift-nio-ssh), connexion propre | API async/await typée ; auth par fichier de clé + passphrase en Keychain |
| Distribution | **Developer ID, hors sandbox** | Accès direct à `~/.ssh` et au socket ssh-agent, `fork/exec` libre |
| Disposition | **Pistes type CSS Grid** | `columns: [Double]`, `rows: [Double]`, panes = `(col,row,colSpan,rowSpan)` |
| Templates | **Deux niveaux : dispositions + workspaces** | Une grille réutilisable par plusieurs workspaces |
| Fenêtrage | **Sidebar + onglets natifs + multi-fenêtres** | Un workspace par onglet ; interop AppKit nécessaire |
| Hôtes | **Magasin autonome, sans rapport avec `ssh_config`** *(révisé le 2026-08-05)* | `hosts.json` ; `~/.ssh/config` n'est ni lu ni écrit ; l'alias n'existe que dans Termix |
| Stockage | **JSON versionnés** dans Application Support | Inspectable, versionnable, migrations explicites |
| cwd distant | **OSC 7** + snippet d'intégration shell installable | Repli : feuille de destination au drop |
| Reconnexion | **Reconnexion simple, sans tmux** | Processus distants perdus — assumé ; tmux par hôte en v2 |
| Canal de contrôle | **Multiplexage `ControlMaster` sur toutes les sessions** | Une 2ᵉ connexion `ssh` sans réauthentification ; socket par hôte, dossier en `0700` |
| Tâches planifiées | **cron + timers systemd, édition chirurgicale** | Lecture/écriture par le canal de contrôle ; les fichiers d'autrui ne sont jamais reformatés |
| macOS minimum | **26+** | Pas de `#available` défensif |

## Modèle de données

Fichiers dans `~/Library/Application Support/Termix/`, chacun avec un champ `schemaVersion`.

**`layouts.json`** — dispositions réutilisables

```swift
struct GridLayout: Codable, Identifiable {
    var id: UUID
    var name: String
    var columns: [Double]      // fractions, somme = 1
    var rows: [Double]         // fractions, somme = 1
    var cells: [GridCell]
}
struct GridCell: Codable, Identifiable {
    var id: UUID
    var col: Int, row: Int, colSpan: Int, rowSpan: Int
}
```

Invariants validés par `GridEngine.validate` : aucun recouvrement, couverture totale
(`Σ colSpan·rowSpan == columns.count · rows.count`), sommes de fractions à 1, spans ≥ 1.

**`workspaces.json`** — disposition + contenu de chaque cellule

```swift
struct Workspace: Codable, Identifiable {
    var id: UUID
    var name: String
    var layout: GridLayout              // copiée, pas référencée — voir ci-dessous
    var assignments: [PaneAssignment]   // cellID -> contenu
    var lastOpened: Date?
}
struct PaneSpec: Codable {
    var content: PaneContent            // .localShell | .ssh(hostID: UUID)
    var workingDirectory: String?
    var startupCommands: [String]
}
```

*Révisé le 2026-08-05* : la disposition est **copiée** dans le workspace au lieu d'être référencée
par `layoutID`. Un workspace dont la disposition aurait été supprimée serait irréparable — ses
affectations pointent sur des identifiants de cellules qui n'existeraient plus nulle part. Le niveau
« disposition réutilisable » garde son intérêt à la création, pas après. Les affectations sont une
liste et non un dictionnaire : `Codable` sérialise les dictionnaires à clé non-textuelle en une
suite alternant clés et valeurs, illisible dans un fichier qu'on veut pouvoir ouvrir à la main.

Un hôte référencé et supprimé depuis rend le pane « orphelin » : il s'ouvre en erreur avec un
bouton de réassignation, jamais un crash ni une suppression silencieuse.

**`hosts.json`** *(révisé le 2026-08-06 — ajout de `category` ; le 2026-08-05 — remplace
`hosts-meta.json`)* — les hôtes de Termix, en entier : adresse, utilisateur, port, clé, rebond,
options `-o` libres, plus les métadonnées propres à l'app (tag `isProduction`, icône, note, dernier
accès, catégorie).

```swift
struct TermixHost: Codable, Identifiable {
    var id: UUID
    var name: String              // étiquette libre, sert à l'affichage
    var hostName: String          // adresse à joindre
    var user: String?
    var port: Int?                // nil = 22
    var identityFile: String?
    var proxyJumpID: UUID?        // rebond par un autre hôte Termix
    var extraOptions: [String]    // passées à « ssh -o »
    var isProduction: Bool
    var symbolName: String?
    var lastConnected: Date?
    var note: String?
    var category: String?         // groupe libre : entreprise, projet…
}
```

*Révisé le 2026-08-06* : `category` est une **chaîne libre**, pas une entité. Aucune catégorie
n'existe en dehors des hôtes qui la portent : la liste se déduit des fiches, une catégorie apparaît
dès qu'on y range un hôte et disparaît quand le dernier la quitte. Écarté : une `HostCategory` avec
identifiant, couleur et ordre — deuxième collection à charger, orphelins à balayer à chaque
suppression, éditeur à écrire, et un schéma plus lourd à porter en C++. Écartés aussi, les tags
multiples : ils rendent l'affichage en arbre ambigu (un hôte apparaîtrait sous chaque tag) pour un
besoin qui est mono-axe. Conséquences assumées : pas de couleur ni d'ordre manuel, l'ordre des
groupes est alphabétique, et renommer une catégorie touche N fiches. Le champ est **facultatif**, et
`schemaVersion` passe à 3.

`~/.ssh/config` n'est **ni lu ni écrit**. Les deux concepts sont dissociés : un hôte Termix n'existe
que dans Termix, et `ssh <nom>` depuis un autre terminal ne le connaît pas. La connexion se fait en
passant toutes les options en clair sur la ligne de commande de `ssh`.

**`snippets.json`**, **`preferences.json`** — plats et sans surprise.

**Export de configuration** *(ajouté le 2026-08-06)* — un fichier hors du dossier de travail, choisi
par l'utilisateur, qui rassemble les six documents pour sauvegarder, transporter d'une machine à
l'autre, ou passer de macOS à Linux sans copier six fichiers à la main.

```json
{
  "schemaVersion": 1,
  "application": "Termix",
  "exportedAt": "2026-08-06T09:12:00Z",
  "documents": {
    "hosts":       { "schemaVersion": 3, "hosts": [] },
    "snippets":    { "schemaVersion": 1, "snippets": [] },
    "layouts":     { "schemaVersion": 1, "layouts": [] },
    "workspaces":  { "schemaVersion": 2, "workspaces": [] },
    "preferences": { "schemaVersion": 1, "dangerRules": [] },
    "cronHistory": { "schemaVersion": 2, "entries": [] }
  }
}
```

Trois règles font tenir le format. **Chaque section garde son propre `schemaVersion`** : l'autre
implémentation n'a pas à connaître la version de l'archive pour savoir ce qu'elle sait faire d'un
`hosts.json`. **Toutes les sections sont facultatives**, ce qui laisse la porte ouverte à un export
partiel sans changer de schéma — l'export en écrit six, l'import en accepte moins. Et **un schéma
trop récent, sur l'archive ou sur l'une de ses sections, fait échouer l'import en entier** : rien
n'est appliqué, même partiellement, exactement comme `JSONStore` refuse un fichier qu'il ne
comprend pas.

L'export est tout-ou-rien : l'intégrité référentielle (un workspace cite des hôtes et embarque une
disposition) ne survivrait pas à un export à la carte. L'import se fait en **Fusionner** — même
identifiant, la fiche entrante gagne ; identifiant inconnu, ajout ; rien n'est jamais supprimé — ou
en **Remplacer**, qui adopte l'archive telle quelle. Un pane connecté à un hôte que le remplacement
fait disparaître devient orphelin par le mécanisme existant : sa session `ssh` continue de tourner
et reste réassignable, on ne tue jamais une session sur une opération de rangement.

**Keychain** : passphrases de clés et mots de passe SFTP uniquement. Rien de secret en JSON.

## Architecture des modules

```
Termix/
  App/         TermixApp, AppState, WindowController (onglets natifs), Commands (menus + raccourcis)
  Grid/        GridEngine, GridView, GridDividerView, LayoutThumbnail
  Terminal/    TerminalPaneView, TerminalSession, SessionManager, TermixTerminalView,
               ProcessDirectory, OSC7Parser, InputBroadcaster, DangerGuard
  SSH/         TermixHost, SSHCommandBuilder, ShellIntegration, HostStore
  SFTP/        SFTPService, FileBrowserView, TransferQueue, RemoteEditSession
  UI/          SidebarView, CommandPalette, HostEditor, ShellIntegrationSheet, Preferences
  Support/     JSONStore, Keychain, AppLogger
Tests/         GridEngineTests, GridGeometryTests, OSC7ParserTests, JSONStoreTests,
               SSHCommandBuilderTests, ShellIntegrationTests, WorkspaceTests,
               DangerGuardTests
```

`GridEngine`, `SSHCommandBuilder`, `ShellIntegration`, `OSC7Parser` et `DangerGuard` sont des types
purs sans dépendance UI — ce sont eux qui portent les tests unitaires.

### Algorithme de grille (le cœur non trivial)

**Scinder** une cellule `C` verticalement, `C` occupant les colonnes `[c, c+span)` :

1. Insérer une piste à l'index `c+span`, de largeur `w/2` où `w` est la largeur totale de `C` ;
   réduire proportionnellement les pistes `[c, c+span)` pour que la somme reste à 1.
2. Toute cellule avec `col >= c+span` → `col += 1`.
3. Toute cellule *traversant* le point d'insertion (`col < c+span < col+colSpan`) → `colSpan += 1`.
4. Créer la nouvelle cellule `(col: c+span, row: C.row, colSpan: 1, rowSpan: C.rowSpan)`.

Symétrique à l'horizontale. Le déplacement d'un séparateur entre les pistes `i` et `i+1` transfère
de la fraction de l'une à l'autre, borné par une largeur minimale exprimée en colonnes de caractères
(≈ 20 colonnes / 4 lignes) pour toute cellule traversant la frontière.

**Fermer** un pane : on tente d'étendre un voisin partageant exactement l'arête opposée (ordre de
préférence gauche, droite, haut, bas). Si aucun ne correspond exactement, la cellule reste vide et
affiche un lanceur (« nouveau shell local » / « connexion à… »). Après fermeture, les pistes
qu'aucune frontière n'utilise plus sont fusionnées.

## Jalons

### J0 — Amorçage

- Projet Xcode SwiftUI macOS 26, arborescence ci-dessus, dépendances SPM SwiftTerm + Citadel.
- Signature Developer ID, entitlements **sans** `app-sandbox`, notarisation en script.
- `specs/PLAN_INITIAL.md` (copie de ce plan) et `CLAUDE.md` (conventions, commandes de build/test).
- **Spike bloquant, à faire ici et pas plus tard** : vérifier que SwiftTerm expose un point d'entrée
  pour les OSC arbitraires (OSC 7). Si non, la parade retenue est de brancher un observateur sur le
  flux PTY *avant* de le passer au terminal — plus robuste qu'un fork de la lib, et réutilisable pour
  la détection de fin de commande.

### J1 — Grille et terminaux locaux

- `GridEngine` complet avec sa suite de tests (scission, fermeture, redimensionnement, invariants).
- `GridView` : rendu des cellules, séparateurs déplaçables, focus clavier entre panes.
- `TerminalPaneView` enveloppant `LocalProcessTerminalView` ; en-tête de pane (titre, fermer, scinder).
- Zoom d'un pane (Cmd+Entrée) et recherche dans le scrollback (Cmd+F, API de recherche SwiftTerm).
- Persistance des dispositions via `JSONStore` ; sidebar « Dispositions » avec **vignette au survol**
  dessinée directement depuis `GridLayout` (`LayoutThumbnail`, pas de capture d'écran).

*Livrable : app multi-terminaux locale déjà utilisable au quotidien.*

### J2 — SSH, hôtes et workspaces

*Révisé le 2026-08-05 : `SSHConfigParser` et `SSHConfigWriter` sortent du périmètre — Termix ne
touche plus au `ssh_config`. Le code écrit reste dans l'historique git (commits `ae1c4a3` et
`759697b`) si le besoin revient.*

- `TermixHost` + `hosts.json` : magasin autonome, éditeur de fiche, sidebar « Hôtes ».
- `SSHCommandBuilder` : construit la ligne de commande de `ssh` depuis une fiche. Type pur, c'est
  là que se joue la sûreté de l'invocation — validation stricte contre l'injection d'argument.
- `SSHSession` : `/usr/bin/ssh` dans un PTY, options passées en clair, connecté à `TerminalView`.
- `OSC7Parser` : suivi du cwd par pane, local et distant. Feuille proposant l'installation du snippet
  d'intégration shell sur un hôte non équipé.
- Reconnexion : détection de sortie du process, bandeau, backoff exponentiel, `cd` vers le dernier cwd
  connu ; réveil du Mac via `NSWorkspace.didWakeNotification`.
- `Workspace` = disposition + assignations ; ouverture d'un workspace dans un onglet.
- Onglets natifs et multi-fenêtres (interop `NSWindow` : `tabbingMode`, `tabbingIdentifier`).

*Livrable : parties 1 et 2 de l'idée, terminées.*

### J3 — SFTP, transferts et édition distante

- **Canal de contrôle, avant le spike Citadel.** `SSHCommandBuilder` pose `ControlMaster=auto`,
  `ControlPath=<dossier privé>/%C` et `ControlPersist=60` sur **toutes** les sessions ; une seconde
  connexion `ssh` réutilise alors le socket sans rejouer l'authentification. `ControlChannel` (actor)
  expose `probe`, `run` et `write`, arguments passés en `[String]` à `Process` — jamais de
  concaténation, même discipline que `SSHCommandBuilder`. Sans socket, erreur typée `unavailable` et
  **aucun repli sur une connexion neuve** : ça rejouerait la 2FA ou ferait clignoter une clé FIDO sur
  un simple clic. C'est de l'infrastructure, pas une pièce du gestionnaire de cron : le repli (a) du
  spike ci-dessous en dépend, et la reconnexion pourra s'en servir pour sonder la joignabilité sans
  relancer une session.
- **Spike en tout début de jalon** : connecter Citadel à un serveur réel avec la vraie clé de
  l'utilisateur. Citadel ne gère pas l'auth par ssh-agent et son support RSA passe par un fork de
  NIOSSH ; si la clé est RSA, en agent ou sur YubiKey, le SFTP échouera là où le terminal fonctionne.
  Replis identifiés, dans l'ordre : (a) `ssh -N -L` ouvert par `/usr/bin/ssh` puis Citadel dans le
  tunnel, (b) pilotage de `/usr/bin/sftp` en mode batch, (c) libssh2.
- `SFTPService` : `listDirectory`, `withFile`, `createDirectory`, `getRealPath`, rename, remove, chmod.
- `FileBrowserView` deux volets (local / distant), `TransferQueue` avec progression et annulation.
- Drag & drop Finder → pane SSH : dépôt dans le cwd OSC 7 du pane, repli sur une feuille de
  destination pré-remplie au home si le cwd est inconnu.
- `RemoteEditSession` : téléchargement en cache, ouverture dans l'éditeur par défaut, surveillance
  FSEvents, ré-upload à la sauvegarde. Détection de conflit par comparaison mtime + taille avant
  écriture, avec choix explicite (écraser / recharger / enregistrer une copie).

*Livrable : partie 3 de l'idée, terminée.*

### J4 — Différenciateurs

- `InputBroadcaster` : groupe de panes en écoute, indicateur visuel non ambigu (bandeau coloré sur
  chaque pane concerné), sortie du mode sur Échap.
- `DangerGuard` : motifs configurables (`rm -rf`, `drop `, `systemctl stop`, `mkfs`, `> /dev/sd`),
  déclenchés à la validation d'une ligne sur un hôte marqué production ; bordure et en-tête rouges en
  permanence pour ces hôtes. Confirmation systématique lorsqu'un broadcast touche un hôte production.
- `CommandPalette` (Cmd+K) : recherche floue unifiée sur hôtes, workspaces, dispositions, snippets.
- Snippets paramétrés : substitution de variables `{{nom}}` via une feuille, envoi vers un ou
  plusieurs panes.

*Livrable : périmètre v1 complet.*

### J5 — Tâches planifiées

Voir et modifier ce qui est planifié sur la machine d'un pane, sans quitter Termix ni retenir la
syntaxe de cron. Repose entièrement sur le canal de contrôle livré en J3.

Deux corrections apportées à l'intention initiale au moment du cadrage. **`/etc/crontab` est un
fichier, pas un dossier** : les dossiers sont `/etc/cron.d/` (vraies crontabs, 6 champs avec un champ
*user*) et `/etc/cron.{hourly,daily,weekly,monthly}/`, qui ne contiennent pas de cron du tout —
seulement des scripts lancés par `run-parts`, sans expression horaire. Les mélanger dans un arbre
promettrait une édition qu'on ne peut pas tenir, donc les dossiers `run-parts` sont hors périmètre.
Et ce n'est **pas un gestionnaire de cronjob mais de tâches planifiées** : sur une distribution
moderne, s'en tenir à cron afficherait « rien de planifié » devant une machine très occupée.

**Périmètre**

| Branche | Lecture | Écriture |
|---|---|---|
| Crontab de l'utilisateur | `crontab -l` | `crontab -` — atomique, validée par cron, recharge le démon |
| Crontab de root | `sudo -n crontab -u root -l` | `sudo -n crontab -u root -` |
| `/etc/crontab` et `/etc/cron.d/*` | `cat` / `ls` | `sudo -n tee` |
| Timers systemd **système** | `systemctl list-timers --all`, `systemctl cat` | `start`/`stop`/`enable`/`disable` seulement |

Les timers **utilisateur** (`systemctl --user`) sont hors périmètre, et l'UI le dit : depuis une
session ssh non interactive, sans `XDG_RUNTIME_DIR` correct ni *lingering*, on afficherait « aucun
timer » à quelqu'un qui en a — un mensonge silencieux, le pire des cas. Aucune écriture d'unité
systemd : ce serait deux fichiers root, un `daemon-reload` sur PID 1, et une unité mal formée peut
casser le boot. C'est une feature à part entière, pas un complément.

Le spool des autres comptes (`www-data`, comptes applicatifs) n'est pas énuméré — ça exige root pour
lister `/var/spool/cron/` et le gain ne justifie pas la branche. Root couvre le cas fréquent.

**Privilèges.** Sonde `sudo -n true` au moment de la détection. Sans ticket, tout le root-only passe
en lecture seule **visible et verrouillée**, avec le motif affiché — pas absent, pas silencieux :
« qu'est-ce qui tourne à 3 h du matin sur cette machine ? » est souvent la vraie question. Termix ne
manipule jamais de mot de passe sudo.

**Fidélité — édition chirurgicale à l'octet près.** `CrontabDocument` porte la plage d'octets de
chaque entrée dans le fichier d'origine ; `patch` ne remplace que cette plage. Commentaires, lignes
vides, ordre, indentation, `MAILTO`, `PATH`, `CRON_TZ`, fin de ligne finale : conservés. Même esprit
que la règle non négociable n°1 — `/etc/cron.d/logrotate` appartient à un paquet, pas à Termix.

**Écriture.** Directe, sans feuille de diff systématique, mais **relecture et comparaison de hachage
avant d'appliquer le patch**. Ce n'est pas un garde-fou optionnel du chirurgical, c'est sa
précondition de correction : des décalages périmés n'écrasent pas la version de l'autre, ils insèrent
des octets au milieu d'une autre ligne et produisent un fichier corrompu que personne n'a écrit — et
cron le lira dans la minute. Silencieux quand tout va bien, bloquant sinon. Sur un hôte marqué
production, une confirmation unique nomme la machine et le fichier, avec le diff.

**Annulation.** `cron-history.json` (`StoredDocument`, `schemaVersion`, test de migration) garde les
N dernières versions de chaque fichier écrit, plafonnées. Pas de copie côté serveur. Limite assumée
et dite dans l'UI : restaurer un fichier de `/etc/cron.d/` suppose que le ticket `sudo -n` soit
**encore** valide (≈ 15 min) et que Termix soit toujours ouvert.

**Détection et bouton.** Une sonde après l'ouverture d'une session distante, cachée par `hostID` :
`command -v crontab systemctl; sudo -n true; date +%z %Z` — présence de cron, présence de systemd,
ticket sudo, et le **fuseau de la machine distante** d'un coup. Un bouton `clock` dans l'en-tête du
pane (`paneButton` existant). Pas de canal ⇒ bouton **grisé** avec la raison en infobulle, jamais
absent en silence.

La cible est déduite de `PaneKind`, **jamais du contenu du pane** : un `ssh` tapé à la main dans un
pane local reste « local ». L'OSC 7 distant n'est pas acquis, un titre est falsifiable, et la pire
erreur possible de cette feature est d'éditer la crontab d'une machine en croyant éditer celle d'une
autre. L'infobulle nomme toujours la machine visée.

**Fenêtre dédiée, une par hôte**, ramenée au premier plan si déjà ouverte : trois panes sur le même
hôte partagent le même état d'édition, donc pas de conflit interne, et le terminal reste utilisable à
côté. Elle survit à la coupure de session — lecture seule, bandeau « données du HH:MM », saisie
conservée, réactivation à la reconnexion.

**Éditeur d'expression** : presets, cinq champs assistés, phrase en français réécrite en direct,
champ texte brut synchronisé dans les deux sens, et les **5 prochaines exécutions avec le fuseau
affiché en toutes lettres**. Sans le fuseau, « prochaine exécution : 03:15 » est un mensonge sur une
machine en UTC — le genre d'erreur qui fait rater une fenêtre de maintenance. `CRON_TZ` en tête de
fichier l'emporte sur le fuseau de la machine.

**Types purs et tests.** `CrontabDocument` et `CronExpression` rejoignent la liste des types purs
sans import SwiftUI ni AppKit. Analyse stricte Vixie/cronie (`*/5`, `1-30/2`, `MON`, `JAN`,
`@reboot`…`@hourly`), deux dialectes distincts (5 et 6 champs) choisis par le type de fichier et non
devinés, extensions Quartz (`L`, `W`, `#`, secondes) **refusées** — elles n'existent pas dans cron et
les accepter produirait une expression que le serveur ignorera silencieusement. Tolérant, jamais
fatal, comme l'analyse du `ssh_config` l'était : une ligne non comprise reste affichée telle quelle,
éditable en texte brut, jamais masquée ni réécrite, mais sans éditeur guidé.

Deux pièges à couvrir explicitement dans `CronExpressionTests` : quand *jour-du-mois* et
*jour-de-semaine* sont tous deux restreints, cron les combine par un **OU**, pas un ET ; et
`@reboot` n'a pas de prochaine exécution calculable — l'UI doit le dire, pas mentir. Pour
`CrontabDocumentTests`, le test qui compte est l'**identité de round-trip** sur un corpus réaliste.

*Livrable : gestion des tâches planifiées, locale et distante.*

### Améliorations — file transverse

Phase sans date, alimentée en continu par ce qu'on découvre en construisant les jalons. Rien ici
n'est bloquant pour le jalon en cours : ce sont des manques identifiés, assumés, et rangés là pour
ne pas être oubliés. Chaque entrée dit *ce qui manque* et *pourquoi ça n'a pas été fait sur le
moment*. On y pioche entre deux jalons, ou dès qu'une entrée devient bloquante pour la suite.

**Issues de J1**

- **`split` accepte de couper un pane déjà minuscule.** `GridEngine` raisonne en fractions et ne
  connaît ni points ni cellules de caractère — c'est délibéré, c'est ce qui le rend testable. Le
  refus doit donc venir de la vue, qui seule connaît la taille du conteneur : comparer la moitié de
  la cellule à `GridMetrics.minimumPane*` avant d'appeler `split`, et griser le bouton sinon.
- **Le lancement ouvre toujours un pane unique** au lieu de reprendre la dernière disposition.
  `LayoutStore` est en place, il manque la mémorisation de la disposition active (champ dans
  `preferences.json`) et sa restauration au `bootstrap`. Deviendra visible dès que J2 rendra les
  workspaces persistants — à traiter avant ou avec eux.
- **Les onglets natifs sont câblés mais pas exploités.** `tabbingIdentifier` est posé et vérifié,
  mais rien ne nomme les onglets ni ne les relie à un workspace. Se règle naturellement en J2, où
  « un workspace par onglet » prend son sens.
- **Aucun réglage d'apparence du terminal** : police, taille, thème de couleurs, taille du
  scrollback sont ceux de SwiftTerm par défaut. À reprendre avec `preferences.json` et l'écran de
  préférences prévu en `UI/`.
- **Perf : tout le décodage VT passe par le thread principal.** Mesuré sans conséquence en J1
  (~110 % d'un cœur au pire, latence d'interaction inchangée), mais le plafond est d'un cœur pour
  *tous* les panes réunis. À remesurer dès que les panes SSH ajouteront des entrées-sorties réseau
  au même thread ; si ça se dégrade, la parade est de limiter le taux de rafraîchissement des panes
  non focalisés, pas de déplacer le parsing.

## Risques et points de vigilance

1. **Auth SFTP (Citadel)** — le plus sérieux ; traité par le spike en tête de J3 avec trois replis.
2. **OSC 7 dans SwiftTerm** — spike en J0 ; parade par observation du flux PTY.
3. **Onglets natifs sous SwiftUI** — support partiel, prévoir de l'AppKit ; ne pas le découvrir en J2,
   valider le mécanisme sur une fenêtre nue dès J0 si le temps le permet.
4. ~~**Écriture dans `~/.ssh/config`**~~ — *risque supprimé le 2026-08-05 : Termix ne lit ni n'écrit
   plus ce fichier.* Le risque s'est déplacé sur l'**injection d'argument** dans la ligne de commande
   de `ssh` : une valeur de fiche commençant par `-` serait relue comme une option. Traité par
   `SSHCommandBuilder` (validation + `--` avant la destination) et ses tests.
5. **Performance de rendu** — SwiftTerm rend via CoreText ; mesurer dès J1 avec 8 panes et un
   `yes`/`cat` d'un gros fichier. Si insuffisant : limiter le taux de rafraîchissement des panes non
   focalisés.
6. **Broadcast + garde-fou** — l'interaction des deux est le scénario où une erreur coûte le plus
   cher ; à tester explicitement (broadcast d'un `rm -rf` sur un groupe contenant un hôte production).
7. **Socket de contrôle `ssh`** (J3) — quiconque atteint le socket ouvre une session sur l'hôte
   **sans authentification** : dossier en `0700`, sans exception. Un socket Unix est en outre plafonné
   à ~104 octets sur macOS et `%C` en consomme 64 : `~/.termix/cm/%C` tient pour un nom d'utilisateur
   court, avec repli sur `/tmp/.termix-<uid>/cm/%C` au-delà de ~100 octets. Enfin, le multiplexage
   partage une seule connexion TCP : si elle tombe, tout tombe ensemble. C'est un changement de
   comportement `ssh` que l'utilisateur n'a pas demandé — le premier repli est un interrupteur par
   hôte, pour les serveurs qui le supportent mal (`MaxSessions`, `ControlMaster no` côté serveur).
8. **Écriture dans `/etc/cron.d/`** (J5) — contrairement à `crontab -`, rien ne valide le fichier : un
   fichier mal formé est **silencieusement ignoré** par cron, sans message. Notre validation locale
   est le seul filet, et la comparaison de hachage avant patch est une précondition de correction,
   pas un confort.

## Vérification

**Tests unitaires** (`swift test` / Cmd+U) :
`GridEngineTests` — scission/fermeture/redimensionnement conservent les invariants, y compris sur des
grilles avec fusions de cellules ; propriétés vérifiées sur séquences d'opérations aléatoires.
`SSHConfigParserTests` — corpus incluant jokers, `Include`, `Match`, héritage.
`OSC7ParserTests` — séquences tronquées, encodage URL, chemins avec espaces et accents.
`DangerGuardTests` — motifs dangereux et faux positifs à ne pas déclencher.
`CrontabDocumentTests` — identité de round-trip sur un corpus réaliste (un `/etc/crontab` Debian, un
`/etc/cron.d/certbot`, une crontab utilisateur commentée) : parser puis re-rendre sans modification
doit redonner le fichier à l'octet près. Plus : patch d'une entrée au milieu du fichier, ligne
illisible préservée, `%` non échappé dans la commande, fichier sans fin de ligne finale, CRLF.
`CronExpressionTests` — chaque forme de champ, la règle **OU** entre jour-du-mois et jour-de-semaine,
les raccourcis, `@reboot` sans occurrence calculable, les transitions d'heure, les expressions
invalides à refuser.
`StoreMigrationTests` — chargement d'un `schemaVersion` antérieur.

**Scénarios manuels, un par jalon :**

- **J1** — créer une grille 2×2, fusionner deux cellules en une colonne pleine hauteur, déplacer les
  séparateurs, enregistrer la disposition, quitter, relancer, vérifier la vignette au survol et la
  restauration exacte.
- **J2** — ajouter un hôte depuis l'app et s'y connecter ; vérifier que `~/.ssh/config` n'a pas
  bougé d'un octet ; ouvrir un workspace de 3 hôtes ; couper le Wi-Fi 30 s, le rétablir, vérifier
  reconnexion et retour au bon cwd ; fermer le portable, rouvrir.
- **J3, canal seul, avant tout le reste** — ouvrir une session vers un hôte réel, vérifier la présence
  du socket, lancer une commande par le canal et constater qu'elle **n'apparaît pas** dans le
  scrollback du pane ni dans l'historique shell distant ; couper le réseau et vérifier que le canal
  renvoie `unavailable` au lieu d'ouvrir une connexion neuve — donc aucune demande de mot de passe,
  aucun clignotement de clé FIDO.
- **J3** — parcourir une arborescence distante, envoyer un dossier, glisser un fichier du Finder sur
  un pane SSH et vérifier qu'il atterrit dans le cwd affiché, éditer un fichier distant et le sauver
  deux fois, puis provoquer un conflit en modifiant le fichier côté serveur entre deux sauvegardes.
- **J4** — activer le broadcast sur 4 panes dont un production, taper une commande anodine puis une
  commande dangereuse et vérifier que la confirmation apparaît une seule fois et bloque bien l'envoi.
- **J5** — sur un hôte Debian réel : le bouton horloge apparaît, `/etc/cron.d/` liste les fichiers de
  paquets, les timers ont leur prochaine exécution. **Le test qui compte** : ajouter une tâche à la
  crontab utilisateur puis comparer avant/après avec `diff` — seule la ligne ajoutée doit apparaître,
  aucun commentaire déplacé, aucune ligne reformatée. Puis : modifier le fichier côté serveur pendant
  que la fenêtre est ouverte et appliquer depuis l'app (refus explicite, rien de corrompu) ; marquer
  l'hôte production et réappliquer (confirmation nommant hôte et fichier) ; couper le Wi-Fi 30 s
  pendant une saisie (bandeau, lecture seule, saisie conservée, réactivation au retour) ; ouvrir un
  hôte sans `sudo -n` (branches `/etc` et timers visibles, verrouillées, motif affiché) ; annuler
  depuis l'historique local. Non-régression : le multiplexage touchant toutes les sessions, rejouer
  le scénario J2 — `kill -9` du `ssh`, reconnexion, réveil du Mac — et vérifier que le socket est
  nettoyé et non réutilisé à tort.

**Contrôle de non-régression permanent** : l'app doit rester utilisable comme terminal local simple à
tout moment ; c'est le scénario de fumée à rejouer avant chaque commit de fin de jalon.
