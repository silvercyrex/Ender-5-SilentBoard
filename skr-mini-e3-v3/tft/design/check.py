"""Checks pages.py against options.json and the built firmware, makes SettingsTable.inc and the tables of DESIGN.md.
  python check.py                    needs Pillow for the text widths and the fonts of ../assets
  python check.py <firmware.elf>     also reads the codes of this Marlin and writes them to firmware-codes.txt (needs arm-none-eabi-nm)"""
import glob, json, os, re, shutil, subprocess, sys, zlib
from collections import defaultdict
from pages import *
H = os.path.dirname(os.path.abspath(__file__)); A = os.path.join(os.path.dirname(H), 'assets'); U = os.path.join(os.path.dirname(H), 'UI'); sys.dont_write_bytecode = True
opt = json.load(open(H + '/options.json', encoding='utf8')); O = {o['id']: o for o in opt['options']}; OFF = {o['id']: o for o in opt['switched_off']}
P = {p[0]: p for p in PAGES}; bad = []
def need(ok, *t):
    if not ok: bad.append(' '.join(map(str, t)))
# 1 every option once
home = defaultdict(set); how = defaultdict(set)
for r in ROWS:
    need(r[0] in P, 'row on unknown page', r[0])
    if r[1] != '-': home[r[1]].add(r[0]); how[r[1]].add('row')
for page, name, help, ids, what, fl in ACTIONS:
    need(page in P, 'unknown page', page)
    for i in ids.split(): need(i not in home, i, 'is placed twice'); home[i].add(page); how[i].add('action')
for i, page, what, also in PLACES:
    need(page in P, 'unknown page', page); need(i not in home, i, 'is placed twice'); home[i].add(page); how[i].add('control')
no = dict(NOT_SHOWN)
for i in O: need((len(home[i]) == 1) != (i in no), i, 'has', len(home[i]), 'pages, not shown:', i in no)
for i in home: need(i in O or i in TURNED_ON, 'unknown option', i)
for i in TURNED_ON: need(i in OFF and home[i], i, 'is switched on but has no place')
# 2 every axis and limits
for i, o in O.items():
    rs = [r for r in ROWS if r[1] == i]
    if not rs: continue
    for a, v in (o.get('axes') or {}).items():
        m = [r for r in rs if r[4][-1] == a]
        need(len(m) == 1, i, 'axis', a, 'rows', len(m))
        for r in m:
            need(r[7] >= v['min'] and r[8] <= v['max'], i, a, 'limits', r[7:9], 'wider than', v['min'], v['max']); need(r[11] == v['default'], i, a, 'default', r[11], v['default'])
    if not o.get('axes') and isinstance(o['min'], (int, float)) and len(rs) == 1:
        r = rs[0]; f = r[6] if isinstance(r[6], int) else 1
        need(r[7] * f >= o['min'] and r[8] * f <= o['max'], i, 'limits', r[7:9], 'wider than', o['min'], o['max'])
        if isinstance(o['default'], (int, float)): need(abs(r[11] * f - o['default']) < 1e-6, i, 'default', r[11] * f, o['default'])
    need(not o['confirm'] or all('C' in r[12] or 'L' in r[12] for r in rs), i, 'needs a question')
    need(bool(o.get('zero_allowed')) == any('Z' in r[12] for r in rs), i, 'zero besides the range: table and options.json differ')
    need(o['while_printing'] != 'no' or all('N' in r[12] or 'L' in r[12] or P[r[0]][5] == 'n' for r in rs), i, 'must be locked while printing')
for r in ROWS:
    n = lambda v: round(v * 10 ** r[10], 6)
    for v in (r[7], r[8], r[9], r[11]): need(n(v) == int(n(v)) and abs(n(v)) < 32768, r[2], 'does not fit 16 bit', v)
    need(r[7] <= r[11] <= r[8] or 'Z' in r[12] and r[11] == 0, r[2], 'default outside')
