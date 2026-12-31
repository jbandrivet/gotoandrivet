#!/usr/bin/env python3
"""
Fichiers de fabrication des cartes, à relancer après chaque modification d'un PCB routé.

Pour chaque carte (monture, monture_ext, monture_8a, raquette, mise_en_station), écrit dans pcb/fabrication/ :
- <carte>_gerber.zip      : Gerber et perçages, à envoyer tel quel au fabricant (JLCPCB, PCBWay...)
- <carte>_composants.csv  : liste des composants, regroupés par valeur et empreinte
- <carte>_jlc_bom.csv et <carte>_jlc_cpl.csv : nomenclature et positions pour le montage par JLCPCB
et pcb/LISTE_ACHATS.md : liste d'achat complète (composants, modules, boîtier, visserie, câbles).
et, à côté du PCB, ses vues 3D : <carte>_3d.png (dessus) et <carte>_perspective.jpg.

Il faut KiCad (kicad-cli et le module pcbnew). Le site du projet reprend ces fichiers.
"""

import csv
import io
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from collections import defaultdict
from pathlib import Path

import pcbnew

ICI = Path(__file__).resolve().parent
SORTIE = ICI / "fabrication"
CARTES = ("monture", "monture_ext", "monture_8a", "raquette", "mise_en_station")
COUCHES = "F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts"
COUCHES_PAR_CARTE = {"monture_8a": COUCHES.replace("F.Cu,", "F.Cu,In1.Cu,In2.Cu,")}     # 4 couches
DATE_ZIP = (2026, 1, 1, 0, 0, 0)     # date fixe : le zip ne change que si les Gerber changent

# Pièces mécaniques : leur valeur dans le PCB dit à quoi elles servent (« MOTEUR AZ », « HAUT »...),
# la liste des composants dit quoi acheter. Les autres gardent leur valeur (100uF 63V, 74ACT125...).
DESIGNATIONS = {
    "TerminalBlock_Phoenix_MKDS-1,5-4-5.08_1x04_P5.08mm_Horizontal": "Bornier à vis 4 points, pas 5,08 mm",
    "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal": "Bornier à vis 2 points, pas 5,08 mm",
    "TerminalBlock_Phoenix_PT-1,5-4-3.5-H_1x04_P3.50mm_Horizontal": "Bornier à vis 4 points, pas 3,5 mm",
    "PinHeader_1x04_P2.54mm_Vertical": "Barrette mâle 1 x 4, pas 2,54 mm",
    "PinSocket_1x08_P2.54mm_Vertical": "Barrette femelle 1 x 8, pas 2,54 mm (support StepStick)",
    "SW_PUSH_6mm": "Bouton poussoir 6 x 6 mm, 4,3 mm de haut (boutons imprimés calés dessus)",
    "BarrelJack_Horizontal": "Jack d'alimentation 12 V",
    "Buzzer_12x9.5RM7.6": "Buzzer 12 mm",
    "R_Array_SIP5": "Réseau de résistances 4 x 10 kOhm, commun broche 1 (SIP5)",
    "Fuse_Littelfuse_372_D8.50mm": "Fusible TR5 temporisé 4 A (Littelfuse 372) et son support",
    "TO-220-3_Vertical": "Double diode Schottky MBR20100CT, 100 V 2 x 10 A, cathode commune (TO-220)",
    "TO-92_Inline_Wide": "Transistor NPN PN2222A (TO-92, brochage E B C)",
    "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp": "Diode 1N4148",
    "SOT-23_Handsoldering": "MOSFET canal N BSS138 (SOT-23)",
    "TerminalBlock_Phoenix_PT-1,5-3-3.5-H_1x03_P3.50mm_Horizontal": "Bornier à vis 3 points, pas 3,5 mm",
    "Arduino_Nano": "Arduino Nano (ATmega328P, 5 V) : enfiché sur 2 barrettes femelles 1 x 15",
    "LED_D3.0mm": "LED verte 3 mm",
    # carte de mise en station, montée par JLCPCB
    "PinSocket_1x15_P2.54mm_Vertical": "Barrette femelle 1 x 15, pas 2,54 mm (support du Nano)",
    "CONN-TH_4P-P5.08_DIBO_DB128V-5.08": "Bornier à vis 4 points, pas 5,08 mm (DB128V)",
    "DC-IN-TH_XDJK-0051-025": "Jack d'alimentation 12 V, 5,5 x 2,1 mm",
    "LED_0805_2012Metric": "LED verte CMS 0805",
    "D_SMA": "Diode Schottky SS54 (40 V, 5 A, SMA)",
    "Fuse_1812_4532Metric": "Fusible réarmable 2 A, 30 V (CMS 1812)",
    # cartes monture et raquette, montées par JLCPCB
    "PinSocket_1x24_P2.54mm_Vertical": "Barrette femelle 1 x 24, pas 2,54 mm (support du Teensy)",
    "CONN-TH_2P-P5.08_DIBO_DB128V-5.08": "Bornier à vis 2 points, pas 5,08 mm (DB128V)",
    "IND-SMD_L12.0-W12.0_CDRH125L125NP-470MC": "Inductance 33 uH 3,8 A, CMS blindée 12 x 12 mm",
    "BUZ-TH_BD12.0-P6.50-D0.8": "Buzzer passif 12 mm, 5 V, 42 Ohm",
    "SOIC-14_3.9x8.7mm_P1.27mm": "74ACT125 (CMS SOIC-14)",
    "SOT-23": "Transistor NPN MMBT2222A (CMS SOT-23)",
    "D_SOD-123": "Diode 1N4148W (CMS SOD-123)",
    # carte monture 8 A
    "TQFP-48-1EP_7x7mm_P0.5mm_EP5x5mm": "Driver de moteur TMC5160A-TA (TQFP-48)",
    "F2410": "Fusible rapide 10 A, 125 V (CMS 2410)",
    "D_SMC": "Diode de protection SMCJ48A (CMS SMC)",
    "D_SMB": "Diode Schottky SS510B, 100 V 5 A (CMS SMB)",
    "TO-263-5_TabPin3": "Convertisseur LM2596HVS-5.0 (TO-263-5)",
    "SOT-23-6": "Commande de protection d'inversion LM74700-Q1 (SOT-23-6)",
}


