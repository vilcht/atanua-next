"""Build LLMS.md = packaging/llms_head.md + chip reference generated from
`atanua --dump-chips chips.json`.

usage: python packaging/make_llms.py chips.json LLMS.md
"""
import json, sys, os

src, out = sys.argv[1], sys.argv[2]
data = json.load(open(src, encoding='utf-8'))
head = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'llms_head.md'), encoding='utf-8').read()

def sig(c):
    return (c['tab'], c['w'], c['h'], tuple((p['cx'], p['cy'], p['readonly'], p['tooltip']) for p in c['pads']))

groups, order = {}, []
for c in data['chips']:
    s = sig(c)
    if s not in groups:
        groups[s] = []; order.append(s)
    groups[s].append(c)

TABS = [('Base', 'Base tab — logic gates'), ('Chips', 'Chips tab — 74xx and other ICs'),
        ('In', 'In tab — switches, buttons, inputs'), ('Out', 'Out tab — LEDs, displays, outputs'),
        ('Misc', 'Misc tab — constants, clocks, flip-flops, labels, external pins'),
        ('', 'Not in the sidebar')]

def fmt(v):
    s = ('%.2f' % v).rstrip('0').rstrip('.')
    return s if s else '0'

def names_line(chips):
    names = [c['name'] for c in chips]
    if len(names) <= 6:
        return ', '.join(f'`{n}`' for n in names)
    return ', '.join(f'`{n}`' for n in names[:3]) + f', … ({len(names)} names: ' + ', '.join(f'`{n}`' for n in names[3:]) + ')'

lines = [head.rstrip('\n'), '']
for tab, title in TABS:
    sigs = [s for s in order if s[0] == tab]
    if not sigs: continue
    lines += [f'### {title}', '']
    for s in sigs:
        chips = groups[s]
        c = chips[0]
        lines.append(f'#### {names_line(chips)}')
        lines.append('')
        tip = (c['tooltip'] or '').replace('\n', ' ').strip()
        lines.append(f'size {fmt(c["w"])} × {fmt(c["h"])}' + (f' — {tip}' if tip else ''))
        lines.append('')
        if c['pads']:
            lines.append('| pad | cx | cy | dir | tooltip |')
            lines.append('|---|---|---|---|---|')
            for p in c['pads']:
                t = p['tooltip'].replace('|', '/').replace('\n', ' ')
                lines.append(f'| {p["pad"]} | {fmt(p["cx"])} | {fmt(p["cy"])} | {"in" if p["readonly"] else "out"} | {t} |')
        else:
            lines.append('(no pads)')
        lines.append('')

open(out, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines))
print('wrote', out, len(order), 'geometry groups,', len(data['chips']), 'chip names')