# rules of section 7 that are only numbers
V = lambda code: next(r for r in ROWS if r[4] == code)
need('L' in V('M710 A')[12] and V('M710 A')[11] == 1 and V('M710 S')[7] >= 50, 'N8: the case fan could stand still while the motors run')
need('L' in V('M86 E')[12] and V('M86 E')[11] == 0, 'M86 E above 0 keeps the bed on (hotend_idle.cpp)')
need(V('M210 Z')[8] <= 4 and set('CNX') <= set(V('M210 Z')[12]), 'homing speed Z')
need(all(V('M906 ' + a)[8] <= 800 for a in 'XYZE'), 'motor current')
hx, hy = V('M206 X'), V('M206 Y'); need(16 - hx[8] >= 15.5 and 240 - hx[7] <= 242 and 0 - hy[8] >= -2 and 230 - hy[7] <= 232, 'zero shift: with the soft limits the head leaves the safe space')
for r in ROWS: need(not re.match(r'=?(M104|M109|M140|M190|M112|M997)\b', r[4]), r[2], 'would heat or stop the printer')
# 3 page tree
kids = defaultdict(list)
for p in PAGES:
    kids[p[2]].append(p[0]); need(p[2] == '-' or p[2] in P, p[0], 'parent', p[2])
    if p[3]: need(p[3] <= 3 and P[p[2]][3] == p[3] - 1, p[0], 'level', p[3])
for h, k in ALSO.items(): kids[h] += k
for hub in ('HELPER', 'BED', 'SETTINGS', 'SYSTEM'): need(len(kids[hub]) <= 8, hub, 'has', len(kids[hub]), 'tiles')
# 4 widths of the texts
from PIL import ImageFont
F = {k: ImageFont.truetype(A + '/fonts/Barlow-%s.ttf' % n, s) for k, n, s in (('name', 'SemiBold', 22), ('help', 'Medium', 20), ('title', 'SemiBold', 27), ('tile', 'SemiBold', 20), ('val', 'SemiBold', 22))}
wide = lambda k, t: F[k].getlength(t)
for r in ROWS:
    need(wide('name', r[2]) <= 218, r[2], 'name %d px' % wide('name', r[2])); need(wide('help', r[3]) <= 356, r[2], 'help %d px' % wide('help', r[3]))
    need('L' in r[12] or r[5].count('/') < 2 and wide('val', '%g %s' % (r[8], r[5] if '/' not in r[5] or 'mm' in r[5] else '')) <= 134 or r[5].count('/') > 1, r[2], 'value too wide')
import layouts as LY
for r in ROWS:
    u = r[13] + (', ' + r[4].lstrip('=').rstrip('F').strip() if re.match('=?M', r[4]) else ''); need(r[4][0] == '@' or r[13], r[2], 'has no usual name'); need(LY.width('SMALL', u) <= 262, r[2], 'usual name %d px' % LY.width('SMALL', u))
    need(LY.width('TITLE', r[2]) <= 310, r[2], 'as a title too wide')
for a in ACTIONS: need(wide('name', a[1]) <= 320, a[1], 'action %d px' % wide('name', a[1])); need(wide('help', a[2]) <= 332, a[1], 'action help %d px' % wide('help', a[2]))
for h in ('HELPER', 'BED', 'SETTINGS', 'SYSTEM'):
    for k in kids[h]: t = P[k][1]; L = LY.wrap('SMALL_B', t, 94); need(len(L) <= 2 and all(LY.width('SMALL_B', x) <= 94 for x in L), k, 'tile text', L)
def lists(page):   # pages of a list: 4 rows, B begins a new one, the action rows stand in front
    n = [0]
    for f in [a[5] for a in ACTIONS if a[0] == page]: n += [0] if n[-1] == 4 else []; n[-1] += 1
    if n[-1] and any(r[0] == page for r in ROWS): n.append(0)
    for r in ROWS:
        if r[0] == page: n += [0] if n[-1] == 4 or 'B' in r[12] and n[-1] else []; n[-1] += 1
    return n
for p in P:
    rs = [r for r in ROWS if r[0] == p]; x = [i for i, r in enumerate(rs) if 'X' in r[12]]
    need(len(lists(p)) <= 5, p, 'has', len(lists(p)), 'pages of rows')
for p in PAGES:
    if p[3] >= 1 or p[0] in ('HELPER',): need(wide('title', p[1]) <= (214 if p[3] >= 2 and any(r[0] == p[0] for r in ROWS) else 320), p[0], 'title %d px' % wide('title', p[1]))