def calibre(valeur):
    """« T4A (TR5) » -> « 4 » : calibre d'un fusible d'après sa valeur sur la carte."""
    m = re.search(r"(\d+(?:[.,]\d+)?)\s*A", valeur)
    return m.group(1) if m else valeur


def designation_achat(empreinte, valeur):
    if empreinte.startswith("Fuse_Littelfuse_372"):     # valeur « T4A », « T2A » : calibre du fusible
        return f"Fusible TR5 temporisé {calibre(valeur)} A (Littelfuse 372) et son support"
    if empreinte.startswith("R_Axial"):
        return f"Résistance {valeur[:-1] + ' kOhm' if valeur.endswith('k') else valeur + ' Ohm'}, 1/4 W"
    if empreinte.startswith(("R_0805", "R_1206")):
        return (f"Résistance {valeur[:-1] + ' kOhm' if valeur.endswith('k') else valeur + ' Ohm'}, "
                f"CMS {empreinte[2:6]}")
    if empreinte == "R_2512_6332Metric":     # « 0.05 3W » : mesure du courant des moteurs
        return f"Résistance de mesure {valeur.split()[0]} Ohm, 3 W, 1 %, CMS 2512"
    if empreinte.startswith("R_0603"):
        return f"Résistance {valeur[:-1] + ' kOhm' if valeur.endswith('k') else valeur + ' Ohm'}, CMS 0603"
    if empreinte.startswith("TDSON-8"):
        return f"Transistor MOSFET canal N {valeur}, 100 V (TDSON-8)"
    if empreinte.startswith(("C_0603", "C_0805", "C_1210")):
        return f"Condensateur {valeur}, CMS {empreinte[2:6]}"
    if empreinte.startswith("CP_Elec"):
        return f"Condensateur électrolytique {valeur}, CMS"
    return DESIGNATIONS.get(empreinte, valeur)


