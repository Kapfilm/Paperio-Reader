#!/usr/bin/env python3
"""Assemble the complete SD-side Case Files program and Russian resources."""
from pathlib import Path
import json,re
ROOT=Path(__file__).resolve().parents[1]
APP=ROOT/'game-store/apps/casefiles'
def lua(v):
    if isinstance(v,str):return json.dumps(v,ensure_ascii=False)
    if isinstance(v,list):return '{'+','.join(lua(x) for x in v)+'}'
    if isinstance(v,dict):return '{'+','.join('['+lua(k)+']='+lua(x) for k,x in v.items())+'}'
    if isinstance(v,bool):return 'true' if v else 'false'
    return str(v)
def assemble():
    raw=json.loads((APP/'assets/translations.json').read_text())
    labels={k.removeprefix('STR_CASE_'):v['ru'] for k,v in raw.items()}
    labels['HINT_MSG']='Подсказка изменила отметку.'
    labels['STRIKE']='Зачерк.'
    labels['RESTORE']='Вернуть'
    core={k:v for k,v in labels.items() if not re.match(r'T[0-5]_',k)}
    core.update(BACK='Назад',SELECT='Выбор',UP='Вверх',DOWN='Вниз',LEFT='Влево',RIGHT='Вправо',CONTINUE='Продолжить',EXIT='Вернуться в каталог',YES='Да')
    themes=[]
    for t in range(6):
        get=lambda key:labels.get(f'T{t}_'+key,labels['NAT_UNUSED'])
        themes.append(dict(title=get('TITLE'),story=get('STORY'),names=[get(f'N{i}') for i in range(6)],
          categories=[get(f'G{g}') for g in range(3)],items=[[get(f'G{g}_I{i}') for i in range(6)] for g in range(3)],
          natural=[dict(items=[[get(f'G{g}_NAT_I{i}_{form}') for form in ['PERSON','PRED','NEG']] for i in range(6)],
             less=get(f'G{g}_LESS_NAT'),after=get(f'G{g}_AFTER_NAT'),units=[get(f'G{g}_UNIT{i}') for i in range(3)]) for g in range(3)]))
    lines=['-- Case Files for Paperio: complete game, data, UI and Russian text live on SD.']
    lines+=['-- '+s for s in (APP/'assets/LICENSE.txt').read_text().splitlines()]
    lines+=['local CaseText='+lua(core),'local CaseThemes='+lua(themes)]
    return '\n'.join(lines)+'\n'+(APP/'model.lua').read_text()+'\n'+(APP/'ui.lua').read_text()+'\n'
if __name__=='__main__':
    source=assemble();assert len(source.encode())<=128*1024
    (APP/'main.lua').write_text(source);print(len(source.encode()),'bytes')