# 5 the built firmware: every G and M function has a place
if len(sys.argv) > 1:
    pio = os.environ.get('PLATFORMIO_CORE_DIR') or os.path.expanduser('~/.platformio')
    nm = os.environ.get('ARM_NM') or shutil.which('arm-none-eabi-nm') or next(iter(sorted(glob.glob(pio + '/packages/toolchain-gccarmnoneeabi*/bin/arm-none-eabi-nm*'))), None)
    if not nm: sys.exit('arm-none-eabi-nm not found: set ARM_NM')
    sym = subprocess.run([nm, sys.argv[1]], capture_output=True, text=True, check=True).stdout
    fw = {m for f in re.findall(r'_ZN10GcodeSuite\d+((?:[GM]\d+_?)+)E', sym) for m in re.findall(r'[GM]\d+', f)}
    open(H + '/firmware-codes.txt', 'w', newline='\n').write('\n'.join(sorted(fw, key=lambda c: (c[0], int(c[1:])))) + '\n')
fw = set(open(H + '/firmware-codes.txt').read().split())
placed = {c for i, o in list(O.items()) + [(i, OFF[i]) for i in TURNED_ON] if len(home[i]) == 1 for c in o['codes']}; reason = {c for i in no for c in O[i]['codes']} | {c for x in opt['not_a_menu_option'] for c in x['codes']}
lost = sorted(fw - placed - reason); need(not lost, 'in the firmware but without a place:', lost)
for r in ROWS:
    c = re.match(r'=?(M\d+)', r[4])
    if c and r[1] not in TURNED_ON: need(c[1] in fw, r[2], c[1], 'is not in the firmware')
# 5b every letter that those functions read
par = json.load(open(H + '/letters.json')); lets = {}
for r in ROWS:
    m = re.match(r'=?(M\d+)(.*)', r[4])
    if m: lets.setdefault(m[1], set()).update(re.findall('[A-Z]', m[2]))
lets.setdefault('M106', set()).add('S'); lets.setdefault('M302', set()).add('S'); lets.setdefault('M84', set()).add('S'); lets.setdefault('M85', set()).add('S')
lets.setdefault('M86', set()).add('S'); lets['M919'] |= set('XYZEOPS'); lets['M569'] |= set('SXYZE')
nl = nr_ = 0
for c in sorted(fw & placed):
    for l in par.get(c, []):
        l = 'axes' if l.startswith('*') else l; nl += 1
        ok = l in lets.get(c, ()) or l in PARAMS.get(c, {}) or l == 'axes' and lets.get(c, set()) & set('XYZE') or l in 'XYZE' and 'axes' in PARAMS.get(c, {})
        nr_ += bool(PARAMS.get(c, {}).get(l)); need(ok, c, 'letter', l, 'has neither a place nor a reason')
for c in PARAMS: need(c in fw, 'PARAMS:', c, 'is not in the firmware')
# 5c every key of config.ini
cfgk = sorted({l.split(':')[0] for l in open(H + '/config-keys.txt', encoding='utf8').read().split('\n') if l.strip()}); at = {r[4][1:] for r in ROWS if r[4][0] == '@'}
for k in cfgk: need(k in at or k in KEYS or any(a.startswith(k) for a in at), 'config.ini:', k, 'has neither a row nor a reason')
for k in KEYS: need(k in cfgk or k.startswith(('preheat', 'custom', 'end_gcode')), 'KEYS: unknown key', k)
# 6 table for the program
UNITS = []
def unit(u):
    if u not in UNITS: UNITS.append(u)
    return UNITS.index(u)
FAC = {1: 0, 60: 1, 1000: 2, '%': 3}; BIT = {'C': 1, 'N': 2, 'G': 4, 'X': 8, 'L': 16, 'Z': 32, 'B': 64}
pg = [p[0] for p in PAGES]; q = lambda t: '"' + t.replace('"', '\\"') + '"'
hid = zlib.crc32('\n'.join('|'.join((r[0], r[4], r[2], r[3], r[13])) for r in ROWS).encode())   # goes into UI_ASSET_IDS: changes when two rows change places
out = ['// made by design/check.py from pages.py, do not edit', '#define UI_ROWS %d' % len(ROWS), '#define UI_HELP_ID 0x%08XUL  // checksum of page, code, name, help of all rows, in their order' % hid, 'const UI_ROW uiRows[UI_ROWS] = {']
for r in ROWS:
    n = lambda v: int(round(v * 10 ** r[10])); fac = 0 if r[4].startswith('=') else FAC[r[6]]
    out.append('  {%s, %s, %d, %d, %d, %d, %d, %d, %d, %d},' % (q(r[2]), q(r[4]), n(r[7]), n(r[8]), n(r[9]), n(r[11]), unit(r[5]), r[10] | fac << 4, sum(BIT[c] for c in r[12]), pg.index(r[0])))
