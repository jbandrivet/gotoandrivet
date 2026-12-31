"""Construit la carte « monture 8 A » (4 drivers TMC5160A intégrés) depuis le schéma : 4 couches, 1 oz, JLCPCB.

Dessus : composants et puissance. Interne 1 : masse pleine. Interne 2 : alimentation 24-48 V (masse sous le Teensy).
Dessous : sorties moteur, masse et signaux. Les 4 voies ont exactement le même dessin, décalé de 40 mm.
Usage : python3 scripts/generer_pcb.py [--place-only | --voie | --refaire-voie]
La voie routée est gardée dans scripts/voie.kicad_pcb : après un changement dans les voies, --refaire-voie.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

import pcbnew

sys.excepthook = sys.__excepthook__  # le crochet apport d’Ubuntu plante avec pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
NAME = "monture_8a"
PCB = os.path.join(PROJ, NAME + ".kicad_pcb")
FPDIR = "/usr/share/kicad/footprints"
JAVA = os.environ.get("JAVA", os.path.join(HERE, "java21_docker.sh"))
FREEROUTING = os.environ.get("FREEROUTING", os.path.expanduser("~/.kicad-mcp/freerouting.jar"))
MM = pcbnew.FromMM

W, H = 170.0, 101.0
OX, OY = 50.0, 50.0
TILE, X1 = 40.0, 5.0             # pas des voies, bord gauche de la première
COL = (5.2, 14.8, 24.4, 34.0)    # demi-ponts B1, B2, A1, A2
YH, YL, YS, CX, CY = 24.0, 35.0, 44.7, 19.6, 63.3   # transistors haut / bas, shunts, puce
CIBLES = ((7.1, 8.9, 10.7), (16.5, 18.3, 20.1), (26.1, 27.9, 29.7), (31.7, 36.4, 38.2))   # abscisses de la rangée
AXES = ("AZ", "ALT", "DEROT", "FOCUS")
OUTS = ("1B", "1A", "2A", "2B")  # sortie de chaque demi-pont, dans l'ordre des colonnes et du bornier


def place():
    p = {}
    for k in range(1, 5):
        tx = X1 + TILE * (k - 1)
        cx = tx + CX
        p[f"J{k}"] = (tx + 13.5, 8.0, 180)
        p[f"C{k}51"] = (tx + 28.8, 8.0, 0)
        for i, c in enumerate(COL):
            x = tx + c
            p[f"Q{k}{1 + 2 * i}"] = (x, YH, 90)
            p[f"Q{k}{2 + 2 * i}"] = (x, YL, 90)
            p[f"C{k}1{1 + i}"] = (x - 2.1, 17.6, 90)
            p[f"C{k}2{1 + i}"] = (x + 1.5, 17.6, 90)
            p[f"C{k}0{5 + i}"] = (x + 4.75, YL - 1.6, 270)
            p[f"R{k}1{1 + i}"] = (x - 1.0, YS, 90)
        # rangée sous les shunts : surélévation, grille haute, grille basse de chaque demi-pont
        for i, (tc, th, tl) in enumerate(CIBLES):
            p[f"C{k}0{1 + i}"] = (tx + tc, 53.1, 90)
            p[f"R{k}0{1 + 2 * i}"] = (tx + th, 53.1, 270)
            p[f"R{k}0{2 + 2 * i}"] = (tx + tl, 53.1, 270)
        p[f"U{k}"] = (cx, CY, 0)
        for ref, dx, dy, rot in (("C42", -7.9, -2.6, 180), ("C41", -7.9, -1.0, 180), ("C44", -7.9, 0.6, 180),
                                 ("C31", -7.9, 2.2, 180), ("C32", -7.9, 3.8, 180),
                                 ("C43", -11.3, -2.6, 180), ("R21", -11.3, 0.6, 0), ("R22", -11.3, 2.2, 0),
                                 ("R23", -11.3, 3.8, 0), ("R24", -11.3, 5.4, 0),
                                 ("C48", 7.4, -2.6, 0), ("C49", 7.4, -1.0, 180), ("C45", 7.4, 0.6, 0), ("R32", 7.4, 2.2, 180),
                                 ("C47", 10.6, -2.6, 0), ("R31", 10.6, 0.6, 180), ("R33", -5.0, 6.5, 0), ("C46", 2.5, 6.5, 0)):
            p[ref[0] + str(k) + ref[1:]] = (cx + dx, CY + dy, rot)
    p.update({
        "J5": (8.0, 83.0, 270), "F1": (19.5, 78.0, 0), "Q50": (31.0, 78.0, 0), "U5": (31.5, 83.4, 0),
        "C501": (26.6, 82.4, 0), "C502": (26.6, 84.2, 180), "D1": (43.0, 78.0, 0),
        "C504": (23.4, 93.3, 180), "C505": (32.2, 93.3, 0), "C506": (46.0, 93.3, 0),
        "C510": (54.7, 72.4, 180), "C511": (54.7, 75.8, 180), "U6": (72.0, 78.0, 0), "D2": (53.2, 80.0, 180),
        "L1": (62.5, 91.0, 180), "C512": (74.5, 91.0, 0), "C513": (76.2, 97.0, 0),
        "BZ1": (96.0, 78.0, 0), "D3": (96.0, 86.0, 0), "R502": (90.5, 88.0, 90), "Q51": (96.0, 89.8, 0),
        "R503": (96.0, 93.0, 0), "R504": (91.0, 93.0, 0),
        "J6": (166.8, 76.0, 270), "J7": (166.8 - 58.42, 91.24, 90), "C503": (103.6, 92.0, 90),
        "J8": (112.0, 97.2, 90), "J9": (129.0, 97.2, 90), "J10": (146.0, 97.2, 90),
        "H1": (4.2, 4.2, 0), "H2": (165.8, 4.2, 0), "H3": (4.2, 96.8, 0), "H4": (165.8, 96.8, 0),
        "H5": (85.4, 96.8, 0), "H6": (84.6, 61.0, 0),
    })
    return {r: (*v, "F") for r, v in p.items()}


PLACE = place()
CLASSES = [  # nom, piste, isolement, via, perçage, nets
    ("Puissance", 0.3, 0.2, 0.6, 0.3, ["PWR_IN", "VFUS", "SW"]),
    ("Grilles", 0.25, 0.15, 0.6, 0.3, [f"{a}_{t}{h}" for a in AXES for t in ("H", "L", "GH", "GL", "C") for h in ("A1", "A2", "B1", "B2")]
     + [f"{a}_{o}" for a in AXES for o in OUTS]),
    ("Alim", 0.5, 0.2, 0.6, 0.3, ["+5V"]),
    ("Masse", 0.25, 0.15, 0.6, 0.3, ["GND", "VM", "+3V3"] + [f"{a}_{t}" for a in AXES for t in ("12V", "5V", "VCC")]),
]


def textes():
    t = [("GOTO ANDRIVET", 91.0, 73.5 - 3.2, 1.2, "F")][:0]
    for k, ax in enumerate(AXES):
        tx = X1 + TILE * k
        t.append((f"MOTEUR {ax}", tx + 13.5, 1.6, 1.2, "F"))
        for o, dx in zip(OUTS, (-7.62, -2.54, 2.54, 7.62)):
            t.append((o, tx + 13.5 + dx, 14.2, 1.0, "F"))
        t.append((f"{ax} {'8 A' if k < 2 else '3 A'}", tx + 34.0, 68.4, 1.0, "F"))
        t.append((f"{ax} : {'8 A' if k < 2 else '3 A'} MAXI PAR PHASE", tx + 20.0, 50.0, 1.0, "B"))
    t += [("24-48V", 17.6, 72.0, 1.2, "F"), ("+", 14.6, 75.4, 1.5, "F"), ("+", 14.6, 80.5, 1.5, "F"), ("-", 14.4, 86.5, 1.5, "F"), ("-", 14.2, 89.4, 1.5, "F"),
          ("TEENSY 4.1", 137.6, 82.2, 1.5, "F"), ("USB >", 160.5, 85.0, 1.2, "F"),
          ("RAQUETTE", 115.8, 100.0, 1.0, "F"), ("GPS", 132.8, 100.0, 1.0, "F"), ("PC SERIAL 3V3", 149.8, 100.0, 1.0, "F"),
          ("GOTO ANDRIVET - MONTURE 8 A v1.0", 128.0, 82.0, 1.5, "B"), ("ALIM 24 A 48 V, JAMAIS PLUS DE 52 V", 128.0, 86.0, 1.2, "B"),
          ("NE JAMAIS DEBRANCHER UN MOTEUR SOUS TENSION", 128.0, 89.5, 1.2, "B")]
    for x, noms in ((112.0, ("GND", "+5V", "RX3", "TX3")), (129.0, ("RX4", "TX4", "+5V", "GND")), (146.0, ("GND", "+5V", "TX6", "RX6"))):
        for i, n in enumerate(noms):
            t.append((n, x + 2.54 * i, 94.25, 1.0, "V"))
    return t


TEXTS = textes()


# ---------------------------------------------------------------------------
def run(cmd, **kw):
    r = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if r.returncode not in (0, 5):
        raise RuntimeError(f"{cmd[0]} : {r.stderr[-2000:]}")
    return r


def netlist():
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "n.xml")
        run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", out,
             os.path.join(PROJ, NAME + ".kicad_sch")])
        root = ET.parse(out).getroot()
    comps = {}
    for c in root.iter("comp"):
        ref = c.get("ref")
        fields = {f.get("name"): (f.text or "") for f in c.iter("field")}
        tst = c.find("sheetpath").get("tstamps") + c.find("tstamps").text.split()[0]
        comps[ref] = dict(value=c.findtext("value"), footprint=c.findtext("footprint"),
                          path=tst, fields=fields, pins={})
    for n in root.iter("net"):
        name = n.get("name")
        if name.startswith("unconnected-"):
            name = name.replace("/", "{slash}")
        for nd in n.iter("node"):
            if nd.get("ref") in comps:
                comps[nd.get("ref")]["pins"][nd.get("pin")] = name
    return comps


def set_rules():
    pro = os.path.join(PROJ, NAME + ".kicad_pro")
    if not os.path.exists(pro):
        run(["kicad-cli", "version"])
        b = pcbnew.CreateEmptyBoard()
        b.Save(PCB)
        pcbnew.GetSettingsManager().LoadProject(pro)
        pcbnew.GetSettingsManager().SaveProject(pro)
    d = json.load(open(pro))
    ns = d["net_settings"]
    default = next(c for c in ns["classes"] if c["name"] == "Default")
    default.update(track_width=0.2, clearance=0.15, via_diameter=0.6, via_drill=0.3)
    classes = [default]
    patterns = []
    for i, (cname, w, clr, vd, vdr, nets) in enumerate(CLASSES):
        c = dict(default)
        c.update(name=cname, track_width=w, clearance=clr, priority=i)
        if vd:
            c.update(via_diameter=vd, via_drill=vdr)
        classes.append(c)
        patterns += [{"netclass": cname, "pattern": "/" + n} for n in nets]
    ns["classes"] = classes
    ns["netclass_patterns"] = patterns
    rules = d["board"]["design_settings"]["rules"]
    rules.update(min_clearance=0.15, min_track_width=0.2, min_copper_edge_clearance=0.3, min_via_diameter=0.5,
                 min_via_annular_width=0.13, min_through_hole_diameter=0.3, min_hole_clearance=0.25,
                 min_hole_to_hole=0.5, min_connection=0.15, min_resolved_spokes=1)
    sev = d["board"]["design_settings"]["rule_severities"]
    for k in ("footprint_filters_mismatch", "footprint_type_mismatch", "track_not_centered_on_via",
              "tuning_profile_track_geometries", "lib_footprint_mismatch", "lib_footprint_issues"):
        sev[k] = "ignore"
    for k in ("missing_courtyard", "npth_inside_courtyard", "pth_inside_courtyard"):
        sev[k] = "warning"
    json.dump(d, open(pro, "w"), indent=2)


def load_fp(fpid):
    lib, name = fpid.split(":", 1)
    path = os.path.join(PROJ, "..", "lib", "JLC.pretty") if lib == "JLC" else os.path.join(FPDIR, lib + ".pretty")
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        raise RuntimeError(f"empreinte introuvable : {fpid}")
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def P(x, y):
    return pcbnew.VECTOR2I(MM(OX + x), MM(OY + y))


def outline(board):
    s = pcbnew.PCB_SHAPE(board)
    s.SetShape(pcbnew.SHAPE_T_RECT)
    s.SetStart(P(0, 0))
    s.SetEnd(P(W, H))
    s.SetLayer(pcbnew.Edge_Cuts)
    s.SetWidth(MM(0.1))
    board.Add(s)


def rule_area(board, pts, layers=(pcbnew.F_Cu, pcbnew.B_Cu), name=""):
    z = pcbnew.ZONE(board)
    z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowPads(False)
    z.SetDoNotAllowFootprints(False)
    z.SetDoNotAllowZoneFills(True)
    if name:
        z.SetZoneName(name)
    ls = pcbnew.LSET()
    for l in layers:
        ls.AddLayer(l)
    z.SetLayerSet(ls)
    o = z.Outline()
    o.NewOutline()
    for x, y in pts:
        o.Append(MM(OX + x), MM(OY + y))
    board.Add(z)
    return z


def add_zone(board, net, layer, prio, pts, clearance=0.3):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(net)
    z.SetAssignedPriority(prio)
    z.SetLocalClearance(MM(clearance))
    z.SetMinThickness(MM(0.25))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THT_THERMAL)
    z.SetThermalReliefGap(MM(0.4))
    z.SetThermalReliefSpokeWidth(MM(0.6))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    o = z.Outline()
    o.NewOutline()
    for x, y in pts:
        o.Append(MM(OX + x), MM(OY + y))
    board.Add(z)
    return z


def build():
    set_rules()
    if os.path.exists(PCB):
        os.remove(PCB)
    board = pcbnew.CreateEmptyBoard()
    board.SetCopperLayerCount(4)
    for l in (pcbnew.In1_Cu, pcbnew.In2_Cu):
        board.SetLayerType(l, pcbnew.LT_POWER)
    outline(board)
    comps = netlist()
    missing = set(comps) - set(PLACE)
    extra = set(PLACE) - set(comps)
    if missing or extra:
        raise RuntimeError(f"placement incomplet : manquants {sorted(missing)} en trop {sorted(extra)}")
    nets = {}
    for c in comps.values():
        for n in c["pins"].values():
            if n not in nets:
                ni = pcbnew.NETINFO_ITEM(board, n)
                board.Add(ni)
                nets[n] = ni
    for ref, c in sorted(comps.items()):
        fp = load_fp(c["footprint"])
        fp.SetReference(ref)
        fp.SetValue(c["value"])
        for k, v in c["fields"].items():
            if k not in ("Footprint",) and (v or k in ("Datasheet", "Description")):
                fp.SetField(k, v)
                f = fp.GetField(k)
                if f and k not in ("Reference", "Value"):
                    f.SetVisible(False)
        if ref.startswith("H"):
            fp.Reference().SetVisible(False)
        fp.Value().SetVisible(False)
        fp.Reference().SetLayer(pcbnew.F_Fab)
        fp.SetPath(pcbnew.KIID_PATH(c["path"]))
        fp.SetSheetname("/")
        fp.SetSheetfile(NAME + ".kicad_sch")
        x, y, rot, side = PLACE[ref]
        board.Add(fp)
        fp.SetPosition(P(x, y))
        if side == "B":
            fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        fp.SetOrientationDegrees(rot)
        for pad in fp.Pads():
            n = c["pins"].get(pad.GetNumber())
            if n and n in nets:
                pad.SetNet(nets[n])
            if ref == "J5":     # 10 A : cuivre plein autour des bornes, sans rayons
                pad.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
        for g in fp.GraphicalItems():  # JLCPCB : trait de sérigraphie 0,15 mm minimum
            if g.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS) and isinstance(g, pcbnew.PCB_SHAPE) \
                    and g.GetWidth() < MM(0.15):
                g.SetWidth(MM(0.15))
    for txt, x, y, h, side in TEXTS:
        t = pcbnew.PCB_TEXT(board)
        t.SetText(txt)
        t.SetPosition(P(x, y))
        t.SetLayer(pcbnew.B_SilkS if side == "B" else pcbnew.F_SilkS)
        t.SetTextSize(pcbnew.VECTOR2I(MM(h), MM(h)))
        t.SetTextThickness(MM(max(0.15, h * 0.15)))
        if side == "V":
            t.SetTextAngleDegrees(90)
        if side == "B":
            t.SetMirrored(True)
        board.Add(t)
    board.Save(PCB)


TOP, BOT = pcbnew.F_Cu, pcbnew.B_Cu
IN1, IN2 = pcbnew.In1_Cu, pcbnew.In2_Cu


def rect(x0, y0, x1, y1):
    return [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]


def puissance():
    """Plans (net, couche, contour, réservé), vias et amorces de puissance."""
    plans, vias, pistes = [], [], []
    for k, ax in enumerate(AXES):
        tx = X1 + TILE * k
        n = lambda t: f"{ax}_{t}"
        plans.append(("VM", TOP, rect(tx + 0.3, 18.2, tx + 39.4, YH + 1.4), True))
        for i, (c, o) in enumerate(zip(COL, OUTS)):
            x, pin = tx + c, tx + 13.5 - 7.62 + 5.08 * i
            plans.append((n(o), TOP, [(x - 4.4, 26.2), (x + 4.4, 26.2), (x + 5.2, 27.6), (x + 5.2, 33.2), (x + 2.5, 33.2), (x + 2.5, YL + 1.4),
                                      (x - 2.5, YL + 1.4), (x - 2.5, 33.2), (x - 4.1, 33.2), (x - 4.1, 27.6)], True))
            d = 3.5 if i == 3 else 2.3     # la dernière sortie, la plus longue, s'élargit vers le condensateur
            plans.append((n(o), BOT, [(pin - (3.4 if i == 0 else 2.3), 4.5), (pin + d, 4.5), (pin + d, 10.6), (x + 4.5, 26.0), (x + 4.5, 27.2), (x + 1.2, 27.2),
                                      (x + 1.2, 30.9), (x - 4.5, 30.9), (x - 4.5, 26.0), (pin - (3.4 if i == 0 else 2.3), 10.6)], True))
            vias += [(n(o), x - 3.9 + 1.1 * j, y) for j in range(5) for y in (28.9, 30.1)]
            vias += [("VM", x + 4.8 + dx, y) for dx in (-0.6, 0.6) for y in (19.0, 20.4, 21.8, 23.2, 24.6) if x + 4.8 + dx < tx + 39.2]
            vias += [("GND", x + dx, 14.75) for dx in (-2.5, -1.7, 1.1, 1.9)]
            vias += [("GND", x + 4.75, 35.7)]
            vias += [("GND", x - 1.0 + dx, y) for dx in (-1.5, -0.5, 0.5, 1.5) for y in (49.0, 50.0)]
            hb = ("B1", "B2", "A1", "A2")[i]
            vias += [(n("GH" + hb), x + 1.905, YH + 4.0), (n("GL" + hb), x + 1.905, YL + 4.0)]
            pistes += [(n("GH" + hb), TOP, 0.4, [(x + 1.905, YH + 2.9), (x + 1.905, YH + 4.0)]),
                       (n("GL" + hb), TOP, 0.4, [(x + 1.905, YL + 2.9), (x + 1.905, YL + 4.0)]),
                       ("GND", TOP, 0.4, [(x + 4.75, YL - 0.82), (x + 4.75, 35.7)])]
            # sortie, grille haute et grille basse jusqu'à la rangée (mêmes longueurs sur toutes les voies)
            tc, th, tl = (tx + t for t in CIBLES[i])
            if i < 3:
                pistes += [(n(o), BOT, 0.3, [(x - 1.7, 30.1), (x - 1.7, 42.2), (tc, 42.2 + tc - x + 1.7), (tc, 50.9)]),
                           (n(o), TOP, 0.3, [(tc, 50.9), (tc, 52.2)])]
                vias += [(n(o), tc, 50.9)]
            else:
                pistes += [(n(o), BOT, 0.3, [(x - 1.7, 30.1), (x - 1.7, 42.2), (x - 3.4, 43.9), (x - 3.4, 50.4), (x - 2.6, 51.2)]),
                           (n(o), TOP, 0.3, [(x - 2.6, 51.2), (tc, 51.9), (tc, 52.2)])]
                vias += [(n(o), x - 2.6, 51.2)]
            g = x + 1.905
            pistes += [(n("GH" + hb), BOT, 0.3, [(g, YH + 4.0), (g, 36.5), (x + 0.8, 36.5 + g - x - 0.8), (x + 0.8, 43.4), (th, 43.4 + th - x - 0.8), (th, 50.9)]),
                       (n("GH" + hb), TOP, 0.3, [(th, 50.9), (th, 52.2)]),
                       (n("GL" + hb), BOT, 0.3, [(g, YL + 4.0), (g, 43.4)]),
                       (n("GL" + hb), TOP, 0.3, [(g, 43.4), (g, 44.0), (tl, 44.0 + tl - g), (tl, 52.2)])]
            vias += [(n("GH" + hb), th, 50.9), (n("GL" + hb), g, 43.4)]
            plans.append(("GND", TOP, rect(x - 2.8, YS + 2.3, x + 0.8, 50.5), True))
            pistes += [("GND", TOP, 1.0, [(x + a, 16.1), (x + a, 14.75)]) for a in (-2.1, 1.5)]
        for i, br in ((0, "B"), (2, "A")):
            a, b = tx + COL[i], tx + COL[i + 1]
            plans.append((n("S" + br), TOP, rect(a - 3.0, YL + 2.25, b + 3.6, YS - 2.3), True))
            pistes += [(n("S" + br), TOP, 0.3, [(a + 4.6, 41.8), (a + 4.6, 43.9)]), (n("S" + br), BOT, 0.3, [(a + 4.6, 43.9), (a + 4.6, 51.5)])]
            vias.append((n("S" + br), a + 4.6, 43.9))
        cx = tx + CX
        # fils de commande : sortie en éventail sous la puce, chacun sur sa via
        for net, px, vx, vy in (("SPI_SCK", -2.25, -2.9, 6.0), ("SPI_MOSI", -1.75, -2.05, 7.0), ("SPI_MISO", -1.25, -1.25, 6.0),
                                (n("STEP"), -0.75, -0.5, 7.0), (n("DIR"), -0.25, 0.2, 6.0)):
            pistes.append((net, TOP, 0.2, [(cx + px, CY + 4.2), (cx + px, CY + 5.1), (cx + vx, CY + 5.1 + abs(vx - px)), (cx + vx, CY + vy)]))
            vias.append((net, cx + vx, CY + vy))
        # broches de masse vers la semelle de la puce, broches VM vers leur via
        pistes += [("GND", TOP, 0.25, [(cx - 4.2, CY + y), (cx - 2.0, CY + y)]) for y in (-0.25, 2.25)]
        pistes += [("GND", TOP, 0.25, [(cx + x, CY + 4.2), (cx + x, CY + 2.0)]) for x in (0.25, 2.25)]
        pistes += [("GND", TOP, 0.25, [(cx - 4.4, CY + 2.25), (cx - 4.4, CY + 2.75)]), ("GND", TOP, 0.25, [(cx + 2.25, CY + 4.4), (cx + 2.75, CY + 4.4)])]
        pistes += [("GND", TOP, 0.25, [(cx + 4.2, CY + 0.25), (cx + 2.0, CY + 0.25)]),
                   ("+3V3", TOP, 0.2, [(cx + 0.75, CY + 4.6), (cx + 1.75, CY + 4.6)]),
                   ("VM", TOP, 0.25, [(cx + 4.2, CY - 1.25), (cx + 5.5, CY - 1.25)]),
                   ("VM", TOP, 0.25, [(cx - 4.2, CY - 1.25), (cx - 6.4, CY - 1.25), (cx - 6.65, CY - 1.0), (cx - 7.1, CY - 1.0)])]
        vias += [("VM", cx + 5.5, CY - 1.25), ("VM", cx - 6.05, CY - 1.25)]
        vias += [("GND", cx + dx, CY + dy) for dx in (-1.8, -0.6, 0.6, 1.8) for dy in (-1.8, -0.6, 0.6, 1.8)]
    plans += [
        ("PWR_IN", TOP, [(6.0, 73.4), (16.0, 73.4), (18.0, 76.2), (18.0, 79.8), (14.0, 82.5), (6.0, 82.5)], True),
        ("PWR_IN", BOT, rect(6.0, 73.4, 10.0, 82.5), True),
        ("VFUS", TOP, [(21.0, 73.8), (28.7, 73.8), (28.7, 79.2), (27.3, 79.2), (27.3, 81.0), (21.0, 81.0)], True),
        ("VM", TOP, rect(29.7, 74.6, 41.4, 80.6), True),
        ("GND", TOP, rect(44.6, 74.6, 48.4, 80.6), True),
        ("VM", TOP, [(55.5, 71.0), (66.8, 71.0), (66.8, 75.25), (59.0, 75.25), (57.2, 77.0), (55.5, 77.0)], True),
        ("SW", TOP, [(60.0, 75.75), (66.7, 75.75), (66.7, 76.85), (61.6, 76.85), (61.6, 84.5), (59.6, 87.4), (59.0, 94.3), (55.2, 94.3),
                     (55.2, 87.6), (54.0, 81.2), (54.0, 78.8), (60.0, 77.0)], True),
        ("+5V", TOP, [(66.0, 87.6), (71.0, 87.6), (75.6, 89.6), (75.6, 97.6), (74.8, 97.6), (73.6, 94.4), (66.0, 94.4)], True),
    ]
    vias += [("VM", x, y) for x in (36.4, 37.6, 38.8, 40.0) for y in (75.2, 80.0)] + [("VM", 35.6, y) for y in (76.0, 77.2, 78.4, 79.6)]
    vias += [("GND", x, y) for x in (45.2, 46.4, 47.6) for y in (75.2, 80.0)]
    vias += [("VM", x, y) for x in (60.8, 62.0) for y in (71.2, 72.4, 73.6)] + [("+5V", 70.6, 93.6)]
    vias += [("GND", x, y) for x in (51.1, 49.9) for y in (71.4, 72.8, 74.2, 75.4)] + [("GND", 48.6, y) for y in (79.0, 80.0, 81.0)]
    vias += [("GND", x, y) for x in (79.2, 80.4) for y in (73.0, 74.5, 76.0, 77.5, 79.0, 80.5, 82.0)]
    pistes += [("GND", TOP, 1.5, [(53.2, y), (50.1, y)]) for y in (72.6, 75.6)] + [("GND", TOP, 1.5, [(51.0, 80.0), (48.6, 80.0)])]
    pistes += [("GND", TOP, 2.0, [(76.0, y), (80.2, y)]) for y in (74.5, 77.5, 80.5)]
    pistes += [("GND", TOP, 1.0, [(64.3, y), (70.0, y)]) for y in (78.0, 81.4)]   # pattes 3 et 5 du LM2596 vers sa languette
    # sorties des pastilles enfermées : patte 4 du LM2596, grille de Q50, départ de VFUS vers U5
    vias += [("+5V", 67.6, 79.7), ("GREV", 28.7, 81.1), ("GREV", 34.9, 83.4)]
    pistes += [("+5V", TOP, 0.6, [(64.3, 79.7), (67.6, 79.7)]), ("+5V", BOT, 0.6, [(67.6, 79.7), (67.6, 90.6), (70.6, 93.6)]),
               ("GREV", TOP, 0.3, [(28.1, 79.9), (28.1, 80.5), (28.7, 81.1)]),
               ("GREV", BOT, 0.3, [(28.7, 81.1), (34.0, 81.1), (34.9, 82.0), (34.9, 83.4)]), ("GREV", TOP, 0.3, [(34.9, 83.4), (32.7, 83.4)]), ("VFUS", TOP, 0.4, [(26.95, 80.4), (26.95, 81.9), (27.38, 82.4), (27.38, 84.2), (27.53, 84.35), (30.4, 84.35)])]
    # ligne 5 V : du convertisseur au Teensy, avec une descente par connecteur
    pistes += [("+5V", BOT, 0.8, [(70.6, 93.6), (71.2, 93.0), (165.3, 93.0), (166.8, 91.5)])]
    pistes += [("+5V", BOT, 0.8, [(x, 93.0), (x, 97.2)]) for x in (114.54, 134.08, 148.54)]
    pistes += [("+5V", BOT, 0.5, [(90.5, 93.0), (90.5, 90.3)]), ("+5V", TOP, 0.5, [(90.5, 90.3), (90.5, 88.9)])]
    vias.append(("+5V", 90.5, 90.3))
    return plans, vias, pistes


PLANS, VIAS, PISTES = puissance()


def track(board, net, layer, width, pts, locked=True):
    for a, b in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(board)
        t.SetStart(P(*a))
        t.SetEnd(P(*b))
        t.SetWidth(MM(width))
        t.SetLayer(layer)
        t.SetNet(net)
        t.SetLocked(locked)
        board.Add(t)


def preroute():
    board = pcbnew.LoadBoard(PCB)
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}
    for i, (n, layer, pts, reserve) in enumerate(PLANS):
        z = add_zone(board, nets["/" + n], layer, 10 + i, pts, clearance=0.25)
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL)
        z.SetZoneName("PUISSANCE")
        if reserve:   # Freerouting : rien d'autre dans ces plans (zone retirée après le routage)
            rule_area(board, pts, layers=(layer,), name="AIDE").SetDoNotAllowZoneFills(False)
    bord = rect(0.5, 0.5, W - 0.5, H - 0.5)
    for net, layer, prio, pts in (("GND", IN1, 0, bord), ("GND", IN2, 0, bord),
                                  ("VM", IN2, 1, [(0.5, 0.5), (W - 0.5, 0.5), (W - 0.5, 70.5), (69.0, 70.5), (69.0, H - 0.5), (0.5, H - 0.5)])):
        z = add_zone(board, nets["/" + net], layer, prio, pts, clearance=0.3)
        z.SetZoneName("PUISSANCE")
    for n, x, y in VIAS:
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(P(x, y))
        v.SetWidth(MM(0.6))
        v.SetDrill(MM(0.3))
        v.SetNet(nets["/" + n])
        v.SetLocked(True)
        board.Add(v)
    for n, layer, w, pts in PISTES:
        track(board, nets["/" + n], layer, w, pts)
    e = 0.4
    for pts in ([(0, 0), (W, 0), (W, e), (0, e)], [(0, H - e), (W, H - e), (W, H), (0, H)],
                [(0, 0), (e, 0), (e, H), (0, H)], [(W - e, 0), (W, 0), (W, H), (W - e, H)]):
        rule_area(board, pts, name="AIDE")
    for hx, hy in [PLACE[f"H{i}"][:2] for i in range(1, 7)]:
        rule_area(board, [(hx - 3.2, hy - 3.2), (hx + 3.2, hy - 3.2), (hx + 3.2, hy + 3.2), (hx - 3.2, hy + 3.2)], name="AIDE")
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(PCB)


def fill_zones(path):
    board = pcbnew.LoadBoard(path)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(path)


def drc(path, parity=True):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "drc.json")
        cmd = ["kicad-cli", "pcb", "drc", "--severity-all", "--format", "json", "-o", out, "--refill-zones"]
        if parity:
            cmd.append("--schematic-parity")
        run(cmd + [path])
        return json.load(open(out))


VOIE = os.path.join(HERE, "voie.kicad_pcb")   # la voie AZ seule, déjà routée : gardée d'une fois sur l'autre


def voie():
    """Sort la voie AZ seule : elle est routée une fois, puis recopiée à l'identique sur les trois autres."""
    board = pcbnew.LoadBoard(PCB)
    x0, x1, y1 = OX + X1, OX + X1 + TILE, OY + 70.8
    T = pcbnew.ToMM
    dehors = lambda c: not (x0 <= T(c.x) < x1 and T(c.y) < y1)
    for fp in list(board.GetFootprints()):
        if dehors(fp.GetPosition()):
            board.Delete(fp)
    for t in list(board.GetTracks()):
        if dehors(t.GetPosition()):
            board.Delete(t)
    for z in list(board.Zones()):
        bb = z.GetBoundingBox()
        if z.GetZoneName() == "AIDE" and dehors(bb.GetCenter()):
            board.Delete(z)
        elif z.GetZoneName() == "PUISSANCE" and (dehors(bb.GetCenter()) or z.GetNetname() in ("/GND", "/VM")):
            board.Delete(z)
    for pts in (rect(0, 0, X1 + 0.15, H), rect(X1 + TILE - 0.15, 0, W, H), rect(X1, 71.2, X1 + TILE, H)):
        rule_area(board, pts, name="AIDE")
    board.Save(VOIE)
    freerouting(VOIE, "voie", 8)


