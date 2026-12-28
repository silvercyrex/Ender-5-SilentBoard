"""Builds the screen firmware for the PC and runs the tests.
   python run.py <clean BTT clone> <zig.exe> <work folder> [what ...]
what: nothing = everything, "core" = one test file, "core/assets" = one test. zig is only used as a C compiler.
The BTT source is cloned and patched by itself (tree.py). UI/ and WiFi/ are taken straight from here.
Pictures: <work folder>/out/<name>.png
"""
import concurrent.futures as cf, glob, os, re, shutil, subprocess, sys
import tree as T

FILES = dict(core='P0', layout='P0', data='P0', cover='P0', art='art', print='P1', files='P1', move='P2', bed='P3', settings='P4', wifi='P5', walk='P0', lost='engine')  # test_<name>.c and who writes it

if len(sys.argv) < 4: sys.exit(__doc__)
clean, zig, work = [os.path.abspath(p).replace('\\', '/') for p in sys.argv[1:4]]
want = [a for a in sys.argv[4:] if a != 'all']
for w in want:
    if w.split('/')[0] not in list(FILES) + ['link']: sys.exit('There is no test file "%s"' % w)
here = T.HERE
for d in ('o', 'out', 'files', 'card/TFT35'): os.makedirs(work + '/' + d, exist_ok=True)
T.make(clean, work + '/tree')
user = work + '/tree/TFT/src/User'
with open(user + '/API/Touch_Screen.c', 'r+', encoding='utf-8', newline='') as f:
    # the touch calibration waits for the finger in loops of its own. On the PC time goes by only inside of the simulation
    t = f.read(); new = re.sub(r'while \((!?TS_IsPressed\(\)[^;]*)\);', r'while (\1) simWait();', t)
    if 'simWait' not in t: f.seek(0); f.write('void simWait(void);\n' + new)
