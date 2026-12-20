#!/usr/bin/env python3
"""
Générateur automatique de PCB KiCad pour le projet Goto-Andrivet.

ATTENTION : ce script produit des cartes NON ROUTÉES. Le routage (Freerouting) est fait ensuite
sur pcb/monture/monture.kicad_pcb et pcb/monture_ext/monture_ext.kicad_pcb : relancer ce script
puis copier sa sortie écrase ce routage.

Deux cartes monture, mêmes dimensions, mêmes fixations et même plan de câblage du Teensy :
- monture     : 4 supports StepStick (drivers intégrés, TMC5160 configurables en SPI1)
- monture_ext : sorties pour drivers externes (DM542...), signaux 5 V + alimentation par axe

Version Haute Puissance 36V avec :
- CIRCUIT BUCK 36V -> 5V 100% DISCRET ET INTÉGRÉ AU PCB (LM2596HVT-5.0 60V, diode SB560 60V)
- Entrées 36V (bornier) et 12V (jack) protégées contre l'inversion par une double diode Schottky
  (MBR20100CT, une anode par entrée), puis fusible temporisé T4A commun avant le bus +36V
- Buzzer commandé par un transistor (PN2222A), pas directement par une broche du Teensy
- 4 supports StepStick (TMC5160 HV, 4A max), VIO en 3,3V, condensateurs 220uF/63V
- 4 Borniers à vis moteurs orientés vers le haut (extérieur)
- Bornier d'alimentation 36V orienté vers la gauche (extérieur)
- Connecteurs Raquette DIN et GPS orientés vers la droite (extérieur)
- Port Micro-USB du Teensy orienté vers le flanc extérieur
- Raquette ergonomique avec écran LCD intégré
"""

import os
import shutil
import json
import math
import pcbnew

LIB_TEENSY = "/home/jean-baptiste/kicad_libs/Teensy.pretty"
LIB_HEADER = "/usr/share/kicad/footprints/Connector_PinHeader_2.54mm.pretty"
LIB_WIRE = "/usr/share/kicad/footprints/Connector_Wire.pretty"
LIB_SOCKET = "/usr/share/kicad/footprints/Connector_PinSocket_2.54mm.pretty"
LIB_SWITCH = "/usr/share/kicad/footprints/Button_Switch_THT.pretty"
LIB_BUZZER = "/usr/share/kicad/footprints/Buzzer_Beeper.pretty"
LIB_TERMINAL = "/usr/share/kicad/footprints/TerminalBlock_Phoenix.pretty"
LIB_JACK = "/usr/share/kicad/footprints/Connector_BarrelJack.pretty"
LIB_CAP = "/usr/share/kicad/footprints/Capacitor_THT.pretty"
LIB_DIODE = "/usr/share/kicad/footprints/Diode_THT.pretty"
LIB_INDUCTOR = "/usr/share/kicad/footprints/Inductor_THT.pretty"
LIB_TO = "/usr/share/kicad/footprints/Package_TO_SOT_THT.pretty"
LIB_HOLE = "/usr/share/kicad/footprints/MountingHole.pretty"
LIB_USB = "/usr/share/kicad/footprints/Connector_USB.pretty"
LIB_DIP = "/usr/share/kicad/footprints/Package_DIP.pretty"
LIB_RES = "/usr/share/kicad/footprints/Resistor_THT.pretty"
LIB_FUSE = "/usr/share/kicad/footprints/Fuse.pretty"
LIB_SOT_SMD = "/usr/share/kicad/footprints/Package_TO_SOT_SMD.pretty"
R_VERTICAL = "R_Axial_DIN0204_L3.6mm_D1.6mm_P2.54mm_Vertical"
LIB_JUMPER = "/usr/share/kicad/footprints/Jumper.pretty"

# Classes de nets du PCB monture (écrites dans monture.kicad_pro)
DEFAULT_NETCLASS = {"name": "Default", "clearance": 0.2, "track_width": 0.2, "via_diameter": 0.6, "via_drill": 0.3,
                    "priority": 2147483647}
POWER_NETCLASS = {"name": "Puissance", "clearance": 0.25, "track_width": 1.5, "via_diameter": 1.2, "via_drill": 0.6,
                  "priority": 0}
POWER_NET_PATTERNS = ["+36V", "GND", "+5V", "SW_NODE", "JACK_IN", "PWR_IN", "VIN_OR", "*_1A", "*_1B", "*_2A", "*_2B"]

# Ponts SPI (TMC5160) : broches 2..6 du support StepStick -> bus SPI1 du Teensy.
# Pont fermé : SDI -> MOSI, SCK -> SCK, CSN -> CS de l'axe, SDO -> MISO, CLK -> GND.
SPI_SOCKET_SIGS = ("SDI", "SCK", "CSN", "SDO", "CLK")
SPI_JUMPER_DX = 3.5   # centre du pont par rapport à la rangée gauche du support (courtyards disjoints)
RAQUETTE_CORNER_NOTCH = 3.5   # rayon des échancrures des coins de la raquette (piliers Ø 6 du boîtier)

def add_outline(board, width_mm, height_mm, corner_notch=0.0):
    """Contour rectangulaire. corner_notch > 0 : échancrure en quart de cercle de ce rayon, centrée sur
    chaque coin, pour laisser passer les piliers de vis d'angle du boîtier (raquette)."""
    def seg(a, b):
        line = pcbnew.PCB_SHAPE(board)
        line.SetShape(pcbnew.SHAPE_T_SEGMENT)
        line.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(a[0]), pcbnew.FromMM(a[1])))
        line.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(b[0]), pcbnew.FromMM(b[1])))
        line.SetLayer(pcbnew.Edge_Cuts)
        line.SetWidth(pcbnew.FromMM(0.15))
        board.Add(line)

    def arc(a, m, b):
        shape = pcbnew.PCB_SHAPE(board)
        shape.SetShape(pcbnew.SHAPE_T_ARC)
        shape.SetArcGeometry(*(pcbnew.VECTOR2I(pcbnew.FromMM(p[0]), pcbnew.FromMM(p[1])) for p in (a, m, b)))
        shape.SetLayer(pcbnew.Edge_Cuts)
        shape.SetWidth(pcbnew.FromMM(0.15))
        board.Add(shape)

    W, H, r = width_mm, height_mm, corner_notch
    if r <= 0:
        pts = [(0, 0), (W, 0), (W, H), (0, H), (0, 0)]
        for i in range(len(pts) - 1):
            seg(pts[i], pts[i + 1])
        return
    k = r * math.sqrt(0.5)
    # sens : haut, coin (W,0), droite, coin (W,H), bas, coin (0,H), gauche, coin (0,0)
    seg((r, 0), (W - r, 0));     arc((W - r, 0), (W - k, k), (W, r))
    seg((W, r), (W, H - r));     arc((W, H - r), (W - k, H - k), (W - r, H))
    seg((W - r, H), (r, H));     arc((r, H), (k, H - k), (0, H - r))
    seg((0, H - r), (0, r));     arc((0, r), (k, k), (r, 0))


def add_outline_and_holes(board, width_mm, height_mm, corner_notch=0.0):
    add_outline(board, width_mm, height_mm, corner_notch)

    hole_positions = [
        (5, 5),
        (width_mm - 5, 5),
        (5, height_mm - 5),
        (width_mm - 5, height_mm - 5)
    ]
    for idx, (hx, hy) in enumerate(hole_positions, 1):
        hole = pcbnew.FootprintLoad(LIB_HOLE, "MountingHole_3.2mm_M3")
        if hole:
            hole.SetReference(f"H{idx}")
            hole.SetValue("M3 Fixation")
            hole.Reference().SetVisible(False)
            hole.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(hx), pcbnew.FromMM(hy)))
            board.Add(hole)

def add_rect_silk(board, x1, y1, x2, y2, layer=pcbnew.F_SilkS, width_mm=0.15):
    pts = [(x1, y1), (x2, y1), (x2, y2), (x1, y2), (x1, y1)]
    for i in range(len(pts) - 1):
        line = pcbnew.PCB_SHAPE(board)
        line.SetShape(pcbnew.SHAPE_T_SEGMENT)
        line.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(pts[i][0]), pcbnew.FromMM(pts[i][1])))
        line.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(pts[i+1][0]), pcbnew.FromMM(pts[i+1][1])))
        line.SetLayer(layer)
        line.SetWidth(pcbnew.FromMM(width_mm))
        board.Add(line)

# Sérigraphie : 1 mm de haut et trait de 0,15 mm au minimum, ce que les fabricants impriment
# lisiblement (mêmes valeurs dans les règles DRC des .kicad_pro).
SILK_TEXT_H = 1.0
SILK_TEXT_W = 0.15
LEFT, CENTER, RIGHT = pcbnew.GR_TEXT_H_ALIGN_LEFT, pcbnew.GR_TEXT_H_ALIGN_CENTER, pcbnew.GR_TEXT_H_ALIGN_RIGHT

def add_label(board, text, x_mm, y_mm, size_mm=SILK_TEXT_H, layer=pcbnew.F_SilkS, angle=0, justify=CENTER,
              width_mm=None):
    size_mm = max(size_mm, SILK_TEXT_H)
    txt = pcbnew.PCB_TEXT(board)
    txt.SetText(text)
    txt.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x_mm), pcbnew.FromMM(y_mm)))
    txt.SetLayer(layer)
    txt.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(width_mm or size_mm), pcbnew.FromMM(size_mm)))
    txt.SetTextThickness(pcbnew.FromMM(max(SILK_TEXT_W, 0.15 * size_mm)))
    txt.SetTextAngleDegrees(angle)
    txt.SetHorizJustify(justify)
    board.Add(txt)

def place_field(field, x_mm, y_mm, angle=0, width_mm=SILK_TEXT_H):
    """Déplace la référence (ou la valeur) d'une empreinte là où elle ne touche rien."""
    field.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x_mm), pcbnew.FromMM(y_mm)))
    field.SetTextAngleDegrees(angle)
    field.SetTextSize(pcbnew.VECTOR2I(pcbnew.FromMM(width_mm), pcbnew.FromMM(SILK_TEXT_H)))
    field.SetTextThickness(pcbnew.FromMM(SILK_TEXT_W))

def add_pin_labels(board, x_mm, y0_mm, names):
    """Repères alignés à gauche sur x, en face des broches d'un connecteur 2,54 mm vertical."""
    for k, name in enumerate(names):
        add_label(board, name, x_mm, y0_mm + 2.54 * k, justify=LEFT)

def add_guide(board, lines, x1=107.5, x2=141.5, y1=94.6):
    """Encadré de câblage en bas à droite, entre le Teensy, le buzzer et le trou H4."""
    for k, line in enumerate(lines):
        add_label(board, line, (x1 + x2) / 2, y1 + 1.3 + 1.8 * k)
    add_rect_silk(board, x1, y1, x2, y1 + 2.4 + 1.8 * (len(lines) - 1), width_mm=0.15)

def teensy_marks_to_fab(teensy):
    """Marquages de la puce dessinés en 0,7 mm dans l'empreinte Teensy41 : illisibles une fois
    imprimés, ils passent sur la couche de fabrication."""
    for item in teensy.GraphicalItems():
        if isinstance(item, pcbnew.PCB_TEXT) and item.GetLayer() == pcbnew.F_SilkS \
                and item.GetTextHeight() < pcbnew.FromMM(SILK_TEXT_H) - 1:
            item.SetLayer(pcbnew.F_Fab)

def teensy_models_fix(teensy):
    """Le décalage Y d'un modèle 3D se compte vers le haut, à l'inverse des pastilles. Dans l'empreinte
    Teensy41, le connecteur 1 x 5 de l'USB Host (pastilles 55-59, Y = +4,57) avait un décalage de
    +4,57 : la vue 3D le dessinait à Y = -4,57, sur l'Ethernet. Le cuivre n'est pas concerné."""
    for model in teensy.Models():
        if "_1x05_" in model.m_Filename and model.m_Offset.y > 0:
            model.m_Offset.y = -model.m_Offset.y

def connect_pad(fp, pad_num, net):
    for pad in fp.Pads():
        if pad.GetNumber() == str(pad_num):
            pad.SetNet(net)

