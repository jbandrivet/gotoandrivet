"""Petit générateur de schémas KiCad (format 20231120, lisible par KiCad 8 à 10).

Chaque broche reçoit une étiquette locale portant le nom de son net, posée
exactement sur l'extrémité de la broche ; les broches inutilisées reçoivent un
drapeau « non connecté ». Les symboles sont copiés (et aplatis s'ils dérivent
d'un autre symbole) depuis les bibliothèques KiCad installées ou depuis la
bibliothèque du projet.
"""
import re
import uuid

import sexpdata

SYMDIR = "/usr/share/kicad/symbols"
GRID = 1.27


_NS = uuid.NAMESPACE_URL


def _uid(key=None):
    """UUID déterministe si une clé est fournie : les régénérations conservent le lien schéma/PCB."""
    return str(uuid.uuid5(_NS, key)) if key else str(uuid.uuid4())


def _block(text, start):
    """Renvoie le bloc parenthésé qui commence à text[start] == '('."""
    depth, i, in_str = 0, start, False
    while True:
        c = text[i]
        if in_str:
            if c == "\\":
                i += 2
                continue
            if c == '"':
                in_str = False
        elif c == '"':
            in_str = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        i += 1


def _children(blk):
    """Sous-blocs immédiats d'un bloc (liste de chaînes)."""
    out, i, depth, in_str = [], 1, 0, False
    start = None
    while i < len(blk) - 1:
        c = blk[i]
        if in_str:
            if c == "\\":
                i += 2
                continue
            if c == '"':
                in_str = False
        elif c == '"':
            in_str = True
        elif c == "(":
            if depth == 0:
                start = i
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                out.append(blk[start:i + 1])
        i += 1
    return out


_lib_cache = {}


def _lib_text(path):
    if path not in _lib_cache:
        _lib_cache[path] = open(path, encoding="utf-8").read()
    return _lib_cache[path]


def _raw_symbol(path, name):
    text = _lib_text(path)
    m = re.search(r'\n\t\(symbol "%s"\n' % re.escape(name), text)
    if not m:
        raise KeyError(f"symbole {name} absent de {path}")
    return _block(text, m.start() + 2)


def load_symbol(lib_id, local_lib=None):
    """Renvoie (texte aplati prêt pour lib_symbols, liste des broches)."""
    lib, name = lib_id.split(":")
    import os
    path = local_lib if (local_lib and lib == os.path.splitext(os.path.basename(local_lib))[0]) else f"{SYMDIR}/{lib}.kicad_sym"
    blk = _raw_symbol(path, name)
    m = re.search(r'\(extends "([^"]+)"\)', blk)
    if m:
        parent = m.group(1)
        pblk = _raw_symbol(path, parent)
        child_props = [c for c in _children(blk) if c.startswith("(property")]
        kept = [c for c in _children(pblk) if not c.startswith("(property")]
        kept = [c.replace(f'(symbol "{parent}_', f'(symbol "{name}_') for c in kept]
        head = [c for c in kept if not c.startswith("(symbol")]
        units = [c for c in kept if c.startswith("(symbol")]
        blk = f'(symbol "{name}"\n' + "\n".join(head + child_props + units) + "\n)"
    flat = blk.replace(f'(symbol "{name}"', f'(symbol "{lib_id}"', 1)
    return flat, _pins(flat)


def _sym(x):
    return x.value() if isinstance(x, sexpdata.Symbol) else x


def _pins(flat):
    tree = sexpdata.loads(flat)
    pins = []

    def walk(node, unit_ok, unit=0):
        for el in node:
            if not isinstance(el, list) or not el:
                continue
            head = _sym(el[0])
            if head == "symbol":
                sub = el[1]
                mm = re.match(r".*_(\d+)_(\d+)$", sub)
                ok, un = True, unit
                if mm:
                    un, style = int(mm.group(1)), int(mm.group(2))
                    ok = style in (0, 1)
                walk(el, ok, un)
            elif head == "pin" and unit_ok:
                ptype = _sym(el[1])
                at = next(e for e in el if isinstance(e, list) and _sym(e[0]) == "at")
                ln = next(e for e in el if isinstance(e, list) and _sym(e[0]) == "length")
                nm = next(e for e in el if isinstance(e, list) and _sym(e[0]) == "name")
                nb = next(e for e in el if isinstance(e, list) and _sym(e[0]) == "number")
                hidden = any((isinstance(e, sexpdata.Symbol) and e.value() == "hide") or
                             (isinstance(e, list) and _sym(e[0]) == "hide" and _sym(e[1]) == "yes")
                             for e in el)
                pins.append(dict(number=str(nb[1]), name=str(nm[1]), type=ptype,
                                 x=float(at[1]), y=float(at[2]), angle=int(float(at[3])),
                                 length=float(ln[1]), hidden=hidden, unit=unit))
    walk(tree, True)
    return pins


