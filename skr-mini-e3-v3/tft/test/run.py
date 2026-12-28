# Builds and runs all PC tests.
#   python run.py <patched BTT folder> <zig.exe> <work folder>
# The patched folder is a BTT clone with hooks.patch and WiFi/ in place. zig is only used as a C compiler.
import concurrent.futures as cf, glob, os, shutil, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
tree, zig, work = [os.path.abspath(p) for p in sys.argv[1:4]]
only = sys.argv[4:]
user = os.path.join(tree, 'TFT/src/User').replace('\\', '/')
os.makedirs(os.path.join(work, 'o'), exist_ok=True)
os.makedirs(os.path.join(work, 'out'), exist_ok=True)
os.makedirs(os.path.join(work, 'files'), exist_ok=True)
shutil.copy(os.path.join(here, '../config.ini'), work)
os.chdir(work)

def sh(cmd, **k):
    return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace', **k)

common = [zig, 'cc', '-target', 'x86-windows-gnu', '-O1', '-g', '-fno-omit-frame-pointer', '-std=gnu11']
strict = ['-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-sign-compare',
          '-fsanitize=undefined', '-fsanitize-trap=undefined']

# 1. protocol tests, without any BTT code
r = sh(common + strict + ['-Werror', '-I', user + '/WiFi', '-o', 'link.exe', here + '/test_link.c', user + '/WiFi/WiFiLink.c', user + '/WiFi/TurnOff.c', user + '/WiFi/Vibration.c'])
print(r.stdout)
if r.returncode: sys.exit(1)
if not only:
    r = sh(['./link.exe'], timeout=60)
    print(r.stdout)
    failed = r.returncode != 0
else:
    failed = False

# 2. the whole screen firmware with a simulated printer and Pi
inc = ['-I', here + '/fake', '-I', here]
for d in ('', '/API', '/API/UI', '/API/Language', '/API/Gcode', '/API/Vfs', '/API/printf', '/Menu', '/WiFi', '/Variants', '/Fatfs', '/Hal'):
    inc += ['-I', user + d]
inc += ['-I', user + '/Hal/stm32f2_f4xx', '-I', os.path.dirname(user) + '/Libraries/pngle', '-I', os.path.dirname(user) + '/Libraries/base64']
defs = ['-DTFT35_E3_V3_0', '-DSTM32F2XX', '-DRAM_SIZE=96', '-DVECT_TAB_FLASH=0', '-DSOFTWARE_VERSION=28.x', '-DSOFTWARE_VERSION_SHORT=28',
        '-DHARDWARE=PC', '-DHARDWARE_SHORT=PC', '-D__STM32F2XX_H']
skip = {'HW_Init.c', 'ST7920_Emulator.c', 'HD44780_Emulator.c', 'MarlinMode.c', 'printf.c'}
src = [p for d in ('API', 'API/UI', 'API/Language', 'API/Gcode', 'API/Vfs', 'API/printf', 'Menu', 'WiFi') for p in glob.glob(user + '/' + d + '/*.c')
       if os.path.basename(p) not in skip] + [user + '/my_misc.c', here + '/sim.c', here + '/sim_printer.c', here + '/test_screen.c', here + '/printf_pc.c', here + '/stubs.c']

# BTT's code reads from address 0 in two places. The screen's chip allows that, a PC does not
for name, old, new in (('ListManager.c', 'if (totalItems[cur_index].icon', 'if (totalItems == NULL || totalItems[cur_index].icon'),
                       ('GUI.c', 'size_t charIcon_w = strlen(textchar)', 'size_t charIcon_w = strlen(textchar ? textchar : "")')):
    text = open(user + '/API/UI/' + name, encoding='utf-8').read()
    assert text.count(old) == 1, name
    text = text.replace(old, new)
    if not os.path.exists(name) or open(name, encoding='utf-8').read() != text: open(name, 'w', encoding='utf-8').write(text)
    src = [p for p in src if os.path.basename(p) != name] + [os.path.join(work, name)]

def build(p):
    o = 'o/' + os.path.basename(p) + '.o'
    newest = max([os.path.getmtime(x) for x in glob.glob(user + '/**/*.h', recursive=True) + glob.glob(here + '/*.h') + glob.glob(here + '/fake/*.h')] + [os.path.getmtime(p)])
    if os.path.exists(o) and os.path.getmtime(o) > newest: return o, ''
    own = '/WiFi/' in p.replace('\\', '/')
    r = sh(common + (strict + ['-Wno-expansion-to-defined', '-Wno-string-plus-int', '-Wno-unreachable-code-generic-assoc'] if own else ['-w', '-Wno-incompatible-function-pointer-types']) + defs + inc + ['-c', p, '-o', o])
    return o, r.stdout if r.returncode or own else ''

with cf.ThreadPoolExecutor(8) as ex: res = list(ex.map(build, src))
for o, t in res:
    if t.strip(): print('\n'.join(t.splitlines()[:25]))
r = sh(common + ['-o', 'screen.exe'] + [o for o, _ in res] + ['-ldbghelp'])
if r.returncode:
    print('\n'.join(l for l in r.stdout.splitlines() if 'error' in l)); sys.exit(1)

if not os.path.exists('flash.bin'):
    theme = os.path.join(tree, 'Copy to SD Card root directory to update', 'THEME_Unified Menu Material theme', 'TFT35')
    print(sh([sys.executable, here + '/make_flash.py', user, theme, 'flash.bin']).stdout)
with open('files/test.gcode', 'w', newline='\n') as f:
    f.write('M140 S60\nM104 S210\nM190 S60\nM109 S210\nG28\nG90\nM82\nG92 E0\n')
    for i in range(4000): f.write('G1 X%d Y%d Z%.2f E%.2f F1800\n' % (60 + i % 2 * 60, 60 + i // 2 % 2 * 60, 0.2 + i // 400 * 0.2, i * 1.5))

names = only or sh(['./screen.exe', 'list']).stdout.split()
def one(n):
    try: return n, sh(['./screen.exe', n], timeout=100)
    except subprocess.TimeoutExpired as e: return n, None
with cf.ThreadPoolExecutor(6) as ex:
    for n, r in ex.map(one, names):
        ok = r is not None and r.returncode == 0 and 'FAIL' not in r.stdout
        failed |= not ok
        print('%-22s %s' % (n, 'ok' if ok else 'FAILED'))
        if not ok or only: print(r.stdout[-6000:] if r else 'took too long')
sys.exit(failed)