def recopie():
    """Recopie les pistes de la voie AZ sur les quatre voies."""
    voie_ = pcbnew.LoadBoard(VOIE)
    board = pcbnew.LoadBoard(PCB)
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}
    n = 0
    for t in voie_.GetTracks():
        if t.IsLocked() or (t.GetClass() != "PCB_VIA" and t.GetLength() < MM(0.01)):
            continue
        for k, ax in enumerate(AXES):
            net = nets[t.GetNetname().replace("/AZ_", f"/{ax}_").replace("_CS_AZ", f"_CS_{ax}")]
            d = pcbnew.VECTOR2I(MM(TILE * k), 0)
            c = pcbnew.PCB_VIA(board) if t.GetClass() == "PCB_VIA" else pcbnew.PCB_TRACK(board)
            if t.GetClass() == "PCB_VIA":
                c.SetPosition(t.GetPosition() + d)
                c.SetWidth(MM(0.6))
                c.SetDrill(MM(0.3))
            else:
                c.SetStart(t.GetStart() + d)
                c.SetEnd(t.GetEnd() + d)
                c.SetWidth(t.GetWidth())
                c.SetLayer(t.GetLayer())
            c.SetNet(net)
            c.SetLocked(True)
            board.Add(c)
            n += 1
    board.Save(PCB)
    print(f"   {n} pistes et vias recopiés")