out += ['};', 'static const char * const uiUnits[] = {%s};' % ', '.join(q(u) for u in UNITS), 'const char * uiUnit(uint8_t row) { return uiUnits[uiRows[row].unit]; }', '']
open(U + '/SettingsTable.inc', 'w', encoding='utf8', newline='\n').write('\n'.join(out))
open(U + '/ui_pageids.inc', 'w', encoding='utf8', newline='\n').write('// made by design/check.py from pages.py, do not edit\nenum { ' + ', '.join('PAGE_' + p for p in pg) + ', PAGE_COUNT };\n' + ''.join('void page_%s(void);\n' % p for p in pg))
# title, level and printing rule for uiMayOpen() and for the tests: X(name, title, level, rule, package)
open(U + '/ui_pagelist.inc', 'w', encoding='utf8', newline='\n').write('// made by design/check.py from pages.py, do not edit. X(name, title, level, while printing: y yes, n no, o only then, p only in a pause, package)\n' + ''.join("X(%s, %s, %d, '%s', %s)\n" % (p[0], q(p[1]), p[3], p[5], p[4]) for p in PAGES))
need('#define UI_ROW_COUNT %d' % len(ROWS) in open(U + '/ui_printer.h').read(), '../UI/ui_printer.h: UI_ROW_COUNT is not', len(ROWS))
# 7 tables for DESIGN.md
md = []
for p in PAGES:
    rs = [r for r in ROWS if r[0] == p[0]]
    if not rs: continue
    md += ['', '**%s, "%s"**' % p[:2], '', '| Row | Help | Command | Unit | Range, step | Ours | Flags | Option |', '| --- | --- | --- | --- | --- | --- | --- | --- |']
    for r in rs:
        rng = '-' if 'L' in r[12] else 'off / on' if r[5] == 'T' else r[5].replace('/', ', ') if r[5].count('/') and 'mm' not in r[5] else ('0 or ' if 'Z' in r[12] else '') + '%g to %g, %g' % (r[7], r[8], r[9])
        val = '-' if r[5] == 'locked' else ('off', 'on')[r[11]] if r[5] == 'T' else r[5].split('/')[r[11]] if r[5].count('/') and 'mm' not in r[5] else '%g' % r[11]
        cmd = '`%s`' % r[4].lstrip('@=') if r[4] not in ('=FAN', '=COLD', '=SHIFT') else {'=FAN': '`M106 S`', '=COLD': '`M302 S`', '=SHIFT': '`G29 P6 C`'}[r[4]]
        if r[4].startswith('=M569'): cmd = '`M569 S{v} %s`' % r[4][-1]
        if r[4].startswith('=M919'): cmd = '`M919 %s{v} .. %s`' % (r[4][-1], r[4][-2])
        if r[4] in ('=M84', '=M85'): cmd = '`%s S`' % r[4][1:]
        md.append('| %s | %s | %s%s | %s | %s | %s | %s | %s |' % (r[2], r[3], cmd, {60: ' x60', 1000: ' x1000', '%': ' %'}.get(r[6], ''), '' if r[5] == 'T' or (r[5].count('/') and 'mm' not in r[5]) else r[5], rng, val, r[12].replace('B', '') or '-', '' if r[1] == '-' else r[1]))
