import re, sys, os
H = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, H); sys.dont_write_bytecode = True
import pages
r = lambda f: open(H + '/' + f, encoding='utf8').read().strip()
t = '\n\n'.join(r('parts/%d.md' % i) for i in range(1, 12)) + '\n'
for h in re.findall(r'\{\{HEADER:(.*?)\}\}', t): t = t.replace('{{HEADER:%s}}' % h, r('../UI/' + h))
for k, v in dict(SITEMAP=r('sitemap.md'), PLACES=r('places.md'), TABLES='\n' + r('tables.md'), ACTIONS=r('actions.md'), KEYS=r('keys.md'), LETTERS=r('letters.md'), CHECK=r('check.txt'), NOTSHOWN='\n'.join('| %s | %s |' % x for x in pages.NOT_SHOWN)).items(): t = t.replace('{{%s}}' % k, v)
open(H + '/DESIGN.md', 'w', encoding='utf8', newline='\n').write(t); print(len(t), t.count('\n'), re.findall(r'\{\{.*?\}\}', t))