def freerouting(pcb, nom, passes):
    board = pcbnew.LoadBoard(pcb)
    dsn, ses = os.path.join(PROJ, nom + ".dsn"), os.path.join(PROJ, nom + ".ses")
    if not pcbnew.ExportSpecctraDSN(board, dsn):
        raise RuntimeError("export DSN impossible")
    # GND et VM sont déjà faits (plans et vias) : Freerouting n'a pas à les relier
    t = open(dsn).read()
    for net in ("/GND", "/VM"):
        t, n = re.subn(r"\(net %s\s*\(pins[^)]*\)\s*\)" % re.escape(net), "", t)
        if n != 1:
            raise RuntimeError(f"net {net} introuvable dans le DSN")
        t = re.sub(r"(\(class [^)]*?)\s%s(?=[\s)])" % re.escape(net), r"\1", t)
    open(dsn, "w").write(t)
    # Freerouting rend parfois un fichier vide sans message d'erreur : on le relance (3 fois au plus)
    for _ in range(3):
        if os.path.exists(ses):
            os.remove(ses)
        with open(os.path.join(PROJ, nom + ".log"), "w") as log:
            subprocess.run([JAVA, "-jar", FREEROUTING, "-de", dsn, "-do", ses, "--gui.enabled=false"], stdout=log,
                           stderr=log, timeout=3600, cwd=PROJ, env={**os.environ, "PASSES": str(passes)})
        if os.path.exists(ses) and os.path.getsize(ses) > 0:
            break
    else:
        raise RuntimeError("Freerouting n'a pas produit de .ses, voir " + nom + ".log")
    if not pcbnew.ImportSpecctraSES(board, ses):
        raise RuntimeError("import SES impossible")
    board.Save(pcb)


