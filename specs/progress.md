# Termix — Avancement

Suivi d'exécution de `PLAN_INITIAL.md`. À mettre à jour en fin de chaque tâche, pas en fin de jalon.

**Légende** : `[ ]` à faire · `[~]` en cours · `[x]` fait et vérifié · `[!]` bloqué (raison en note)

**État au 2026-08-06** — J0, J1, J2 terminés. **J3, J4, J5 et J6 : tous les items sont écrits**,
recettes d'interface non jouées. Le périmètre v1 est donc couvert en code, 302 tests au vert.
Prochaines actions, dans l'ordre : jouer la recette J3 sur PX1 (**le transport SFTP n'a été éprouvé
qu'en ligne de commande, pas encore depuis l'app**), puis la recette J4 (diffusion sur 4 panes dont
un production), puis J5 et J6.
Un jalon **J5 — Tâches planifiées** a été cadré et ajouté au plan le 2026-08-05 ; il repose
entièrement sur le canal de contrôle de J3. Un jalon **J6 — Catégories d'hôtes et échange de
configuration** a été ajouté le 2026-08-06 ; il ne dépend d'aucun autre.

---

## J0 — Amorçage

- [x] Projet Xcode SwiftUI, cible macOS 26, mode langage Swift 6
- [x] Arborescence de modules conforme à `CLAUDE.md`
- [x] Dépendances SPM : SwiftTerm 1.15.0, Citadel 0.12.1
- [x] Entitlements sans `app-sandbox` ; signature Developer ID ; script de notarisation
- [x] `.gitignore` complété (DerivedData, `.DS_Store`, `xcuserdata`)
- [x] **Spike OSC 7** — tranché : SwiftTerm gère l'OSC 7 nativement **et** expose les OSC
      arbitraires. Pas d'observation du flux PTY à prévoir. Détail dans le journal ci-dessous.
- [x] **Spike onglets natifs** — tranché : `tabbingIdentifier` + `tabbingMode` posés sur la
      `NSWindow` via un `NSViewRepresentable` fantôme. Vérifié à l'exécution (trois onglets
      fusionnés dans une seule fenêtre).

**Sortie attendue** : une fenêtre vide qui compile, se signe, et deux spikes tranchés. ✅

## J1 — Grille et terminaux locaux

- [x] `GridEngine` : `validate`, `split(cell:axis:)`, `close(cell:)`, `resize(track:delta:)`
- [x] `GridEngineTests` incluant des séquences d'opérations aléatoires vérifiant les invariants
- [x] `GridView` + `GridDividerView` : rendu, séparateurs déplaçables, focus clavier entre panes
- [x] `TerminalPaneView` sur `LocalProcessTerminalView` ; en-tête (titre, scinder, fermer)
- [x] Zoom pane (Cmd+Entrée)
- [x] Recherche scrollback (Cmd+F) — barre de recherche native de SwiftTerm
- [x] `JSONStore` + persistance des dispositions (`layouts.json`, `schemaVersion`)
- [x] Sidebar « Dispositions » + `LayoutThumbnail` (vignette au survol, dessinée, pas capturée)
- [x] **Mesure de perf** : 8 panes actifs, sortie continue — throttling jugé inutile, détail au journal

Manques identifiés en cours de route : rangés en phase **Améliorations**, plus bas.

**Sortie attendue** : app multi-terminaux locale utilisable au quotidien. ✅
**Scénario de recette** : grille 2×2 → fusion en colonne pleine hauteur → déplacement des
séparateurs → enregistrement → relance → vignette et restauration exactes. ✅ vérifié à l'exécution
(scission ×2, Cmd+S, quitter, relancer, clic sur la vignette → les trois panes reviennent).

## J2 — SSH, hôtes et workspaces

- [x] `SSHConfigParser` (Host/Match, jokers, Include, héritage) + tests sur corpus réaliste
- [x] `SSHConfigWriter` — écriture confinée à `~/.ssh/config.d/termix.conf`, sauvegarde horodatée
- [x] `HostStore` (fusion config + `hosts-meta.json`) ; sidebar « Hôtes » ; éditeur de fiche
- [x] `SSHSession` : `/usr/bin/ssh -tt <alias>` dans un PTY — vérifié sur un hôte réel
- [x] `OSC7Parser` + suivi du cwd par pane
- [x] Feuille d'installation du snippet shell distant
- [x] Reconnexion : détection de sortie, message en ligne, backoff exponentiel, abandon motivé
- [x] `cd` vers le dernier cwd connu à la reconnexion
- [x] Réveil du Mac (`NSWorkspace.didWakeNotification`)
- [x] `Workspace` (disposition + assignations) ; panes orphelins gérés proprement
- [x] Onglets natifs par workspace, nommés d'après lui
- [x] Reprise du dernier workspace au lancement *(remonté de la file Améliorations)*
- [x] Marquage production : drapeau, bordure et en-tête rouges. La confirmation vient en J4.

**Sortie attendue** : parties 1 et 2 de l'idée, terminées. ✅
**Scénario de recette** : hôte créé dans Termix utilisable via `ssh <alias>` **depuis Terminal.app** ;
workspace de 3 hôtes ; Wi-Fi coupé 30 s puis rétabli ; portable fermé puis rouvert.
**Vérifié à l'exécution** : les hôtes du `~/.ssh/config` réel s'affichent avec leur résolution
(user, hostname, port) ; clic sur un hôte → session `/usr/bin/ssh -tt` ouverte, focus au bon endroit,
commande exécutée à distance ; `kill -9` du ssh → message dans le scrollback et reconnexion 3 s plus
tard. **Reste à vérifier** : création d'un hôte depuis Termix puis `ssh <alias>` depuis Terminal.app
— seuls les tests en couvrent l'écriture pour l'instant, je n'ai pas voulu écrire dans le
`~/.ssh/config` réel sans ton accord.

## J3 — SFTP, transferts et édition distante

- [x] **Canal de contrôle** — `ControlMaster`/`ControlPath`/`ControlPersist` dans `SSHCommandBuilder`
      (+ mise à jour des tests d'ordre des arguments), `ControlChannel` (actor : `probe`, `run`,
      `write`), dossier de sockets en `0700` avec repli `/tmp` si le chemin dépasse ~100 octets.
      Plus : `ProcessRunner` (exécution hors shell), `ShellIntegration.atomicWriteCommand`, et une
      entrée « Tester le canal de contrôle » au menu contextuel d'un hôte.
      **Vérifié à l'exécution** : une session ouverte depuis Termix crée bien son socket dans
      `~/.termix/cm/` (dossier `0700`, socket `0600`, nom de 40 caractères — le `%C` annoncé).
      **Reste à vérifier** : jouer une commande par le canal pendant qu'une session est ouverte, et
      constater qu'elle n'apparaît ni dans le scrollback ni dans l'historique du shell distant.
- [x] **Spike Citadel** — vert sur OrbStack, **puis démenti sur un vrai serveur**. Citadel est
      abandonné : voir le journal. Le SFTP passe désormais par le sous-système ouvert sur le canal
      de contrôle, et Termix parle le protocole lui-même.
- [~] `Keychain` (passphrases, mots de passe) — **sans objet, supprimé** : Termix ne lit plus aucune
      clé privée et ne manipule plus aucun secret, `ssh` s'en charge. C'est mieux que ce que le plan
      demandait.
- [x] `SFTPWire` (type pur : protocole SFTP v3, 17 tests) + `SFTPTransport` (`ssh -s hôte sftp` sur
      le canal de contrôle) + `SFTPService` : list, read/write, mkdir, realpath, rename, remove,
      chmod. Clé d'hôte, rebonds, `ProxyCommand`, agent et 2FA : à la charge de `ssh`, comme pour
      le terminal.
- [x] `FileBrowserView` deux volets + `TransferQueue` (progression, annulation)
- [x] Drag & drop Finder → volet distant du navigateur **et** pane SSH : dépôt dans le cwd annoncé
      par l'OSC 7, repli sur une feuille de destination quand le pane ne l'annonce pas. Le résultat
      revient dans le scrollback du pane.
- [x] `RemoteEditSession` : cache local, surveillance, ré-envoi, conflit mtime + taille avec trois
      issues explicites (écraser / recharger / copie). **Écart** : sources vnode plutôt que FSEvents,
      voir le journal.

**Sortie attendue** : partie 3 de l'idée, terminée — code écrit, recette non jouée.
**Scénario de recette** : navigation distante, envoi d'un dossier, drop Finder dans le cwd affiché,
double sauvegarde d'un fichier distant, puis conflit provoqué côté serveur. **À jouer.**

## J4 — Différenciateurs

- [x] `InputBroadcaster` (groupe d'écoute, bandeau orange sur chaque pane concerné, bouton antenne
      dans l'en-tête, sortie sur Échap). Interception dans `TermixTerminalView.send(source:data:)`,
      seul point de passage de tout ce qui va vers le processus.
- [x] `TypedLine` (type pur, 12 tests) : reconstitution de la ligne tapée, collages multi-lignes
      compris. Vidée dès qu'une séquence d'échappement passe — voir le journal.
- [x] `DangerGuard` (type pur, 16 tests dont un lot de faux positifs) : neuf motifs livrés,
      configurables dans les réglages (`preferences.json`, schéma 1, test de migration), essayables
      sur une ligne de commande avant enregistrement.
- [x] Marquage production : bordure et en-tête rouges (livrés en J2), confirmation nommant les
      machines avant l'exécution, et confirmation à l'ouverture d'un groupe d'écoute contenant un
      hôte production.
- [x] `CommandPalette` (Cmd+K) : hôtes, workspaces, dispositions, snippets dans une seule liste,
      classés par `FuzzyMatch` (type pur, 8 tests). **Vérifié à l'exécution** (capture d'écran :
      liste complète, badge PROD, filtrage à la frappe).
