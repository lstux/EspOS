# EspOS

Socle réutilisable pour ESP32 et ESP32-S3 : shell de type Unix sur USB, WiFi, page web, et apps lancées depuis la flash ou la carte SD. Version 0.1.0 (jalon 1) : l'écran, les faces, les GPIO, mDNS, NTP et le Bluetooth ne sont pas encore pris en charge.

**État des tests.** Shell, fichiers, SD, page web et apps sont testés dans l'émulateur ESP32 d'Espressif (`tests/test_qemu.py`). L'émulateur n'a pas de radio : le WiFi y est remplacé par un réseau simulé, et le firmware de la M5Stack s'y arrête au démarrage du WiFi. Le vrai WiFi et la M5Stack elle-même ne sont donc pas encore testés. La version ESP32-S3 est seulement compilée.

## Installer depuis le navigateur

Sur un ordinateur avec Chrome ou Edge : <https://lstux.github.io/EspOS/>. La page installe la dernière version de `main`, garde les réglages lors d'une mise à jour, et contient un terminal série pour taper les commandes.

GitHub compile chaque proposition de changement et la teste dans l'émulateur (`.github/workflows/firmware.yml`). Les fichiers d'une compilation se téléchargent en bas de sa page, dans l'onglet Actions.

## Installer sur une M5Stack Core avec esptool

L'écran reste noir : tout passe par l'USB et le web.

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
| `ls /sd/bin` | `hello.elf` et `hello.bin` |
| `mkdir -p /sd/t/a`, `cp /sd/bin/hello.elf /sd/t/a`, `rm -r /sd/t` | aucune erreur |
| `wifi scan` | les réseaux 2,4 GHz alentour |
| `wifi connect "Nom du réseau" "mot de passe"`, puis `wifi status` | une adresse IP |
| `reboot`, puis `wifi status` après quelques secondes | reconnecté tout seul |
| `http://ADRESSE_IP/` dans un navigateur | demande le compte `admin` et le mot de passe (`passwd` le réaffiche) |
| `hello un deux` | « Hello from… », puis retour au shell |
| `app run /sd/bin/hello.bin` | copie l'image, redémarre sur l'app ; un reset ramène à EspOS |

Sans réseau enregistré, ou après 5 échecs de connexion, la carte crée son propre réseau `EspOS-XXXX`. Son mot de passe est celui de la page web.

La page web est en HTTP : le mot de passe circule sans chiffrement sur le réseau local. Ne pas l'exposer sur Internet.

## Compiler

Avec ESP-IDF 5.5 activé (`. $IDF_PATH/export.sh`) :

    tools/build.sh os m5stack_core                       # ou m5stack_core_4mb, esp32s3, qemu
    tools/build.sh os m5stack_core -p PORT flash monitor
    tools/build.sh elf m5stack_core apps/hello           # module, lancé par le shell
    tools/build.sh standalone m5stack_core apps/hello    # image complète

Les résultats sont dans `build/<carte>/`. Une nouvelle carte se décrit dans `configs/` et `components/eos_core/eos_board.c`. Pour la publier, l'ajouter aussi dans `.github/workflows/firmware.yml` et `site/devices.json`.

Tests dans l'émulateur (il faut `qemu-system-xtensa` d'Espressif et `mtools`) : compiler `os` et `standalone` pour `qemu`, `elf` pour `m5stack_core`, puis lancer `python tests/test_qemu.py`.

## Écrire une app

Voir `apps/hello/hello.c`. Le même source donne les deux formes :

- **Module `.elf`** : petit, chargé en RAM, rend la main au shell. Sur l'ESP32 classique, le code doit tenir dans la RAM exécutable libre (ligne « App code » de `info`).
- **Image `.bin`** : contient les bibliothèques d'EspOS, copiée dans la partition `app` puis démarrée. Elle peut aussi être flashée seule. Lancée depuis EspOS, tout reset ramène à EspOS.

Un module n'est pas isolé : s'il plante, la carte redémarre.

## Licences

Code tiers inclus, avec ses licences : commandes de BreezyBox (MIT, `components/eos_shell/breezybox`), et `elf_loader`, `cmake_utilities` et `littlefs` dans `third_party`. EspOS lui-même est sous GPL v3 (`LICENSE`).
