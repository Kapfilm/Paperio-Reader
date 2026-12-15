#!/usr/bin/env python3
"""Build checked, story-specific Russian Zork II UI resources from official ZIL."""
import argparse
import hashlib
import json
import re
from pathlib import Path
from extract_zork_strings import Decoder, norm

ROOT = Path(__file__).resolve().parents[1]

def forms(text):
    """Read balanced angle forms without interpreting delimiters inside strings."""
    tokens = re.findall(r'"(?:\\.|[^"\\])*"|[<>()]|[^\s<>()"]+', text)
    def parse(i):
        opening = tokens[i]; closing = '>' if opening == '<' else ')'
        result = []; i += 1
        while i < len(tokens) and tokens[i] != closing:
            if tokens[i] in ('<', '('):
                child, i = parse(i); result.append(child)
            else: result.append(tokens[i]); i += 1
        if i == len(tokens): raise ValueError('Unbalanced source form')
        return result, i + 1
    def objects(form):
        if len(form)>1 and form[0] in ('OBJECT','ROOM'):
            yield form
        else:
            for child in form:
                if isinstance(child,list): yield from objects(child)
    i = 0
    while i < len(tokens):
        if tokens[i] in ('<', '('):
            result, i = parse(i)
            yield from objects(result)
        else: i += 1

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('/private/tmp/paperio-zork2-source'))
    parser.add_argument('--locale', type=Path, default=ROOT/'game-store/locales/zork2-ru')
    args = parser.parse_args()
    story = (ROOT/'game-store/packages/zork2.z3').read_bytes()
    decoder = Decoder(story)
    metadata = dict(release=decoder.word(2), serial=story[18:24].decode('ascii'), checksum=decoder.word(28), sha256=hashlib.sha256(story).hexdigest())
    assert (metadata['release'],metadata['serial'],metadata['checksum']) == (63,'860811',17554)
    rows = []
    for name in ['reused.json','translation-1.json','translation-2.json','translation-3.json']:
        rows.extend(json.loads((args.locale/name).read_text()))
    translated = {int(row['id'].split(':')[-1]):row['ru'] for row in rows}
    by_text = {norm(row['en']):row['ru'] for row in rows if row['ru'].strip()}
    def tr(text):
        key = norm(text)
        if key not in by_text: raise ValueError('Missing translation: '+repr(text))
        return by_text[key].strip()
    definitions = {}
    for path in [args.source/'gglobals.zil',args.source/'2dungeon.zil']:
        for form in forms(path.read_text()):
            if len(form)>1 and form[0] in ('OBJECT','ROOM'):
                definitions[form[1]] = (form[0], {x[0]:x[1:] for x in form[2:] if isinstance(x,list) and x})
    zap = (args.source/'zork2dat.zap').read_text()
    constants = {k:int(v) for k,v in re.findall(r'^\s*([A-Z?][A-Z0-9?_-]*)=(\d+)\s*$',zap,re.M)}
    order = re.findall(r'^\s*\.OBJECT\s+([^,\s]+)', zap, re.M)
    ids = {name:i+1 for i,name in enumerate(order)}
    assert len(ids)==251 and order[:2]==['ROUND-BUTTON','VAULT']
    assert set(ids) <= set(definitions), sorted(set(ids)-set(definitions))
    layout = json.loads((args.locale/'map-layout.json').read_text())
    assert layout['schema']==1 and layout['coordinateSpace']=='logical-grid'
    assert all(layout['story'][key]==metadata[key] for key in ('release','serial','checksum'))
    layout_by_id={room['id']:room for room in layout['rooms']}
    room_ids={oid for name,oid in ids.items() if definitions[name][0]=='ROOM'}
    assert len(layout_by_id)==len(layout['rooms']) and set(layout_by_id)==room_ids
    assert len({(r['x'],r['y']) for r in layout['rooms']})==len(room_ids)
    shape_ids={'rectangle':0,'round':1,'angled':2}
    for room in layout['rooms']:
        assert ids[room['symbol']]==room['id']
        assert room['shape'] in shape_ids
        assert all(type(room[axis]) is int and -256<=room[axis]<=256 for axis in ('x','y'))
    table = decoder.word(10)+62
    titles = {}
    for name, oid in ids.items():
        prop = decoder.word(table+(oid-1)*9+7)
        if story[prop]:
            title = decoder.text(prop+1)
            if name in definitions and 'DESC' in definitions[name][1]:
                expected = definitions[name][1]['DESC'][0][1:-1]
                assert norm(title)==norm(expected),(name,title,expected)
            ru = translated.get(prop+1) or by_text.get(norm(title))
            if not ru or not ru.strip(): raise ValueError('Missing title: '+name+' '+repr(title))
            titles[name] = ru.strip()
    dictionary = decoder.word(8)
    start = dictionary+1+story[dictionary]
    size = story[start]; count = decoder.word(start+1)
    vocab = {decoder.text(start+3+i*size).lower() for i in range(count)}
    def known(word): return word.lower()[:6] in vocab
    base = json.loads((ROOT/'game-store/apps/zork1-ru/data.json').read_text())
    old_commands = json.loads((ROOT/'game-store/locales/zork1-ru/commands.json').read_text())
    commands = {k:v for k,v in old_commands.items() if known(k)}
    labels = {k:v for k,v in base['labels'].items() if all(known(w) for w in k.split())}
    nouns=[]; places=[]
    for name,oid in ids.items():
        if name not in definitions: continue
        kind, attrs = definitions[name]
        if kind=='ROOM':
            assert name in titles,name
            room=layout_by_id[oid]
            places.append([oid,room['x'],room['y'],0,titles[name]])
        elif attrs.get('SYNONYM') and 'DESC' in attrs:
            syn=[x.lower() for x in attrs['SYNONYM']]
            adjectives=[x.lower() for x in attrs.get('ADJECTIVE',[])]
            desc=attrs.get('DESC',['""'])[0][1:-1].lower()
            adjective=next((x for x in adjectives if re.search(r'\b'+re.escape(x)+r'\b',desc)),None)
            word=(adjective+' ' if adjective else '')+syn[0]
            assert all(known(w) for w in word.split()),(name,word)
            ru=titles.get(name)
            if ru is None:
                ru=tr(desc) if desc else None
            if not ru: raise ValueError('No Russian noun label '+name)
            nouns.append([oid,word]); labels[word]=ru; commands[word]=ru
            for w in syn+adjectives:
                if known(w) and w not in commands: commands[w]=ru
    excluded={'odysseus','exorcise','inflate','deflate','launch','plug','pray','ring','wind','squeeze'}
    actions=[a for a in base['actions'] if a[0] not in excluded and all(known(w) for w in a[0].split())]
    additions=[['answer','Ответить',3],['tell','Сказать',3],['look through','Посмотреть сквозь',1],['lift','Поднять',1],['point','Направить',3],['pay','Заплатить',3],['strike','Ударить',0],['land','Приземлиться',2],['spray','Опрыскать',1],['robot,','Команда роботу',3],['demon,','Команда демону',3]]
    for a in additions:
        if a[0] not in {x[0] for x in actions} and all(known(w.rstrip(',')) for w in a[0].split()): actions.append(a)
    custom={'well':'Колодец','answer':'ответить','tell':'сказать','point':'направить','pay':'заплатить','land':'приземлиться','spray':'опрыскать','through':'сквозь','under':'под','around':'вокруг','out':'наружу','up':'вверх','down':'вниз','fumble':'Неловкость','freeze':'Замри','fierce':'Ярость','fence':'Ограда','fear':'Страх','float':'Левитация','fall':'Падение','filch':'Кража','free':'Свобода','fry':'Испепеление','fudge':'Помадка','fantasize':'Фантазия','fluoresce':'Свечение','feeble':'Слабость','frobizz':'Фробизз','frobozz':'Фробозз','fweep':'Фвип','foobar':'Фубар'}
    for k,v in custom.items():
        if known(k): commands[k]=v; labels[k]=v
    for word,label,page in actions: commands[word]=label
    links=base['links']+[ ['through','сквозь'],['into','внутрь'],['out','наружу'],['up','вверх'],['down','вниз'],['around','вокруг'] ]
    links=[x for x in links if known(x[0])]
    for k,v in links: commands[k]=v; labels[k]=v
    grammar=[g for g in base['grammar'] if g[0] in {a[0] for a in actions}]
    grammar += [['wave','at',False],['rub','with',False],['point','at',True],['pay','with',True],['tell','about',False],['look through','at',False]]
    grammar=[g for g in grammar if known(g[1]) and g[0] in {a[0] for a in actions}]
    scope={key:constants[symbol] for key,symbol in [('invisible','INVISIBLE'),('open','OPENBIT'),('transparent','TRANSBIT'),('on','ONBIT'),('actor','ACTORBIT'),('weapon','WEAPONBIT'),('localProperty','P?GLOBAL'),('pseudoProperty','P?PSEUDO')]}
    scope.update(player=ids['ADVENTURER'],rooms=ids['ROOMS'],localGlobals=ids['LOCAL-GLOBALS'],globals=ids['GLOBAL-OBJECTS'],maxObject=len(ids))
    # The riddle answer must be available in that room, even though the physical
    # well is a local global of the well rooms rather than of the riddle room.
    scope['priorityObject']=0
    scope['extraWords']=[[ids['RIDDLE-ROOM'],'well','Колодец (ответ)'],[0,'me','Мне / себе'],[0,'all','Всё']]
    for token,label in [('feeble','Слабость'),('fumble','Неловкость'),('fear','Страх'),('filch','Кража'),('freeze','Замри'),('fall','Падение'),('fry','Испепеление'),('fluoresce','Свечение'),('ferment','Брожение'),('fierce','Ярость'),('float','Левитация'),('fireproof','Огнестойкость'),('fence','Ограда'),('fudge','Помадка'),('fantasize','Фантазия')]:
        if known(token):
            scope['extraWords'].append([0,token,label,ids['WAND']]);commands[token]=label;labels[token]=label
    commands['me']='Мне / себе';labels['me']='Мне / себе'

    score_source=(args.source/'2actions.zil').read_text().split('<ROUTINE V-SCORE',1)[1].split('<ROUTINE JIGS-UP',1)[0]
    ranks=[[0,tr('Beginner')]]
    for operator,threshold,title in re.findall(r'<(EQUAL\?|G\?) ,SCORE (\d+)> <TELL \"([^\"]+)\">',score_source):
        ranks.append([int(threshold)+(operator=='G?'),tr(title)])
    ranks.sort()
    assert [r[0] for r in ranks]==[0,41,81,161,241,321,361,400]
    bounds=[min(p[1] for p in places)-2,min(p[2] for p in places)-2,max(p[1] for p in places)+2,max(p[2] for p in places)+2]
    shapes=[[oid,shape_ids[layout_by_id[oid]['shape']]] for oid in sorted(room_ids)]
    data=dict(schema=1,story=metadata,atlas=dict(dynamic=True,reference=True,houseBounds=[-100,-100,100,100],houseLabel=[0,0],houseShort='Зорк II',houseLong='Подземный мир',areas=[['Подземный мир',bounds],['Пещеры',bounds],['Вулкан',bounds],['Волшебник',bounds]],places=places,shapes=shapes),nouns=nouns,actions=actions,links=links,labels=labels,grammar=grammar,scope=scope,rewards=dict(maxScore=400,ranks=ranks),routes=[])
    assert len(actions)<=128 and len(labels)<=512 and len(commands)<=1024
    assert all(v.strip() and re.search('[А-Яа-яЁё]',v) for v in commands.values())
    target=ROOT/'game-store/apps/zork2-ru/data.json'; target.parent.mkdir(parents=True,exist_ok=True)
    target.write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n')
    (args.locale/'commands.json').write_text(json.dumps(dict(sorted(commands.items())),ensure_ascii=False,indent=2)+'\n')
    print(f'{len(ids)} verified objects; {len(places)} rooms; {len(nouns)} nouns; {len(actions)} actions; {len(labels)} labels; {len(commands)} command labels')
if __name__=='__main__': main()
