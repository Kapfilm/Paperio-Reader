#!/usr/bin/env python3
"""Embed all 600 original Kakuro banks as digit strings in the SD Lua program.

MIT © 2026 Omer Faruk Inel. Source bank attribution is preserved in main.lua.
Only the selected board is decoded on the reader; no 600-table allocation.
"""
from pathlib import Path
import re
ROOT=Path(__file__).resolve().parents[1]
def banks():
    text=(ROOT/'src/activities/games/kakuro/KakuroData.h').read_text()
    result=[]
    for level, count in enumerate((18,25,32)):
        block=text.split(f'bank{level}[200][{count}] = {{',1)[1].split('};',1)[0]
        rows=re.findall(r'\{([^{}]+)\}',block)
        assert len(rows)==200
        digits=[]
        size=6+level
        for row in rows:
            values=[int(x,16) for x in re.findall(r'0x([0-9a-fA-F]+)',row)]
            assert len(values)==count
            board=''.join(f'{v:02x}' for v in values)[:size*size]
            assert set(board)<=set('0123456789')
            digits.append(board)
        result.append(''.join(digits))
    return result
if __name__=='__main__':
    target=ROOT/'game-store/apps/kakuro/main.lua'
    source=target.read_text()
    body='local banks={\n'+',\n'.join('"'+x+'"' for x in banks())+'\n}\n'
    start=source.index('-- BANKS_BEGIN\n')+len('-- BANKS_BEGIN\n')
    end=source.index('-- BANKS_END',start)
    target.write_text(source[:start]+body+source[end:])
    print('Embedded 600 puzzles:',len(target.read_bytes()),'source bytes')
