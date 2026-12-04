local T=DelveText
-- The UI owns the native alternating-slot envelope and full session state.
local S={screen='title',large=false,selected=1,helpPage=1,helpReturn='title',settingsReturn='title',bagIndex=1,
 haveRun=false,savedAvailable=false,newDaily=false,saveOk=true,viewSaved=true,sequence=0,runs=0,wins=0,deepest=0}
local game=M.new()
local screens={title=0,playing=1,pause=2,bag=3,bag_action=4,settings=5,help=6,confirm=7,inspect=8,['end']=9}
local screenNames={[0]='title','playing','pause','bag','bag_action','settings','help','confirm','inspect','end'}
local monsters={'RAT','BAT','SNAKE','GOBLIN','SKELETON','ORC','TROLL','WRAITH','DRAGON'}
local notes={'NOTE_RAT','NOTE_BAT','NOTE_SNAKE','NOTE_GOBLIN','NOTE_SKELETON','NOTE_ORC','NOTE_TROLL','NOTE_WRAITH','NOTE_DRAGON'}
local monsterArt={'rat','bat','snake','goblin','skeleton','orc','troll','wraith','dragon'}
local itemArt={'potion','scroll','sword','armour','torch','gold','amulet'}
local potions={'P_HEAL','P_EXTRA','P_STRENGTH','P_LIFE','P_POISON'}
local scrolls={'S_TELEPORT','S_WEAPON','S_ARMOUR','S_LIGHT','S_MAP','S_SLEEP'}
local colours={'RED','BLUE','GREEN','YELLOW','MURKY'}
local weapons={'DAGGER','SWORD','MACE','AXE','GREATSWORD'}
local armours={'LEATHER','STUDDED','CHAIN','SPLINT','PLATE'}
local eventText={'MSG_ENTER','MSG_WELCOME','MSG_BLOCKED','MSG_DOOR','MSG_STAIRS','MSG_DESCEND','MSG_LAST','MSG_MISS',
 'MSG_HIT','MSG_KILLED','MSG_ENEMY_MISS','MSG_ENEMY_HIT','MSG_STOLEN','MSG_DRAIN','MSG_LOW','MSG_DARK','MSG_GOLD','MSG_TORCH',
 'MSG_PICKED','MSG_FULL','MSG_VICTORY','MSG_DEAD','MSG_LEVEL','MSG_HEAL','MSG_EXTRA','MSG_STRONG','MSG_LIFE','MSG_POISON',
 'MSG_TELEPORT','MSG_WEAPON','MSG_ARMOUR','MSG_LIGHT','MSG_MAP','MSG_SLEEP','MSG_EQUIP','MSG_DROP','MSG_NODROP','MSG_REST','MSG_UNSAFE','MSG_NOSTAIRS','MSG_GIVEUP'}
local function fmt(key,...) return string.format(T[key],...) end
local function u32(n) n=n&0xffffffff;return string.char(n&255,(n>>8)&255,(n>>16)&255,(n>>24)&255) end
local function get32(b,p) if p<1 or p+3>#b then return nil end;local a,c,d,e=b:byte(p,p+3);return a|(c<<8)|(d<<16)|(e<<24) end
local function hash(b,n) local h=2166136261;for i=1,n or #b do h=((h~b:byte(i))*16777619)&0xffffffff end;return h end
local function seal(b) return b..u32(hash(b)) end
local function checked(b) return type(b)=='string' and #b>=8 and hash(b,#b-4)==get32(b,#b-3) end
local function active() return S.haveRun and game:active() end
local function itemName(i)
 local r=game.run;local k,t=i.kind,i.type+1
 if k==0 then return r.knownPotions[t]~=0 and T[potions[t]] or T.UNKNOWN_POTION..' '..T[colours[r.colours[t]+1]] end
 if k==1 then return r.knownScrolls[t]~=0 and T[scrolls[t]] or T.UNKNOWN_SCROLL..' '..string.char(65+r.labels[t]) end
 if k==2 then return T[weapons[t]]..(i.plus>0 and ' +'..i.plus or '') end
 if k==3 then return T[armours[t]]..(i.plus>0 and ' +'..i.plus or '') end
 return T[({'TORCH','GOLD','AMULET'})[k-3]] or ''
