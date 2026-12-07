#!/usr/bin/env python3
"""Plans de taraudage (PDF) des bases alu des boîtiers, pour JLCCNC.
Lit trous.json écrit par verifier_boitiers (trous Ø2,5 relevés dans les STEP alu).
Usage : python3 plans_taraudages.py <trous.json> <dossier_sortie>"""
import json, sys, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, Circle

data = json.load(open(sys.argv[1])); out = sys.argv[2]
titres = {"boitier_monture_ext_base_alu": "GotoAndrivet - base du boîtier monture (drivers externes)",
          "boitier_raquette_base_alu": "GotoAndrivet - base du boîtier raquette"}
for nom, d in data.items():
    W, H, Z = d["dim"]
    fig, ax = plt.subplots(figsize=(11.69, 8.27))
    ax.add_patch(FancyBboxPatch((0, 0), W, H, boxstyle="round,pad=0,rounding_size=3", fill=False, lw=1.2))
    lignes = []
    for i, (x, y, z0, z1) in enumerate(d["trous"], 1):
        prof = z1 - z0
        haut = z1 >= Z - 0.01
        filet = min(8.0, prof - 1.0)   # trou borgne : filet 1 mm moins profond que l'avant-trou
        ax.add_patch(Circle((x, y), 1.25, fill=False, lw=1, color="red"))
        ax.plot([x - 3, x + 3], [y, y], lw=0.4, color="red"); ax.plot([x, x], [y - 3, y + 3], lw=0.4, color="red")
        sx = 1 if x < W / 2 else -1; sy = 1 if y < H / 2 else -1
        if haut: sx, sy = -sx, -sy          # vis du couvercle : numéro vers l'extérieur
        ax.annotate(str(i), (x, y), (x + 5 * sx, y + 5 * sy), fontsize=9, color="red", ha="center", va="center")
        lignes.append("%d   X %.1f   Y %.1f   M3 thread depth %.0f mm, blind, drill Ø2.5 depth %.1f, opening +Z   (%s)"
                      % (i, x, y, filet, prof, "lid screw / vis du couvercle" if haut else "PCB screw / vis de la carte"))
    ax.set_xlim(-15, W + 15); ax.set_ylim(-15, H + 15); ax.set_aspect("equal")
    ax.set_xlabel("X (mm)"); ax.set_ylabel("Y (mm)")
    ax.set_title("%s\nvue de dessus, origine = coin X0 Y0 du STEP, %.0f x %.0f x %.1f mm" % (titres.get(nom, nom), W, H, Z), fontsize=11)
    ax.grid(True, lw=0.2)
    txt = ("THREADED HOLES / TROUS TARAUDES : %d x M3x0.5 (6H)\n" % len(lignes)) + "\n".join(lignes) + \
          "\nAll other holes: plain, no thread. Material Al 6061-T6, black anodizing. Tolerances ISO 2768-m." \
          "\nAutres trous : lisses, sans filetage."
    fig.text(0.06, 0.02, txt, fontsize=8, family="monospace", va="bottom")
    fig.subplots_adjust(bottom=0.30, top=0.90)
    fig.savefig(os.path.join(out, nom + "_taraudages.pdf"))
    print("écrit", nom)
