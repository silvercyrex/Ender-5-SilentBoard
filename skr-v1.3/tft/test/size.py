"""Compiles the screen firmware for the real processor and tells how big it is, for each work package.
   python size.py <clean BTT clone> <compiler folder> <work folder>
The compiler folder holds arm-none-eabi-gcc (PlatformIO: packages/toolchain-gccarmnoneeabi/bin). Fails above the limits of design/parts/8.md, 8.8.
"""
import concurrent.futures as cf, glob, os, re, subprocess, sys
import tree as T

LIMIT, START = 224000, 98000                                              # all together, and without the packages
BUDGET = dict(P0=50700, P1=24000, P2=12700, P3=15700, P4=12800, P5=15200)  # what they really need, and a little: shows which one has grown
RAM_START, RAM_EACH, RAM_ALL = 34772, {'P0': 6144}, 16384  # RAM_EACH: 3072 for the others

if len(sys.argv) != 4: sys.exit(__doc__)
clean, gcc, work = [os.path.abspath(p).replace('\\', '/') for p in sys.argv[1:]]
os.makedirs(work + '/arm', exist_ok=True)
tree = work + '/tree'
T.make(clean, tree)
src = tree + '/TFT/src/'
packs = os.path.dirname(os.path.dirname(gcc))  # PlatformIO has these two beside the compiler
cmsis, chip = packs + '/framework-cmsis/CMSIS/Core/Include', packs + '/framework-cmsis-stm32f2'
gcc += '/arm-none-eabi-'
inc = [T.TFT + '/UI', T.TFT + '/WiFi'] + [src + d for d in '''User User/API User/API/UI User/API/Gcode User/API/Language User/API/Vfs User/API/printf User/Hal User/Hal/stm32f2_f4xx
  User/Hal/STM32_USB_HOST_Library/Core/inc User/Hal/STM32_USB_HOST_Library/Class/MSC/inc User/Hal/STM32_USB_HOST_Library/Usr/inc User/Hal/STM32_USB_OTG_Driver/inc User/Fatfs User/Menu
  User/Variants Libraries/base64 Libraries/cmsis/stm32f2xx Libraries/fwlib/stm32f2xx Libraries/fwlib/stm32f2xx/inc Libraries/cmsis/Core-CM3'''.split()] + [cmsis]
cpu = ['-mcpu=cortex-m3', '-mthumb', '-Os', '-fno-move-loop-invariants', '-fno-schedule-insns2', '-fno-inline-small-functions']  # as in hooks.patch, platformio.ini
flags = cpu + ['-ffunction-sections', '-fdata-sections', '-g', '-Wall', '-Wno-missing-braces', '-std=gnu11', '-MMD', '-DUSE_STDPERIPH_DRIVER=', '-DSTM32F2XX=', '-DHSE_VALUE=8000000ul',
  '-DVECT_TAB_FLASH=0x08008000', '-DRAM_SIZE=96', '-DHARDWARE="BIGTREE_TFT35_V3.0_E3"', '-DHARDWARE_SHORT="35V3E3"', '-DTFT35_E3_V3_0=', '-DSOFTWARE_VERSION=28.x', '-DSOFTWARE_VERSION_SHORT=28',
  '-DSTM32F207xx', '-DF_CPU=120000000L'] + ['-I' + i for i in inc]

def sh(cmd): return subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')

files = T.user_files(tree) + T.own_files()
for d in ('cmsis/stm32f2xx', 'fwlib/stm32f2xx', 'base64', 'Startup/stm32f2xx'):
    files += [f.replace('\\', '/') for f in glob.glob(src + 'Libraries/' + d + '/**/*.[csS]', recursive=True)]

files.append(chip + '/Source/Templates/system_stm32f2xx.c')

def obj(f): return work + '/arm/' + re.sub(r'[^\w.]', '_', f.replace(src, '').replace(T.TFT, 'own').replace(packs, 'chip')) + '.o'

