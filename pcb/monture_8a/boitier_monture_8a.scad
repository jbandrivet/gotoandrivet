// ============================================================================
// BOÎTIER DE LA CARTE MONTURE 8 A (drivers intégrés) - GOTO-ANDRIVET
// Impression 3D en ASA-CF (ou ASA, PETG), sans support. Jamais imprimé ni essayé.
// Repère : X vers la droite, Y vers les moteurs, Z vers le haut ; Y_scad = 101 - Y_kicad.
// openscad -D 'mode="base"' -o base.stl boitier_monture_8a.scad   (base, couvercle, ensemble, ferme)
//   modes : base, couvercle, pieds (4 entretoises), ensemble, ferme
// ============================================================================
$fn = 48;

pcb_w = 170; pcb_h = 101; pcb_ep = 1.6;
paroi = 3; fond = 3; couv = 3;
ch_g = 26;          // chambre de câblage à gauche : alimentation (J5)
ch_d = 1;           // à droite : la carte est contre la paroi, pour l'USB du Teensy
ch_bas = 22;        // raquette, GPS, PC
ch_haut = 26;       // moteurs
sous_carte = 6;     // entretoises
haut_comp = 21.5;   // condensateurs 470 uF 63 V : 13 x 21 mm (ERG63V470M13X21)
vent_e = 25;        // ventilateur de 80 x 80 x 25 mm, vissé sous le couvercle
h = 60;             // hauteur de la base = 3 + 6 + 1,6 + 21,5 + 2,9 de jeu + 25

L = paroi + ch_g + pcb_w + ch_d + paroi;            // 203
P = paroi + ch_bas + pcb_h + ch_haut + paroi;       // 155
px = paroi + ch_g; py = paroi + ch_bas; pz = fond + sous_carte;
function kx(x) = px + x;            // position KiCad -> boîtier
function ky(y) = py + pcb_h - y;

insert_d = 4.0; insert_p = 7;       // inserts laiton M3 à chaud (5,7 mm de long)
trous_carte = [[4.2, 4.2], [165.8, 4.2], [4.2, 96.8], [165.8, 96.8], [85.4, 96.8], [84.6, 61.0]];
c = paroi + 3;
piliers = [[c, c], [L - c, c], [c, P - c], [L - c, P - c], [kx(78.5), c], [kx(78.5), P - c]];

moteurs = [18.5, 58.5, 98.5, 138.5];                // J1..J4
donnees = [[108, "RAQUETTE"], [129, "GPS"], [150, "PC"]];
vent = [kx(44), ky(45)];                            // au-dessus des voies AZ et ALT
usb_y = ky(83.62); usb_z = pz + pcb_ep + 14;        // Teensy sur ses supports

// Radiateur alu (scripts/radiateur.py) : plaque posée sur le fond, ailettes à travers la fenêtre
rad_f = [43, 185, 75.5, 107.5];                     // bloc d'ailettes X0, X1, Y0, Y1
rad_vis = [[37.5, 79], [37.5, 104], [190.5, 79], [190.5, 104]];
pied_h = 16;                                        // les ailettes descendent de 12 mm sous le fond

module pave(w, d, e, r = 5) { translate([r, r, 0]) linear_extrude(e) offset(r) square([w - 2 * r, d - 2 * r]); }
module oreille(x, y, s) {                           // patte de fixation, lumière pour vis M5
    difference() {
        hull() { translate([x + s * 8, y, 0]) cylinder(d = 16, h = 5); translate([x - s * 2, y - 11, 0]) cube([0.1 + 1, 22, 5]); }
        hull() for (d = [-2, 2]) translate([x + s * 8.5, y + d, -1]) cylinder(d = 5.5, h = 7);
    }
}