- [x] Snippets paramétrés `{{variable}}` (`SnippetTemplate`, type pur, 12 tests), `snippets.json`,
      section dans la barre latérale, feuille d'envoi montrant la commande finale et le nombre de
      panes visés — pane focalisé, groupe d'écoute, ou tous les panes.

**Sortie attendue** : périmètre v1 complet. ✅ code écrit, recette non jouée.
**Scénario de recette** : broadcast sur 4 panes dont un production, commande anodine puis dangereuse —
la confirmation apparaît une seule fois et bloque l'envoi. **À jouer.**

## J5 — Tâches planifiées

*Ajouté au plan le 2026-08-05. Dépend du canal de contrôle livré en J3.*

- [x] `CrontabDocument` (type pur) : analyse Vixie/cronie, dialectes utilisateur et système, plages
      d'octets et `patch` chirurgical, condensé SHA-256 identique à `sha256sum`
- [x] `CrontabDocumentTests` (25) : identité de round-trip sur corpus réaliste (`/etc/crontab`
      Debian, `/etc/cron.d/certbot`, crontab utilisateur commentée), patch au milieu, ligne
      illisible préservée, `%` non échappé, absence de fin de ligne finale, CRLF
- [x] `CronExpression` (type pur) : validation, phrase en français, `next(after:in:count:)`
- [x] `CronExpressionTests` (25) : formes de champs, règle **OU** jour/jour-semaine, `@reboot` sans
      occurrence, transitions d'heure aller et retour, expressions invalides, extensions Quartz
- [x] Sonde de capacités par hôte (cron, systemd, `sudo -n`, fuseau distant) en une commande,
      mémorisée par service
- [x] Bouton `clock` dans l'en-tête de pane : actif sur un pane d'hôte Termix, grisé avec motif
      ailleurs ; cible issue de `PaneKind`, infobulle nommant la machine
- [x] Fenêtre par hôte : branches à gauche, contenu à droite, bandeau daté et lecture seule quand la
      session est tombée
- [x] Lecture des cinq branches avec verrouillage **visible** quand `sudo -n` échoue, et signalement
      des fichiers de `/etc/cron.d` qu'un nom interdit fait ignorer par cron
- [x] Écriture : `crontab -`, `sudo -n crontab -u root -`, écriture atomique sous `sudo -n` pour les
      fichiers, relecture de hachage avant patch, confirmation sur hôte production
- [x] Actions systemd `start`/`stop`/`enable`/`disable` (pas d'écriture d'unité)
- [x] `cron-history.json` (`StoredDocument`, `schemaVersion`, 5 tests dont la migration) +
      restauration depuis la fenêtre
- [x] Éditeur d'expression : presets, phrase en français, texte brut, 5 prochaines exécutions avec
      fuseau en toutes lettres
- [x] Mention explicite dans l'UI que les timers `systemctl --user` et les dossiers `run-parts` ne
      sont pas listés
- [ ] **Reste** : `CRON_TZ` du fichier n'est pas encore prioritaire sur le fuseau de la machine —
      la sonde donne le fuseau, la ligne `CRON_TZ` est lue et affichée mais n'entre pas dans le
      calcul des prochaines exécutions. Les champs assistés de l'éditeur (cinq champs guidés) sont
      remplacés par presets + texte brut validé.

**Sortie attendue** : gestion des tâches planifiées, locale et distante. Code écrit, recette non
jouée — **rien n'a encore été lu ni écrit sur une vraie machine depuis l'app**.
**Scénario de recette** : voir J5 dans `PLAN_INITIAL.md` — le test qui compte est le `diff`
avant/après montrant *uniquement* la ligne ajoutée.

### J2

- **2026-08-05 — Écart majeur au plan, décidé par Arthur : les hôtes de Termix n'ont plus rien à
  voir avec `ssh_config`.** Le plan faisait de `~/.ssh/config` la source de vérité, lue et écrite.
  Arthur a tranché l'inverse : deux concepts dissociés, chacun chez soi. Termix ne lit ni n'écrit
  plus ce fichier, ses hôtes vivent dans `hosts.json` (Application Support), et la connexion passe
  toutes les options en clair sur la ligne de commande de `ssh`.
  **Ce qu'on y gagne** : aucun risque d'abîmer un fichier critique de l'utilisateur, un modèle
  d'hôte qu'on maîtrise de bout en bout (rebond par référence plutôt que par nom, métadonnées et
  connexion au même endroit), et plus de sémantique OpenSSH à répliquer fidèlement.
  **Ce qu'on y perd, assumé** : un hôte créé dans Termix n'existe qu'ici. `ssh mon-hôte` depuis
  Terminal.app ne le connaît pas — le scénario de recette J2 est révisé en conséquence.
  `SSHConfigParser` (39 tests) et `SSHConfigWriter` (14 tests) sont supprimés du périmètre ; le code
  reste dans l'historique git (`ae1c4a3`, `759697b`) si le besoin revient.
- **2026-08-05 — Le risque s'est déplacé vers l'injection d'argument.** Termix n'utilise aucun
  shell — `ssh` est exécuté directement — donc pas d'injection de commande possible. Le vrai danger
  est qu'une valeur de fiche commençant par `-` soit relue par `ssh` comme une option : un
  `hostName` valant `-oProxyCommand=…` suffirait. `SSHCommandBuilder` refuse tiret initial, espaces
  et caractères de contrôle sur l'adresse et l'utilisateur, et ferme l'analyse d'options par `--`
  avant la destination. Tests dédiés.
- **2026-08-05 — Clé et options `-o` acceptent les espaces, contrairement à l'adresse.** Première
  version : la validation refusait les espaces partout. Un hôte réel l'a démentie — OrbStack se
  joint par un `ProxyCommand` dont le chemin contient une espace. Or `-i` et `-o` consomment leur
  argument entier, il n'y a ni shell ni redécoupage : les espaces y sont sans danger et légitimes.
  Seule la destination, où `ssh` pourrait relire une valeur comme un drapeau, garde la règle stricte.
- **2026-08-05 — `-F /dev/null` n'est pas passé, délibérément.** Les hôtes sont dissociés du
  `ssh_config`, mais les réglages globaux de l'utilisateur (agent, chiffrements, keepalive) doivent
  continuer de s'appliquer comme pour n'importe quel `ssh`. Les options de Termix sont sur la ligne
  de commande, donc elles l'emportent de toute façon.
- **2026-08-05 — Abandon après cinq tentatives quand la connexion n'a jamais abouti.** Constaté à
  l'écran sur une fiche fausse : le backoff bouclait indéfiniment, chaque erreur de `ssh` chassant la
  précédente. Une coupure réseau mérite qu'on insiste, une fiche fausse non. Au-delà de cinq essais
  sans qu'aucune session n'ait tenu 20 s, Termix s'arrête et laisse le bouton « Reconnecter
  maintenant ».

- **2026-08-05 — La fiche d'hôte est repartie de « un serveur », pas de « une entrée ssh_config ».**
  Arthur, en la voyant : « pourquoi il y a autant de champs ? ». Il avait raison, et un vrai bug se
  cachait derrière : `LabeledContent("Nom") { TextField("Serveur web", …) }` produit **deux**
  libellés — celui du `LabeledContent` puis celui du `TextField` —, d'où une colonne de valeurs
  fantômes. Corrigé par `TextField("Nom", text:, prompt:)`, qui met le second en texte indicatif.
  Sur le fond : quatre champs visibles (nom, adresse, utilisateur, port), production juste après, et
  clé / rebond / options `-o` / note repliés dans « Réglages avancés » — dépliés d'office si l'hôte
  en contient déjà, et dépliés aussi quand la validation échoue dessus.
- **2026-08-05 — La disposition est copiée dans le workspace, pas référencée.** Le plan prévoyait un
  `layoutID`. Un workspace dont la disposition aurait été supprimée serait pourtant irréparable :
  ses affectations pointent sur des identifiants de cellules qui n'existeraient plus nulle part. Le
  niveau « disposition réutilisable » garde son intérêt à la création, pas après.
- **2026-08-05 — `Cmd+N` ne pouvait plus créer d'onglet.** Passer de `WindowGroup` à
  `WindowGroup(for: UUID.self)` — nécessaire pour ouvrir un workspace précis dans un onglet — a
  cassé `newWindowForTab`, que plus personne n'implémente dans la chaîne de réponse. Remplacé par
  `openWindow(value: UUID())` : un identifiant neuf ne correspond à aucun workspace, la fenêtre
  s'ouvre donc vide, et le `tabbingIdentifier` la regroupe comme avant.
- **2026-08-05 — Le workspace se restaurait avant les hôtes.** Trouvé au premier lancement réel :
  tous les panes distants s'affichaient « hôte introuvable » alors que les serveurs existaient — le
  magasin d'hôtes n'était simplement pas encore lu. Les trois magasins sont désormais attendus avant
  toute décision, et leur `load()` est idempotent puisque chaque fenêtre l'appelle. Au passage,
  l'erreur affichée disait « l'hôte de rebond n'existe plus » pour un hôte absent : cas d'erreur
  distinct ajouté.
- **2026-08-05 — Le `cd` de reprise voyage dans la commande `ssh`, pas dans le terminal.** Le taper
  après coup risquerait de l'envoyer dans une invite de mot de passe. Il part donc en dernier
  argument de `ssh`, ce qui est atomique — mais devient du coup une **surface d'injection shell**.
  `ShellIntegration.singleQuoted` enferme le chemin entre apostrophes simples, en refermant et
  rouvrant autour de chaque apostrophe du contenu. Les tests ne comptent pas les apostrophes (un
  `'\''` en consomme une hors citation, le total peut légitimement être impair) : ils font évaluer
  la citation par un vrai `/bin/sh` et vérifient qu'il restitue le chemin à l'identique, y compris
  pour `/tmp/x'; rm -rf / #`.
