"""Reads the positions of all parts from the KiCad layout, so the simulator draws the real board.
python3 -I simulator/tools/board_from_kicad.py <file.kicad_pcb> simulator/board_layout.json"""
import json, math, re, sys
def parse(t):
    stack, cur = [], []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"|([()])|([^\s()]+)', t):
        s, p, a = m.groups()
        if p == '(': stack.append(cur); cur = []
        elif p == ')': d = cur; cur = stack.pop(); cur.append(d)
        else: cur.append(s if s is not None else a)
    return cur[0]
tree = parse(open(sys.argv[1], encoding='utf-8').read())
kids = lambda n, k: [x for x in n if isinstance(x, list) and x and x[0] == k]
xy = lambda n: (float(n[1]), float(n[2]))
edge = [p for k in ('gr_line', 'gr_arc', 'gr_rect') for g in kids(tree, k) if kids(g, 'layer') and kids(g, 'layer')[0][1] == 'Edge.Cuts' for q in ('start', 'end') for p in [xy(kids(g, q)[0])]]
x0, y0 = min(p[0] for p in edge), min(p[1] for p in edge)
out = {'w': round(max(p[0] for p in edge) - x0, 1), 'h': round(max(p[1] for p in edge) - y0, 1), 'parts': []}
for f in kids(tree, 'footprint'):
    at = kids(f, 'at')[0]; fx, fy = xy(at); rot = float(at[3]) if len(at) > 3 else 0
    prop = {p[1]: p[2] for p in kids(f, 'property')}
    for t in kids(f, 'fp_text'): prop.setdefault({'reference': 'Reference', 'value': 'Value'}.get(t[1], t[1]), t[2])
    pts = {'body': [], 'pad': []}
    for k in ('fp_line', 'fp_rect', 'fp_poly', 'fp_circle'):
        for g in kids(f, k):
            layer = kids(g, 'layer')[0][1] if kids(g, 'layer') else ''
            if not re.search('CrtYd|Fab|SilkS', layer): continue
            for q in ('start', 'end'):
                if kids(g, q): pts['body'].append(xy(kids(g, q)[0]))
            for q in kids(g, 'pts'): pts['body'] += [xy(p) for p in kids(q, 'xy')]
    pads = []
    r = math.radians(rot); turn = lambda p: (fx - x0 + p[0] * math.cos(r) + p[1] * math.sin(r), fy - y0 - p[0] * math.sin(r) + p[1] * math.cos(r))
    for p in kids(f, 'pad'):
        a = kids(p, 'at')[0]; s = kids(p, 'size')[0]; c = xy(a); w, h = float(s[1]), float(s[2]); own = (float(a[3]) if len(a) > 3 else 0) - rot
        if round(own / 90) % 2: w, h = h, w
        pts['pad'] += [(c[0] - w / 2, c[1] - h / 2), (c[0] + w / 2, c[1] + h / 2)]
        n = kids(p, 'net'); px, py = turn(c); pads.append([p[1], round(px, 1), round(py, 1), n[0][-1] if n else ''])
    box = pts['body'] or pts['pad']
    if not box: continue
    c = [turn(p) for p in [(min(q[0] for q in box), min(q[1] for q in box)), (max(q[0] for q in box), max(q[1] for q in box))]]
    xs, ys = sorted(p[0] for p in c), sorted(p[1] for p in c)
    o = {'ref': prop.get('Reference', ''), 'val': prop.get('Value', ''), 'x': round(xs[0], 1), 'y': round(ys[0], 1), 'w': round(xs[1] - xs[0], 1), 'h': round(ys[1] - ys[0], 1), 'back': kids(f, 'layer')[0][1].startswith('B')}
    if re.match(r'^(X|J|JP|U1$|SW)', o['ref']): o['pads'] = pads
    out['parts'].append(o)
json.dump(out, open(sys.argv[2], 'w'), separators=(',', ':'))
print(out['w'], out['h'], len(out['parts']), 'parts')
