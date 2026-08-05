# Termix

Plusieurs terminaux dans une grille malléable, gestion d'hôtes SSH autonome (sans rapport avec
`~/.ssh/config`), et navigateur SFTP avec édition distante.

Deux implémentations, à parité fonctionnelle et à parité de formats :

| Dossier | Plateforme | Stack | Instructions |
|---|---|---|---|
| `macos/` | macOS 26+ | Swift 6 / SwiftUI / SwiftTerm | `macos/CLAUDE.md` |
| `linux/` | Linux | C++20 / Qt6 / libvterm | `linux/CLAUDE.md` |

macOS est la version **principale** : une fonction y naît, Linux la rattrape. `specs/` est partagé.

## Documents de référence

| Fichier | Rôle |
|---|---|
| `specs/idee.md` | Intention d'origine. Ne pas modifier. |
| `specs/PLAN_INITIAL.md` | Architecture, modèle de données, jalons J0–J5. **Source de vérité du quoi et du pourquoi**, côté macOS. |
| `specs/progress.md` | Avancement macOS, journal des décisions. **À mettre à jour en fin de chaque tâche.** |
| `specs/PLAN_LINUX.md` | Port C++/Qt6 : décisions, correspondances macOS→Linux, jalons L0–L5. |
| `specs/progress-linux.md` | Avancement Linux, même discipline. |

Avant de commencer une tâche, lire la section du jalon concerné. Toute décision qui s'en écarte se
consigne dans le `progress` de la plateforme, avec sa raison.

## Le socle commun : `ssh`

**Tout ce qui touche à SSH passe par `/usr/bin/ssh`**, terminal comme SFTP, sur les deux
plateformes. Les sessions ouvrent un `ControlMaster` ; le SFTP se greffe dessus
(`ssh -s hôte sftp`) et Termix parle le protocole SFTP v3 lui-même (`SFTPWire`). Termix ne lit donc
aucune clé privée et ne manipule aucun secret : agent, clé matérielle, 2FA, `ProxyCommand` et
rebonds fonctionnent parce que c'est `ssh` qui s'en charge.

C'est ce qui rend le port faisable : la moitié du logiciel n'appelle aucune API système propriétaire.

## Modèle de données

JSON versionnés, un dossier unique par plateforme :

| Plateforme | Dossier |
|---|---|
| macOS | `~/Library/Application Support/Termix/` |
| Linux | `$XDG_CONFIG_HOME/termix/` (défaut `~/.config/termix/`) |

`layouts.json`, `workspaces.json`, `hosts.json`, `snippets.json`, `preferences.json`,
`cron-history.json`. Chacun porte un `schemaVersion`, écrit trié et indenté pour rester lisible et
diffable, remplacé atomiquement.

**Les deux implémentations lisent et écrivent exactement les mêmes fichiers** : le dossier doit
pouvoir être copié d'un Mac vers une machine Linux et revenir. Conséquences :

- Les dates sont en **ISO-8601**, jamais en nombre de secondes.
- Un champ ajouté d'un seul côté est **optionnel**, pour que l'autre puisse relire le fichier.
- Un `schemaVersion` supérieur à celui que la version connaît fait **refuser** la lecture, jamais
  réécrire par-dessus.
- Tout changement de schéma s'accompagne d'un test de migration **des deux côtés**.

## Règles non négociables

1. **`~/.ssh/config` n'est ni lu ni écrit.** Les hôtes de Termix sont un concept à part, rangé dans
   `hosts.json`. La connexion passe les options en clair sur la ligne de commande de `ssh`.
   Corollaire : toute valeur de fiche finissant dans cette ligne de commande est validée par
   `SSHCommandBuilder` — une valeur commençant par `-` serait relue par `ssh` comme une option.
2. **Termix ne manipule aucun secret.** Ni passphrase, ni mot de passe, ni clé privée — c'est `ssh`
   qui s'en charge. Rien de secret dans les JSON, les logs ou les messages d'erreur.
3. **Pas de bac à sable.** Ni entitlement `app-sandbox` sur macOS, ni Flatpak sur Linux : l'accès
   aux clés SSH, au socket ssh-agent et au `fork/exec` du PTY en dépend.
4. **Les invariants de grille sont vérifiés après chaque mutation.** Toute opération de `GridEngine`
   passe par `validate` en tests : pas de recouvrement, couverture totale, fractions sommant à 1.
5. **Pas de nouvelle dépendance** sans l'avoir justifiée dans le `progress` de la plateforme.
6. **Les types purs restent purs.** `GridEngine`, `GridGeometry`, `SSHCommandBuilder`, `SFTPWire`,
   `OSC7Parser`, `DangerGuard`, `TypedLine`, `SnippetTemplate`, `FuzzyMatch`, `CronExpression`,
   `CrontabDocument` et `ConfigArchive` n'importent aucune bibliothèque d'interface, sur aucune des
   deux plateformes.
   C'est ce qui les rend testables — ne pas y faire fuiter d'UI.
7. **Les deux suites de tests couvrent les mêmes cas** pour ces types purs. Un test ajouté d'un côté
   appelle son jumeau de l'autre ; l'écart signale une dérive.
8. Fais des commits réguliers pour avoir un vrai historique du code.

## Conventions

- **Nommage** : identifiants et API en **anglais** ; commentaires, documentation et messages
  d'interface en **français**. Les fichiers C++ reprennent le nom de leur homologue Swift
  (`GridEngine.hpp/.cpp` ↔ `GridEngine.swift`), pour que la correspondance reste mécanique.
- **Commentaires** : le strict nécessaire, et rien de plus. Un commentaire n'existe que pour un
  *pourquoi* qui ne se déduit pas du code, il tient sur **une ligne**, et il est rare. Pas de pavé
  de trois lignes au-dessus de chaque fonction, pas de paraphrase de la ligne suivante, pas de
  `// MARK:` décoratif, pas de commentaire qui redit le nom de l'identifiant. Le raisonnement long,
  les alternatives écartées et les pièges rencontrés vont dans le `progress` de la plateforme —
  c'est précisément à ça qu'il sert. Du code lisible sans commentaire vaut mieux qu'un commentaire
  qui explique du code illisible.
- **Erreurs** : typées, avec un message présentable à l'utilisateur. Jamais d'arrêt brutal sur un
  chemin atteignable.
- **Tests** : obligatoires pour les types purs de la règle 6. Pas de tests d'UI.

## Pièges communs aux deux plateformes

- **Le SFTP a besoin d'une session terminal ouverte vers l'hôte.** Il se greffe sur le socket de
  multiplexage ; sans maître vivant, il répond « aucune session ouverte » et n'ouvre **jamais** de
  connexion neuve — ça rejouerait la 2FA ou ferait clignoter une clé FIDO.
- **OSC 7** est la base du cwd distant (drag & drop, restauration à la reconnexion). L'émulateur
  employé doit donner accès aux OSC arbitraires ; à défaut, observer le flux PTY *en amont*.
- **Le socket de multiplexage doit tenir dans `sockaddr_un.sun_path`** — 104 octets sur macOS, 108
  sur Linux. D'où `~/.termix/cm/` et son repli `/tmp`, et une constante par plateforme.
- **Mesurer avec 8 panes actifs en sortie continue** avant d'empiler les fonctionnalités.