- **2026-08-05 — Termix n'installe rien tout seul sur un serveur.** La feuille d'intégration montre
  le snippet, permet de le copier, et **insère la commande d'installation dans le pane sans la
  valider**. L'utilisateur la lit et appuie sur Entrée s'il veut. Modifier le `.zshrc` d'une machine
  qu'on administre sans le lui montrer serait le même défaut que réécrire son `ssh_config`.

#### Avant l'écart (conservé pour mémoire)

- **2026-08-04 — L'analyse du `ssh_config` est tolérante, jamais fatale.** Une ligne exotique
  produit un diagnostic et l'analyse continue. Refuser un fichier entier cacherait à l'utilisateur
  les quarante hôtes parfaitement lisibles qu'il contient. C'est d'autant plus défendable que la
  connexion passe par `/usr/bin/ssh`, qui fait sa propre résolution : la nôtre est **informative**,
  elle n'a pas à être exacte au bit près, seulement honnête sur ce qu'elle ne sait pas.
- **2026-08-04 — Les blocs `Match exec` sont écartés, pas évalués.** Afficher une fiche d'hôte ne
  justifie pas d'exécuter une commande arbitraire. Idem pour `canonical`, `final`, `tagged` et
  `localnetwork`, qu'on ne peut pas trancher sans refaire la résolution complète d'OpenSSH.
  `ResolvedSSHHost.isComplete` passe à faux et liste les blocs sautés, pour que l'interface puisse
  le dire au lieu de mentir.
- **2026-08-04 — Le mot-clé se coupe sur `=`, pas les arguments.** `readconf.c` distingue
  `strdelim` (mot-clé, coupé sur espaces, guillemets et `=`) de `strdelimw` (arguments, coupés sur
  espaces et guillemets seulement). Couper naïvement sur tous les `=` casserait `SetEnv FOO=bar`.
- **2026-08-04 — Écart assumé sur les commentaires de fin de ligne.** OpenSSH ne traite `#` comme
  commentaire qu'en tête de ligne ; `Port 22 # perso` lui ferait voir deux arguments. Termix coupe
  au `#` dès qu'il commence un mot. Trop répandu pour être traité autrement, et sans conséquence
  puisque la résolution est informative.
- **2026-08-04 — Le fichier généré se termine par un `Host *` vide, et ce n'est pas cosmétique.**
  OpenSSH déplie `Include` sur place et **laisse le bloc courant ouvert** au retour dans le fichier
  appelant — vérifié par le test `includeLeaksCurrentBlock`. Comme la ligne `Include` de Termix est
  posée en tête de `~/.ssh/config`, tout ce que l'utilisateur écrit juste en dessous (ses réglages
  globaux, typiquement) serait silencieusement rattaché au dernier `Host` du fichier de Termix. Un
  `Host *` sans option en fin de fichier généré rétablit un contexte qui s'applique à tous les
  hôtes, donc équivalent à un préambule. Piège trouvé en écrivant le writer, couvert par le test
  `globalContextGuardWorks`.
- **2026-08-04 — Validation stricte des alias et des valeurs écrites.** Un saut de ligne dans un
  champ de l'éditeur d'hôte transformerait une valeur en directive (`HostName 10.0.0.1\n
  ProxyCommand …`). Sont refusés : sauts de ligne et NUL dans toute valeur, espaces, guillemets,
  `#`, `=`, jokers et `!` dans un alias, et les mots-clés `Include`, `Host` et `Match` en option
  libre. Le rendu est un type pur séparé de l'écriture disque, précisément pour que ces refus
  soient éprouvables sans toucher un fichier.
- **2026-08-05 — Trois bugs trouvés en essayant vraiment d'ouvrir un hôte**, tous invisibles en
  tests unitaires et tous corrigés :
  1. **SwiftUI ne remplaçait pas la `NSView` du terminal.** `NSViewRepresentable` au même endroit de
     l'arbre ⇒ SwiftUI appelle `updateNSView` au lieu de `makeNSView`. La vue de l'ancienne session
     restait affichée, morte, pendant que la nouvelle écrivait dans le vide. Symptôme trompeur : le
     pane montrait un prompt mais n'acceptait plus une frappe. Corrigé par `.id(session.id)`.
  2. **`SessionManager.start` réutilisait une session terminée** (`state != .idle` au lieu de
     `state == .running`), donc recliquer sur un hôte dont la connexion était tombée ne faisait rien.
  3. **La mort de la session remplacée programmait une reconnexion pour celle qui la remplaçait.**
     `terminate()` est asynchrone : sa sortie arrive quand la cellule pointe déjà sur la nouvelle
     session. `onExit` vérifie désormais l'identité avant d'agir.
- **2026-08-05 — La prise de focus doit être différée, et mémorisée.** SwiftUI n'insère la `NSView`
  qu'au cycle de mise à jour suivant : `makeFirstResponder` appelé depuis l'action qui crée la
  session tombe toujours sur une vue sans fenêtre. `TerminalSession.focus()` mémorise la demande et
  l'honore depuis `viewDidMoveToWindow`. En complément, `mouseDown` réclame explicitement le premier
  répondant : AppKit ne le donne pas sur un simple clic, et le pane se contentait de s'allumer
  pendant que les frappes partaient ailleurs.
- **2026-08-05 — Les messages de Termix passent par le flux du terminal, pas par une bannière.**
  « Connexion perdue », « Reconnexion à … » sont écrits en gris dans le scrollback. Ils restent
  ainsi à leur place chronologique, remontables, et ne masquent aucune ligne de sortie.
- **2026-08-04 — Pas de JSON pour les données de connexion.** `termix.conf` **est** le stockage :
  `ManagedHost` se relit en reparsant le fichier. Dupliquer hostname, user, port et clés dans un
  JSON garantirait une divergence le jour où l'utilisateur éditerait le fichier à la main — ce qu'on
  veut explicitement lui laisser faire.

## J6 — Catégories d'hôtes et échange de configuration

*Ajouté au plan le 2026-08-06. Ne dépend d'aucun jalon antérieur.*

- [x] `TermixHost.category` facultative, `HostsDocument.currentSchemaVersion` porté à 3
- [x] `HostStore` : `categories` dérivée (dédupliquée, triée), `hosts(in:)`, `setCategory`,
      `rename(category:to:)`, `clearCategory` ; normalisation de la saisie à l'entrée du store, si
      bien qu'une catégorie faite de blancs n'existe jamais
- [x] Barre latérale en sous-groupes repliables, repli persisté via `collapsedSidebarSections` sous
      l'identifiant `hosts:<nom>` — aucun schéma touché, le champ était déjà un `[String]?` libre.
      Sans aucune catégorie, la section reste exactement ce qu'elle était : ni sous-en-tête, ni
      indentation
- [x] Saisie dans `HostEditor` (champ + menu des catégories existantes) et sous-menu « Catégorie »
      du menu contextuel ; le filtre de la barre latérale et la palette cherchent aussi la catégorie
- [x] Menus « Se connecter à… » et « Réassigner à… » groupés par catégorie dès qu'il en existe une
- [x] Onglet « Catégories » des Préférences : renommer, dissoudre (aucune fiche supprimée)
- [x] `ConfigArchive` (type pur) : six documents dans un JSON, chacun avec son propre
      `schemaVersion`, sections facultatives, refus global sur schéma trop récent
- [x] `ConfigTransfer` : charge les six magasins avant de photographier — `CronHistoryStore` n'est
      lu que par la fenêtre du planificateur, un export sans elle serait parti avec un historique vide
- [x] `snapshot()` / `adopt(_:)` sur les six magasins
- [x] Menu Fichier (« Exporter la configuration… », « Importer une configuration… ») **et** onglet
      « Données » des Préférences, avec le chemin du dossier et « Révéler dans le Finder »
- [x] Feuille de résumé avant application : Fusionner / Remplacer, comptes par document, et en
      remplacement le nombre de panes ouverts qui perdront leur fiche d'hôte
- [x] Tests : `JSONStoreTests` (+3 : format v2 figé, migration v2→v3, aller-retour de la catégorie),
      `HostStoreTests` (6, nouveau), `ConfigArchiveTests` (14, nouveau)

**Vérifié** : `xcodebuild test` → **302 tests au vert** (279 auparavant).
**Sortie attendue** : hôtes rangeables par entreprise ou par projet, et configuration transportable
d'une machine à l'autre en un fichier. Code écrit et testé, recette d'interface non jouée.

## Améliorations — file transverse

Alimentée en continu, sans date. Rien ici n'est bloquant pour le jalon en cours. Détail et
justification de chaque entrée dans `PLAN_INITIAL.md`, section « Améliorations ».

**Issues de J1**

- [ ] `split` doit refuser de couper un pane déjà sous `GridMetrics.minimumPane*` (côté vue, pas
      côté `GridEngine`, qui ne connaît pas les points) ; griser le bouton en conséquence
- [ ] Restaurer la dernière disposition au lancement — mémoriser la disposition active dans
      `preferences.json`. *À traiter avant ou avec les workspaces de J2.*
- [ ] Nommer les onglets natifs et les relier à un workspace *(se règle naturellement en J2)*
- [ ] Réglages d'apparence du terminal : police, taille, thème, scrollback → `preferences.json`
- [ ] Remesurer la perf une fois les panes SSH en place — le décodage VT de tous les panes tient
      sur le seul thread principal

---

## Reporté après la v1

- Option « coucher sous tmux » par hôte (vraie persistance des processus distants)
- Intégration tmux control-mode (panes distants promus en panes natifs)
- Sync iCloud des hôtes et workspaces
- Monitoring d'hôte (charge, uptime, latence)
- Journalisation de session, historique de commandes global searchable
- FTPS, si un besoin réel apparaît

---

## Journal des décisions

Consigner ici tout écart à `PLAN_INITIAL.md`, avec sa raison. Format : date, décision, pourquoi.

