import io, re, sys
from PIL import Image

import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))).replace(os.sep, "/") + "/"
im = Image.open(ROOT + "docs/img/placa-verso-recorte.jpg").crop((0, 0, 1140, 900))
im.save(ROOT + "docs/img/placa-verso-topo.jpg", quality=90)

S = 16.73
BX, BY = 350, 1150


def mx(mm):
    return round(BX + mm * S, 1)


def my(mm):
    return round(BY + (53.34 - mm) * S, 1)


o = []
add = o.append

YEL, GRY, BLU, PUR, GRN, RED = "#e0aa00", "#8a948e", "#2f7fe0", "#9b5de5", "#2e9b57", "#d5352f"

add('''<svg viewBox="0 0 2900 2290" role="img" aria-label="Esquema completo: Arduino Mega com todos os pinos, foto real do verso da placa XDL mestre, conector da placa de trás e receptor, com cada fio desenhado">
<style>
.k-pcb{fill:#0d7f8c;stroke:#075a64;stroke-width:3}
.k-hdr{fill:#17191b;stroke:#000;stroke-width:1}
.k-hole{fill:#050505;stroke:#6d7377;stroke-width:2}
.k-silk{font-family:var(--mono);font-size:19px;fill:#eafcff}
.k-silkb{font-family:var(--body);font-size:44px;font-weight:700;fill:#eafcff;letter-spacing:2px}
.k-metal{fill:#c5cbce;stroke:#7d8589;stroke-width:2}
.k-chip{fill:#1a1c1e;stroke:#000;stroke-width:2}
.k-dark{fill:#22262a;stroke:#000;stroke-width:2}
.k-w{fill:none;stroke-width:9;stroke-linecap:round;stroke-linejoin:round}
.k-tag{fill:#ffffff;stroke:#1c2420;stroke-width:2}
.k-tagt{font-family:var(--body);font-size:25px;font-weight:600;fill:#14201a}
.k-h{font-family:var(--body);font-size:34px;font-weight:700;fill:var(--fg)}
.k-s{font-family:var(--body);font-size:25px;fill:var(--muted)}
.k-in{font-family:var(--body);font-size:25px;font-weight:600;fill:#f3fff7}
.k-rear{fill:#1d4f91;stroke:#11305a;stroke-width:3}
.k-rx{fill:#2b2f33;stroke:#000;stroke-width:3}
</style>''')


def tag(x, y, w, text, h=42, color=None):
    stroke = f' style="stroke:{color};stroke-width:4"' if color else ""
    add(f'<rect class="k-tag" x="{x}" y="{y}" width="{w}" height="{h}" rx="7"{stroke}/>'
        f'<text class="k-tagt" x="{x + w / 2}" y="{y + h / 2 + 9}" text-anchor="middle">{text}</text>')


def wire(points, color, dash=False):
    d = "M" + " L".join(f"{x} {y}" for x, y in points)
    extra = ' stroke-dasharray="20 14"' if dash else ""
    add(f'<path class="k-w" d="{d}" stroke="{color}"{extra}/>')


# ------------------------------------------------------------ XDL photo
PX, PY, PS = 130, 70, 0.95
add(f'<text class="k-h" x="{PX}" y="44">Placa XDL mestre, verso (foto real)</text>')
add(f'<image href="img/placa-verso-topo.jpg" x="{PX}" y="{PY}" width="{1140 * PS}" height="{900 * PS}"/>')
pad_x = PX + 244 * PS
pads = {4: PY + 466 * PS, 3: PY + 515 * PS, 2: PY + 564 * PS, 1: PY + 613 * PS}

# ------------------------------------------------------------ Mega board
outline = [(0, 0), (96.5, 0), (99.06, 2.54), (99.06, 14), (101.6, 16.5), (101.6, 49), (99.06, 51.5), (99.06, 53.34), (0, 53.34)]
add('<polygon class="k-pcb" points="' + " ".join(f"{mx(a)},{my(b)}" for a, b in outline) + '"/>')
for a, b in ((14, 2.5), (15.3, 50.7), (96.5, 2.5), (66, 7.6), (66, 35.5)):
    add(f'<circle cx="{mx(a)}" cy="{my(b)}" r="26" fill="#eef3f1" stroke="#c9a64a" stroke-width="7"/>')


