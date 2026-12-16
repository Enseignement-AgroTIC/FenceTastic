# Modifications par rapport au firmware Meshtastic

Ce dépôt ajoute une **clôture virtuelle pour colliers de troupeau** au firmware Meshtastic. Ce document liste tout ce qui diffère du firmware officiel, pour pouvoir relire, maintenir ou reporter ces changements sur une autre version.

| | |
|---|---|
| Base | Meshtastic **2.7.26** (commit officiel `54e0d8d0a`) |
| Branche | `develop_basile_v2` (état décrit : commit `7d9b2eb38`, 16/12/2026) |
| Carte | Heltec Wireless Tracker V2 (ESP32-S3) |
| Environnement PlatformIO | `cloture-tracker-v2` |

Pour le câblage et la mise en service, voir [README_MONTAGE.md](README_MONTAGE.md).

## Ce que fait le firmware en plus

- **Surveillance de zone.** Le collier compare sa position GPS à un polygone enregistré et en déduit son état : dedans, bordure, dehors, pas de GPS ou pas de parcelle.
- **Alarme sonore** en bordure et à l'extérieur.
- **Page de paramétrage en Wi-Fi**, servie par le collier : choix des colliers, distance et mode (GPIO 17) des colliers voisins, saisie des coordonnées de la parcelle (WGS84 ou Lambert 93) ou dessin sur une carte, réglages, suivi de l'envoi.
- **Diffusion de la parcelle par LoRa** à tous les colliers du troupeau, avec accusés de réception et renvois.
- **Message de statut périodique** : position, zone, distance au bord, batterie, satellites.
- **Écran dédié** sur l'afficheur du collier.

En dehors du mode paramétrage, le collier reste un nœud Meshtastic normal, utilisable avec l'application officielle en Bluetooth.

## Fichiers ajoutés

### Module clôture : `src/modules/cloture/`

| Fichier | Rôle |
|---|---|
| `ClotureModule.cpp/.h` | Cœur du module : zone, alarme, messages radio, écran, entrée et sortie du mode paramétrage |
| `ClotureConfig.h` | Réglages de compilation : broches, durées, seuils, mot de passe Wi-Fi |
| `ClotureGeometry.h` | Point dans le polygone, distance au bord, classement en zones |
| `ClotureProtocol.h` | Format des messages radio |
| `ClotureRequest.h` | Lecture de la demande envoyée par la page web |
| `ClotureStore.cpp/.h` | Sauvegarde de la parcelle dans `/prefs/cloture.dat` |
| `ClotureBuzzer.cpp/.h` | Séquences de bips, sans bloquer le reste du firmware |
| `ClotureConfigPortal.cpp/.h` | Point d'accès Wi-Fi et serveur web |
| `ClotureTime.h` | Fonctions de temps présentes dans Meshtastic 2.8 mais absentes de la 2.7 |
| `web/index.html` | Page de paramétrage : **c'est ce fichier qu'il faut modifier** |
| `ClotureWebPage.h` | Page compressée, générée à partir de `index.html` : ne pas modifier à la main |

### Autres fichiers

| Fichier | Rôle |
|---|---|
| `extra_scripts/cloture_embed_page.py` | Génère `ClotureWebPage.h` avant la compilation si `index.html` a changé |
| `test/test_cloture/test_main.cpp` | 17 tests unitaires : géométrie, messages, lecture des demandes |
| `.github/workflows/cloture-build.yml` | Compilation automatique sur GitHub, binaire dans **Artifacts** |

## Fichiers Meshtastic modifiés

Les points d'accroche dans le code d'origine sont volontairement réduits, pour faciliter les mises à jour.

| Fichier | Modification | Raison |
|---|---|---|
| `src/configuration.h` | `MESHTASTIC_EXCLUDE_CLOTURE` vaut 1 par défaut | Le module n'est compilé que dans l'environnement du collier |
| `src/main.cpp` | Appel de `clotureEarlyBoot()` juste après la création de `NodeDB` | Lire l'interrupteur et couper le Bluetooth avant son démarrage |
| `src/modules/Modules.cpp` | Création de `ClotureModule` | Enregistrer le module |
| `src/main.cpp`, `src/detect/ScanI2CTwoWire.cpp` | Bus I2C et recherche de capteurs ignorés si `I2C_PINS_REUSED` est défini | L'interrupteur fermé bloque la ligne SCL et ralentissait le démarrage |
| `src/sleep.cpp` | Processeur maintenu à 240 MHz en mode point d'accès | Meshtastic signale un Wi-Fi instable en dessous, et son exception ne couvrait pas ce mode |
| `variants/esp32s3/heltec_wireless_tracker_v2/platformio.ini` | Ajout de l'environnement `cloture-tracker-v2` | Voir ci-dessous |
| `variants/esp32/esp32-common.ini` | Options LTO désactivées | Compiler sous Windows. Concerne toutes les cartes basées sur ce fichier |
| `platformio.ini` | Environnement par défaut : `cloture-tracker-v2` au lieu de `tbeam` | Compiler le collier par défaut |
| `userPrefs.jsonc` | Réglages d'usine des colliers | Voir ci-dessous |
| `.gitignore` | Exception pour `src/modules/cloture/web/` | Le dossier `web` était ignoré par Git |

`README.md` et `.vscode/extensions.json` diffèrent aussi de l'original, sans effet sur le firmware.

L'ancien prototype `src/virtual_fence/` (géorepérage et conversion Lambert 93) a été supprimé et remplacé par ce module. La page accepte des coordonnées **WGS84** ou **Lambert 93** ; elle les convertit en WGS84 avant l'envoi au collier.