- **2026-08-04** — Décisions initiales arrêtées lors de la phase de conception : SwiftTerm, sessions
  via `/usr/bin/ssh`, SFTP via Citadel, hors sandbox, grille type CSS Grid, `~/.ssh/config` comme
  source de vérité, JSON versionnés, OSC 7, reconnexion sans tmux, macOS 26+.
  Détail et alternatives écartées dans `PLAN_INITIAL.md`.
- **2026-08-04** — FTP simple abandonné au profit de SFTP seul (non chiffré, refusé par la plupart
  des hébergeurs, et partage l'auth SSH déjà nécessaire). Écart assumé vis-à-vis de `idee.md`.
- **2026-08-04** — « Utiliser le terminal macOS » réinterprété en PTY vers `$SHELL` : Terminal.app
  n'expose aucune API d'embarquement. Résultat fonctionnellement équivalent.

### J0

- **2026-08-04 — Spike OSC 7 : résolu, sans parade nécessaire.** SwiftTerm 1.15.0 traite l'OSC 7
  nativement (`Terminal.oscSetCurrentDirectory` → `hostCurrentDirectory` +
  `TerminalViewDelegate.hostCurrentDirectoryUpdate(source:directory:)`) et expose en plus
  `Terminal.registerOscHandler(code:handler:)` pour n'importe quel OSC. L'observation du flux PTY en
  amont du terminal, prévue en repli, est abandonnée : inutile.
  *Attention* : la lib ignore l'OSC 7 si `TerminalDelegate.isProcessTrusted` renvoie `false`.
  `TerminalView` (macOS) renvoie `true`, donc rien à faire — mais ne pas le surcharger à l'aveugle.
  La charge utile est transmise brute : le décodage `file://hôte/chemin` reste à notre charge, d'où
  `OSC7Parser` livré dès maintenant avec ses tests.
- **2026-08-04 — Spike onglets natifs : résolu par AppKit, comme anticipé.** SwiftUI n'expose pas
  `tabbingIdentifier`. `WindowConfigurator` (`NSViewRepresentable` sans rendu) attrape la `NSWindow`
  dans `viewDidMoveToWindow` et pose `allowsAutomaticWindowTabbing`, `tabbingIdentifier` et
  `tabbingMode = .preferred`. Vérifié à l'exécution : trois Cmd+N donnent trois onglets dans une
  seule fenêtre. `viewDidMoveToWindow` plutôt que `NSApp.windows` : ce dernier renvoie la mauvaise
  fenêtre dès qu'il y en a plusieurs.
- **2026-08-04 — `xcodebuild -downloadComponent MetalToolchain` est un prérequis.** SwiftTerm 1.15
  embarque un shader Metal (`Sources/SwiftTerm/Apple/Metal/Shaders.metal`) ; sans la Metal Toolchain
  (~690 Mo, absente d'Xcode 26.6 par défaut) la compilation échoue avec `cannot execute tool 'metal'`.
  Noté dans `CLAUDE.md`. Alternative écartée : rétrograder SwiftTerm sous 1.15 pour éviter Metal —
  on perdrait des correctifs pour économiser un téléchargement unique.
- **2026-08-04 — Signature : `CODE_SIGN_IDENTITY = "-"` dans le projet.** Le certificat Developer ID
  n'est pas dans le dépôt et Xcode désactive de lui-même le hardened runtime en signature ad hoc.
  `scripts/notarize.sh` surcharge l'identité et l'équipe au moment d'archiver ; c'est le seul chemin
  qui produit un binaire distribuable.
- **2026-08-04 — Fichier d'entitlements hors du groupe synchronisé.** Le projet utilise les
  `PBXFileSystemSynchronizedRootGroup` d'Xcode 16+ (tout fichier déposé dans `Termix/` entre
  automatiquement dans la cible). `Termix.entitlements` vit donc dans `Config/`, pour ne pas risquer
  d'être embarqué comme ressource dans le bundle.

### J1

- **2026-08-04 — L'algorithme de scission de `PLAN_INITIAL.md` était incomplet.** L'étape 3 ne
  traitait que les cellules *traversant* le point d'insertion (`col < b < col+colSpan`). Il faut y
  ajouter celles qui s'y **terminent** (`col + colSpan == b`), sauf la cellule coupée elle-même.
  Contre-exemple : sur une grille 2×2, scinder la cellule haut-gauche insère une colonne que
  personne ne couvre sur la ligne du bas — la grille perd sa couverture totale et la cellule
  bas-gauche rétrécit sans raison. Avec le correctif, la largeur des cellules non coupées est
  exactement conservée (moitié réduite + moitié insérée). Régression couverte par le test
  « Scinder une cellule d'une grille 2×2 ne déplace aucune autre cellule ».
- **2026-08-04 — Invariant ajouté : pas de frontière de piste inutilisée.** Pour toute frontière
  interne `i`, il doit exister une cellule dont `col == i` (resp. `row == i`) ; sinon la frontière
  est invisible et deux dispositions identiques à l'écran auraient deux représentations. C'est ce
  qui donne son sens à la fusion de pistes après fermeture (`GridEngine.canonicalized`).
- **2026-08-04 — L'écrêtage de `resize` ne peut pas se limiter aux cellules.** Trouvé par le test de
  propriété sur séquences aléatoires : une piste partagée par une cellule qui la déborde peut passer
  sous zéro bien avant que la cellule n'atteigne sa taille minimale. `resize` borne désormais aussi
  les deux pistes déplacées. Zéro est en outre ramené dans l'intervalle admissible, pour qu'une
  cellule déjà trop petite ne puisse pas rétrécir davantage sans être redimensionnée d'office.
- **2026-08-04 — `minimumExtent` est une fraction, passée par l'appelant.** `GridEngine` reste pur :
  il ne connaît ni points ni cellules de caractère. C'est la vue qui traduit « ≈ 20 colonnes /
  4 lignes » en fraction de la surface disponible.
- **2026-08-04 — Le cwd local est lu dans le noyau, pas par OSC 7.** macOS embarque bien une
  intégration shell qui émet l'OSC 7 (`/etc/zshrc_Apple_Terminal`, ligne 38), mais `/etc/zshrc` ne
  la charge que depuis `/etc/zshrc_$TERM_PROGRAM` — donc uniquement sous Terminal.app. Trois options
  étaient possibles : mentir sur `TERM_PROGRAM` (casse les scripts qui s'en servent, et active au
  passage la sauvegarde de session d'Apple), livrer un snippet d'intégration à installer (prévu en
  J2 pour les hôtes distants, mais lourd pour du local), ou interroger le noyau. Retenu :
  `proc_pidinfo(PROC_PIDVNODEPATHINFO)` sur le pid du shell, exposé par `LocalProcess.shellPid`.
  Exact, immédiat, indépendant du shell. `OSC7Parser` reste écrit et testé : il sert en J2, où le
  noyau ne peut rien dire d'un répertoire distant. Effet de bord utile : un pane scindé hérite du
  répertoire de son parent.
- **2026-08-04 — Le focus se détecte sur `mouseDown`, pas sur `becomeFirstResponder`.** SwiftTerm
  déclare `becomeFirstResponder` en `public override` et non `open` : impossible à intercepter
  depuis une sous-classe hors module. `mouseDown` est `open override`, et c'est de toute façon le
  seul chemin par lequel le focus change sans que l'app en soit déjà l'origine. `focusedCell` reste
  la source de vérité et pousse le premier répondant, plutôt que d'entretenir une synchro à double
  sens.
- **2026-08-04 — `focusedSceneValue` exige une valeur stable.** Première version de
  `LayoutSaveRequest` : un `let id = UUID()` reconstruit à chaque passe de `body`. Résultat, chaque
  rendu faisait voir un changement à `focusedSceneValue`, qui redéclenchait `body` — boucle infinie,
  fenêtre qui disparaît sans rapport de plantage. L'égalité est désormais toujours vraie : ce qui
  compte est la fermeture, et elle vise toujours la fenêtre focalisée.
- **2026-08-04 — Mesure de perf : pas de throttling en J1.** Mac17,8 (18 cœurs), build Release,
  8 panes.
  · Au repos : **0 %** de CPU, quel que soit le nombre de panes.
  · Sous `yes` en continu : **~110 % d'un cœur** (≈ 6 % de la machine), et ce plafond ne bouge pas
    quand plusieurs panes produisent — tout le décodage passe par le thread principal, donc le coût
    est borné par un cœur au total, pas par pane.
  · Latence d'interaction identique en charge et au repos : **0,12 s**.
  · Retour à 0 % immédiat dès l'arrêt de la sortie.
  · Point chaud (`sample`) : `EscapeSequenceParser.parse` appelé par `LocalProcess.drainReceivedData`,
    qui implémente déjà sa propre contre-pression sur la file principale.
  Conclusion : rien à throttler pour l'instant. À revérifier en J2, quand les panes SSH ajouteront
  des entrées-sorties réseau au même thread principal.
- **2026-08-04 — Deux manques identifiés, non bloquants pour J1.** (a) `split` accepte de couper un
  pane déjà minuscule : `GridEngine` ne connaît pas les dimensions en points, donc c'est à la vue de
  refuser la scission sous `GridMetrics.minimumPane*`. (b) Le lancement ouvre toujours un pane unique
  au lieu de restaurer la dernière disposition ; l'infrastructure est là (`LayoutStore`), il manque
  la mémorisation de la disposition active. Les deux sont notés dans la liste J1.

### J3

- **2026-08-05 — « Aucun repli sur une connexion neuve » ne repose pas sur une intention, mais sur
  `ssh` lui-même.** Le canal pose `ProxyCommand=/usr/bin/false` en plus de `ControlMaster=no` et
  `BatchMode=yes`. Si le maître est là, `ssh` passe par le socket et n'évalue jamais ce
  `ProxyCommand` ; s'il n'est pas là, la voie de secours échoue instantanément, sans réseau et sans
  authentification. Vérifié en ligne de commande sur une adresse non routable : **18 ms, code 255**,
  là où la même commande sans ce garde-fou attendrait le `ConnectTimeout`. Sans lui, un simple clic
  dans l'app pourrait rejouer une 2FA ou faire clignoter une clé FIDO.
- **2026-08-05 — Le code 255 se désambiguïse par une seconde sonde, pas en lisant `stderr`.** 255
  est le code de `ssh` lui-même : maître disparu, ou transport tombé en cours de route. `run`
  rejoue donc un `-O check` et ne répond `unavailable` que si le multiplexeur confirme. Analyser le
  texte d'erreur reviendrait à traiter `stderr` comme une interface, ce qu'il n'est pas.
- **2026-08-05 — Les options de la fiche passent avant celles du multiplexage, et ça donne
  l'interrupteur par hôte gratuitement.** `ssh` retient la *première* valeur obtenue pour une
  option : un `ControlMaster=no` écrit dans « Réglages avancés » l'emporte donc sur le nôtre. Le
  premier repli prévu au plan pour un serveur qui supporte mal le multiplexage (`MaxSessions`,
  `ControlMaster no` côté serveur) existe donc déjà, sans code dédié ni champ supplémentaire.
- **2026-08-05 — `~/.termix/cm` plutôt qu'Application Support, pour une raison de taille.** Un
  socket Unix doit tenir dans `sockaddr_un.sun_path`, 104 octets sur macOS. `%C` développé fait
  40 caractères (SHA-1 hexadécimal, vérifié à l'exécution) ; on en réserve 64 pour ne pas dépendre
  du condensé qu'OpenSSH choisira demain. Un chemin sous `~/Library/Application Support/Termix/`
  dépasserait pour beaucoup de noms d'utilisateur. Repli `/tmp/.termix-<uid>/cm` au-delà de la
  limite. Termix ne calcule jamais ce condensé : `%C` reste littéral, `ssh` le développe à
  l'identique pour la session et pour le canal — d'où l'obligation que destination **et port**
  soient les mêmes des deux côtés, seule chose que `controlEndpoint` reprend de la fiche.
- **2026-08-05 — Le dossier de sockets est vérifié à chaque usage, pas seulement créé.** Quiconque
  atteint ce socket ouvre une session sur l'hôte sans authentification. Un dossier qui nous
  appartient mais s'est ouvert est **resserré** en 0700 (refuser laisserait l'utilisateur sans
  recours) ; un dossier appartenant à quelqu'un d'autre, ou un fichier à sa place, est **refusé** —
  c'est le scénario du repli `/tmp`, que tout le monde peut écrire. `attributesOfItem` ne suit pas
  les liens symboliques, un lien posé là se voit donc comme un lien.
- **2026-08-05 — Les sorties de `Process` passent par des fichiers temporaires déliés, pas par des
  `Pipe`.** Deux problèmes d'un coup. Un `Pipe` non lu pendant qu'on attend la mort du processus se
  remplit (64 Kio) et suspend le fils : la commande ne se termine jamais — c'est le test « une
  grosse sortie ne bloque pas ». Et lire deux pipes en parallèle demanderait de faire traverser des
  `FileHandle` non `Sendable` entre tâches, donc exactement le contournement que `CLAUDE.md`
  interdit. Le fichier est `unlink`é dès son ouverture : le descripteur reste valide, plus rien
  n'est visible dans le système de fichiers, et il disparaît même si l'app meurt. `Process`
  lui-même est enfermé dans l'acteur `ProcessRunner`, ce qui permet au minuteur de le tuer sans
  `@unchecked Sendable`.
- **2026-08-05 — `write` ne fait pas `cat > fichier`.** Cette forme tronque la cible dès
  l'ouverture : réseau coupé au milieu, et il reste une crontab amputée que le démon lira dans la
  minute. On écrit dans un temporaire du **même dossier** (condition du renommage atomique), et la
  cible n'est remplacée qu'une fois le contenu entier écrit. Le temporaire est une copie `cp -p` de
  la cible quand elle existe, pas un fichier neuf : sans ça un `/etc/cron.d/…` réécrit en 0600
  serait silencieusement ignoré par cron. Le contenu voyage par l'entrée standard, jamais sur la
  ligne de commande — il finirait dans la table des processus du serveur, visible de tous.
- **2026-08-05 — Une entrée « Tester le canal de contrôle » au menu contextuel d'un hôte.** Le canal
  est invisible par construction ; sans ce point d'entrée, le scénario de recette J3 ne serait pas
  jouable et un multiplexage cassé ne se verrait qu'en J5. La commande jouée est anodine
  (`uname -sr; uptime`) et la sortie brute est affichée telle quelle, erreur comprise.

- **2026-08-05 — Citadel 0.12.1 ne sait relire que l'Ed25519 et le RSA.** Trouvé en lisant ses
  sources avant d'écrire la sonde : `SSHCert.swift` n'étend `OpenSSHPrivateKey` que pour
  `Curve25519.Signing.PrivateKey` et `Insecure.RSA.PrivateKey`. Les méthodes `p256`, `p384` et
  `p521` existent bien dans `SSHAuthenticationMethod`, mais rien ne peut charger la clé
  correspondante depuis un fichier OpenSSH. Une clé ECDSA — cas courant — est donc un échec certain,
  au même titre que l'agent et la YubiKey. À reporter au risque n°1 du plan.
- **2026-08-05 — La sonde décrit la clé elle-même avant d'appeler Citadel.** `PrivateKeyFile` lit le
  conteneur OpenSSH (type et nom du chiffre, tous deux en clair) sans rien déchiffrer. Deux raisons :
  la détection de Citadel saute le nom du chiffre, donc elle ne sait pas dire « il faut une
  passphrase » ; et une clé absente du disque doit se diagnostiquer comme telle — « elle est dans
  l'agent ou sur une YubiKey » est une réponse utile, « connexion refusée » ne l'est pas. Les tests
  fabriquent leurs clés avec `ssh-keygen` : aucun matériel de clé dans le dépôt, et c'est le vrai
  format qui est éprouvé.
- **2026-08-05 — Spike vert, mais ce qu'il prouve a des bords.** OrbStack, clé Ed25519 en clair,
  connexion directe : Citadel s'authentifie et le SFTP répond. Le risque n°1 du plan tombe pour ce
  cas, qui est le cas courant. Restent trois trous que `SFTPService` doit traiter explicitement
  plutôt que découvrir : la clé tenue par l'agent ou une YubiKey (Citadel ne saura pas), la clé
  ECDSA (Citadel ne sait pas la charger), et surtout **le rebond** — la sonde se connecte en direct,
  elle a ignoré le `ProxyCommand` de la fiche OrbStack, et un hôte derrière un bastion n'aurait pas
  répondu. Citadel sait chaîner un `ProxyJump` (`jump(to:)`), pas exécuter un `ProxyCommand`.
- **2026-08-05 — La clé d'hôte est cherchée par `ssh-keygen -F`, pas par un analyseur maison.**
  `known_hosts` a des entrées hachées (HMAC-SHA1 sur le nom), des jokers, des négations, des
  marqueurs `@cert-authority`, et la forme `[hôte]:port` hors du port 22. Réimplémenter tout ça pour
  décider d'une question de sécurité serait la mauvaise économie : `ssh-keygen -F` *est* la logique
  d'OpenSSH, à un lancement de processus près — qu'on paie déjà partout ailleurs. Sans entrée
  connue, Termix refuse la connexion SFTP et dit d'ouvrir d'abord une session terminal, qui est le
  chemin normal par lequel une clé d'hôte est acceptée.
- **2026-08-05 — La sonde accepte n'importe quelle clé d'hôte, et c'est une dette, pas un oubli.**
  `hostKeyValidator: .acceptAnything()` n'existe que dans `SFTPProbe`, qui ne fait que lire. La
  question n'est pas tranchée pour `SFTPService` et le plan ne la posait pas : soit vérifier contre
  `~/.ssh/known_hosts` (entrées hachées comprises, HMAC-SHA1 sur le nom d'hôte), soit passer par le
  tunnel du repli (a), où `/usr/bin/ssh` a déjà fait cette vérification. La construire maintenant
  serait prématuré : si le spike échoue, c'est le repli (a) qui répond gratuitement.

- **2026-08-05 — Surveillance par sources vnode, pas par FSEvents.** Le plan disait FSEvents. Deux
  raisons de s'en écarter. La correction d'abord : un éditeur qui enregistre proprement (BBEdit,
  VS Code, `vim` en `backupcopy=no`) n'écrit pas dans le fichier, il écrit à côté et renomme
  par-dessus — le descripteur surveillé pointe alors un inœud effacé, et c'est vrai avec FSEvents
  comme avec une source vnode. La parade est la même dans les deux cas : réarmer sur `.delete` et
  `.rename`. Ensuite la concurrence : `FSEventStreamCreate` veut un rappel C et un contexte en
  pointeur brut, à faire traverser l'isolation Swift 6 ; `DispatchSource.makeFileSystemObjectSource`
  prend une file et une fermeture, sans rien contourner. Un `stat` répété était la troisième option,
  écartée : il rate la fenêtre entre deux sondages et fait travailler l'app quand rien ne bouge.
- **2026-08-05 — Le conflit a trois issues, et aucune par défaut.** Comparaison taille + date avant
  chaque écriture ; si le serveur a bougé depuis le téléchargement, rien n'est envoyé et
  l'utilisateur choisit : écraser, recharger, ou déposer une copie horodatée à côté. Écraser le
  travail de quelqu'un d'autre ne doit pas pouvoir arriver parce qu'on a cliqué vite.
- **2026-08-05 — Un envoi annulé laisse un fichier distant tronqué, et le dit.** SFTP n'a pas de
  renommage atomique gratuit ici : écrire dans un temporaire puis renommer doublerait l'espace
  disque nécessaire et casserait les droits du fichier d'origine. Le message d'erreur nomme donc le
  fichier incomplet plutôt que de laisser croire à un transfert réussi. Une réception annulée, elle,
  efface le fichier local partiel : il n'appartient à personne d'autre.

- **2026-08-05 — Un dépôt sur un pane sans OSC 7 demande la destination, il ne la devine pas.**
  Prendre le home par défaut serait la bonne réponse neuf fois sur dix ; la dixième écrit dans le
  mauvais dossier d'un serveur de production. La feuille dit aussi *pourquoi* elle s'ouvre — le
  shell distant n'a pas l'intégration Termix — pour que l'utilisateur sache comment ne plus la voir.

- **2026-08-05 — Crash au premier dépôt réel : un popover et une feuille dans la même passe de
  layout.** Arthur a glissé un fichier sur un pane PX1, l'app est morte sur une exception AppKit
  (`NSPopover.showRelativeToRect` → `addChildWindow` → `_doWindowWillBeVisibleAsSheet`). Les deux
  seuls popovers de l'app sont les aperçus au survol de la barre latérale, posés en J1 : le pointeur
  les avait allumés en traversant la liste, bouton enfoncé, et la feuille de destination ouverte par
  le dépôt est arrivée dans la même passe. Deux corrections : un survol bouton enfoncé n'en est plus
  un (`NSEvent.pressedMouseButtons == 0`), et le dépôt est différé d'un tour de boucle pour ne pas
  présenter une feuille pendant qu'AppKit démonte encore la session de glisser. À vérifier en
  rejouant le geste — je n'ai pas de moyen de simuler un glisser du Finder en test.

- **2026-08-05 — Termix n'écrit plus rien dans le flux du terminal. Décision d'Arthur, qui renverse
  celle de J2.** Les messages passaient par le scrollback pour rester à leur place chronologique.
  À l'usage, ça perturbe : un transfert arrive pendant qu'un `vim` ou un `htop` tourne, et la ligne
  injectée troue l'affichage. Les messages vivent désormais dans des toasts posés au-dessus du pane
  concerné — `PaneNotices` côté modèle, `PaneToastStack` côté vue. Un succès s'efface seul au bout
  de 4 s, une erreur attend qu'on la ferme, un transfert affiche sa progression et son bouton
  d'annulation. `TerminalSession.announce` est supprimé : plus aucun chemin n'écrit dans le
  terminal, sauf ce que l'utilisateur y tape.
- **2026-08-05 — Le trousseau était livré mais personne n'y écrivait.** Trouvé par Arthur au premier
  transfert réel : la clé de PX1 est chiffrée, `SFTPService` levait `passphraseRequired`, et rien
  dans l'app ne demandait quoi que ce soit. `PassphraseVault` comble le trou : le service reçoit une
  fermeture `@Sendable (String) async -> String?` qu'il appelle quand la clé est chiffrée et le
  trousseau muet ; le coffre présente une feuille et suspend l'appelant jusqu'à la réponse. Une
  passphrase mémorisée mais fausse est **effacée puis redemandée**, sinon une saisie erronée
  condamnerait le SFTP de cet hôte jusqu'à ce qu'on aille nettoyer le trousseau à la main. Un coffre
  par fenêtre, pas un pour l'app : deux fenêtres présenteraient deux feuilles pour la même clé.

- **2026-08-05 — Citadel abandonné après démenti sur un serveur réel. Écart majeur, décidé par
  Arthur.** Le spike était vert sur OrbStack ; le premier transfert vers PX1 a échoué en
  `allAuthenticationOptionsFailed`. `ssh -v` montre que PX1 **accepte** `~/.ssh/id_rsa`, celle-là
  même que Termix avait choisie. La cause est dans le code de Citadel : `Algorithms/RSA.swift` signe
  en SHA-1 (`NID_sha1`, préfixe `ssh-rsa`), et OpenSSH refuse ces signatures par défaut depuis la
  8.8. Autrement dit Citadel ne peut s'authentifier auprès d'aucun serveur moderne avec une clé RSA
  — c'est le risque n°1 du plan, pris en flagrant délit, et le spike ne l'avait pas vu parce
  qu'OrbStack utilise une Ed25519 en clair sur disque.
  **Ce qui remplace** : `ssh -s hôte sftp` par le socket de multiplexage déjà ouvert, et Termix
  parle le protocole SFTP v3 lui-même. Vérifié en ligne de commande sur la machine d'Arthur avant
  d'écrire une ligne de Swift : `VERSION 3` puis `REALPATH .` → `/home/arthur`, sans la moindre
  authentification, y compris à travers le `ProxyCommand` d'OrbStack.
  **Ce qu'on y gagne** : tout ce qui marche dans le terminal marche pour le SFTP — agent, YubiKey,
  2FA, `ProxyCommand`, rebonds, clé d'hôte déjà vérifiée. Plus aucun secret ne transite par Termix,
  donc `Keychain` et `PassphraseVault` disparaissent, et la règle non négociable n°2 devient
  vraie par construction. Une dépendance en moins (Citadel et ses dix paquets transitifs).
  **Ce qu'on y perd, assumé** : le SFTP exige une session terminal ouverte vers l'hôte. Sans maître
  vivant, il le dit et n'ouvre jamais de connexion neuve.
  Supprimés : `SFTPProbe`, `PrivateKeyFile`, `KnownHosts`, `Keychain`, `PassphraseVault` et leurs
  tests — le code reste dans l'historique git si le besoin revient.
- **2026-08-05 — L'ordre des octets est garanti par un `AsyncStream`, pas par des `Task`.** Le
  transport lit le tuyau avec `DispatchIO` (descripteurs entiers, données `Sendable`, rien qui
  bloque l'acteur) et pousse chaque morceau dans un flux qu'une seule tâche consomme. Faire hopper
  chaque morceau vers l'acteur par un `Task` séparé aurait été plus court et faux : les `Task` ne
  garantissent aucun ordre, et un octet dans le désordre désynchronise le protocole pour de bon.

### J4

- **2026-08-05 — Deux entrées de menu n'existaient plus, et ce n'était pas un raccourci volé.**
  Arthur : « il n'y a plus moyen d'enregistrer une disposition ou un workspace ». Les deux entrées
  étaient accrochées à `CommandGroup(after: .saveItem)` ; Termix n'étant pas une app à documents, ce
  groupe est vide et SwiftUI jette silencieusement ce qu'on y attache. Constaté par l'API
  d'accessibilité sur l'app lancée : le menu Fichier ne contenait que « Nouvel onglet » et les
  fermetures. Rattachées au groupe `.newItem`, qui, lui, existe. Leçon retenue : une entrée de menu
  se vérifie sur l'app lancée, pas au compilateur.
  *Au passage*, les quatre `.sheet` empilées sur `RootView` ont été réunies sous un seul
  modificateur piloté par un cas. Ce n'était pas la cause du bug — la barre latérale en empile trois
  qui fonctionnent — mais l'ordre de présentation devient explicite, et une frappe retenue passe
  désormais devant tout le reste.
- **2026-08-05 — L'interception passe par `send(source:data:)`, pas par `keyDown`.** SwiftTerm
  déclare `keyDown` en `public override` et non `open` : impossible à surcharger hors module, même
  problème qu'en J1 avec `becomeFirstResponder`. `LocalProcessTerminalView.send(source:data:)` est
  `open`, et c'est *le* point de passage unique de tout ce qui va vers le processus — clavier,
  collage, rapports de souris. Un drapeau distingue les envois venus de Termix (diffusion, snippet,
  frappe confirmée) : les repasser dans l'interception les rediffuserait ou revérifierait ce qui
  vient d'être confirmé.
- **2026-08-05 — La ligne tapée est reconstituée, jamais relue à l'écran, et le tampon se vide sur
  la moindre séquence d'échappement.** Une flèche, un rappel d'historique ou une édition en milieu
  de ligne changent l'affichage sans passer par nous. Trois options : suivre l'écran (il faudrait
  réimplémenter l'émulateur), deviner (contrôler une ligne qu'on croit connaître, donc laisser
  passer la vraie), ou avouer. Retenu : `TypedLine` se vide, et une commande rappelée de
  l'historique échappe au contrôle. Limite assumée et bornée — la frappe directe, le collage et la
  complétion par tabulation restent couverts.
- **2026-08-05 — La frappe retenue est rejouée octet pour octet, et annuler laisse la ligne au
  prompt.** Le shell a déjà écho des caractères ; seul le retour chariot est intercepté. Confirmer
  renvoie exactement les octets retenus, annuler ne renvoie rien — la commande reste affichée,
  prête à être corrigée. Le tampon est remis dans son état d'avant validation, sinon un second
  Entrée passerait sans rien demander.
- **2026-08-05 — Le contrôle ne s'applique qu'aux hôtes marqués production, et les motifs exigent
  les drapeaux.** Une confirmation à chaque `rm -rf` sur une machine de test deviendrait un réflexe
  qu'on valide sans lire — donc inutile le jour où elle compte. Même raison pour les motifs :
  `rm -i vieux.log` et `git rm --cached` ne déclenchent rien, `DROP TABLE` exige son objet (sinon
  `grep -rn drop table.sql` alerterait). Un lot de dix-huit commandes anodines est éprouvé en tests.
- **2026-08-05 — Échap sort du mode diffusion, au prix d'Échap.** Tant que la diffusion est active,
  la touche ne parvient plus au programme distant : un `vim` diffusé n'est pas pilotable au clavier.
  Le plan le demandait explicitement, et la contrepartie est le bon sens du cas d'usage — la sortie
  doit s'atteindre sans réfléchir quand on réalise que la frappe part sur quatre machines. Seule une
  Échap *isolée* est interceptée : les flèches, qui commencent par le même octet, passent.
- **2026-08-05 — Le bonus de contiguïté doit dépasser celui de début de mot.** Première version de
  `FuzzyMatch` : « web » classait « w-e-b-serveur » devant « web-01 », parce que trois débuts de mot
  rapportaient plus qu'une suite de trois lettres. Trouvé par le test de classement, pas à l'œil.
- **2026-08-05 — Une variable de snippet sans valeur reste visible.** `rm -rf {{chemin}}` rendu
  `rm -rf ` serait une commande valide et catastrophique ; laissée telle quelle, elle échoue et se
  voit. La substitution est en une seule passe, jamais récursive : une valeur saisie contenant
  `{{autre}}` finit dans la commande telle quelle.

### J5

- **2026-08-05 — Les deux dialectes ne se devinent pas, ils se déduisent du fichier ouvert.**
  `/etc/crontab` et `/etc/cron.d/*` insèrent un champ *utilisateur* entre l'horaire et la commande,
  une crontab utilisateur non. Deviner d'après le contenu ferait passer `root` pour le premier mot
  de la commande sur un fichier système, ou l'inverse. `CronBranch` porte donc son dialecte, et
  c'est la branche qu'on ouvre qui décide.
- **2026-08-05 — Le condensé est celui de `sha256sum`, pas un hachage maison.** Il sera comparé à ce
  que la machine distante calcule ; un format qui ne se rejoue pas en ligne de commande n'aurait
  servi à rien. Test dédié sur une valeur produite par `shasum -a 256`.
- **2026-08-05 — `crontab -l` sort en erreur quand il n'y a pas de crontab, et ce n'est pas une
  panne.** Toutes les lectures se terminent par `|| true` : une machine sans crontab utilisateur est
  un état parfaitement normal, qu'il ne faut pas afficher comme un échec de canal.
- **2026-08-05 — `5/10` est accepté, bien que non documenté par Vixie.** cronie le tolère comme
  « de 5 au maximum, par pas de 10 ». Le refuser rejetterait des crontabs qui tournent aujourd'hui —
  et le refus doit être réservé à ce que le serveur ignorerait *silencieusement*, c'est-à-dire aux
  extensions Quartz.
- **2026-08-05 — La phrase française dit le OU en toutes lettres.** `0 0 1 * MON` se lit « le 1er du
  mois **ou** le lundi ». C'est le piège le plus fréquent des crontabs, et il ne se voit pas dans
  l'expression : le calculer sans le dire laisserait l'utilisateur croire à un ET.
- **2026-08-05 — Un fichier de `/etc/cron.d` au nom interdit est signalé, pas corrigé.** cron ignore
  silencieusement ceux dont le nom contient autre chose que lettres, chiffres, tiret et souligné —
  un `.dpkg-dist` typiquement. Le renommer serait toucher au fichier de quelqu'un d'autre ; le dire
  suffit.
- **2026-08-05 — L'historique garde dix versions par fichier, côté Mac seulement.** Pas de copie
  côté serveur : Termix ne sème pas de fichiers sur les machines qu'il administre. La limite est
  dite dans l'interface — restaurer un fichier root suppose que le ticket `sudo -n` soit *encore*
  valide et que Termix soit toujours ouvert.
- **2026-08-05 — Écart assumé sur deux points du plan.** Les « cinq champs assistés » de l'éditeur
  d'expression sont remplacés par des formes courantes plus un champ texte validé en direct, doublé
  de la phrase française et des cinq prochaines exécutions : le retour immédiat fait le même travail
  que les champs guidés pour beaucoup moins de surface. Et `CRON_TZ` est lu et affiché mais n'entre
  pas encore dans le calcul des occurrences — noté comme reste à faire plutôt que passé sous
  silence.

### J5 — cadrage

- **2026-08-05 — Le canal de contrôle est extrait du gestionnaire de cron et remonté en J3.** Écrit
  sous J5, il aurait été invisible et non réutilisable. Or le repli (a) du spike Citadel (`ssh -N -L`
  puis Citadel dans le tunnel) en dépend directement, et la reconnexion pourra s'en servir pour
  sonder la joignabilité sans relancer une session. Trois canaux avaient été envisagés : injection de
  commandes dans le PTY de l'utilisateur (course avec la frappe, pollution du scrollback et de
  l'historique, sortie illisible dès qu'un prompt est coloré, écriture par heredoc fragile — écarté),
  SFTP via Citadel (bloqué derrière un jalon et un spike risqué, et il donne les fichiers mais ni
  `crontab -l` ni le rechargement du démon — écarté), et la seconde connexion `ssh` multiplexée,
  retenue.
- **2026-08-05 — Le multiplexage est posé sur toutes les sessions, pas en opt-in.** En opt-in, le
  bouton horloge serait absent partout tant que personne n'a trouvé la case, et personne ne saurait
  pourquoi. Contrepartie assumée : une seule connexion TCP partagée — si elle tombe, tout tombe
  ensemble — et un comportement `ssh` modifié sans que l'utilisateur l'ait demandé. Le premier repli
  si un serveur le supporte mal est un interrupteur par hôte, pas un retour à l'opt-in général.
- **2026-08-05 — La cible du bouton vient de `PaneKind`, jamais du contenu du pane.** Suivre l'OSC 7
  ou le titre permettrait de suivre un `ssh` tapé à la main, mais l'OSC 7 distant n'est pas acquis
  (case non cochée en J2, dépend du shell de l'hôte) et un titre est déclaratif donc falsifiable. Le
  pire scénario de cette feature est d'éditer la crontab d'une machine en croyant éditer celle d'une
  autre : le coût d'une déduction fausse est maximal, celui de ne pas suivre les rebonds manuels est
  faible. L'infobulle nomme donc toujours la machine visée.
- **2026-08-05 — Édition chirurgicale à l'octet près, et donc relecture de hachage obligatoire.**
  Régénérer le fichier depuis un modèle reformaterait le fichier d'un paquet Debian et perdrait toute
  ligne non comprise — exactement ce que le plan a toujours refusé de faire aux fichiers d'autrui.
  Conséquence non négociable : un patch par décalages appliqué sur un fichier qui a bougé depuis la
  lecture n'écrase pas la version de l'autre, il **insère des octets au milieu d'une autre ligne** et
  produit un fichier corrompu que personne n'a écrit — que cron lira dans la minute. La comparaison
  de hachage n'est pas un garde-fou de confort mais la précondition de correction du chirurgical. Le
  diff systématique et la copie côté serveur, eux, ont bien été écartés pour préserver l'ergonomie :
  le hachage est silencieux quand tout va bien, bloquant sinon.
- **2026-08-05 — Périmètre : ni dossiers `run-parts`, ni timers utilisateur, ni écriture d'unité
  systemd.** `/etc/cron.{hourly,daily,weekly,monthly}/` ne contient pas de cron mais des scripts sans
  expression horaire : les afficher dans le même arbre qu'une crontab éditable promettrait une
  édition impossible. `systemctl --user` est invisible depuis une session ssh non interactive sans
  `XDG_RUNTIME_DIR` correct ni *lingering* — on afficherait « aucun timer » à quelqu'un qui en a,
  mensonge silencieux, donc hors périmètre et dit explicitement dans l'UI (même posture que
  `ResolvedSSHHost.isComplete` en J2 : dire ce qu'on ne sait pas plutôt que mentir). Écrire une unité
  systemd, enfin, ce n'est pas éditer un fichier : deux unités, un `daemon-reload` sur PID 1, et une
  unité mal formée peut casser le boot — feature à part entière, pas un complément.
- **2026-08-05 — Extensions Quartz refusées.** `L`, `W`, `#` et le champ secondes n'existent pas dans
  Vixie/cronie. Les accepter dans l'éditeur produirait une expression que le serveur ignorera
  silencieusement — pire qu'un refus, puisque l'utilisateur croirait sa tâche planifiée.
- **2026-08-05 — Les prochaines exécutions se calculent dans le fuseau de l'hôte, pas du Mac.**
  « Prochaine exécution : 03:15 » sans le fuseau est un mensonge sur une machine en UTC, et c'est le
  genre d'erreur qui fait rater une fenêtre de maintenance. Le fuseau est rapporté par la sonde de
  capacités, en même temps que la présence de cron, de systemd et du ticket `sudo -n` — une seule
  commande, un seul aller-retour. `CRON_TZ` en tête de fichier l'emporte.
- **2026-08-05 — Termix ne manipulera jamais de mot de passe sudo.** Sonde `sudo -n true` : avec
  ticket, l'édition système est ouverte ; sans, tout le root-only passe en lecture seule **visible et
  verrouillée, avec le motif affiché**. Ni saisie de mot de passe (Termix deviendrait un manipulateur
  de secrets root pour une feature de confort), ni masquage de ce qu'on ne peut pas écrire — « qu'est-ce
  qui tourne à 3 h du matin sur cette machine ? » est souvent la vraie question posée à l'app.

### Port Linux

- **2026-08-05 — Le projet descend dans `macos/`, un port C++/Qt6 s'installe dans `linux/`.**
  Le dépôt devient un monorepo à deux implémentations, `specs/` partagé. Le port est cadré dans
  `PLAN_LINUX.md` et suivi dans `progress-linux.md`. macOS reste la version principale. Ce qui
  rend l'affaire faisable : depuis l'abandon de Citadel en J3, la moitié du logiciel — canal de
  contrôle, SFTP, cron — ne parle qu'à `/usr/bin/ssh` et n'appelle aucune API système propriétaire.
- **2026-08-05 — Les dates JSON passent en ISO-8601, schémas `hosts`, `workspaces` et
  `cron-history` en version 2.** `JSONStore` n'installait aucune `dateEncodingStrategy` : `Date`
  partait en secondes depuis le 1ᵉʳ janvier 2001, l'époque de référence d'Apple. Reproduire ce
  décalage dans l'implémentation C++ aurait marché, mais aurait gravé un détail Apple dans un format
  censé être neutre, à repayer à chaque nouveau champ date — et ces fichiers sont faits pour être
  lus à la main. Le décodage accepte encore l'ancienne forme : une installation existante se relit
  et se réenregistre en version 2 sans intervention. Cinq tests couvrent l'écriture, la relecture de
  l'ancien format, la migration d'un workspace, le refus d'une date illisible, et le format figé de
  `cron-history.json` dans ses deux versions.

### J6

- **2026-08-06 — La catégorie d'un hôte est une chaîne libre, pas une entité.** Ranger ses machines
  par entreprise ou par projet demande un axe, un seul. Écartée : une `HostCategory` porteuse d'un
  identifiant, d'une couleur et d'un ordre — c'est une deuxième collection à charger et à valider,
  des orphelins à balayer à chaque suppression comme on le fait déjà pour `proxyJumpID`, un éditeur
  à écrire, et un schéma plus lourd à porter en C++. Écartés aussi, les tags multiples : ils rendent
  l'affichage en arbre ambigu, puisqu'un hôte apparaîtrait sous chacun de ses tags, et le besoin est
  mono-axe. Retenue : `category: String?`, et la liste des catégories se **déduit** des fiches — une
  catégorie apparaît quand on y range un hôte, disparaît quand le dernier la quitte. Conséquences
  assumées : pas de couleur, pas d'ordre manuel (les groupes sont alphabétiques), et renommer touche
  N fiches — d'où `HostStore.rename(category:to:)`, qui le fait en une écriture.
- **2026-08-06 — Le repli des groupes réutilise `collapsedSidebarSections`, sous `hosts:<nom>`.**
  Le champ est un `[String]?` d'identifiants libres, déjà persisté et déjà déplié d'office pendant
  une recherche. Un second champ dédié aurait dupliqué ce mécanisme et son schéma pour rien.
- **2026-08-06 — Sans aucune catégorie, la barre latérale est inchangée au pixel près.** Un
  utilisateur qui ne se sert pas de la fonction ne doit pas hériter d'un sous-en-tête « Sans
  catégorie » ni d'une indentation : le code teste `hosts.categories.isEmpty` et rend la liste plate
  d'avant. C'est la condition pour qu'une fonction de rangement ne coûte rien à qui ne range pas.
- **2026-08-06 — `hosts.json` passe en schéma 3, et le C++ ne suit pas dans la même tâche.** Écart
  délibéré à la parité de formats, décidé en connaissance de cause. Rester en schéma 2 aurait laissé
  une version qui ignore `category` relire le fichier puis le réécrire **sans** le champ : les
  catégories disparaîtraient sans un mot, ce que la règle du `schemaVersion` existe précisément pour
  empêcher. Le coût est reporté sur Linux, où rien ne lit encore de `hosts.json` réel — voir
  `progress-linux.md`, où la dette est inscrite au L0.
- **2026-08-06 — L'archive de configuration est tout-ou-rien, mais son format ne l'est pas.**
  L'export écrit les six documents parce que l'intégrité référentielle n'y survivrait pas autrement :
  un workspace cite des identifiants d'hôtes et embarque sa disposition. Mais chaque section du
  format est **facultative**, ce qui laisse la porte ouverte à un export à la carte plus tard sans
  toucher au `schemaVersion` de l'archive. Écartées : des cases à cocher dès la v1, qui produisent
  surtout des imports incohérents (des workspaces sans les hôtes qu'ils citent).
- **2026-08-06 — Chaque section de l'archive garde son propre `schemaVersion`.** L'alternative — un
  seul numéro pour l'archive entière — obligerait l'implémentation Linux à connaître la table de
  correspondance « archive v1 ⇒ hosts v3, workspaces v2, … » pour savoir ce qu'elle sait faire de
  chaque section. Là, elle lit le numéro qu'elle sait déjà interpréter. Corollaire appliqué : un
  numéro trop récent, sur l'archive **ou** sur n'importe laquelle de ses sections, fait échouer
  l'import en entier, avant toute écriture.
- **2026-08-06 — « Remplacer » ne tue aucune session.** Un pane connecté à un hôte que l'archive ne
  contient pas devient orphelin par le mécanisme déjà en place (`orphanHostID`, `reassignOrphan`,
  `abandonOrphan`, menu « Réassigner à… ») : la session `ssh` continue de tourner et reste
  réassignable. Écarté : fermer les panes concernés, qui reviendrait à couper un job en cours au
  motif qu'on range sa configuration. Écarté aussi : conserver les hôtes en cours d'usage, qui
  donnerait un état ne correspondant ni à l'archive ni à l'avant, et impossible à expliquer.
- **2026-08-27 — Le maître de multiplexage fige `ForwardAgent`, d'où une option explicite dans la
  fiche.** Symptôme rapporté : agent absent des sessions ouvertes par Termix, alors que
  `~/.ssh/config` porte bien `Host *` → `ForwardAgent yes`. Mesuré sur un hôte réel, trois relevés :
  `ssh -G` avec la ligne de commande exacte de Termix résout `forwardagent yes` (la config est donc
  lue, `-F /dev/null` n'étant pas passé) ; une connexion directe `ControlPath=none` transfère
  l'agent ; la même session à travers le socket de multiplexage de Termix rend un `SSH_AUTH_SOCK`
  vide. Cause isolée par un maître monté à la main avec `ForwardAgent=no` : un esclave qui demande
  explicitement `ForwardAgent=yes` n'obtient rien. **C'est le maître qui décide, et il décide une
  fois pour toutes** — les options de la session qui s'y greffe ne sont pas rejouées. Le cas
  d'Arthur en découlait : son maître datait de 10:13:50, son `ssh_config` avait été modifié à
  10:20:51, et les panes ouverts après se raccrochaient au maître d'avant.
  Conséquence de conception : dépendre du `ssh_config` pour une option figée par le maître est
  intenable — l'utilisateur change sa config, rien ne bouge, et rien ne le lui dit. `ForwardAgent`
  devient donc un champ de fiche, **posé explicitement sur la ligne de commande à chaque session**,
  `yes` comme `no`. Placé après les `extraOptions`, pour qu'un `ForwardAgent=` écrit à la main
  continue de l'emporter (`ssh` retient la première valeur, comme pour `ControlMaster`).
- **2026-08-27 — Coché par défaut, y compris pour les fiches déjà écrites.** Choix d'Arthur, et le
  seul cohérent avec l'existant : ces fiches transféraient déjà l'agent via son `Host *`, un défaut
  à `no` le leur retirerait sans prévenir. Comme la synthèse de `Codable` n'applique **pas** les
  valeurs par défaut aux clés absentes, `TermixHost` a désormais un `init(from:)` écrit à la main —
  quinze lignes de recopie pour un seul `decodeIfPresent(…) ?? true`, mais le défaut vit à un seul
  endroit et ne peut pas être oublié. Écartés : un `Bool?` avec un `?? true` disséminé chez les
  appelants, et l'astuce de l'extension de `KeyedDecodingContainer`, trop maligne pour ce qu'elle
  résout.
  **Pas de passage en schéma 4**, contrairement à `category` le 2026-08-06 : la situation est
  l'inverse. Là, une version ignorante aurait effacé un champ renseigné ; ici, `forwardAgent` absent
  se relit comme `true`, qui est justement ce que ferait la version ignorante. Un aller-retour par
  une vieille version est donc sans perte, et refuser le fichier coûterait plus qu'il ne protège.
- **2026-08-27 — Modifier une fiche tue le maître, quand la modification le mérite.** Sans quoi le
  bug précédent se rejoue sous une autre forme : décocher le transfert d'agent n'aurait d'effet
  qu'au prochain maître, soit après la mort des panes ouverts plus les 60 s de `ControlPersist`.
  `SSHCommandBuilder.requiresFreshControlMaster` compare les deux lignes de commande complètes
  plutôt qu'une liste de champs — ça couvre gratuitement la chaîne de rebonds, dont le `-J` dépend
  de fiches tierces. Court-circuit d'abord : si destination ou port changent, `%C` change, le maître
  n'est de toute façon pas réutilisé et il n'y a rien à tuer. Sinon `HostStore.save` envoie
  `-O exit` ; les sessions tombent et se rouvrent d'elles-mêmes par le backoff d'`AppState`, avec
  les nouvelles options. Écarté : prévenir l'utilisateur et le laisser reconnecter à la main — c'est
  exactement l'état de choses qui a produit le bug.
- **2026-09-08 — La touche Option, Meta ou composition, au choix.** Signalé par Arthur : ⌥⇧L ne
  donne pas « | » dans un pane. SwiftTerm arrive avec `optionAsMetaKey = true`, donc ⌥ préfixe la
  frappe d'un ESC au lieu de laisser macOS composer le caractère de la disposition — sur un clavier
  français, c'est « | », « ~ », « # », « { } », « [ ] » perdus d'un coup. Réglage plutôt que défaut
  inversé : Meta reste ce qu'attendent les raccourcis Alt de readline, tmux et Emacs, et le choix
  dépend de la disposition clavier de chacun. `optionAsMeta` est optionnel dans `preferences.json`
  et vaut `true` à l'absence, comme le fait déjà `collapsedSidebarSections` — aucun schéma touché,
  un fichier écrit par une version ignorante se relit sans perte. Appliqué par `SessionManager` aux
  sessions ouvertes comme à celles qui suivront, sur le même câblage que `dangerRules` (`.task` +
  `.onChange` dans `RootView`), sans quoi le réglage dépendrait de l'ordre d'ouverture des onglets.
  À savoir : SwiftTerm bascule lui-même le drapeau sur ⌘⌥O, sans en avertir personne — les
  Préférences peuvent donc afficher l'inverse de ce que fait le terminal jusqu'à la prochaine
  bascule depuis la case.
