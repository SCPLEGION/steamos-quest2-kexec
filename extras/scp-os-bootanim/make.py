#!/usr/bin/env python3
"""SCP OS boot animation for the Quest (glTF binary). Uses only what the stock animations use: meshes, plain
materials, translation/rotation channels. usage: make.py out.glb [preview.png]"""
import json, math, struct, sys
import numpy as np
from fontTools.ttLib import TTFont
from fontTools.pens.recordingPen import DecomposingRecordingPen
F = '/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-%s.ttf'
Z, FPS, T = -13.0, 30, 20.0
AWAY = (0.0, 0.0, 40.0)            # behind the viewer = hidden

def contours(font, ch):
    gs = font.getGlyphSet(); pen = DecomposingRecordingPen(gs); gs[font.getBestCmap()[ord(ch)]].draw(pen)
    out, cur = [], []
    for op, a in pen.value:
        if op == 'moveTo': cur = [a[0]]
        elif op == 'lineTo': cur.append(a[0])
        elif op == 'qCurveTo':
            pts = list(a)
            if pts[-1] is None: raise SystemExit('contour without on-curve point')
            for i, c in enumerate(pts[:-1]):
                e = pts[-1] if i == len(pts) - 2 else ((c[0] + pts[i+1][0]) / 2, (c[1] + pts[i+1][1]) / 2)
                s = cur[-1]
                for k in range(1, 7):
                    t = k / 6; cur.append(tuple((1-t)**2*s[j] + 2*t*(1-t)*c[j] + t*t*e[j] for j in (0, 1)))
        elif op in ('closePath', 'endPath'): out.append(cur); cur = []
        else: raise SystemExit(op)
    return out

class Mesh:
    def __init__(s): s.p, s.n, s.i = [], [], []
    def quad(s, a, b, c, d, n):
        k = len(s.p); s.p += [a, b, c, d]; s.n += [n]*4; s.i += [k, k+1, k+2, k, k+2, k+3]
    def rect(s, x0, y0, x1, y1, z=0.0): s.quad((x0,y0,z), (x1,y0,z), (x1,y1,z), (x0,y1,z), (0,0,1))
    def shape(s, cs, depth):
        """Front face by horizontal slabs (even-odd, so holes just work); sides and back when depth > 0."""
        E = [(c[i], c[(i+1) % len(c)]) for c in cs for i in range(len(c))]
        ys = sorted({round(p[1], 6) for c in cs for p in c}); h = depth / 2
        for y0, y1 in zip(ys, ys[1:]):
            m = (y0 + y1) / 2; L = []
            for a, b in E:
                if min(a[1], b[1]) < m < max(a[1], b[1]):
                    f = lambda y: a[0] + (b[0]-a[0]) * (y-a[1]) / (b[1]-a[1]); L.append((f(m), f(y0), f(y1)))
            L.sort(); assert len(L) % 2 == 0
            for l, r in zip(L[::2], L[1::2]):
                s.quad((l[1],y0,h), (r[1],y0,h), (r[2],y1,h), (l[2],y1,h), (0,0,1))
                if depth: s.quad((r[1],y0,-h), (l[1],y0,-h), (l[2],y1,-h), (r[2],y1,-h), (0,0,-1))
        if depth:
            for a, b in E:
                dx, dy = b[0]-a[0], b[1]-a[1]; q = math.hypot(dx, dy)
                if q > 1e-9: s.quad((a[0],a[1],h), (b[0],b[1],h), (b[0],b[1],-h), (a[0],a[1],-h), (-dy/q, dx/q, 0))

def glyph(style, ch, size, depth, m=None, ox=0.0):
    f = TTFont(F % style); k = size / f['head'].unitsPerEm; adv = f['hmtx'][f.getBestCmap()[ord(ch)]][0] * k
    m = m or Mesh()
    if ch != ' ': m.shape([[((x*k) - adv/2 + ox, y*k - 0.365*size) for x, y in c] for c in contours(f, ch)], depth)
    return m, adv

ease = lambda u: 1 - (1 - min(max(u, 0), 1))**3
qy = lambda a: (0.0, math.sin(a/2), 0.0, math.cos(a/2))
sway = lambda t: math.radians(7) * math.sin(2*math.pi*(t-3)/8.5) * ease((t-3)/2) * ease((T-t)/2)
nodes = []                                   # name, mesh, colour, pose(t) -> (translation, rotation) or fixed translation
G, W, DIM, GRID = '4ADE80', 'E4E4E7', '8A8A94', '17412A'

LY, S = 0.55, 1.15
word = '[SCP] OS'; adv = glyph('Bold', 'S', S, 0)[1]; GAP = 0.45     # the space is narrower than a letter
slot = lambda i: (i - (1-GAP if i > 5 else 0) - (len(word)-2+GAP)/2) * adv
for i, ch in enumerate(word):
    if ch == ' ': continue
    x = slot(i)
    def pose(t, i=i, ch=ch, x=x):
        a = sway(t)
        if ch in '[]':                       # brackets open from the middle of "SCP"
            mid = slot(2); near = mid + (-0.5 if ch == '[' else 0.5)*adv
            r, px = 0.0, near + (x - near) * ease((t-0.5)/0.9)
        else:                                # letters turn in one after another
            t0 = 1.0 + 0.22*(i-1) if i < 5 else 2.0 + 0.22*(i-6)
            if t < t0: return AWAY, qy(0)
            r, px = -math.pi/2 * (1 - ease((t-t0)/0.8)), x
        return (px*math.cos(a), LY, Z - px*math.sin(a)), qy(a + r)
    nodes.append((ch, glyph('Bold', ch, S, 0.16)[0], G if i < 5 else W, pose))

