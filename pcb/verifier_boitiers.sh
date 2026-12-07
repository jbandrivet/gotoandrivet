#!/bin/sh
# Contrôle des boîtiers monture drivers externes et raquette face aux cartes ACTUELLES, dans FreeCAD :
#  - aucune pièce de la carte (modèles 3D KiCad), aucun gabarit (fiches, écrous de presse-étoupes, Teensy,
#    écran, boutons) ne touche le boîtier, la base et le couvercle ne se chevauchent pas ;
#  - la carte peut descendre d'en haut jusqu'à sa place (contour réel, échancrures comprises).
# Puis écrit, à côté de chaque .scad : les STL (impression, materiau="pla"), les STEP pour l'usinage dans
# l'aluminium (materiau="alu", trous de 2,5 à tarauder M3) et l'assemblage FreeCAD.
# Usage : sh pcb/verifier_boitiers.sh      (il faut openscad, kicad-cli et freecad.cmd)
# FreeCAD en snap ne lit pas /tmp : le travail se fait dans ~/snap/freecad/common/goto_boitiers.
set -e
cd "$(dirname "$0")"
P=$(pwd)
W=$HOME/snap/freecad/common/goto_boitiers
rm -rf "$W"; mkdir -p "$W"
export GOTO_BOITIERS_TRAVAIL="$W" GOTO_DEPOT_PCB="$P"

# 1. Copies sans hull() : l'OpenSCAD du snap FreeCAD (appelé pour les hull) ne démarre pas. Le hull de
#    4 cylindres d'angle est remplacé par la forme identique (2 pavés + 4 cylindres) ; volumes contrôlés.
python3 - "$W" <<'PY'
import re, sys
W = sys.argv[1]
mod = '''
module rr(r, H) {   // = hull() des 4 cylindres de rayon r aux coins (forme identique, sans hull)
    translate([r, 0, 0]) cube([outer_w - 2*r, outer_h, H]);
    translate([0, r, 0]) cube([outer_w, outer_h - 2*r, H]);
    for (p = [[r, r], [outer_w - r, r], [r, outer_h - r], [outer_w - r, outer_h - r]])
        translate([p[0], p[1], 0]) cylinder(r=r, h=H);
}
'''
pat = re.compile(r'hull\(\)\s*\{\s*translate\(\[(\w+), \1, 0\]\) cylinder\(r=\1, h=(\w+)\);(?:\s*translate\(\[[^\]]*\]\) cylinder\(r=\1, h=\2\);){3}\s*\}')
for src, dst in [("monture_ext/boitier_monture_ext.scad", "mext.scad"), ("raquette/boitier_raquette.scad", "raq.scad")]:
    s2, n = pat.subn(r'rr(\1, \2);', open(src).read())
    assert n == 2 and 'hull(' not in s2, src
    open(W + '/' + dst, 'w').write(s2 + mod)