def route():
    freerouting(PCB, NAME, 6)


def cleanup():
    rep = drc(PCB, parity=False)
    dang = {it["uuid"] for v in rep["violations"] if v["type"] in ("track_dangling", "via_dangling")
            for it in v["items"]}
    if not dang:
        return
    board = pcbnew.LoadBoard(PCB)
    for t in [t for t in board.GetTracks() if t.m_Uuid.AsString() in dang and not t.IsLocked()]:
        board.Delete(t)
    board.Save(PCB)


def obstacles(board):
    """Renvoie libre(x, y, rayon, écart, net) : un rond de cuivre traversant tient-il là, vis-à-vis des autres nets ?"""
    T = pcbnew.ToMM
    pads, ronds, segs = [], [], []
    for fp in board.GetFootprints():
        for pd in fp.Pads():
            bb = pd.GetBoundingBox()
            pads.append((T(bb.GetLeft()) - OX, T(bb.GetTop()) - OY, T(bb.GetRight()) - OX, T(bb.GetBottom()) - OY, pd.GetNetname()))
        if fp.GetReference().startswith("H"):
            c = fp.GetPosition()
            ronds.append((T(c.x) - OX, T(c.y) - OY, 3.5, "", 0))
    for tr in board.GetTracks():
        if tr.GetClass() == "PCB_VIA":
            c = tr.GetPosition()
            ronds.append((T(c.x) - OX, T(c.y) - OY, 0.3, tr.GetNetname(), 0.15))
        else:
            a, b = tr.GetStart(), tr.GetEnd()
            segs.append((T(a.x) - OX, T(a.y) - OY, T(b.x) - OX, T(b.y) - OY, T(tr.GetWidth()) / 2, tr.GetNetname()))

    def dseg(x, y, x0, y0, x1, y1):
        vx, vy = x1 - x0, y1 - y0
        L2 = vx * vx + vy * vy
        u = 0 if L2 == 0 else max(0, min(1, ((x - x0) * vx + (y - y0) * vy) / L2))
        return ((x - x0 - u * vx) ** 2 + (y - y0 - u * vy) ** 2) ** 0.5

    def libre(x, y, r, m, net, via=True):
        """via=True : aussi hors de toute pastille, et trous à plus de 0,5 mm des autres trous."""
        for x0, y0, x1, y1, n in pads:
            d = (max(x0 - x, 0, x - x1) ** 2 + max(y0 - y, 0, y - y1) ** 2) ** 0.5
            if d < (r + m if n != net else (r if via else -1)):
                return False
        for cx, cy, cr, n, h in ronds:
            d = ((x - cx) ** 2 + (y - cy) ** 2) ** 0.5
            if (n != net and d < r + m + cr) or (via and d < 0.85):
                return False
        for x0, y0, x1, y1, w, n in segs:
            if n != net and dseg(x, y, x0, y0, x1, y1) < r + m + w:
                return False
        for n, l, pts, _ in PLANS:   # plans de puissance : dehors, sauf le même net
            if "/" + n != net and min(p[0] for p in pts) - r - m < x < max(p[0] for p in pts) + r + m \
                    and min(p[1] for p in pts) - r - m < y < max(p[1] for p in pts) + r + m:
                return False
        return r + 0.5 < x < W - r - 0.5 and r + 0.5 < y < H - r - 0.5
    return libre, ronds, segs