def add_track(board, start_x, start_y, end_x, end_y, width_mm, layer, net):
    t = pcbnew.PCB_TRACK(board)
    t.SetStart(pcbnew.VECTOR2I(pcbnew.FromMM(start_x), pcbnew.FromMM(start_y)))
    t.SetEnd(pcbnew.VECTOR2I(pcbnew.FromMM(end_x), pcbnew.FromMM(end_y)))
    t.SetWidth(pcbnew.FromMM(width_mm))
    t.SetLayer(layer)
    t.SetNet(net)
    board.Add(t)

def add_via(board, x, y, net, size_mm=0.8, drill_mm=0.4):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
    v.SetWidth(pcbnew.FromMM(size_mm))
    v.SetDrill(pcbnew.FromMM(drill_mm))
    v.SetNet(net)
    board.Add(v)

MONTURE_AXES = ("AZ", "ALT", "DEROT", "FOCUS")


def _new_board(net_names):
    board = pcbnew.BOARD()
    nets = {}
    for name in net_names:
        net = pcbnew.NETINFO_ITEM(board, name)
        board.Add(net)
        nets[name] = net
    return board, nets


def _monture_net_names():
    """Nets communs aux deux cartes monture (alimentation, buck, Teensy, connecteurs)."""
    names = ["GND", "+36V", "+5V", "+3V3", "SW_NODE", "JACK_IN",
             "RAQUETTE_TX", "RAQUETTE_RX", "GPS_TX", "GPS_RX", "PC_TX", "PC_RX", "BUZZER",
             "PWR_IN", "VIN_OR", "BUZ_A", "BUZ_B", "BUZ_C"]
    for ax in MONTURE_AXES:
        names += [f"{ax}_STEP", f"{ax}_DIR", f"{ax}_EN"]
    return names


# Protection des entrées (en haut à gauche, à la place de l'ancienne diode du jack) et repères
D_IN_XY = (12.0, 17.2)
F_IN_XY = (16.0, 27.3)
SILK_ENTREE = (("MBR20100CT", (8.6, 20.8), 90), ("T4A", (9.4, 29.6), 0))


def _add_monture_power(board, nets):
    """Entrées 36V (bornier) / 12V (jack) sur un seul bus +36V par D_IN et F_IN, et buck 36V -> 5V."""
    # Titre seul : un cadre autour du buck passait sur le trou H3 et sur le bornier 36V
    add_label(board, "BUCK 36V -> 5V 3A", 7, 64.6, justify=LEFT)

    # Bornier à vis entrée 36V (Bord gauche, centré à Y=55mm, orienté 270°)
    pwr36 = pcbnew.FootprintLoad(LIB_TERMINAL, "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")
    pwr36.SetReference("J_PWR_36V")
    pwr36.SetValue("ALIM 36V DC")
    pwr36.SetOrientationDegrees(270)
    pwr36.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(8), pcbnew.FromMM(55)))
    board.Add(pwr36)
    place_field(pwr36.Reference(), 11.81, 57.54, angle=90)   # bande libre du bornier, derrière les vis

    # Entrée DC Jack 12V en parallèle
    dc_jack = pcbnew.FootprintLoad(LIB_JACK, "BarrelJack_Horizontal")
    dc_jack.SetReference("J_12V")
    dc_jack.SetValue("12V Jack")
    dc_jack.SetOrientationDegrees(0)
    # Origin is at pin 1 (back of the jack). To have the opening on the left edge (X=0), we put X=12.
    dc_jack.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(12), pcbnew.FromMM(40)))
    board.Add(dc_jack)
    add_label(board, "<- ENTREE 36V", 14, 50)
    add_label(board, "1 GND", 14.6, 55, justify=LEFT)
    add_label(board, "2 +36V", 14.6, 60.08, justify=LEFT)
    connect_pad(pwr36, 1, nets["GND"])
    connect_pad(pwr36, 2, nets["PWR_IN"])

    # Le jack passe par sa propre anode de D_IN (sinon le 36V du bornier remonterait dans le bloc 12V)
    connect_pad(dc_jack, 1, nets["JACK_IN"])
    connect_pad(dc_jack, 2, nets["GND"])
    connect_pad(dc_jack, 3, nets["GND"])
    add_label(board, "ALIM 12V JACK", 7.0, 33.6)

    # Protection des deux entrées : double diode Schottky à cathode commune, une anode par entrée.
    # Des fils inversés sur le bornier ou un jack à centre négatif ne passent pas ; sinon la plus haute
    # des deux tensions alimente le bus. Puis un fusible temporisé commun aux deux entrées.
    d_in = pcbnew.FootprintLoad(LIB_TO, "TO-220-3_Vertical")
    d_in.SetReference("D_IN")
    d_in.SetValue("MBR20100CT")       # 100 V, 2 x 10 A ; broche 2 (et languette) = cathode commune
    d_in.SetOrientationDegrees(270)
    d_in.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(D_IN_XY[0]), pcbnew.FromMM(D_IN_XY[1])))
    board.Add(d_in)
    connect_pad(d_in, 1, nets["JACK_IN"])
    connect_pad(d_in, 2, nets["VIN_OR"])
    connect_pad(d_in, 3, nets["PWR_IN"])
    fusible = pcbnew.FootprintLoad(LIB_FUSE, "Fuse_Littelfuse_372_D8.50mm")
    fusible.SetReference("F_IN")
    fusible.SetValue("T4A (TR5)")
    fusible.SetOrientationDegrees(270)
    fusible.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(F_IN_XY[0]), pcbnew.FromMM(F_IN_XY[1])))
    board.Add(fusible)
    connect_pad(fusible, 1, nets["VIN_OR"])
    connect_pad(fusible, 2, nets["+36V"])
    for txt, (x, y), ang in SILK_ENTREE:
        add_label(board, txt, x, y, angle=ang)

    # C_IN au plus pres du LM2596 et hors du passage du cable micro-USB du Teensy (Y 64..76)
    c_in = pcbnew.FootprintLoad(LIB_CAP, "CP_Radial_D8.0mm_P3.50mm")
    c_in.SetReference("C_IN")
    c_in.SetValue("100uF 63V")
    c_in.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(8.5), pcbnew.FromMM(84)))
    board.Add(c_in)
    add_label(board, "63V", 10.25, 89.4)
    connect_pad(c_in, 1, nets["+36V"])
    connect_pad(c_in, 2, nets["GND"])

    # Version HV (60 V en entrée) : le LM2596 standard s'arrête à 40 V, trop juste sur un bus 36 V.
    # Même boîtier, même brochage et même fréquence (150 kHz) : l'inductance de 33 uH reste valable.
    lm2596 = pcbnew.FootprintLoad(LIB_TO, "TO-220-5_Vertical")
    lm2596.SetReference("U_LM2596")
    lm2596.SetValue("LM2596HVT-5.0")
    lm2596.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(18), pcbnew.FromMM(84)))
    for p in lm2596.Pads():   # pastilles élargies (1,27 -> 1,45 mm) pour la couronne minimale autour du perçage 1,1 mm
        p.SetSize(pcbnew.VECTOR2I(pcbnew.FromMM(1.45), pcbnew.FromMM(1.8)))
    board.Add(lm2596)
    add_label(board, "LM2596HV-5.0", 21.4, 77.6)
    place_field(lm2596.Reference(), 21.4, 79.4)
    connect_pad(lm2596, 1, nets["+36V"])
    connect_pad(lm2596, 2, nets["SW_NODE"])
    connect_pad(lm2596, 3, nets["GND"])
    connect_pad(lm2596, 4, nets["+5V"])
    connect_pad(lm2596, 5, nets["GND"])

    d_schottky = pcbnew.FootprintLoad(LIB_DIODE, "D_DO-201AD_P15.24mm_Horizontal")
    d_schottky.SetReference("D_SCHOTTKY")
    d_schottky.SetValue("SB560 (60V 5A)")   # 1N5822 = 40V seulement, trop juste sous 36V
    d_schottky.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(14), pcbnew.FromMM(94)))
    board.Add(d_schottky)
    add_label(board, "SR560", 12, 97)
    connect_pad(d_schottky, 1, nets["SW_NODE"])
    connect_pad(d_schottky, 2, nets["GND"])

    inductor = pcbnew.FootprintLoad(LIB_INDUCTOR, "L_Radial_D12.5mm_P7.00mm_Fastron_09HCP")
    inductor.SetReference("L_BUCK")
    inductor.SetValue("33uH 3A")
    inductor.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(33), pcbnew.FromMM(82)))
    board.Add(inductor)
    add_label(board, "33uH", 36.5, 82)   # sur le corps de l'inductance CMS 12 x 12 mm
    connect_pad(inductor, 1, nets["SW_NODE"])
    connect_pad(inductor, 2, nets["+5V"])

    c_out = pcbnew.FootprintLoad(LIB_CAP, "CP_Radial_D8.0mm_P3.50mm")
    c_out.SetReference("C_OUT")
    c_out.SetValue("220uF 16V")
    c_out.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(35), pcbnew.FromMM(97)))
    board.Add(c_out)
    add_label(board, "25V", 36.75, 102.3)
    connect_pad(c_out, 1, nets["+5V"])
    connect_pad(c_out, 2, nets["GND"])

    c_dec = pcbnew.FootprintLoad(LIB_CAP, "C_Disc_D5.0mm_W2.5mm_P5.00mm")
    c_dec.SetReference("C_DEC")
    c_dec.SetValue("100nF")
    c_dec.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(20), pcbnew.FromMM(102)))
    board.Add(c_dec)
    connect_pad(c_dec, 1, nets["+5V"])
    connect_pad(c_dec, 2, nets["GND"])


def _add_monture_teensy_periph(board, nets):
    """Teensy 4.1 (X=75, Y=70), connecteurs du flanc droit, buzzer. Renvoie l'empreinte du Teensy."""
    teensy = pcbnew.FootprintLoad(LIB_TEENSY, "Teensy41")
    teensy.SetReference("U1")
    teensy.SetValue("Teensy 4.1")
    teensy.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(75), pcbnew.FromMM(70)))
    board.Add(teensy)
    teensy_marks_to_fab(teensy)
    teensy_models_fix(teensy)
    add_label(board, "<- MICRO-USB", 36.9, 69)

    # Empreinte Teensy41 : pad n (1..24) = rangée broches 0..12/24..32 (pad 1 = GND, pad 2 = broche 0,
    # pad 16 = broche 24, pad 17 = broche 25) ; pad 48 = VIN, 47 = GND, 46 = 3.3V, 45 = 23 ... 36 = 14
    connect_pad(teensy, 1, nets["GND"])
    connect_pad(teensy, 4, nets["AZ_STEP"])
    connect_pad(teensy, 5, nets["AZ_DIR"])
    connect_pad(teensy, 6, nets["AZ_EN"])
    connect_pad(teensy, 7, nets["ALT_STEP"])
    connect_pad(teensy, 8, nets["ALT_DIR"])
    connect_pad(teensy, 9, nets["ALT_EN"])
    connect_pad(teensy, 10, nets["DEROT_STEP"])
    connect_pad(teensy, 11, nets["DEROT_DIR"])
    connect_pad(teensy, 12, nets["DEROT_EN"])
    connect_pad(teensy, 13, nets["FOCUS_STEP"])
    connect_pad(teensy, 14, nets["FOCUS_DIR"])
    connect_pad(teensy, 43, nets["FOCUS_EN"])      # broche 21
    connect_pad(teensy, 36, nets["RAQUETTE_TX"])   # broche 14 = TX3
    connect_pad(teensy, 37, nets["RAQUETTE_RX"])   # broche 15 = RX3
    connect_pad(teensy, 38, nets["GPS_RX"])        # broche 16 = RX4
    connect_pad(teensy, 39, nets["GPS_TX"])        # broche 17 = TX4
    connect_pad(teensy, 17, nets["PC_TX"])         # broche 25 = RX6 (reçoit le TX du PC)
    connect_pad(teensy, 16, nets["PC_RX"])         # broche 24 = TX6 (vers le RX du PC)
    connect_pad(teensy, 46, nets["+3V3"])
    connect_pad(teensy, 42, nets["BUZZER"])
    connect_pad(teensy, 47, nets["GND"])
    connect_pad(teensy, 48, nets["+5V"])

    # Connecteur vers Raquette (Centré à Y=45mm)
    raq = pcbnew.FootprintLoad(LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical")
    raq.SetReference("J_RAQUETTE")
    raq.SetValue("VERS RAQUETTE")
    raq.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(142), pcbnew.FromMM(45 - 3.81)))
    board.Add(raq)
    add_label(board, "RAQUETTE", 142, 37.2)
    add_pin_labels(board, 143.8, 45 - 3.81, ("1 GND", "2 +5V", "3 RX3", "4 TX3"))
    connect_pad(raq, 1, nets["GND"])
    connect_pad(raq, 2, nets["+5V"])
    connect_pad(raq, 3, nets["RAQUETTE_RX"])
    connect_pad(raq, 4, nets["RAQUETTE_TX"])

    # Connecteur vers Module GPS (Centré à Y=65mm)
    gps = pcbnew.FootprintLoad(LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical")
    gps.SetReference("J_GPS")
    gps.SetValue("GPS SERIAL4")
    gps.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(142), pcbnew.FromMM(65 - 3.81)))
    board.Add(gps)
    add_label(board, "GPS SERIAL", 142, 57.2)
    add_pin_labels(board, 143.8, 65 - 3.81, ("1 RX4", "2 TX4", "3 +5V", "4 GND"))
    connect_pad(gps, 1, nets["GPS_RX"])
    connect_pad(gps, 2, nets["GPS_TX"])
    connect_pad(gps, 3, nets["+5V"])
    connect_pad(gps, 4, nets["GND"])

    # Connecteur vers PC (pastilles Y=16..23.62 : hors de la zone de vis du trou H2 à (145,5))
    pc_port = pcbnew.FootprintLoad(LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical")
    pc_port.SetReference("J_PC_SERIAL")
    pc_port.SetValue("PC SERIAL6")
    pc_port.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(142), pcbnew.FromMM(16.0)))
    board.Add(pc_port)
    add_label(board, "PC SERIAL 3V3", 142, 11.6)   # adaptateur USB-série en 3,3 V seulement
    add_pin_labels(board, 143.8, 16.0, ("1 GND", "2 +5V", "3 TX6", "4 RX6"))
    connect_pad(pc_port, 1, nets["GND"])
    connect_pad(pc_port, 2, nets["+5V"])
    connect_pad(pc_port, 3, nets["PC_RX"])
    connect_pad(pc_port, 4, nets["PC_TX"])

    buz = pcbnew.FootprintLoad(LIB_BUZZER, "Buzzer_12x9.5RM7.6")
    buz.SetReference("BZ1")
    buz.SetValue("Buzzer")
    buz.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(138), pcbnew.FromMM(88)))
    board.Add(buz)
    add_label(board, "BUZZER", 134, 80)
    connect_pad(buz, 1, nets["BUZ_A"])
    connect_pad(buz, 2, nets["BUZ_C"])
    _add_buzzer_driver(board, nets)
    return teensy


