"""Pictures of the screen for the guides in ../../docs, from the pictures of the tests. Run run.py first, without a name. Needs Pillow.
   python guide_pictures.py <work folder of run.py>
A new picture: a line in PICTURES, then use docs/pictures/<name>.png. The networks, addresses and files in them are invented (sim*.c, test_walk.c).
"""
import glob, os, re, sys
from PIL import Image

DOCS = os.path.normpath(os.path.dirname(os.path.abspath(__file__)) + '/../../docs')
PICTURES = '''
home=home-pi more=walk-wifi-03-more files=walk-wifi-11-files ready=ready warm=walk-wifi-16-warm-2 measuring=warm-measuring first=walk-wifi-17-first
print=print-62 cooling=done-warm take-off=done-cool stick-in=stick-none stick-files=walk-stick-03-files
filament-choose=walk-filament-03-pla-is-in filament-warm=walk-filament-04-warm filament-out=walk-filament-05-filament-out filament-in=walk-filament-06-filament-in filament-colour=walk-filament-08-filament-colour
paused=walk-stick-12-paused stop=walk-stick-18-stop-question stopped=walk-stick-19-stopped problem=problem-0
wifi-list=wifi-list wifi-password=walk-wifi-06-typed wifi-connected=walk-wifi-08-online turn-off-hot=walk-stick-25-turn-off-hot turn-off-done=walk-stick-26-turn-off-done
helper=walk-bed-02-helper terminal=walk-helper-27-terminal-answer move=move switches=switches tune=tune height=walk-bed-20-height-3b screws=screws map=map-flat
vibration=vibration-shaking-x vibration-done=vibration-done-chart save=walk-helper-21-save-page load=copy-ask
'''.split()

if len(sys.argv) != 2: sys.exit(__doc__)
os.makedirs(DOCS + '/pictures', exist_ok=True)
for name, source in (p.split('=') for p in PICTURES):
    # flat colours: 64 of them look the same and make small files
    Image.open('%s/out/%s.png' % (sys.argv[1], source)).convert('RGB').quantize(64, dither=Image.Dither.NONE).save('%s/pictures/%s.png' % (DOCS, name), optimize=True)

have = {os.path.basename(p) for p in glob.glob(DOCS + '/pictures/*.png')}
used = set(re.findall(r'pictures/([\w-]+\.png)', ''.join(open(p, encoding='utf-8').read() for p in glob.glob(DOCS + '/*.md'))))
print('%d pictures, %d KB. No guide shows: %s. Missing: %s' % (len(have), sum(os.path.getsize(DOCS + '/pictures/' + p) for p in have) // 1024, ', '.join(sorted(have - used)) or '-', ', '.join(sorted(used - have)) or '-'))
sys.exit(bool(used - have))
