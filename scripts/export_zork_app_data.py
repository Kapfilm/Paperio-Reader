#!/usr/bin/env python3
"""Export the complete app-owned Zork resources from build-time sources.

These inputs are intentionally outside src. Device builds contain the resource
loader and shared interpreter, but no compiled Zork atlas/vocabulary tables.
"""
from pathlib import Path
import json
import re

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'game-store/apps/zork1-ru/source'

def section(name, start, end):
    text = (SOURCE / name).read_text()
    return text.split(start, 1)[1].split(end, 1)[0]

def build():
    atlas = (SOURCE / 'Zork1Atlas.h').read_text()
    places = [[int(i), int(x), int(y), int(a), label] for i,x,y,a,label in re.findall(r'\{(\d+),\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*"([^"]+)"\}', atlas)]
    nouns = [[int(i), word] for i,word in re.findall(r'\{(\d+),\s*"([^"]+)"\}', (SOURCE / 'Zork1CommandObjects.h').read_text())]
    actions = [[word,label,int(page)] for word,label,page in re.findall(r'\{"([^"]+)","([^"]+)",(\d+)\}', section('ZorkCommandActions.h','Actions[]={','};'))]
    links = [list(pair) for pair in re.findall(r'\{"([^"]+)","([^"]+)"\}', section('ZorkCommandActions.h','Links[]={','};'))]
    labels = dict(re.findall(r'\{"([^"]+)",\s*"([^"]+)"\}', section('ZorkCommandVocabulary.h','corrections[] = {','};')))
    labels.update(dict(re.findall(r'out\["([^"]+)"\]="([^"]+)"', (SOURCE / 'ZorkCommandActions.h').read_text())))
    grammar = [['put','in',True], ['give','to',True], ['tie','to',True]]
    grammar += [[v,'with',True] for v in ('attack','unlock','lock','turn','dig','inflate','plug','cut','burn','break')]
    grammar += [[v,'with',False] for v in ('light','fill','turn on','brush')]
    grammar += [[v,link,False] for v,link in (('squeeze','on'),('throw','at'),('pour','in'))]
    renderer = (SOURCE / 'ZorkMapRenderer.h').read_text()
    routes = [[int(a),int(b),[[int(x),int(y)] for x,y in re.findall(r'\{(\d+),(\d+)\}',points)]] for a,b,points in re.findall(r'exterior\((\d+),(\d+),\{(.*?)\}\)',renderer)]
    names = re.findall(r'"([^"]+)"', section('ZorkRewards.h','names[]={','};'))
    result = {
      'schema':1,
      'story':{'release':119,'serial':'880429','checksum':48964,'sha256':'37084966477dff679282de42974b2077156b1bd68fad92a65d4ea94d8eb64d79'},
      'atlas':{'places':places,'houseBounds':[309,396,533,601],'houseLabel':[350,420],'houseShort':'ДОМ','houseLong':'БЕЛЫЙ ДОМ',
       'areas':[['Дом и лес',[100,70,1040,790]],['Подземелье',[120,275,1100,1625]],['Лабиринт',[30,105,580,655]],['Угольная шахта',[790,80,1100,550]]]},
      'nouns':nouns,'actions':actions,'links':links,'labels':labels,'grammar':grammar,
      'scope':{'invisible':7,'open':11,'transparent':12,'on':19,'actor':30,'weapon':29,'player':44,'rooms':39,'localGlobals':48,'globals':61,'maxObject':250,'localProperty':5,'pseudoProperty':4},
      'rewards':{'maxScore':350,'ranks':list(map(list,zip((0,26,51,101,201,301,331,350),names)))},'routes':routes,
      'attribution':'Room coordinates follow PaulloDEC Zork I vector redraw, June 2026; https://www.reddit.com/r/zork/comments/1liy1kg/ . Russian labels and bindings by Paperio.'
    }
    assert len(places)==110 and len(nouns)>100 and len(actions)==76 and len(links)==12 and len(routes)==4 and len(names)==8
    return result

if __name__ == '__main__':
    path=ROOT/'game-store/apps/zork1-ru/data.json'
    path.write_text(json.dumps(build(),ensure_ascii=False,indent=2)+'\n')
    print(path)
