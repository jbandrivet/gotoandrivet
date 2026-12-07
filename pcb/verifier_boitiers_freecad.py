# Contrôle des boîtiers GotoAndrivet (monture drivers externes + raquette) face aux cartes ACTUELLES.
# Ne pas lancer seul : verifier_boitiers.sh prépare le dossier de travail (CSG, STEP des cartes, positions)
# puis lance ce script avec freecad.cmd. Rapport : verif_rapport.txt ; assemblages : assemblage_*.FCStd ;
# STEP pour l'usinage : boitier_*_alu.step (pièces dans leur sens d'usinage).
import FreeCAD as App, Part, importCSG, json, math, os
W = os.environ.get('GOTO_BOITIERS_TRAVAIL', os.path.expanduser('~/snap/freecad/common/goto_boitiers'))
DEPOT = os.environ.get('GOTO_DEPOT_PCB', os.path.expanduser('~/goto_andrivet/pcb'))
# gabarits (fiches, écrous de presse-étoupes, Teensy, écran, boutons) repris des assemblages du dépôt
OLD = {'monture_ext': W + '/gabarits_monture_ext.FCStd', 'raquette': W + '/gabarits_raquette.FCStd'}
EMP = json.load(open(W + '/empreintes.json'))
out = open(W + '/verif_rapport.txt', 'w')
def log(*a):
    s = ' '.join(str(x) for x in a); print(s); out.write(s + '\n'); out.flush()

def csg(path):
    n = 'csg%d' % (abs(hash(path)) % 100000)
    d = App.newDocument(n)
    importCSG.insert(path, n)
    d.recompute()
    tops = [o for o in d.Objects if not o.InList and hasattr(o, 'Shape') and not o.Shape.isNull()]
    sh = tops[0].Shape.copy() if len(tops) == 1 else Part.makeCompound([o.Shape for o in tops])
    App.closeDocument(n)
    return sh

def nom(c, bb):
    cx, cy = (bb.XMin + bb.XMax) / 2, (bb.YMin + bb.YMax) / 2
    best = min(EMP[c], key=lambda e: (e[1] - cx) ** 2 + (e[2] - cy) ** 2)
    # le plus proche dont l'origine est DANS la boîte englobante, sinon le plus proche du centre
    dedans = [e for e in EMP[c] if bb.XMin - 0.5 <= e[1] <= bb.XMax + 0.5 and bb.YMin - 0.5 <= e[2] <= bb.YMax + 0.5]
    if dedans:
        best = min(dedans, key=lambda e: (e[1] - cx) ** 2 + (e[2] - cy) ** 2)
    return best[0]

PATTES_MAX = 2.0   # pattes des pièces traversantes coupées à 2 mm sous la carte (à demander à JLCPCB)

def pieces_pcb(c, off):
    s = Part.Shape(); s.read(W + '/%s.step' % c)
    s.translate(App.Vector(*off))
    sous = Part.makeBox(1000, 1000, 100, App.Vector(-500, -500, off[2] - PATTES_MAX - 100))
    L = []
    for so in s.Solids:
        bb = so.BoundBox
        if 1.45 < bb.ZMax - bb.ZMin < 1.65 and bb.XLength > 100:
            L.append(('CARTE', so)); continue
        if bb.ZMin < off[2] - PATTES_MAX:
            so = so.cut(sous)
            if so.isNull() or so.Volume < 1e-6: continue
        L.append((nom(c, bb), so))
    return L

def anciens(c):
    d = App.openDocument(OLD[c]); n = d.Name
    G = []
    for g in ('Gabarits', 'Boutons'):
        o = d.getObject(g)
        if o:
            for x in o.Group: G.append((x.Label, x.Shape.copy()))
    # Teensy et ses broches mâles, pris dans l'ancien PCB_3D (même place sur les nouvelles cartes)
    for o in d.Objects:
        if o.TypeId == 'App::Part' and (o.Label in ('Teensy_4.1_Assembly',) or o.Label.startswith('PinHeader_1x24')):
            sh = Part.getShape(o, '', needSubElement=False, transform=False)
            sh.Placement = o.getGlobalPlacement().multiply(sh.Placement)
            G.append(('Teensy+broches:' + o.Label, sh))
    App.closeDocument(n)
    return G