def poser_via(board, net, x, y, verrou=True):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(P(x, y))
    v.SetWidth(MM(0.6))
    v.SetDrill(MM(0.3))
    v.SetNet(net)
    v.SetLocked(verrou)
    board.Add(v)


def evasion():
    """Chaque pastille GND ou VM non traversante descend dans son plan interne par une via toute proche."""
    board = pcbnew.LoadBoard(PCB)
    nets = {n.GetNetname(): n for n in board.GetNetsByName().values()}
    libre, ronds, segs = obstacles(board)
    T = pcbnew.ToMM
    rates = 0
    for fp in sorted(board.GetFootprints(), key=lambda f: f.GetReference()):
        for pd in fp.Pads():
            net = pd.GetNetname()
            if net not in ("/GND", "/VM") or pd.GetAttribute() != pcbnew.PAD_ATTRIB_SMD or fp.GetReference() in ("U1", "U2", "U3", "U4", "U6"):
                continue
            c = pd.GetPosition()
            x, y = T(c.x) - OX, T(c.y) - OY
            if any("/" + n == net and l == TOP and min(p[0] for p in pts) < x < max(p[0] for p in pts)
                   and min(p[1] for p in pts) < y < max(p[1] for p in pts) for n, l, pts, _ in PLANS):
                continue
            if any(n == net and min(((x - s[0]) ** 2 + (y - s[1]) ** 2), ((x - s[2]) ** 2 + (y - s[3]) ** 2)) < 0.3
                   for *s, w, n in segs):
                continue
            place = None
            for d in (0.95, 1.05, 1.15, 1.3, 1.5, 1.7, 2.0):
                for ux, uy in ((-1, 0), (1, 0), (0, -1), (0, 1), (-.7, .7), (.7, .7), (-.7, -.7), (.7, -.7)):
                    vx, vy = x + ux * d, y + uy * d
                    if libre(vx, vy, 0.3, 0.2, net) and all(libre(x + ux * d * t, y + uy * d * t, 0.2, 0.2, net, False) for t in (.3, .5, .7, .85)):
                        place = (vx, vy)
                        break
                if place:
                    break
            if not place:
                rates += 1
                print("   pas de via pour", fp.GetReference(), pd.GetNumber(), net)
                continue
            poser_via(board, nets[net], *place)
            track(board, nets[net], TOP, 0.4, [(x, y), place])
            ronds.append((*place, 0.3, net, 0.15))
            segs.append((x, y, *place, 0.2, net))
    print(f"   évasions : {rates} ratée(s)")
    board.Save(PCB)