# Commande du buzzer : une broche du Teensy ne donne que quelques mA, et un buzzer passif de 12 mm en
# tirerait 80 à 200 sous 3,3 V. Le transistor l'alimente en 5 V à travers R_BUZ (68 ohms : 60 mA au plus
# avec une bobine de 16 ohms), D_BUZ absorbe la surtension de la bobine à chaque coupure, et R_BUZ_PD
# garde le transistor bloqué pendant le démarrage du Teensy (broche encore en l'air).
# (référence, empreinte, valeur, position, rotation, nets des pastilles 1, 2, 3, position de la référence)
BUZZER_DRIVER = (
    ("Q_BUZ", (LIB_TO, "TO-92_Inline_Wide"), "PN2222A", (121.0, 77.0), 0, ("GND", "BUZ_B", "BUZ_C"), (123.54, 73.2)),  # E, B, C
    ("R_BUZ_B", (LIB_RES, R_VERTICAL), "1k", (116.0, 72.0), 0, ("BUZZER", "BUZ_B"), (117.27, 70.0)),
    ("R_BUZ_PD", (LIB_RES, R_VERTICAL), "10k", (116.0, 82.0), 0, ("BUZ_B", "GND"), (111.0, 82.0)),
    ("R_BUZ", (LIB_RES, R_VERTICAL), "68", (128.0, 72.0), 0, ("+5V", "BUZ_A"), (129.27, 70.0)),
    ("D_BUZ", (LIB_DIODE, "D_DO-35_SOD27_P2.54mm_Vertical_AnodeUp"), "1N4148", (124.0, 82.0), 0, ("BUZ_A", "BUZ_C"),
     (125.27, 84.0)),  # K, A
)


def _add_parts(board, nets, parts):
    for ref, (lib, nom), valeur, (x, y), rot, pads, ref_xy in parts:
        fp = pcbnew.FootprintLoad(lib, nom)
        fp.SetReference(ref)
        fp.SetValue(valeur)
        fp.SetOrientationDegrees(rot)
        fp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
        board.Add(fp)
        place_field(fp.Reference(), *ref_xy)
        for k, net in enumerate(pads, 1):
            connect_pad(fp, k, nets[net])


def _add_buzzer_driver(board, nets):
    _add_parts(board, nets, BUZZER_DRIVER)


def _add_en_pullups(board, nets, x=108.0, y=57.6, rot=270, label_xy=(112.0, 62.68), label_angle=90):
    """Rappels 10k des EN vers +3V3 : modules/drivers désactivés tant que le Teensy n'a pas démarré."""
    rn = pcbnew.FootprintLoad(LIB_RES, "R_Array_SIP5")
    rn.SetReference("RN_EN")
    rn.SetValue("10k x4 (commun broche 1)")
    rn.SetOrientationDegrees(rot)
    rn.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
    board.Add(rn)
    connect_pad(rn, 1, nets["+3V3"])
    for i, ax in enumerate(MONTURE_AXES):
        connect_pad(rn, 2 + i, nets[f"{ax}_EN"])
    add_label(board, "RAPPELS EN", label_xy[0], label_xy[1], angle=label_angle)


def _write_monture_pro(output_dir, name):
    # Le .kicad_pro porte les classes de nets : sans la classe "Puissance", l'autorouteur
    # trace le +36V, le GND et les bobines moteur (jusqu'à 4 A) en 0,2 mm.
    with open(os.path.join(output_dir, f"{name}.kicad_pro"), "w") as f:
        json.dump({"meta": {"filename": f"{name}.kicad_pro", "version": 1}, "boards": [f"{name}.kicad_pcb"], "sheets": [],
                   "net_settings": {"meta": {"version": 4},
                                    "classes": [DEFAULT_NETCLASS, POWER_NETCLASS],
                                    "netclass_patterns": [{"netclass": "Puissance", "pattern": p} for p in POWER_NET_PATTERNS]}},
                  f, indent=2)


def create_monture_pcb_36v(output_dir):
    """Carte monture à drivers intégrés : 4 supports StepStick (TMC5160 en SPI via ponts à souder)."""
    os.makedirs(output_dir, exist_ok=True)
    net_names = _monture_net_names()
    for ax in MONTURE_AXES:
        net_names += [f"{ax}_1A", f"{ax}_1B", f"{ax}_2A", f"{ax}_2B"]
    # Bus SPI1 des TMC5160 : nets locaux broches 2..6 des supports, et bus côté Teensy
    for ax in MONTURE_AXES:
        net_names += [f"{ax}_{sig}" for sig in SPI_SOCKET_SIGS] + [f"SPI_CS_{ax}"]
    net_names += ["SPI_MOSI", "SPI_SCK", "SPI_MISO"]
    board, nets = _new_board(net_names)

    W, H = 150, 110
    add_outline_and_holes(board, W, H)
    add_label(board, "GOTO-ANDRIVET : MONTURE 36V - TEENSY 4.1 / STEPSTICK", 75, 108.6, size_mm=1.1)
    _add_monture_power(board, nets)

    # =========================================================================
    # 4 SUPPORTS STEPSTICK (TMC5160 HV, 4A MAX) CENTRÉS EN X = 30, 60, 90, 120
    # =========================================================================
    driver_axes = [
        ("AZ", "MOTEUR AZ (36V/4A)", 30),
        ("ALT", "MOTEUR ALT (36V/4A)", 60),
        ("DEROT", "DEROTATEUR (36V/4A)", 90),
        ("FOCUS", "FOCUSEUR (36V/4A)", 120),
    ]
    for axis_name, axis_label, cx in driver_axes:
        m_1a, m_1b, m_2a, m_2b = (f"{axis_name}_{c}" for c in ("1A", "1B", "2A", "2B"))
        m_term = pcbnew.FootprintLoad(LIB_TERMINAL, "TerminalBlock_Phoenix_MKDS-1,5-4-5.08_1x04_P5.08mm_Horizontal")
        m_term.SetReference(f"M_{axis_name}")
        m_term.SetValue(f"MOTEUR {axis_name}")
        m_term.SetOrientationDegrees(180)
        m_term.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx + 7.62), pcbnew.FromMM(8)))
        board.Add(m_term)

        # Encadrement sérigraphie clair pour Bobine 1 (Gauche) et Bobine 2 (Droite)
        add_rect_silk(board, cx - 10.0, 13.6, cx - 0.5, 17.8, width_mm=0.15)
        add_rect_silk(board, cx + 0.5, 13.6, cx + 10.0, 17.8, width_mm=0.15)

        # Repères centrés sous chaque borne (pad 4 = 1B à gauche ... pad 1 = 2B à droite)
        for k, name in enumerate(("1B", "1A", "2A", "2B")):
            add_label(board, name, cx - 7.62 + 5.08 * k, 14.65)

        # Identification explicite des bobines
        add_label(board, "BOBINE 1", cx - 5.25, 16.65)
        add_label(board, "BOBINE 2", cx + 5.25, 16.65)

        # Référence dans la bande libre du bornier, derrière les vis
        place_field(m_term.Reference(), cx, 11.81)

        # Nom de l'axe
        add_label(board, axis_label, cx, 19.4)

        connect_pad(m_term, 1, nets[m_2b])
        connect_pad(m_term, 2, nets[m_2a])
        connect_pad(m_term, 3, nets[m_1a])
        connect_pad(m_term, 4, nets[m_1b])

        # Module StepStick / Pololu : 2 rangées de 8 broches espacées de 12,7 mm (0,5")
        # Gauche (haut->bas) : EN SDI SCK CSN SDO CLK STEP DIR   (2-6 : ponts SPI, ouverts par défaut)
        # Droite (haut->bas) : VMOT GND 2B 2A 1A 1B VIO GND  (VMOT en face de EN)
        drv_y = 36
        sock_l = pcbnew.FootprintLoad(LIB_SOCKET, "PinSocket_1x08_P2.54mm_Vertical")
        sock_l.SetReference(f"DRV_{axis_name}_L")
        sock_l.SetValue("Logique")
        sock_l.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx - 6.35), pcbnew.FromMM(drv_y)))
        board.Add(sock_l)
        connect_pad(sock_l, 1, nets[f"{axis_name}_EN"])    # pilotés directement par le Teensy (3,3 V)
        connect_pad(sock_l, 7, nets[f"{axis_name}_STEP"])
        connect_pad(sock_l, 8, nets[f"{axis_name}_DIR"])

        # Ponts à souder SPI entre les deux rangées, sous le module (ouverts = A4988, DRV8825, TMC2209...)
        x_l = cx - 6.35
        for i, sig in enumerate(SPI_SOCKET_SIGS):
            y = drv_y + 2.54 * (i + 1)
            local = nets[f"{axis_name}_{sig}"]
            bus = {"SDI": "SPI_MOSI", "SCK": "SPI_SCK", "CSN": f"SPI_CS_{axis_name}",
                   "SDO": "SPI_MISO", "CLK": "GND"}[sig]
            connect_pad(sock_l, i + 2, local)
            jp = pcbnew.FootprintLoad(LIB_JUMPER, "SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm")
            jp.SetReference(f"JP_{axis_name}_{sig}")
            jp.SetValue("SPI")
            jp.Reference().SetVisible(False)
            jp.Value().SetVisible(False)
            jp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x_l + SPI_JUMPER_DX), pcbnew.FromMM(y)))
            board.Add(jp)
            connect_pad(jp, 1, local)
            connect_pad(jp, 2, nets[bus])
            add_track(board, x_l, y, x_l + SPI_JUMPER_DX - 0.65, y, 0.25, pcbnew.F_Cu, local)
        add_label(board, "SPI", x_l + SPI_JUMPER_DX, drv_y + 0.75)

        sock_r = pcbnew.FootprintLoad(LIB_SOCKET, "PinSocket_1x08_P2.54mm_Vertical")
        sock_r.SetReference(f"DRV_{axis_name}_R")
        sock_r.SetValue("Puissance")
        sock_r.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx + 6.35), pcbnew.FromMM(drv_y)))
        board.Add(sock_r)
        connect_pad(sock_r, 1, nets["+36V"])
        connect_pad(sock_r, 2, nets["GND"])
        connect_pad(sock_r, 3, nets[m_2b])
        connect_pad(sock_r, 4, nets[m_2a])
        connect_pad(sock_r, 5, nets[m_1a])
        connect_pad(sock_r, 6, nets[m_1b])
        connect_pad(sock_r, 7, nets["+3V3"])   # VIO = 3,3 V : niveau logique du Teensy
        connect_pad(sock_r, 8, nets["GND"])

        # Contour du module, juste à l'extérieur de celui des supports
        add_rect_silk(board, cx - 8.1, drv_y - 1.7, cx + 8.1, drv_y + 19.5, width_mm=0.2)
        add_label(board, f"TMC5160 {axis_name}", cx + 2.6, drv_y + 9, angle=90)   # à droite des ponts SPI
        add_label(board, "EN", cx - 9.5, drv_y)
        add_label(board, "VM", cx + 9.5, drv_y)

        # Condensateur moteur au-dessus du module (pas dessous : il n'y a que 8,5 mm sous un StepStick)
        cap = pcbnew.FootprintLoad(LIB_CAP, "CP_Radial_D10.0mm_P5.00mm")
        cap.SetReference(f"C_{axis_name}")
        cap.SetValue("220uF 63V")
        cap.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx - 2.5), pcbnew.FromMM(27.5)))
        board.Add(cap)
        connect_pad(cap, 1, nets["+36V"])
        connect_pad(cap, 2, nets["GND"])

    teensy = _add_monture_teensy_periph(board, nets)
    # SPI1 vers les TMC5160 : MOSI1 = 26, SCK1 = 27, MISO1 = 39 (alternatif), CS = 41/40/38/37
    connect_pad(teensy, 18, nets["SPI_MOSI"])      # broche 26
    connect_pad(teensy, 19, nets["SPI_SCK"])       # broche 27
    connect_pad(teensy, 31, nets["SPI_MISO"])      # broche 39
    connect_pad(teensy, 33, nets["SPI_CS_AZ"])     # broche 41
    connect_pad(teensy, 32, nets["SPI_CS_ALT"])    # broche 40
    connect_pad(teensy, 30, nets["SPI_CS_DEROT"])  # broche 38
    connect_pad(teensy, 29, nets["SPI_CS_FOCUS"])  # broche 37
    _add_en_pullups(board, nets)

    # Montage par JLCPCB
    _jlc_monture(board, nets)
    for ax in MONTURE_AXES:
        _jlc_same_pads(board, f"M_{ax}", LIB_JLC, "CONN-TH_4P-P5.08_DIBO_DB128V-5.08", JLC_LCSC["TERM4_508"])
        for side in ("L", "R"):
            _jlc_swap(board, f"DRV_{ax}_{side}", lcsc=JLC_LCSC["SOCKET_8"])

    # Guide de câblage sérigraphié sur le PCB
    add_guide(board, ("CABLAGE MOTEURS :",
                      "BOBINE 1 = 1B-1A, BOBINE 2 = 2A-2B",
                      "Paire : 1 a 3 ohms au multimetre",
                      "RX/TX cote Teensy : croiser"))

    board.BuildConnectivity()
    pcb_path = os.path.join(output_dir, "monture.kicad_pcb")
    pcbnew.SaveBoard(pcb_path, board)
    _write_monture_pro(output_dir, "monture")
    print(f"[OK] PCB Monture StepStick créé : {pcb_path}")


