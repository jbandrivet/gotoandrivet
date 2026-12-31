"""Radiateur alu de la carte monture 8 A : plaque sous les transistors, ailettes sorties sous le boîtier.
Repère du boîtier (boitier_monture_8a.scad). Lancer : freecad.cmd radiateur.py (écrit le STEP et le STL à côté du script)."""
import FreeCAD as App, Part, json, os
V = App.Vector
ICI = os.path.dirname(os.path.abspath(__file__))
X0, X1, Y0, Y1 = 32.0, 196.0, 72.5, 110.5      # plaque : sous les 4 voies, entre les broches des borniers et H6
Z0, Z1 = 3.0, 7.8                              # posée sur le fond (Z 3) ; 1,2 mm sous la carte pour le tapis isolant
FX0, FX1, FY0 = 43.0, 185.0, 75.5              # bloc d'ailettes : 6 de 2 mm, rainures de 4 mm, 15 mm de haut
VIS = [(37.5, 79.0), (37.5, 104.0), (190.5, 79.0), (190.5, 104.0)]
s = Part.makeBox(X1 - X0, Y1 - Y0, Z1 - Z0, V(X0, Y0, Z0))
s = s.makeFillet(2.0, [e for e in s.Edges if abs(e.tangentAt(e.FirstParameter).z) > 0.99])
for i in range(6):
    s = s.fuse(Part.makeBox(FX1 - FX0, 2.0, 15.0, V(FX0, FY0 + 6 * i, Z0 - 15)))
for x, y in VIS:
    s = s.cut(Part.makeCylinder(1.25, 20, V(x, y, -5)))
s = s.removeSplitter()
s = s.makeChamfer(0.3, [e for e in s.Edges if abs(e.BoundBox.ZMin - Z1) < 1e-6 and abs(e.BoundBox.ZMax - Z1) < 1e-6 and e.Length > 8])
s.exportStep(ICI + "/boitier_monture_8a_radiateur_alu.step")
s.exportStl(ICI + "/radiateur.stl")
b = s.BoundBox
r = {"valide": s.isValid(), "solides": len(s.Solids), "volume_cm3": s.Volume / 1000, "masse_g": s.Volume * 2.7e-3,
     "surface_cm2": s.Area / 100, "dim": [b.XLength, b.YLength, b.ZLength], "z": [b.ZMin, b.ZMax]}
open(ICI + "/radiateur.json", "w").write(json.dumps(r))