def vol(a, b):
    try:
        if not a.BoundBox.intersect(b.BoundBox): return 0.0
        return a.common(b).Volume
    except Exception as e:
        return -1

def controle(c, base, dessus, off, h_dessus):
    log('\n=================', c, '=================')
    P = pieces_pcb(c, off)
    G = anciens(c)
    log('pièces de la carte :', len(P), '(pattes coupées à %.1f mm sous la carte)' % PATTES_MAX, '  gabarits repris :', len(G))
    carte = [s for n, s in P if n == 'CARTE'][0]
    log('carte : X %.1f..%.1f  Y %.1f..%.1f  Z %.2f..%.2f' % (carte.BoundBox.XMin, carte.BoundBox.XMax, carte.BoundBox.YMin, carte.BoundBox.YMax, carte.BoundBox.ZMin, carte.BoundBox.ZMax))
    zmax = max(s.BoundBox.ZMax for n, s in P)
    haut = max(P, key=lambda p: p[1].BoundBox.ZMax)
    log('pièce la plus haute : %s, Z %.2f ; dessous du couvercle au-dessus : Z %.2f' % (haut[0], zmax, h_dessus))
    log('-- 1. base / couvercle : %.3f mm3' % vol(base, dessus))
    log('-- 2. boîtier contre pièces de la carte (mm3, > 0,001)')
    nb = 0
    for n, s in P:
        for bn, b in (('base', base), ('couvercle', dessus)):
            v = vol(b, s)
            if abs(v) > 0.001: log('   COLLISION %s / %s : %.3f' % (bn, n, v)); nb += 1
    log('   -> %d collision(s)' % nb)
    log('-- 3. boîtier contre gabarits (fiches, écrous, Teensy, écran, boutons)')
    nb = 0
    for n, s in G:
        for bn, b in (('base', base), ('couvercle', dessus)):
            v = vol(b, s)
            if abs(v) > 0.001: log('   COLLISION %s / %s : %.3f' % (bn, n, v)); nb += 1
    log('   -> %d collision(s)' % nb)
    log('-- 4. gabarits contre pièces de la carte')
    nb = 0
    for gn, g in G:
        for n, s in P:
            if gn.startswith('Teensy') and n in ('J_TEENSY1', 'J_TEENSY2'): continue   # broches dans les supports : voulu
            v = vol(g, s)
            if abs(v) > 0.001: log('   COLLISION %s / %s : %.3f' % (gn, n, v)); nb += 1
    log('   -> %d collision(s)' % nb)
    log('-- 5. montage : la carte descend-elle d\'en haut jusqu\'à sa place ?')
    bb = carte.BoundBox
    # contour réel de la carte (échancrures comprises) : face du dessous, sans ses trous, extrudée vers le haut
    dessous = [f for f in carte.Faces if abs(f.CenterOfMass.z - bb.ZMin) < 1e-3 and f.Area > 1000][0]
    prisme = Part.Face(dessous.OuterWire).extrude(App.Vector(0, 0, 200))
    prisme.translate(App.Vector(0, 0, 0.001))
    log('   contour de la carte : %d arêtes, aire %.1f mm2' % (len(dessous.OuterWire.Edges), Part.Face(dessous.OuterWire).Area))
    v = vol(base, prisme)
    log('   matière de la base au-dessus de l\'emprise de la carte : %.3f mm3' % v)
    if v > 0.001:
        com = base.common(prisme)
        for so in com.Solids:
            b2 = so.BoundBox
            log('   BLOQUE : X %.1f..%.1f Y %.1f..%.1f Z %.1f..%.1f (%.2f mm3)' % (b2.XMin, b2.XMax, b2.YMin, b2.YMax, b2.ZMin, b2.ZMax, so.Volume))
    # assemblage pour contrôle visuel
    d = App.newDocument('A_' + c)
    for n, s in (('Base', base), ('Dessus', dessus)):
        o = d.addObject('Part::Feature', n); o.Shape = s
    grp = d.addObject('App::DocumentObjectGroup', 'Carte')
    for i, (n, s) in enumerate(P):
        o = d.addObject('Part::Feature', 'P%d' % i); o.Label = n; o.Shape = s; grp.addObject(o)
    grp2 = d.addObject('App::DocumentObjectGroup', 'Gabarits')
    for i, (n, s) in enumerate(G):
        o = d.addObject('Part::Feature', 'G%d' % i); o.Label = n; o.Shape = s; grp2.addObject(o)
    d.saveAs(W + '/assemblage_%s.FCStd' % c)
    App.closeDocument(d.Name)

