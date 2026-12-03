#!/usr/bin/env python3
"""Export all 600 Lamplighter networks as compact, independently decoded Lua rows."""
from pathlib import Path
import base64,re
ROOT=Path(__file__).resolve().parents[1]
def export():
 source=(ROOT/'src/activities/games/lamplighter/LamplighterData.h').read_text()
 rows=[bytes(map(int,re.findall(r'\d+',line))) for line in re.findall(r'^\s*\{([\d,]+)\}',source,re.M)]
 assert len(rows)==600
 assert all(len(row)==(5+2*(i//200))**2+1 for i,row in enumerate(rows))
 data=base64.b64encode(b''.join(rows)).decode()
 return '''-- BEGIN LAMPLIGHTER BANK (generated; all 600 original networks)
local bank64="'''+data+'''"
local base64="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local inverse={}
for i=1,#base64 do inverse[base64:byte(i)]=i-1 end
local function bankByte(n)
 local at=(n//3)*4+1;local part=n%3
 local a,b,c,d=inverse[bank64:byte(at)]or 0,inverse[bank64:byte(at+1)]or 0,inverse[bank64:byte(at+2)]or 0,inverse[bank64:byte(at+3)]or 0
 if part==0 then return (a<<2)|(b>>4) elseif part==1 then return ((b&15)<<4)|(c>>2)else return ((c&3)<<6)|d end
end
local function bankRow(level,index)
 local width=(5+2*level)^2+1
 local offset=(level==0 and 0 or level==1 and 5200 or 15200)+index*width
 local row={};for i=0,width-1 do row[i+1]=bankByte(offset+i)end;return row
end
-- END LAMPLIGHTER BANK
'''
def main():
 target=ROOT/'game-store/apps/lamplighter/model.lua'
 text=target.read_text()if target.exists()else ''
 block=export()
 if '-- BEGIN LAMPLIGHTER BANK' in text:text=re.sub(r'-- BEGIN LAMPLIGHTER BANK.*?-- END LAMPLIGHTER BANK\n',lambda _:block,text,count=1,flags=re.S)
 else:text=block+text
 target.parent.mkdir(parents=True,exist_ok=True);target.write_text(text)
 print('600 networks; bank bytes',len(block.encode()))
if __name__=='__main__':main()