def build(f):
    o = obj(f); dep = o[:-2] + '.d'
    if os.path.exists(o) and os.path.exists(dep):
        need = [p.replace('\\ ', ' ') for p in re.split(r'(?<!\\)\s+', open(dep).read().split(': ', 1)[1].replace('\\\n', ' ')) if p]
        if all(os.path.exists(p) and os.path.getmtime(p) <= os.path.getmtime(o) for p in need): return o, '', 0
    own = f.startswith(T.TFT)
    r = sh([gcc + 'gcc'] + (['-I' + chip + '/Include'] if f.startswith(chip) else []) + flags + (['-Wextra', '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-sign-compare', '-Wno-expansion-to-defined', '-Wimplicit-function-declaration'] if own else []) + ['-c', f, '-o', o])
    if r.returncode and os.path.exists(o): os.remove(o)
    return o, r.stdout, r.returncode

with cf.ThreadPoolExecutor(4) as pool: done = list(pool.map(build, files))
bad, lines = False, []
for o, text, code in done:
    lines += [l for l in text.splitlines() if re.search('error|warning', l) and l not in lines]
    bad |= code != 0
print('\n'.join(lines[:60]))
if bad: sys.exit('It does not compile')

elf, mapfile = work + '/screen.elf', work + '/screen.map'
open(work + '/link.rsp', 'w').write('\n'.join('"%s"' % o for o, _, _ in done))
r = sh([gcc + 'gcc'] + cpu + ['-Wl,--gc-sections,--relax', '--specs=nano.specs', '--specs=nosys.specs', '-Wl,-Map=' + mapfile, '-T', tree + '/buildroot/ldscripts/stm32f2xxxC_0x8000_iap.ld',
        '@' + work + '/link.rsp', '-Wl,--start-group', '-lc', '-lgcc', '-lm', '-lstdc++', '-lnosys', '-Wl,--end-group', '-o', elf])
if r.returncode:
    names = sorted(set(re.findall(r"undefined reference to `(\w+)'", r.stdout)))
    print('\n'.join('missing: ' + n for n in names) or r.stdout[-3000:])
    sys.exit('It does not link')
if r.stdout.strip(): print(r.stdout.strip()[-1500:])
sh([gcc + 'objcopy', '-O', 'binary', elf, work + '/screen.bin'])

text, data, bss = [int(n) for n in sh([gcc + 'size', elf]).stdout.split('\n')[1].split()[:3]]
total, ram = text + data, data + bss - 24576  # this much of .bss is heap and stack

# bytes of each object file, from the map of the linker
flash, mem = {}, {}
owner = {os.path.basename(obj(f)): T.pack_of(f) for f in files}
body = open(mapfile).read().split('Linker script and memory map', 1)[1]
for sec, size, path in re.findall(r'^ (\.\S+|COMMON)\s+0x[0-9a-f]{8,16}\s+0x([0-9a-f]+)\s+(\S.*)$', body, re.M):
    kind = sec.split('.')[1] if sec[0] == '.' else 'bss'
    if kind not in ('text', 'rodata', 'data', 'bss'): continue
    p = owner.get(os.path.basename(path), 'BTT'); size = int(size, 16)
    if kind != 'bss': flash[p] = flash.get(p, 0) + size
    if kind in ('data', 'bss'): mem[p] = mem.get(p, 0) + size

fail = []
print('\n%-18s %8s %8s %6s' % ('', 'bytes', 'budget', 'RAM'))
for p in sorted(BUDGET) + sorted(set(flash) - set(BUDGET)):
    b = BUDGET.get(p)
    print('%-18s %8d %8s %6d' % (p, flash.get(p, 0), b or '', mem.get(p, 0)))
    if b and flash.get(p, 0) > b: fail.append('%s is bigger than its budget' % p)
    if p == 'P?': fail.append('a file in UI/ has no owner, see PACKS in tree.py')
    if b and mem.get(p, 0) > RAM_EACH.get(p, 3072): fail.append('%s uses more than %d bytes of RAM' % (p, RAM_EACH.get(p, 3072)))
print('%-18s %8d %8d %6d   reserve %d bytes, %d over the start of %d' % ('everything', total, LIMIT, ram, LIMIT - total, total - START, START))
if total > LIMIT: fail.append('the program is too big')
if ram > RAM_START + RAM_ALL: fail.append('too much RAM')
for f in fail: print('FAIL ' + f)
sys.exit(1 if fail else 0)
