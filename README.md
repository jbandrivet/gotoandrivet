# GotoAndrivet — Contrôleur Multi-Montures OnStep

**Site du projet : [goto-andrivet.duckdns.org](https://goto-andrivet.duckdns.org)**

**Fonctionne sous Linux et sous Windows** : [installation Linux](#installation-en-un-clic-linux) ·
[installation Windows](#installation-windows). La monture et ses firmwares sont les mêmes : une carte
flashée une fois sert avec les deux.

Ce projet supporte de manière universelle trois types de montures astronomiques :
1. **Alt-Azimutale (AltAz)** : Pour montures Dobson et Alt-Azimutales standards.
2. **Fourche Équatoriale (ForkEq)** : Pour montures équatoriales à fourche ou tables équatoriales (aucun retournement de méridien requis, suivi sidéral direct sur l'angle horaire).
3. **Monture Équatoriale Allemande (GermanEq / GEM)** : Pour montures équatoriales allemandes (gestion automatique du **retournement de méridien** et de la position de pilier *Pier Side* Est/Ouest).

---

## Installation en un clic (Linux)

La carte du ciel et GoTo (**GotoAndrivet**) et le **configurateur** s'installent ensemble, avec leurs raccourcis sur le Bureau et dans le menu des applications. L'installateur prend toujours la dernière version du dépôt ; ensuite, le bouton « Mise à jour » des applications suffit.

**Ubuntu et Debian, le plus simple : [⬇ Télécharger GotoAndrivet.deb](https://github.com/jbandrivet/gotoandrivet/releases/latest/download/GotoAndrivet.deb)**

1. Double-cliquez sur le fichier téléchargé : le Centre d'applications s'ouvre. Cliquez sur **Installer** (votre mot de passe est demandé).
2. Ouvrez **GotoAndrivet - Carte du ciel** depuis le menu des applications. La première fois, GotoAndrivet s'installe dans votre dossier personnel (quelques minutes), puis s'ouvre.

**Autres distributions : [⬇ Télécharger l'installateur Linux](https://github.com/jbandrivet/gotoandrivet/releases/latest/download/Install_Goto_Universal)**, puis, dans le dossier Téléchargements :

1. clic droit sur `Install_Goto_Universal` → **Propriétés** → activez **Exécutable comme programme** ;
2. clic droit → **Exécuter comme un programme**, puis « Installer ».

Le double-clic ne lance pas un programme téléchargé : il propose de chercher une application dans le Centre d'applications, qui ne trouve rien. Passez par le clic droit.

Ou en une seule commande, dans un terminal :

```sh
wget -qO- https://raw.githubusercontent.com/jbandrivet/gotoandrivet/main/installer.sh | sh
```

Prérequis pour l'installateur et la commande (le paquet .deb les installe tout seul) : `sudo apt install python3-venv python3-tk`. Pour le module caméra : `sudo apt install astrometry.net astrometry-data-tycho2` et le SDK caméra de ZWO.

**Connexion de la monture** : dans la carte du ciel, laissez le port sur **Auto** et cliquez sur **Connecter**. La carte du ciel essaie d'abord le dernier port qui a marché, puis les cartes Teensy et Arduino, puis les adaptateurs série USB (CH340, FTDI, CP210x, PL2303), et garde celui où la monture répond. Les ports déjà pris (KStars, dérotateur) sont sautés. Si la recherche ne trouve rien, choisissez le port dans la liste, ou tapez-le, par exemple `/dev/ttyACM0`.

---

## Installation (Windows)

Trois `.exe` autonomes, sans installation : copiez-les dans un dossier à vous (Documents, Bureau) et
double-cliquez.

* **[⬇ GotoAndrivet_Carte_du_ciel.exe](https://github.com/jbandrivet/gotoandrivet/releases/download/windows/GotoAndrivet_Carte_du_ciel.exe)** : la carte du ciel et le GoTo
* **[⬇ GotoAndrivet_Configurateur.exe](https://github.com/jbandrivet/gotoandrivet/releases/download/windows/GotoAndrivet_Configurateur.exe)** : le réglage de la monture
* **[⬇ GotoAndrivet_Raquette.exe](https://github.com/jbandrivet/gotoandrivet/releases/download/windows/GotoAndrivet_Raquette.exe)** : la raquette virtuelle

La monture (Arduino Mega, clone ou Teensy) est trouvée toute seule sur son port COM. Si Windows affiche
« Windows a protégé votre ordinateur » : **Informations complémentaires** → **Exécuter quand même** (les
`.exe` ne sont pas signés).

Les `.exe` sont fabriqués par GitHub à chaque modification du programme
([release `windows`](https://github.com/jbandrivet/gotoandrivet/releases/tag/windows)) ; le bouton
« Mise à jour » passe au rouge quand une nouvelle version existe et les remplace d'un clic. Pas
disponibles sous Windows : caméras ZWO, focuseur EAF, astrométrie et guidage. Fabrication : dossier
[`windows/`](windows/LISEZMOI.txt).

## Structure du Projet

* **`goto_andrivet.py`** : L'application principale en Python (interface graphique Tkinter avec carte du ciel interactive : étoiles, constellations, Soleil, Lune et planètes, catalogues Messier/NGC/IC/Caldwell, dérotateur et mise à jour en ligne).
* **`photo.py`** : Le module caméra de la carte du ciel (caméra ZWO ou simulée, photos FITS, astrométrie locale avec solve-field, correction après GoTo, modèle de pointage, angle de cadrage).
* **`guidage.py`** : Le module de guidage de la carte du ciel (deuxième caméra ZWO ou simulée, calibration automatique, corrections envoyées par le PC à la monture, courbe des erreurs, dithering entre les poses).
* **`goto_andrivet_config_tool.py`** : L'utilitaire de configuration en style Windows 95 permettant de régler les coordonnées, vitesses, rapports d'engrenage et de flasher le firmware.
* **`raquette_virtuelle.py`** : L'émulateur de la raquette Teensy pour piloter le télescope depuis l'ordinateur.
* **`ciel_donnees.py`** : Les données de la carte du ciel : étoiles du Yale Bright Star Catalogue jusqu'à la magnitude 6,5, lignes et noms des 88 constellations (Stellarium, CC BY-SA 4.0), objets Messier, Caldwell, NGC et IC (OpenNGC, CC BY-SA 4.0). Fichier généré par `outils/generer_ciel_donnees.py` : ne pas le modifier à la main.
* **`mise_a_jour.py`** : La mise à jour en ligne depuis GitHub, commune à la carte du ciel et à l'utilitaire de configuration.
* **`outils/`** : Le générateur de `ciel_donnees.py` (il télécharge les catalogues auprès du CDS, de Stellarium et d'OpenNGC).
* **`mega_monture/`** : Le firmware classique (1 étoile) pour le contrôleur Arduino Mega 2560.
* **`teensy_monture/`** : Le nouveau firmware haute performance pour contrôleur Teensy 4.1 (inclut le modèle de pointage : défauts de la monture calculés sur 50 étoiles au plus).
* **`teensy_raquette/`** : Le firmware C++ pour la raquette physique avec écran LCD (sur Teensy 4.1).

---

## Guide d'Installation & Mode d'Emploi

### 1. Prérequis
Pour exécuter les applications graphiques en Python sur votre ordinateur, vous devez disposer de **Python 3**, du module **Tkinter** et de la bibliothèque **pyserial**. La bibliothèque **ephem** est facultative : elle affiche le Soleil, la Lune et les planètes sur la carte du ciel.

Sur Ubuntu / Debian / Raspberry Pi OS, installez-les via votre terminal :
```bash
sudo apt update
sudo apt install python3 python3-tk python3-pip
pip3 install pyserial ephem
```

### 2. Démarrage des Applications
Exécutez les scripts Python correspondants depuis le dossier du projet :

* **Configuration & Flashage** :
  ```bash
  python3 goto_andrivet_config_tool.py
  ```
* **Cartographie du Ciel & Pilotage** :
  ```bash
  python3 goto_andrivet.py
  ```
* **Raquette Virtuelle (Émulateur)** :
  ```bash
  python3 raquette_virtuelle.py
  ```

### 3. Compiler & Flasher sans IDE Arduino
Vous pouvez programmer vos cartes directement depuis l'utilitaire de configuration (sans avoir besoin d'ouvrir l'IDE Arduino classique) :
1. Installez l'utilitaire [arduino-cli](https://arduino.github.io/arduino-cli/latest/) sur votre PC.
2. Ouvrez l'utilitaire de configuration (`python3 goto_andrivet_config_tool.py`).
3. Sélectionnez le **Port** série de votre carte dans les paramètres de connexion.
4. Dans l'encadré **« Téléversement du Firmware »**, cliquez sur le bouton correspondant à votre carte pour compiler et flasher automatiquement.

### 4. Schéma de Câblage Rapide (Monture : Mega ou Teensy)

Câblez votre contrôleur principal en suivant ce schéma (les broches sont identiques pour le Mega et le Teensy, à l'exception du Buzzer, de l'`ENB` du focuseur et du GPS, dont les fils TX/RX sont croisés d'une carte à l'autre) :

| Composant / Axe | Broche Arduino Mega 2560 | Broche Teensy 4.1 | Signal Module / Driver |
| :--- | :--- | :--- | :--- |
| **Moteur Azimut (AZ/RA)** | **Pin 2** | **Pin 2** | `PUL+` (Pulse/Step) |
| | **Pin 3** | **Pin 3** | `DIR+` (Direction) |
| | **Pin 4** | **Pin 4** | `ENB+` (Enable) |
| **Moteur Altitude (ALT/DEC)** | **Pin 5** | **Pin 5** | `PUL+` (Pulse/Step) |
| | **Pin 6** | **Pin 6** | `DIR+` (Direction) |
| | **Pin 7** | **Pin 7** | `ENB+` (Enable) |
| **Moteur Dérotateur** | **Pin 8** | **Pin 8** | `PUL+` (Pulse/Step) |
| | **Pin 9** | **Pin 9** | `DIR+` (Direction) |
| | **Pin 10** | **Pin 10** | `ENB+` (Enable) |
| **Moteur Focuseur** | **Pin 11** | **Pin 11** | `PUL+` (Pulse/Step) |
| | **Pin 12** | **Pin 12** | `DIR+` (Direction) |
| | **Pin 13** | **Pin 21** | `ENB+` (Enable) |
| **Buzzer** | **Pin 49** | **Pin 20** | Mega : borne `+` en direct (buzzer actif). Teensy : par un transistor (voir § 6) |
| **Port Série PC** | **Non dispo** | **Pin 25 (RX6)** | `TX` de l'adaptateur USB/Série TTL (Câble long) |
| | **Non dispo** | **Pin 24 (TX6)** | `RX` de l'adaptateur USB/Série TTL |
| **Raquette Teensy** | **Pin 15 (RX3)** | **Pin 15 (RX3)** | `TX` de la raquette Teensy |
| | **Pin 14 (TX3)** | **Pin 14 (TX3)** | `RX` de la raquette Teensy |
| **Module GPS** | **Pin 17 (RX2)** | **Pin 16 (RX4)** | `TX` du module GPS |
| | **Pin 16 (TX2)** | **Pin 17 (TX4)** | `RX` du module GPS |
| **Drivers TMC5160 (SPI1, PCB)** | **Non dispo** | **Pin 26 (MOSI1)** | `SDI` des modules (ponts SPI fermés) |
| | **Non dispo** | **Pin 27 (SCK1)** | `SCK` des modules |
| | **Non dispo** | **Pin 39 (MISO1)** | `SDO` des modules |
| | **Non dispo** | **Pins 41 / 40 / 38 / 37** | `CSN` AZ / ALT / Dérotateur / Focuseur |

*Note : Les signaux de masse négatifs (`PUL-`, `DIR-`, `ENB-` des drivers, GND du buzzer, du GPS et de la Teensy) doivent tous être connectés à une broche **GND** de votre carte.*
*(Consultez le fichier `fiche_technique.md` pour des explications approfondies).*

### 4.1 Schéma de Câblage de la Raquette (Teensy 4.1)

Si vous fabriquez la raquette physique avec un Teensy 4.1, voici le câblage à effectuer :

| Composant | Broche Teensy 4.1 | Connexion / Signal |
| :--- | :--- | :--- |
| **Écran LCD (I2C)** | **Pin 18 (SDA0)** | `SDA` de l'écran LCD |
| | **Pin 19 (SCL0)** | `SCL` de l'écran LCD |
| | **VIN** | `VCC` (5V) de l'écran LCD |
| | **GND** | `GND` de l'écran LCD |
| **Boutons Poussoirs** | **Pin 6** | Bouton **Haut (UP)** (vers GND) |
| | **Pin 7** | Bouton **Bas (DOWN)** (vers GND) |
| | **Pin 8** | Bouton **Gauche (LEFT)** (vers GND) |
| | **Pin 9** | Bouton **Droite (RIGHT)** (vers GND) |
| | **Pin 10** | Bouton **Validation (ENTER)** (vers GND) |
| **Câble RJ11 (vers Mega)**| **GND** | Pin 1 RJ11 (`GND` de la Monture) |
| | **VIN** | Pin 2 RJ11 (`VIN` / `5V` de la Monture) |
| | **Pin 1 (TX1)** | Pin 3 RJ11 (vers `RX3` Pin 15 Monture) |
| | **Pin 0 (RX1)** | Pin 4 RJ11 (vers `TX3` Pin 14 Monture) |

*ATTENTION : Le Teensy est alimenté par la pin 5V du Mega via VIN. Ne pas brancher l'USB du Teensy en même temps, sauf si le pad VUSB a été coupé au préalable.*

### 5. Arduino Mega 2560 vs Teensy 4.1 (Contrôleur de Monture)

Le projet vous permet de choisir le cerveau principal de la monture. Bien que le câblage soit quasiment identique, voici les différences pour vous aider à choisir :

| Caractéristique | Arduino Mega 2560 | Teensy 4.1 |
| :--- | :--- | :--- |
| **Vitesse de calcul** | 16 MHz (8-bit) | **600 MHz** (32-bit ARM) |
| **Précision (Maths)** | Flottants 32-bit lents | **Flottants 64-bit (double)** natifs ultra-rapides |
| **Microstepping & Vitesse max**| Limité (saturera à très haut microstepping) | **Parfait** (génère des impulsions à plus de 200kHz sans sourciller) |
| **Modèle de pointage** | Synchro à une étoile | **Défauts de la monture** calculés sur 50 étoiles au plus |
| **PEC (erreur périodique de la vis)** | Non | **Oui** (équatoriales) |
| **Evolutivité (Futur)** | Faible | **Très haute** (Port USB Host pour Manette/Gamepad) |
| **Coût** | ~15-20€ (Clones pas chers) | ~35-40€ |

**Recommandation** : Si vous utilisez de petits drivers (1/16 ou 1/32 de pas) et voulez un système économique, le **Mega 2560** fait parfaitement le travail. Si vous utilisez des drivers modernes (TMC2209, M542) à fort microstepping (1/128, 1/256), que vous voulez des déplacements GoTo ultra-rapides et silencieux, et le modèle de pointage multi-étoiles intégré, optez sans hésiter pour le **Teensy 4.1**.

### 6. Matériel Compatible

Pour monter votre système GotoAndrivet, les composants matériels suivants sont compatibles et recommandés :

* **Cartes de Contrôle** :
  * **Arduino Mega 2560** ou **Teensy 4.1** (au choix pour la carte principale de la monture).
  * **Teensy 4.1** (pour la raquette de commande physique - *Optionnelle*).
* **Drivers de Moteurs** :
  * Drivers standard acceptant des entrées `PUL/DIR` (Impulsion/Direction) comme les modèles **M542**, **DM542**, **TB6600**, **TMC2209**, etc.
  * Deux PCB monture (Teensy) au choix : une carte à modules StepStick, dont le **BTT TMC5160 Pro** configuré en SPI, et une carte pour drivers externes (voir *Cartes Monture* plus bas).
* **Moteurs** :
  * Moteurs pas à pas bipolaires (ex. **NEMA 17** ou **NEMA 23** en 200 pas/tour).
* **Module GPS (Optionnel)** :
  * Module **Adafruit Ultimate GPS** (MTK3339) ou tout autre récepteur GPS délivrant des trames NMEA standards à 9600 bauds sur port série.
* **Afficheur Raquette** :
  * Écran **LCD 20x4** caractères équipé d'un adaptateur **I2C** (généralement à l'adresse `0x27`).
* **Boutons Raquette** :
  * 5 boutons poussoirs momentanés (Haut, Bas, Gauche, Droite, Validation).
* **Alerte Sonore** :
  * Un **Buzzer actif 5V** ou un **Buzzer passif**. Sur le Mega, un buzzer actif se câble directement. Sur le Teensy, passez par un transistor : une broche ne fournit que quelques mA, et un buzzer passif en tire 80 à 200. Un NPN (PN2222A) avec 1 kΩ sur la base, le buzzer entre le 5V et le collecteur, en série avec 68 Ω, et une diode 1N4148 à ses bornes : c'est le montage des cartes.

*Note concernant la raquette physique : La construction de la raquette matérielle (carte Teensy, écran LCD et boutons) n'est **pas obligatoire**. Si vous utilisez la monture en mode "remote", ou que vous la pilotez exclusivement depuis un PC, un planétarium, ou un boîtier type ASIAIR, l'Arduino Mega suffit à lui seul pour tout gérer via la connexion USB.*

---

## Fonctionnalités Avancées

* **Modèle de pointage (Teensy Monture uniquement)** : à partir de 50 étoiles de synchro au plus, la carte calcule les défauts de la monture (décalage des axes, mise en station, tube pas d'équerre, axes pas perpendiculaires, flexion du tube et de la fourche, roues décentrées), puis interpole ce qui reste pour tomber juste sur chaque étoile. Une synchro sur la mauvaise étoile est refusée (refaite, elle est acceptée et le modèle repart de zéro) ; la dernière étoile se retire (`:CMU#`). L'onglet *Précision* de la carte du ciel et la raquette affichent le nombre d'étoiles, l'erreur restante et l'erreur de mise en station. Le modèle est gardé en mémoire d'une soirée à l'autre si la monture est éteinte parquée. Remise à zéro par `:CML#`. Détails : fiche technique, § 5.
* **PEC (Teensy Monture, équatoriales)** : l'erreur périodique de la vis s'enregistre pendant un tour de vis guidé, puis se corrige d'avance (commandes OnStep, onglet *PEC* d'Ekos compris). Il faut indiquer le nombre de dents de la roue AD dans le configurateur.
* **Suivi de la Lune et du Soleil calculé** (les deux cartes) : position de l'astre recalculée en continu, en ascension droite et en déclinaison.
* **Compatible INDI et ASCOM** (les deux cartes) : testé le 18/11/2026 avec un vrai Teensy, sous Linux avec le pilote INDI *LX200 OnStep* (Ekos) et sous Windows avec NINA et le pilote *ASCOM OnStep* : GoTo des deux côtés du pilier, guidage, synchronisation, Lune/Soleil/sidéral, jeu, arrêt, parking.
* **Réfraction corrigée** (les deux cartes) : au GoTo et au suivi, réglable depuis Ekos (*Compensation*, `:To#` / `:Tn#`). Sur la Teensy, avec la température et la pression du lieu (`:SX9A` / `:SX9B`, envoyées par la carte du ciel et par Ekos).
* **GoTo anticipé** (les deux cartes) : la carte vise l'endroit où sera l'objet à l'arrivée.
* **Ajout du type de monture `GermanEq`** : Le firmware de l'Arduino Mega calcule automatiquement les inversions d'axes (Ascension Droite et Déclinaison) lors du franchissement du méridien.
* **Commande standard `:Gm#` implémentée** : Renvoie le *Pier Side* (`E#` pour l'Est, `W#` pour l'Ouest, `N#` pour les autres modes) requis pour les logiciels de guidage comme Ekos/INDI.
* **Commande standard `:D#` implémentée** : Permet l'interrogation dynamique du statut de pointage (Slewing), accélérant drastiquement le modèle de pointage automatique ZWO en évitant les pauses fixes.
* **Intégration complète dans les interfaces** : Le sélecteur de monture dans `goto_andrivet_config_tool.py`, `goto_andrivet.py` et la raquette physique Teensy supporte désormais les trois options distinctes (`AltAz`, `ForkEq`, `GermanEq`).

---

## Licence

Ce projet est sous licence **GNU GPL v3**. Consultez le fichier [LICENSE](LICENSE) pour plus de détails.

## Cartes Monture (PCB 36V / 12V)

Il existe trois cartes monture, au choix selon les moteurs et les drivers. Le câblage du Teensy est le même sur les trois : le firmware est identique. La troisième, avec les drivers soudés dessus pour de gros moteurs (8 A), est décrite plus bas. Les deux premières ont les mêmes dimensions (150 × 110 mm), les mêmes fixations, les mêmes connecteurs d'alimentation, de raquette, de GPS et de PC.

| Carte | Dossier | Drivers | Boîtier |
|---|---|---|---|
| **StepStick** | `pcb/monture/` | 4 modules au format StepStick sur la carte (A4988, DRV8825, TMC2208/2209, TMC5160 en SPI) | `boitier_monture.scad`, 45 mm de haut |
| **Drivers externes** | `pcb/monture_ext/` | 4 drivers externes (DM542, DM556, TB6600…), signaux 5 V et alimentation par axe | `boitier_monture_ext.scad`, 35 mm de haut |
| **Drivers intégrés 8 A** | `pcb/monture_8a/` | 4 TMC5160A soudés sur la carte avec leurs transistors : AZ et ALT jusqu'à 8 A par phase, dérotateur et focuseur jusqu'à 3 A | `boitier_monture_8a.scad`, 63 mm de haut, avec ventilateur et radiateur |

Sans PCB, câblez vous-même le Mega ou le Teensy en suivant le plan de câblage de la section 4. Dans l'outil de configuration, indiquez votre choix sur la ligne **« Câblage monture »** (PCB StepStick, PCB drivers externes ou câblage manuel). Avec un PCB, l'outil impose le Teensy 4.1, et la section TMC5160 n'est active qu'avec la carte StepStick. Le bouton **« Plan de câblage »** affiche les broches de la carte choisie et les connecteurs du PCB.

### Commun aux cartes StepStick et drivers externes
- **Alimentation** : un seul bus moteur, alimenté soit par le **bornier 36V**, soit par la **prise jack 12V**. Chaque entrée passe par une des deux diodes Schottky de `D_IN` (MBR20100CT, cathode commune) : des fils inversés ou un jack à centre négatif ne passent pas, et le 36V du bornier ne remonte pas dans le bloc 12V. Vient ensuite le fusible `F_IN` (TR5 temporisé 4 A, soudé), commun aux deux entrées. Toute la carte et tous les drivers reçoivent la tension de l'entrée branchée, moins environ 0,5 V.
  - En 36V, n'utilisez pas d'A4988 (35 V max) ni de TMC2208/TMC2209 (29 V max) : pour ces petits drivers, alimentez la carte uniquement par le jack 12V.
- Le buck LM2596HV (jusqu'à 60 V en entrée) fabrique le 5V à partir de 12V comme de 36V.
- Des résistances de rappel (`R_EN_AZ`, `R_EN_ALT`, `R_EN_DEROT`, `R_EN_FOCUS`) maintiennent EN à l'état haut tant que le Teensy n'a pas démarré : les drivers restent désactivés à la mise sous tension.
- Le Teensy 4.1 de la monture n'a pas de port USB Host câblé.
- Sur le Teensy de la monture, **coupez le pont VUSB-VIN** sous la carte : le Teensy est alimenté par le 5V du PCB (VIN) et reste branché en USB au PC.
- Port **PC SERIAL** (Serial6, broches 24/25) : les repères RX/TX sont donnés côté Teensy (`3 TX6`, `4 RX6`). Il faut donc les croiser vers l'adaptateur, et ne pas brancher son 5V sur la broche `2 +5V`. L'adaptateur USB-série doit travailler en **3,3 V** : un adaptateur 5 V enverrait 5 V sur `RX6`, que le Teensy ne supporte pas.
- Le buzzer `BZ1` (passif, 12 mm, 42 Ω) est commandé par un transistor (`Q_BUZ`, MMBT2222A) et alimenté en 5V à travers 68 Ω, avec une diode 1N4148W à ses bornes.
- **Montage par JLCPCB** : toutes les pièces sont soudées à l'usine, les petites en CMS. Le Teensy s'enfiche ensuite sur ses deux barrettes femelles (`J_TEENSY1`, `J_TEENSY2`), sans soudure, comme les modules StepStick. Envoyer `pcb/fabrication/<carte>_gerber.zip`, cocher « Assemblage PCB » (type Standard, côté supérieur), puis `<carte>_jlc_bom.csv` (références LCSC déjà remplies) et `<carte>_jlc_cpl.csv`. La carte de la raquette se commande de la même façon (`raquette_…`) ; seuls les quatre fils du câble vers la monture restent à souder.

### Carte StepStick (`pcb/monture/`)
- Chaque axe a un support au format **StepStick / Pololu** (2 × 8 broches espacées de 12,7 mm), piloté directement par le Teensy, et un bornier moteur à 4 points (bobine 1 : 1B/1A, bobine 2 : 2A/2B).
- Orientation d'un module StepStick : sa broche **EN** va sur la pastille marquée `EN` (en haut à gauche). **VMOT** se trouve donc en face, sur la pastille marquée `VM`. La logique des modules (VIO) est alimentée en **3,3 V**.
- **Ponts SPI (TMC5160)** : sous chaque support, entre les deux rangées, se trouvent 5 ponts à souder marqués `SPI`. Ils sont en face des broches 2 à 6 du module. De haut en bas : `SDI` vers MOSI1 (broche 26), `SCK` vers SCK1 (27), `CSN` vers le CS de l'axe (41 AZ, 40 ALT, 38 dérotateur, 37 focuseur), `SDO` vers MISO1 (39), et `CLK` vers GND (horloge interne du TMC5160).
  - **Ponts ouverts** (réglage par défaut) : le support accepte les modules STEP/DIR sans SPI, c'est-à-dire TMC2208/TMC2209 en mode autonome, A4988 ou DRV8825.
    - **A4988 et DRV8825 : reliez RESET à SLEEP sur le module** (petit fil ou goutte d'étain entre les deux broches voisines). Le PCB laisse ces broches en l'air : sans ce pont, l'A4988 a un RESET flottant, et le DRV8825, dont RESET a un rappel interne au niveau bas, ne bouge pas du tout.
    - **Micro-pas** : le PCB ne câble pas les broches MS1 à MS3. Elles restent au niveau bas, ce qui donne le pas entier sur un A4988 ou un DRV8825 et 1/8 de pas sur un TMC2208/TMC2209. Pour une autre valeur, reliez les broches MSx voulues à la broche VIO du support (3,3 V) par un fil soudé sur le module, d'après sa table de micro-pas. Le réglage *Microstepping* de l'outil de configuration doit toujours être égal aux micro-pas du module (1, 8, 16…).
  - **Les 5 ponts fermés** (une goutte d'étain chacun) : pour un **BTT TMC5160 Pro**, ou un autre TMC5160 au format StepStick avec le même brochage (EN, SDI, SCK, CSN, SDO, CLK, STEP, DIR).
  - Ne fermez jamais les ponts avec un A4988, un DRV8825 ou un TMC2209 : leurs broches MSx, RESET et SLEEP se retrouveraient sur le bus SPI.
- **Configuration des TMC5160 (firmware Teensy)** : au démarrage, puis chaque seconde, le firmware cherche un TMC5160 sur chaque axe et le configure (courant, micro-pas, stealthChop). Un TMC5160 en SPI garde son étage de puissance coupé tant qu'il n'est pas configuré. Si le 36V n'est pas encore là, le module ne répond pas : il est configuré dès que le 36V arrive, et reconfiguré après une coupure.
  - Micro-pas : AZ/ALT utilisent le réglage *Microstepping*, qui doit être une puissance de 2 (16, 32, 64, 128 ou 256). Une valeur comme 125 est refusée et l'axe reste coupé (état `M`). Le dérotateur et le focuseur sont à 16 micro-pas par défaut : ajustez les *Pas/Deg* du dérotateur en conséquence.
  - Courant : il se règle dans l'outil de configuration, de 100 à 3000 mA RMS par axe (Rsense 0,075 Ω du BTT TMC5160 Pro), avec un courant de maintien en %. Valeurs par défaut : 800 mA pour AZ/ALT, 400 mA pour le dérotateur et le focuseur, maintien à 50 %.
  - Commandes : `:XFS0#` / `:XFS1#` (désactiver / activer, activé par défaut), `:XTS#` (état par axe : `-` SPI désactivé, `0` absent, `1` configuré, `M` micro-pas refusé, `E` défaut driver), `:XTI<a|e|d|f>[mA]#` (courant), `:XTH[%]#` (maintien), `:XTP[0|1]#` (stealthChop), `:XTMd[n]#` / `:XTMf[n]#` (micro-pas dérotateur / focuseur), `:XTC#` (tout reconfigurer). Sans valeur, ces commandes renvoient le réglage en cours.
  - Le firmware Mega n'a pas de SPI : le PCB est prévu pour le Teensy.
  - Hauteur : un TMC5160 avec radiateur est plus haut qu'un StepStick ordinaire. Le boîtier fait donc 45 mm de haut (`box_h` dans `boitier_monture.scad`), ce qui laisse 25,8 mm entre la carte du module et le couvercle. Un BTT TMC5160 Pro (23,2 mm hors tout) passe avec au moins 4 mm de marge, et les grilles du couvercle se trouvent au-dessus des radiateurs.

### Carte drivers externes (`pcb/monture_ext/`)
- Chaque axe a deux borniers sur le bord haut :
  - **`J_VM`** (5,08 mm, fil de 1,5 mm²) : `VM` et `GND`, l'alimentation du driver. `VM` est le bus moteur, donc 36V ou 12V selon l'entrée branchée. Chaque sortie a son condensateur de 220 µF.
  - **`J_SIG`** (3,5 mm) : `EN`, `STEP`, `DIR`, `GND`, en 5 V. Les signaux du Teensy passent par trois 74ACT125, toujours actifs.
- Câblage d'un DM542 (cathode commune) : `STEP` → `PUL+`, `DIR` → `DIR+`, `EN` → `ENA+`, et `GND` → `PUL−`, `DIR−` et `ENA−` reliés ensemble. Le moteur se branche sur le driver. Avec `ENA` câblé, le driver relâche le moteur au parking ; sinon, le moteur reste alimenté en permanence.
- Un plan de cuivre GND (face dessous) et un plan +36V (face dessus, de l'entrée jusqu'aux borniers `J_VM`) portent le courant des drivers.
- Réglages : le *Microstepping* de l'outil de configuration doit être égal au nombre de pas par tour réglé sur le driver divisé par 200 (par exemple 128 pour 25 600 pas/tour). Toutes les valeurs sont acceptées, puissances de 2 ou non. AZ et ALT partagent ce réglage : réglez leurs deux drivers pareil.
- Vitesse de GoTo : le DM542 accepte 200 kHz au plus, avec des impulsions d'au moins 2,5 µs. Restez sous environ 150 kHz, soit une vitesse maximale d'environ 150 000 divisé par le nombre de pas par degré (environ 2,8°/s à 25 600 pas/tour avec une réduction de 750:1).
- Cette carte n'a pas de bus SPI : dans l'outil de configuration, l'état TMC5160 des axes est « absent », ce qui est normal. On peut décocher « Drivers TMC5160 ».

### Carte drivers intégrés 8 A (`pcb/monture_8a/`)
> **Cette carte n'a encore jamais été fabriquée ni essayée.** Elle passe les contrôles de KiCad et de JLCPCB, c'est tout. Commencez avec un petit courant (300 mA affichés) et une alimentation de laboratoire limitée en courant.

- 170 × 101 mm, **quatre couches**, 6 trous M3. Schéma : `pcb/monture_8a/monture_8a.kicad_sch`. Les scripts `scripts/generer_schema.py` et `scripts/generer_pcb.py` la redessinent entièrement.
- Prévue au plus pour des moteurs du genre **NEMA 42, 30 N·m, 8 A** (110 × 110 × 201 mm, 4 fils) en azimut et en hauteur.
- **Alimentation : 24 à 48 V continu, jamais plus de 52 V**, sur le bornier `J5` (deux bornes +, deux bornes −). Fusible `F1` de 10 A soudé, protection contre l'inversion des fils (`Q50`, `U5`). Il n'y a pas de jack 12 V. En 48 V, un gros moteur garde sa force à une vitesse plus élevée qu'en 24 ou 36 V.
- **Freinage** : un gros télescope qui freine renvoie du courant dans la carte et fait monter la tension. `D1` en absorbe un peu, mais pas un freinage brutal : gardez des accélérations douces.
- **Courant** : le firmware compte avec une résistance de mesure de 0,075 Ω. AZ et ALT ont ici 0,025 Ω : **le vrai courant est trois fois la valeur affichée**. Le dérotateur et le focuseur ont 0,075 Ω : la valeur affichée est la bonne.

  | Moteur AZ ou ALT | Valeur à régler |
  |---|---|
  | 8 A de crête (5,7 A efficaces) | **1890 mA** |
  | 4 A de crête (2,8 A efficaces) | 940 mA |
  | 8 A efficaces, le maximum de la carte | 2660 mA |

  Ne dépassez jamais 2660 pour AZ et ALT. Si la fiche du moteur ne dit pas « efficace » (RMS), prenez la ligne « de crête ».
- **Boîtier** `pcb/monture_8a/boitier_monture_8a.scad` (203 × 155 × 63 mm, plus quatre pattes et des pieds de 16 mm), jamais imprimé. À imprimer en ASA-CF, sans support ; `boitier_monture_8a_P2S.3mf` est prêt pour Bambu Studio (Bambu Lab P2S, buse de 0,4 mm, environ 8 h et 230 g). Douze inserts laiton M3 × 5,7 se posent à chaud : six pour la carte, six pour le couvercle.
- **Chaleur** : obligatoire au-dessus d'environ 4 A, un ventilateur **5 V** de 80 × 80 × 25 mm se visse sous le couvercle et souffle vers la carte. Il se branche sur le +5V et le GND d'une prise libre (`J9` ou `J10`), jamais sur TX ou RX.
- **Radiateur en alu** `boitier_monture_8a_radiateur_alu.step` (6061, 164 × 38 × 19,8 mm, 150 g, quatre trous à tarauder M3 : plan dans `pcb/usinage/`). Il se pose au fond du boîtier, sous les transistors, et ses ailettes sortent dessous. Quatre vis M3 × 6 par dessous, **pas plus longues** : elles toucheraient la carte. Entre lui et la carte, il faut un **tapis thermique isolant** (silicone très souple, Shore 00 de 30 environ, 1,5 mm d'épaisseur ; quatre morceaux de 36 × 20 mm, un par axe, juste sous ses 8 transistors : le premier à 3 mm du bout du radiateur côté AZ, puis un tous les 40 mm, tous à 4 mm du bord côté moteurs) : le métal ne doit jamais toucher la carte. Sans radiateur, fermez la fenêtre du fond.
- **Ne branchez et ne débranchez jamais un moteur sous tension** : le driver est soudé, il ne se remplace pas comme un module.
- Borniers `J1` à `J4` (AZ, ALT, dérotateur, focuseur) : 1B/1A pour une bobine, 2A/2B pour l'autre. Raquette `J8`, GPS `J9`, PC `J10` : mêmes brochages que les autres cartes.
- Dans l'outil de configuration, choisissez « PCB StepStick » : les TMC5160 s'y règlent de la même façon.
- **Montage par JLCPCB** : tout est soudé à l'usine, sauf le Teensy, qui s'enfiche sur `J6` et `J7`, prise USB vers le bord droit. À la commande, choisissez **4 couches**.

## Mise en station robotisée (`pcb/mise_en_station/`, `mise_en_station/`)

Carte facultative, à part, pour les montures équatoriales (`ForkEq`, `GermanEq`) : deux moteurs pas à pas tournent les vis de réglage de la monture, l'une en azimut, l'autre en hauteur. La caméra mesure l'erreur au pôle, et le PC fait tourner les vis jusqu'à ce qu'elle passe sous la tolérance.

- **Carte** (110 x 85 mm, 2 couches, dessinée par `pcb/build_kicad_pcbs.py`, puis routée avec Freerouting par le MCP KiCad) : un **Arduino Nano** branché en USB sur le PC, 2 supports StepStick (**TMC2209** conseillé, A4988 ou DRV8825 possibles), une entrée **12 V** par jack (fusible réarmable 2 A, diode SS54 contre l'inversion), 2 borniers moteurs, 2 borniers de fins de course (MIN, MAX, GND ; contact vers GND), une prise I2C pour plus tard, un voyant ACTIF et la mesure du 12 V.
  - **Montage par JLCPCB** : les petits composants sont en CMS, les connecteurs traversants, et tout est soudé à l'usine. Envoyer `pcb/fabrication/mise_en_station_gerber.zip`, cocher « Assemblage PCB » (type Standard, côté supérieur), puis `mise_en_station_jlc_bom.csv` (références LCSC déjà remplies) et `mise_en_station_jlc_cpl.csv`. Le Nano et les deux drivers s'enfichent ensuite sur leurs barrettes, sans soudure.
  - Ponts à souder sous chaque module : `MS1` et `MS2` vers le 5 V (micro-pas) ; `RS` relie RESET à SLEEP, **à fermer pour un A4988 ou un DRV8825, à laisser ouvert pour un TMC2209**.
  - Sans le 12 V, le Nano reste alimenté par l'USB mais refuse de bouger les moteurs (le voyant clignote).
- **Boîtier** `pcb/mise_en_station/boitier_mise_en_station.scad` (OpenSCAD, 118 x 119,5 x 42,5 mm) : base et couvercle à imprimer, 4 presse-étoupes PG7 (2 moteurs, 2 fins de course) et une pastille à percer pour le câble I2C, jack et USB accessibles de l'extérieur, couvercle aéré au-dessus des drivers avec un trou pour le voyant, 4 pattes à lumière pour vis M5. `sh pcb/mise_en_station/verifier_boitier.sh` contrôle qu'aucune pièce ne touche le boîtier et refait les STL.
- **Firmware** `mise_en_station/mise_en_station.ino` (Nano, 38400 bauds) : se flashe depuis l'outil de configuration (« Arduino Nano (Mise en station) » ; l'ancien chargeur de démarrage des clones est essayé si besoin). Mouvements en pas avec rampe, rattrapage du jeu (la vis arrive toujours sur sa cible dans le même sens), arrêt sur fin de course et sur perte du 12 V, réglages gardés en EEPROM. Les commandes sont décrites en tête du fichier.
- **Logiciel** : onglet **Mise en station** du module Caméra de la carte du ciel (`photo.py`, calculs dans `mise_en_station_robot.py`).
  1. Visez vers le méridien, entre 30° et 70° de hauteur, et cliquez « Mesurer l'axe » : 3 images, en ne tournant que l'axe d'AD (de 30° par défaut), donnent l'axe de la monture. Le suivi peut rester en marche.
  2. « Correction automatique » : au premier usage, chaque moteur fait un petit mouvement pour la calibration (pas par minute d'arc, gardée ensuite). Puis les deux moteurs corrigent, une image mesure ce que la monture a vraiment fait, et la boucle continue. Sous la tolérance, l'axe est re-mesuré par 3 images pour vérifier.
  - Sans carte, « Mesurer l'erreur » sert à régler les vis à la main : chaque image dit de combien tourner, et dans quel sens.
  - Option « pôle relevé par la réfraction », pour une monture qui suit sans corriger la réfraction.
- **Essai sans matériel** : `python3 mise_en_station/essai_mise_en_station.py` fait tourner le firmware dans un émulateur PC (`mise_en_station/emulateur/`) face à une monture simulée (vis avec du jeu, charnière imparfaite, suivi, Nord et Sud).