# ---------------- monture drivers externes ----------------
b = csg(W + '/mext_base.csg')
l = csg(W + '/mext_couv.csg')
outer_w = 150 + 3 + 44 + 5      # 202
l.Placement = App.Placement(App.Vector(outer_w, 0, 35 + 2.5), App.Rotation(App.Vector(0, 1, 0), 180)).multiply(l.Placement)
log('base monture_ext :', b.isValid(), 'vol %.0f' % b.Volume, ' couvercle :', l.isValid(), 'vol %.0f' % l.Volume)
controle('monture_ext', b, l, (26, 114, 7.5), 35.0)

# ---------------- raquette ----------------
b = csg(W + '/raq_base.csg')
f = csg(W + '/raq_face.csg')
base_h = 9.1 + 15 + 12 + 0.4 - 1.0   # 35.5
f.translate(App.Vector(0, 0, base_h))
log('base raquette :', b.isValid(), 'vol %.0f' % b.Volume, ' face :', f.isValid(), 'vol %.0f' % f.Volume)
controle('raquette', b, f, (4, 154, 7.5), base_h + 1.0)

# ---------------- STEP pour l'usinage (pièces dans leur sens de fabrication) ----------------
trous = {}
for f, nom in [('mext_base', 'boitier_monture_ext_base_alu'), ('mext_couv', 'boitier_monture_ext_couvercle_alu'),
               ('raq_base', 'boitier_raquette_base_alu'), ('raq_face', 'boitier_raquette_face_avant_alu')]:
    s = csg('%s/%s.csg' % (W, f)).removeSplitter()
    types = {}
    for fa in s.Faces: types[fa.Surface.__class__.__name__] = types.get(fa.Surface.__class__.__name__, 0) + 1
    bb = s.BoundBox
    log('STEP %s : valide %s, %d solide, %.1f x %.1f x %.1f mm, faces %s' % (nom, s.isValid(), len(s.Solids), bb.XLength, bb.YLength, bb.ZLength, types))
    s.exportStep('%s/%s.step' % (W, nom))
    if nom.endswith('base_alu'):   # trous de 2,5 à tarauder M3 : relevés pour les plans de taraudage
        L = []
        for fa in s.Faces:
            if fa.Surface.__class__.__name__ == 'Cylinder' and abs(fa.Surface.Radius - 1.25) < 1e-3:
                c = fa.Surface.Center; b2 = fa.BoundBox
                L.append([round(c.x, 2), round(c.y, 2), round(b2.ZMin, 2), round(b2.ZMax, 2)])
        trous[nom] = {'trous': sorted(L), 'dim': [bb.XLength, bb.YLength, bb.ZLength]}
        log('   %d trous M3 à tarauder' % len(L))
import json
open(W + '/trous.json', 'w').write(json.dumps(trous))
out.close()