def kicad_cli(*args):
    subprocess.run(["kicad-cli", *args], check=True, stdout=subprocess.DEVNULL)


def gerbers(pcb, nom):
    with tempfile.TemporaryDirectory() as tmp:
        kicad_cli("pcb", "export", "gerbers", "--layers", COUCHES_PAR_CARTE.get(nom, COUCHES), "-o", tmp, str(pcb))
        kicad_cli("pcb", "export", "drill", "--format", "excellon", "--excellon-separate-th",
                  "--generate-map", "--map-format", "gerberx2", "-o", tmp + "/", str(pcb))
        with zipfile.ZipFile(SORTIE / f"{nom}_gerber.zip", "w", zipfile.ZIP_DEFLATED) as z:
            for f in sorted(Path(tmp).iterdir()):
                # la date de création écrite par KiCad changerait le zip à chaque passage
                texte = re.sub(r"(?m)^.*(CreationDate|TF\.CreationDate|; DRILL file .* date |G04 Created by ).*\n", "",
                               f.read_text(errors="replace"))
                info = zipfile.ZipInfo(f.name, DATE_ZIP)
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, texte)


def composants(pcb, nom):
    """Regroupe par (valeur, empreinte). Les trous de fixation et les ponts à souder ne sont pas des
    composants à acheter : KiCad les marque « exclu de la nomenclature » ou « carte seulement »."""
    board = pcbnew.LoadBoard(str(pcb))
    groupes = defaultdict(list)
    for f in board.GetFootprints():
        if f.GetAttributes() & (pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_BOARD_ONLY) \
                or f.GetReference().startswith(("H", "JP_")):
            continue
        empreinte = str(f.GetFPID().GetLibItemName())
        groupes[(designation_achat(empreinte, f.GetValue()), empreinte)].append(f.GetReference())
    tampon = io.StringIO()
    w = csv.writer(tampon, delimiter=";", lineterminator="\n")
    w.writerow(("Désignation", "Quantité", "Repères", "Empreinte"))
    for (designation, empreinte), refs in sorted(groupes.items()):
        w.writerow((designation, len(refs), " ".join(sorted(refs)), empreinte))
    (SORTIE / f"{nom}_composants.csv").write_text(tampon.getvalue(), encoding="utf-8")


