# Liste d'achat

Tout ce qu'il faut acheter pour construire une monture GotoAndrivet : une carte monture (drivers externes, StepStick **ou** drivers intégrés 8 A) et, si vous les voulez, la raquette et la carte de mise en station robotisée. Pour chaque carte : les composants à souder dessus, puis les modules, la visserie et les presse-étoupes à prévoir en plus.

Les composants soudés sont repris des listes de fabrication (`pcb/fabrication/*_composants.csv`) par `pcb/liste_achats.py` ; les repères sont ceux de la sérigraphie des cartes.

## Monture : carte drivers externes

Pour des drivers externes (DM542, DM556, TB6600...), un par axe. Boîtier de 202 x 140 x 35 mm.

### Composants de la carte, soudés par JLCPCB (43 pièces)

| Désignation | Qté | Repères |
|---|---|---|
| 100uF 63V | 1 | C_IN |
| 220uF 25V | 1 | C_OUT |
| 220uF 63V | 4 | C_ALT C_AZ C_DEROT C_FOCUS |
| 74ACT125 (CMS SOIC-14) | 3 | U_DIR U_EN U_STEP |
| Barrette femelle 1 x 24, pas 2,54 mm (support du Teensy) | 2 | J_TEENSY1 J_TEENSY2 |
| Barrette mâle 1 x 4, pas 2,54 mm | 3 | J_GPS J_PC_SERIAL J_RAQUETTE |
| Bornier à vis 2 points, pas 5,08 mm (DB128V) | 5 | J_PWR_36V J_VM_ALT J_VM_AZ J_VM_DEROT J_VM_FOCUS |
| Bornier à vis 4 points, pas 3,5 mm | 4 | J_SIG_ALT J_SIG_AZ J_SIG_DEROT J_SIG_FOCUS |
| Buzzer passif 12 mm, 5 V, 42 Ohm | 1 | BZ1 |
| Condensateur 100nF, CMS 0805 | 4 | C_DEC C_DIR C_EN C_STEP |
| Diode 1N4148W (CMS SOD-123) | 1 | D_BUZ |
| Double diode Schottky MBR20100CT, 100 V 2 x 10 A, cathode commune (TO-220) | 1 | D_IN |
| Fusible TR5 temporisé 4 A (Littelfuse 372) et son support | 1 | F_IN |
| Inductance 33 uH 3,8 A, CMS blindée 12 x 12 mm | 1 | L_BUCK |
| Jack d'alimentation 12 V, 5,5 x 2,1 mm | 1 | J_12V |
| LM2596HVT-5.0 | 1 | U_LM2596 |
| Résistance 1 kOhm, CMS 0805 | 1 | R_BUZ_B |
| Résistance 10 kOhm, CMS 0805 | 5 | R_BUZ_PD R_EN_ALT R_EN_AZ R_EN_DEROT R_EN_FOCUS |
| Résistance 68 Ohm, CMS 1206 | 1 | R_BUZ |
| SR560 (60V 5A) | 1 | D_SCHOTTKY |
| Transistor NPN MMBT2222A (CMS SOT-23) | 1 | Q_BUZ |

### À prévoir en plus

| Désignation | Qté | Pour |
|---|---|---|
| Teensy 4.1 | 1 | S'enfiche sur J_TEENSY1 et J_TEENSY2 (barrettes femelles soudées par JLCPCB) |
| Barrette mâle 1 x 24, pas 2,54 mm | 2 | À souder sous le Teensy, sauf s'il est vendu avec ses broches |
| Driver de moteur pas à pas externe (DM542, DM556, TB6600...) | 1 par axe (2 à 4) | Branché sur J_VM (alimentation) et J_SIG (EN, STEP, DIR, GND) de son axe |
| Presse-étoupe M20 x 1,5 à joint 2 trous (2 câbles de 4 à 6 mm) | 4 | Un par axe : câble d'alimentation et câble des signaux du driver |
| Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm) | 4 | 36 V, raquette, GPS, PC |
| Vis M3 x 6 | 4 | Carte sur les entretoises du fond (trous de 2,8 mm, la vis taraude le plastique) |
| Vis M3 x 10 à tête fraisée | 4 | Fermeture du couvercle |

