"""Has every option of the printer and of the screen a place? A new option without one stops the build. DESIGN.md 9.3
   python coverage.py [firmware.elf] [options.json] [--marlin <folder that holds Marlin/>]
1. everything that design/check.py checks (needs Pillow), and that the files made by it are up to date
2. every G and M function in firmware.elf has a place in design/pages.py or a reason. Needs arm-none-eabi-nm (ARM_NM)
3. every option that is on in Configuration.h and Configuration_adv.h is in options-known.txt. Without --marlin: this project with marlin/apply.py
4. on the screen itself: test_cover.c opens every page and taps on every row and button. run.py does it with the list from here
5. every button and page in bold in docs/USER-GUIDE.md is on the screen (behind its first chapter)
   python coverage.py --learn         writes options-known.txt again, after a new option has got its place
   python coverage.py --list <file>   the list for test_cover.c
"""
import glob, importlib.util, json, os, re, shutil, subprocess, sys, tempfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
TFT = os.path.dirname(HERE)
DESIGN = TFT + '/design'
KNOWN = HERE + '/options-known.txt'
READY = {'P0', 'P1', 'P2', 'P3', 'P4', 'P5'}  # packages that are finished: something missing on their pages is an error. The others are only listed as "waiting"
bad, note = [], []

def pages():
    spec = importlib.util.spec_from_file_location('pages', DESIGN + '/pages.py')
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)
    return m

def write_list(path):
    P = pages(); of = {p[0]: p for p in P.PAGES}; rows = []
    order = {'y': 0, 'n': 0, 'o': 1, 'p': 2}
    clean = lambda t: t.replace('|', '/')
    for r in P.ROWS: rows.append((r[0], 'row', r[2], r[4], r[5] + ' ' + r[12]))
    for a in P.ACTIONS: rows.append((a[0], 'action', a[1], a[4], a[5]))
    for i, page, what, also in P.PLACES:
        m = re.match(r'(?:row|button|choice) ([^,]+)', what)
        rows.append((page, 'control', m[1] if m else '', what, ''))
    rows.sort(key=lambda r: (order[of[r[0]][5]], [p[0] for p in P.PAGES].index(r[0])))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        for r in rows: f.write('|'.join([of[r[0]][5], of[r[0]][4], 'ready' if of[r[0]][4] in READY else 'waits', r[0]] + [clean(x) for x in r[1:]]) + '\n')

def design(elf, options):
    """check.py writes tables, so it runs on a copy. Then its files are compared with ours"""
    try: import PIL
    except ImportError: note.append('1. check.py did not run: the Python package Pillow is not there'); return False
    with tempfile.TemporaryDirectory() as tmp:
        for d in ('design', 'UI'): shutil.copytree(TFT + '/' + d, tmp + '/' + d, ignore=shutil.ignore_patterns('__pycache__', 'layout'))
        shutil.copytree(TFT + '/assets/fonts', tmp + '/assets/fonts')
        for f in glob.glob(TFT + '/assets/*.py') + glob.glob(TFT + '/assets/*.txt'): shutil.copy(f, tmp + '/assets')
        if options: shutil.copy(options, tmp + '/design/options.json')
        r = subprocess.run([sys.executable, 'check.py'] + ([os.path.abspath(elf)] if elf else []), cwd=tmp + '/design', stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace',
                           env=dict(os.environ, PYTHONIOENCODING='utf-8'))
        if r.returncode: bad.append('1. check.py:\n' + r.stdout[-3000:]); return True
        for f in ('UI/SettingsTable.inc', 'UI/ui_pageids.inc', 'UI/ui_pagelist.inc', 'design/tables.md', 'design/firmware-codes.txt'):
            if open(TFT + '/' + f, encoding='utf-8').read() != open(tmp + '/' + f, encoding='utf-8').read(): bad.append('1. %s is not up to date: run design/check.py%s' % (f, ' with firmware.elf' if 'codes' in f else ''))
        for l in r.stdout.splitlines():
            if l.startswith(('options in', 'G and M', 'letters read', 'keys of', 'problems')): print('   ' + l)
    return True