# Montage par JLCPCB (option PCB Assembly) : nomenclature et positions à leur format. Les descriptions
# sont en anglais, pour que JLC trouve les pièces chez LCSC (« Parts Selection : By JLCPCB »). Le Teensy
# n'est pas chez LCSC : il s'enfiche sur ses barrettes, à souder soi-même ; les fils du câble aussi.
JLC_SAUF = ("Teensy41", "Arduino_Nano", "SolderWire-0.5sqmm_1x04_P4.8mm_D0.9mm_OD2.3mm")
JLC_PIECES = {
    "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal":
        "Screw terminal block 2P, pitch 5.08 mm (Phoenix MKDS 1,5/2-5,08 or equivalent)",
    "TerminalBlock_Phoenix_MKDS-1,5-4-5.08_1x04_P5.08mm_Horizontal":
        "Screw terminal block 4P, pitch 5.08 mm (Phoenix MKDS 1,5/4-5,08 or equivalent)",
    "TerminalBlock_Phoenix_PT-1,5-4-3.5-H_1x04_P3.50mm_Horizontal":
        "Screw terminal block 4P, pitch 3.5 mm (Phoenix PT 1,5/4-3,5-H or equivalent)",
    "PinHeader_1x04_P2.54mm_Vertical": "Male pin header 1x4, pitch 2.54 mm, vertical",
    "PinSocket_1x08_P2.54mm_Vertical": "Female header 1x8, pitch 2.54 mm, vertical",
    "SW_PUSH_6mm": "Tactile switch 6x6 mm, height 4.3 mm, THT",
    "BarrelJack_Horizontal": "DC barrel jack 5.5 x 2.1 mm, horizontal THT",
    "Buzzer_12x9.5RM7.6": "Buzzer 12 mm, 5 V, pin pitch 7.6 mm",
    "Fuse_Littelfuse_372_D8.50mm": "TR5 fuse 4 A time-lag (Littelfuse 372)",
    "R_Array_SIP5": "Resistor network 4 x 10k bussed, SIP-5, common pin 1",
    "TerminalBlock_Phoenix_PT-1,5-3-3.5-H_1x03_P3.50mm_Horizontal":
        "Screw terminal block 3P, pitch 3.5 mm (Phoenix PT 1,5/3-3,5-H or equivalent)",
    "LED_D3.0mm": "LED 3 mm green, THT",
    "PinSocket_1x15_P2.54mm_Vertical": "Female header 1x15, pitch 2.54 mm, vertical",
    "CONN-TH_4P-P5.08_DIBO_DB128V-5.08": "Screw terminal block 4P, pitch 5.08 mm",
    "DC-IN-TH_XDJK-0051-025": "DC barrel jack 5.5 x 2.1 mm, horizontal THT",
    "LED_0805_2012Metric": "LED green 0805",
    "D_SMA": "Schottky diode SS54 40 V 5 A, SMA",
    "Fuse_1812_4532Metric": "Resettable fuse 2 A 30 V, 1812",
    "PinSocket_1x24_P2.54mm_Vertical": "Female header 1x24, pitch 2.54 mm, vertical",
    "CONN-TH_2P-P5.08_DIBO_DB128V-5.08": "Screw terminal block 2P, pitch 5.08 mm",
    "IND-SMD_L12.0-W12.0_CDRH125L125NP-470MC": "Power inductor 33 uH 3.8 A, shielded SMD 12 x 12 mm",
    "BUZ-TH_BD12.0-P6.50-D0.8": "Passive magnetic buzzer 12 mm, 5 V, 42 ohm",
    "SOT-23": "NPN transistor MMBT2222A, SOT-23",
    "D_SOD-123": "Diode 1N4148W, SOD-123",
    "F2410": "Fuse 10 A 125 V, 2410",
}
JLC_TYPES = (("CP_Radial", "Electrolytic capacitor {v}"), ("C_Disc", "Ceramic capacitor {v} 50 V"),
             ("R_Axial", "Resistor {v} ohm 1/4 W axial"), ("L_Radial", "Radial power inductor {v}"),
             ("D_DO-35", "Diode {v} DO-35"), ("D_DO-201AD", "Schottky diode {v} DO-201AD"),
             ("DIP-14", "{v} DIP-14"), ("TO-220", "{v} TO-220"), ("TO-92", "{v} TO-92"),
             ("SOT-23_Handsoldering", "{v} N-MOSFET SOT-23"), ("R_0805", "Resistor {v} ohm 0805"),
             ("R_1206", "Resistor {v} ohm 1206 1/4 W"), ("SOIC-14", "{v} SOIC-14"),
             ("C_0805", "Capacitor {v} 50 V 0805"), ("CP_Elec", "Electrolytic capacitor {v} SMD"))


def jlc_piece(empreinte, valeur):
    if empreinte.startswith("Fuse_Littelfuse_372"):
        return f"TR5 fuse {calibre(valeur)} A time-lag (Littelfuse 372)"
    if empreinte in JLC_PIECES:
        return JLC_PIECES[empreinte]
    for debut, modele in JLC_TYPES:
        if empreinte.startswith(debut):
            return modele.format(v=valeur.split(" (")[0])
    return valeur


# Pièces dont la référence LCSC est notée dans la carte (champ « LCSC ») : JLCPCB les pose avec SON
# empreinte (EasyEDA), dont l'origine et l'orientation diffèrent souvent de celles de KiCad. Les
# empreintes JLCPCB sont rangées dans pcb/lib/JLC_CPL.pretty/<LCSC>.kicad_mod ; on cherche la rotation
# (0, 90, 180, 270) et la position qui posent leurs pastilles sur celles de la carte : ce sont elles
# qu'on écrit dans le fichier de placement.
# Numérotation différente : KiCad met la cathode en 1, ces empreintes JLCPCB en 2.
JLC_PASTILLES = {"C22452": {"1": "2", "2": "1"},     # diode SS54 (SMA) : barre de cathode côté 2
                 "C2297": {"1": "2", "2": "1"}}      # LED 0805 : chanfrein et triangle côté 2
