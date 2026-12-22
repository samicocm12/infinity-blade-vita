# Infinity Blade – PS Vita

*[English version](README.md)*

![Le château, au début du jeu](docs/images/castle.jpg)

Portage du premier **Infinity Blade** sur PS Vita. Le moteur de la version Android tourne directement sur la console : un chargeur le place en mémoire, lui fournit les fonctions Android qu'il attend, et traduit ses graphismes avec [vitaGL](https://github.com/Rinnegatamante/vitaGL).

> **Les fichiers du jeu ne sont pas fournis.** Il vous faut votre propre copie de la version Android. Les demandes de lien resteront sans réponse.

| | |
|---|---|
| ![Combat](docs/images/fight.jpg) | ![Sort de foudre](docs/images/magic.jpg) |
| ![Combat contre un géant](docs/images/giant.jpg) | ![Écran du personnage](docs/images/character.jpg) |

*Ces quatre images et celle du haut viennent d'un essai sur PC, avec le même programme et les mêmes fichiers. Celles prises sur une vraie Vita sont plus bas.*

## Ce que le portage apporte

- Le jeu complet : château, Dieu Roi, donjon, générations suivantes, mode Arène « Survie », magie, équipement, trésors.
- **Écran tactile et boutons**, en même temps ou au choix.
- Un menu **COMMANDES** ajouté au jeu : chaque bouton peut recevoir l'action que vous voulez.
- Limite d'images au choix : **30, 60, 90 ou 120 images/s**.
- Le jeu prend la langue de la console, ou celle choisie dans ses options (menus et textes, menu COMMANDES compris ; les voix restent en anglais).
- Musique et effets sonores.

## Installation

### 1. Préparer la console