def functions(elf, options):
    """the same without Pillow, for build.ps1"""
    pio = os.environ.get('PLATFORMIO_CORE_DIR') or os.path.expanduser('~/.platformio')
    nm = os.environ.get('ARM_NM') or shutil.which('arm-none-eabi-nm') or next(iter(sorted(glob.glob(pio + '/packages/toolchain-gccarmnoneeabi*/bin/arm-none-eabi-nm*'))), None)
    if not nm: bad.append('2. arm-none-eabi-nm not found, set ARM_NM'); return
    sym = subprocess.run([nm, elf], stdout=subprocess.PIPE, text=True, check=True).stdout
    fw = {m for f in re.findall(r'_ZN10GcodeSuite\d+((?:[GM]\d+_?)+)E', sym) for m in re.findall(r'[GM]\d+', f)}
    if len(fw) < 50: bad.append('2. %s: only %d G and M functions found, is it the right file?' % (elf, len(fw))); return
    P = pages(); opt = json.load(open(options or DESIGN + '/options.json', encoding='utf-8'))
    placed = {r[1] for r in P.ROWS} | {i for a in P.ACTIONS for i in a[3].split()} | {x[0] for x in P.PLACES} | {x[0] for x in P.NOT_SHOWN}
    have = {c for o in opt['options'] if o['id'] in placed for c in o['codes']} | {c for x in opt['not_a_menu_option'] for c in x['codes']}
    have |= {m[1] for m in (re.match(r'=?(M\d+)', r[4]) for r in P.ROWS) if m}
    lost = sorted(fw - have)
    print('   %d G and M functions in %s, without a place: %d' % (len(fw), os.path.basename(elf), len(lost)))
    if lost: bad.append('2. in the firmware, but without a place in design/pages.py: ' + ', '.join(lost))

def options_on(tree):
    on = set()
    for f in ('Configuration.h', 'Configuration_adv.h'):
        text = open('%s/Marlin/%s' % (tree, f), encoding='utf-8').read()
        text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
        on |= set(re.findall(r'^[ \t]*#define[ \t]+(\w+)', text, re.M))
    return on

def our_marlin(tmp):
    """this project after apply.py, only the files that it needs. So it is also a test that the patch still fits"""
    repo, ours = os.path.dirname(os.path.dirname(TFT)), os.path.dirname(TFT) + '/marlin'
    if not os.path.exists(repo + '/Marlin/Configuration.h'): return None
    need = ['Marlin/Configuration.h', 'Marlin/Configuration_adv.h'] + re.findall(r'^\+\+\+ b/(\S+)', open(ours + '/marlin.patch', encoding='utf-8').read(), re.M)
    for f in need:
        os.makedirs(os.path.dirname(tmp + '/' + f), exist_ok=True); shutil.copy(repo + '/' + f, tmp + '/' + f)
    r = subprocess.run([sys.executable, ours + '/apply.py', tmp], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode: bad.append('3. marlin/apply.py: ' + r.stdout[-1000:]); return None
    return tmp

def configuration(tree, learn):
    with tempfile.TemporaryDirectory() as tmp:
        tree = tree or our_marlin(tmp)
        if not tree:
            if not bad: note.append('3. not checked, there is no Marlin folder beside this one: use --marlin')
            return
        on = options_on(tree)
    if learn: open(KNOWN, 'w', newline='\n').write('# Options of Marlin that are on or have a value, and that have a place on the screen or need none. Made by coverage.py --learn\n' + '\n'.join(sorted(on)) + '\n')
    known = {l.strip() for l in open(KNOWN) if l.strip() and l[0] != '#'}
    new = sorted(on - known)
    print('   %d options on, new ones: %d' % (len(on), len(new)))
    if new: bad.append('3. new in Configuration*.h: %s\n   Give each a place in design/pages.py or a reason in design/options.json, then run coverage.py --learn' % ', '.join(new))
    if known - on: note.append('3. not on any more: ' + ', '.join(sorted(known - on)))

OTHER = {'Quick vibration check', 'Slice plate', 'Upload', 'Upload and print'}  # buttons of OrcaSlicer

def guide():
    """5. every bold word of the user's guide stands on a page, so the guide cannot go on describing an older screen"""
    text = ' '.join(open(f, encoding='utf-8').read() for f in glob.glob(HERE + '/../UI/*.[ci]*') + glob.glob(HERE + '/../WiFi/*.c') + [HERE + '/../design/pages.py'])
    said = open(HERE + '/../../docs/USER-GUIDE.md', encoding='utf-8').read().split('\n## ', 1)[1]
    words = {w.replace('\n', ' ').rstrip('.') for w in re.findall(r'\*\*(.+?)\*\*', said, re.S)}
    lost = sorted(w for w in words - OTHER if '"' + w not in text and "'" + w not in text and '?' + w not in text)
    print('   %d names of buttons and pages in USER-GUIDE.md' % len(words))
    if lost: bad.append('5. USER-GUIDE.md names what is on no page: ' + ', '.join(lost))

def main():
    a = sys.argv[1:]; tree = None
    if '--list' in a: write_list(a[a.index('--list') + 1]); return
    if '--marlin' in a: i = a.index('--marlin'); tree = a[i + 1]; del a[i:i + 2]
    learn = '--learn' in a
    if learn: a.remove('--learn')
    if any(x.startswith('-') for x in a) or len(a) > 2: sys.exit(__doc__)
    elf = a[0] if a else None; options = a[1] if len(a) > 1 else None
    print('coverage')
    design(elf, options)
    if elf: functions(elf, options)
    else: note.append('2. checked against design/firmware-codes.txt, because no firmware.elf was given')
    configuration(tree, learn)
    guide()
    for t in note: print('   note ' + t)
    for t in bad: print('FAIL ' + t)
    sys.exit(bool(bad))

if __name__ == '__main__': main()
