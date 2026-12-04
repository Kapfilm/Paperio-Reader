#!/usr/bin/env python3
"""Export every native Hangman word/hint into the external Lua package."""
import json,re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def export():
 text=(ROOT/'src/activities/games/hangman/HangmanWords.cpp').read_text()
 result=[]
 for language in ['English','Russian']:
  levels=[]
  for difficulty in ['', 'Hard']:
   categories=[]
   for category in ['Animals','Nature','Objects']:
    body=re.search(r'k'+language+category+difficulty+r'\[\] = \{(.*?)\n\};',text,re.S)[1]
    categories.append([list(p) for p in re.findall(r'\{"([^"]+)",\s*"([^"]+)"\}',body)])
   levels.append(categories)
  result.append(levels)
 return result
if __name__=='__main__':
 p=ROOT/'game-store/apps/hangman/main.lua';s=p.read_text() if p.exists() else ''
 body=s.split('-- END WORD BANK\n',1)[1] if '-- END WORD BANK\n' in s else ''
 def lua(v):
  if isinstance(v,list):return '{'+','.join(lua(x) for x in v)+'}'
  return json.dumps(v,ensure_ascii=False)
 license_text="""-- Paperio Hangman: game, words and interface are installed on SD.
-- Copyright (c) 2026 Kapfilm. MIT License.
-- Permission is hereby granted, free of charge, to any person obtaining a copy
-- of this software and associated documentation files (the "Software"), to deal
-- in the Software without restriction, including without limitation the rights
-- to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
-- of the Software, and to permit persons to whom the Software is furnished to
-- do so, subject to the following conditions: The above copyright notice and
-- this permission notice shall be included in all copies or substantial portions
-- of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
-- EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
-- MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
-- IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
-- DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
-- ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
-- DEALINGS IN THE SOFTWARE.
"""
 p.write_text(license_text+'local banks='+lua(export())+'\n-- END WORD BANK\n'+body)