Il faut une Vita ou une PS TV modifiée (HENkaku / Ensō, voir [vita.hacks.guide](https://vita.hacks.guide)), avec environ **1,5 Go libre** sur la carte mémoire.

#### A. Installer kubridge

Téléchargez `kubridge.skprx` sur [sa page](https://github.com/bythos14/kubridge/releases) et copiez-le dans `ur0:tai/`.

Ajoutez ensuite cette ligne sous `*KERNEL` dans `ur0:tai/config.txt` :

```
ur0:tai/kubridge.skprx
```

#### B. Extraire libshacccg.suprx

Installez et lancez [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases), qui l'extrait de votre console.

Le fichier doit se trouver dans `ur0:data/`.

#### C. Redémarrer la console

*Facultatif :* [PSVshell](https://github.com/Electry/PSVshell) permet de monter le processeur à 500 MHz. Le jeu est plus fluide ainsi.

---

### 2. Récupérer les fichiers du jeu

Il faut l'APK Android **« Dev Build » 1.0.12**, et lui seul :

| | |
|---|---|
| Identifiant de l'application | `com.chair.infinityblade.dev` |
| Taille | 1 160 273 125 octets |
| SHA-256 | `D0B2334720319C8F90F0A4B8F5A600853B01E78C9FE5C3E6603FD705AB38F5D7` |

L'autre version Android 1.0.12 (« Release »), la version PC et le `.ipa` de l'iPhone ne conviennent pas. Le programme de l'étape 3 vérifie le fichier avant de commencer.

**Le jeu est installé sur votre téléphone ?** Activez le débogage USB, branchez le téléphone au PC, puis, avec [adb](https://developer.android.com/tools/adb) :

```
adb shell pm path com.chair.infinityblade.dev
adb pull /le/chemin/affiché/base.apk InfinityBlade.apk
```

(Recopiez le chemin affiché, sans le mot `package:`.)

Pas besoin de vérifier le fichier vous-même : l'étape suivante s'en charge.

---

### 3. Préparer les fichiers pour la Vita (PC Windows)

La Vita ne sait pas lire les textures de la version téléphone. Un petit programme les convertit et range tout au bon endroit.

Il ne modifie pas votre APK et ne télécharge rien. Il faut **5 Go libres** sur le PC.

#### A. Télécharger ce dépôt

Bouton vert **Code** en haut de la page, puis **Download ZIP**.

#### B. Le décompresser

Clic droit sur le ZIP, puis **Extraire tout**.

Choisissez un emplacement court, par exemple `C:\Games\ib1`.

#### C. Mettre votre APK dans le dossier `apk`

Ouvrez le dossier décompressé jusqu'à voir ceci :

```
infinity-blade-vita-main/
├── apk/         <- votre APK va ici
├── tools/
├── README.md
└── ...
```

Le nom de l'APK n'a pas d'importance.

#### D. Ouvrir PowerShell dans ce dossier

PowerShell est la fenêtre de commandes fournie avec Windows.

1. Revenez dans `infinity-blade-vita-main`, le dossier qui contient `apk`.

2. Cliquez dans la **barre d'adresse**, en haut de la fenêtre.

3. Tapez seulement le mot `powershell`, puis appuyez sur **Entrée**.

Une fenêtre bleue ou noire s'ouvre. Sa dernière ligne finit par `infinity-blade-vita-main>`.

#### E. Coller la commande

Copiez cette ligne, collez-la **dans cette fenêtre** (clic droit, ou Ctrl + V), puis appuyez sur **Entrée**. Il n'y a rien à y changer :

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
```

- `prepare.ps1` est le programme qui fait le travail.

- `-ExecutionPolicy Bypass` autorise Windows à le lancer pour cette fois, sans changer aucun réglage de votre PC.

#### F. Laisser tourner

Comptez environ **15 minutes** sur un PC portable de 2017 (Core i7-7700HQ).

La fenêtre passe par quatre étapes, de `1/4` à `4/4`. La deuxième est la plus longue ; une ligne montre l'avancement toutes les 15 secondes.

Si vous fermez la fenêtre, refaites D et E : le programme reprend où il en était.

#### G. C'est fini

Quand `Done` s'affiche, le dossier `for-the-vita` s'ouvre tout seul.

Il contient le dossier **`ib1`** : c'est lui qu'il faut copier sur la Vita.

#### Si ça ne marche pas

| Ce que vous voyez | Que faire |
|---|---|
| `there is no APK in the folder` | Mettez l'APK dans `apk`, puis relancez la commande. |
| `This is not the version this port was made for` | Ce n'est pas le bon APK, voir l'étape 2. |
| `Not enough free space` | Libérez 5 Go sur ce disque. |
| Le fichier `prepare.ps1` n'existe pas | PowerShell n'est pas ouvert dans le bon dossier : refaites D. |
| La fenêtre se ferme tout de suite | Ne double-cliquez pas sur `prepare.ps1`. Ouvrez d'abord PowerShell (D), puis collez la commande dedans (E). |

*Pour choisir vous-même les dossiers*, ajoutez ceci à la fin de la commande :

```
-Apk "C:\Games\InfinityBlade.apk" -Out "C:\Games\ib1-vita"
```

---

### 4. Copier sur la Vita

#### A. Copier les fichiers du jeu

Avec VitaShell (USB ou FTP), copiez le dossier `ib1` (celui de `for-the-vita`) dans `ux0:data/`.

Vous devez avoir :

```
ux0:data/ib1/
├── libIB1.so
└── files/UnrealEngine3/
    ├── textures.bin
    ├── textures.tbl
    ├── Engine/
    ├── SwordGame/
    └── music/
```

#### B. Installer le portage

Copiez `InfinityBlade.vpk` (page **Releases** de ce dépôt) sur la console et installez-le avec VitaShell.

#### C. Lancer le jeu

Le démarrage prend **environ une minute** : le logo vitaGL tourne, puis l'écran reste noir un moment. C'est normal.

![La page de lancement sur la Vita](docs/images/launch-vita.jpg)

## Commandes

L'écran tactile marche toujours, exactement comme sur téléphone. Réglages de départ des boutons :

| Bouton | En combat | Hors combat |
|---|---|---|
| △ ○ ✕ □ | coup vers le haut, à droite, vers le bas, à gauche | ○ : accélérer la scène (tenir) |
| Sticks | coup dans l'une des 12 directions | stick droit : caméra |
| L / R | esquive à gauche / à droite | accélérer la scène (tenir) |
| ↓ | bouclier (tenir) | – |
| ← | super attaque | – |
| → | magie | – |
| SELECT | infos sur l'ennemi | – |
| START | pause | pause / accélérer |

**Lancer un sort :** appuyez sur →, puis dessinez le signe au doigt ou avec un stick. Un coup reçu pendant le dessin annule le sort.

**Duel de force :** appuyez vite et plusieurs fois sur △ ○ ✕ □.

**Fin de combat :** ✕, ou un bouton qui accélère, termine le décompte des récompenses, puis passe à la suite.

### Changer les boutons

Dans le jeu : icône du haut (ou START), **OPTIONS**, puis **COMMANDES**.

![Le menu COMMANDES sur une vraie Vita, en anglais](docs/images/controls-vita.jpg)

*Sur une vraie Vita, avec le jeu en anglais. Ici, le joueur a aussi mis la magie sur ↑ ; au départ, ce bouton ne fait rien.*

1. Choisissez l'onglet **EN COMBAT** ou **HORS COMBAT**.
2. Touchez un bouton de la liste, ou allez dessus avec les flèches et appuyez sur ✕.
3. Choisissez son action : coups droits ou en diagonale, esquives, bouclier, super, magie, infos, pause, ou aucune ; hors combat, accélérer une scène ou regarder autour de soi.

**PAR DÉFAUT** remet les réglages de départ, **BOUTONS : OUI / NON** coupe tous les boutons. Vos choix sont gardés dans `ux0:data/ib1/controls.cfg`.

Dans les menus du jeu et pour avancer vers un repère, il faut toucher l'écran : il n'y a pas de curseur aux boutons.

## Fluidité

![Le jeu sur une vraie Vita, à 60 images/s](docs/images/game-vita.jpg)

*Sur une vraie Vita, réglée sur 60 images/s. Le compteur en haut à gauche est celui de PSVshell, pas celui du jeu.*

Mesuré en jouant sur une vraie Vita, processeur à 500 MHz avec PSVshell, par tranches de 5 secondes :

| Réglage | Résultat |
|---|---|
| 60 images/s | 352 tranches sur 365 à 58 images/s ou plus |
| 120 images/s | proche de 120 la plupart du temps, 63 au plus bas sur une partie de 6 minutes |

L'écran de la Vita affiche 60 images/s. Le réglage 120 ne montre donc pas plus d'images, mais **le jeu réagit plus vite au doigt**. Le réglage 90 est un compromis. Les creux arrivent surtout juste après un chargement.

Ces mesures datent d'une version un peu plus ancienne que la 1.00, qui affiche en plus des effets de magie. À 444 MHz, le réglage normal du portage, le jeu est moins fluide.

## Limites connues

- Pas de multijoueur ni de classements en ligne.
- Textures recompressées : léger écart avec l'original, surtout sur les dégradés.
- Pas encore vérifiés : mise en veille puis reprise, retour au jeu après le bouton PS, très longues parties, PS TV.

## En cas de problème

| Ce que vous voyez | À vérifier |
|---|---|
| Le jeu se ferme tout de suite | `kubridge.skprx` est bien sous `*KERNEL`, et la console a redémarré ; `ux0:data/ib1/libIB1.so` existe |
| Fermeture ou écran noir après le logo | `libshacccg.suprx` est dans `ur0:data/` ; attendez une minute entière |
| Il manque des images ou le jeu plante en chargeant | la copie était incomplète : recopiez le dossier `ib1` |
| « This is not the version this port was made for » | ce n'est pas le bon APK, voir l'étape 2 |

Si le jeu s'arrête sur une erreur, il l'écrit dans `ux0:data/ib1/error.txt`.

**Sauvegarde :** `ux0:data/ib1/files/UnrealEngine3/SwordSave.bin`. Copiez-la avant une mise à jour. Supprimer le jeu de l'écran d'accueil ne l'efface pas.

## Compiler

Il faut [VitaSDK](https://vitasdk.org) en version **[softfp](https://github.com/vitasdk-softfp)** avec ses paquets (vitaShaRK, SceShaccCgExt, taihen, kubridge, mathneon, opensles, libsndfile, lame, mpg123, opus, libvorbis, libogg, flac, zlib), plus git, make et cmake. Essayé sous Windows avec MSYS2.

```bash
export VITASDK=/chemin/vers/vitasdk
./build.sh          # version à jouer
./build.sh dev      # avec journal, mesures et joueur automatique de test
```

`build.sh` télécharge la base so-loader à la version exacte utilisée, applique les changements de `patches/`, compile vitaGL puis le portage. Résultat : `build/InfinityBlade.vpk`.

| Dossier | Contenu |
|---|---|
| `source/` | le chargeur : démarrage, textures, son, boutons, menu COMMANDES |
| `tools/` | préparation des fichiers du jeu |
| `apk/` | vide : la place de votre APK |
| `patches/` | nos changements dans vitaGL et FalsoNDK |
| `assets/` | images et lettres du menu, page de lancement |

## Remerciements

- **Chair Entertainment** et **Epic Games**, pour le jeu.
- **Andy « TheFloW » Nguyen**, pour la méthode so-loader.
- **Volodymyr Atamanenko**, pour [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate) et [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI).
- **Rinnegatamante**, pour [vitaGL](https://github.com/Rinnegatamante/vitaGL), vitaShaRK, [so_util](https://github.com/Rinnegatamante/so_util) et ShaRKBR33D.
- **elliencode**, pour [FalsoNDK](https://github.com/elliencode/FalsoNDK).
- **bythos14**, pour [kubridge](https://github.com/bythos14/kubridge).
- L'équipe de **VitaSDK**.
- **Tokyoship**, pour le [dessin de la Vita](https://commons.wikimedia.org/wiki/File:PlayStation_Vita_illustration.svg) du menu, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), réduit.

## Licence

Le code de ce dépôt est sous licence MIT, voir [LICENSE](LICENSE). Les bibliothèques gardent la leur (vitaGL : LGPL 3).

Infinity Blade, son nom, son logo et ses images appartiennent à Epic Games. Projet de fan, sans lien avec Epic Games, Chair Entertainment ou Sony, et sans but commercial.