PY
volume() { python3 - "$1" <<'PY'
import sys
v, t = [], 0.0
for l in open(sys.argv[1]):
    l = l.split()
    if l and l[0] == "vertex":
        v.append(tuple(map(float, l[1:])))
        if len(v) == 3:
            a, b, c = v; v = []
            t += (a[0]*(b[1]*c[2]-b[2]*c[1]) - a[1]*(b[0]*c[2]-b[2]*c[0]) + a[2]*(b[0]*c[1]-b[1]*c[0])) / 6
print(f"{abs(t):.2f}")
PY
}
for spec in "monture_ext/boitier_monture_ext.scad:mext:base:mext_base" "monture_ext/boitier_monture_ext.scad:mext:couvercle:mext_couv" \
            "raquette/boitier_raquette.scad:raq:base:raq_base" "raquette/boitier_raquette.scad:raq:face_avant:raq_face"; do
    src=${spec%%:*}; r=${spec#*:}; c=${r%%:*}; r=${r#*:}; m=${r%%:*}; o=${r#*:}
    openscad -D "mode=\"$m\"" -D 'materiau="alu"' -o "$W/$o.csg" "$W/$c.scad" 2>/dev/null
    openscad -D "mode=\"$m\"" -D 'materiau="alu"' -o "$W/a.stl" "$src" 2>/dev/null
    openscad -D "mode=\"$m\"" -D 'materiau="alu"' -o "$W/b.stl" "$W/$c.scad" 2>/dev/null
    [ "$(volume "$W/a.stl")" = "$(volume "$W/b.stl")" ] || { echo "copie sans hull différente : $src $m"; exit 1; }
done

# 2. Cartes actuelles (modèles 3D KiCad) et positions des empreintes, dans le repère des boîtiers
for c in monture_ext raquette; do
    kicad-cli pcb export step --user-origin 0x0mm --subst-models --force -o "$W/$c.step" "$c/$c.kicad_pcb" >/dev/null 2>&1
done
python3 - > "$W/empreintes.json" <<'PY'
import re, json
out = {}
for c, f, (ox, oy) in [("monture_ext", "monture_ext/monture_ext.kicad_pcb", (26, 114)), ("raquette", "raquette/raquette.kicad_pcb", (4, 154))]:
    s = open(f).read(); L = []
    for m in re.finditer(r'\n\t\(footprint "([^"]+)"', s):
        e = s.find('\n\t(footprint', m.end()); blk = s[m.start(): e if e > 0 else len(s)]
        at = re.search(r'\(at ([-\d.]+) ([-\d.]+)', blk); ref = re.search(r'\(property "Reference" "([^"]+)"', blk)
        L.append([ref.group(1) if ref else m.group(1), ox + float(at.group(1)), oy - float(at.group(2))])
    out[c] = L
print(json.dumps(out))
PY
cp monture_ext/boitier_monture_ext_assemblage.FCStd "$W/gabarits_monture_ext.FCStd"
cp raquette/boitier_raquette_assemblage.FCStd "$W/gabarits_raquette.FCStd"

# 3. Contrôle dans FreeCAD
freecad.cmd "$P/verifier_boitiers_freecad.py" > "$W/freecad.log" 2>&1 || true
[ -s "$W/verif_rapport.txt" ] || { echo "FreeCAD n'a rien écrit : voir $W/freecad.log"; exit 1; }
cat "$W/verif_rapport.txt"
if grep -q -E 'COLLISION|BLOQUE|valide False' "$W/verif_rapport.txt" || [ "$(grep -c '^STEP ' "$W/verif_rapport.txt")" != 4 ]; then
    echo "ÉCHEC : rien n'est recopié dans le dépôt"; exit 1
fi
grep -q 'base / couvercle : 0.000' "$W/verif_rapport.txt" || { echo "ÉCHEC : base et couvercle se chevauchent"; exit 1; }

# 4. Plans de taraudage (PDF pour JLCCNC) puis résultats dans le dépôt
python3 usinage/plans_taraudages.py "$W/trous.json" usinage >/dev/null
cp "$W/assemblage_monture_ext.FCStd" monture_ext/boitier_monture_ext_assemblage.FCStd
cp "$W/assemblage_raquette.FCStd" raquette/boitier_raquette_assemblage.FCStd
cp "$W/boitier_monture_ext_base_alu.step" "$W/boitier_monture_ext_couvercle_alu.step" monture_ext/
cp "$W/boitier_raquette_base_alu.step" "$W/boitier_raquette_face_avant_alu.step" raquette/
openscad -D 'mode="base"' -o monture_ext/boitier_monture_ext_base.stl monture_ext/boitier_monture_ext.scad 2>/dev/null
openscad -D 'mode="couvercle"' -o monture_ext/boitier_monture_ext_couvercle.stl monture_ext/boitier_monture_ext.scad 2>/dev/null
openscad -D 'mode="base"' -o raquette/boitier_raquette_base.stl raquette/boitier_raquette.scad 2>/dev/null
openscad -D 'mode="face_avant"' -o raquette/boitier_raquette_face_avant.stl raquette/boitier_raquette.scad 2>/dev/null
echo "OK : aucune collision, cartes montables ; STL, STEP alu et assemblages refaits"