Boîtier à imprimer en 3D (PETG conseillé dehors) : boitier_monture_ext_base.stl et boitier_monture_ext_couvercle.stl, dans `pcb/monture_ext/`.

## Monture : carte StepStick

Drivers au format StepStick sur la carte (TMC5160, TMC2209, A4988, DRV8825). Boîtier de 202 x 140 x 45 mm.

### Composants de la carte, soudés par JLCPCB (41 pièces)

| Désignation | Qté | Repères |
|---|---|---|
| 100uF 63V | 1 | C_IN |
| 220uF 25V | 1 | C_OUT |
| 220uF 63V | 4 | C_ALT C_AZ C_DEROT C_FOCUS |
| Barrette femelle 1 x 24, pas 2,54 mm (support du Teensy) | 2 | J_TEENSY1 J_TEENSY2 |
| Barrette femelle 1 x 8, pas 2,54 mm (support StepStick) | 8 | DRV_ALT_L DRV_ALT_R DRV_AZ_L DRV_AZ_R DRV_DEROT_L DRV_DEROT_R DRV_FOCUS_L DRV_FOCUS_R |
| Barrette mâle 1 x 4, pas 2,54 mm | 3 | J_GPS J_PC_SERIAL J_RAQUETTE |
| Bornier à vis 2 points, pas 5,08 mm (DB128V) | 1 | J_PWR_36V |
| Bornier à vis 4 points, pas 5,08 mm (DB128V) | 4 | M_ALT M_AZ M_DEROT M_FOCUS |
| Buzzer passif 12 mm, 5 V, 42 Ohm | 1 | BZ1 |
| Condensateur 100nF, CMS 0805 | 1 | C_DEC |
| Diode 1N4148W (CMS SOD-123) | 1 | D_BUZ |
| Double diode Schottky MBR20100CT, 100 V 2 x 10 A, cathode commune (TO-220) | 1 | D_IN |
| Fusible TR5 temporisé 4 A (Littelfuse 372) et son support | 1 | F_IN |
| Inductance 33 uH 3,8 A, CMS blindée 12 x 12 mm | 1 | L_BUCK |
| Jack d'alimentation 12 V, 5,5 x 2,1 mm | 1 | J_12V |
| LM2596HVT-5.0 | 1 | U_LM2596 |
| Résistance 1 kOhm, CMS 0805 | 1 | R_BUZ_B |
| Résistance 10 kOhm, CMS 0805 | 5 | R_BUZ_PD R_EN_ALT R_EN_AZ R_EN_DEROT R_EN_FOCUS |
| Résistance 68 Ohm, CMS 1206 | 1 | R_BUZ |
| SR560 (60V 5A) | 1 | D_SCHOTTKY |
| Transistor NPN MMBT2222A (CMS SOT-23) | 1 | Q_BUZ |

### À prévoir en plus

| Désignation | Qté | Pour |
|---|---|---|
| Teensy 4.1 | 1 | S'enfiche sur J_TEENSY1 et J_TEENSY2 (barrettes femelles soudées par JLCPCB) |
| Barrette mâle 1 x 24, pas 2,54 mm | 2 | À souder sous le Teensy, sauf s'il est vendu avec ses broches |
| Module driver StepStick (TMC5160, TMC2209, A4988 ou DRV8825) | 1 par axe (2 à 4) | Sur les supports de la carte ; TMC5160 réglé en SPI après fermeture des ponts à souder |
| Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm) | 8 | 4 moteurs, 36 V, raquette, GPS, PC |
| Vis M3 x 6 | 4 | Carte sur les entretoises du fond (trous de 2,8 mm, la vis taraude le plastique) |
| Vis M3 x 10 à tête fraisée | 4 | Fermeture du couvercle |