# Carte drivers externes : par axe, un bornier puissance 5,08 mm (VM, GND) et un bornier
# signaux 3,5 mm (EN, STEP, DIR, GND) en 5 V, côte à côte sur le bord haut. Les 4 axes sont
# répartis sur toute la largeur utile (entre les trous H1 et H2) : 27,3 mm par axe, 4,3 mm entre axes.
EXT_AXIS_X = (27.5, 59.17, 90.83, 122.5)
EXT_VM_DX = -5.49    # bornier puissance (rotation 180°) : pad 1 = GND, pad 2 (à gauche) = VM
EXT_SIG_DX = 11.38   # bornier signaux (rotation 180°) : pads 4..1 de gauche à droite = EN, STEP, DIR, GND


def create_monture_ext_pcb(output_dir):
    """Carte monture pour drivers externes (DM542, DM556, TB6600...) : signaux 5 V et alimentation par axe."""
    os.makedirs(output_dir, exist_ok=True)
    net_names = _monture_net_names()
    for ax in MONTURE_AXES:
        net_names += [f"{ax}_STEP_EXT", f"{ax}_DIR_EXT", f"{ax}_EN_EXT"]
    board, nets = _new_board(net_names)

    W, H = 150, 110
    add_outline_and_holes(board, W, H)
    add_label(board, "GOTO-ANDRIVET : MONTURE 36V - TEENSY 4.1 / DRIVERS EXTERNES", 75, 108.6, size_mm=1.1)
    _add_monture_power(board, nets)

    labels = {"AZ": "AZ / RA", "ALT": "ALT / DEC", "DEROT": "DEROTATEUR", "FOCUS": "FOCUSEUR"}
    for ax, cx in zip(MONTURE_AXES, EXT_AXIS_X):
        vm = pcbnew.FootprintLoad(LIB_TERMINAL, "TerminalBlock_Phoenix_MKDS-1,5-2-5.08_1x02_P5.08mm_Horizontal")
        vm.SetReference(f"J_VM_{ax}")
        vm.SetValue(f"ALIM DRIVER {ax}")
        vm.SetOrientationDegrees(180)
        vm.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx + EXT_VM_DX), pcbnew.FromMM(8)))
        board.Add(vm)
        connect_pad(vm, 1, nets["GND"])
        connect_pad(vm, 2, nets["+36V"])

        sig = pcbnew.FootprintLoad(LIB_TERMINAL, "TerminalBlock_Phoenix_PT-1,5-4-3.5-H_1x04_P3.50mm_Horizontal")
        sig.SetReference(f"J_SIG_{ax}")
        sig.SetValue(f"SIGNAUX {ax} 5V")
        sig.SetOrientationDegrees(180)
        sig.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx + EXT_SIG_DX), pcbnew.FromMM(8)))
        board.Add(sig)
        connect_pad(sig, 1, nets["GND"])
        connect_pad(sig, 2, nets[f"{ax}_DIR_EXT"])
        connect_pad(sig, 3, nets[f"{ax}_STEP_EXT"])
        connect_pad(sig, 4, nets[f"{ax}_EN_EXT"])

        # Repères sous les bornes
        x_vm, x_sig = cx + EXT_VM_DX, cx + EXT_SIG_DX
        add_label(board, "VM", x_vm - 5.08, 14.65)
        add_label(board, "GND", x_vm, 14.65)
        for k, name in enumerate(("GND", "DIR", "STEP", "EN")):   # pas de 3,5 mm : caractères étroits
            add_label(board, name, x_sig - 3.5 * k, 14.65, width_mm=0.8)
        add_label(board, labels[ax], cx, 17.2)
        # Références dans la bande libre des borniers, derrière les vis
        place_field(vm.Reference(), x_vm - 2.54, 11.81, width_mm=0.85)
        place_field(sig.Reference(), x_sig - 5.25, 10.2)

        # Découplage local du VM de chaque driver (câbles d'alimentation longs)
        cap = pcbnew.FootprintLoad(LIB_CAP, "CP_Radial_D10.0mm_P5.00mm")
        cap.SetReference(f"C_{ax}")
        cap.SetValue("220uF 63V")
        cap.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(cx - 2.5), pcbnew.FromMM(26.0)))   # corps centré sur l'axe
        board.Add(cap)
        connect_pad(cap, 1, nets["+36V"])
        connect_pad(cap, 2, nets["GND"])

    # 3 x 74ACT125 en +5V, toujours actifs (OE à GND) : signaux 3,3 V du Teensy -> 5 V pour les
    # optocoupleurs des drivers (cathode commune : PUL-, DIR-, ENA- au GND). Entrées TTL (seuil 2 V)
    # et 24 mA par sortie, quand le 74HCT125 n'en garantit que 6 pour des optos qui en tirent 7 à 16.
    # Canal n -> axe n : (OE, A, Y) = (1,2,3) AZ, (4,5,6) ALT, (10,9,8) DEROT, (13,12,11) FOCUS ; 7 GND, 14 VCC.
    sel_ch = ((1, 2, 3), (4, 5, 6), (10, 9, 8), (13, 12, 11))
    for k, s in enumerate(("STEP", "DIR", "EN")):
        x0, y0 = 45.0 + 22.5 * k, 50.0
        # SOIC-14 au centre de l'ancien DIP-14 (pastille 1 en bas à gauche), soudé par JLCPCB
        u = _fp(board, LIB_SOIC, "SOIC-14_3.9x8.7mm_P1.27mm", f"U_{s}", "74ACT125", (x0 + 7.62, y0 - 3.81),
                rot=90, ref_xy=(x0 + 7.62, y0 + 1.4), lcsc=JLC_LCSC["74ACT125"])
        add_label(board, "74ACT125", x0 + 7.62, y0 - 3.81)
        # GND (7) et OE (1, 4, 10, 13) : un via chacun vers le plan de masse du dessous
        for pad in u.Pads():
            if pad.GetNumber() in ("1", "4", "7", "10", "13"):
                p = pad.GetPosition()
                px, py = pcbnew.ToMM(p.x), pcbnew.ToMM(p.y)
                vy = py + (2.2 if py > y0 - 3.81 else -2.2)
                add_track(board, px, py, px, vy, 0.4, pcbnew.F_Cu, nets["GND"])
                add_via(board, px, vy, nets["GND"])
        connect_pad(u, 7, nets["GND"])
        connect_pad(u, 14, nets["+5V"])
        for ax, (oe, a, y) in zip(MONTURE_AXES, sel_ch):
            connect_pad(u, oe, nets["GND"])
            connect_pad(u, a, nets[f"{ax}_{s}"])
            connect_pad(u, y, nets[f"{ax}_{s}_EXT"])
        c = _fp(board, LIB_CAP_SMD, "C_0805_2012Metric", f"C_{s}", "100nF", (x0 - 3.4, y0 - 6.75), rot=90,
                ref_xy=(x0 - 3.4, y0 - 9.8), lcsc=JLC_LCSC["C_100nF"])
        connect_pad(c, 1, nets["GND"])
        connect_pad(c, 2, nets["+5V"])
    add_label(board, "TAMPONS 5V", 75.0, 38.2)

    _add_monture_teensy_periph(board, nets)
    # En bas à droite : laisse libre le couloir Teensy -> connecteurs raquette/GPS
    _add_en_pullups(board, nets, x=110.0, y=86.0, rot=0, label_xy=(115.08, 88.6), label_angle=0)

    # Montage par JLCPCB
    _jlc_monture(board, nets)
    for ax in MONTURE_AXES:
        _jlc_same_pads(board, f"J_VM_{ax}", LIB_JLC, "CONN-TH_2P-P5.08_DIBO_DB128V-5.08", JLC_LCSC["TERM2_508"])
        _jlc_swap(board, f"J_SIG_{ax}", lcsc=JLC_LCSC["TERM4_35"])

    add_guide(board, ("DRIVERS EXTERNES :",
                      "VM/GND : alim. du driver (12-36V)",
                      "EN/STEP/DIR 5V -> ENA+/PUL+/DIR+",
                      "ENA-, PUL-, DIR- du driver au GND",
                      "RX/TX cote Teensy : croiser"))

    board.BuildConnectivity()
    pcb_path = os.path.join(output_dir, "monture_ext.kicad_pcb")
    pcbnew.SaveBoard(pcb_path, board)
    _write_monture_pro(output_dir, "monture_ext")
    print(f"[OK] PCB Monture drivers externes créé : {pcb_path}")