def stitch(pas=3.0):
    """Vias de masse sur une grille, partout où la place est libre, pour relier les plans de masse."""
    board = pcbnew.LoadBoard(PCB)
    gnd = {n.GetNetname(): n for n in board.GetNetsByName().values()}["/GND"]
    libre, ronds, segs = obstacles(board)
    n = 0
    y = 1.5
    while y < H - 1:
        x = 1.5
        while x < W - 1:
            if libre(x, y, 0.3, 0.3, "/GND"):
                poser_via(board, gnd, x, y, False)
                ronds.append((x, y, 0.3, "/GND", 0.15))
                n += 1
            x += pas
        y += pas
    board.Save(PCB)
    print(f"   {n} vias de masse")


def pours():
    """Retire les zones d'aide ; plan de masse dessus et dessous ."""
    board = pcbnew.LoadBoard(PCB)
    for z in list(board.Zones()):
        if z.GetZoneName() != "PUISSANCE":
            board.Delete(z)
    gnd = {n.GetNetname(): n for n in board.GetNetsByName().values()}["/GND"]
    c = [(0.4, 0.4), (W - 0.4, 0.4), (W - 0.4, H - 0.4), (0.4, H - 0.4)]
    add_zone(board, gnd, pcbnew.F_Cu, 0, c, clearance=0.25)
    add_zone(board, gnd, pcbnew.B_Cu, 0, c, clearance=0.25)
    board.Save(PCB)
    fill_zones(PCB)


