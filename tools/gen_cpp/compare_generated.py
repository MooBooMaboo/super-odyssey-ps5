"""fncmp.py PYDIR CPPDIR [N]: compare two generated module folders function by function (chunking ignored).
Prints counts, then the first N differing functions as unified diffs, and a histogram of differing-line shapes."""
import difflib, re, sys
from collections import Counter
from pathlib import Path

DEF = re.compile(r'^(?:static )?(?:\w+ )+(f_[0-9a-f]+|hle_\w+|\w+)\(Cpu \*c\)\s*\{')
NORM = lambda l: l.replace('Cpu * __restrict__ c', 'Cpu *c')

def funcs(d):
    out, other = {}, []
    for p in sorted(Path(d).glob('*.c')):
        if p.name.endswith('_table.c'):
            continue
        cur, body = None, []
        for line in map(NORM, p.read_text(errors='replace').splitlines()):
            if cur is None:
                m = DEF.match(line)
                if m:
                    cur, body = m.group(1), [line]
                    if line.rstrip().endswith('}') and line.count('{') == line.count('}'):
                        out[cur] = body; cur = None
                elif not line.startswith(('void f_', '#include', 'extern ', '//')) and line.strip():
                    other.append(line)
            else:
                body.append(line)
                if line == '}':
                    out[cur] = body; cur = None
    return out, other

n = int(sys.argv[3]) if len(sys.argv) > 3 else 3
a, ao = funcs(sys.argv[1]); b, bo = funcs(sys.argv[2])
import os
if os.environ.get('SEMANTIC'):
    # jump-table handling is safe either way (every resolved table falls back to rt_dispatch): ignore labels,
    # the in-function dispatch switch and the cold _r resume copies; compare what the code does
    def sem(lines):
        out, skip = [], False
        for l in lines:
            if l.startswith('L_dispatch:'): skip = True; continue
            if skip:
                if l == '}': skip = False; out.append(l)
                continue
            if re.fullmatch(r'L_[0-9a-f]+:;', l): continue
            l = re.sub(r'goto L_dispatch;|__attribute__\(\(musttail\)\) return f_[0-9a-f]+_r\(c\);', 'DISPATCH', l)
            l = l.replace('__attribute__((musttail)) return rt_dispatch(c);', 'DISPATCH')
            l = re.sub(r'^    switch \(c->x\[\d+\]\) \{ (case .*?)default: break; \}$', '    SWITCH', l)
            out.append(l)
        return out
    a = {k: sem(v) for k, v in a.items() if not k.endswith('_r')}
    b = {k: sem(v) for k, v in b.items() if not k.endswith('_r')}; n = int(sys.argv[3]) if len(sys.argv) > 3 else 3
same = [k for k in a if k in b and a[k] == b[k]]
diff = [k for k in a if k in b and a[k] != b[k]]
print(f'py {len(a)} fns, cpp {len(b)} fns, identical {len(same)}, different {len(diff)}, '
      f'only py {len(set(a)-set(b))}, only cpp {len(set(b)-set(a))}')
print('only py e.g.', sorted(set(a)-set(b))[:5]); print('only cpp e.g.', sorted(set(b)-set(a))[:5])
print('non-function lines py', len(ao), 'cpp', len(bo), Counter(ao).most_common(3), Counter(bo).most_common(3))
shapes = Counter()
for k in diff:
    for l in difflib.unified_diff(a[k], b[k], lineterm='', n=0):
        if l[:1] in '+-' and not l.startswith(('+++', '---')):
            shapes[l[0] + re.sub(r'0x[0-9a-f]+|\b\d+\b|f_[0-9a-f]+|L_[0-9a-f]+', '#', l[1:].strip())[:90]] += 1
print('== top differing line shapes'); [print(f'{c:7d} {s}') for s, c in shapes.most_common(25)]
for k in diff[:n]:
    print('==', k); print('\n'.join(list(difflib.unified_diff(a[k], b[k], 'py', 'cpp', lineterm='', n=1))[:40]))
