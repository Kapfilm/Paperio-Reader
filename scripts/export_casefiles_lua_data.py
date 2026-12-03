#!/usr/bin/env python3
"""Export all 600 original Case Files definitions into a bounded Lua bank.

14 source symbols fit nibbles. Base64 is safe UTF-8 and smaller than source
lines. Lengths allow decoding only the selected puzzle; no puzzle is omitted.
"""
from pathlib import Path
import base64
import re
ROOT=Path(__file__).resolve().parents[1]
ALPHABET='012345:!=eo<+,'

def export():
    source=(ROOT/'src/activities/games/casefiles/CaseFilesData.h').read_text()
    lines=[line.rstrip('.') for line in re.findall(r'^\s*"([^"\n]+)"',source,re.M)]
    assert len(lines)==600 and len(ALPHABET)==14 and all(len(line)<256 for line in lines)
    digits=[ALPHABET.index(c) for line in lines for c in line]
    if len(digits)%2: digits.append(0)
    packed=bytes((digits[i]<<4)|digits[i+1] for i in range(0,len(digits),2))
    bank=base64.b64encode(packed).decode()
    lengths=base64.b64encode(bytes(map(len,lines))).decode()
    return f'''-- BEGIN CASEFILES BANK (generated; all 600 original puzzles)
local bank64="{bank}"
local lengths64="{lengths}"
local alphabet="{ALPHABET}"
local base64="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local inverse={{}}
for i=1,#base64 do inverse[base64:byte(i)]=i-1 end
local function bankByte(text,n)
 local at=(n//3)*4+1;local part=n%3
 local a,b,c,d=inverse[text:byte(at)]or 0,inverse[text:byte(at+1)]or 0,inverse[text:byte(at+2)]or 0,inverse[text:byte(at+3)]or 0
 if part==0 then return (a<<2)|(b>>4) elseif part==1 then return ((b&15)<<4)|(c>>2) else return ((c&3)<<6)|d end
end
local bankOffsets={{0}}
for i=1,600 do bankOffsets[i+1]=bankOffsets[i]+bankByte(lengths64,i-1) end
local function casefilesBankLine(level,index)
 if type(level)~='number' or type(index)~='number' or level%1~=0 or index%1~=0 or level<0 or level>2 or index<0 or index>=200 then return nil end
 local n=level*200+index+1;local result={{}};local previous=-1;local value=0
 for p=bankOffsets[n],bankOffsets[n+1]-1 do
  local byte=p//2;if byte~=previous then value=bankByte(bank64,byte);previous=byte end
  local digit=p%2==0 and value>>4 or value&15
  result[#result+1]=alphabet:sub(digit+1,digit+1)
 end
 return table.concat(result)
end
-- END CASEFILES BANK
'''

def main():
    target=ROOT/'game-store/apps/casefiles/model.lua'
    text=target.read_text() if target.exists() else ''
    block=export()
    if '-- BEGIN CASEFILES BANK' in text:
        text=re.sub(r'-- BEGIN CASEFILES BANK.*?-- END CASEFILES BANK\n',lambda _:block,text,count=1,flags=re.S)
    else: text=block+text
    target.parent.mkdir(parents=True,exist_ok=True);target.write_text(text)
    print(f'600 puzzles; bank bytes {len(block.encode())}')
if __name__=='__main__': main()