end
local function messageText(message)
 if message.event==9 then return T[monsters[message.subject+1]]..': '..T.MSG_KILLED end
 if message.event==18 then return T.MSG_PICKED..' '..itemName({kind=message.subject,type=message.value,plus=0}) end
 local key=eventText[message.event+1];if not key then return '' end
 return string.format(T[key],message.value)
end
local function envelope()
 return seal('DSV'..string.char(1)..u32((S.sequence+1)&0xffffffff)..u32(S.runs)..u32(S.wins)..u32(S.deepest)..game:encode())
end
local function unpackEnvelope(b)
 if type(b)~='string' or #b<24 or #b>8300 or b:sub(1,4)~='DSV'..string.char(1) or not checked(b) then return nil end
 local seq,runs,wins,deepest=get32(b,5),get32(b,9),get32(b,13),get32(b,17)
 if runs>100000000 or wins>runs or deepest>10 then return nil end
 local g=M.decode(b:sub(21,-5));if not g then return nil end
 return {game=g,sequence=seq,runs=runs,wins=wins,deepest=deepest}
end
local lastEnvelope=nil
local function save(force)
 if not S.haveRun then return true end
 local state=game:encode()
 -- Every session is saved by the host. Legacy-compatible slots are only
 -- updated for actual changes or an explicit leaving/restart checkpoint.
 if not force and state==lastEnvelope then S.saveOk=true;return true end
 local b=envelope();local key=((S.sequence+1)&1)==0 and 'delve-a' or 'delve-b'
 S.saveOk=paper.save(key,b)
 if S.saveOk then S.sequence=(S.sequence+1)&0xffffffff;S.savedAvailable=active();lastEnvelope=state end
 return S.saveOk
end
local function loadLegacy()
 local candidates={}
 for _,key in ipairs({'delve-a','delve-b'}) do for _,suffix in ipairs({'','-backup','-temporary'}) do
  local b=paper.load(key..suffix)
  if type(b)=='string' and #b>=24 and #b<=8300 and b:sub(1,4)=='DSV'..string.char(1) then candidates[#candidates+1]={bytes=b,sequence=get32(b,5)} end
 end end
 table.sort(candidates,function(a,b)local delta=(a.sequence-b.sequence)&0xffffffff;return delta>0 and delta<0x80000000 end)
 for _,entry in ipairs(candidates) do
  local chosen=unpackEnvelope(entry.bytes)
  if chosen then
   game=chosen.game;S.sequence=chosen.sequence;S.runs=chosen.runs;S.wins=chosen.wins;S.deepest=chosen.deepest;S.haveRun=true;S.savedAvailable=active();lastEnvelope=game:encode();return
  end
 end
end

