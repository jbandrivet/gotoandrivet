"""Schéma de la carte monture « drivers intégrés 8 A » : 4 voies TMC5160A + 8 transistors, Teensy 4.1.
Mêmes broches Teensy que la carte monture : le firmware teensy_monture convient sans changement.
Usage : python3 scripts/generer_schema.py
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kicad_sch_gen import Schematic  # noqa: E402

PROJ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = "monture_8a"
AXES = ("AZ", "ALT", "DEROT", "FOCUS")
R3, C3 = "Resistor_SMD:R_0603_1608Metric", "Capacitor_SMD:C_0603_1608Metric"
C1210 = "Capacitor_SMD:C_1210_3225Metric"
LR = {"10": "C22859", "47": "C23182", "2.2": "C22939", "10k": "C25804", "1k": "C21190"}
LC = {"100nF": "C14663", "470nF": "C1623", "4.7uF": "C19666", "2.2nF": "C1604", "100nF 100V": "C113803",
      "22nF 100V": "C313105", "1nF 100V": "C106247"}
FET = "Package_TO_SOT_SMD:TDSON-8-1"


def build():
    s = Schematic(NAME, "GotoAndrivet - carte monture, drivers integres 8 A", "1.0", "2026-12-31",
                  comments=("4 voies TMC5160A-TA (SPI1 + STEP/DIR) ; AZ et ALT 25 mohm (8 A), DEROT et FOCUS 75 mohm (3 A)",
                            "Alimentation 24 a 48 V continu (52 V maxi), fusible 10 A, inversion protegee",
                            "Memes broches Teensy 4.1 que la carte monture",
                            "Toutes les pieces au catalogue JLCPCB/LCSC (champ LCSC)"), paper="A0")

    def R(ref, val, a, b, x, y):
        s.part(ref, "Device:R", val, R3, x, y, {"1": a, "2": b}, fields={"LCSC": LR[val]})

    def C(ref, val, a, b, x, y):
        s.part(ref, "Device:C", val, C3, x, y, {"1": a, "2": b}, fields={"LCSC": LC[val]})

    def Q(ref, g, d, sc, x, y, val="BSC070N10NS5", lcsc="C534364"):
        s.part(ref, "Transistor_FET:" + val, val, FET, x, y, {"1": sc, "2": sc, "3": sc, "4": g, "5": d},
               fields={"LCSC": lcsc, "MPN": val, "Datasheet": "", "Description": "MOSFET N, TDSON-8 5x6"})

    for k, ax in enumerate(AXES, 1):
        X, Y = 20 + 285 * (k - 1), 25
        big = k <= 2
        s.text(f"VOIE {ax} - {'8 A' if big else '3 A'} par phase", X, Y, 3, True)
        n = lambda t: f"{ax}_{t}"
        # puce
        s.part(f"U{k}", "Driver_Motor:TMC5160A-TA", "TMC5160A-TA-T", "Package_QFP:TQFP-48-1EP_7x7mm_P0.5mm_EP5x5mm",
               X + 60, Y + 75,
               {"1": n("HB1"), "2": n("CB1"), "3": n("12V"), "4": "VM", "5": n("5V"), "6": "GND",
                "7": n("SRAL"), "8": n("SRAH"), "9": n("SRBH"), "10": n("SRBL"), "11": "GND", "12": "GND",
                "13": f"SPI_CS_{ax}", "14": "SPI_SCK", "15": "SPI_MOSI", "16": "SPI_MISO", "17": n("STEP"),
                "18": n("DIR"), "19": "GND", "20": "+3V3", "21": "+3V3", "22": "+3V3", "23": "GND", "24": "GND",
                "25": None, "26": None, "27": None, "28": n("EN"), "29": n("VCC"), "30": "GND",
                "31": n("CPO"), "32": n("CPI"), "33": "VM", "34": n("VCP"), "35": n("CA2"), "36": n("HA2"),
                "37": n("2B"), "38": n("LA2"), "39": n("LA1"), "40": n("2A"), "41": n("HA1"), "42": n("CA1"),
                "43": n("CB2"), "44": n("HB2"), "45": n("1A"), "46": n("LB2"), "47": n("LB1"), "48": n("1B"),
                "49": "GND"}, fields={"LCSC": "C516354"})
        # demi-ponts, de gauche à droite sur la carte : B1 (1B), B2 (1A), A1 (2A), A2 (2B)
        for i, (hb, out, br) in enumerate((("B1", "1B", "B"), ("B2", "1A", "B"), ("A1", "2A", "A"), ("A2", "2B", "A"))):
            x = X + 125 + 38 * i
            Q(f"Q{k}{1 + 2 * i}", n("GH" + hb), "VM", n(out), x, Y + 30)
            Q(f"Q{k}{2 + 2 * i}", n("GL" + hb), n(out), n("S" + br), x, Y + 70)
            R(f"R{k}0{1 + 2 * i}", "10", n("GH" + hb), n("H" + hb), x - 14, Y + 30)
            R(f"R{k}0{2 + 2 * i}", "10", n("GL" + hb), n("L" + hb), x - 14, Y + 70)
            C(f"C{k}0{1 + i}", "470nF", n("C" + hb), n(out), x + 14, Y + 30)
            C(f"C{k}0{5 + i}", "1nF 100V", n(out), "GND", x + 14, Y + 70)
            s.part(f"R{k}1{1 + i}", "Device:R", "0.05 3W" if big else "0.15 3W", "Resistor_SMD:R_2512_6332Metric",
                   x, Y + 105, {"1": "GND", "2": n("S" + br)},
                   fields={"LCSC": "C459687" if big else "C46961761", "Spec": "1 %, 2 en parallele par phase"})
            for j in (0, 1):
                s.part(f"C{k}{1 + j}{1 + i}", "Device:C", "2.2uF 100V", C1210, x + 8 * j - 4, Y + 135,
                       {"1": "VM", "2": "GND"}, fields={"LCSC": "C153036"})
        # filtres de mesure
        for i, (br) in enumerate("AB"):
            x = X + 125 + 40 * i
            R(f"R{k}2{1 + 2 * i}", "47", n("S" + br), n(f"SR{br}H"), x, Y + 165)
            R(f"R{k}2{2 + 2 * i}", "47", "GND", n(f"SR{br}L"), x + 12, Y + 165)
            C(f"C{k}3{1 + i}", "2.2nF", n(f"SR{br}H"), n(f"SR{br}L"), x + 24, Y + 165)
        # alimentations de la puce
        for i, (val, a, b) in enumerate((("100nF 100V", "VM", "GND"), ("4.7uF", n("12V"), "GND"), ("4.7uF", n("12V"), "GND"),
                                         ("4.7uF", n("5V"), "GND"), ("470nF", n("VCC"), "GND"), ("100nF", "+3V3", "GND"),
                                         ("100nF 100V", "VM", "GND"), ("100nF", n("VCP"), "VM"), ("22nF 100V", n("CPO"), n("CPI")))):
            C(f"C{k}4{1 + i}", val, a, b, X + 10 + 11 * i, Y + 165)
        R(f"R{k}31", "2.2", n("5V"), n("VCC"), X + 10, Y + 195)
        R(f"R{k}32", "10k", "+3V3", n("EN"), X + 22, Y + 195)
        R(f"R{k}33", "10k", "+3V3", f"SPI_CS_{ax}", X + 34, Y + 195)
        s.part(f"C{k}51", "Device:C_Polarized", "470uF 63V", "Capacitor_THT:CP_Radial_D13.0mm_P5.00mm",
                   X + 50, Y + 195, {"1": "VM", "2": "GND"}, fields={"LCSC": "C47344187"})
        s.part(f"J{k}", "Connector:Screw_Terminal_01x04", f"MOTEUR {ax}", "JLC:CONN-TH_4P-P5.08_DIBO_DB128V-5.08",
               X + 95, Y + 195, {"1": n("2B"), "2": n("2A"), "3": n("1A"), "4": n("1B")}, fields={"LCSC": "C2915641"})
        s.pwr_flag(10 + k, n("VCC"), X + 130, Y + 195)

    # ---------------- entrée
    Y = 290
    s.text("ENTREE 24 a 48 V", 20, Y, 3, True)
    s.part("J5", "Connector:Screw_Terminal_01x04", "ALIM 24-48V", "JLC:CONN-TH_4P-P5.08_DIBO_DB128V-5.08", 40, Y + 30,
           {"1": "PWR_IN", "2": "PWR_IN", "3": "GND", "4": "GND"}, fields={"LCSC": "C2915641"})
    s.part("F1", "Device:Fuse", "10A 125V", "JLC:F2410", 65, Y + 30, {"1": "PWR_IN", "2": "VFUS"},
           fields={"LCSC": "C136391", "MPN": "JFC2410-2100TS"})
    s.part("D1", "Device:D_Zener", "SMCJ48A", "Diode_SMD:D_SMC", 85, Y + 30, {"1": "VM", "2": "GND"},
           fields={"LCSC": "C19077611"})
    Q("Q50", "GREV", "VM", "VFUS", 115, Y + 30, "BSC040N10NS5", "C534334")
    s.part("U5", "Power_Management:LM74700", "LM74700QDBVRQ1", "Package_TO_SOT_SMD:SOT-23-6", 150, Y + 30,
           {"1": "VCAP", "2": "GND", "3": "VFUS", "4": "VM", "5": "GREV", "6": "VFUS"}, fields={"LCSC": "C2941042"})
    C("C501", "100nF", "VCAP", "VFUS", 175, Y + 30)
    C("C502", "100nF 100V", "VFUS", "GND", 185, Y + 30)
    for j in range(3):
        s.part(f"C{504 + j}", "Device:C_Polarized", "470uF 63V", "Capacitor_THT:CP_Radial_D13.0mm_P5.00mm",
               130 + 14 * j, Y + 60, {"1": "VM", "2": "GND"}, fields={"LCSC": "C47344187"})
    s.pwr_flag(1, "GND", 200, Y + 30)
    s.pwr_flag(2, "VM", 210, Y + 30)
    s.pwr_flag(3, "VFUS", 220, Y + 30)

    # ---------------- 5 V
    s.text("5 V (Teensy, raquette, GPS)", 260, Y, 3, True)
    s.part("U6", "Regulator_Switching:LM2596S-5", "LM2596HVS-5.0", "Package_TO_SOT_SMD:TO-263-5_TabPin3", 300, Y + 30,
           {"1": "VM", "2": "SW", "3": "GND", "4": "+5V", "5": "GND"}, fields={"LCSC": "C347445", "Description": "", "Datasheet": ""})
    for j in (0, 1):
        s.part(f"C51{j}", "Device:C", "10uF 100V", C1210, 265 + 10 * j, Y + 30, {"1": "VM", "2": "GND"},
               fields={"LCSC": "C5156756"})
    s.part("D2", "Device:D_Schottky", "SS510B", "Diode_SMD:D_SMB", 325, Y + 30, {"1": "SW", "2": "GND"}, fields={"LCSC": "C7420368"})
    s.part("L1", "Device:L", "33uH 3.8A", "JLC:IND-SMD_L12.0-W12.0_CDRH125L125NP-470MC", 345, Y + 30, {"1": "SW", "2": "+5V"},
           fields={"LCSC": "C2983067"})
    s.part("C512", "Device:C_Polarized", "220uF 25V", "Capacitor_THT:CP_Radial_D8.0mm_P3.50mm", 360, Y + 30,
           {"1": "+5V", "2": "GND"}, fields={"LCSC": "C160162"})
    C("C513", "100nF", "+5V", "GND", 375, Y + 30)
    s.pwr_flag(4, "+5V", 388, Y + 30)

    # ---------------- Teensy
    s.text("TEENSY 4.1 (sur 2 barrettes)", 440, Y, 3, True)
    t1 = {str(i): None for i in range(1, 25)}
    t1.update({"1": "GND", "4": "AZ_STEP", "5": "AZ_DIR", "6": "AZ_EN", "7": "ALT_STEP", "8": "ALT_DIR", "9": "ALT_EN",
               "10": "DEROT_STEP", "11": "DEROT_DIR", "12": "DEROT_EN", "13": "FOCUS_STEP", "14": "FOCUS_DIR",
               "16": "PC_RX", "17": "PC_TX", "18": "SPI_MOSI", "19": "SPI_SCK"})
    t2 = {str(i): None for i in range(1, 25)}
    t2.update({"5": "SPI_CS_FOCUS", "6": "SPI_CS_DEROT", "7": "SPI_MISO", "8": "SPI_CS_ALT", "9": "SPI_CS_AZ",
               "12": "RAQUETTE_TX", "13": "RAQUETTE_RX", "14": "GPS_RX", "15": "GPS_TX", "18": "BUZZER", "19": "FOCUS_EN",
               "22": "+3V3", "23": "GND", "24": "+5V"})
    for ref, t, x in (("J6", t1, 470), ("J7", t2, 520)):
        s.part(ref, "Connector:Conn_01x24_Socket", "Teensy 4.1", "Connector_PinSocket_2.54mm:PinSocket_1x24_P2.54mm_Vertical",
               x, Y + 45, t, fields={"LCSC": "C2883741"})
    C("C503", "100nF", "+3V3", "GND", 562, Y + 30)
    s.pwr_flag(5, "+3V3", 575, Y + 30)
    s.text("CONNECTEURS ET BUZZER", 620, Y, 3, True)
    for ref, val, x, nets in (("J8", "RAQUETTE", 640, ("GND", "+5V", "RAQUETTE_RX", "RAQUETTE_TX")),
                              ("J9", "GPS", 670, ("GPS_RX", "GPS_TX", "+5V", "GND")),
                              ("J10", "PC SERIAL 3V3", 700, ("GND", "+5V", "PC_RX", "PC_TX"))):
        s.part(ref, "Connector:Conn_01x04_Pin", val, "Connector_PinHeader_2.54mm:PinHeader_1x04_P2.54mm_Vertical", x, Y + 30,
               {str(i + 1): v for i, v in enumerate(nets)}, fields={"LCSC": "C492403"})
    s.part("BZ1", "Device:Buzzer", "Buzzer 5V 42R", "JLC:BUZ-TH_BD12.0-P6.50-D0.8", 740, Y + 30, {"1": "BUZ_A", "2": "BUZ_C"},
           fields={"LCSC": "C2687681"})
    s.part("D3", "Device:D", "1N4148W", "Diode_SMD:D_SOD-123", 760, Y + 30, {"1": "BUZ_A", "2": "BUZ_C"}, fields={"LCSC": "C81598"})
    s.part("R502", "Device:R", "68", "Resistor_SMD:R_1206_3216Metric", 775, Y + 30, {"1": "+5V", "2": "BUZ_A"}, fields={"LCSC": "C17976"})
    s.part("Q51", "Transistor_BJT:MMBT2222A", "MMBT2222A", "Package_TO_SOT_SMD:SOT-23", 795, Y + 30,
           {"1": "BUZ_B", "2": "GND", "3": "BUZ_C"}, fields={"LCSC": "C8512"})
    R("R503", "1k", "BUZZER", "BUZ_B", 815, Y + 30)
    R("R504", "10k", "BUZ_B", "GND", 827, Y + 30)
    for i in range(6):
        s.part(f"H{i + 1}", "Mechanical:MountingHole", "M3", "MountingHole:MountingHole_3.2mm_M3", 870 + 12 * i, Y + 30, {}, in_bom=False)
    return s


if __name__ == "__main__":
    sch = build()
    path = os.path.join(PROJ, NAME + ".kicad_sch")
    sch.write(path)
    print("schéma écrit -", len(sch.parts), "éléments")
