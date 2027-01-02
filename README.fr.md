# EspOS

*Cette documentation en français correspond à une compilation en français : `EOS_LANG=fr tools/build.sh os …` (voir [README.md](README.md), section « Languages »). Les versions publiées sur GitHub sont en anglais.*

Socle réutilisable pour ESP32, ESP32-S3 et ESP32-P4 : shell de type Unix sur USB et à l'écran, WiFi, page web, interface graphique, et apps lancées depuis la flash ou la carte SD. Version 0.19.0.

![L'interface dans l'émulateur](docs/ecran.png)

**État des tests.** Shell, fichiers, SD, page web, apps, interface et disposition du clavier sont testés dans l'émulateur ESP32 d'Espressif (`tests/test_qemu.py`). L'émulateur n'a pas de radio : le WiFi y est remplacé par un réseau simulé, et le firmware de la M5Stack s'y arrête au démarrage du WiFi. L'écran, les boutons et les faces de la M5Stack n'y existent pas non plus. Le vrai WiFi et la M5Stack elle-même ne sont donc pas encore testés. Les versions ESP32-S3, Open Nextion (ONX3248G035, ONX2432G028) et LilyGO T-HMI sont seulement compilées ; leur interface tactile est testée avec `qemu_large`. Les deux cartes ESP32-P4 (Guition JC1060P470C et JC4880P443C) sont aussi seulement compilées, et aucun émulateur ne les couvre : seule l'interface à leurs tailles a été vue, sur celui de l'ESP32.

## Installer depuis le navigateur

Sur un ordinateur avec Chrome ou Edge : <https://lstux.github.io/EspOS/>. La page installe la version stable ou une version de test, garde les réglages lors d'une mise à jour, et contient un terminal série pour taper les commandes.

GitHub travaille en deux temps, visibles dans l'onglet Actions :

