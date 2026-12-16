# Notice de montage du collier

Câblage et mise en service d'un collier de clôture virtuelle sur **Heltec Wireless Tracker V2**.

> **Trois règles avant de commencer**
>
> 1. **Branche l'antenne LoRa avant toute mise sous tension.** Émettre sans antenne peut détruire l'étage radio.
> 2. **Soude hors tension** : USB débranché et batterie déconnectée.
> 3. **Jamais plus de 3,3 V sur un GPIO.** Ne relie pas GPIO 6 ou 17 au 5 V.

## Câblage en bref

Seulement deux éléments sont à câbler sur les connecteurs :

| Élément | Broche de la carte | Emplacement | Autre borne |
|---|---|---|---|
| Interrupteur de paramétrage | **GPIO 17** | J1, broche 12 | **GND** (J1, broche 1, 3 ou 5) |
| Buzzer actif 3,3 V | **GPIO 6** | J2, broche 4 | **GND** (J2, broche 1), via un transistor si nécessaire |

Le GPS, la radio LoRa, l'écran et la mesure de batterie sont déjà reliés sur la carte.

## Matériel

- Carte Heltec Wireless Tracker V2, version 863-928 MHz
- Antenne LoRa 868 MHz et antenne GNSS, connecteurs IPEX / U.FL
- Batterie Li-ion / LiPo **3,7 V**, 1 cellule, connecteur 1,25 mm 2 broches (SH1.25-2)
- Interrupteur à deux positions (pas un bouton-poussoir)
- Buzzer **actif** 3,3 V
- Pour un buzzer de plus de 20 mA : transistor NPN (2N2222 ou équivalent), résistances 1 kΩ et 4,7 kΩ, diode 1N4148
- Boîtier étanche

## Brochage de la carte

Carte vue **côté écran, port USB-C en haut**. La broche 1 est à côté de l'USB.

```
                     USB-C
               J1   ┌──┴──┐   J2
        GND     1 ──┤     ├── 1     GND      ◄ buzzer (–)
        5V      2 ──┤     ├── 2     3V3      ◄ buzzer (+) si transistor
        GND     3 ──┤     ├── 3     GPIO 7
        Vext    4 ──┤     ├── 4     GPIO 6   ◄ BUZZER
        GND     5 ──┤     ├── 5     GPIO 5
        Vext    6 ──┤     ├── 6     GPIO 4
        GPIO 15 7 ──┤     ├── 7     GPIO 3
        GPIO 16 8 ──┤     ├── 8     GPIO 2
        GPIO 19 9 ──┤     ├── 9     GPIO 1
       GPIO 20 10 ──┤     ├── 10    GPIO 0
       GPIO 18 11 ──┤     ├── 11    RST
INTER. ► GPIO 17 12 ┤     ├── 12    GPIO 38
       GPIO 35 13 ──┤     ├── 13    GPIO 41
       GPIO 36 14 ──┤     ├── 14    GPIO 42
       GPIO 37 15 ──┤     ├── 15    GPIO 40
       GPIO 21 16 ──┤     ├── 16    GPIO 39
       GPIO 48 17 ──┤     ├── 17    GPIO 46
       GPIO 47 18 ──┤     ├── 18    GPIO 45
       GPIO 33 19 ──┤     ├── 19    GPIO 44
       GPIO 34 20 ──┤     ├── 20    GPIO 43
                    └─────┘
```

L'image officielle est ici : [pinmap Heltec](https://resource.heltec.cn/download/Wireless_Tracker_V2/Pin_Map/Tracker_v2.3.png). Vérifie toujours le repère imprimé sur **ta** carte avant de souder : il prime sur ce schéma.

### Connecteur J1

| N° | Broche | Utilisation | À câbler ? |
|---|---|---|---|
| 1, 3, 5 | GND | Masse | **Oui**, une pour l'interrupteur |
| 2 | 5V | Alimentation 5 V | Non |
| 4, 6 | Vext | 3,3 V commuté pour l'écran et le GPS | Non |
| 7, 8 | GPIO 15, 16 | Libres | Non |
| 9, 10 | GPIO 19, 20 | USB | **Ne pas utiliser** |
| 11 | GPIO 18 | LED de la carte | Ne pas utiliser |
| 12 | **GPIO 17** | **Interrupteur de paramétrage** | **Oui** |
| 13, 14 | GPIO 35, 36 | GPS (reset, PPS) | Ne pas utiliser |
| 15 | GPIO 37 | Pas de fonction sur la carte | Non |
| 16 | GPIO 21 | Rétroéclairage de l'écran | Ne pas utiliser |
| 17, 18 | GPIO 48, 47 | Pas de fonction sur la carte | Non |
| 19, 20 | GPIO 33, 34 | Liaison série du GPS | Ne pas utiliser |

