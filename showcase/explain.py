"""Draws the picture that explains path signals: python3 showcase/explain.py OUT.png (needs Inkscape)."""
import math, subprocess, sys
from pathlib import Path
CREAM, RED, INK, GREEN, ORANGE = "#f3ead7", "#8e1b14", "#262320", "#1f9d3a", "#e8791c"
F = 'font-family="DejaVu Sans" font-weight="bold"'
def bez(p, n=80): return [tuple((1-t)**3*p[0][i] + 3*(1-t)**2*t*p[1][i] + 3*(1-t)*t*t*p[2][i] + t**3*p[3][i] for i in (0, 1)) for t in (k / n for k in range(n + 1))]
def dense(pts, step=2):
    out = [pts[0]]
    for a, b in zip(pts, pts[1:]):
        d = math.dist(a, b); m = max(1, int(d / step)); out += [(a[0] + (b[0]-a[0])*k/m, a[1] + (b[1]-a[1])*k/m) for k in range(1, m + 1)]
    return out
def side(pts, o):
    r = []
    for i, p in enumerate(pts):
        a, b = pts[max(0, i-1)], pts[min(len(pts)-1, i+1)]; d = math.dist(a, b) or 1
        r.append((p[0] - (b[1]-a[1])/d*o, p[1] + (b[0]-a[0])/d*o))
    return r
def line(pts, w, c, extra=""): return f'<polyline points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in pts)}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linejoin="round" {extra}/>'
def part(pts, a, b):
    s = 0; r = []
    for p, q in zip(pts, pts[1:]):
        if a <= s <= b: r.append(p)
        s += math.dist(p, q)
    return r
def arrow(p, ang, c, s=30): return f'<path d="M{s},0 L{-s*.6},{-s*.8} L{-s*.6},{s*.8} Z" fill="{c}" stroke="{CREAM}" stroke-width="4" transform="translate({p[0]},{p[1]}) rotate({ang})"/>'
def train(pts, start, c, cars=3):  # start = distance of the front, the cars follow behind it
    o = ""
    for k in range(cars):
        seg = part(pts, start - 62*(k+1) + 6, start - 62*k)
        o += line(seg, 36, INK) + line(seg[2:-2], 28, c) + line(seg[8:-8], 9, CREAM, 'opacity=".75"')
    return o
def signal(x, y, go):
    r, g = ("#4a1512", "#38e05a") if go else ("#ff3b2f", "#123d1b")
    return f'<g transform="translate({x},{y})"><rect x="-4" y="0" width="8" height="42" fill="{INK}"/><rect x="-21" y="-78" width="42" height="80" rx="13" fill="{INK}" stroke="{CREAM}" stroke-width="3"/><circle cy="-56" r="14" fill="{r}"/><circle cy="-21" r="14" fill="{g}"/></g>'
def text(x, y, s, size, c=INK, a="middle"): return f'<text x="{x}" y="{y}" {F} font-size="{size}" fill="{c}" text-anchor="{a}">{s}</text>'
UP, LOW = dense([(900, 230), (0, 230)]), dense([(0, 296), (900, 296)])
OUT = dense([(0, 296), (270, 296)] + bez([(270, 296), (420, 296), (530, 370), (545, 640)]))
BACK = dense([(635, 640)] + bez([(635, 640), (615, 350), (490, 230), (290, 230)]) + [(0, 230)])
def panel(x, path):
    c = GREEN if path else "#c22a1e"
    o = f'<g transform="translate({x},150)"><clipPath id="c{x}"><rect width="900" height="730" rx="14"/></clipPath><g clip-path="url(#c{x})"><rect width="900" height="730" fill="#b9ae8c"/><g transform="translate(0,90)">'
    tracks = (OUT, BACK, UP, LOW)
    for t in tracks: o += line(t, 46, "#8d8471")
    for t in tracks: o += line(t, 34, "#4b3a2c", 'stroke-dasharray="7 9"')
    for t in tracks: o += line(side(t, 10), 5, "#d9dcdf") + line(side(t, -10), 5, "#d9dcdf")
    if not path: # the block: every track between the signals
        o += '<g opacity=".5">'
        for t in ([(700, 230), (160, 230)], [(160, 296), (700, 296)], part(OUT, 270, 900), part(BACK, 0, 640)): o += line(t, 46, "#d3261a")
        o += "</g>"
    o += line(part(OUT, 420, 2000), 20, ORANGE, 'opacity=".9"') + arrow((545, 600), 88, ORANGE)
    o += train(OUT, 520, ORANGE)
    if path: o += line([(700, 230), (70, 230)], 20, GREEN, 'stroke-dasharray="30 14"') + arrow((60, 230), 180, GREEN)
    else: o += f'<g transform="translate(700,230)" stroke="{CREAM}" stroke-width="24" stroke-linecap="round"><path d="M-46,-22 L-2,22 M-2,-22 L-46,22"/><path d="M-46,-22 L-2,22 M-2,-22 L-46,22" stroke="#c22a1e" stroke-width="14"/></g>'
    o += train(dense([(900, 230), (730, 230)]) if path else dense([(1000, 230), (730, 230)]), 170 if path else 270, "#2f6fc4", 3)
    o += signal(725, 163, path) + signal(160, 372, False) + signal(700, 560, False)
    o += text(40, 455, "Orange train is", 30, INK, "start") + text(40, 493, "already in the junction", 30, INK, "start")
    if path: o += text(40, 85, "The two paths do not touch,", 32, "#0f5e20", "start") + text(40, 126, "so blue gets its own path", 32, "#0f5e20", "start")
    else: o += text(40, 85, "The whole junction is one block,", 32, "#8a1710", "start") + text(40, 126, "so blue has to wait", 32, "#8a1710", "start")
    o += f'</g><rect width="900" height="90" fill="{c}"/>' + text(450, 62, "PATH SIGNAL: BLUE GOES" if path else "BLOCK SIGNAL: BLUE WAITS", 44, CREAM)
    return o + f'</g><rect width="900" height="730" rx="14" fill="none" stroke="{INK}" stroke-width="5"/></g>'
svg = f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1920 1080"><rect width="1920" height="1080" fill="{CREAM}"/><rect width="1920" height="120" fill="{RED}"/>
{text(960, 82, "WHY PATH SIGNALS? SAME JUNCTION, SAME TRAINS", 54, CREAM)}{panel(40, False)}{panel(980, True)}
{text(960, 945, "A block signal asks: is the junction empty?   A path signal asks: is MY path free?", 37)}
{text(960, 1003, "If the paths do touch, the second train waits at its signal until its path is free.", 32, "#5a5048")}
{text(960, 1052, "Path Signals (OpenTTD style) for Workers &amp; Resources: Soviet Republic", 24, RED)}</svg>'''
out = Path(sys.argv[1]); s = out.with_suffix(".svg"); s.write_text(svg)
subprocess.run(["inkscape", str(s), "-o", str(out), "-w", "1920"], check=True, capture_output=True); s.unlink()