Boîtier à imprimer en 3D (PETG conseillé dehors) : boitier_monture_base.stl et boitier_monture_couvercle.stl, dans `pcb/monture/`.

## Monture : carte drivers intégrés 8 A

Quatre drivers TMC5160A soudés sur la carte : azimut et hauteur jusqu'à 8 A par phase, dérotateur et focuseur jusqu'à 3 A. Alimentation de 24 à 48 V. Carte jamais essayée. Boîtier de 203 x 155 x 63 mm.

### Composants de la carte, soudés par JLCPCB (257 pièces)

| Désignation | Qté | Repères |
|---|---|---|
| 220uF 25V | 1 | C512 |
| 470uF 63V | 7 | C151 C251 C351 C451 C504 C505 C506 |
| Barrette femelle 1 x 24, pas 2,54 mm (support du Teensy) | 2 | J6 J7 |
| Barrette mâle 1 x 4, pas 2,54 mm | 3 | J10 J8 J9 |
| Bornier à vis 4 points, pas 5,08 mm (DB128V) | 5 | J1 J2 J3 J4 J5 |
| Buzzer passif 12 mm, 5 V, 42 Ohm | 1 | BZ1 |
| Commande de protection d'inversion LM74700-Q1 (SOT-23-6) | 1 | U5 |
| Condensateur 100nF 100V, CMS 0603 | 9 | C141 C147 C241 C247 C341 C347 C441 C447 C502 |
| Condensateur 100nF, CMS 0603 | 11 | C146 C148 C246 C248 C346 C348 C446 C448 C501 C503 C513 |
| Condensateur 10uF 100V, CMS 1210 | 2 | C510 C511 |
| Condensateur 1nF 100V, CMS 0603 | 16 | C105 C106 C107 C108 C205 C206 C207 C208 C305 C306 C307 C308 C405 C406 C407 C408 |
| Condensateur 2.2nF, CMS 0603 | 8 | C131 C132 C231 C232 C331 C332 C431 C432 |
| Condensateur 2.2uF 100V, CMS 1210 | 32 | C111 C112 C113 C114 C121 C122 C123 C124 C211 C212 C213 C214 C221 C222 C223 C224 C311 C312 C313 C314 C321 C322 C323 C324 C411 C412 C413 C414 C421 C422 C423 C424 |
| Condensateur 22nF 100V, CMS 0603 | 4 | C149 C249 C349 C449 |
| Condensateur 4.7uF, CMS 0603 | 12 | C142 C143 C144 C242 C243 C244 C342 C343 C344 C442 C443 C444 |
| Condensateur 470nF, CMS 0603 | 20 | C101 C102 C103 C104 C145 C201 C202 C203 C204 C245 C301 C302 C303 C304 C345 C401 C402 C403 C404 C445 |
| Convertisseur LM2596HVS-5.0 (TO-263-5) | 1 | U6 |
| Diode 1N4148W (CMS SOD-123) | 1 | D3 |
| Diode Schottky SS510B, 100 V 5 A (CMS SMB) | 1 | D2 |
| Diode de protection SMCJ48A (CMS SMC) | 1 | D1 |
| Driver de moteur TMC5160A-TA (TQFP-48) | 4 | U1 U2 U3 U4 |
| Fusible rapide 10 A, 125 V (CMS 2410) | 1 | F1 |
| Inductance 33 uH 3,8 A, CMS blindée 12 x 12 mm | 1 | L1 |
| Résistance 1 kOhm, CMS 0603 | 1 | R503 |
| Résistance 10 Ohm, CMS 0603 | 32 | R101 R102 R103 R104 R105 R106 R107 R108 R201 R202 R203 R204 R205 R206 R207 R208 R301 R302 R303 R304 R305 R306 R307 R308 R401 R402 R403 R404 R405 R406 R407 R408 |
| Résistance 10 kOhm, CMS 0603 | 9 | R132 R133 R232 R233 R332 R333 R432 R433 R504 |
| Résistance 2.2 Ohm, CMS 0603 | 4 | R131 R231 R331 R431 |
| Résistance 47 Ohm, CMS 0603 | 16 | R121 R122 R123 R124 R221 R222 R223 R224 R321 R322 R323 R324 R421 R422 R423 R424 |
| Résistance 68 Ohm, CMS 1206 | 1 | R502 |
| Résistance de mesure 0.05 Ohm, 3 W, 1 %, CMS 2512 | 8 | R111 R112 R113 R114 R211 R212 R213 R214 |
| Résistance de mesure 0.15 Ohm, 3 W, 1 %, CMS 2512 | 8 | R311 R312 R313 R314 R411 R412 R413 R414 |
| Transistor MOSFET canal N BSC040N10NS5, 100 V (TDSON-8) | 1 | Q50 |
| Transistor MOSFET canal N BSC070N10NS5, 100 V (TDSON-8) | 32 | Q11 Q12 Q13 Q14 Q15 Q16 Q17 Q18 Q21 Q22 Q23 Q24 Q25 Q26 Q27 Q28 Q31 Q32 Q33 Q34 Q35 Q36 Q37 Q38 Q41 Q42 Q43 Q44 Q45 Q46 Q47 Q48 |
| Transistor NPN MMBT2222A (CMS SOT-23) | 1 | Q51 |

