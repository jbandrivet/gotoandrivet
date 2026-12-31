#!/usr/bin/env python3
"""Fabrique boitier_monture_8a_P2S.3mf (Bambu Studio, P2S buse 0,4 acier trempé, Bambu ASA-CF) à partir des STL du dossier.

1. Bambu Studio en ligne de commande charge les STL avec les préréglages système
   (0.20mm Standard @BBL P2S, Bambu ASA-CF @BBL P2S 0.4 nozzle) ;
2. ce script met la base et les pieds sur le plateau 1, le couvercle sur le plateau 2 (hors de la zone de palpage x 153-216, y 235-256),
   met 4 parois, 25 % de remplissage et la plaque texturée PEI, et déclare ces changements dans different_settings_to_system
   (sinon la fenêtre de Bambu Studio revient au préréglage).
Lancer : python3 pcb/monture_8a/scripts/projet_bambu.py
"""
import json, os, re, shutil, subprocess, sys, tempfile, zipfile

ICI = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SORTIE = os.path.join(ICI, "boitier_monture_8a_P2S.3mf")
APP = "com.bambulab.BambuStudio"
loc = subprocess.run(["flatpak", "info", "--show-location", APP], capture_output=True, text=True, check=True).stdout.strip()
PROFILS = os.path.join(loc, "files/share/BambuStudio/profiles/BBL")
MACHINE = "machine/Bambu Lab P2S 0.4 nozzle.json"
PROCEDE = "process/0.20mm Standard @BBL P2S.json"
FILAMENT = "filament/Bambu ASA-CF @BBL P2S 0.4 nozzle.json"
# pièces, nombre, position du centre sur le plateau (mm)
PAS = 307.2      # écart entre deux plateaux dans le fichier (256 x 1,2)
PIECES = [("boitier_monture_8a_base", [(128, 95)]),
          ("boitier_monture_8a_pieds", [(60, 205)]),
          ("boitier_monture_8a_couvercle", [(PAS + 128, 105)])]
PLATEAUX = [["boitier_monture_8a_base", "boitier_monture_8a_pieds"], ["boitier_monture_8a_couvercle"]]
REGLAGES = {"wall_loops": "4", "sparse_infill_density": "25%"}            # réglages du procédé changés (déclarés)
PLAQUE = "Textured PEI Plate"

tmp = tempfile.mkdtemp(dir=os.path.expanduser("~"), prefix=".bambu_")       # hors de la clé USB, que Flatpak ne lit pas
try:
    # préréglages « à plat » : la ligne de commande ne suit pas les « inherits » d'un fichier copié
    # (sinon plateau 200 x 200 et G-code de départ générique)
    def a_plat(chemin):
        c = json.load(open(chemin))
        parent = c.pop("inherits", None)
        if parent:
            base = a_plat(os.path.join(os.path.dirname(chemin), parent + ".json"))
            base.update(c)
            c = base
        return c
    for f in (MACHINE, PROCEDE, FILAMENT):
        c = a_plat(os.path.join(PROFILS, f))
        json.dump(c, open(os.path.join(tmp, os.path.basename(f)), "w"), indent=4)
    for n, _ in PIECES:
        shutil.copy(os.path.join(ICI, n + ".stl"), tmp)
    stls = [os.path.join(tmp, n + ".stl") for n, _ in PIECES]
    brut = os.path.join(tmp, "brut.3mf")
    cmd = ["flatpak", "run", "--command=bambu-studio", APP,
           "--load-settings", ";".join(os.path.join(tmp, os.path.basename(f)) for f in (MACHINE, PROCEDE)),
           "--load-filaments", os.path.join(tmp, os.path.basename(FILAMENT)),
           "--arrange", "1", "--orient", "0",
           "--clone-objects", ",".join(str(len(p)) for _, p in PIECES),
           "--export-3mf", brut] + stls
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    if not os.path.exists(brut):
        sys.exit("Bambu Studio n'a pas fait le 3mf :\n" + r.stdout[-2000:] + r.stderr[-2000:])

    z = zipfile.ZipFile(brut)
    fichiers = {n: z.read(n) for n in z.namelist()}
    z.close()
    ms = fichiers["Metadata/model_settings.config"].decode()
    # nom de chaque objet
    noms = {}
    for m in re.finditer(r'<object id="(\d+)">(.*?)</object>', ms, re.S):
        n = re.search(r'key="name" value="([^"]*)"', m.group(2)).group(1)
        noms[m.group(1)] = re.sub(r"\.stl.*$", "", n)
    # positions
    pos = {}
    reste = {n: list(p) for n, p in PIECES}
    for oid in sorted(noms, key=int):
        pos[oid] = reste[noms[oid]].pop(0)
    assert not any(reste.values()), reste
    mod = fichiers["3D/3dmodel.model"].decode()
    # le fichier garde l'origine du STL : décalage entre cette origine et le centre de la pièce
    for m in re.finditer(r'<object id="(\d+)".*?<component [^>]*transform="([^"]*)"', mod, re.S):
        dx, dy = map(float, m.group(2).split()[9:11])
        pos[m.group(1)] = (pos[m.group(1)][0] - dx, pos[m.group(1)][1] - dy)
    mod = re.sub(r'<item objectid="(\d+)"((?:(?!transform=)[^>])*)transform="([^"]*)"',
                 lambda m: '<item objectid="%s"%stransform="1 0 0 0 1 0 0 0 1 %g %g %s"' % (
                     m.group(1), m.group(2), pos[m.group(1)][0], pos[m.group(1)][1], m.group(3).split()[11]), mod)
    fichiers["3D/3dmodel.model"] = mod.encode()
    # répartition sur les deux plateaux
    insts = {re.search(r'key="object_id" value="(\d+)"', m).group(1): m
             for m in re.findall(r"<model_instance>.*?</model_instance>", ms, re.S)}
    plaques = re.findall(r"<plate>.*?</plate>", ms, re.S)
    vide = re.sub(r"<model_instance>.*?</model_instance>\s*", "", plaques[0], flags=re.S)
    nouv = []
    for i, contenu in enumerate(PLATEAUX, 1):
        p = re.sub(r'(key="plater_id" value=")\d+', r"\g<1>%d" % i, vide)
        p = re.sub(r"plate_1\.", "plate_%d." % i, re.sub(r"_1\.png", "_%d.png" % i, p))
        nouv.append(p.replace("</plate>", "".join("  " + insts[o] + "\n    " for o in sorted(noms, key=int)
                                                  if noms[o] in contenu).rstrip() + "\n  </plate>"))
    debut, fin = ms.index(plaques[0]), ms.index(plaques[-1]) + len(plaques[-1])
    ms = ms[:debut] + "\n  ".join(nouv) + ms[fin:]
    fichiers["Metadata/model_settings.config"] = ms.encode()
    # réglages
    c = json.loads(fichiers["Metadata/project_settings.config"])
    for k, v in REGLAGES.items():
        c[k] = v
    c["curr_bed_type"] = PLAQUE
    d = c.get("different_settings_to_system", ["", "", ""])
    d[0] = ";".join(sorted(set(filter(None, d[0].split(";"))) | set(REGLAGES)))
    c["different_settings_to_system"] = d
    fichiers["Metadata/project_settings.config"] = json.dumps(c, indent=4).encode()
    with zipfile.ZipFile(SORTIE, "w", zipfile.ZIP_DEFLATED) as zo:
        for n, b in fichiers.items():
            zo.writestr(n, b)
    print("écrit :", SORTIE)
    for oid in sorted(noms, key=int):
        print("  objet %s %-12s origine %s" % (oid, noms[oid], pos[oid]))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