# the simulated printer has the board of this folder, all tests run with it. Those that need the other board or an older firmware say so
with open(T.TFT + '/../marlin/changes.txt', encoding='utf-8') as f: printer = re.search(r'^set CUSTOM_MACHINE_NAME "(.*)"', f.read(), re.M)[1]
print('Printer: ' + printer)
shutil.copy(T.TFT + '/config.ini', work + '/card/config.ini')
shutil.copy(T.TFT + '/assets/TFT35/ui.bin', work + '/card/TFT35/ui.bin')
for p in glob.glob(T.TFT + '/assets/models/*.pic') + glob.glob(T.TFT + '/assets/models/*.gcode'): shutil.copy(p, work + '/files')
shutil.copy(T.TFT + '/design/layouts.txt', work)
os.chdir(work)
with open('files/test.gcode', 'w', newline='\n') as f:
    f.write('M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n')
    for i in range(4000): f.write('G1 X%d Y%d Z%.2f E%.2f F1800\n' % (60 + i % 2 * 60, 60 + i // 2 % 2 * 60, 0.2 + i // 400 * 0.2, i * 1.5))

def sh(cmd, **k): return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', **k)

common = [zig, 'cc', '-target', 'x86-windows-gnu', '-O1', '-g', '-fno-omit-frame-pointer', '-std=gnu11']
strict = ['-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-sign-compare', '-Wno-expansion-to-defined', '-Wno-string-plus-int',
          '-Wno-unreachable-code-generic-assoc', '-fsanitize=undefined', '-fsanitize-trap=undefined']
inc = [here + '/fake', here, T.TFT + '/UI', T.TFT + '/WiFi'] + [user + d for d in
       ('', '/API', '/API/UI', '/API/Language', '/API/Gcode', '/API/Vfs', '/API/printf', '/Menu', '/Variants', '/Fatfs', '/Hal', '/Hal/stm32f2_f4xx')] + [work + '/tree/TFT/src/Libraries/base64']
defs = ['-DUI_TEST', '-DTFT35_E3_V3_0', '-DSTM32F2XX', '-DRAM_SIZE=96', '-DVECT_TAB_FLASH=0', '-DSOFTWARE_VERSION=28.x', '-DSOFTWARE_VERSION_SHORT=28', '-DHARDWARE=PC', '-DHARDWARE_SHORT=PC', '-D__STM32F2XX_H', '-DSIM_BOARD=%d' % ('V1.3' in printer)]
failed = False

# 1. the protocol, without any code of BTT
if not want or 'link' in want:
    w = T.TFT + '/WiFi/'
    r = sh(common + strict + ['-Werror', '-I', w, '-I', T.TFT + '/UI', '-o', 'link.exe', here + '/test_link.c', T.TFT + '/UI/PiLink.c', T.TFT + '/UI/qr.c', w + 'WiFiLink.c', w + 'TurnOff.c', w + 'Vibration.c'])
    if r.returncode == 0: r = sh(['./link.exe'], timeout=60)
    print(re.sub(r'^QR .*\n(?:[01]{25}\n)+', '', r.stdout, flags=re.M).strip()[-3000:]); failed |= r.returncode != 0
    if r.returncode == 0:
        r = sh([sys.executable, here + '/qr_check.py'], input=r.stdout)
        print(r.stdout.strip()[-1000:]); failed |= r.returncode != 0

# has every option a place? The list is for test_cover.c
if not want or any(w.split('/')[0] == 'cover' for w in want):
    r = sh([sys.executable, here + '/coverage.py'])
    print(r.stdout.strip()[-4000:]); failed |= r.returncode != 0
sh([sys.executable, here + '/coverage.py', '--list', 'cover.txt'])

# 2. the whole firmware with a simulated printer and Pi
files = [n for n in FILES if not want or any(w.split('/')[0] == n for w in want)]
base = [f for f in T.user_files(work + '/tree') if '/User/API/' in f or f.endswith('/my_misc.c')]
base = [f for f in base if os.path.basename(f) not in ('HW_Init.c', 'printf.c')]
own = [f for f in T.own_files() if not f.endswith('/ui_port.c')]
sims = [here + '/' + n for n in ('sim.c', 'sim_printer.c', 'sim_settings.c', 'sim_files.c', 'stubs.c', 'printf_pc.c', 'tools.c')]
tests = [here + '/test_%s.c' % n for n in files]

def obj(f): return 'o/%s.o' % os.path.basename(f)

def build(f):
    o = obj(f); dep = o[:-2] + '.d'
    if os.path.exists(o) and os.path.exists(dep):
        need = [p.replace('\\ ', ' ') for p in re.split(r'(?<!\\)\s+', open(dep).read().split(': ', 1)[1].replace('\\\n', ' ')) if p]
        if all(os.path.exists(p) and os.path.getmtime(p) <= os.path.getmtime(o) for p in need): return '', 0
    r = sh(common + (strict if f in own else ['-w', '-Wno-incompatible-function-pointer-types']) + defs + ['-I' + i for i in inc] + ['-MMD', '-MF', dep, '-c', f, '-o', o])
    if r.returncode and os.path.exists(o): os.remove(o)
    return r.stdout if r.returncode or f in own else '', r.returncode

if files:
    with cf.ThreadPoolExecutor(4) as pool: done = list(pool.map(build, base + own + sims + tests))
    for text, _ in done:
        if text.strip(): print('\n'.join(text.splitlines()[:25]))
    if any(code for _, code in done): sys.exit('It does not compile')

    def link(n): return n, sh(common + ['-o', 'test_%s.exe' % n] + [obj(f) for f in base + own + sims] + [obj(here + '/test_%s.c' % n), '-ldbghelp'])
    with cf.ThreadPoolExecutor(4) as pool: links = list(pool.map(link, files))
    for n, r in links:
        if r.returncode: print('\n'.join(sorted(set(l for l in r.stdout.splitlines() if 'error' in l)))[:4000]); sys.exit('test_%s does not link' % n)

todo = []
for n in files:
    names = sh(['./test_%s.exe' % n, 'list']).stdout.split()
    mine = [w.split('/', 1)[1] for w in want if w.startswith(n + '/')]
    for m in mine:
        if m not in names: sys.exit('test_%s.c has no test "%s"' % (n, m))
    todo += [(n, t) for t in names if not mine or n in want or t in mine]

def one(job):
    try: return job, sh(['./test_%s.exe' % job[0], job[1]], timeout=200)
    except subprocess.TimeoutExpired: return job, None

places, count, drawn = {}, 0, set()
with cf.ThreadPoolExecutor(4) as pool:
    for (n, t), r in pool.map(one, todo):
        ok = r is not None and r.returncode == 0 and 'FAIL' not in r.stdout
        failed |= not ok; count += not ok
        out = r.stdout if r else 'took too long'
        drawn |= set(re.findall(r'^DRAWING (.*)$', out, re.M))
        for p, x in re.findall(r'^WAITING (\S+) (.*)$', out, re.M): places.setdefault(p, []).append(x)
        print('%-32s %s' % (n + '/' + t, 'ok' if ok else 'FAILED'))
        if not ok or len(todo) <= 3: print('\n'.join(l for l in out.splitlines() if not l.startswith('DRAWING'))[-6000:])
if places:
    print('\nOptions that are not on their page yet:')
    for p in sorted(places):
        by = {}
        for x in places[p]: by[x.split()[0]] = by.get(x.split()[0], 0) + 1
        print('  waiting for package %s: %d  (%s)' % (p, len(places[p]), ', '.join('%s %d' % k for k in by.items())))
if not want:  # a page and its drawing must be the same: layoutIs() in a test
    left = [d for d in re.findall(r'^= (.*)$', open('layouts.txt', encoding='utf8').read(), re.M) if d not in drawn]
    print('\nDrawings of layouts.py that a test has compared with the page: %d. %s' % (len(drawn), 'Not compared: ' + ', '.join(left) if left else 'None is left'))
if todo: print('\n%d tests, %d failed' % (len(todo), count))
r = sh([sys.executable, here + '/pictures.py', 'out'])
if r.stdout.strip(): print(r.stdout)
sys.exit(1 if failed else 0)