def _snap(v):
    return round(round(v / GRID) * GRID, 4)


class Schematic:
    def __init__(self, project, title, rev, date, comments=(), paper="A3", local_lib=None):
        self.project = project
        self.uuid = _uid(f"testeur/{project}/sheet")
        self._ntext = 0
        self.title, self.rev, self.date, self.comments = title, rev, date, comments
        self.paper = paper
        self.local_lib = local_lib
        self.libsyms = {}
        self.items = []
        self.endpoints = {}      # (x, y) -> (ref, broche, net)
        self.parts = []          # pour contrôle

    def _lib(self, lib_id):
        if lib_id not in self.libsyms:
            self.libsyms[lib_id] = load_symbol(lib_id, self.local_lib)
        return self.libsyms[lib_id]

    def text(self, s, x, y, size=2.0, bold=False):
        b = "\n\t\t\t\t(bold yes)" if bold else ""
        s = s.replace('"', "'")
        self._ntext += 1
        self.items.append(
            f'\t(text "{s}"\n\t\t(exclude_from_sim no)\n\t\t(at {x} {y} 0)\n\t\t(effects\n\t\t\t(font\n'
            f'\t\t\t\t(size {size} {size}){b}\n\t\t\t)\n\t\t\t(justify left bottom)\n\t\t)\n'
            f'\t\t(uuid "{_uid(f"testeur/{self.project}/text/{self._ntext}")}")\n\t)\n')

    def part(self, ref, lib_id, value, footprint, x, y, nets, fields=None, pwr_flag=False, in_bom=True, unit=1):
        """nets : {numéro de broche: nom de net ou None (non connecté)}."""
        flat, pins = self._lib(lib_id)
        pins = [p for p in pins if p["unit"] in (0, unit)]
        x, y = _snap(x), _snap(y)
        numbers = {p["number"] for p in pins}
        unknown = set(nets) - numbers
        if unknown:
            raise ValueError(f"{ref}: broches inconnues {sorted(unknown)} (symbole {lib_id})")
        missing = numbers - set(nets)
        if missing:
            raise ValueError(f"{ref}: broches non affectées {sorted(missing, key=str)}")
        u = _uid(f"testeur/{self.project}/sym/{ref}" + (f"/{unit}" if unit != 1 else ""))
        top = max(p["y"] for p in pins) if pins else 0
        bot = min(p["y"] for p in pins) if pins else 0
        fields = dict(fields or {})
        small = lib_id in ("Device:R", "Device:C", "Device:L", "Device:Thermistor_NTC")
        if small:   # passifs verticaux : référence et valeur à droite du corps, comme dans KiCad
            props = [("Reference", ref, x + 1.905, y - 0.635, False),
                     ("Value", value, x + 1.905, y + 1.27, False),
                     ("Footprint", footprint, x, y, True)]
        else:
            props = [("Reference", ref, x, y - top - 2.54, False),
                     ("Value", value, x, y - bot + 2.54, False),
                     ("Footprint", footprint, x, y, True)]
        for k in ("Datasheet", "Description"):
            if k not in fields:
                m = re.search(r'\(property "%s" "((?:[^"\\]|\\.)*)"' % k, flat)
                fields[k] = m.group(1) if m else ""
        props += [(k, v, x, y, True) for k, v in fields.items()]
        s = (f'\t(symbol\n\t\t(lib_id "{lib_id}")\n\t\t(at {x} {y} 0)\n\t\t(unit {unit})\n'
             f'\t\t(exclude_from_sim no)\n\t\t(in_bom {"no" if (pwr_flag or not in_bom) else "yes"})\n\t\t(on_board {"no" if pwr_flag else "yes"})\n'
             f'\t\t(dnp no)\n\t\t(uuid "{u}")\n')
        for k, v, px, py, hide in props:
            v = str(v) if k in ("Datasheet", "Description") else str(v).replace('"', "'")
            h = "\n\t\t\t(hide yes)" if hide else ""
            sz, just = (1.0, "\n\t\t\t\t(justify left)") if small and k in ("Reference", "Value") else (1.27, "")
            s += (f'\t\t(property "{k}" "{v}"\n\t\t\t(at {px} {py} 0){h}\n\t\t\t(effects\n\t\t\t\t(font\n'
                  f'\t\t\t\t\t(size {sz} {sz})\n\t\t\t\t){just}\n\t\t\t)\n\t\t)\n')
        for p in pins:
            s += f'\t\t(pin "{p["number"]}"\n\t\t\t(uuid "{_uid(f"testeur/{self.project}/pin/{ref}/{p["number"]}")}")\n\t\t)\n'
        s += (f'\t\t(instances\n\t\t\t(project "{self.project}"\n\t\t\t\t(path "/{self.uuid}"\n'
              f'\t\t\t\t\t(reference "{ref}")\n\t\t\t\t\t(unit {unit})\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n')
        self.items.append(s)
        done = {}
        for p in pins:
            ex, ey = round(x + p["x"], 4), round(y - p["y"], 4)
            net = nets[p["number"]]
            key = (ex, ey)
            if key in done:
                if done[key] != net:
                    raise ValueError(f"{ref}: broches superposées en {key} sur des nets différents")
                continue
            done[key] = net
            if key in self.endpoints:
                raise ValueError(f"{ref}.{p['number']} touche {self.endpoints[key]} en {key}")
            self.endpoints[key] = (ref, p["number"], net)
            if net is None:
                self.items.append(f'\t(no_connect\n\t\t(at {ex} {ey})\n\t\t(uuid "{_uid(f"testeur/{self.project}/nc/{ref}/{p["number"]}")}")\n\t)\n')
            else:
                ang = (p["angle"] + 180) % 360
                just = {0: "left bottom", 180: "right bottom", 90: "left bottom", 270: "right bottom"}[ang]
                self.items.append(
                    f'\t(label "{net}"\n\t\t(at {ex} {ey} {ang})\n\t\t(effects\n\t\t\t(font\n\t\t\t\t(size 1.27 1.27)\n'
                    f'\t\t\t)\n\t\t\t(justify {just})\n\t\t)\n\t\t(uuid "{_uid(f"testeur/{self.project}/lbl/{ref}/{p["number"]}")}")\n\t)\n')
        self.parts.append(dict(ref=ref, lib_id=lib_id, value=value, footprint=footprint, uuid=u,
                               nets=dict(nets), pwr_flag=pwr_flag))
        return u

    def pwr_flag(self, n, net, x, y):
        self.part(f"#FLG{n:02d}", "power:PWR_FLAG", "PWR_FLAG", "", x, y, {"1": net}, pwr_flag=True)

    def write(self, path):
        com = "".join(f'\t\t(comment {i + 1} "{c}")\n' for i, c in enumerate(self.comments))
        out = (f'(kicad_sch\n\t(version 20250114)\n\t(generator "eeschema")\n\t(generator_version "9.0")\n'
               f'\t(uuid "{self.uuid}")\n\t(paper "{self.paper}")\n\t(title_block\n\t\t(title "{self.title}")\n'
               f'\t\t(date "{self.date}")\n\t\t(rev "{self.rev}")\n{com}\t)\n\t(lib_symbols\n')
        for lib_id, (flat, _) in self.libsyms.items():
            out += "\t\t" + flat.replace("\n", "\n\t\t") + "\n"
        out += "\t)\n" + "".join(self.items)
        out += '\t(sheet_instances\n\t\t(path "/"\n\t\t\t(page "1")\n\t\t)\n\t)\n)\n'
        open(path, "w", encoding="utf-8").write(out)