- **Validation**, à chaque push sur `main` ou sur une PR : lance tous les tests et compile une carte par puce (`"quick"` dans `site/devices.json`). Si tout passe, le firmware rejoint la page de flash comme version de test, au nom de la PR ou de `main`. Pour essayer une autre carte, la lancer à la main (« Run workflow ») sur la branche, avec le nom des cartes, par exemple `t_hmi onx3248g035`, ou `all`.
- **Publication**, lancée à la main sur `main` : compile toutes les cartes, lance les tests et crée une [release](https://github.com/lstux/EspOS/releases), qui devient la version stable de la page de flash.

## Installer sur une M5Stack Core avec esptool

Il faut Python et `pip install esptool`. Remplace `PORT` par le port série (`COM5`, `/dev/ttyUSB0`, `/dev/cu.usbserial-…`).

1. Lire la taille de la flash :

       esptool --port PORT flash-id

   « Detected flash size: 16MB » : prendre `espos-m5stack_core.bin`. 4MB : prendre `espos-m5stack_core_4mb.bin`.

2. Facultatif : sauvegarder le firmware actuel, qui sera remplacé (plusieurs minutes) :

       esptool --port PORT read-flash 0 ALL sauvegarde.bin

3. Installer EspOS. Cela efface aussi les réglages d'une version précédente :

       esptool --port PORT --baud 460800 write-flash 0 espos-m5stack_core.bin

4. Décompresser `sd.zip` à la racine d'une carte SD en FAT32, puis l'insérer carte éteinte.

5. Ouvrir un terminal série à 115200 bauds (PuTTY, `screen PORT 115200`, `python -m serial.tools.miniterm PORT 115200`) et appuyer sur le bouton reset. Au premier démarrage, la partition `/data` est formatée, puis le mot de passe web s'affiche.

## Vérifier sur la carte

| Commande | Résultat attendu |
|---|---|
| `info` | modèle, flash, RAM libre. **Me renvoyer ce texte**, surtout la ligne « App code » |
| `ls /sd/bin` | `hello.elf`, `hello.bin`, `keys.elf` et `snake.elf` |
| `snake` | le jeu à l'écran, qui avance sans trace ni clignotement ; appui long sur le bouton du milieu pour quitter |
| `mkdir -p /sd/t/a`, `cp /sd/bin/hello.elf /sd/t/a`, `rm -r /sd/t` | aucune erreur |
| `wifi scan` | les réseaux 2,4 GHz alentour |
| `wifi connect "Nom du réseau" "mot de passe"`, puis `wifi status` | une adresse IP |
| `reboot`, puis `wifi status` après quelques secondes | reconnecté tout seul |
| `http://ADRESSE_IP/` dans un navigateur | demande le compte `admin` et le mot de passe (`passwd` le réaffiche) |
| `hello un deux` | « Hello from… », puis retour au shell |
| `app run /sd/bin/hello.bin` | copie l'image, redémarre sur l'app ; un reset ramène à EspOS |
| l'écran | le menu d'accueil s'affiche, avec des couleurs normales (fond noir, sélection verte) |
| les 3 boutons | gauche et droite déplacent la sélection, celui du milieu valide. En appui long : retour à gauche, accueil au milieu, apps récentes à droite |
| `keys`, avec une face branchée | « Face keyboard » pour le clavier et la calculatrice, « Face gamepad » pour le gamepad |

Sans réseau enregistré, ou après 5 échecs de connexion, la carte crée son propre réseau `EspOS-XXXX`. Son mot de passe est celui de la page web.

La page web de la carte (`http://ADRESSE_IP/`) règle le WiFi, le nom, l'heure et les broches libres, gère les fichiers de `/data` et `/sd` (envoyer, télécharger, modifier un texte, renommer, supprimer, créer un dossier) et lance les apps de `/data/bin` et `/sd/bin` en affichant leur texte. Une app lancée depuis la page ne reçoit rien sur son entrée standard ; elle lit les touches de la carte. On ne peut pas l'arrêter depuis la page.

Elle est aussi à l'adresse `http://espos.local/`, sauf si le nom a été changé. L'heure vient de `pool.ntp.org` dès que la carte a Internet.

| Commande | Effet |
|---|---|
| `gpio` | les broches utilisables ; celles de l'écran, de la SD, des faces et de la flash sont refusées |
| `gpio 26 up`, `gpio 26 down` | sortie, à l'état haut ou bas |
| `gpio 26 in`, `gpio 26 in up`, `gpio 26 in down` | entrée, sans tirage, ou tirée vers 3,3 V ou la masse |
| `gpio 26 pwm 7.5 50` | PWM : rapport en %, puis fréquence en Hz (1000 par défaut) |
| `gpio 26 off` | libère la broche ; un redémarrage les libère toutes |
| `wget https://example.org/fichier.txt` | télécharge le fichier dans le dossier courant, en http ou https, certificat vérifié. Ctrl+C ou Échap arrête. Absent du firmware M5Stack 4 Mo |
| `wget -O /data/bin/jeu.elf URL`, `wget -O - URL` | choisit le fichier, ou affiche le contenu |
| `ping example.org`, `ping -c 10 192.168.1.1` | teste qu'une machine répond (4 essais par défaut, `-c 0` jusqu'à l'arrêt, `-W` fixe le délai en ms). Ctrl+C ou Échap arrête |
| `nmap`, `nmap -p 22,80,443` | liste les machines du réseau local (par ARP, donc aussi celles qui ignorent le ping), avec leur adresse MAC ; `-p` teste aussi des ports TCP sur chacune (16 au plus). Au plus le /24 autour de l'adresse de la carte |
| `hostname salon` | change le nom : `http://salon.local/` |
| `ntp SERVEUR`, `ntp off` | change le serveur de temps, ou arrête la synchronisation |
| `timezone CET-1CEST,M3.5.0,M10.5.0/3` | change le fuseau horaire (celui de Paris par défaut) |

L'écran fait la même chose : Réglages, « GPIO » liste les broches libres avec leur état, et en ouvre une pour en faire une entrée, une sortie ou un PWM. En PWM, le rapport cyclique part de 0 % et avance par pas de 10 %, ou se tape au clavier, comme la fréquence.

Les apps ont les mêmes fonctions : `components/eos_gpio/include/eos_gpio.h`.

La page est en HTTP : le mot de passe circule sans chiffrement sur le réseau local. Ne pas l'exposer sur Internet.

## L'écran et les faces

L'interface suit celle d'Android : barre d'état en haut (heure, carte SD, niveau du WiFi, batterie), accueil avec des icônes, et barre de navigation juste au-dessus des trois boutons. Les symboles ◁ ○ ▢ sont l'appui long, le texte gris l'appui court. ▢ ouvre les apps récentes et les réglages rapides (WiFi, luminosité). L'adresse et le mot de passe de la page web sont dans Réglages, « À propos de la carte ». Une app marquée d'une flèche ronde est une image complète : elle redémarre la carte.

**Fichiers et éditeur de texte.** « Fichiers », sur l'accueil, liste les dossiers de la carte, ouvre un fichier texte ou en crée un ; `edit notes.txt` dans un shell l'ouvre aussi à l'écran. On tape avec une face, un clavier Bluetooth ou au doigt ; avec les boutons, gauche et droite changent de ligne et OK ouvre le clavier à l'écran. « Retour » propose d'enregistrer les changements, et un écran tactile a aussi un bouton pour cela. Revenir à l'accueil ne les perd pas : « Fichiers » montre alors ce fichier en premier. L'écran accepte des textes en UTF-8 jusqu'à 8 Ko, car chaque touche parcourt tout le texte ; la page web, jusqu'à 256 Ko. Les fins de ligne (Windows ou Unix) sont gardées.

![Les fichiers et l'éditeur](docs/editeur.png)

**Calculette et démineur.** Les deux font partie du système : dans « Apps », et sur l'accueil quand il y a de la place. Ils gardent leur état quand on les quitte, jusqu'au redémarrage de la carte.

- Calculette : `×` et `÷` passent avant `+` et `-`, les parenthèses sont acceptées, et `50+10%` donne 55. Elle prend aussi les touches d'un clavier ou de la face calculatrice.
- Démineur : la grille remplit l'écran, avec trois niveaux. La première case n'est jamais à côté d'une mine. Au doigt, un toucher ouvre une case et un toucher long pose un drapeau ; le bouton au drapeau fait poser les drapeaux d'un toucher court. Avec les boutons, gauche et droite se déplacent, OK ouvre, et OK maintenu pose un drapeau, ou quitte le jeu depuis une case ouverte. Au clavier, `F` pose un drapeau et `N` recommence. OK sur un chiffre dont tous les drapeaux sont posés ouvre les cases autour.

![La calculette et le démineur](docs/calculette-demineur.png)

**Images.** Sur les grands écrans avec PSRAM (les cartes ESP32-P4) : les fichiers JPEG et BMP de la carte SD et de `/data`, ajustés à l'écran et tournés comme l'indique l'appareil photo. Glisser, toucher un côté ou utiliser les flèches pour passer à la suivante, toucher le milieu pour cacher le nom. En ouvrir une depuis « Fichiers » fait défiler celles de son dossier. Les JPEG progressifs, les PNG et les fichiers de plus de 16 Mo ne sont pas affichés.

**Dessin.** Une planche à dessiner pour les écrans tactiles, dans « Apps ». Elle a besoin de PSRAM pour l'image (deux copies, dont une pour annuler) : elle n'apparaît donc que sur les cartes qui en ont, comme les ESP32-P4. Neuf couleurs, trois tailles de pinceau, une gomme, un niveau d'annulation, et « Effacer » (qu'on peut annuler). « Enregistrer » écrit un BMP en 24 bits, `paint-AAAAMMJJ-HHMMSS.bmp` (`paint-001.bmp`... si l'heure n'est pas réglée), dans `/sd/paint`, ou dans `/data/paint` sans carte SD ; la page web le télécharge. Le dessin reste quand on quitte l'app, jusqu'au redémarrage de la carte.

Sans clavier, OK sur un champ de texte ouvre un clavier AZERTY à l'écran. `screen 0` à `screen 100` règle la luminosité.

| | Se déplacer | Valider | Retour | Accueil | Apps récentes |
|---|---|---|---|---|---|
| Boutons, dans l'interface | gauche, droite | milieu | gauche, appui long | milieu, appui long | droite, appui long |
| Boutons, dans une app ou sur le clavier à l'écran | gauche, droite (se répètent) | milieu | milieu, appui long | | |
| Clavier | Fn + K, M, N, $ | Entrée | Alt + effacer | | |
| Gamepad | croix | A | B | Start | Select |

**Écran tactile** (Open Nextion). Les symboles ◁ ○ ▢ sont les boutons, et toucher la barre d'état ouvre les réglages rapides. Toucher un champ de texte ouvre le clavier. Dans le terminal, glisser fait défiler le texte et un toucher montre ou cache le clavier, dont les flèches rappellent les commandes précédentes. Dans les apps, un toucher vaut OK, un glissement vaut une flèche et un appui long vaut retour ; une app peut aussi lire la position avec `eos_touch_read()`. Le bouton BOOT ramène à l'accueil, ou ouvre les apps récentes en appui long. `touch` affiche les positions touchées.

![L'interface tactile en 480x320](docs/tactile.png)

**Portrait.** Sur les écrans tactiles, Réglages, « Orientation » choisit paysage ou portrait, tout comme `screen portrait` suivi de `reboot`. La carte redémarre pour tourner l'écran ; si un texte de l'éditeur n'est pas enregistré, les Réglages demandent de l'enregistrer d'abord. La calibration d'un écran résistif reste valable dans les deux sens. En portrait, le côté gauche de l'image en paysage se retrouve en haut. Les apps qui utilisent `eos_gfx_width()` et `eos_gfx_height()` suivent. La M5Stack reste en paysage, car ses boutons se retrouveraient sur le côté.

![En portrait, en 240x320](docs/portrait.png)

**Batterie.** Le pourcentage est estimé d'après la tension sur les Open Nextion et la T-HMI. Sur USB, la T-HMI ne peut pas mesurer sa batterie : un symbole USB remplace le niveau. Sur la M5Stack il avance par pas de 25 %, et n'apparaît que si la puce de charge répond (ce n'est pas le cas de toutes les séries).

**Bluetooth.** EspOS se connecte aux claviers, souris et manettes Bluetooth LE (pas aux appareils en Bluetooth classique). Réglages, « Bluetooth », ou `bt scan` puis `bt connect 1`, avec l'appareil en mode appairage. Certains claviers demandent de taper le code affiché. L'appareil se reconnecte ensuite seul ; quatre peuvent être enregistrés, et trois connectés en même temps.

- Clavier : AZERTY, ou QWERTY avec `bt layout qwerty`. La touche Windows seule ramène à l'accueil.
- Souris : clic gauche pour valider, droit pour revenir, molette pour défiler. Dans une app, le clic vaut OK.
- Manette : comme le gamepad de la M5Stack (croix ou stick, A, B, Select, Start).

Sur la M5Stack, le Bluetooth prend de la mémoire aux apps : il est désactivé au départ (`bt on`, puis `reboot`). La version pour 4 Mo de flash n'a pas le Bluetooth.

**Couleurs.** Réglages, « Couleurs » propose huit couleurs et un fond sombre ou clair. La commande `theme` fait de même et accepte n'importe quelle couleur, par exemple `theme light #C04020`. Le choix est enregistré. Les apps qui dessinent gardent leurs propres couleurs.

![Trois thèmes](docs/themes.png)

L'interface s'adapte à la taille de l'écran, avec quatre niveaux (`eos_ui_layout()` dans `components/eos_ui/eos_ui.c`) :

| Niveau | Écran | Accueil |
|---|---|---|
| petit | petit côté de moins de 200 pixels, comme 160x160 | les quatre icônes du système |
| standard | comme 320x240 | en plus, l'heure, la date et une ligne d'apps |
| grand | à partir de 480x320 | en plus, l'état du réseau et de la mémoire, et davantage d'apps |
| très grand | à partir de 800x480 | grandes icônes et grands textes, accueil en pages à faire glisser avec un fond d'écran, et réglages à côté de leur liste en paysage |

![L'accueil sur les trois tailles](docs/tailles.png)

![L'accueil et les réglages en 1024x600](docs/huge.png)

Le quatrième niveau n'est compilé que pour les cartes qui en ont besoin (`EOS_UI_HUGE`), à cause de ses polices. Son fond d'écran demande de la PSRAM.

`qemu_small`, `qemu_large`, `qemu_huge` (1024x600) et `qemu_huge_800` (800x480) sont l'émulateur avec un petit, un grand et deux très grands écrans.

Dans le terminal, les boutons gauche et droite font défiler le texte. Fn + K et Fn + M rappellent les commandes précédentes.

**Clavier AZERTY.** Le clavier d'origine envoie des codes QWERTY. Si la touche marquée A écrit « q », taper `keys layout azerty` sur l'USB. Pour les autres touches :

1. `keys test` affiche le code de chaque touche pressée et ce qu'elle donne.
2. `keys map 0x24 é` change le sens d'un code. Cela marche aussi avec les touches spéciales, par exemple `keys map 0x24 up`.
3. `keys map 0x24` annule ce changement, `keys reset` les annule tous.

Alt + lettre écrit les accents : a à, z â, e é, r è, t ê, u ù, i î, o ô, c ç.

**Calculatrice.** Elle ne se distingue pas d'un clavier. `keys face calculator` active ses touches spéciales : AC revient en arrière et +/- écrit « - ». Un appui long sur = envoie Entrée. `keys face auto` revient à la détection.

## LilyGO T-HMI

Son tactile est résistif. Au premier démarrage, toucher le centre des quatre croix, avec le stylet. Pour recommencer : `calibrate`, les Réglages, ou garder OK appuyé pendant le démarrage. `poweroff`, aussi dans les Réglages, éteint la carte sur batterie. Sur USB elle dort jusqu'à un appui sur OK.

## Guition JC1060P470C et JC4880P443C (ESP32-P4)

Deux écrans tactiles, 7 pouces (1024x600) et 4,3 pouces (800x480). L'ESP32-P4 n'a pas de radio : un ESP32-C6 à côté fait le WiFi et le Bluetooth, avec le firmware ESP-Hosted livré dedans.

**Puce en révision 3.0 ou plus.** L'ESP32-P4 a changé avec sa révision 3.0, et un firmware prévu pour l'une ne démarre pas sur l'autre. La page de flash et les releases n'ont que le firmware pour la révision 3.0 et les suivantes, `jc1060p470_rev3` et `jc4880p443_rev3`. Lire d'abord la révision :

    esptool --port PORT chip-id

Pour « revision v1.3 », ou toute révision avant 3.0, compiler soi-même le firmware avec `jc1060p470` ou `jc4880p443`, comme indiqué dans « Compiler ». GitHub ne vérifie plus que ces deux-là compilent.

| Commande | Usage |
|---|---|
| `screen panel 1`, puis `reboot` | JC1060P470C : la carte a été vendue avec deux dalles. EspOS attend celle marquée « V2 » sur l'étiquette au dos. Si l'image est blanche ou pleine de parasites, taper ceci sur USB pour l'autre. `screen panel 2` revient en arrière |
| `screen flip` | retourne l'image et le tactile. `screen portrait` marche aussi sur les deux cartes |
| `info` | la ligne « WiFi chip » donne la version d'ESP-Hosted dans l'ESP32-C6, ou « no answer » |

Le bouton BOOT ramène à l'accueil. La caméra, le micro, l'Ethernet, le RS485 et le niveau de batterie ne sont pas encore utilisés.

**Son.** Le haut-parleur passe par le codec ES8311. Le volume a un curseur dans les réglages rapides (glisser depuis le haut) et dans les réglages, à côté de la luminosité, et il est gardé. Dans le shell :

| Commande | Effet |
|---|---|
| `sound`, `sound volume 40` | montre l'état, règle le volume (0 à 100) |
| `sound tone 440 1000` | un ton de test, en Hz et en ms |
| `sound play /sd/musique.mp3` | lit un fichier MP3, AAC (.aac, .m4a) ou WAV PCM 16 bits, ou une adresse ; un nombre de secondes ensuite démarre à cet endroit (MP3, .m4a). Ctrl+C ou Échap arrête |

Le MP3 est décodé par [minimp3](https://github.com/lieff/minimp3) (CC0), l'AAC par [FAAD2](https://github.com/knik0/faad2) (GPL-2.0 ou ultérieure), les icônes et pochettes par [stb_image](https://github.com/nothings/stb) (domaine public) : Code from FAAD2 is copyright (c) Nero AG, www.nero.com

**Musique.** Dans « Apps » : les fichiers MP3 et WAV de la carte SD et de `/data`, avec précédent, lecture ou pause, arrêt, suivant et le volume. La lecture continue quand on quitte l'app, et passe au fichier suivant à la fin. Ouvrir un tel fichier depuis « Fichiers » le joue.

**Réveil.** « Réveil » dans « Apps » (cartes avec son) : une heure, les jours, et ce qu'il faut jouer, une station, un fichier de la carte ou des bips, de plus en plus fort. Il sonne par-dessus ce qui est affiché, avec arrêt et neuf minutes de plus ; une station qui ne donne rien est remplacée par les bips. Dans le shell : `alarm 7:30`, `alarm off`. La carte doit rester allumée et connaître l'heure.

**Météo.** Une app du store sur les grands écrans : maintenant, les prochaines heures et six jours pour une ville, Lyon tant qu'on n'en a pas cherché une autre, avec [Open-Meteo](https://open-meteo.com).

**Ranger les icônes.** Sur les grands écrans, un appui long sur une icône du bureau passe en édition : la glisser à la place voulue, la tenir au bord pour la page suivante, ou la lâcher dans la corbeille, qui désinstalle une app de la carte et masque ce qui fait partie du système (« Tout réafficher » la ramène).

**Mise à jour par Wi-Fi.** Sur les cartes 16 Mo, « Mise à jour » dans les réglages, ou `update` puis `update install` dans le shell, apporte la version publiée pour la carte, vérifiée par son SHA-256, et redémarre dessus. Elle s'écrit à côté de celle qui tourne : si elle ne démarre pas, la carte revient seule à la précédente. Une carte flashée avant cela demande un dernier flash par USB, qui garde les réglages et la carte SD mais vide `/data`.

**Store.** Le démineur des grands écrans en fait partie. `store` liste les apps installables par le réseau, `store install snake` en installe une ou la met à jour, `store remove` la retire ; sur les grands écrans, « Store » dans « Apps » fait de même au doigt. Le catalogue de la carte est publié avec chaque release (`store/apps.json`, `tools/store.py`), en https, et chaque fichier est vérifié par son SHA-256. Les apps ont tous les droits sur le système : `store url` sert aux essais.

**Audio.** « Audio » dans « Apps » réunit trois onglets, la musique de la carte, les webradios et les podcasts, au-dessus d'une seule barre : ce qui est lu, précédent, lecture et pause, arrêt, suivant, volume. La lecture continue quand on quitte l'app. À côté de la liste, un spectre bouge avec le son : un toucher passe au vumètre, aux étoiles ou au halo.

**Webradios.** Dans l'onglet « Radio » : des flux MP3, avec arrêt et un curseur de volume. La lecture continue quand on quitte l'app. Les stations sont celles de `radios.txt` sur la carte SD (ou dans `/data`), une ligne `nom | adresse | icône` chacune (l'icône est facultative : une adresse ou un fichier, JPEG, PNG ou GIF) ; sans ce fichier, quelques stations publiques de Radio France et de la radio slovaque. Flux MP3 et AAC ; le HLS et les listes de lecture ne sont pas suivis. Dans le shell, `sound play http://...` fait de même.

**Podcasts.** Dans l'onglet « Podcasts » : les flux de `podcasts.txt` sur la carte SD (ou dans `/data`), une ligne `nom | adresse du flux RSS` chacun, suivie de `| pochette` si on veut (sans le fichier, quelques émissions de Radio France ; une pochette non donnée est celle du flux, une fois ouvert). Les icônes et pochettes sont gardées, réduites, dans `/sd/.cache/art`, puis les 30 derniers épisodes, lus pendant qu'ils se téléchargent (MP3, ou AAC en .m4a comme les publie Radio France). Lecture et pause, arrêt, volume. Un épisode quitté avant la fin reprend où il en était (MP3 et .m4a), et un bouton le recommence.

## Compiler

Avec ESP-IDF 5.5 activé (`. $IDF_PATH/export.sh`) :

    tools/build.sh os m5stack_core                       # ou m5stack_core_4mb, esp32s3, onx3248g035, onx2432g028, t_hmi, jc1060p470_rev3, jc4880p443_rev3, qemu
    tools/build.sh os m5stack_core -p PORT flash monitor
    tools/build.sh elf m5stack_core apps/hello           # module, lancé par le shell
    tools/build.sh standalone m5stack_core apps/hello    # image complète

Les résultats sont dans `build/<carte>/`. Une nouvelle carte se décrit dans `configs/` et `components/eos_core/eos_board.c`. Pour la publier, l'ajouter aussi dans `site/devices.json`.

Tests dans l'émulateur (il faut `qemu-system-xtensa` d'Espressif et `mtools`) : compiler `os` pour `qemu`, `qemu_small`, `qemu_large` et `qemu_huge`, `standalone` (`apps/hello`, `apps/snake`) pour `qemu`, `elf` de `apps/hello`, `apps/keys`, `apps/snake` et `tests/drawing` pour `m5stack_core`, puis lancer `python tests/test_qemu.py`.

Dans l'émulateur ESP32-S3, `tests/test_s3.py` vérifie les téléchargements et les images. Les compilations nécessaires sont en tête du fichier.

## Écrire une app

Voir `apps/hello/hello.c`. Le même source donne les deux formes :

- **Module `.elf`** : petit, chargé en RAM, rend la main au shell. Sur l'ESP32 classique, le code doit tenir dans la RAM exécutable libre (ligne « App code » de `info`).
- **Image `.bin`** : contient les bibliothèques d'EspOS, copiée dans la partition `app` puis démarrée. Elle peut aussi être flashée seule. Lancée depuis EspOS, tout reset ramène à EspOS.

`apps/keys/keys.c` montre comment lire les touches et le gamepad (`eos_input.h`). Une app affiche du texte, avec `printf`, dans le terminal d'où elle est lancée.

![Le jeu Snake](docs/snake.png)

**LVGL dans une application.** Sur les cartes à grand écran, une application peut construire son écran avec LVGL : `eos_lv.h` lui en donne un, affiché et touché par le système, qui prête le code (les fonctions listées dans `components/eos_app/eos_app_symbols_lv.c`, avec cJSON pour les données). `apps/lvgl/lvgl.c` en est le plus petit exemple. Une application apporte ses polices quand il lui faut d'autres lettres.

**Dessiner à l'écran.** `apps/snake/snake.c` est un jeu complet, jouable aux boutons, au clavier et au gamepad. Les fonctions sont dans `eos_gfx.h` : rectangles, lignes, cercles, texte en trois tailles et images.

    if (eos_gfx_begin() != ESP_OK) return 1;    // carte sans écran
    eos_gfx_fill(0, 0, eos_gfx_width(), eos_gfx_height(), EOS_BLACK);
    eos_gfx_text(10, 10, "Bonjour", EOS_FONT_BIG, EOS_RGB(43, 176, 138), EOS_BLACK);
    eos_key_t key;
    eos_key_read(&key, 60000);
    eos_gfx_end();

Entre `eos_gfx_begin` et `eos_gfx_end`, l'app a tout l'écran et toutes les touches. L'interface d'EspOS revient ensuite. Le dessin va directement à l'écran, sans copie en mémoire : pour éviter les clignotements, ne redessiner que ce qui change. Une app lancée d'un shell USB ou de la page web prend aussi l'écran.

**Téléchargements et images JPEG.** `eos_http_get()` et, directement dans un fichier, `eos_http_download()` (`eos_http.h`) téléchargent en HTTP ou en HTTPS, certificat vérifié, et peuvent appeler l'app pendant ce temps pour dessiner l'avancement. `eos_jpeg_decode()` (`eos_image.h`) transforme un JPEG « baseline » en pixels pour `eos_gfx_bitmap()`. Les téléchargements sont absents du firmware M5Stack 4 Mo, qui n'a pas la place. Exemple : `tests/download/download.c`.

Un module n'a accès qu'aux fonctions listées dans `eos_app_symbols.c` (et à une partie de la libc). S'il en manque une, le shell affiche son nom.

Un module n'est pas isolé : s'il plante, la carte redémarre.

## Licences

Code tiers inclus, avec ses licences : commandes de BreezyBox (MIT, `components/eos_shell/breezybox`), et `mdns`, `elf_loader`, `cmake_utilities`, `littlefs` et `lvgl` (MIT) dans `third_party`, avec `esp_hosted` et `esp_wifi_remote` (Apache 2.0) pour l'ESP32-P4. Le décodeur JPEG de LVGL a été modifié, pour réduire les images. La séquence de démarrage de l'écran de la M5Stack vient de M5GFX (FreeBSD), celles des cartes Guition d'ESPHome. Les polices sont Montserrat et Font Awesome (OFL), et DejaVu Sans Mono (`components/eos_display/fonts`). EspOS lui-même est sous GPL v3 (`LICENSE`).
