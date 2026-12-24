#!/usr/bin/env python3
"""Draw the course circuit from the pin table, so the picture cannot disagree with it."""
import pathlib
here = pathlib.Path(__file__).parent; p = here / "circuit.svg"; s = (here / "circuit.base.svg").read_text()
F = 'font-family="IBM Plex Sans,sans-serif"'
def pin(n): return (186 if n % 2 else 216, 132 + (n - 1) // 2 * 35)
used = {1: "3V3", 3: "SDA", 5: "SCL", 9: "GND", 11: "17", 13: "27", 14: "GND", 15: "22", 16: "23"}
pins = "".join(f'<rect x="{pin(n)[0]-6}" y="{pin(n)[1]-6}" width="12" height="12" fill="{"#f0c541" if n in used else "#6d7480"}"/>' for n in range(1, 19))
pins += "".join(f'<text x="163" y="{pin(n)[1]+5}" text-anchor="end" fill="#fff" {F} font-size="15">{l}</text>' for n, l in used.items() if n % 2)
labels = "".join(f'<text x="{x}" y="{y}" fill="{f}" stroke="#e9edf3" stroke-width="5" paint-order="stroke" {F} font-size="16" font-weight="600">{t}</text>' for x, y, f, t in ((262, 486, "#11161f", "GND"), (303, 398, "#6a2f9e", "23")))
holes = "".join(f'<circle cx="{x}" cy="{y}" r="2" fill="#b4bcc8"/>' for y in range(48, 520, 16) for x in range(404, 530, 16))
Y = {"sensor": 92, "red": 226, "yellow": 292, "green": 358, "button": 446}
def wire(n, x, y, c):
    a, b = pin(n); d = f"M{a} {b}C{a+90} {b} {x-80} {y} {x} {y}"; return f'<path d="{d}" fill="none" stroke="#fff" stroke-width="8"/><path d="{d}" fill="none" stroke="{c}" stroke-width="4.5" stroke-linecap="round"/>'
w = wire(1, 424, 74, "#d3281c") + wire(3, 424, 90, "#1d44c8") + wire(5, 424, 106, "#e08a00") + wire(9, 424, 122, "#1b1f27")
w += wire(11, 424, Y["red"], "#d3281c") + wire(13, 424, Y["yellow"], "#c99700") + wire(15, 424, Y["green"], "#16834a") + wire(16, 424, Y["button"], "#7a3fb0") + wire(14, 380, 500, "#1b1f27")
parts = f'<rect x="424" y="60" width="92" height="76" rx="5" fill="#8f2b7a"/><rect x="468" y="84" width="24" height="24" fill="#1b1f27"/>' + "".join(f'<circle cx="436" cy="{y}" r="4" fill="#f0c541"/>' for y in (74, 90, 106, 122))
parts += f'<text x="528" y="94" fill="#11161f" {F} font-size="20" font-weight="600">TMP102</text><text x="528" y="117" fill="#3b4553" {F} font-size="17">temperature</text>'
for k, c, t in (("red", "#e0352a", "fault"), ("yellow", "#f2b705", "connecting"), ("green", "#22a55d", "online")):
    y = Y[k]
    parts += f'<path d="M424 {y}H520V{y+20}H380" fill="none" stroke="#7d8694" stroke-width="3"/><rect x="444" y="{y-8}" width="42" height="16" rx="7" fill="#dcc79a"/><g><rect x="452" y="{y-8}" width="4" height="16" fill="#d9771f"/><rect x="461" y="{y-8}" width="4" height="16" fill="#d9771f"/><rect x="470" y="{y-8}" width="4" height="16" fill="#6b4226"/></g>'
    parts += f'<circle cx="520" cy="{y}" r="17" fill="{c}"/><circle cx="514" cy="{y-6}" r="5" fill="#fff" opacity=".6"/><text x="546" y="{y+6}" fill="#11161f" {F} font-size="18"><tspan font-weight="600">{k.capitalize()}</tspan> {t}</text>'
y = Y["button"]
parts += f'<path d="M424 {y}H456M498 {y}H520V{y+36}H380" fill="none" stroke="#7d8694" stroke-width="3"/><rect x="456" y="{y-20}" width="42" height="42" rx="5" fill="#3b4553"/><circle cx="477" cy="{y+1}" r="12" fill="#1b1f27"/><text x="546" y="{y+7}" fill="#11161f" {F} font-size="20" font-weight="600">Button</text>'
p.write_text(s.replace("<!--PINS-->", pins).replace("<!--HOLES-->", holes).replace("<!--WIRES-->", w + labels).replace("<!--PARTS-->", parts))
