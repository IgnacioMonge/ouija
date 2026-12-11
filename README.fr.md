<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**Messagerie instantanée pour le ZX Spectrum.**<br>
Un lobby, la présence en direct et des discussions privées grâce à une cartouche Spectranext.<br>
Pair à pair. Aucun compte. Aucun serveur à faire tourner vous-même.

[English](README.md) · [Español](README.es.md) · **Français** · [Deutsch](README.de.md) · [Polski](README.pl.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="Une discussion dans OUIJA! : un message est tapé, envoyé, confirmé, puis reçoit une réponse" width="768">

</div>

<br>

OUIJA! est la messagerie instantanée que le Spectrum n'a jamais eue : l'ambiance d'une liste de contacts de la fin des années 90, en 48K. Chargez un seul fichier de cassette et vous arrivez dans un lobby avec tous ceux qui ont fait de même. Voyez qui est là, proposez une discussion à quelqu'un, menez une douzaine de conversations à la fois.

La cartouche [Spectranext](https://docs.spectranext.net) apporte le Wi-Fi et le TLS. Tout le reste, de l'analyseur HTTP au dernier pixel, tourne sur le Z80.

<div align="center">

[Visite guidée](#visite-guidée) &nbsp;·&nbsp; [Démarrage rapide](#démarrage-rapide) &nbsp;·&nbsp; [Commandes](#commandes) &nbsp;·&nbsp; [Nouveautés](#nouveautés) &nbsp;·&nbsp; [Fonctionnement](#fonctionnement) &nbsp;·&nbsp; [Compiler](#compiler-depuis-les-sources) &nbsp;·&nbsp; [Crédits](#crédits)

</div>

## En bref

<table>
<tr>
<td width="33%" valign="top"><b>128 contacts</b><br>Un seul lobby, trié en demandes, connectés, favoris, tous les autres et bloqués.</td>
<td width="33%" valign="top"><b>12 discussions à la fois</b><br>Chacune garde son brouillon, son curseur et 128 lignes d'historique.</td>
<td width="33%" valign="top"><b>Le consentement d'abord</b><br>Personne n'ouvre une discussion avec vous tant que vous n'avez pas appuyé sur Y.</td>
</tr>
<tr>
<td valign="top"><b>Présence</b><br>En ligne, absent ou occupé, indiqué par la forme autant que par la couleur.</td>
<td valign="top"><b>4 thèmes</b><br>Changés en direct : seules les couleurs changent.</td>
<td valign="top"><b>Rien à héberger</b><br>Le service public MATCH de Spectranext trouve les gens. Les messages circulent directement entre les deux machines.</td>
</tr>
</table>

## Visite guidée

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="Le logo néon s'allume en clignotant, puis la carte d'accueil parcourt ses trois étapes de connexion" width="512"></td>
<td valign="middle"><b>Allumez, entrez</b><br><br>Le logo s'allume en clignotant comme une enseigne au néon pendant le chargement du programme. Puis trois étapes et vous y êtes : la cartouche s'identifie, trouve son adresse publique et rejoint le lobby.<br><br>Aucune inscription n'est nécessaire. Votre identité, c'est le numéro de série de la cartouche et le nom que vous lui avez donné.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Un lobby toujours en mouvement</b><br><br>Des gens apparaissent, changent de présence et partent pendant que vous lisez ou tapez. Les favoris hors ligne gardent leur dernier nom affiché connu, même si vous éteignez le Spectrum et rechargez OUIJA!.<br><br>Le vert signifie en ligne, un demi-disque absent, un disque barré occupé, un anneau vide hors ligne. Un point dans le coin signale un favori, une enveloppe un message non lu et une croix un contact bloqué.</td>
<td width="528"><img src="docs/img/lobby.png" alt="Liste de contacts déroulée jusqu'aux groupes du lobby et des bloqués" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="Une demande de discussion d'Iris qui attend Y ou N" width="512"></td>
<td valign="middle"><b>Personne ne vous parle sans y être invité</b><br><br>Un inconnu ne peut pas vous écrire. Il demande, son nom saute en haut de la liste avec un <code>!</code>, et vous répondez <kbd>Y</kbd> ou <kbd>N</kbd>.<br><br>L'autre côté sait toujours ce qui s'est passé : demande acceptée, refusée, ou sans réponse au bout d'une minute.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Des discussions qui se souviennent</b><br><br>Laissez une discussion à moitié tapée, répondez à quelqu'un d'autre et revenez : le brouillon, le curseur et la ligne que vous lisiez sont là où vous les aviez laissés.<br><br>Chaque message affiche son sort. <code>∧</code> est encore en route, <code>&gt;</code> a été remis et <code>!</code> a échoué, et un message en échec retourne dans l'éditeur.</td>
<td width="528"><img src="docs/img/chat.png" alt="Une discussion ouverte avec Felissa et un brouillon dans l'éditeur" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="Défilement vers le haut et vers le bas dans l'historique de la discussion" width="512"></td>
<td valign="middle"><b>128 lignes en arrière</b><br><br>Les touches fléchées font défiler l'historique de la discussion ouverte. Pendant le défilement, quatre points sur le cadre indiquent où vous êtes.<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> revient au dernier message.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Une touche pour tout le reste</b><br><br><kbd>EDIT</kbd> ouvre un menu sur la ligne du bas : votre statut, le contact sélectionné, la vue, le thème, les réglages et l'aide.<br><br>Il ne gêne pas tant que vous ne le demandez pas.</td>
<td width="528"><img src="docs/img/menu.png" alt="Menu du bas ouvert sur le groupe USER, montrant ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG, onglet des réglages" width="512"></td>
<td valign="middle"><b>Réglages</b><br><br>Le fuseau horaire, le thème, la présence au démarrage et le filtre de contacts s'appliquent pendant la session. <code>NAME</code> définit le nom que voit le lobby. Pour sauter l'animation d'ouverture, mettez <code>LOGO</code> sur <code>OFF</code> et choisissez <code>SAVE</code>.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>Sons</b><br><br>De brefs signaux sonores du beeper pour la connexion, les demandes de discussion, un favori qui se connecte et les nouveaux messages. Coupez-les tous, ou un par un.</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG, onglet des sons" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG, onglet des amis enregistrés" width="512"></td>
<td valign="middle"><b>Amis et bloqués</b><br><br>Jusqu'à 32 de chaque, enregistrés sur la cartouche et gérés depuis un seul endroit, même lorsqu'ils ne sont pas dans le lobby.<br><br>Un contact bloqué reste visible avec une croix, et ne peut ni vous écrire ni demander une discussion.</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>L'aide à bord</b><br><br>Les touches dont vous avez besoin sont à un menu de distance, sur la machine elle-même.</td>
<td width="528"><img src="docs/img/help.png" alt="Panneau HELP listant les touches principales" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="Panneau ABOUT avec la version, les crédits, la licence et l'adresse du dépôt" width="512"></td>
<td valign="middle"><b>À propos</b><br><br>La version, les crédits, la licence et l'adresse de ce dépôt.</td>
</tr>
</table>

### Thèmes

<div align="center">

<img src="docs/img/themes.png" alt="Un écran découpé en quatre bandes, une par thème" width="768">

<sub>Un écran, quatre palettes : <b>SPCTNX</b>, <b>TERMNL</b>, <b>COMNDR</b> et <b>ALTOX</b>.</sub>

<br><br>

<img src="docs/img/themes.gif" alt="La même discussion qui passe par les quatre thèmes" width="512">

</div>

## Démarrage rapide

**Il vous faut**

- Un ZX Spectrum 48K, 128K, +2 ou +3 avec une cartouche Spectranext, configurée sur votre Wi-Fi. La cartouche démarre chaque modèle en mode 48K, le seul dont OUIJA! a besoin.
- Un firmware avec une identité MATCH. La référence est `1.4-5217bab9`.
- Rien d'autre : la cartouche charge OUIJA! depuis le web. `OuijaZX.tap` est aussi sur la page de la [dernière version publiée](https://github.com/IgnacioMonge/ouija/releases/latest), ou vous pouvez [le compiler](#compiler-depuis-les-sources).

**Le charger**

Dans le menu de Spectranext, choisissez **Load Resource URL** et saisissez l'une de ces adresses :

- `https://ignaciomonge.github.io/ouija/` lance OUIJA! directement depuis le web, sans rien installer.
- `https://ignaciomonge.github.io/ouija/install/` installe OUIJA! dans le stockage propre de la cartouche et le lance. Ensuite, lancez `OUIJA.ZX` depuis le stockage local. Pour mettre à jour, chargez de nouveau l'adresse.

Dans les deux cas, vos amis, vos blocages, vos réglages et votre nom restent sur la cartouche. La [page d'OUIJA!](https://ignaciomonge.github.io/ouija/) reprend les mêmes étapes.

Pour copier le TAP à la main, placez `OuijaZX.tap` dans le stockage propre de la cartouche. La documentation de Spectranext explique comment, avec son explorateur de fichiers web ou l'outil `spx` : [synchronisation avec un ordinateur](https://docs.spectranext.net/development/syncing-with-computer). Ensuite, sur le Spectrum :

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

Vous pouvez aussi le charger depuis un dossier de votre ordinateur. Il faut pour cela qu'un serveur TNFS y tourne, comme `tnfsd` ; voir [configurer les montages](https://docs.spectranext.net/tutorials/setting-up-mounts).

```
%mount 3,"tnfs://<ip-de-votre-ordinateur>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**Choisir votre nom dans le lobby**

Ouvrez `CONFIG > SETTINGS > NAME` et appuyez sur <kbd>ENTER</kbd>. Modifiez le nom (jusqu'à 12 caractères) et appuyez sur <kbd>ENTER</kbd> pour enregistrer ou sur <kbd>BREAK</kbd> pour annuler. OUIJA! annonce le changement dans le lobby pendant que vous restez connecté. Pour reprendre le nom de la cartouche, videz le champ et appuyez sur <kbd>ENTER</kbd>.

Si deux contacts portent le même nom, leurs lignes affichent des badges distincts, par exemple `ALEX·0A` et `ALEX·0B`. Un contact qui porte votre propre nom reçoit aussi un badge. Le même badge suit le contact dans la notification de demande et dans le titre de la discussion.

**Dire bonjour**

1. Attendez les trois étapes de connexion. L'en-tête passe à `ONLINE` et votre nom apparaît sous le logo.
2. Allez sur un contact avec <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> et appuyez sur <kbd>ENTER</kbd>. La première fois, cela envoie une demande de discussion.
3. Quand la discussion s'ouvre, le titre affiche les deux noms, comme `IGNACIO & FELISSA`. Tapez votre message et appuyez sur <kbd>ENTER</kbd>.

**S'il ne démarre pas**

| Message | Que faire |
|---|---|
| `No Spectranext. Press ENTER to retry` | La cartouche n'a pas été trouvée. Vérifiez-la et appuyez sur <kbd>ENTER</kbd>. |
| `No free SRAM. Power off and reload` | OUIJA! a besoin de 18 des 20 pages mémoire que la cartouche a de libres après un démarrage à froid. Le recharger libère les pages du chargement précédent, mais un autre programme peut encore en occuper. Éteignez puis rallumez, et chargez-le avant toute autre chose. |
| `Firmware has no MATCH identity` | Mettez à jour le firmware de la cartouche. |
| `Saved lists unreadable; retry ONLINE` | Les amis, les blocages, les réglages et les noms enregistrés résident dans le stockage XFS de la cartouche, emplacement 0 (`/OUIJAZX.FAV`, `/OUIJAZX.BLK`, `/OUIJAZX.CFG`, `/OUIJAZX.NAM`, `/OZFR00.NAM`..`/OZFR1F.NAM`). Vérifiez qu'il est disponible, ou sauvegardez puis supprimez les fichiers corrompus, et choisissez `STATUS` > `ONLINE`. |

## Commandes

Sur le 48K à touches en caoutchouc, <kbd>EDIT</kbd> correspond à <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>, les flèches <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> à <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>, <kbd>BREAK</kbd> à <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd> et <kbd>DELETE</kbd> à <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>. Ci-dessous, <kbd>CS</kbd> signifie <kbd>CAPS SHIFT</kbd>.

| Touche | Dans la liste de contacts | Dans l'éditeur de discussion |
|---|---|---|
| <kbd>EDIT</kbd> | Ouvrir ou fermer le menu | Ouvrir ou fermer le menu |
| <kbd>↑</kbd> <kbd>↓</kbd> | Déplacer la sélection | Faire défiler l'historique de la discussion |
| <kbd>←</kbd> <kbd>→</kbd> | Page précédente ou suivante | Déplacer le curseur dans votre brouillon |
| <kbd>ENTER</kbd> | Ouvrir la discussion, ou envoyer une demande de discussion | Envoyer le message. Si le brouillon est vide, aller au dernier message |
| <kbd>BREAK</kbd> | | Revenir à la liste de contacts |
| <kbd>DELETE</kbd> | | Effacer le caractère avant le curseur |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | Aller au dernier message |
| <kbd>CS</kbd>+<kbd>2</kbd> | Sélectionner une demande en attente, sinon aller au dernier contact ayant des messages non lus ou revenir à la discussion précédente | Idem |
| <kbd>Y</kbd> / <kbd>N</kbd> | Accepter ou refuser la demande de discussion sélectionnée | |

L'historique défile aussi avec <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> ou <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd>, et <kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> ou <kbd>E</kbd> revient au dernier message.

### Le menu

<kbd>EDIT</kbd> l'ouvre. <kbd>←</kbd> <kbd>→</kbd> changent de groupe, <kbd>↑</kbd> <kbd>↓</kbd> parcourent ses actions, <kbd>ENTER</kbd> exécute celle qui est affichée, <kbd>EDIT</kbd> ou <kbd>BREAK</kbd> le ferme.

| Groupe | Actions |
|---|---|
| `STATUS` | `ONLINE` ou `DISCNT`, `AWAY`, `BUSY` |
| `USER` | `ADDFAV` ou `REMFAV`, `BLOCK` ou `UNBLCK`, `FORGET`, `CLOSE`. Elles agissent sur le contact sélectionné. |
| `VIEW` | `ALL`, `FAVS` |
| `THEME` | `SPCTNX`, `TERMNL`, `COMNDR`, `ALTOX` |
| `CONFIG` | Réglages, sons, amis enregistrés et contacts bloqués |
| `INFO` | `HELP`, `ABOUT` |

`CLOSE` libère une discussion et efface son historique et son brouillon. `FORGET` retire en plus le contact de votre liste. `BLOCK` garde le contact visible et arrête ses messages et ses demandes.

## Nouveautés

Chaque version a ici sa propre entrée. La liste complète, au format [Keep a Changelog](https://keepachangelog.com/fr/1.1.0/), se trouve dans le [journal des modifications](CHANGELOG.md) (en anglais).

### 1.0.0 · 2026-12-11

La première version publiée.

- **Lobby et présence.** Jusqu'à 128 contacts, groupés et mis à jour en direct. En ligne, absent et occupé.
- **Demandes de discussion.** Une discussion ne commence que si les deux côtés sont d'accord. Les demandes attendent jusqu'à une minute et obtiennent toujours une réponse.
- **12 discussions de 128 lignes chacune.** L'historique réside dans la mémoire de la cartouche et chaque discussion restaure son brouillon et sa position de lecture.
- **Amis et bloqués** enregistrés sur la cartouche, 32 de chaque.
- **Votre propre nom.** Jusqu'à 12 caractères, défini depuis CONFIG et annoncé au lobby. Le titre de la discussion affiche les deux noms.
- **Noms identiques distingués.** Les contacts qui partagent un nom reçoivent un badge comme `ALEX·0A`.
- **CONFIG.** Fuseau horaire, présence au démarrage, filtre, thème, sons et logo de démarrage facultatif. Enregistrez les réglages pour les réutiliser au prochain lancement.
- **Démarrage néon.** Le logo s'allume en clignotant pendant le chargement du client.
- **Sons.** Signaux du beeper pour la connexion, les demandes, les favoris et les messages.
- **Quatre thèmes**, changés en direct.
- **Repère de défilement.** Quatre points sur le cadre de la discussion indiquent votre position pendant que l'historique défile.
- **Aide et À propos** sur la machine.

## Fonctionnement

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>service public")]
    A -->|"HTTPS : lobby, présence, mise en relation"| M
    B -->|"HTTPS"| M
    A <-->|"UDP : messages, accusés de réception, keep-alives"| B
```

Chaque machine s'annonce au service public MATCH de Spectranext en HTTPS et récupère la liste des autres présents. Dès que quelqu'un demande une discussion, MATCH renvoie immédiatement aux deux pairs l'adresse IP publique et le port UDP de l'autre (trouvés avec STUN) — avant tout accord par Y/N et même si le demandeur est bloqué —, tandis que le client n'ouvre la discussion et n'accepte les messages qu'une fois que vous appuyez sur Y. Dès lors, les messages vont directement d'un Spectrum à l'autre en UDP, chacun confirmé par un accusé de réception.

Il n'y a pas de serveur OuijaZX. Cela garde les choses simples, et cela fixe les limites :

- **Pas de chiffrement entre pairs, ni d'identités vérifiées.** MATCH achemine ; il n'authentifie pas. Un blocage arrête les demandes normales, pas quelqu'un qui falsifie son numéro de série, et un favori usurpé peut réécrire son nom en cache dans XFS.
- **Un chemin UDP direct est nécessaire.** Il n'y a pas de relais. Deux machines derrière le même routeur ne se connectent que si le routeur prend en charge le hairpinning UDP.
- **L'historique dure le temps de la session.** Il réside dans la RAM de la cartouche et disparaît après une extinction ou une réinitialisation. Les amis, les blocages, les réglages et les noms enregistrés restent sur l'emplacement 0 XFS.
- **Pas de boîte aux lettres hors ligne.** Les deux côtés doivent être en ligne.
- **Vous pouvez taper 118 caractères** sur les deux lignes de saisie. Une fois qu'elles sont pleines, effacez un caractère pour faire de la place. Les messages reçus peuvent contenir jusqu'à 120 caractères. Les messages s'affichent en majuscules et l'interface est en anglais.

## Compiler depuis les sources

Il vous faut Python 3.11, GNU make, [z88dk](https://github.com/z88dk/z88dk) dans votre `PATH` et une copie de travail du [SDK SpectraNext](https://github.com/IgnacioMonge/SpectraNext) qui contient le commit `7b5440e` (SDK 0.15.0).

```sh
python tools/build.py --spectranext ../SpectraNext
```

Le résultat est `build/OuijaZX.tap`, le même fichier pour la cartouche et pour l'émulateur. `--name`, `--service`, `--stun`, `--stun-port` et `--utc-offset` permettent de le personnaliser.

Le [guide de développement](docs/desarrollo.md) (en espagnol) couvre l'émulateur FuseX patché, la boucle de test sans frappe au clavier, les pairs de test et les suites de tests.

## Documentation

| Document | Contenu |
|---|---|
| [Journal des modifications](CHANGELOG.md) | Ce qu'apporte chaque version, au format Keep a Changelog. En anglais. |
| [Guide de développement](docs/desarrollo.md) | Compilation, émulateur, boucle de test et vérification. En espagnol. |
| [Dossier produit](specs/ouijazx.md) | Exigences, décisions, mesures et couverture. En espagnol. |
| [Notes sur le backend Spectranext](docs/spectranext-backend.md) | Ce que fait la cartouche et quels appels sont bloquants. En anglais. |
| [Code tiers](THIRD_PARTY.md) | Provenance et licences des composants réutilisés. En espagnol. |

## Crédits

OUIJA! s'appuie sur des travaux antérieurs :

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)** : le moteur de rendu de l'écran, la barre de notifications et le lecteur de clavier.
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)** : le moteur du menu du bas et le sélecteur du lobby.
- **Bow Commander** par Shrek / MB Maniax : la police de 64 colonnes.
- **Ikkle-4** par Jack Oatley : la police de 4 pixels du menu et des notifications.
- **ZX0** par Einar Saukas : la compression du cadre de l'écran et des overlays de code.
- **Spectranext** : la cartouche, son firmware et son SDK, et le service public MATCH.
- **[FuseX](https://github.com/speccytools/fusex)** : l'émulateur utilisé pour les tests.

Les révisions, les licences et ce qui a été adapté figurent dans [THIRD_PARTY.md](THIRD_PARTY.md).

## Licence

Copyright © 2026 M. Ignacio Monge García.

OUIJA! est un logiciel libre sous la [licence publique générale GNU, version 2](LICENSE) (GPL-2.0-only).

<div align="center">
<br>
<sub>OUIJA! est le nom sur la bannière. OuijaZX est le nom de développement, utilisé par les binaires et les fichiers.</sub>
</div>
