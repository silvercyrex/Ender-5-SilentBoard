"""A small picture of the result (SVG, opens in any browser)."""

from html import escape

WIDTH, PANEL, LEFT, RIGHT, TOP, BOTTOM = 760, 300, 64, 24, 62, 46
SURFACE, INK, MUTED, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
MEASURED, FITTED = "#257de0", "#f47230"


def _step(top):
    """A round distance between grid lines."""
    for step in (0.5, 1, 2, 5, 10, 20, 50):
        if top / step <= 6:
            return step
    return 100


def _panel(result, current, y0):
    freq, size = result.response.freq, result.response.size
    f0, f1 = result.sweep.start, result.sweep.end
    step = _step(max(size) * 1.1 or 1.0)
    top = (int(max(size) * 1.1 / step) + 1) * step
    inner_w, inner_h = WIDTH - LEFT - RIGHT, PANEL - TOP - BOTTOM
    px = lambda f: LEFT + (f - f0) / (f1 - f0) * inner_w
    py = lambda v: y0 + TOP + inner_h * (1 - max(0.0, min(v, top)) / top)
    out = []

    def text(x, y, words, color=MUTED, size=12, anchor="start", extra=""):
        out.append('<text x="%.1f" y="%.1f" fill="%s" font-size="%d" text-anchor="%s"%s>%s</text>'
                   % (x, y, color, size, anchor, extra, escape(words)))

    def line(points, color, width=2.0, extra=""):
        out.append('<polyline points="%s" fill="none" stroke="%s" stroke-width="%g" stroke-linejoin="round"%s/>'
                   % (" ".join("%.1f,%.1f" % p for p in points), color, width, extra))

    if result.ok:
        title = "%s axis: %.1f Hz, damping %.3f" % (result.axis, result.frequency, result.damping)
    else:
        title = "%s axis: no usable result" % result.axis
    text(LEFT, y0 + 22, title, INK, 16, extra=' font-weight="600"')
    x = LEFT
    dashes = ' stroke-dasharray="7 4"'
    for color, name, extra in ((MEASURED, "Measured", ""), (FITTED, "Calculated from simple springs", dashes)):
        line([(x, y0 + 40), (x + 18, y0 + 40)], color, 2, extra)
        text(x + 24, y0 + 44, name)
        x += 110

    value = 0.0
    while value <= top + 1e-9:
        line([(LEFT, py(value)), (WIDTH - RIGHT, py(value))], GRID, 1)
        text(LEFT - 8, py(value) + 4, "%g" % value, anchor="end")
        value += step
    for f in range(0, int(f1) + 1, 10 if f1 - f0 <= 120 else 20):
        if f >= f0:
            text(px(f), y0 + PANEL - BOTTOM + 18, str(f), anchor="middle")
    text(LEFT + inner_w / 2, y0 + PANEL - 8, "Frequency (Hz)", anchor="middle")
    middle = y0 + TOP + inner_h / 2
    text(16, middle, "Head / motor", anchor="middle", extra=' transform="rotate(-90 16 %.1f)"' % middle)

    if result.ok:
        line([(px(result.frequency), py(0)), (px(result.frequency), py(top))], FITTED, 1)
    if current and f0 < current[0] < f1:
        line([(px(current[0]), py(0)), (px(current[0]), py(top))], MUTED, 1, ' stroke-dasharray="4 4"')
        text(px(current[0]) + 5, py(top) + 12, "set now: %.1f Hz" % current[0])
    # Do not draw a line across missing samples
    piece = []
    for f, s, c in list(zip(freq, size, result.response.coverage)) + [(0, 0, 0)]:
        if c >= 0.5:
            piece.append((px(f), py(s)))
        else:
            if len(piece) > 1:
                line(piece, MEASURED)
            piece = []
    if result.model:
        line([(px(f), py(abs(result.model.value(f)))) for f in freq], FITTED, 2, dashes)
    return "\n".join(out)


def draw(results, current):
    """Return the SVG text. results: list of Result. current: {"X": (frequency, damping)}"""
    drawn = [result for result in results if result.response]
    height = PANEL * len(drawn) + 8
    panels = [_panel(result, current.get(result.axis), PANEL * number) for number, result in enumerate(drawn)]
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" '
            'font-family="system-ui, sans-serif">\n<rect width="100%%" height="100%%" fill="%s"/>\n%s\n</svg>\n'
            % (WIDTH, height, WIDTH, height, SURFACE, "\n".join(panels)))