def box(cls, x0, y0, x1, y1, rx=4, extra=""):
    add(f'<rect class="{cls}" x="{mx(x0)}" y="{my(y1)}" width="{round((x1 - x0) * S, 1)}" height="{round((y1 - y0) * S, 1)}" rx="{rx}"{extra}/>')


# USB-B, power jack, regulator, capacitors
box("k-metal", -6.5, 32, 9.5, 44, 6)
add(f'<text class="k-s" x="{mx(1.5)}" y="{my(38) + 8}" text-anchor="middle" style="fill:#3a4246;font-weight:600">USB</text>')
box("k-dark", -2, 3.5, 11.5, 12.5, 6)
add(f'<text class="k-silk" x="{mx(4.7)}" y="{my(8) + 6}" text-anchor="middle">7-12 V</text>')
for a, b in ((15, 19), (15, 27)):
    add(f'<circle class="k-metal" cx="{mx(a)}" cy="{my(b)}" r="50"/><path d="M{mx(a) - 50} {my(b)} A50 50 0 0 1 {mx(a) + 50} {my(b)} Z" fill="#30363a"/>')
box("k-chip", 23, 13, 29, 20)
# USB chip, crystal, reset, LEDs
cx, cy = mx(27), my(38.5)
add(f'<rect class="k-chip" x="{cx - 40}" y="{cy - 40}" width="80" height="80" transform="rotate(45 {cx} {cy})"/>')
box("k-metal", 33, 37, 42, 41, 30)
box("k-metal", 4.5, 46, 10.5, 52, 5)
add(f'<circle cx="{mx(7.5)}" cy="{my(49)}" r="28" fill="#b3261e" stroke="#5c0f0b" stroke-width="2"/>')
add(f'<text class="k-silk" x="{mx(4.5)}" y="{my(44.2)}" style="font-size:16px">RESET</text>')
for i, (name, col) in enumerate((("L", "#ffb000"), ("TX", "#ffb000"), ("RX", "#ffb000"), ("ON", "#35d07f"))):
    lx = 45 + i * 4.2
    box("", lx, 37.2, lx + 2.4, 38.6, 2, f' fill="{col}" stroke="#333"')
    add(f'<text class="k-silk" x="{mx(lx + 1.2)}" y="{my(34.6)}" text-anchor="middle" style="font-size:16px">{name}</text>')
# main chip, its crystal, ICSP
box("k-chip", 55, 15, 71, 31, 3)
for i in range(12):
    t = 56.2 + i * 1.25
    for (a0, b0, a1, b1) in ((t, 31, t + 0.6, 32.2), (t, 13.8, t + 0.6, 15), (71, t - 40.2, 72.2, t - 39.6), (53.8, t - 40.2, 55, t - 39.6)):
        box("", a0, b0, a1, b1, 0, ' fill="#c5cbce"')
add(f'<text class="k-silk" x="{mx(63)}" y="{my(24)}" text-anchor="middle" style="fill:#aeb6ba">ATmega</text>')
add(f'<text class="k-silk" x="{mx(63)}" y="{my(21)}" text-anchor="middle" style="fill:#aeb6ba">2560</text>')
add(f'<circle cx="{mx(69.6)}" cy="{my(29.6)}" r="7" fill="#555"/>')
box("k-metal", 75, 18, 79, 28, 30)
box("k-hdr", 81.5, 20.5, 86.6, 28.2, 3)
for a in (82.8, 85.3):
    for b in (21.8, 24.35, 26.9):
        add(f'<circle class="k-hole" cx="{mx(a)}" cy="{my(b)}" r="9"/>')
add(f'<text class="k-silk" x="{mx(84)}" y="{my(30)}" text-anchor="middle" style="font-size:16px">ICSP</text>')
add(f'<text class="k-silkb" x="{mx(34)}" y="{my(27.5)}">ARDUINO</text>')
add(f'<text class="k-silkb" x="{mx(34)}" y="{my(23)}" style="font-size:36px;font-weight:500">MEGA 2560</text>')

used = {}   # name -> (x, y, color)


