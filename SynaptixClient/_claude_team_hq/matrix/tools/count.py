"""Recounts the action states in matrix/*.md into SYSTEM_MATRIX.md: each system row, the Total row and the line
below it. Run from anywhere: python -B count.py. Server message columns are not touched."""
import collections, pathlib, re

hq = pathlib.Path(__file__).resolve().parents[2]
STATES = ['missing', 'decoded', 'decoded, WRONG', 'wired', 'tested', 'live']
per, total = {}, collections.Counter()
for f in sorted((hq / 'matrix').glob('*.md')):
    head, count = None, collections.Counter()
    for line in f.read_text(encoding='utf-8').splitlines():
        cells = [c.strip() for c in re.split(r'(?<!\\)\|', line)]
        if line.startswith('| System |'):
            head = cells
        elif not line.startswith('|'):
            head = None
        elif head and 'State' in head and not line.startswith('|---'):
            state = cells[head.index('State')]
            if state not in STATES:
                raise SystemExit('%s: unknown state %r' % (f.name, state))
            count[state] += 1
    per[f.stem] = count
    total.update(count)
n = sum(total.values())
path = hq / 'SYSTEM_MATRIX.md'
raw = path.read_bytes().decode('utf-8')
nl = '\r\n' if '\r\n' in raw else '\n'
out = []
for line in raw.split(nl):
    hit = re.search(r'`matrix/(\w+)\.md`', line) if line.startswith('|') else None
    if hit or line.startswith('| **Total**'):
        c = per[hit[1]] if hit else total
        cells = line.split('|')
        mark = '%d' if hit else '**%d**'
        for i, value in enumerate([sum(c.values())] + [c[s] for s in STATES]):
            cells[3 + i] = ' ' + mark % value + ' '
        line = '|'.join(cells)
    if line.startswith('* **Player actions by state:**'):
        proven = total['live'] + total['tested']
        line = ('* **Player actions by state:** live %d, tested %d (local server), not yet proven %d (of %d).'
                % (total['live'], total['tested'], n - proven, n))
    out.append(line)
path.write_bytes(nl.join(out).encode('utf-8'))
print(n, dict(total))