### Connecteur J2

| N° | Broche | Utilisation | À câbler ? |
|---|---|---|---|
| 1 | GND | Masse | **Oui**, pour le buzzer |
| 2 | 3V3 | Sortie 3,3 V (500 mA maximum) | Seulement avec un transistor |
| 3 | GPIO 7 | Alimentation de l'amplificateur radio | **Ne pas utiliser** |
| 4 | **GPIO 6** | **Buzzer** | **Oui** |
| 5, 6 | GPIO 5, 4 | Commande de l'amplificateur radio | **Ne pas utiliser** |
| 7 | GPIO 3 | Commande de Vext | Ne pas utiliser |
| 8, 9 | GPIO 2, 1 | Mesure de la batterie | Ne pas utiliser |
| 10 | GPIO 0 | Bouton USER, mode téléversement | Ne pas utiliser |
| 11 | RST | Redémarrage | Non |
| 12 à 16 | GPIO 38, 41, 42, 40, 39 | Écran | Ne pas utiliser |
| 17, 18 | GPIO 46, 45 | Broches lues au démarrage de l'ESP32-S3 ; GPIO 46 est aussi reliée à la radio selon la fiche technique | Ne pas utiliser |
| 19, 20 | GPIO 44, 43 | Port série UART0 | Non |

GPIO 6 est juste entre GPIO 7 et GPIO 5, qui pilotent la radio : **vérifie qu'aucune soudure ne les relie.**

## Montage

### 1. Antennes

1. Repère les deux connecteurs IPEX, marqués **LoRa** et **GNSS**. Ne les inverse pas.
2. Enfonce chaque connecteur bien droit jusqu'au clic.
3. Dans le boîtier, oriente l'antenne GNSS **vers le ciel** et garde les antennes loin du métal et de la batterie.

### 2. Interrupteur de paramétrage

```
GPIO 17 (J1-12) ────o  o──── GND (J1-5)
```

- **Fermé** : mode paramétrage, Wi-Fi allumé.
- **Ouvert** : fonctionnement normal.

Aucune résistance n'est nécessaire, elle est intégrée à la carte. Pour un essai, un simple fil suffit.

### 3. Buzzer

Utilise un buzzer **actif**, qui sonne dès qu'on l'alimente.

**Buzzer de moins de 20 mA, branchement direct**

```
GPIO 6 (J2-4) ────(+) buzzer (–)──── GND (J2-1)
```

**Buzzer plus puissant, avec un transistor NPN**

```
3V3 (J2-2) ─────┬───── (+) buzzer (–) ─────┬───── collecteur
                └───── cathode 1N4148 anode┘

GPIO 6 (J2-4) ──┬── 1 kΩ ───────────────────────── base
                │
              4,7 kΩ
                │
GND (J2-1) ─────┴───────────────────────────────── émetteur
```

- La trace de la diode (cathode) va **côté 3V3**.
- La résistance de 4,7 kΩ est importante : Meshtastic active une résistance de tirage sur GPIO 6 au démarrage, ce qui pourrait faire sonner le buzzer en continu.
- Des bruits brefs au démarrage restent possibles, car Meshtastic utilise cette broche pour chercher des capteurs.

Pour un buzzer **passif**, il faut recompiler avec `-D CLOTURE_BUZZER_TONE_HZ=2700`, à ajuster selon le modèle.

**Ne branche aucun capteur I2C** sur GPIO 6 et 17.

### 4. Batterie

1. **Vérifie la polarité au multimètre** en la comparant aux repères + et – de la carte. L'ordre des fils varie selon les fabricants, et une inversion peut détruire la carte.
2. Branche la batterie sur le connecteur prévu, **pas** sur le connecteur solaire.
3. N'alimente pas la carte par plusieurs broches à la fois (5V, 3V3), comme le demande Heltec.

### 5. Contrôle avant mise sous tension

- [ ] Antenne LoRa branchée
- [ ] Pas de court-circuit entre 3V3 et GND, ni entre 5V et GND
- [ ] GPIO 6 isolé de GPIO 5 et GPIO 7
- [ ] GPIO 17 relié à GND seulement quand l'interrupteur est fermé
- [ ] Polarité de la batterie vérifiée