def header_h(x0, labels, y, top, marks):
    n = len(labels)
    box("k-hdr", x0 - 1.27, y - 1.27, x0 + (n - 1) * 2.54 + 1.27, y + 1.27, 3)
    for i, lab in enumerate(labels):
        X, Y = mx(x0 + i * 2.54), my(y)
        key = (lab, top)
        col = marks.get(lab)
        add(f'<circle class="k-hole" cx="{X}" cy="{Y}" r="10"/>')
        if col and key not in used_keys:
            used_keys.add(key)
            used[marks_name.get((lab, top, len(used_keys)), lab + ("t" if top else "b"))] = (X, Y, col)
            add(f'<circle cx="{X}" cy="{Y}" r="17" fill="none" stroke="{col}" stroke-width="6"/>')
        weight = ' style="font-weight:700;font-size:21px"' if col else ""
        if not lab:
            continue
        if top:
            add(f'<text class="k-silk"{weight} transform="translate({X + 7} {Y + 28}) rotate(90)">{lab}</text>')
        else:
            add(f'<text class="k-silk"{weight} transform="translate({X + 7} {Y - 28}) rotate(-90)">{lab}</text>')


used_keys = set()
marks_name = {}
header_h(18.796, ["SCL", "SDA", "AREF", "GND", "13", "12", "11", "10", "9", "8"], 50.8, True, {"GND": GRY})
header_h(45.72, ["7", "6", "5", "4", "3", "2", "1", "0"], 50.8, True, {})
header_h(68.58, ["14 TX3", "15 RX3", "16 TX2", "17 RX2", "18 TX1", "19 RX1", "20 SDA", "21 SCL"], 50.8, True,
         {"14 TX3": YEL, "16 TX2": BLU, "17 RX2": PUR, "19 RX1": GRN})
header_h(27.94, ["", "IOREF", "RESET", "3.3V", "5V", "GND", "GND ", "VIN"], 2.54, False, {"GND ": GRY})
header_h(50.8, ["A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7"], 2.54, False, {})
header_h(73.66, ["A8", "A9", "A10", "A11", "A12", "A13", "A14", "A15"], 2.54, False, {})
# double header 22..53
box("k-hdr", 93.98 - 1.27, 7.62 - 1.27, 96.52 + 1.27, 50.8 + 1.27, 3)
rows = ["5V"] + [str(n) for n in range(22, 53, 2)] + ["GND"]
for r, lab in enumerate(rows):
    Y = my(50.8 - 2.54 * r)
    XL, XR = mx(93.98), mx(96.52)
    add(f'<circle class="k-hole" cx="{XL}" cy="{Y}" r="10"/><circle class="k-hole" cx="{XR}" cy="{Y}" r="10"/>')
    left = lab if not lab.isdigit() else f"{lab}/{int(lab) + 1}"
    bold = ' style="font-weight:700;font-size:21px"' if not lab.isdigit() else ' style="font-size:17px"'
    add(f'<text class="k-silk"{bold} x="{XL - 22}" y="{Y + 6}" text-anchor="end">{left}</text>')
dh5 = (mx(96.52), my(50.8))
dhg = (mx(96.52), my(7.62))
add(f'<circle cx="{dh5[0]}" cy="{dh5[1]}" r="17" fill="none" stroke="{RED}" stroke-width="6"/>')
add(f'<circle cx="{dhg[0]}" cy="{dhg[1]}" r="17" fill="none" stroke="{GRY}" stroke-width="6"/>')

p14 = (mx(68.58), my(50.8))
p16 = (mx(68.58 + 5.08), my(50.8))
p17 = (mx(68.58 + 7.62), my(50.8))
p19 = (mx(68.58 + 12.7), my(50.8))
gtop = (mx(18.796 + 7.62), my(50.8))
gbot = (mx(27.94 + 6 * 2.54), my(2.54))