### Environnement `cloture-tracker-v2`

Il reprend celui du Heltec Wireless Tracker V2, avec ces différences :

| Option | Effet |
|---|---|
| `MESHTASTIC_EXCLUDE_CLOTURE=0` | Active la clôture |
| `CLOTURE_CONFIG_PIN=17` | Interrupteur de paramétrage |
| `CLOTURE_BUZZER_PIN=6` | Buzzer |
| `MESHTASTIC_EXCLUDE_WEBSERVER=1` | Retire le serveur web de Meshtastic, remplacé par la page de la clôture |
| `I2C_PINS_REUSED=1` | N'ouvre pas le bus I2C et ne cherche aucun capteur, car ses broches (GPIO 6 et 17) servent au buzzer et à l'interrupteur. Ne pas utiliser `MESHTASTIC_EXCLUDE_I2C`, qui empêche la compilation et désactive l'écran |
| `MESHTASTIC_EXCLUDE_ACCELEROMETER=1`<br>`MESHTASTIC_EXCLUDE_MAGNETOMETER=1` | Retire les capteurs de mouvement |
| Liste `lib_deps` réduite | Retire les bibliothèques de capteurs I2C externes et de codec audio |

Les bibliothèques sont retirées parce que leurs chemins font dépasser à la commande de compilation la limite de Windows (environ 32 000 caractères). **Ajouter un capteur au collier** demandera donc de remettre sa bibliothèque et de vérifier que la compilation passe encore sous Windows.

### Réglages d'usine (`userPrefs.jsonc`)

| Réglage | Valeur |
|---|---|
| Région radio | `EU_868` |
| Canal 0 | `cloture` (11 caractères maximum), avec une clé privée |
| GPS | Activé, une position toutes les 30 s |
| Position « intelligente » Meshtastic | Désactivée |
| Position et télémétrie Meshtastic | Toutes les heures |

Ils ne sont appliqués qu'au premier démarrage après un **effacement complet** de la carte. Ils concernent tous les environnements compilés depuis cette branche, pas seulement le collier.

## Fonctionnement détaillé

### Zones et alarme

| Zone | Condition | Buzzer |
|---|---|---|
| Dedans | Plus loin du bord que la largeur de bordure | Silence |
| Bordure | À l'intérieur, près du bord (20 m par défaut) | 1 bip toutes les 10 s |
| Dehors | Hors du polygone | 3 bips toutes les 5 s |
| Pas de GPS / pas de parcelle | Position ou polygone indisponible | Silence |

- Une position de plus de 120 s, ou trop imprécise (PDOP supérieure à 6), est ignorée.
- Il faut 2 positions concordantes pour changer de zone.
- Le buzzer peut être désactivé depuis la page.

### Messages radio

Port Meshtastic privé **287**, canal 0. Chaque message commence par l'octet `0xC1`, suivi de son type.

| Type | Nom | Rôle |
|---|---|---|
| 1 | HEADER | Annonce une nouvelle parcelle |
| 2 | CHUNK | Transporte un morceau de la parcelle (176 octets maximum) |
| 3 | ACK | Confirme la réception ou liste les morceaux manquants |
| 4 | STATUS | État du collier, toutes les 5 min par défaut et à chaque changement de zone |
| 5 | DISCOVER | Demande aux colliers de se signaler |

Limites : **200 colliers** et **250 sommets** par troupeau, un seul contour, sans trou. Le format exact est dans `ClotureProtocol.h`.

## Compiler

```
pio run -e cloture-tracker-v2
```

Sur GitHub, la compilation démarre à chaque push sur `develop_basile_v2` qui touche `src/`, `userPrefs.jsonc`, la variante de la carte, le script de la page ou le workflow. Le dernier firmware compilé localement occupe 65 % de la flash et 44 % de la RAM statique.

## État des vérifications

| Élément | État |
|---|---|
| Compilation sous Windows et sur GitHub | Réussie |
| Installation sur une carte, ouverture du réseau Wi-Fi | Constatées avec la version `cd8845b` |
| Affichage de la page de paramétrage | **En échec** avec cette version. Correctif dans `src/sleep.cpp`, à confirmer sur la carte |
| Tests unitaires | Non relancés depuis le passage en 2.7.26. L'action GitHub ne les exécute pas |
| Alarme, envoi d'une parcelle par radio, autonomie | À tester |

## Problèmes connus

1. **Clé du canal publique.** Elle est en clair dans `userPrefs.jsonc`, dans l'historique Git et dans les binaires publiés, alors que le dépôt est public. Qui la connaît peut lire les positions et envoyer une fausse parcelle. Avant une utilisation réelle, il faut une nouvelle clé hors du dépôt et un autre mot de passe Wi-Fi (`CLOTURE_AP_PASSWORD`).
2. **Pas d'I2C.** GPIO 6 et 17 sont les broches I2C de la carte, utilisées ici par le buzzer et l'interrupteur. L'I2C est donc désactivé (`I2C_PINS_REUSED=1`) et aucun capteur I2C ne peut être utilisé.
3. **Heure GPS refusée.** Lors d'un essai, le GPS donnait le 18/03/2026 au lieu de décembre. Meshtastic refuse une heure antérieure à la compilation, et sans heure valide la clôture reste sur « Pas de GPS », **sans alarme**. La cause n'est pas établie ; à revérifier dehors.
4. **Collier retiré d'un troupeau.** Il garde son ancienne parcelle tant qu'il n'en reçoit pas une autre.