### À prévoir en plus

| Désignation | Qté | Pour |
|---|---|---|
| Teensy 4.1 | 1 | S'enfiche sur J6 et J7 (barrettes femelles soudées par JLCPCB), USB vers le bord droit |
| Barrette mâle 1 x 24, pas 2,54 mm | 2 | À souder sous le Teensy, sauf s'il est vendu avec ses broches |
| Alimentation 48 V continu, 10 A (24 V au moins, jamais plus de 52 V) | 1 | Sur le bornier J5 ; remplace l'alimentation 36 V ou 12 V des autres cartes |
| Ventilateur 5 V, 80 x 80 x 25 mm, et ses 4 vis | 1 | Sous le couvercle, soufflant vers la carte ; +5V et GND d'une prise libre (J9 ou J10) |
| Radiateur alu usiné (boitier_monture_8a_radiateur_alu.step) | 1 | Au fond du boîtier, sous les transistors ; plan des trous M3 dans pcb/usinage/ |
| Tapis thermique isolant en silicone très souple (Shore 00 de 30 environ), 1,5 mm, 36 x 20 mm | 4 | Un par axe entre le radiateur et la carte, sous les 8 transistors ; se découpent dans une plaque de 100 x 100 mm |
| Insert laiton M3 à chaud, 5,7 mm de long (trou de 4 mm) | 12 | 6 pour la carte, 6 pour le couvercle |
| Vis M3 x 6 | 10 | 6 pour la carte, 4 pour le radiateur (pas plus longues) |
| Vis M3 x 8 à tête fraisée | 6 | Fermeture du couvercle |
| Presse-étoupe M16 x 1,5 (câble de moteur ; vérifier le diamètre accepté) | 4 | Moteurs |
| Presse-étoupe M20 x 1,5 | 1 | Alimentation |
| Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm) | 3 | Raquette, GPS, PC |
| Vis M5 et rondelles | 4 | Boîtier sur la monture, à travers les pieds de 16 mm |

Boîtier à imprimer en 3D (PETG conseillé dehors) : boitier_monture_8a_base.stl, boitier_monture_8a_couvercle.stl et boitier_monture_8a_pieds.stl (ASA-CF), dans `pcb/monture_8a/`.

## Raquette

Télécommande à écran LCD 20 x 4. Facultative : la monture se pilote aussi depuis le PC. Boîtier de 113 x 158 x 39 mm.

### Composants de la carte, soudés par JLCPCB (15 pièces)