# ------------------------------------------------------------ rear board connector
RX0, RY0 = 1800, 150
add(f'<text class="k-h" x="{RX0}" y="52">Placa de trás SXT_V33 (mestre)</text>')
add(f'<rect class="k-rear" x="{RX0}" y="{RY0}" width="760" height="620" rx="12"/>')
add(f'<rect class="k-hdr" x="{RX0 + 14}" y="{RY0 + 40}" width="56" height="540" rx="6"/>')
add(f'<text class="k-in" x="{RX0 + 100}" y="{RY0 + 46}" style="fill:#cfe2ff;font-weight:500">conector preto de 6 furos (遥控)</text>')
holes = {}
names = {6: ("GND", "← Mega GND", GRY), 5: ("PB7", "← Mega 16 (comando)", BLU), 4: ("PB6", "→ Mega 17 (opcional)", PUR),
         3: ("PB5", "não ligar", None), 2: ("PB4", "não ligar", None), 1: ("3V3", "não ligar", None)}
for i, n in enumerate((6, 5, 4, 3, 2, 1)):
    hy = RY0 + 100 + i * 86
    hx = RX0 + 42
    holes[n] = (hx, hy)
    nm, what, col = names[n]
    add(f'<circle class="k-hole" cx="{hx}" cy="{hy}" r="13"/>')
    if col:
        add(f'<circle cx="{hx}" cy="{hy}" r="21" fill="none" stroke="{col}" stroke-width="6"/>')
    op = "" if col else ' style="fill:#9db6d8;font-weight:500"'
    add(f'<text class="k-in"{op} x="{RX0 + 100}" y="{hy + 9}">{n}º furo · {nm} · {what}</text>')
add(f'<text class="k-s" x="{RX0 + 100}" y="{RY0 + 596}" style="fill:#cfe2ff">Já está ligada assim e funcionando.</text>')

# ------------------------------------------------------------ receiver
QX, QY = 2250, 950
add(f'<text class="k-h" x="{QX}" y="{QY - 26}">Receptor FlySky</text>')
add(f'<path d="M{QX + 520} {QY + 30} C{QX + 600} {QY - 60} {QX + 560} {QY - 150} {QX + 630} {QY - 230}" fill="none" stroke="#555" stroke-width="7" stroke-linecap="round"/>')
add(f'<path d="M{QX + 470} {QY + 30} C{QX + 500} {QY - 80} {QX + 440} {QY - 150} {QX + 480} {QY - 250}" fill="none" stroke="#555" stroke-width="7" stroke-linecap="round"/>')
add(f'<rect class="k-rx" x="{QX}" y="{QY}" width="560" height="400" rx="16"/>')
add(f'<rect class="k-hdr" x="{QX + 10}" y="{QY + 20}" width="56" height="240" rx="6"/>')
add(f'<text class="k-in" x="{QX + 90}" y="{QY + 300}" style="fill:#8fe0a8">porta i-BUS SERVO</text>')
add(f'<text class="k-s" x="{QX + 90}" y="{QY + 336}" style="fill:#b9c2c7">(não é canal numerado)</text>')
rxp = {}
for i, (nm, what, col) in enumerate((("S", "→ Mega 19", GRN), ("+", "← Mega 5V", RED), ("−", "← Mega GND", GRY))):
    hy = QY + 60 + i * 80
    rxp[nm] = (QX + 38, hy)
    add(f'<circle class="k-hole" cx="{QX + 38}" cy="{hy}" r="13"/><circle cx="{QX + 38}" cy="{hy}" r="21" fill="none" stroke="{col}" stroke-width="6"/>')
    add(f'<text class="k-in" x="{QX + 90}" y="{hy + 9}">{nm} · {what}</text>')

# ------------------------------------------------------------ wires
wire([p14, (p14[0], 1040), (90, 1040), (90, pads[2]), (pad_x, pads[2])], YEL)
wire([gtop, (gtop[0], 1092), (46, 1092), (46, pads[4]), (pad_x, pads[4])], GRY)
wire([p16, (p16[0], holes[5][1]), holes[5]], BLU)
wire([p17, (p17[0], holes[4][1]), holes[4]], PUR, dash=True)
wire([p19, (p19[0], rxp["S"][1]), rxp["S"]], GRN)
wire([dh5, (dh5[0], rxp["+"][1]), rxp["+"]], RED)
wire([dhg, (2150, dhg[1]), (2150, rxp["−"][1]), rxp["−"]], GRY)
wire([gbot, (gbot[0], 2120), (2850, 2120), (2850, 96), (1730, 96), (1730, holes[6][1]), holes[6]], GRY)

