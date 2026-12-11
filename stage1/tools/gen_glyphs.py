"""Collect the Chinese glyphs actually present in this version (including team.h)."""
from pathlib import Path
root = Path(__file__).resolve().parents[1]
points = set(range(32, 127))
for folder in ('src', 'include'):
    for path in (root / folder).glob('*'):
        if path.suffix not in ('.c', '.h') or path.name == 'stage1_glyphs.h':
            continue
        points.update(ord(c) for c in path.read_text(encoding='utf-8') if ord(c) >= 127)
text = '#ifndef STAGE1_GLYPHS_H\n#define STAGE1_GLYPHS_H\n'
text += 'static int STAGE1_GLYPHS[] = {\n'
values = sorted(points)
for i in range(0, len(values), 20):
    text += '    ' + ','.join(str(c) for c in values[i:i+20]) + ',\n'
text += '};\n#define STAGE1_GLYPH_COUNT ((int)(sizeof STAGE1_GLYPHS / sizeof STAGE1_GLYPHS[0]))\n#endif\n'
(root / 'include' / 'stage1_glyphs.h').write_text(text, encoding='utf-8')
print('Stage-one glyphs:', len(points))
