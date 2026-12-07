// ============================================================================
// BOITIER ERGONOMIQUE POUR TÉLÉCOMMANDE RAQUETTE GOTO-ANDRIVET
// Conçu pour impression 3D (PLA / PETG / ABS) ou usinage dans l'aluminium (materiau = "alu")
// ============================================================================

$fn = 40;

// Dimensions du PCB
pcb_w = 105;
pcb_h = 150;

// Paramètres du boîtier
wall = 2.5;
clearance = 1.5;
standoff_h = 5.0;
top_h = 3.5;        // Hauteur face avant (plaque 2,5 mm + rebord 1 mm)

// Matériau : "pla" (impression 3D, vis M3 qui taraudent le plastique : trous de 2,8)
// ou "alu" (usinage : trous de 2,5 taraudés M3 à l'usine). openscad -D 'materiau="alu"' ...
materiau = "pla";
vis_d = materiau == "alu" ? 2.5 : 2.8;   // trous des vis M3 de la carte et de la face avant
// Les 4 piliers d'angle (Ø 6) sont centrés sur les coins de la carte : la carte a des coins
// échancrés en quart de cercle de 3,5 mm (RAQUETTE_CORNER_NOTCH dans build_kicad_pcbs.py) pour
// descendre à côté d'eux. Sans échancrure, la carte ne peut pas entrer dans le boîtier.

// Écran LCD 2004 I2C (Freenove ou équivalent, 98 x 60 mm, trous M3 à 93 x 55 mm) fixé sur 4 entretoises
// M3 posées sur la carte. Son adaptateur I2C, au dos, descend d'environ 10 à 12 mm sous le circuit
// de l'écran : les entretoises doivent être plus longues que lui. La hauteur du boîtier en découle,
// pour que le cadre de l'écran arrive juste sous la fenêtre.
lcd_entretoise = 15;   // longueur des entretoises (12 si l'adaptateur descend de moins de 11 mm)
lcd_avant = 12;        // du dessous du circuit de l'écran au-dessus de son cadre métallique
lcd_jeu = 0.4;         // entre le cadre de l'écran et le dessous de la face avant
dessus_carte = wall + standoff_h + 1.6;   // Z = 9,1
// Coque arrière : 35,5 mm avec des entretoises de 15 (boîtier de 39 mm), 32,5 avec 12 (36 mm).
base_h = dessus_carte + lcd_entretoise + lcd_avant + lcd_jeu - (top_h - wall);

inner_w = pcb_w + 2 * clearance;
inner_h = pcb_h + 2 * clearance;
outer_w = inner_w + 2 * wall;
outer_h = inner_h + 2 * wall;

// Centre X de la raquette
cx = outer_w / 2.0;

// Presse-étoupe PG7 ou M12 x 1,5 (câble de 3 à 6,5 mm), contre-écrou de 15 mm sur plats à
// l'intérieur. Centre à Z = 18,5 : l'écrou (17,3 mm sur angles) passe entre le bord de la carte
// (Z 9,1) et la face avant (Z 27,5).
pe_d = 12.5;                                // Trou de passage du filetage
pe_z = 18.5;                                // Hauteur du centre
pe_cable_x = cx;                            // Câble monture : bas, au centre, face aux pastilles J_DIN
                                            // (l'écran et la prise Grove restent câblés à l'intérieur)

