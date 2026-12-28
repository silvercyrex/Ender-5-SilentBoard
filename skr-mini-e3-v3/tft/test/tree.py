"""The patched BTT source for the tests and for the size.
   python tree.py <clean BTT clone> <new folder>   makes it (also run.py and size.py do this by themselves)
UI/ and WiFi/ are not copied: both scripts compile them straight from this folder, so a change counts at once.
"""
import glob, hashlib, os, re, shutil, stat, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/')
TFT = os.path.dirname(HERE)
ENV = 'BIGTREE_TFT35_E3_V3_0'
PACKS = {  # which work package owns which file, design/parts/8.md. The engine counts as part of the start
    'engine': 'ui.c ui_art.c ui_port.c ui_store.c', 'P0': 'ui_kit.c ui_keys.c ui_dialog.c ui_printer.c ui_jobs.c ui_copy.c ui_prefs.c ui_glue.c ui_pages.c PageHome.c',
    'P1': 'PageFiles.c PagePrint.c Pictures.c', 'P2': 'PageFilament.c PageHeat.c PageMove.c', 'P3': 'PageMesh.c PageHeight.c',
    'P4': 'PageSettings.c PageSystem.c', 'P5': 'PageWiFi.c qr.c PageOff.c PageVibration.c PiLink.c'}
PACK = {f: p for p, l in PACKS.items() for f in l.split()}

def run(*cmd):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    if r.returncode: sys.exit('%s\n%s' % (' '.join(cmd), r.stdout))
    return r.stdout

def make(clean, tree):
    """clones the clean source and applies hooks.patch, but only if the patch has changed since the last time"""
    patch = TFT + '/hooks.patch'
    mark = hashlib.sha1(open(patch, 'rb').read()).hexdigest()
    if os.path.exists(tree + '/.made') and open(tree + '/.made').read() == mark: return
    def force(f, path, _): os.chmod(path, stat.S_IWRITE); f(path)  # the files of git are read-only
    if os.path.exists(tree):
        if not os.path.exists(tree + '/.made'): sys.exit(tree + ' was not made by this script, please delete it')
        shutil.rmtree(tree, onerror=force)
    run('git', '-c', 'core.autocrlf=false', 'clone', '--quiet', '--no-hardlinks', clean, tree)
    run('git', '-C', tree, '-c', 'core.autocrlf=false', 'checkout', '--quiet', '3c46b69')
    run('git', '-C', tree, '-c', 'core.autocrlf=false', 'apply', '--whitespace=nowarn', patch)
    open(tree + '/.made', 'w').write(mark)

def user_files(tree):
    """the .c files of BTT in src/User that are compiled, by the list in platformio.ini"""
    ini = open(tree + '/platformio.ini', encoding='utf-8').read()
    part = ini[ini.index('[env:%s]' % ENV):].split('\n[env:', 1)[0]
    gone = re.findall(r'-<src/(User/[^>]+)>', part)
    if not gone: sys.exit('platformio.ini: no list of files that are not compiled')
    src = tree + '/TFT/src/'
    files = [f.replace('\\', '/') for f in glob.glob(src + 'User/**/*.c', recursive=True)]
    other = ('User/Hal/stm32f10x/', 'User/Hal/gd32', 'User/Hal/GD32', 'User/UI/', 'User/WiFi/')
    return [f for f in files if not f[len(src):].startswith(tuple(gone) + other)]

def own_files():
    return [f.replace('\\', '/') for d in ('UI', 'WiFi') for f in sorted(glob.glob(TFT + '/' + d + '/*.c'))]

def pack_of(path):
    name = os.path.basename(path)
    return PACK.get(name) or ('WiFi' if '/WiFi/' in path else 'P?' if '/UI/' in path else 'BTT')

if __name__ == '__main__':
    if len(sys.argv) != 3: sys.exit(__doc__)
    make(*[os.path.abspath(p).replace('\\', '/') for p in sys.argv[1:]])