# (référence, empreinte, valeur, position, rotation, nets des pastilles 1, 2, 3)
I2C_LEVEL_SHIFTER = (
    ("Q_SDA", (LIB_SOT_SMD, "SOT-23_Handsoldering"), "BSS138", (23.0, 100.5), 0, ("+3V3", "I2C_SDA_3V3", "I2C_SDA"),
     (23.0, 97.6)),  # G, S, D
    ("Q_SCL", (LIB_SOT_SMD, "SOT-23_Handsoldering"), "BSS138", (23.0, 107.0), 0, ("+3V3", "I2C_SCL_3V3", "I2C_SCL"),
     (23.0, 104.1)),
    ("R_SDA_3V3", (LIB_RES, R_VERTICAL), "10k", (28.0, 98.5), 0, ("+3V3", "I2C_SDA_3V3"), (35.6, 98.5)),
    ("R_SDA_5V", (LIB_RES, R_VERTICAL), "10k", (28.0, 101.5), 0, ("+5V", "I2C_SDA"), (35.6, 101.5)),
    ("R_SCL_3V3", (LIB_RES, R_VERTICAL), "10k", (28.0, 104.5), 0, ("+3V3", "I2C_SCL_3V3"), (35.6, 104.5)),
    ("R_SCL_5V", (LIB_RES, R_VERTICAL), "10k", (28.0, 107.5), 0, ("+5V", "I2C_SCL"), (35.6, 107.5)),
)


def create_raquette_pcb(output_dir):
    os.makedirs(output_dir, exist_ok=True)
    board = pcbnew.BOARD()

    net_names = [
        "GND", "+5V",
        "RAQ_TX", "RAQ_RX",
        "I2C_SDA", "I2C_SCL", "+3V3", "I2C_SDA_3V3", "I2C_SCL_3V3",
        "BTN_UP", "BTN_DOWN", "BTN_LEFT", "BTN_RIGHT", "BTN_ENTER"
    ]
    nets = {}
    for name in net_names:
        net = pcbnew.NETINFO_ITEM(board, name)
        board.Add(net)
        nets[name] = net

    W, H = 105, 150
    # Coins échancrés (R 3,5) : les piliers des vis de la face avant (Ø 6, centrés sur les coins de la
    # carte) passent à côté, la carte descend dans le boîtier (boitier_raquette.scad).
    add_outline_and_holes(board, W, H, corner_notch=RAQUETTE_CORNER_NOTCH)

    add_label(board, "GOTO-ANDRIVET : TELECOMMANDE RAQUETTE", W / 2, 4.6, size_mm=1.3)
    add_label(board, "Afficheur LCD 2004 / 1602 I2C & Teensy 4.1", W / 2, 7.4)

    lcd_cx = W / 2.0
    lcd_cy = 40.0

    add_rect_silk(board, lcd_cx - 49, lcd_cy - 30, lcd_cx + 49, lcd_cy + 30, width_mm=0.2)
    add_rect_silk(board, lcd_cx - 38.5, lcd_cy - 13, lcd_cx + 38.5, lcd_cy + 13, width_mm=0.15)
    add_label(board, "[ FENETRE LCD 2004 (20x4) / 1602 ]", lcd_cx, lcd_cy)

    lcd_holes_2004 = [
        (lcd_cx - 46.5, lcd_cy - 27.5),
        (lcd_cx + 46.5, lcd_cy - 27.5),
        (lcd_cx - 46.5, lcd_cy + 27.5),
        (lcd_cx + 46.5, lcd_cy + 27.5)
    ]
    for idx, (hx, hy) in enumerate(lcd_holes_2004, 1):
        hole = pcbnew.FootprintLoad(LIB_HOLE, "MountingHole_3.2mm_M3")
        if hole:
            hole.SetReference(f"HLCD_{idx}")
            hole.SetValue("M3 Entretoise LCD")
            hole.Reference().SetVisible(False)
            hole.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(hx), pcbnew.FromMM(hy)))
            board.Add(hole)

    lcd_conn = pcbnew.FootprintLoad(LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical")
    lcd_conn.SetReference("J_LCD_I2C")
    lcd_conn.SetValue("LCD Backpack I2C")
    lcd_conn.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(12), pcbnew.FromMM(100)))
    board.Add(lcd_conn)
    add_label(board, "LCD I2C", 12, 95.7)
    add_pin_labels(board, 13.8, 100, ("1 GND", "2 +5V", "3 SDA", "4 SCL"))
    connect_pad(lcd_conn, 1, nets["GND"])
    connect_pad(lcd_conn, 2, nets["+5V"])
    connect_pad(lcd_conn, 3, nets["I2C_SDA"])
    connect_pad(lcd_conn, 4, nets["I2C_SCL"])

    grove = pcbnew.FootprintLoad(LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical")
    grove.SetReference("J_GROVE")
    grove.SetValue("Grove I2C Aux")
    grove.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(93), pcbnew.FromMM(100)))
    board.Add(grove)
    add_label(board, "GROVE I2C", 93, 95.7)
    add_pin_labels(board, 94.8, 100, ("1 SCL", "2 SDA", "3 +5V", "4 GND"))
    connect_pad(grove, 1, nets["I2C_SCL"])
    connect_pad(grove, 2, nets["I2C_SDA"])
    connect_pad(grove, 3, nets["+5V"])
    connect_pad(grove, 4, nets["GND"])

    teensy = pcbnew.FootprintLoad(LIB_TEENSY, "Teensy41")
    teensy.SetReference("U1")
    teensy.SetValue("Teensy 4.1")
    teensy.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(lcd_cx), pcbnew.FromMM(85)))
    board.Add(teensy)
    teensy_marks_to_fab(teensy)
    teensy_models_fix(teensy)
    add_label(board, "<- USB TEENSY 4.1", 1.5, 85, justify=LEFT)

    btn_cx = lcd_cx
    btn_cy = 120.0
    btn_spacing = 15.0

    buttons = [
        ("SW_UP", "HAUT", btn_cx, btn_cy - btn_spacing, "BTN_UP"),
        ("SW_LEFT", "GAUCHE", btn_cx - btn_spacing, btn_cy, "BTN_LEFT"),
        ("SW_ENTER", "ENTER / OK", btn_cx, btn_cy, "BTN_ENTER"),
        ("SW_RIGHT", "DROITE", btn_cx + btn_spacing, btn_cy, "BTN_RIGHT"),
        ("SW_DOWN", "BAS", btn_cx, btn_cy + btn_spacing, "BTN_DOWN")
    ]
    for ref, val, bx, by, sig_net in buttons:
        btn = pcbnew.FootprintLoad(LIB_SWITCH, "SW_PUSH_6mm")
        btn.SetReference(ref)
        btn.SetValue(val)
        btn.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(bx), pcbnew.FromMM(by)))
        board.Add(btn)
        add_label(board, val, bx + 3.25, by - 3.8)   # centré au-dessus de la référence
        connect_pad(btn, 1, nets["GND"])
        connect_pad(btn, 2, nets[sig_net])

    din = pcbnew.FootprintLoad(LIB_WIRE, "SolderWire-0.5sqmm_1x04_P4.8mm_D0.9mm_OD2.3mm")
    din.SetReference("J_DIN")
    din.SetValue("CABLE MONTURE")
    din.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(lcd_cx - 7.2), pcbnew.FromMM(143)))
    board.Add(din)
    place_field(din.Reference(), lcd_cx + 11.5, 143)   # à droite des pastilles, sous la touche BAS
    add_label(board, "CABLE MONTURE", lcd_cx - 9.1, 143, justify=RIGHT)
    for k, name in enumerate(("GND", "+5V", "TX", "RX")):   # sous chaque fil, côté Teensy
        add_label(board, name, lcd_cx - 7.2 + 4.8 * k, 146.0)
    connect_pad(din, 1, nets["GND"])
    connect_pad(din, 2, nets["+5V"])
    connect_pad(din, 3, nets["RAQ_TX"])
    connect_pad(din, 4, nets["RAQ_RX"])

    connect_pad(teensy, 1, nets["GND"])
    connect_pad(teensy, 2, nets["RAQ_RX"])
    connect_pad(teensy, 3, nets["RAQ_TX"])
    connect_pad(teensy, 8, nets["BTN_UP"])
    connect_pad(teensy, 9, nets["BTN_DOWN"])
    connect_pad(teensy, 10, nets["BTN_LEFT"])
    connect_pad(teensy, 11, nets["BTN_RIGHT"])
    connect_pad(teensy, 12, nets["BTN_ENTER"])
    connect_pad(teensy, 40, nets["I2C_SDA_3V3"])
    connect_pad(teensy, 41, nets["I2C_SCL_3V3"])
    connect_pad(teensy, 46, nets["+3V3"])
    connect_pad(teensy, 47, nets["GND"])
    connect_pad(teensy, 48, nets["+5V"])

    # Adaptateur de niveau I2C : le Teensy ne supporte pas le 5V, or l'afficheur (PCF8574) et le port
    # Grove, alimentés en 5V, tirent SDA et SCL vers 5V. Montage classique à BSS138 : grille au 3,3V,
    # source côté Teensy, drain côté 5V, une résistance de rappel de chaque côté.
    _add_parts(board, nets, I2C_LEVEL_SHIFTER)
    add_label(board, "I2C 3V3 <> 5V", 30.0, 95.7)

    # Montage par JLCPCB
    for ref, *_ in I2C_LEVEL_SHIFTER:
        if ref.startswith("Q_"):
            _jlc_swap(board, ref, lcsc=JLC_LCSC["BSS138"])
        else:
            _jlc_swap(board, ref, LIB_RES_SMD, "R_0805_2012Metric", JLC_LCSC["R_10k"])
    for ref, *_ in buttons:
        _jlc_swap(board, ref, lcsc=JLC_LCSC["SW_6x6"])
    for ref in ("J_LCD_I2C", "J_GROVE"):
        _jlc_swap(board, ref, lcsc=JLC_LCSC["HEADER_4"])
    _teensy_on_sockets(board)

    board.BuildConnectivity()

    pcb_path = os.path.join(output_dir, "raquette.kicad_pcb")
    pcbnew.SaveBoard(pcb_path, board)

    pro_path = os.path.join(output_dir, "raquette.kicad_pro")
    with open(pro_path, "w") as f:
        json.dump({"meta": {"filename": "raquette.kicad_pro", "version": 1}, "boards": ["raquette.kicad_pcb"], "sheets": []}, f, indent=2)

    print(f"[OK] PCB Raquette créé : {pcb_path}")


# =============================================================================
# CARTE MISE EN STATION ROBOTISÉE (carte à part, reliée au PC par l'USB de son Nano)
# =============================================================================
# Deux moteurs pas à pas tournent les vis de réglage de la monture : azimut (vis gauche/droite)
# et hauteur (vis de latitude). Le logiciel du PC mesure l'erreur de mise en station avec la caméra
# (méthode à 3 images), puis commande ces moteurs jusqu'à ce qu'elle passe sous la tolérance.
#
# Arduino Nano (ATmega328P, 5 V) : D2/D3/D4 = STEP/DIR/EN azimut, D5/D6/D7 = STEP/DIR/EN hauteur,
# D8/D9 = fins de course azimut MIN/MAX, D10/D11 = hauteur MIN/MAX, D12 = voyant ACTIF,
# A0 = mesure du 12 V moteurs (pont 47k/10k), A4/A5 = I2C (extension : inclinomètre...).
# Entrée 12 V (jack) -> fusible réarmable 2 A -> diode Schottky SS54 (inversion) -> VM : drivers et VIN du Nano.
# Montée par JLCPCB : petits composants en CMS, connecteurs traversants ; le Nano et les drivers s'enfichent.
# Sans le 12 V, le Nano reste alimenté par l'USB et refuse de bouger (VM mesuré trop bas).
MES_AXES = (("AZ", "AZIMUT", 24.0), ("ALT", "HAUTEUR", 60.0))
MES_NANO_XY = (67.5, 74.0)      # pastille 1 (D1) ; rotation 90 : prise USB sur le bord droit
MES_POWER_NETCLASS = {"name": "Puissance", "clearance": 0.25, "track_width": 1.0, "via_diameter": 1.2,
                      "via_drill": 0.6, "priority": 0}
MES_POWER_NET_PATTERNS = ["VM", "VIN_F", "JACK_IN", "GND", "*_1A", "*_1B", "*_2A", "*_2B"]
# Broches du Nano (numéros de pastille de Module:Arduino_Nano, comme le symbole Arduino_Nano_v3.x)
MES_NANO_PADS = {"GND": (4, 29), "AZ_STEP": 5, "AZ_DIR": 6, "AZ_EN": 7, "ALT_STEP": 8, "ALT_DIR": 9,
                 "ALT_EN": 10, "FC_AZ_MIN": 11, "FC_AZ_MAX": 12, "FC_ALT_MIN": 13, "FC_ALT_MAX": 14,
                 "LED_ACT": 15, "VM_SENSE": 19, "SDA": 23, "SCL": 24, "+5V": 27, "VM": 30}


