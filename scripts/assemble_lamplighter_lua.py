#!/usr/bin/env python3
"""Assemble the self-contained SD application, including Russian text and bank."""
from pathlib import Path
import json
ROOT=Path(__file__).resolve().parents[1]
APP=ROOT/'game-store/apps/lamplighter'
def assemble():
    raw=json.loads((APP/'assets/translations.json').read_text())
    labels={k.removeprefix('STR_LAMP_'):v['ru'] for k,v in raw.items()}
    labels.update(BACK='Назад',SELECT='Выбор',UP='Вверх',DOWN='Вниз',LEFT='Влево',RIGHT='Вправо',CONTINUE='Продолжить',EXIT='Вернуться в каталог')
    # Compact button captions retain the full descriptions in the menu/help.
    labels.update(LOCK_BUTTON='Закреп.',NEXT_BUTTON='Далее')
    head=['-- Lamplighter for Paperio: complete rules, bank, Russian UI and private SD saves.']
    head+=['-- '+s for s in (APP/'assets/LICENSE.txt').read_text().splitlines()]
    # JSON string escaping is Lua-compatible; dictionary syntax is emitted explicitly.
    head+=['local LampText={'+','.join('['+json.dumps(k)+']='+json.dumps(v,ensure_ascii=False) for k,v in labels.items())+'}']
    return '\n'.join(head)+'\n'+(APP/'model.lua').read_text()+'\n'+(APP/'ui.lua').read_text()+'\n'
if __name__=='__main__':
    source=assemble();assert len(source.encode())<=128*1024
    (APP/'main.lua').write_text(source);print(len(source.encode()),'bytes')
