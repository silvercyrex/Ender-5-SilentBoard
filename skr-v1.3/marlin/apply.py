"""Apply changes.txt to a COPY of Marlin. Usage: apply.py <folder that holds Marlin/>"""
import os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))

def main(tree):
    path, text, texts = None, None, {}
    for number, line in enumerate(open(os.path.join(HERE, 'changes.txt'), encoding='utf-8'), 1):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        if line.startswith('['):
            path = os.path.join(tree, 'Marlin', line.strip('[]'))
            texts[path] = open(path, encoding='utf-8', newline='').read().replace('\r\n', '\n')
            continue
        action, name, value = (line.split(None, 2) + [''])[:3]
        active = re.compile(r'^([ \t]*)#define[ \t]+%s\b[^\n]*$' % name, re.M)
        anywhere = re.compile(r'^([ \t]*)(?://[ \t]*)?#define[ \t]+%s\b[^\n]*$' % name, re.M)
        text = texts[path]
        found = active.findall(text)
        # Several active lines mean #if branches. Guessing there could set the wrong one.
        if len(found) > 1:
            sys.exit('changes.txt line %d: %s is defined %d times' % (number, name, len(found)))
        if action == 'off':
            if not anywhere.search(text):
                sys.exit('changes.txt line %d: %s not found' % (number, name))
            text = active.sub(lambda m: m[1] + '//' + m[0].lstrip(), text)
        elif action in ('set', 'on'):
            pattern = active if found else anywhere
            if not pattern.search(text):
                sys.exit('changes.txt line %d: %s not found' % (number, name))
            text = pattern.sub(lambda m: (m[1] + '#define %s %s' % (name, value)).rstrip(), text, count=1)
        else:
            sys.exit('changes.txt line %d: unknown word %s' % (number, action))
        texts[path] = text
    # Options without a line of their own in Marlin's files
    config = os.path.join(tree, 'Marlin', 'Configuration.h')
    mark = '#define E0_DRIVER_TYPE TMC2209'
    assert texts[config].count(mark) == 1
    texts[config] = texts[config].replace(mark, mark + '\n#define DIAG_JUMPERS_REMOVED // The XST, YST, ZST, E0S and E1S jumpers must be out\n#define PRINTCOUNTER_SYNC')
    for path, text in texts.items():
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
    # Marlin's source must have the same line ends as the patch
    patch = os.path.join(HERE, 'marlin.patch')
    for name in re.findall(r'^\+\+\+ b/(\S+)', open(patch, encoding='utf-8').read(), re.M):
        source = os.path.join(tree, name)
        data = open(source, 'rb').read().replace(b'\r\n', b'\n')
        open(source, 'wb').write(data)
    # The copy must not be inside a git repository: git would skip the files without an error
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=os.path.dirname(os.path.abspath(tree)))
    done = subprocess.run(['git', 'apply', '--verbose', patch], cwd=tree, env=env, capture_output=True, text=True)
    if done.returncode or 'Skipped' in done.stderr:
        sys.exit('marlin.patch does not fit:\n' + done.stderr)
    print('SKR V1.3 settings and patch applied')

if __name__ == '__main__':
    main(sys.argv[1])