# Carte de mise en station montée par JLCPCB : petits composants en CMS, connecteurs traversants soudés
# aussi par l'usine. Chaque empreinte porte sa référence LCSC (champ « LCSC »), reprise par fabrication.py.
LIB_RES_SMD = "/usr/share/kicad/footprints/Resistor_SMD.pretty"
LIB_CAP_SMD = "/usr/share/kicad/footprints/Capacitor_SMD.pretty"
LIB_LED_SMD = "/usr/share/kicad/footprints/LED_SMD.pretty"
LIB_DIODE_SMD = "/usr/share/kicad/footprints/Diode_SMD.pretty"
# Empreintes JLCPCB (EasyEDA, par easyeda2kicad) des pièces dont les pattes diffèrent de l'empreinte KiCad
LIB_JLC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "lib", "JLC.pretty")
MES_LCSC = {
    "R_10k": "C17414", "R_1k": "C17513", "R_47k": "C17713", "C_100nF": "C49678",
    "LED": "C2297",          # LED verte 0805 KT-0805G
    "D_IN": "C22452",        # SS54, Schottky 40 V 5 A, SMA
    "C_100uF": "C2836442",   # 100 uF 35 V, CMS 6,3 x 7,7
    "C_470uF": "C3350",      # 470 uF 35 V, CMS 10 x 10,2
    "F_IN": "C960026",       # fusible réarmable 2 A (4 A déclenché) 30 V, 1812
    "SOCKET_8": "C27438", "SOCKET_15": "C7499333", "HEADER_4": "C492403",
    "TERM_4": "C2915641",    # DB128V-5.08-4P
    "TERM_3": "C474893",     # KF350-3.5-3P
    "JACK": "C7498153",      # XDJK-0051-025, jack 5,5 x 2,1 mm
}
# Rotation des borniers (180 ou 0) : celle qui tourne l'entrée des fils vers le bord de la carte (vue 3D)
MES_TERM_ROT = 180
MES_TERM3_ROT = 180


def _fp(board, lib, name, ref, value, xy, rot=0, ref_xy=None, ref_angle=0, hide_ref=False, lcsc=None):
    fp = pcbnew.FootprintLoad(lib, name)
    fp.SetReference(ref)
    fp.SetValue(value)
    if lcsc:
        fp.SetField("LCSC", lcsc)
        fp.GetField("LCSC").SetVisible(False)
    fp.SetOrientationDegrees(rot)
    fp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(xy[0]), pcbnew.FromMM(xy[1])))
    board.Add(fp)
    if hide_ref:
        fp.Reference().SetVisible(False)
    elif ref_xy:
        place_field(fp.Reference(), *ref_xy, angle=ref_angle)
    fp.Value().SetVisible(False)
    return fp


def _fp_pad_at(board, lib, name, ref, value, pad, xy, rot=0, **kw):
    """Comme _fp, mais placée pour que la pastille « pad » tombe en xy (origines différentes selon les
    bibliothèques : centre chez EasyEDA, broche 1 chez KiCad)."""
    ref_xy, ref_angle = kw.pop("ref_xy", None), kw.pop("ref_angle", 0)
    fp = _fp(board, lib, name, ref, value, (0, 0), rot=rot, **kw)
    p = [q for q in fp.Pads() if q.GetNumber() == str(pad)][0].GetPosition()
    fp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(xy[0]) - p.x, pcbnew.FromMM(xy[1]) - p.y))
    if ref_xy and not kw.get("hide_ref"):
        place_field(fp.Reference(), *ref_xy, angle=ref_angle)   # après le déplacement
    return fp


def _connect_along(fp, nets_in_order, axis=0):
    """Relie les pastilles rangées selon x (axis 0) ou y (axis 1), dans l'ordre croissant."""
    pads = sorted(fp.Pads(), key=lambda q: (q.GetPosition().x, q.GetPosition().y)[axis])
    assert len(pads) == len(nets_in_order), (fp.GetReference(), len(pads))
    for q, net in zip(pads, nets_in_order):
        q.SetNet(net)


# =============================================================================
# MONTAGE PAR JLCPCB DES CARTES MONTURE ET RAQUETTE
# =============================================================================
# Les cartes sont dessinées avec leurs pièces d'origine, puis chaque pièce est remplacée par celle que
# JLCPCB soude : petits composants en CMS (mêmes signaux, même centre), connecteurs et pièces de
# puissance traversants. Le Teensy s'enfiche sur deux barrettes femelles soudées par l'usine.
LIB_SOIC = "/usr/share/kicad/footprints/Package_SO.pretty"
JLC_LCSC = {
    "R_10k": "C17414", "R_1k": "C17513", "R_68": "C17976", "C_100nF": "C49678",
    "SOCKET_8": "C27438", "SOCKET_24": "C2883741", "HEADER_4": "C492403",
    "TERM2_508": "C2915639",   # DB128V-5.08-2P
    "TERM4_508": "C2915641",   # DB128V-5.08-4P
    "TERM4_35": "C2757925",    # DB125-3.5-4P
    "JACK": "C7498153", "SW_6x6": "C455089",
    "BUZZER": "C2687681",      # buzzer passif électromagnétique 12 mm, 5 V, 42 ohms, pas de 6,5 mm
    "C_220u_63V": "C106670", "C_100u_63V": "C2990945", "C_220u_25V": "C160162",
    "L_33u": "C2983067",       # 33 uH 3,8 A, CMS blindée 12 x 12 mm
    "LM2596HV": "C22439327", "MBR20100CT": "C173465", "SR560": "C129838",  # DIYI SR560 (MDD C38272 en rupture, 2026-12-20)
    "F_T4A": "C142763",
    "74ACT125": "C113254", "MMBT2222A": "C8512", "1N4148W": "C81598", "BSS138": "C82045",
}