# pads on the photo, drawn over the wires
for n, y in pads.items():
    if n in (2, 4):
        add(f'<circle cx="{pad_x}" cy="{y}" r="15" fill="{YEL if n == 2 else GRY}" stroke="#111" stroke-width="3"/>')
    else:
        add(f'<circle cx="{pad_x}" cy="{y}" r="17" fill="none" stroke="{RED}" stroke-width="5" stroke-dasharray="7 5"/>')
tx = pad_x + 60
tag(tx, pads[4] - 100, 640, "conector 通信: 4 ilhas de solda", 44)
tag(tx, pads[4] - 21, 640, "4ª ilha · GND · solda o fio do Mega GND", 42, GRY)
tag(tx, pads[3] - 21, 640, "3ª ilha · não ligar", 42)
tag(tx, pads[2] - 21, 640, "2ª ilha · comando · solda o fio do Mega 14", 42, YEL)
tag(tx, pads[1] - 21, 640, "1ª ilha (quadrada) · 12 a 15 V · NÃO LIGAR", 42, RED)
for n, y in pads.items():
    add(f'<path d="M{pad_x + 18} {y} L{tx} {y}" stroke="#111" stroke-width="3"/>')
tag(PX + 215, PY + 790, 850, "O cabo da placa auxiliar encaixa neste conector pela frente", 44)

# wire callouts
tag(330, 1019, 520, "Mega 14 → 2ª ilha · fio direto", 42, YEL)
tag(140, 1071, 440, "Mega GND → 4ª ilha", 42, GRY)
tag(1250, 2099, 520, "Mega GND → 6º furo da placa de trás", 42, GRY)
add(f'<text class="k-s" x="{mx(-7.6)}" y="{my(38.8)}" text-anchor="end">cabo USB do</text><text class="k-s" x="{mx(-7.6)}" y="{my(36.8)}" text-anchor="end">computador</text>')
add('''<g transform="translate(60 2200)">
<text class="k-s" x="0" y="0" style="font-weight:600;fill:var(--fg)">Fios novos (a soldar):</text>
<path class="k-w" d="M300 -9 L380 -9" stroke="#e0aa00"/><text class="k-s" x="395" y="0">comando</text>
<path class="k-w" d="M540 -9 L620 -9" stroke="#8a948e"/><text class="k-s" x="635" y="0">GND</text>
<text class="k-s" x="0" y="48" style="font-weight:600;fill:var(--fg)">Já ligados:</text>
<path class="k-w" d="M300 39 L380 39" stroke="#2f7fe0"/><text class="k-s" x="395" y="48">16</text>
<path class="k-w" d="M460 39 L540 39" stroke="#9b5de5" stroke-dasharray="20 14"/><text class="k-s" x="555" y="48">17</text>
<path class="k-w" d="M620 39 L700 39" stroke="#2e9b57"/><text class="k-s" x="715" y="48">19</text>
<path class="k-w" d="M780 39 L860 39" stroke="#d5352f"/><text class="k-s" x="875" y="48">5 V</text>
</g>''')
add("</svg>")
svg = "\n".join(o)

p = ROOT + "docs/ligacao.html"
t = io.open(p, encoding="utf-8").read()
START, END = "<!--esquema-->", "<!--/esquema-->"
block = f'{START}<figure class="xwide">{svg}<figcaption>O Arduino Mega com todos os pinos, a foto real do verso da placa XDL mestre, o conector da placa de trás e o receptor. Só os fios amarelo e cinza que vão para a foto são novos.</figcaption></figure>{END}'
if START in t:
    t = t[:t.index(START)] + block + t[t.index(END) + len(END):]
else:
    anchor = '  <figure class="wide"><svg viewBox="0 0 2060 1960"'
    assert t.count(anchor) == 1
    t = t.replace(anchor, "  " + block + "\n" + anchor)
if ".xwide{" not in t:
    t = t.replace("</style>\n</head>", ".xwide{width:min(1760px,97vw);margin-left:50%;transform:translateX(-50%)}\n.xwide svg{width:100%;height:auto;display:block}\n</style>\n</head>", 1)
    assert ".xwide{" in t
io.open(p, "w", encoding="utf-8", newline="\n").write(t)
print("ok", len(svg))
