"""Assemble the SD app after generating and verifying the puzzle bank."""
from pathlib import Path
from build_lua_game_package import build_package
import json

root = Path(__file__).resolve().parents[1] / 'game-store'
app = root / 'apps/witness'
if __name__ == '__main__':
    source = b'\n'.join((app / name).read_bytes() for name in ('bank.lua', 'interface.lua', 'migration.lua'))
    (app / 'main.lua').write_bytes(source)
    package, entry = build_package(app)
    (root / 'packages' / entry['url'].split('/')[-1]).write_bytes(package)
    (app / 'catalog-entry.json').write_text(json.dumps(entry, ensure_ascii=False, indent=2)+'\n')
    path = root / 'catalog-apps-v8.json'
    catalog = json.loads(path.read_text())
    games = catalog['games']
    games[:] = [g for g in games if g['id'] != entry['id']] + [entry]
    assert len(games) <= 32
    path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2)+'\n')
    print(entry)