local function restore(b)
 if type(b)~='string' or #b<34 or #b>16384 or b:sub(1,4)~='DUI'..string.char(1) or not checked(b) then return false end
 local screen,large,selected,helpPage,helpReturn,settingsReturn,bagIndex,haveRun,newDaily=b:byte(5,13)
 if not screenNames[screen] or large>1 or selected<1 or selected>16 or helpPage<1 or helpPage>4 or
  not screenNames[helpReturn] or not screenNames[settingsReturn] or bagIndex<1 or bagIndex>12 or haveRun>1 or newDaily>1 then return false end
 local seq,runs,wins,deepest=get32(b,14),get32(b,18),get32(b,22),get32(b,26)
 if not deepest or runs>100000000 or wins>runs or deepest>10 then return false end
 local length=b:byte(30)|(b:byte(31)<<8);if length>8192 or #b<32+length+4 then return false end
 local g=nil;if haveRun==1 then g=M.decode(b:sub(32,31+length));if not g then return false end elseif length~=0 then return false end
 local p=32+length;local count=b:byte(p);if not count or count>4 or #b~=p+count*9+4 then return false end
 local messages={};p=p+1
 for i=1,count do
  local event=b:byte(p);local value=get32(b,p+1);local subject=get32(b,p+5);if event>40 or subject>255 or (event==9 and subject>8) or (event==18 and (subject>6 or value>(subject==1 and 5 or 4))) then return false end
  if value>=0x80000000 then value=value-0x100000000 end
  messages[#messages+1]={event=event,value=value,subject=subject};p=p+9
 end
 if haveRun==1 and screenNames[screen]=='bag_action' and bagIndex>#g.run.bag then return false end
 if haveRun==0 and screenNames[screen]~='title' and screenNames[screen]~='help' and screenNames[screen]~='settings' then return false end
 if haveRun==1 and not g:active() and (screenNames[screen]=='playing' or screenNames[screen]=='pause' or screenNames[screen]=='bag' or screenNames[screen]=='bag_action' or screenNames[screen]=='inspect') then return false end
 if g then game=g;game.messages=messages end
 S.screen=screenNames[screen];S.large=large==1;S.selected=selected;S.helpPage=helpPage;S.helpReturn=screenNames[helpReturn];S.settingsReturn=screenNames[settingsReturn]
 S.bagIndex=bagIndex;S.haveRun=haveRun==1;S.newDaily=newDaily==1;S.sequence=seq;S.runs=runs;S.wins=wins;S.deepest=deepest;S.savedAvailable=active()
 lastEnvelope=S.haveRun and game:encode() or nil;return true
end
function serialize()
 local payload=S.haveRun and game:encode() or '';local messages=S.haveRun and game.messages or {}
 local b='DUI'..string.char(1,screens[S.screen],S.large and 1 or 0,S.selected,S.helpPage,screens[S.helpReturn],screens[S.settingsReturn],S.bagIndex,S.haveRun and 1 or 0,S.newDaily and 1 or 0)..u32(S.sequence)..u32(S.runs)..u32(S.wins)..u32(S.deepest)..string.char(#payload&255,#payload>>8)..payload..string.char(#messages)
 for _,m in ipairs(messages) do b=b..string.char(m.event)..u32(m.value)..u32(m.subject) end
 return seal(b)
end
function init(saved,resume)
 game=M.new();S.screen='title';S.large=false;S.selected=1;S.helpPage=1;S.helpReturn='title';S.settingsReturn='title';S.bagIndex=1
 S.haveRun=false;S.savedAvailable=false;S.newDaily=false;S.saveOk=true;S.viewSaved=true;S.sequence=0;S.runs=0;S.wins=0;S.deepest=0;lastEnvelope=nil
 local view=paper.load('delve-view');if view=='1' then S.large=true end
 if not restore(saved) then
  game=M.new();S.haveRun=false;S.sequence=0;S.runs=0;S.wins=0;S.deepest=0;loadLegacy();S.screen=resume and S.savedAvailable and 'playing' or 'title'
 end
 if not resume then S.screen='title';S.selected=1 end
end
local function leave() if save(true) then paper.exit() end end
local function newGame(daily)
 if S.haveRun and not save(true) then return end
 local day=daily and paper.date() or 0
 if daily and day==0 then S.helpReturn='title';S.helpPage=4;S.screen='help';return end
 local seed=daily and day or (paper.seed()~(S.runs*7919))&0xffffffff
 local next=M.new();next:start(seed,day);game=next;S.haveRun=true;S.runs=math.min(100000000,S.runs+1);S.deepest=math.max(S.deepest,1)
 S.screen='playing';S.selected=1;lastEnvelope=nil;save(true)
end
local function changed(force)
 S.deepest=math.max(S.deepest,game.run.depth)
 if not game:active() then if game.run.won~=0 then S.wins=math.min(S.runs,S.wins+1) end;S.screen='end';S.selected=1;save(true)
 elseif force or game.run.turns%10==0 then save(false) end
end
local function titleItems()
 local items={};if S.savedAvailable then items[#items+1]=T.CONTINUE end
 for _,text in ipairs({T.NEW,T.DAILY,T.SETTINGS,T.HELP,T.EXIT}) do items[#items+1]=text end;return items
end
local pauseItems={T.TITLE_MENU,T.RESUME,T.BAG,T.DESCEND,T.INSPECT,T.WAIT,T.REST,T.SETTINGS,T.HELP}
local function visibleMonsters()
 local result={};if not S.haveRun then return result end
 for _,monster in ipairs(game.run.monsters) do if game.run.visible[M.index(monster.x,monster.y)]~=0 then result[#result+1]=monster end end
 return result
end
local function countItems()
 if S.screen=='title' then return #titleItems() end
 if S.screen=='pause' then return #pauseItems end
 if S.screen=='bag' then return math.max(1,#game.run.bag) end
 if S.screen=='bag_action' then return 3 end
 if S.screen=='inspect' then return math.max(1,#visibleMonsters()) end
 return 2
end
local function activate()
 if S.screen=='title' then
  local n=S.selected;if S.savedAvailable then if n==1 then S.screen='playing';return end;n=n-1 end
  if n<=2 then S.newDaily=n==2;if S.newDaily and paper.date()==0 then S.helpReturn='title';S.helpPage=4;S.screen='help'
   elseif S.savedAvailable then S.screen='confirm';S.selected=2 else newGame(S.newDaily) end
  elseif n==3 then S.settingsReturn='title';S.screen='settings';S.selected=1
  elseif n==4 then S.helpReturn='title';S.helpPage=1;S.screen='help';S.selected=1
  else leave() end
 elseif S.screen=='confirm' then if S.selected==1 then newGame(S.newDaily) else S.screen='title';S.selected=1 end
 elseif S.screen=='end' then if S.selected==1 then newGame(false) else S.screen='title';S.selected=1 end
 elseif S.screen=='bag' then if #game.run.bag>0 then S.bagIndex=S.selected;S.selected=1;S.screen='bag_action' end
 elseif S.screen=='bag_action' then
  if S.selected==3 then S.screen='bag';S.selected=S.bagIndex;return end
  if S.selected==1 then game:useItem(S.bagIndex) else game:dropItem(S.bagIndex) end;S.screen='playing';changed(false)
 elseif S.screen=='inspect' then S.screen='playing'
 elseif S.screen=='pause' then
  local n=S.selected;S.selected=1
  if n==1 then if save(true) then S.screen='title' end
  elseif n==2 then S.screen='playing'
  elseif n==3 then S.screen='bag'
  elseif n==4 then S.screen='playing';game:descend();changed(true)
  elseif n==5 then S.screen='inspect'
  elseif n==6 then S.screen='playing';game:wait();changed(false)
  elseif n==7 then S.screen='playing';if game:beginRest() then paper.again() else changed(false) end
  elseif n==8 then S.settingsReturn='pause';S.screen='settings'
  else S.helpReturn='pause';S.helpPage=1;S.screen='help' end
 end
end
function event(key)
 if game.restCount~=nil then
  if key=='tick' then if game:restTick() then paper.again() else changed(true) end;return end
  game:cancelRest();changed(true)
 end
 if key=='long_back' then leave();return end
 if S.screen=='playing' then
  if key=='up' then game:step(0,-1);changed(false)
  elseif key=='down' then game:step(0,1);changed(false)
  elseif key=='left' then game:step(-1,0);changed(false)
  elseif key=='right' then game:step(1,0);changed(false)
  elseif key=='confirm' then S.screen='bag';S.selected=1;save(true)
  elseif key=='back' then S.screen='pause';S.selected=1;save(true) end
  return
 end
 if S.screen=='settings' then
  if key=='back' then S.screen=S.settingsReturn;S.selected=1
  elseif key=='confirm' then S.large=not S.large;S.viewSaved=paper.save('delve-view',S.large and '1' or '0') end;return
 end
 if S.screen=='help' then
  if key=='back' then S.screen=S.helpReturn;S.selected=1
  elseif key=='up' or key=='left' then S.helpPage=(S.helpPage+2)%4+1
  elseif key=='down' or key=='right' or key=='confirm' then S.helpPage=S.helpPage%4+1 end;return
 end
 if key=='back' then
  if S.screen=='title' or S.screen=='end' then leave();return
  elseif S.screen=='bag_action' then S.screen='bag';S.selected=S.bagIndex
  elseif S.screen=='confirm' then S.screen='title';S.selected=1
  else S.screen='playing';S.selected=1 end;return
 end
 local count=countItems();S.selected=math.max(1,math.min(S.selected,count))
 if key=='up' or key=='left' then S.selected=(S.selected+count-2)%count+1
 elseif key=='down' or key=='right' then S.selected=S.selected%count+1
 elseif key=='confirm' then activate() end
end

-- Conservative wrapping mirrors the built-in menu spacing at every UI size.
local function wrap(text,columns)
 local result={};for paragraph in (text..'\n'):gmatch('(.-)\n') do
  local line='';local count=0
  for word in paragraph:gmatch('%S+') do local n=utf8.len(word) or #word
   if count>0 and count+1+n>columns then result[#result+1]=line;line='';count=0 end
   line=line..(count>0 and ' ' or '')..word;count=count+(count>0 and 1 or 0)+n
  end
  if line~='' then result[#result+1]=line elseif paragraph=='' then result[#result+1]='' end
 end;return result
end
local function truncate(text,columns)
 if (utf8.len(text) or #text)<=columns then return text end
 return text:sub(1,(utf8.offset(text,columns) or #text)-1)..'…'
end
local function menuLabel(text,width)
 if paper.text_width(text,2)<=width then return text end
 local out='';for _,cp in utf8.codes(text)do local next=out..utf8.char(cp);if paper.text_width(next..'…',2)>width then break end;out=next end
 return out..'…'
end
local function list(title,items,width,height,subtitle)
 paper.header(title);local y=110
 if subtitle then
  local lines=wrap(subtitle,math.max(16,(width-40)//11));for i=1,math.min(#lines,3) do paper.text(20,y,lines[i],3,false);y=y+paper.line_height(3) end;y=y+10
 end
 local pitch=math.max(42,paper.line_height(2)+18);local page=math.max(1,(height-56-y)//pitch);S.selected=math.max(1,math.min(S.selected,#items))
 local first=((S.selected-1)//page)*page+1
 for i=first,math.min(#items,first+page-1) do
  local rowY=y+(i-first)*pitch;local focused=i==S.selected
  paper.rect(16,rowY,width-32,pitch-5,focused,false,2)
  paper.text(28,rowY+7,menuLabel(items[i],width-60),2,focused)
 end
 paper.hints(T.BACK,T.SELECT,T.UP,T.DOWN)
end

local function sprite(name,x,y,size) paper.bitmap(x,y,size,art[name]) end
local function drawGame(width,height)
 local r=game.run;local font=S.large and 5 or 3;local pitch=S.large and 28 or 24
 local y=S.large and 18 or 12
 paper.text(12,y,truncate(fmt('STATUS',r.depth,r.level,r.gold),math.max(16,(width-24)//(S.large and 13 or 11))),font,false);y=y+pitch+3
 local hp=math.max(0,math.min(r.hp,r.maxHp));local maxHp=math.max(1,r.maxHp)
 local health=fmt('HP_VALUE',hp,maxHp);local torch=fmt('TORCH_VALUE',r.torch)
 paper.text(12,y,health,font,false)
 local healthWidth=(utf8.len(health) or #health)*(S.large and 13 or 11)
 local barX=12+healthWidth+8;local barW=math.min(64,width-barX-8-12-(utf8.len(torch) or #torch)*(S.large and 13 or 11))
 if barW>=20 then
  local bh=S.large and 10 or 8;paper.rect(barX,y+8,barW,bh,false,false,1)
  local fill=(barW-4)*hp//maxHp;if fill>0 then paper.rect(barX+2,y+10,fill,bh-4,true,false) end
  paper.text(barX+barW+8,y,torch,font,false)
 else y=y+pitch+3;paper.text(12,y,torch,font,false) end
 y=y+pitch+5
 local msgHeight=pitch*3+12;local available=height-44-msgHeight-y-8
 local cell=math.max(16,math.min(S.large and 48 or 40,width//10));local cols=math.min(15,width//cell);local rows=math.max(1,math.min(19,available//cell))
 local cameraX=math.max(0,math.min(r.x-cols//2,15-cols));local cameraY=math.max(0,math.min(r.y-rows//2,19-rows))
 local ox=(width-cols*cell)//2;local oy=y
 for cy=0,rows-1 do for cx=0,cols-1 do
  local x,yy=cameraX+cx,cameraY+cy;local i=M.index(x,yy);local px,py=ox+cx*cell,oy+cy*cell;local tile=game:tile(x,yy)
  if r.seen[i]==0 then paper.line(px+cell//2,py+cell//2,px+cell//2+1,py+cell//2,1)
  elseif tile==0 then
   local edge=false;for dy=-1,1 do for dx=-1,1 do if game:tile(x+dx,yy+dy)~=0 then edge=true end end end
   if edge then
    local stroke=S.large and 2 or 1
    for n=0,2 do paper.line(px,py+n*cell//3,px+cell-1,py+n*cell//3,stroke) end
    paper.line(px+cell//2,py,px+cell//2,py+cell//3,stroke)
    paper.line(px,py+cell//3,px,py+2*cell//3,stroke)
    paper.line(px+cell//2,py+2*cell//3,px+cell//2,py+cell-1,stroke)
   end
  else
   local tileArt=tile==2 and 'door' or tile==3 and 'open_door' or tile==4 and 'stairs' or nil
   if tileArt then sprite(tileArt,px+2,py+2,cell-4) elseif r.visible[i]~=0 then paper.rect(px+cell//2,py+cell//2,2,2,true,false) end
   local item=game:itemAt(x,yy);if item>0 then sprite(itemArt[r.items[item].kind+1],px+2,py+2,cell-4) end
   local enemy=game:monsterAt(x,yy)
   if enemy>0 and r.visible[i]~=0 then
    paper.rect(px+1,py+1,cell-2,cell-2,true,true);sprite(monsterArt[r.monsters[enemy].kind+1],px+2,py+2,cell-4)
    if r.monsters[enemy].awake==0 or r.monsters[enemy].sleep>0 then paper.text(px,py,'z',3,false) end
   end
   if x==r.x and yy==r.y then paper.rect(px+1,py+1,cell-2,cell-2,true,true);sprite('hero',px+2,py+2,cell-4);paper.rect(px+1,py+1,cell-2,cell-2,false,false,1) end
  end
 end end
 local my=oy+rows*cell+5;paper.line(0,my-2,width-1,my-2,1)
 local lines={};for _,message in ipairs(game.messages) do for _,line in ipairs(wrap(messageText(message),math.max(16,(width-24)//(S.large and 13 or 11)))) do lines[#lines+1]=line end end
 if not S.saveOk then lines=wrap(T.SAVE_ERROR,math.max(16,(width-24)//(S.large and 13 or 11))) end
 for i=math.max(1,#lines-2),#lines do paper.text(12,my,lines[i],font,false);my=my+pitch end
 paper.hints(T.MENU,T.BAG,T.LEFT,T.RIGHT)
end
function render(width,height)
 if S.screen=='playing' then drawGame(width,height)
 elseif S.screen=='title' then list(T.TITLE,titleItems(),width,height,fmt('STATS',S.runs,S.wins,S.deepest))
 elseif S.screen=='pause' then list(T.MENU,pauseItems,width,height)
 elseif S.screen=='settings' then list(T.SETTINGS,{T.SCALE..': '..(S.large and T.LARGE or T.NORMAL)},width,height,S.viewSaved and T.SCALE_HELP or T.SCALE_SAVE_ERROR)
 elseif S.screen=='bag' then
  local items={};for _,item in ipairs(game.run.bag) do items[#items+1]=itemName(item) end;if #items==0 then items[1]=T.EMPTY_BAG end
  list(T.BAG,items,width,height,fmt('EQUIPMENT',game:attackLow(),game:attackHigh(),game:defence())..' '..T.DROP_HINT)
 elseif S.screen=='bag_action' then list(T.BAG,{T.USE,T.DROP,T.BACK},width,height,itemName(game.run.bag[S.bagIndex]))
 elseif S.screen=='confirm' then list(T.NEW_CONFIRM,{T.NEW,T.CANCEL},width,height,T.LOSE_RUN)
 elseif S.screen=='inspect' then
  local enemies=visibleMonsters();if #enemies==0 then list(T.INSPECT,{T.NO_ENEMIES},width,height)
  else
   S.selected=math.max(1,math.min(S.selected,#enemies));local enemy=enemies[S.selected];local rule=M.rule(enemy.kind)
   local names={};for _,monster in ipairs(enemies) do names[#names+1]=T[monsters[monster.kind+1]] end
   list(T.INSPECT,names,width,height,fmt('ENEMY_INFO',enemy.hp,rule.hp,rule.lo,rule.hi)..' '..T[notes[enemy.kind+1]])
  end
 elseif S.screen=='help' then
  paper.header(T.HELP);paper.text(20,112,fmt('PAGE',S.helpPage,4),3,false)
  local lines=wrap(T['HELP_'..S.helpPage],math.max(16,(width-40)//17));local y=150
  for i=1,math.min(#lines,(height-200)//36) do paper.text(20,y,lines[i],2,false);y=y+36 end
  paper.hints(T.BACK,T.NEXT,T.UP,T.DOWN)
 else list(game.run.won~=0 and T.WON or T.LOST,{T.NEW,T.TITLE_MENU},width,height,fmt('END_STATS',game.run.depth,game.run.turns,game.run.gold,game.run.kills)) end
end