BW, BY = 7.3*adv, -0.62                          # running bar: no percentage, the headset does not report any
m = Mesh(); m.rect(-BW/2, -0.018, BW/2, 0.018); nodes.append(('track', m, '1F5A38', (0, BY, Z)))
m = Mesh(); m.rect(-0.35, -0.03, 0.35, 0.03)
nodes.append(('runner', m, G, lambda t: (AWAY if t < 2.6 else (-(BW/2-0.35)*math.cos(2*math.pi*(t-2.6)/3.48), BY, Z+0.02), qy(0))))
m, x = Mesh(), 0.0
for ch in '> INICJALIZACJA OŚRODKA': x += glyph('Regular', ch, 0.27, 0, m, x)[1]
a = glyph('Regular', 'S', 0.27, 0)[1]; x0 = -BW/2 + a/2
nodes.append(('line', m, DIM, lambda t: (AWAY if t < 2.6 else (x0, BY-0.34, Z), qy(0))))
m = Mesh(); m.rect(-a/2, -0.14, a/2, 0.14)
nodes.append(('cursor', m, G, lambda t, x=x: (AWAY if t < 2.6 or int((t-2.6)*2) % 2 else (x0+x+0.06, BY-0.34, Z), qy(0))))

m = Mesh(); N = 14                           # grid: a wall behind the logo and a floor running towards the viewer
for k in range(-N, N+1): m.rect(k*1.5-0.02, -4, k*1.5+0.02, 9.5, -22)
for k in range(10): m.rect(-N*1.5, -4+k*1.5-0.02, N*1.5, -4+k*1.5+0.02, -22)
for k in range(-N, N+1): m.quad((k*1.5-0.02,-4,-3), (k*1.5+0.02,-4,-3), (k*1.5+0.02,-4,-22), (k*1.5-0.02,-4,-22), (0,1,0))
for k in range(1, 13): z = -22+k*1.5; m.quad((-N*1.5,-4,z+0.02), (N*1.5,-4,z+0.02), (N*1.5,-4,z-0.02), (-N*1.5,-4,z-0.02), (0,1,0))
nodes.append(('grid', m, GRID, (0, 0, 0)))

def glb(path):
    B, V, A = bytearray(), [], []
    def acc(arr, typ, comp, target=None, mm=False):
        while len(B) % 4: B.append(0)
        v = {'buffer': 0, 'byteOffset': len(B), 'byteLength': arr.nbytes}
        if target: v['target'] = target
        V.append(v); B.extend(arr.tobytes()); d = {'bufferView': len(V)-1, 'componentType': comp, 'count': len(arr), 'type': typ}
        if mm: d['min'], d['max'] = np.atleast_1d(arr.min(0)).tolist(), np.atleast_1d(arr.max(0)).tolist()
        A.append(d); return len(A)-1
    f32 = lambda x: np.array(x, '<f4')
    J = {'asset': {'version': '2.0', 'generator': 'SCP OS bootanim'}, 'scene': 0, 'scenes': [{'name': 'Scene', 'nodes': []}],
         'nodes': [], 'meshes': [], 'materials': [], 'animations': [{'name': 'Boot', 'channels': [], 'samplers': []}]}
    mats = {}; ts = np.arange(int(T*FPS)+1) / FPS; tin = acc(f32(ts), 'SCALAR', 5126, mm=True); an = J['animations'][0]
    for name, m, col, pose in nodes:
        if col not in mats:
            lin = [((c/255+0.055)/1.055)**2.4 if c > 10 else c/255/12.92 for c in bytes.fromhex(col)]
            mats[col] = len(mats); J['materials'].append({'name': col, 'doubleSided': True, 'emissiveFactor': [c*0.6 for c in lin],
                'pbrMetallicRoughness': {'baseColorFactor': lin+[1], 'metallicFactor': 0, 'roughnessFactor': 0.5}})
        assert len(m.p) < 65536
        J['meshes'].append({'name': name, 'primitives': [{'attributes': {'POSITION': acc(f32(m.p), 'VEC3', 5126, 34962, True),
            'NORMAL': acc(f32(m.n), 'VEC3', 5126, 34962), 'TEXCOORD_0': acc(f32(np.zeros((len(m.p), 2))), 'VEC2', 5126, 34962)},
            'indices': acc(np.array(m.i, '<u2'), 'SCALAR', 5123, 34963), 'material': mats[col]}]})
        n = len(J['nodes']); J['scenes'][0]['nodes'].append(n); node = {'mesh': n, 'name': name}; J['nodes'].append(node)
        if callable(pose):
            P = [pose(t) for t in ts]; node['translation'], node['rotation'] = map(list, P[-1])
            for path_, k, typ in (('translation', 0, 'VEC3'), ('rotation', 1, 'VEC4')):
                v = f32([p[k] for p in P])
                if k and np.ptp(v, 0).max() == 0: continue
                an['samplers'].append({'input': tin, 'interpolation': 'LINEAR', 'output': acc(v, typ, 5126)})
                an['channels'].append({'sampler': len(an['samplers'])-1, 'target': {'node': n, 'path': path_}})
        else: node['translation'] = list(pose)
    while len(B) % 4: B.append(0)
    J['accessors'], J['bufferViews'], J['buffers'] = A, V, [{'byteLength': len(B)}]
    j = json.dumps(J, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
    open(path, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28+len(j)+len(B)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(B), b'BIN\0') + B)
glb(sys.argv[1])