| Désignation | Qté | Repères |
|---|---|---|
| Barrette femelle 1 x 24, pas 2,54 mm (support du Teensy) | 2 | J_TEENSY1 J_TEENSY2 |
| Barrette mâle 1 x 4, pas 2,54 mm | 2 | J_GROVE J_LCD_I2C |
| Bouton poussoir 6 x 6 mm, 4,3 mm de haut (boutons imprimés calés dessus) | 5 | SW_DOWN SW_ENTER SW_LEFT SW_RIGHT SW_UP |
| MOSFET canal N BSS138 (SOT-23) | 2 | Q_SCL Q_SDA |
| Résistance 10 kOhm, CMS 0805 | 4 | R_SCL_3V3 R_SCL_5V R_SDA_3V3 R_SDA_5V |

### À prévoir en plus

| Désignation | Qté | Pour |
|---|---|---|
| Teensy 4.1 | 1 | S'enfiche sur J_TEENSY1 et J_TEENSY2 (barrettes femelles soudées par JLCPCB) |
| Barrette mâle 1 x 24, pas 2,54 mm | 2 | À souder sous le Teensy, sauf s'il est vendu avec ses broches |
| Écran LCD 2004 I2C (20 x 4, adaptateur PCF8574 au dos, 98 ou 99 x 60 mm) | 1 | Freenove ou équivalent, trous M3 à 93 x 55 mm, adresse 0x27 ou 0x3F |
| Entretoise M3 x 15 mm femelle-femelle | 4 | Écran sur la carte : plus longues que l'adaptateur I2C (12 mm s'il descend de moins de 11 mm) |
| Vis M3 x 6 | 12 | 8 pour l'écran sur ses entretoises, 4 pour la carte sur le fond |
| Vis M3 x 10 à tête fraisée | 4 | Fermeture de la face avant |
| Câble Dupont femelle-femelle 4 fils | 1 | Écran vers J_LCD_I2C (GND, 5V, SDA, SCL) |
| Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm) | 1 | Câble vers la monture |

Boîtier à imprimer en 3D (PETG conseillé dehors) : boitier_raquette_base.stl, boitier_raquette_face_avant.stl et boitier_raquette_boutons.stl (les 5 boutons), dans `pcb/raquette/`.

## Mise en station robotisée

Facultative, pour les montures équatoriales : deux moteurs tournent les vis de réglage en azimut et en hauteur, commandés par le PC (onglet Mise en station du module Caméra). Carte de 110 x 85 mm, reliée au PC par l'USB de son Arduino Nano, moteurs en 12 V.

### Composants de la carte, soudés par JLCPCB (32 pièces)

| Désignation | Qté | Repères |
|---|---|---|
| Barrette femelle 1 x 15, pas 2,54 mm (support du Nano) | 2 | J_NANO1 J_NANO2 |
| Barrette femelle 1 x 8, pas 2,54 mm (support StepStick) | 4 | DRV_ALT_L DRV_ALT_R DRV_AZ_L DRV_AZ_R |
| Barrette mâle 1 x 4, pas 2,54 mm | 1 | J_I2C |
| Bornier à vis 3 points, pas 3,5 mm | 2 | J_FC_ALT J_FC_AZ |
| Bornier à vis 4 points, pas 5,08 mm (DB128V) | 2 | M_ALT M_AZ |
| Condensateur 100nF, CMS 0805 | 5 | C_FC1 C_FC2 C_FC3 C_FC4 C_VS |
| Condensateur électrolytique 100uF 35V, CMS | 2 | C_ALT C_AZ |
| Condensateur électrolytique 470uF 35V, CMS | 1 | C_IN |
| Diode Schottky SS54 (40 V, 5 A, SMA) | 1 | D_IN |
| Fusible réarmable 2 A, 30 V (CMS 1812) | 1 | F_IN |
| Jack d'alimentation 12 V, 5,5 x 2,1 mm | 1 | J_12V |
| LED verte CMS 0805 | 1 | D_ACT |
| Résistance 1 kOhm, CMS 0805 | 1 | R_LED |
| Résistance 10 kOhm, CMS 0805 | 7 | R_EN_ALT R_EN_AZ R_FC1 R_FC2 R_FC3 R_FC4 R_VS2 |
| Résistance 47 kOhm, CMS 0805 | 1 | R_VS1 |