module base() {
    difference() {
        union() {
            difference() { pave(L, P, h); translate([paroi, paroi, fond]) pave(L - 2 * paroi, P - 2 * paroi, h, 2.5); }
            intersection() {                         // piliers du couvercle, fondus dans les parois
                pave(L, P, h);
                for (p = piliers) translate([p[0], p[1], 0]) cylinder(d = 9.5, h = h);
            }
            for (t = trous_carte) translate([kx(t[0]), ky(t[1]), fond - 0.5]) cylinder(d1 = 10, d2 = 7.4, h = sous_carte + 0.5);
            for (y = [16, P - 16]) { oreille(0, y, -1); oreille(L, y, 1); }
        }
        for (p = piliers) translate([p[0], p[1], h - insert_p - 1.5]) { cylinder(d = insert_d, h = 20); translate([0, 0, insert_p + 1]) cylinder(d1 = insert_d, d2 = insert_d + 1, h = 0.51); }
        for (t = trous_carte) translate([kx(t[0]), ky(t[1]), pz - insert_p]) cylinder(d = insert_d, h = 20);
        // fenêtre du radiateur et ses 4 vis M3 (par dessous)
        translate([rad_f[0] - 0.6, rad_f[2] - 0.6, -1]) cube([rad_f[1] - rad_f[0] + 1.2, rad_f[3] - rad_f[2] + 1.2, fond + 2]);
        for (v = rad_vis) translate([v[0], v[1], -1]) cylinder(d = 3.5, h = fond + 2);
        // moteurs : presse-étoupes M16 x 1,5
        for (x = moteurs) translate([kx(x), P - paroi - 1, 17]) rotate([-90, 0, 0]) cylinder(d = 16.4, h = paroi + 2);
        // alimentation : M20 x 1,5 en face de J5
        translate([-1, ky(83), 19]) rotate([0, 90, 0]) cylinder(d = 20.4, h = paroi + 2);
        // raquette, GPS, PC : PG7 ou M12 x 1,5
        for (d = donnees) translate([kx(d[0]), -1, 14]) rotate([-90, 0, 0]) cylinder(d = 12.5, h = paroi + 2);
        // micro-USB du Teensy : la fiche entière passe
        translate([L - paroi - 1, usb_y - 7.5, usb_z - 6]) cube([paroi + 2, 15, 12]);
        // sorties d'air : fentes verticales de 3 mm, loin du ventilateur
        for (i = [0 : 14]) for (y = [-1, P - paroi - 1]) translate([kx(82 + 5.6 * i), y, 36]) cube([3, paroi + 2, 18]);
        for (i = [0 : 10]) translate([L - paroi - 1, ky(66) + 5.6 * i, 16]) cube([paroi + 2, 3, 38]);
    }
}

module grille(d) {                                  // ouverture ronde barrée : anneaux et 6 rayons
    difference() {
        circle(d = d);
        for (r = [7 : 7 : d / 2]) difference() { circle(r = r + 1.1); circle(r = r - 1.1); }
        circle(r = 5);
        for (a = [0 : 30 : 179]) rotate(a) square([d, 2.2], center = true);
    }
}
module texte(x, y, s, t = 6, a = 0) { translate([x, y, couv - 0.6]) rotate(a) linear_extrude(1) text(s, size = t, halign = "center", valign = "center", font = "DejaVu Sans:style=Bold"); }

module couvercle() {                                // posé sur la base : dessous à Z = 0
    difference() {
        union() {
            pave(L, P, couv);
            translate([paroi + 0.35, paroi + 0.35, -2.5]) difference() {     // rebord d'emboîtement
                pave(L - 2 * paroi - 0.7, P - 2 * paroi - 0.7, 3, 2.2);
                translate([1.8, 1.8, -1]) pave(L - 2 * paroi - 4.3, P - 2 * paroi - 4.3, 5, 1.5);
                for (p = piliers) translate([p[0] - paroi - 0.35, p[1] - paroi - 0.35, -1]) cylinder(d = 10.5, h = 3.5);
            }
        }
        for (p = piliers) translate([p[0], p[1], -3]) { cylinder(d = 3.5, h = 10); translate([0, 0, couv + 3 - 1.9]) cylinder(d1 = 3.3, d2 = 7.1, h = 1.91); }
        translate([vent[0], vent[1], -1]) linear_extrude(couv + 2) grille(76);
        for (i = [-1, 1]) for (j = [-1, 1]) translate([vent[0] + i * 35.75, vent[1] + j * 35.75, -1]) cylinder(d = 5.4, h = 9);
        for (i = [0 : 3]) texte(kx(moteurs[i]), P - 10, ["AZ", "ALT", "DEROT", "FOCUS"][i], 5);
        for (d = donnees) texte(kx(d[0]), 9, d[1], 4);
        texte(10, ky(83), "24-48 V", 5, 90);
        texte(L - 7, usb_y, "USB", 4, 90);
        texte(kx(130), vent[1] + 5, "GotoAndrivet", 7);
        texte(kx(130), vent[1] - 7, "8 A", 7);
    }
}

module pieds() { for (i = [0, 1]) for (j = [0, 1]) translate([22 * i, 22 * j, 0]) difference() { cylinder(d = 16, h = pied_h); translate([0, 0, -1]) cylinder(d = 5.5, h = pied_h + 2); } }

mode = "ensemble";
if (mode == "base") base();
else if (mode == "couvercle") translate([0, P, couv]) rotate([180, 0, 0]) couvercle();   // sens d'impression : dessus sur le plateau
else if (mode == "pieds") pieds();
else if (mode == "couvercle_pose") translate([0, 0, h]) couvercle();
else if (mode == "ferme") { base(); translate([0, 0, h]) couvercle(); }
else { color([.25, .25, .27]) base(); for (x = [-8.5, L + 8.5]) for (y = [16, P - 16]) translate([x, y, -pied_h]) color([.35, .35, .38]) difference() { cylinder(d = 16, h = pied_h); translate([0, 0, -1]) cylinder(d = 5.5, h = 30); } color([.35, .35, .38]) translate([0, 0, h + 45]) couvercle(); }