// ----------------------------------------------------------------------------
// 1. COQUE ARRIÈRE (BASE DU BOÎTIER)
// ----------------------------------------------------------------------------
module raquette_base() {
    difference() {
        union() {
            difference() {
        // Forme extérieure arrondie et ergonomique en main
        hull() {
            translate([6, 6, 0]) cylinder(r=6, h=base_h);
            translate([outer_w - 6, 6, 0]) cylinder(r=6, h=base_h);
            translate([6, outer_h - 6, 0]) cylinder(r=6, h=base_h);
            translate([outer_w - 6, outer_h - 6, 0]) cylinder(r=6, h=base_h);
        }

        // Cavité intérieure
        translate([wall, wall, wall])
            cube([inner_w, inner_h, base_h + 1]);

        // Presse-étoupe du câble vers la monture, en bas au centre
        translate([pe_cable_x, -1, pe_z])
            rotate([-90, 0, 0]) cylinder(d=pe_d, h=wall + 2, $fn=64);

        // Trous filetés M3 dans les 4 coins pour la fermeture
        corners = [
        [wall + 1.5, wall + 1.5],
        [outer_w - wall - 1.5, wall + 1.5],
        [wall + 1.5, outer_h - wall - 1.5],
        [outer_w - wall - 1.5, outer_h - wall - 1.5]
    ];
        for (c = corners) {
            translate([c[0], c[1], base_h - 10])
                cylinder(d=vis_d, h=12);
        }
    }

    // Piliers de fixation du PCB
    pcb_holes = [
        [clearance + 5, clearance + 5],
        [clearance + pcb_w - 5, clearance + 5],
        [clearance + 5, clearance + pcb_h - 5],
        [clearance + pcb_w - 5, clearance + pcb_h - 5]
    ];
    for (p = pcb_holes) {
        translate([wall + p[0], wall + p[1], wall]) {
            difference() {
                cylinder(d=7.0, h=standoff_h);
                cylinder(d=vis_d, h=standoff_h + 1);
            }
        }
    }

    // Renforts des 4 coins
    corners = [
        [wall + 1.5, wall + 1.5],
        [outer_w - wall - 1.5, wall + 1.5],
        [wall + 1.5, outer_h - wall - 1.5],
        [outer_w - wall - 1.5, outer_h - wall - 1.5]
    ];
    for (c = corners) {
        translate([c[0], c[1], wall]) {
            difference() {
                cylinder(d=6.0, h=base_h - wall);
                translate([0, 0, base_h - wall - 10])
                    cylinder(d=vis_d, h=11);
            }
        }
    }
        }
        // (Plus d'entaille des piliers à hauteur de carte : les coins de la carte sont échancrés.
        //  L'entaille ne servait qu'à la carte posée, pas à sa descente, et serait une contre-dépouille
        //  impossible à fraiser par le dessus en aluminium.)
    }
}

// ----------------------------------------------------------------------------
// 2. FACE AVANT (FENÊTRE ÉCRAN LCD + OUVERTURES DES TOUCHES D-PAD)
// ----------------------------------------------------------------------------
module raquette_face_avant() {
    difference() {
        union() {
            // Façade avec bords arrondis
            hull() {
                translate([6, 6, 0]) cylinder(r=6, h=top_h);
                translate([outer_w - 6, 6, 0]) cylinder(r=6, h=top_h);
                translate([6, outer_h - 6, 0]) cylinder(r=6, h=top_h);
                translate([outer_w - 6, outer_h - 6, 0]) cylinder(r=6, h=top_h);
            }
        }

        // Évidement interne
        translate([wall, wall, -1])
            cube([inner_w, inner_h, top_h - wall + 1]);

        // A. Fenêtre de l'écran LCD 2004 (zone visible 76 x 25,2 mm)
        // Centrée à Y = 110 (puisque dans KiCad l'écran est à Y=40, et la carte fait 150)
        lcd_y = wall + clearance + 110;
        translate([cx - 38, lcd_y - 13, -1]) {
            cube([76, 26, top_h + 2]);
        }

        // B. 5 Trous circulaires pour les boutons du D-Pad (10 mm pour capuchons)
        // L'empreinte SW_PUSH_6mm a son origine sur la pastille 1 : le poussoir est décalé de
        // (+3.25, +2.25) mm dans KiCad. ENTER : origine (52.5, 120) -> centre (55.75, 122.25)
        // -> X = cx + 3.25, Y_scad = 150 - 122.25 = 27.75
        btn_x = cx + 3.25;
        btn_y = wall + clearance + 27.75;
        btn_spacing = 15;
        buttons = [
            [btn_x, btn_y + btn_spacing],           // HAUT (plus haut en Y)
            [btn_x - btn_spacing, btn_y],           // GAUCHE
            [btn_x, btn_y],                         // ENTER / OK
            [btn_x + btn_spacing, btn_y],           // DROITE
            [btn_x, btn_y - btn_spacing]            // BAS (plus bas en Y)
        ];
        for (b = buttons) {
            translate([b[0], b[1], -1])
                cylinder(d=10.0, h=top_h + 2);
        }

        // C. Trous de passage des 4 vis de fermeture M3 chanfreinées
        corners = [
        [wall + 1.5, wall + 1.5],
        [outer_w - wall - 1.5, wall + 1.5],
        [wall + 1.5, outer_h - wall - 1.5],
        [outer_w - wall - 1.5, outer_h - wall - 1.5]
    ];
        for (c = corners) {
            translate([c[0], c[1], -1]) {
                cylinder(d=3.4, h=top_h + 2);
                translate([0, 0, top_h - 2])
                    cylinder(d1=3.4, d2=6.5, h=2.5);
            }
        }
    }
}

// ----------------------------------------------------------------------------
// CHOIX DU MODELE
// ----------------------------------------------------------------------------
mode = "ensemble";

if (mode == "base") {
    raquette_base();
} else if (mode == "face_avant") {
    raquette_face_avant();
} else {
    color([0.25, 0.25, 0.25]) raquette_base();
    color([0.85, 0.85, 0.85, 0.9])
        translate([0, 0, base_h + 25])
            raquette_face_avant();
}