open(H + '/tables.md', 'w', encoding='utf8', newline='\n').write('\n'.join(md) + '\n')
sm = ['| Page | Title | From | Level | Package | While printing | Content |', '| --- | --- | --- | --- | --- | --- | --- |'] + ['| %s | %s | %s | %s | %s | %s | %s |' % (p[0], p[1], p[2], p[3], p[4], {'y': 'yes', 'n': 'no', 'o': 'only then', 'p': 'only in a pause'}[p[5]], p[6]) for p in PAGES]
open(H + '/sitemap.md', 'w', encoding='utf8', newline='\n').write('\n'.join(sm) + '\n')
pl = ['| Option | Page | Where | Also on |', '| --- | --- | --- | --- |'] + ['| %s | %s | %s | %s |' % x for x in PLACES]
open(H + '/places.md', 'w', encoding='utf8', newline='\n').write('\n'.join(pl) + '\n')
al = ['| Page | Row | Help | Does | Flags | Option |', '| --- | --- | --- | --- | --- | --- |'] + ['| %s | %s | %s | %s | %s | %s |' % (a[0], a[1], a[2] or '-', a[4], a[5] or '-', a[3] or '-') for a in ACTIONS]
open(H + '/actions.md', 'w', encoding='utf8', newline='\n').write('\n'.join(al) + '\n')
us = sorted([(r[13] + (', ' + r[4].lstrip('=').rstrip('F').strip() if re.match('=?M', r[4]) else ''), P[r[0]][1] + ' > ' + r[2]) for r in ROWS if r[13]] + USUAL, key=lambda x: x[0].lower())
open(H + '/usual-names.md', 'w', encoding='utf8', newline='\n').write('| Usual name | On the screen |\n| --- | --- |\n' + '\n'.join('| %s | %s |' % x for x in us) + '\n')
kl = ['| Key | What happens |', '| --- | --- |']; g_ = defaultdict(list)
for k in cfgk:
    if k in KEYS: g_[KEYS[k]].append(k)
kl += ['| %s | %s |' % (', '.join('`%s`' % x for x in v), k) for k, v in g_.items()]
open(H + '/keys.md', 'w', encoding='utf8', newline='\n').write('\n'.join(kl) + '\n')
pm = ['| Code | Letters |', '| --- | --- |'] + ['| `%s` | %s |' % (c, '; '.join('%s: %s' % x for x in v.items())) for c, v in PARAMS.items() if v]
open(H + '/letters.md', 'w', encoding='utf8', newline='\n').write('\n'.join(pm) + '\n')
lyb = 0
for g in LY.PAGES: g.end(); lyb += len(g.bad); [need(0, 'layout', g.name(), b) for b in g.bad]
LY.write()
# report
nr = [i for i in O if 'row' in how[i]]; nc = [i for i in O if 'control' in how[i]]; na = [i for i in O if 'action' in how[i]]
print('options in options.json            %d' % len(O))
print('  as rows of the settings table    %d  (%d rows, one for each axis or part)' % (len(nr), sum(r[1] in O for r in ROWS)))
print('  as a row with an arrow           %d  (%d rows)' % (len(na), len(ACTIONS)))
print('  as a button, line or page        %d' % len(nc))
print('  not shown, with a reason         %d  (%s)' % (len(no), ', '.join(no)))
print('options switched on by this design %d  (%s), %d rows' % (len(TURNED_ON), ', '.join(TURNED_ON), sum(r[1] in TURNED_ON for r in ROWS)))
print('values of the screen itself        %d rows' % sum(r[1] == '-' for r in ROWS))
print('pages %d, deepest level %d, tiles: %s' % (len(PAGES), max(p[3] for p in PAGES), ', '.join('%s %d' % (h, len(kids[h])) for h in ('HELPER', 'BED', 'SETTINGS', 'SYSTEM'))))
print('G and M functions in firmware.elf  %d: with a place %d, with a reason %d, lost %d' % (len(fw), len(fw & placed), len(fw & reason - placed), len(lost)))
print('letters read by those functions    %d: %d with a place or reason in PARAMS, the others in rows' % (nl, nr_))
print('keys of config.ini                 %d: %d as rows, %d with a place or reason in KEYS' % (len(cfgk), len(cfgk) - sum(k in KEYS for k in cfgk), sum(k in KEYS for k in cfgk)))
print('pages of rows: ' + ', '.join('%s %d' % (p, len(lists(p))) for p in P if sum(lists(p))))
print('layouts: %d drawings of %d pages, %d texts and buttons, problems %d' % (len(LY.PAGES), len({g.pid for g in LY.PAGES}), sum(len(g.rows) for g in LY.PAGES), lyb))
print('per page: ' + ', '.join('%s %d' % (p, n) for p, n in ((p[0], sum(p[0] in home[i] for i in home)) for p in PAGES) if n))
print('problems %d' % len(bad)); [print('  -', b) for b in bad]; sys.exit(bool(bad))