def summary():
    rep = drc(PCB)
    out = {}
    for k in ("violations", "unconnected_items", "schematic_parity"):
        for v in rep.get(k, []):
            key = (k, v["severity"], v["type"])
            out[key] = out.get(key, 0) + 1
    return rep, out


def phase(ph):
    r = subprocess.run([sys.executable, os.path.abspath(__file__), "--phase", ph], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"phase {ph} en échec :\n" + r.stderr[-3000:] + r.stdout[-2000:])
    for ln in r.stdout.splitlines():
        if ln.startswith("   "):
            print(ln)


def main():
    if "--phase" in sys.argv:
        ph = sys.argv[sys.argv.index("--phase") + 1]
        {"build": build, "preroute": preroute, "evasion": evasion, "voie": voie, "recopie": recopie, "route": route, "cleanup": cleanup, "pours": pours, "stitch": stitch,
         "fill": lambda: fill_zones(PCB)}[ph]()
        return
    phases = ["build", "preroute", "evasion"]
    if "--place-only" in sys.argv:
        phases.append("fill")
    elif "--finition" in sys.argv:   # après un routage déjà fait
        phases = ["cleanup", "cleanup", "stitch", "pours"]
    elif "--voie" in sys.argv:
        phases.append("voie")
    else:
        phases += (["voie"] if "--refaire-voie" in sys.argv or not os.path.exists(VOIE) else []) + ["recopie", "route", "cleanup", "cleanup", "stitch", "pours"]
    for ph in phases:
        phase(ph)
        print("fait :", ph, flush=True)
    rep, s = summary()
    print(", ".join(f"{k[2]}({k[1][0]})={v}" for k, v in sorted(s.items())), flush=True)
    for v in rep["violations"] + rep["unconnected_items"] + rep["schematic_parity"]:
        if v["severity"] == "error" and "AIDE" not in v["description"]:
            print("   !", v["type"], v["description"][:70], [i["description"][:60] for i in v["items"]][:2])


if __name__ == "__main__":
    main()