# Transistors TDSON-8 : JLCPCB compte 8 ou 9 pastilles, KiCad 5 (drain d'un seul bloc) : calage sur 1 à 4.
# LM2596 TO-263 : languette plus courte chez JLCPCB, calage sur les pattes (la pièce tombe à 0,2 mm près).
JLC_COMMUNES = {"C347445": "1245", "C534364": "1234", "C534334": "1234"}
# mm : au-delà, l'empreinte JLCPCB ne correspond pas à celle de la carte. 0,5 mm pour le 470 uF : ses
# pastilles sont plus écartées chez JLCPCB (± 4,5 mm) que chez KiCad (± 4 mm), même centre, le
# condensateur se soude sur les deux.
JLC_ECART_MAX = 0.55
# Pièces traversantes à pattes axiales : l'usine plie les pattes à l'écart des trous de la carte.
# Diode SR560 C129838 : pattes à ± 6,8 mm chez JLCPCB, trous à ± 7,62 sur la carte (même centre).
# Sa barre de cathode est côté pastille 1, comme KiCad (C38272 la mettait côté 2 sans correspondance
# ici : elle aurait été posée à l'envers).
JLC_ECART_PIECE = {"C129838": 0.85}


def jlc_placement(f, lcsc, dossier):
    """(x, y, rotation) de l'origine de l'empreinte JLCPCB, en mm et degrés KiCad."""
    ref = pcbnew.FootprintLoad(str(dossier), lcsc)
    if ref is None:
        raise SystemExit(f"{f.GetReference()} : empreinte JLCPCB {lcsc} absente de {dossier}")
    correspondance = JLC_PASTILLES.get(lcsc, {})
    gardees = JLC_COMMUNES.get(lcsc)
    siennes_toutes = [q for q in ref.Pads() if not gardees or q.GetNumber() in gardees]
    leurs = [q for q in f.Pads() if q.GetNumber() and (not gardees or q.GetNumber() in gardees)]
    numeros = [q.GetNumber() for q in leurs]
    par_position = len(set(numeros)) != len(numeros)   # bouton 6 x 6 : pastilles 1, 2, 1, 2
    cibles = {q.GetNumber(): q.GetPosition() for q in leurs}
    toutes = [q.GetPosition() for q in leurs]
    meilleur = None
    for rot in (0, 90, 180, 270):
        ref.SetOrientationDegrees(rot)
        ref.SetPosition(pcbnew.VECTOR2I(0, 0))
        siennes = {q.GetNumber(): q.GetPosition() for q in siennes_toutes}
        if par_position:
            if len(siennes) != len(toutes):
                continue
            # même centre, puis chaque pastille JLCPCB sur la plus proche de la carte
            dx = sum(c.x for c in toutes) / len(toutes) - sum(s.x for s in siennes.values()) / len(siennes)
            dy = sum(c.y for c in toutes) / len(toutes) - sum(s.y for s in siennes.values()) / len(siennes)
            ecart = max(min(((c.x - s.x - dx) ** 2 + (c.y - s.y - dy) ** 2) ** 0.5 for c in toutes)
                        for s in siennes.values())
            if meilleur is None or ecart < meilleur[0]:
                meilleur = (ecart, dx, dy, rot)
            continue
        paires = [(cibles[k], siennes[correspondance.get(k, k)]) for k in cibles
                  if correspondance.get(k, k) in siennes]
        if len(paires) != len(siennes):
            continue
        dx = sum(c.x - s.x for c, s in paires) / len(paires)
        dy = sum(c.y - s.y for c, s in paires) / len(paires)
        ecart = max(((c.x - s.x - dx) ** 2 + (c.y - s.y - dy) ** 2) ** 0.5 for c, s in paires)
        if meilleur is None or ecart < meilleur[0]:
            meilleur = (ecart, dx, dy, rot)
    if meilleur is None or pcbnew.ToMM(meilleur[0]) > JLC_ECART_PIECE.get(lcsc, JLC_ECART_MAX):
        raise SystemExit(f"{f.GetReference()} : l'empreinte JLCPCB {lcsc} ne tombe pas sur la carte")
    if pcbnew.ToMM(meilleur[0]) > 0.1:
        print(f"  {f.GetReference()} ({lcsc}) : pastilles décalées de {pcbnew.ToMM(meilleur[0]):.2f} mm au plus")
    return pcbnew.ToMM(meilleur[1]), pcbnew.ToMM(meilleur[2]), meilleur[3]