### À prévoir en plus

| Désignation | Qté | Pour |
|---|---|---|
| Arduino Nano (ATmega328P, 5 V, avec ses broches) | 1 | S'enfiche sur J_NANO1 et J_NANO2 (barrettes soudées par JLCPCB), prise USB vers le bord |
| Module driver StepStick TMC2209 (ou A4988, DRV8825) | 2 | Sur DRV_AZ et DRV_ALT ; pour un A4988 ou un DRV8825, fermer le pont RS sous le module |
| Moteur pas à pas NEMA 14 ou 17, avec réducteur si la vis est dure | 2 | Un par vis de réglage (azimut, hauteur), relié à la vis par un accouplement ou une courroie |
| Micro-rupteur de fin de course | 0 à 4 (facultatif) | Contact entre MIN ou MAX et GND : arrête le moteur en bout de course de la vis |
| Bloc d'alimentation 12 V, 2 A, jack 5,5 x 2,1 mm (centre +) | 1 | Moteurs ; le Nano est alimenté aussi par l'USB |
| Câble USB mini-B (ou USB-C selon le Nano) | 1 | Nano vers le PC |
| Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm) | 4 (5 avec l'I2C) | 2 moteurs, 2 câbles de fins de course ; le 5e trou, fermé par une fine peau, se perce pour l'I2C |
| Vis M3 x 6 | 4 | Carte sur les entretoises du fond (trous de 2,8 mm, la vis taraude le plastique) |
| Vis M3 x 10 à tête fraisée | 4 | Fermeture du couvercle |
| Vis M5 (ou M4) et rondelles | 4 | Boîtier sur la monture, par ses 4 pattes |

Boîtier à imprimer en 3D (PETG conseillé dehors) : boitier_mise_en_station_base.stl et boitier_mise_en_station_couvercle.stl, dans `pcb/mise_en_station/`.

## Câbles, alimentation et moteurs

| Désignation | Qté | Pour |
|---|---|---|
| Câble 4 conducteurs (GND, +5 V, TX, RX), 3 à 6,5 mm de diamètre | longueur au choix | Monture vers raquette : soudé sur J_DIN côté raquette |
| Boîtier Dupont femelle 1 x 4 et ses contacts | 1 par câble | Côté monture : J_RAQUETTE, J_GPS et J_PC_SERIAL sont des barrettes mâles 1 x 4 |
| Module GPS série alimenté en 5 V, sorties 3,3 V (type NEO-6M) | 1 (facultatif) | Sur J_GPS : heure et position automatiques |
| Adaptateur USB-série en 3,3 V (CP2102, FT232...) | 1 (facultatif) | Sur J_PC_SERIAL ; le port USB du Teensy suffit en général |
| Alimentation 36 V continu, 4 A au moins, ou bloc 12 V à jack | 1 | 36 V sur le bornier J_PWR_36V, ou 12 V sur le jack J_12V (pas les deux à la fois) |
| Moteurs pas à pas | 1 par axe | Selon la monture ; courant compatible avec les drivers choisis |

## Où acheter

- Composants des cartes, barrettes, borniers, presse-étoupes, visserie : LCSC (envoyé avec les cartes si elles sont commandées chez JLCPCB), Mouser, Farnell, Reichelt...
- Teensy 4.1 : PJRC ou ses revendeurs.
- Écran LCD 2004 I2C, drivers, modules StepStick, GPS : revendeurs Arduino, Amazon, AliExpress.

Au montage, coupez à ras les pattes de la double diode D_IN et du régulateur (TO-220) : sinon elles touchent le fond du boîtier.
