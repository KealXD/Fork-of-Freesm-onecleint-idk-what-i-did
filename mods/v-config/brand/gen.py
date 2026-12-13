# V Config brand SVGs: the BRTHRHD V (solid right arm, hatched left arm) and a geometric "CONFIG" wordmark.
import sys
def vmark(x, y, h, color, hatch_color=None):
    """The BRTHRHD V (traced from the launcher's v-mark.png): solid right arm and base, hatched left arm."""
    X0, Y0, SW, SH = 13.0, 12.0, 447.0, 554.0  # bounds of the mark in v-mark.png pixels
    s = h / SH
    w = SW * s
    P = lambda px, py: f"{x + (px - X0) * s:.2f},{y + (py - Y0) * s:.2f}"
    hc = hatch_color or color
    out = [f'<polygon fill="{color}" points="{P(323,12)} {P(460,12)} {P(320,566)} {P(156,566)} {P(108,380)} {P(229,380)}"/>']
    for x0 in (13, 30.5, 49, 67, 85, 103.5, 120.5, 138.5):
        out.append(f'<polygon fill="{hc}" points="{P(x0,12)} {P(x0+3.6,12)} {P(x0+3.6+96,380)} {P(x0+96,380)}"/>')
    return "".join(out), w

def letters(word, x, y, h, color, t):
    """Geometric capitals from bars: height h, stroke t."""
    out = []
    lw = h * 0.78
    gap = h * 0.26
    R = lambda a, b, c, d: out.append(f'<rect fill="{color}" x="{a:.2f}" y="{b:.2f}" width="{c:.2f}" height="{d:.2f}"/>')
    for ch in word:
        if ch == "C":
            R(x, y, lw, t); R(x, y, t, h); R(x, y + h - t, lw, t)
        elif ch == "O":
            R(x, y, lw, t); R(x, y, t, h); R(x, y + h - t, lw, t); R(x + lw - t, y, t, h)
        elif ch == "N":
            R(x, y, t, h); R(x + lw - t, y, t, h)
            out.append(f'<polygon fill="{color}" points="{x:.2f},{y:.2f} {x+t*1.4:.2f},{y:.2f} {x+lw:.2f},{y+h:.2f} {x+lw-t*1.4:.2f},{y+h:.2f}"/>')
        elif ch == "F":
            R(x, y, t, h); R(x, y, lw, t); R(x, y + (h - t) / 2, lw * 0.75, t)
        elif ch == "I":
            R(x + (lw - t) / 2, y, t, h)
        elif ch == "G":
            R(x, y, lw, t); R(x, y, t, h); R(x, y + h - t, lw, t)
            R(x + lw - t, y + (h - t) / 2, t, (h + t) / 2); R(x + lw / 2, y + (h - t) / 2, lw / 2, t)
        x += (t if ch == "I" and False else lw) + gap
    return "".join(out), x

def wordmark(mark_color, text_color, text_color2, W=167, H=19, with_mark=True):
    parts = []
    x = 0.0
    if with_mark:
        m, w = vmark(0, 0, H, mark_color)
        parts.append(m); x = w + H * 0.45
    t1, x = letters("CONFIG", x, 0, H, text_color, H * 0.17)
    parts.append(t1)
    return f'<svg width="{W}" height="{H}" viewBox="0 0 {W} {H}" fill="none" xmlns="http://www.w3.org/2000/svg">' + "".join(parts) + "</svg>\n"

def icon(color="white"):
    m, w = vmark((152 - 136 * 447 / 554) / 2, 0, 136, color)
    return f'<svg width="152" height="136" viewBox="0 0 152 136" fill="none" xmlns="http://www.w3.org/2000/svg">{m}</svg>\n'

files = {
    "oneconfig-icon.svg": icon(),
    "oneconfig.svg": wordmark("white", "#8B7CF6", None),
    "oneconfig-white.svg": wordmark("#FFFFFF", "#FFFFFF", None),
    "oneconfig-light.svg": wordmark("#1B1530", "#5B3FD6", None),
    "oneconfig-mc.svg": wordmark("#8B7CF6", "#8B7CF6", None, W=163),
    "oneconfig-mc-light.svg": wordmark("#5B3FD6", "#5B3FD6", None, W=163),
}
for n, s in files.items():
    open(n, "w").write(s)
print("wrote", ", ".join(files))