def jlc(pcb, nom):
    board = pcbnew.LoadBoard(str(pcb))
    groupes, cpl = defaultdict(list), []
    dossier_jlc = pcb.parent.parent / "lib" / "JLC_CPL.pretty"
    for f in board.GetFootprints():
        empreinte = str(f.GetFPID().GetLibItemName())
        if f.GetAttributes() & (pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_BOARD_ONLY) \
                or f.GetReference().startswith(("H", "JP_")) or empreinte in JLC_SAUF:
            continue
        lcsc = f.GetFieldText("LCSC") if f.HasField("LCSC") else ""
        groupes[(jlc_piece(empreinte, f.GetValue()), empreinte, lcsc)].append(f.GetReference())
        if lcsc:
            x, y, rot = jlc_placement(f, lcsc, dossier_jlc)
        else:
            pos = f.GetPosition()
            x, y, rot = pcbnew.ToMM(pos.x), pcbnew.ToMM(pos.y), f.GetOrientationDegrees()
        cpl.append((f.GetReference(), f"{x:.3f}mm", f"{-y:.3f}mm",
                    "Top" if f.GetLayer() == pcbnew.F_Cu else "Bottom", f"{rot % 360:g}"))
    for fichier, entete, lignes in (
            (f"{nom}_jlc_bom.csv", ("Comment", "Designator", "Footprint", "LCSC Part #"),
             [(c, ",".join(sorted(r)), e, l) for (c, e, l), r in sorted(groupes.items())]),
            (f"{nom}_jlc_cpl.csv", ("Designator", "Mid X", "Mid Y", "Layer", "Rotation"), sorted(cpl))):
        tampon = io.StringIO()
        w = csv.writer(tampon, lineterminator="\n")
        w.writerow(entete)
        w.writerows(lignes)
        (SORTIE / fichier).write_text(tampon.getvalue(), encoding="utf-8")


def vues_3d(pcb, nom):
    kicad_cli("pcb", "render", "-w", "1600", "-h", "1200", "--quality", "high",
              "-o", str(pcb.with_name(f"{nom}_3d.png")), str(pcb))
    with tempfile.TemporaryDirectory() as tmp:
        png = Path(tmp) / "p.png"
        kicad_cli("pcb", "render", "-w", "1600", "-h", "1200", "--quality", "high", "--perspective",
                  "--rotate", "-40,0,-25", "--zoom", "0.9", "--background", "opaque", "-o", str(png), str(pcb))
        from PIL import Image
        Image.open(png).convert("RGB").resize((1200, 900), Image.LANCZOS) \
            .save(pcb.with_name(f"{nom}_perspective.jpg"), quality=85, optimize=True)


if __name__ == "__main__":
    SORTIE.mkdir(exist_ok=True)
    cartes = sys.argv[1:] or CARTES
    for nom in cartes:
        pcb = ICI / nom / f"{nom}.kicad_pcb"
        gerbers(pcb, nom)
        composants(pcb, nom)
        jlc(pcb, nom)
        vues_3d(pcb, nom)
        print(f"[OK] {nom}")
    import liste_achats      # la liste d'achat reprend les listes de composants qu'on vient d'écrire
    liste_achats.ecrire()
    print("[OK] LISTE_ACHATS.md")
    sys.stdout.flush()
    os._exit(0)      # pcbnew plante parfois à la fermeture de Python