## Installer le firmware

Récupère `firmware-cloture-tracker-v2-….factory.bin` dans la section **Artifacts** du dernier build réussi, onglet [Actions](https://github.com/Enseignement-AgroTIC/FenceTastic/actions) du dépôt (compte GitHub nécessaire).

1. Branche la carte en USB et mets-la en **mode téléversement** : maintiens `USER`, appuie brièvement sur `RST`, attends une seconde, relâche `USER`.
2. Ouvre [esptool-js](https://espressif.github.io/esptool-js/) dans Chrome ou Edge, puis **Connect**.
3. **Première installation seulement :** clique sur **Erase Flash**. Cela applique les réglages d'usine (région, canal). ⚠️ Cela efface aussi les réglages, les clés et la parcelle déjà présents.
4. Choisis le fichier `.factory.bin`, adresse **`0x0`**, puis **Program**.
5. Appuie sur `RST`.

Pour une mise à jour, saute l'étape 3.

## Vérifier et paramétrer

1. **Démarrage.** Interrupteur ouvert, l'écran s'allume. La page « Cloture virtuelle » doit être présente.
2. **GPS.** Pose le collier dehors, ciel dégagé, pendant quelques minutes. Tant que l'écran indique « Pas de GPS », **l'alarme ne peut pas sonner**.
3. **Paramétrage.** Ferme l'interrupteur : le collier redémarre, émet un bip long et ouvre le Wi-Fi.
   - Réseau : `Colar-XXXX`, affiché à l'écran
   - Mot de passe : `cloture-mobilab`
   - Page : **http://192.168.4.1** (sans `https`). Coupe les données mobiles si elle ne s'ouvre pas.
4. **Parcelle.** Coche les colliers, choisis le format (**WGS84** ou **Lambert 93**), saisis les points dans l'ordre du contour (4 lignes, plus avec « Ajouter un point »), règle la bordure, puis **Envoyer**. Les autres colliers émettent deux bips courts quand ils ont reçu la parcelle.
5. **Retour en mode normal.** Rouvre l'interrupteur. Ne l'oublie pas : le Wi-Fi vide la batterie et coupe le Bluetooth.
6. **Essai de l'alarme.** Franchis la limite à pied : 1 bip toutes les 10 s en bordure, 3 bips toutes les 5 s dehors. Le changement peut prendre environ une minute.

Fais cet essai complet avant d'équiper un animal. Le montage n'a pas encore été validé de bout en bout : voir l'[état des vérifications](README_MODIFICATIONS.md#état-des-vérifications).

## En cas de problème

| Symptôme | À vérifier |
|---|---|
| La carte n'apparaît pas sur l'ordinateur | Câble USB transmettant les données, puis mode téléversement |
| L'écran reste noir après l'installation | Appuie sur `RST` sans toucher `USER` |
| Pas de réseau `Colar-XXXX` | Continuité entre GPIO 17 et GND, interrupteur resté fermé |
| Réseau visible mais page vide | Firmware `7d9b2eb` ou plus récent, données mobiles coupées, adresse en `http://` |
| Buzzer muet | Polarité, buzzer actif et non passif, option buzzer cochée dans la page |
| Buzzer qui sonne en continu | Résistance de 4,7 kΩ absente, soudure en contact avec une broche voisine |
| « Pas de GPS » persistant | Antenne GNSS branchée sur le bon connecteur, ciel dégagé |
| Les colliers ne se voient pas | Même région et même canal. Si la carte avait déjà servi, refais l'installation avec **Erase Flash** |

## Sources

- [Page produit Heltec Wireless Tracker V2](https://heltec.org/project/wireless-tracker-v2/)
- [Pinmap officiel](https://resource.heltec.cn/download/Wireless_Tracker_V2/Pin_Map/Tracker_v2.3.png)
- [Fiche technique Rev 1.1, mars 2026](https://resource.heltec.cn/download/Wireless_Tracker_V2/Wireless_Tracker_v2_Datasheet/Wireless%20Tracker%20v2.pdf)
- [Schéma électronique V2.3](https://resource.heltec.cn/download/Wireless_Tracker_V2/Schematic/HTIT-Tracker-FEM_V2.3.pdf)
- Broches du firmware : `variants/esp32s3/heltec_wireless_tracker_v2/` et `src/modules/cloture/ClotureConfig.h`

test