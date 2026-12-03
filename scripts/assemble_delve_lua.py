#!/usr/bin/env python3
"""Assemble the standalone Delve program, resources and attribution."""
from pathlib import Path
import json,re
ROOT=Path(__file__).resolve().parents[1]
APP=ROOT/'game-store/apps/delve'
def literal(value): return json.dumps(value,ensure_ascii=False)
def assemble():
    source=ROOT/'src/activities/games/delve'
    license=(source/'LICENSE-Delve.txt').read_text()
    translations=json.loads((source/'translations.json').read_text())
    labels={k.removeprefix('STR_DELVE_'):v['ru'] for k,v in translations.items()}
    labels.update(BACK='Назад',SELECT='Выбор',UP='Вверх',DOWN='Вниз',LEFT='Влево',RIGHT='Вправо',CONTINUE='Продолжить',NEW='Новая игра',EXIT='Вернуться в каталог',RESUME='Продолжить',CANCEL='Отмена')
    lines=['-- Paperio Delve: model, UI, translation and pixel art live on SD.']
    lines += ['-- '+line for line in license.splitlines()]
    lines += ['local DelveText={']+[f' [{literal(k)}]={literal(v)},' for k,v in labels.items()]+['}']
    art=(source/'DelveSprites.h').read_text()
    lines+=['local art={']
    for name,rows in re.findall(r'uint16_t\s+(\w+)\[16\]\s*=\s*\{([^}]+)\}',art):
        values=[int(v,16) for v in re.findall(r'0x[0-9a-fA-F]+',rows)]
        assert len(values)==16
        lines.append(f' {name}="'+''.join(f'{v:04x}' for v in values)+'",')
    lines+=['}']
    return '\n'.join(lines)+'\n'+(APP/'model.lua').read_text()+'\n'+(APP/'ui.lua').read_text()+'\n'
if __name__=='__main__':
    data=assemble();assert len(data.encode())<=128*1024
    (APP/'main.lua').write_text(data);print(f'{len(data.encode())} bytes')