def _jlc_swap(board, ref, lib=None, name=None, lcsc=None, value=None, anchor=None, pad_map=None, rot=None):
    """Remplace l'empreinte « ref » (lib/name ; sans eux, la garde et ne fait qu'ajouter la référence
    LCSC). Elle est posée au même centre des pastilles, ou avec la pastille « anchor » au même endroit,
    et reprend les signaux par numéro de pastille (pad_map : nouvelle pastille -> ancienne)."""
    old = board.FindFootprintByReference(ref)
    fp = old
    if lib:
        nets = {q.GetNumber(): q.GetNet() for q in old.Pads()}
        fp = pcbnew.FootprintLoad(lib, name)
        fp.SetReference(ref)
        fp.SetValue(old.GetValue())
        fp.SetOrientationDegrees(old.GetOrientationDegrees() if rot is None else rot)

        def repere(f):
            ps = [q.GetPosition() for q in f.Pads() if anchor is None or q.GetNumber() == str(anchor)]
            return (sum(p.x for p in ps) // len(ps), sum(p.y for p in ps) // len(ps))
        (ox, oy), (nx, ny) = repere(old), repere(fp)
        fp.SetPosition(pcbnew.VECTOR2I(int(ox - nx), int(oy - ny)))
        board.Add(fp)
        r_old = old.Reference()
        fp.Reference().SetVisible(r_old.IsVisible())
        place_field(fp.Reference(), pcbnew.ToMM(r_old.GetPosition().x), pcbnew.ToMM(r_old.GetPosition().y),
                    angle=r_old.GetTextAngleDegrees(), width_mm=pcbnew.ToMM(r_old.GetTextWidth()))
        fp.Value().SetVisible(False)
        for q in fp.Pads():
            n = (pad_map or {}).get(q.GetNumber(), q.GetNumber())
            if n in nets:
                q.SetNet(nets[n])
        board.Remove(old)
    if value:
        fp.SetValue(value)
    if lcsc:
        fp.SetField("LCSC", lcsc)
        fp.GetField("LCSC").SetVisible(False)
    return fp


def _jlc_same_pads(board, ref, lib, name, lcsc):
    """Connecteur JLCPCB aux mêmes trous que l'ancien (pastille 1 au même endroit, même rotation)."""
    old = {(q.GetNumber(), q.GetPosition().x, q.GetPosition().y) for q in board.FindFootprintByReference(ref).Pads()}
    fp = _jlc_swap(board, ref, lib, name, lcsc, anchor=1)
    new = {(q.GetNumber(), q.GetPosition().x, q.GetPosition().y) for q in fp.Pads()}
    ecart = max(min(abs(a[1] - b[1]) + abs(a[2] - b[2]) for b in old if b[0] == a[0]) for a in new)
    assert pcbnew.ToMM(ecart) < 0.25, (ref, pcbnew.ToMM(ecart))
    return fp


def _jlc_pullups(board, nets, ref="RN_EN"):
    """Réseau SIP5 (commun en 1) -> une résistance 10k CMS par broche, en travers de la rangée."""
    rn = board.FindFootprintByReference(ref)
    pads = sorted(rn.Pads(), key=lambda q: int(q.GetNumber()))
    commun = pads[0].GetNet()
    vertical = pads[0].GetPosition().x == pads[1].GetPosition().x
    for q, ax in zip(pads[1:], MONTURE_AXES):
        p = q.GetPosition()
        r = _fp(board, LIB_RES_SMD, "R_0805_2012Metric", f"R_EN_{ax}", "10k",
                (pcbnew.ToMM(p.x), pcbnew.ToMM(p.y)), rot=0 if vertical else 90, hide_ref=True,
                lcsc=JLC_LCSC["R_10k"])
        connect_pad(r, 1, commun)
        connect_pad(r, 2, q.GetNet())
    board.Remove(rn)


def _teensy_on_sockets(board, ref="U1"):
    """Le Teensy s'enfiche sur deux barrettes femelles 1 x 24 soudées par JLCPCB : son empreinte sert de
    gabarit (place et signal de chaque broche), puis elle est remplacée par les barrettes ; son contour
    reste en sérigraphie."""
    teensy = board.FindFootprintByReference(ref)
    cle = lambda p: (round(pcbnew.ToMM(p.x), 2), round(pcbnew.ToMM(p.y), 2))
    for n0, sref in ((1, "J_TEENSY1"), (25, "J_TEENSY2")):
        row = {q.GetNumber(): q for q in teensy.Pads() if q.GetNumber().isdigit() and n0 <= int(q.GetNumber()) < n0 + 24}
        cible = {cle(q.GetPosition()): q.GetNet() for q in row.values()}
        for rot in (90, 270, 0, 180):
            s = _fp(board, LIB_SOCKET, "PinSocket_1x24_P2.54mm_Vertical", sref, "Teensy 4.1", (0, 0), rot=rot,
                    hide_ref=True, lcsc=JLC_LCSC["SOCKET_24"])
            s.SetPosition(row[str(n0)].GetPosition())
            if {cle(q.GetPosition()) for q in s.Pads()} == set(cible):
                break
            board.Remove(s)
        else:
            raise RuntimeError("barrette du Teensy mal placée")
        for q in s.Pads():
            q.SetNet(cible[cle(q.GetPosition())])
    rows = [q.GetPosition() for q in teensy.Pads() if q.GetNumber().isdigit() and int(q.GetNumber()) <= 48]
    x0, x1 = min(p.x for p in rows), max(p.x for p in rows)
    y0, y1 = min(p.y for p in rows), max(p.y for p in rows)
    m = pcbnew.FromMM(1.6)   # module de 61 x 17,8 mm
    add_rect_silk(board, pcbnew.ToMM(x0 - m), pcbnew.ToMM(y0 - m), pcbnew.ToMM(x1 + m), pcbnew.ToMM(y1 + m),
                  width_mm=0.15)
    add_label(board, "TEENSY 4.1", pcbnew.ToMM((x0 + x1) // 2), pcbnew.ToMM((y0 + y1) // 2))
    board.Remove(teensy)


def _jlc_monture(board, nets):
    """Pièces communes aux deux cartes monture (alimentation, buck, buzzer, Teensy, connecteurs)."""
    jack = _jlc_same_pads(board, "J_12V", LIB_JLC, "DC-IN-TH_XDJK-0051-025", JLC_LCSC["JACK"])
    # Le jack dépasse du bord de 1,9 mm, comme l'ancien (découpe du boîtier) : sérigraphie coupée au bord
    bord = pcbnew.FromMM(0.5)
    for it in list(jack.GraphicalItems()):
        if it.GetLayer() == pcbnew.F_SilkS and isinstance(it, pcbnew.PCB_SHAPE):
            s, e = it.GetStart(), it.GetEnd()
            if s.x < bord and e.x < bord:
                jack.Remove(it)
            elif s.x < bord:
                it.SetStart(pcbnew.VECTOR2I(bord, s.y))
            elif e.x < bord:
                it.SetEnd(pcbnew.VECTOR2I(bord, e.y))
    _jlc_same_pads(board, "J_PWR_36V", LIB_JLC, "CONN-TH_2P-P5.08_DIBO_DB128V-5.08", JLC_LCSC["TERM2_508"])
    _jlc_swap(board, "D_IN", lcsc=JLC_LCSC["MBR20100CT"])
    _jlc_swap(board, "F_IN", lcsc=JLC_LCSC["F_T4A"])
    _jlc_swap(board, "C_IN", lcsc=JLC_LCSC["C_100u_63V"])
    _jlc_swap(board, "C_OUT", lcsc=JLC_LCSC["C_220u_25V"], value="220uF 25V")
    _jlc_swap(board, "U_LM2596", lcsc=JLC_LCSC["LM2596HV"])
    _jlc_swap(board, "D_SCHOTTKY", lcsc=JLC_LCSC["SR560"], value="SR560 (60V 5A)")
    _jlc_swap(board, "L_BUCK", LIB_JLC, "IND-SMD_L12.0-W12.0_CDRH125L125NP-470MC", JLC_LCSC["L_33u"],
              value="33uH 3,8A", rot=180)   # pastille 1 (SW_NODE) à gauche, côté LM2596
    _jlc_swap(board, "C_DEC", LIB_CAP_SMD, "C_0805_2012Metric", JLC_LCSC["C_100nF"])
    _jlc_swap(board, "BZ1", LIB_JLC, "BUZ-TH_BD12.0-P6.50-D0.8", JLC_LCSC["BUZZER"])
    _jlc_swap(board, "Q_BUZ", LIB_SOT_SMD, "SOT-23", JLC_LCSC["MMBT2222A"], value="MMBT2222A",
              pad_map={"1": "2", "2": "1"})        # SOT-23 : 1 base, 2 émetteur, 3 collecteur
    _jlc_swap(board, "R_BUZ_B", LIB_RES_SMD, "R_0805_2012Metric", JLC_LCSC["R_1k"])
    _jlc_swap(board, "R_BUZ_PD", LIB_RES_SMD, "R_0805_2012Metric", JLC_LCSC["R_10k"])
    _jlc_swap(board, "R_BUZ", LIB_RES_SMD, "R_1206_3216Metric", JLC_LCSC["R_68"])   # 1/4 W
    _jlc_swap(board, "D_BUZ", LIB_DIODE_SMD, "D_SOD-123", JLC_LCSC["1N4148W"], value="1N4148W")
    for ref in ("J_RAQUETTE", "J_GPS", "J_PC_SERIAL"):
        _jlc_swap(board, ref, lcsc=JLC_LCSC["HEADER_4"])
    for ax in MONTURE_AXES:
        _jlc_swap(board, f"C_{ax}", lcsc=JLC_LCSC["C_220u_63V"])
    _jlc_pullups(board, nets)
    _teensy_on_sockets(board)
    _buck_tracks(board, nets)


# Pistes du buck, tracées ici et verrouillées : courtes boucles du découpage, et broches du LM2596 au
# pas de 1,7 mm, où une piste de puissance de 1,5 mm ne passe pas (amorces de 0,8 mm). Le routeur
# automatique relie ensuite C_IN, C_OUT et la masse au reste de la carte.
# (net, couche, largeur, points)
BUCK_TRACKS = (
    ("+36V", "F", 0.8, ((18.0, 84.0), (18.0, 86.5))),
    ("+36V", "B", 1.5, ((18.0, 86.5), (10.0, 86.5), (8.5, 85.0), (8.5, 84.0))),
    ("SW_NODE", "F", 0.8, ((19.7, 84.0), (19.7, 79.5))),
    ("SW_NODE", "F", 1.5, ((19.7, 79.5), (21.13, 78.07), (25.95, 78.07), (29.88, 82.0), (31.1, 82.0))),
    ("SW_NODE", "B", 1.5, ((19.7, 79.5), (26.6, 79.5), (26.6, 91.0), (15.5, 91.0), (14.0, 92.5), (14.0, 94.0))),
    ("GND", "F", 0.8, ((21.4, 84.0), (21.4, 88.14))),
    ("GND", "F", 0.8, ((24.8, 84.0), (24.8, 88.21))),
    ("GND", "F", 1.5, ((21.4, 87.79), (24.8, 87.79))),
    ("GND", "F", 1.5, ((24.8, 88.21), (29.24, 92.65), (29.24, 94.0))),
    ("GND", "F", 1.5, ((21.4, 88.14), (19.64, 89.9), (17.38, 89.9), (12.0, 84.52), (12.0, 84.0))),
    ("GND", "F", 0.8, ((23.45, 102.0), (25.0, 102.0))),
    ("GND", "F", 1.5, ((25.0, 102.0), (29.24, 97.76), (29.24, 94.0))),
    ("GND", "B", 1.5, ((25.0, 102.0), (33.5, 102.0), (38.5, 97.0))),
    ("+5V", "F", 0.8, ((23.1, 84.0), (23.1, 80.21))),
    ("+5V", "F", 1.5, ((23.1, 80.21), (23.65, 80.21), (26.6, 83.16), (26.6, 86.9), (34.33, 86.9), (39.23, 82.0),
                       (41.9, 82.0))),   # sous la pastille SW_NODE de L_BUCK
    ("+5V", "F", 1.5, ((34.33, 86.9), (34.33, 96.33), (35.0, 97.0))),
    ("+5V", "F", 0.8, ((21.55, 102.0), (20.0, 102.0))),
    ("+5V", "B", 1.5, ((20.0, 102.0), (25.0, 97.0), (35.0, 97.0))),
)
BUCK_VIAS = (("+36V", 18.0, 86.5), ("SW_NODE", 19.7, 79.5), ("GND", 25.0, 102.0), ("+5V", 20.0, 102.0))


def _buck_tracks(board, nets):
    debut = len(board.GetTracks())
    for net, couche, largeur, pts in BUCK_TRACKS:
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            add_track(board, x0, y0, x1, y1, largeur, pcbnew.F_Cu if couche == "F" else pcbnew.B_Cu, nets[net])
    for net, x, y in BUCK_VIAS:
        add_via(board, x, y, nets[net], size_mm=1.2, drill_mm=0.6)
    for item in list(board.GetTracks())[debut:]:
        item.SetLocked(True)


def create_mise_en_station_pcb(output_dir):
    """Carte de mise en station robotisée : Arduino Nano + 2 supports StepStick (TMC2209, A4988, DRV8825)."""
    os.makedirs(output_dir, exist_ok=True)
    names = ["GND", "+5V", "JACK_IN", "VIN_F", "VM", "VM_SENSE", "LED_ACT", "LED_K", "SDA", "SCL",
             "FC_AZ_MIN", "FC_AZ_MAX", "FC_ALT_MIN", "FC_ALT_MAX"]
    for ax, _, _ in MES_AXES:
        names += [f"{ax}_{s}" for s in ("STEP", "DIR", "EN", "MS1", "MS2", "RST", "SLP", "1A", "1B", "2A", "2B")]
    board, nets = _new_board(names)

    W, H = 110, 85
    add_outline_and_holes(board, W, H)
    add_label(board, "GOTO-ANDRIVET  MISE EN STATION", 83.5, 79.6, size_mm=1.1)
    add_label(board, "NANO - 2 x STEPSTICK - 12V", 83.5, 81.9)

    # ---------------------------------------------------------------- moteurs et drivers
    for ax, nom, cx in MES_AXES:
        # Pastilles en y = 8, de cx - 7,62 à cx + 7,62 (comme l'ancien Phoenix MKDS), entrée des fils
        # vers le bord de la carte
        term = _fp_pad_at(board, LIB_JLC, "CONN-TH_4P-P5.08_DIBO_DB128V-5.08", f"M_{ax}", f"MOTEUR {ax}",
                          1, (cx + (7.62 if MES_TERM_ROT == 180 else -7.62), 8), rot=MES_TERM_ROT, ref_xy=(cx, 11.81), lcsc=MES_LCSC["TERM_4"])
        _connect_along(term, [nets[f"{ax}_{n}"] for n in ("1B", "1A", "2A", "2B")])
        for k, name in enumerate(("1B", "1A", "2A", "2B")):
            add_label(board, name, cx - 7.62 + 5.08 * k, 14.3)
        add_label(board, f"MOTEUR {nom}", cx, 16.4)

        drv_y = 28.0
        xl, xr = cx - 6.35, cx + 6.35
        sl = _fp(board, LIB_SOCKET, "PinSocket_1x08_P2.54mm_Vertical", f"DRV_{ax}_L", "Logique", (xl, drv_y),
                 hide_ref=True, lcsc=MES_LCSC["SOCKET_8"])
        sr = _fp(board, LIB_SOCKET, "PinSocket_1x08_P2.54mm_Vertical", f"DRV_{ax}_R", "Puissance", (xr, drv_y),
                 hide_ref=True, lcsc=MES_LCSC["SOCKET_8"])
        # Gauche (haut -> bas) : EN MS1 MS2 MS3/PDN RST SLP STEP DIR ; droite : VM GND 2B 2A 1A 1B VDD GND
        for k, net in ((1, "EN"), (2, "MS1"), (3, "MS2"), (5, "RST"), (6, "SLP"), (7, "STEP"), (8, "DIR")):
            connect_pad(sl, k, nets[f"{ax}_{net}"])
        for k, net in enumerate(("VM", "GND", f"{ax}_2B", f"{ax}_2A", f"{ax}_1A", f"{ax}_1B", "+5V", "GND"), 1):
            connect_pad(sr, k, nets[net])
        # GND du haut : coincé entre VM et 2B, le plan de masse n'y loge pas ses branches thermiques
        # (erreur starved_thermal) : liaison pleine au plan.
        for pad in sr.Pads():
            if pad.GetNumber() == "2":
                pad.SetLocalZoneConnection(pcbnew.ZONE_CONNECTION_FULL)

        # Ponts à souder sous le module : MS1 et MS2 vers le 5 V (pas du moteur), RST relié à SLP
        # (indispensable pour A4988 / DRV8825, à laisser OUVERT pour un TMC2209).
        for row, local, other, label in ((2, f"{ax}_MS1", "+5V", "MS1"), (3, f"{ax}_MS2", "+5V", "MS2"),
                                         (5, f"{ax}_RST", f"{ax}_SLP", "RS")):
            y = drv_y + 2.54 * (row - 1)
            jp = _fp(board, LIB_JUMPER, "SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm", f"JP_{ax}_{label}",
                     label, (xl + SPI_JUMPER_DX, y), hide_ref=True)
            connect_pad(jp, 1, nets[local])
            connect_pad(jp, 2, nets[other])
            add_track(board, xl, y, xl + SPI_JUMPER_DX - 0.65, y, 0.25, pcbnew.F_Cu, nets[local])
            add_label(board, label, xl + SPI_JUMPER_DX + 3.6, y, justify=LEFT, width_mm=0.8)

        add_rect_silk(board, cx - 8.1, drv_y - 1.7, cx + 8.1, drv_y + 19.5, width_mm=0.2)
        add_label(board, f"DRIVER {ax}", cx + 4.0, drv_y + 14.0, angle=90)
        add_label(board, "EN", cx - 9.5, drv_y)
        add_label(board, "VM", cx + 9.5, drv_y)
        add_label(board, f"DRV_{ax}", cx, drv_y + 21.0)

        cap = _fp(board, LIB_CAP_SMD, "CP_Elec_6.3x7.7", f"C_{ax}", "100uF 35V", (cx, 21.6),
                  ref_xy=(cx + 7.6, 21.6), lcsc=MES_LCSC["C_100uF"])
        connect_pad(cap, 1, nets["VM"])
        connect_pad(cap, 2, nets["GND"])

        # Rappel du EN au 5 V : moteur libre tant que le Nano n'a pas démarré
        ren = _fp(board, LIB_RES_SMD, "R_0805_2012Metric", f"R_EN_{ax}", "10k", (cx + 11.6, 32.73), rot=90,
                  ref_xy=(cx + 13.5, 32.73), ref_angle=90, lcsc=MES_LCSC["R_10k"])
        connect_pad(ren, 1, nets[f"{ax}_EN"])
        connect_pad(ren, 2, nets["+5V"])

    # Légende des ponts (entre les deux modules)
    for k, line in enumerate(("PONTS SOUS LE MODULE", "MS1/MS2 : pas", "RS : A4988, DRV8825",
                              "TMC2209 : RS ouvert")):
        add_label(board, line, 42.0, 38.2 + 1.8 * k)

    # ---------------------------------------------------------------- fins de course
    # Rappel au 5 V (10k) et filtre (100 nF) de chaque fin de course, en colonne
    fcs = ("FC_AZ_MIN", "FC_AZ_MAX", "FC_ALT_MIN", "FC_ALT_MAX")
    for k, net in enumerate(fcs):
        x = 80.25 + 5.0 * k
        r = _fp(board, LIB_RES_SMD, "R_0805_2012Metric", f"R_FC{k + 1}", "10k", (x, 19.5), rot=90,
                hide_ref=True, lcsc=MES_LCSC["R_10k"])
        connect_pad(r, 1, nets[net])
        connect_pad(r, 2, nets["+5V"])
        c = _fp(board, LIB_CAP_SMD, "C_0805_2012Metric", f"C_FC{k + 1}", "100nF", (x, 24.0), rot=90,
                hide_ref=True, lcsc=MES_LCSC["C_100nF"])
        connect_pad(c, 1, nets[net])
        connect_pad(c, 2, nets["GND"])
    add_label(board, "RAPPELS ET FILTRES FC", 87.75, 27.6)
    for ref, (a, b), x0, nom in (("J_FC_AZ", ("FC_AZ_MIN", "FC_AZ_MAX"), 87.0, "FC AZ"),
                                 ("J_FC_ALT", ("FC_ALT_MIN", "FC_ALT_MAX"), 99.0, "FC ALT")):
        # Pastilles en y = 8 : MIN en x0 - 7, MAX en x0 - 3,5, GND en x0 (comme avant)
        j = _fp_pad_at(board, LIB_TERMINAL, "TerminalBlock_Phoenix_PT-1,5-3-3.5-H_1x03_P3.50mm_Horizontal", ref,
                       nom, 1, (x0 if MES_TERM3_ROT == 180 else x0 - 7.0, 8), rot=MES_TERM3_ROT,
                       ref_xy=(x0 - 3.5, 10.2), lcsc=MES_LCSC["TERM_3"])
        _connect_along(j, [nets[a], nets[b], nets["GND"]])
        for k, name in enumerate(("GND", "MAX", "MIN")):
            add_label(board, name, x0 - 3.5 * k, 14.3, width_mm=0.8)
        add_label(board, nom, x0 - 3.5, 16.4)

    # ---------------------------------------------------------------- I2C (extension)
    i2c = _fp(board, LIB_HEADER, "PinHeader_1x04_P2.54mm_Vertical", "J_I2C", "I2C", (106.0, 33.0),
              ref_xy=(106.0, 30.6), lcsc=MES_LCSC["HEADER_4"])
    for k, net in enumerate(("GND", "+5V", "SDA", "SCL"), 1):
        connect_pad(i2c, k, nets[net])
    add_pin_labels(board, 98.6, 33.0, ("GND", "5V", "SDA", "SCL"))
    add_label(board, "I2C", 106.0, 42.9)

    # ---------------------------------------------------------------- Arduino Nano
    # Le Nano s'enfiche sur deux barrettes femelles 1 x 15 soudées par JLCPCB. L'empreinte du module
    # sert de gabarit : ses pastilles donnent la place et le signal de chaque broche, puis elle est
    # remplacée par les deux barrettes et son contour dessiné en sérigraphie.
    nano = pcbnew.FootprintLoad("/usr/share/kicad/footprints/Module.pretty", "Arduino_Nano")
    nano.SetOrientationDegrees(90)
    nano.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(MES_NANO_XY[0]), pcbnew.FromMM(MES_NANO_XY[1])))
    pad_net = {}
    for net, pads in MES_NANO_PADS.items():
        for p in (pads if isinstance(pads, tuple) else (pads,)):
            pad_net[str(p)] = nets[net]
    for n0, ref in ((1, "J_NANO1"), (16, "J_NANO2")):
        row = {q.GetNumber(): q.GetPosition() for q in nano.Pads() if n0 <= int(q.GetNumber()) < n0 + 15}
        first = row[str(n0)]
        for rot in (90, 270, 0, 180):
            s = _fp(board, LIB_SOCKET, "PinSocket_1x15_P2.54mm_Vertical", ref, "Nano", (0, 0), rot=rot,
                    hide_ref=True, lcsc=MES_LCSC["SOCKET_15"])
            s.SetPosition(first)
            pos = {(q.GetPosition().x, q.GetPosition().y) for q in s.Pads()}
            if pos == {(v.x, v.y) for v in row.values()}:
                break
            board.Remove(s)
        else:
            raise RuntimeError("barrette du Nano mal placée")
        by_pos = {(v.x, v.y): k for k, v in row.items()}
        for q in s.Pads():
            net = pad_net.get(by_pos[(q.GetPosition().x, q.GetPosition().y)])
            if net:
                q.SetNet(net)
    # Contour du module et de sa prise USB, d'après le dessin de l'empreinte
    box = nano.GetBoundingBox(False)
    add_rect_silk(board, pcbnew.ToMM(box.GetLeft()), pcbnew.ToMM(box.GetTop()),
                  pcbnew.ToMM(box.GetRight()), pcbnew.ToMM(box.GetBottom()), width_mm=0.15)
    add_label(board, "ARDUINO NANO", MES_NANO_XY[0] + 17.8, MES_NANO_XY[1] - 7.6)
    add_label(board, "USB ->", pcbnew.ToMM(box.GetRight()) - 6.0, MES_NANO_XY[1] - 7.6)

    # Mesure du 12 V moteurs : 47k / 10k -> A0 (12 V -> 2,1 V ; 5 V atteints à 28 V)
    for ref, val, xy, a, b in (("R_VS1", "47k", (84.0, 50.73), "VM", "VM_SENSE"),
                               ("R_VS2", "10k", (87.5, 50.73), "VM_SENSE", "GND")):
        r = _fp(board, LIB_RES_SMD, "R_0805_2012Metric", ref, val, xy, rot=90, ref_xy=(xy[0] - 1.9, xy[1]),
                ref_angle=90, lcsc=MES_LCSC["R_" + val])
        connect_pad(r, 1, nets[a])
        connect_pad(r, 2, nets[b])
    cvs = _fp(board, LIB_CAP_SMD, "C_0805_2012Metric", "C_VS", "100nF", (91.0, 51.25), rot=270,
              ref_xy=(91.0, 46.9), lcsc=MES_LCSC["C_100nF"])
    connect_pad(cvs, 1, nets["VM_SENSE"])
    connect_pad(cvs, 2, nets["GND"])
    add_label(board, "MESURE 12V", 87.5, 54.9)

    # Voyant ACTIF (D12) : allumé pendant un mouvement, clignote si le 12 V manque
    led = _fp(board, LIB_LED_SMD, "LED_0805_2012Metric", "D_ACT", "LED verte", (99.8, 50.5),
              ref_xy=(99.8, 46.9), lcsc=MES_LCSC["LED"])
    connect_pad(led, 1, nets["LED_K"])     # cathode
    connect_pad(led, 2, nets["LED_ACT"])   # anode
    rl = _fp(board, LIB_RES_SMD, "R_0805_2012Metric", "R_LED", "1k", (95.0, 50.73), rot=90,
             ref_xy=(93.1, 50.73), ref_angle=90, lcsc=MES_LCSC["R_1k"])
    connect_pad(rl, 1, nets["LED_K"])
    connect_pad(rl, 2, nets["GND"])
    add_label(board, "ACTIF", 99.8, 54.9)

    # ---------------------------------------------------------------- alimentation 12 V
    # Broche centrale (1) en (14,04 ; 66), fourreau (2) côté ouverture, au bord de la carte
    jack = _fp_pad_at(board, LIB_JLC, "DC-IN-TH_XDJK-0051-025", "J_12V", "12V Jack", 1, (14.04, 66.0),
                      ref_xy=(7.0, 58.6), lcsc=MES_LCSC["JACK"])
    connect_pad(jack, 1, nets["JACK_IN"])
    connect_pad(jack, 2, nets["GND"])
    connect_pad(jack, 3, nets["GND"])
    add_label(board, "<- 12V (centre +)", 3.0, 74.4, justify=LEFT)
    fuse = _fp(board, LIB_FUSE, "Fuse_1812_4532Metric", "F_IN", "2A réarmable", (24.54, 79.0),
               ref_xy=(24.54, 75.6), lcsc=MES_LCSC["F_IN"])
    connect_pad(fuse, 1, nets["JACK_IN"])
    connect_pad(fuse, 2, nets["VIN_F"])
    dio = _fp(board, LIB_DIODE_SMD, "D_SMA", "D_IN", "SS54", (38.35, 79.0), rot=180,
              ref_xy=(38.35, 75.6), lcsc=MES_LCSC["D_IN"])
    connect_pad(dio, 1, nets["VM"])        # cathode (bague) côté VM
    connect_pad(dio, 2, nets["VIN_F"])
    add_label(board, "SS54", 38.35, 82.8)
    cin = _fp(board, LIB_CAP_SMD, "CP_Elec_10x10", "C_IN", "470uF 35V", (53.5, 77.5),
              ref_xy=(53.5, 71.0), lcsc=MES_LCSC["C_470uF"])
    connect_pad(cin, 1, nets["VM"])
    connect_pad(cin, 2, nets["GND"])

    add_guide(board, ("BRANCHEMENT :", "USB du Nano -> PC", "12V moteurs : jack",
                      "Fins de course : contact -> GND"), x1=4.0, x2=36.0, y1=50.0)

    board.BuildConnectivity()
    pcb_path = os.path.join(output_dir, "mise_en_station.kicad_pcb")
    pcbnew.SaveBoard(pcb_path, board)
    with open(os.path.join(output_dir, "mise_en_station.kicad_pro"), "w") as f:
        json.dump({"meta": {"filename": "mise_en_station.kicad_pro", "version": 1},
                   "boards": ["mise_en_station.kicad_pcb"], "sheets": [],
                   "net_settings": {"meta": {"version": 4},
                                    "classes": [DEFAULT_NETCLASS, MES_POWER_NETCLASS],
                                    "netclass_patterns": [{"netclass": "Puissance", "pattern": p}
                                                          for p in MES_POWER_NET_PATTERNS]}},
                  f, indent=2)
    print(f"[OK] PCB Mise en station créé : {pcb_path}")


if __name__ == "__main__" and len(__import__("sys").argv) == 3 and __import__("sys").argv[1] == "mise_en_station":
    # Ne génère que cette carte, dans le dossier demandé (sans toucher aux cartes routées)
    create_mise_en_station_pcb(__import__("sys").argv[2])
    raise SystemExit(0)


if __name__ == "__main__":
    local_dir = "/home/jean-baptiste/GotoAndrivet_PCB"
    usb_dir = "/run/media/jean-baptiste/6E91-2E1D/perso/astronomie/gotos/goto_andrivet/pcb"

    print("--- Génération PCB Monture 36V / 4A (StepStick) ---")
    create_monture_pcb_36v(os.path.join(local_dir, "monture"))

    print("--- Génération PCB Monture drivers externes ---")
    create_monture_ext_pcb(os.path.join(local_dir, "monture_ext"))

    print("--- Génération PCB Raquette ---")
    create_raquette_pcb(os.path.join(local_dir, "raquette"))

    repo_dir = "/home/jean-baptiste/goto_andrivet/pcb"
    print("--- Synchronisation avec le dépôt local ---")
    try:
        os.makedirs(repo_dir, exist_ok=True)
        shutil.copytree(local_dir, repo_dir, dirs_exist_ok=True)
        print(f"[OK] Fichiers synchronisés avec le dépôt : {repo_dir}")
    except Exception as e:
        print(f"[ERREUR] Échec de la synchronisation dépôt : {e}")

    print("--- Copie sur la clé USB ---")
    try:
        os.makedirs(usb_dir, exist_ok=True)
        shutil.copytree(local_dir, usb_dir, dirs_exist_ok=True)
        print(f"[OK] Fichiers copiés avec succès sur la clé USB : {usb_dir}")
    except Exception as e:
        print(f"[ERREUR] Échec de la copie USB : {e}")

    print("\nTerminé avec succès !")
