#!/usr/bin/env python3
"""Extract Z3 text with addresses, matching ZIL source and decoding reachable code.

Addresses identify the original packed Z-string, not an arbitrary substring. The
scan also records source-matched unreachable strings; reachable print operands
and object names are included even when their text is absent from the sources.
"""
import argparse,json,re
from pathlib import Path

A0='abcdefghijklmnopqrstuvwxyz'
A1='ABCDEFGHIJKLMNOPQRSTUVWXYZ'
A2=' \n0123456789.,!?_#\'"/\\-:()'

def norm(s): return re.sub(r'\s+',' ',s.replace('|','\n')).strip()

class Decoder:
 def __init__(self,b):
  self.b=b; self.abbr=self.word(0x18); self.cache={}; self.ends={}
 def word(self,a): return (self.b[a]<<8)|self.b[a+1]
 def text(self,a,depth=0):
  if a in self.cache:return self.cache[a]
  if depth>4 or a<0 or a+1>=len(self.b):raise ValueError('bounds/abbreviation')
  z=[];p=a
  while p+1<len(self.b) and p-a<4096:
   w=self.word(p);p+=2;z.extend([(w>>10)&31,(w>>5)&31,w&31])
   if w&32768:break
  else:raise ValueError('unterminated')
  out=[];i=0;alpha=0
  while i<len(z):
   c=z[i];i+=1
   if c==0:out.append(' ');alpha=0
   elif c in (1,2,3):
    if i>=len(z):break
    q=32*(c-1)+z[i];i+=1
    out.append(self.text(2*self.word(self.abbr+2*q),depth+1));alpha=0
   elif c in (4,5):alpha=c-3
   elif alpha==2 and c==6:
    if i+1>=len(z):break
    v=(z[i]<<5)|z[i+1];i+=2
    if v==9:out.append('\t')
    elif v==13:out.append('\n')
    elif 32<=v<=126:out.append(chr(v))
    else:raise ValueError('non ASCII')
    alpha=0
   else:
    alphabet=(A0,A1,A2)[alpha]
    out.append(alphabet[c-6]);alpha=0
  s=''.join(out);self.cache[a]=s;self.ends[a]=p;return s

 def code_strings(self):
  # V3 operand/store/branch forms; branch targets and constant calls are traced.
  queue=[self.word(6)];seen=set();strings=set();errors=[]
  store2={8,9,15,16,17,18,19,20,21,22,23,24}
  branch2={1,2,3,4,5,6,7,10}
  while queue:
   p=queue.pop()
   while p not in seen and 0<=p<len(self.b):
    seen.add(p);start=p
    try:
     op=self.b[p];p+=1;oper=[]
     if op<128:form=2;code=op&31;types=[2 if op&64 else 1,2 if op&32 else 1]
     elif op<192:
      t=(op>>4)&3;form=0 if t==3 else 1;code=op&15;types=[] if t==3 else [t]
     else:
      form=3 if op&32 else 2;code=op&31;t=self.b[p];p+=1;types=[]
      for shift in (6,4,2,0):
       typ=(t>>shift)&3
       if typ==3:break
       types.append(typ)
     for typ in types:
      v=self.word(p) if typ==0 else self.b[p];p+=2 if typ==0 else 1;oper.append((typ,v))
     if form==0 and code in (2,3):
      strings.add(p);self.text(p);p=self.ends[p]
     if form==1 and code in (7,13) and oper[0][0]!=2:
      strings.add(oper[0][1]*(2 if code==13 else 1))
     if form==3 and code==0 and oper and oper[0][0]!=2 and oper[0][1]:
      r=2*oper[0][1]
      if r<len(self.b) and self.b[r]<=15:queue.append(r+1+2*self.b[r])
     store=(form==2 and code in store2) or (form==1 and code in (1,2,3,4,14,15)) or (form==3 and code in (0,7))
     if store:p+=1
     branch=(form==2 and code in branch2) or (form==1 and code in (0,1,2)) or (form==0 and code in (5,6,13))
     if branch:
      v=self.b[p];p+=1
      if v&64:off=v&63
      else:
       off=((v&63)<<8)|self.b[p];p+=1
       if off&8192:off-=16384
      if off not in (0,1):queue.append(p+off-2)
     if form==1 and code==12:
      if oper[0][0]!=2:
       off=oper[0][1];off=off-65536 if off&32768 else off;queue.append(p+off-2)
      break
     if (form==0 and code in (0,1,3,8,10)) or (form==1 and code==11):break
    except (IndexError,ValueError) as e:
     errors.append({'address':start,'error':str(e)});break
  return strings,errors,len(seen)

def extract(b,source):
 d=Decoder(b);matches={};sourcekeys={norm(x['en']) for x in source};sourcekeys.discard('')
 # Packed addresses are even; inline strings may start at any byte.
 for a in range(64,len(b)-1):
  try:
   s=d.text(a)
   if norm(s) in sourcekeys:matches[a]=s
  except (ValueError,IndexError):pass
 used,errors,instructions=d.code_strings()
 objects=d.word(10)+62
 first_property=d.word(objects+7)
 object_count=min(255,(first_property-objects)//9)
 for i in range(1,object_count+1):
  entry=objects+(i-1)*9
  if entry+8>=len(b):break
  prop=d.word(entry+7)
  if prop<objects or prop>=len(b):break
  if b[prop]:used.add(prop+1)
 for a in used:
  try:matches[a]=d.text(a)
  except (ValueError,IndexError):pass
 return [{'address':a,'en':s,'used':a in used} for a,s in sorted(matches.items())],dict(instructions=instructions,reachable_strings=len(used),decode_errors=errors)

def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('story',type=Path);p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args()
 rows,audit=extract(a.story.read_bytes(),json.loads(a.source.read_text()))
 a.output.write_text(json.dumps(rows,ensure_ascii=False,indent=2)+'\n')
 a.output.with_suffix('.audit.json').write_text(json.dumps(audit,ensure_ascii=False,indent=2)+'\n')
 print(f'{len(rows)} strings; {audit["instructions"]} reachable instructions; {audit["reachable_strings"]} referenced strings; {len(audit["decode_errors"])} decode errors')
if __name__=='__main__':main()
