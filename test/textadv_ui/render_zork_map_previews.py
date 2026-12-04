#!/usr/bin/env python3
"""Convert native ZorkMapVisualTest's exact-font PGM frames to PNG previews."""
from pathlib import Path
from PIL import Image

for name in ('surface-overview', 'surface-closeup', 'initial-overview'):
    source = Path('/private/tmp') / f'paperio-atlas-{name}.pgm'
    output = source.with_suffix('.png')
    with Image.open(source) as image:
        image.save(output)
    print(output)
