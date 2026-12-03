#!/usr/bin/env python3
"""Export the exact native Sokoban bank into the external Lua source."""
import re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def levels():
    source=(ROOT/'src/activities/games/sokoban/levels_data.h').read_text()
    bank=bytes(int(value,16) for value in re.findall(r'0x([0-9a-fA-F]{2})',source))
    result=[];offset=0
    while offset<len(bank):
        rows,cols=bank[offset:offset+2];offset+=2
        assert 0<rows<=20 and 0<cols<=40 and offset+rows*cols<=len(bank)
        cells=bank[offset:offset+rows*cols];offset+=rows*cols
        assert all(v<=7 for v in cells) and sum(v in (6,7) for v in cells)==1
        result.append((rows,cols,''.join(map(str,cells))))
    assert len(result)==155
    return result
if __name__=='__main__':
    path=ROOT/'game-store/apps/sokoban/main.lua'
    source=path.read_text()
    bank='local levels={\n'+''.join(f' {{{r},{c},"{cells}"}},\n' for r,c,cells in levels())+'}\n'
    source=re.sub(r'-- BEGIN EXTERNAL LEVEL BANK\n.*?-- END EXTERNAL LEVEL BANK', '-- BEGIN EXTERNAL LEVEL BANK\n'+bank+'-- END EXTERNAL LEVEL BANK',source,flags=re.S)
    path.write_text(source)
    print(f'{len(levels())} exact native levels exported to {path}')
