local T=CaseText
local S={screen='playing',focus='grid',selected=0,clue=0,tabCursor=0,cluePopup=false,popupLine=0,helpLine=0,
 victoryPopup=false,victoryChoice=0,victoryAnnounced=false,message='',saveFailed=false}
local game=M.new()
local screens={playing=0,menu=1,clues=2,tables=3,levels=4,rules=5,restart=6}
local screenNames={[0]='playing','menu','clues','tables','levels','rules','restart'}
local focuses={grid=0,clues=1,tabs=2};local focusNames={[0]='grid','clues','tabs'}
local levels={T.EASY,T.MEDIUM,T.HARD}
local menu={T.CONTINUE,T.CLUES,T.TABLES,T.UNDO,T.CHECK,T.HINT,T.NEXT,T.PREVIOUS,T.LEVEL,T.RESTART,T.RULES,T.EXIT}
local Text={}
local function fill(pattern,values)
 local i=0;return (pattern:gsub('%%s',function()i=i+1;return values[i] or '' end))
end
local function theme(p)return CaseThemes[p.theme+1]end
local function natural(p,g)return theme(p).natural[p.groups[g+1].kind]end
function Text.themeTitle(p)return theme(p).title end
function Text.themeStory(p)return theme(p).story end
function Text.category(p,g)return g==0 and T.NAME or theme(p).categories[p.groups[g+1].kind]end
function Text.item(p,g,s)
 local i=p.groups[g+1].items[s+1]+1
 return g==0 and theme(p).names[i] or theme(p).items[p.groups[g+1].kind][i]
end
local function person(p,e)return natural(p,e.group).items[p.groups[e.group+1].items[e.slot+1]+1]end
local function subject(p,e)return e.group==0 and Text.item(p,e.group,e.slot) or person(p,e)[1]end
local function predicate(p,e,negative)
 if e.group==0 then return fill(negative and T.NAT_NAME_NEG or T.NAT_NAME_PRED,{Text.item(p,e.group,e.slot)})end
 return person(p,e)[negative and 3 or 2]
end
function Text.entity(p,e)
 local s=subject(p,e);if s:sub(-1)==',' then s=s:sub(1,-2)end
 if e.group~=0 then local c=utf8.codepoint(s);if c and c>=0x410 and c<=0x42f then s=utf8.char(c+32)..s:sub(utf8.offset(s,2) or #s+1)end end
 return s
end
function Text.clueText(p,c)
 local a,b=c.entities[1],c.entities[2]
 if c.type=='=' or c.type=='!' then if b.group==0 then a,b=b,a end;return subject(p,a)..' '..predicate(p,b,c.type=='!')..'.' end
 if c.type=='e' then return fill(T.NAT_XOR,{subject(p,a)..' '..predicate(p,b),subject(p,a)..' '..predicate(p,c.entities[3])})end
 if c.type=='o' then local first=Text.entity(p,a);if subject(p,a):sub(-1)==',' then first=first..',' end;return fill(T.NAT_PAIR,{first,Text.entity(p,b),predicate(p,c.entities[3]),predicate(p,c.entities[4])})end
 local g=natural(p,c.group);local n=c.difference;local amount=n..' '..g.units[n==1 and 1 or n>=2 and n<=4 and 2 or 3]
 return subject(p,a)..' '..(c.type=='<' and g.less or fill(g.after,{amount}))..' '..Text.entity(p,b)..'.'
end
local function tw(text,font)return paper.text_width and paper.text_width(text,font) or (utf8.len(text) or #text)*(font==4 and 5 or 10)end
local function lh(font)return paper.line_height and paper.line_height(font) or (font==4 and 12 or font==3 and 24 or 28)end
local function th(font)return paper.text_height and paper.text_height(font) or lh(font)-4 end
local function clamp(n,a,b)return math.max(a,math.min(b,n))end
local function truncate(text,font,width)
 if width<=0 then return '' end;if tw(text,font)<=width then return text end
 local out='';for _,c in utf8.codes(text)do local next=out..utf8.char(c);if tw(next..'…',font)>width then break end;out=next end
 return out..'…'
end
local function wrap(text,font,width,maxLines)
 local result={};local line=''
 local function push()result[#result+1]=line;line=''end
 for paragraph in (text..'\n'):gmatch('(.-)\n')do
  for word in paragraph:gmatch('%S+')do
   if line~='' and tw(line..' '..word,font)>width then push()end
   if tw(word,font)>width then
    for _,cp in utf8.codes(word)do local char=utf8.char(cp);if line~='' and tw(line..char,font)>width then push()end;line=line..char end
   else line=line..(line=='' and '' or ' ')..word end
  end
  if line~='' then push()elseif paragraph=='' then result[#result+1]=''end
 end
 if maxLines and #result>maxLines then
  local short={};for i=1,maxLines do short[i]=result[i]end;short[maxLines]=truncate(short[maxLines]..'…',font,width);return short
 end
 return result
end
local function text(x,y,s,font,bold,white)
 paper.text(x,y,s,font,white or false);if bold then paper.text(x+1,y,s,font,white or false)end
end
local function centred(x,width,y,s,font,bold,white)text(x+math.max(0,(width-tw(s,font))//2),y,s,font,bold,white)end
local function title()return string.format(T.NUMBER_TITLE,game.index+1)end
local function goal()
 local categories={};for g=1,game.puzzle.k-1 do categories[#categories+1]=Text.category(game.puzzle,g)end
 return T.BOARD_GOAL..table.concat(categories,', ')..'.'
end
local lastPayload=nil
local function save(force)
 local payload=game:encode();if force or payload~=lastPayload then S.saveFailed=not paper.save('casefiles',payload);if not S.saveFailed then lastPayload=payload end end
 return not S.saveFailed
end
local function hash(b,n)local h=2166136261;for i=1,n or #b do h=((h~b:byte(i))*16777619)&0xffffffff end;return h end
local function u16(n)return string.char(n&255,(n>>8)&255)end
local function u32(n)return string.char(n&255,(n>>8)&255,(n>>16)&255,(n>>24)&255)end
local function get16(b,p)local a,c=b:byte(p,p+1);return a and c and a|(c<<8)end
local function get32(b,p)local a,c,d,e=b:byte(p,p+3);return a and c and d and e and a|(c<<8)|(d<<16)|(e<<24)end
function serialize()
 local payload=game:encode()
 local state=string.char(screens[S.screen],focuses[S.focus],S.selected,S.clue,S.tabCursor,S.cluePopup and 1 or 0,S.victoryPopup and 1 or 0,S.victoryChoice,S.victoryAnnounced and 1 or 0)..u16(S.popupLine)..u16(S.helpLine)..u16(#S.message)..S.message
 local b='CUI'..string.char(1)..u16(#payload)..payload..state;return b..u32(hash(b))
end
local function restore(b)
 if type(b)~='string' or #b<25 or #b>4096 or b:sub(1,4)~='CUI\1' or get32(b,#b-3)~=hash(b,#b-4)then return false end
 local n=get16(b,5);if not n or n<16 or n>1800 or #b<6+n+19 then return false end
 local payload=b:sub(7,6+n);local pos=7+n
 local screen,focus,selected,clue,tab,cp,vp,choice,announced=b:byte(pos,pos+8)
 local popup,help,len=get16(b,pos+9),get16(b,pos+11),get16(b,pos+13)
 if not screens[screenNames[screen]] or not focusNames[focus] or selected>11 or clue>11 or tab>5 or cp>1 or vp>1 or choice>1 or announced>1 or popup>2000 or help>2000 or len>1024 or pos+15+len+3~=#b then return false end
 if not game:decode(payload)or clue>=#game.puzzle.clues or tab>=game.pairCount then return false end
 S.screen=screenNames[screen];S.focus=focusNames[focus];S.selected=selected;S.clue=clue;S.tabCursor=tab;S.cluePopup=cp==1;S.victoryPopup=vp==1;S.victoryChoice=choice;S.victoryAnnounced=announced==1;S.popupLine=popup;S.helpLine=help;S.message=b:sub(pos+15,pos+14+len);return true
end
local function checkVictory()
 if game:solved()and not S.victoryAnnounced then S.victoryAnnounced=true;S.victoryPopup=true;S.victoryChoice=0;S.cluePopup=false end
end
function init(saved,resume)
 game=M.new();assert(game:open(0,0));S.screen='playing';S.focus='grid';S.selected=0;S.clue=0;S.tabCursor=0;S.cluePopup=false;S.popupLine=0;S.helpLine=0;S.victoryPopup=false;S.victoryChoice=0;S.victoryAnnounced=false;S.message='';S.saveFailed=false
 if not restore(saved)then
  game=M.new();assert(game:open(0,0));for _,suffix in ipairs({'','-backup','-temporary'})do if game:decode(paper.load('casefiles'..suffix))then break end end
 end
 if not resume then S.screen='playing';S.cluePopup=false;S.victoryPopup=false;S.victoryAnnounced=false end
 lastPayload=game:encode();checkVictory()
end
local function openCase(level,index)
 if not save(true)then return false end
 if not game:open(level,index)then return false end
 S.clue=0;S.focus='grid';S.tabCursor=0;S.victoryAnnounced=false;S.victoryPopup=false;S.message='';S.screen='playing';S.selected=0;return save(true)
end
local function leave()if save(true)then paper.exit()end end
local function layout(w,h)
 local l=lh(5);local v={themeY=100,bottom=h-56,tabW=104}
 v.storyY=v.themeY+lh(2)+10
 v.goalY=v.storyY+#wrap(Text.themeStory(game.puzzle),3,w-48)*lh(3)+4
 v.clueY=v.goalY+#wrap(goal(),3,w-48)*lh(3)+18
 local pair=game.pairs[game.table+1];local labelRows=1
 for col=0,game.puzzle.n-1 do labelRows=math.max(labelRows,#wrap(Text.item(game.puzzle,pair.b,col),5,34,2))end
 local footer=2*l+14;local headers=(1+labelRows)*l+14
 v.clueH=math.min(210+2*l,math.max(2*l+16,v.bottom-v.clueY-footer-headers-game.puzzle.n*38-12))
 v.tabsY=v.clueY+v.clueH+10;v.labelsY=v.tabsY+l+10;v.gridY=v.labelsY+labelRows*l+2
 v.cell=math.max(20,math.min(58,(w-40-v.tabW-16-80)//game.puzzle.n,(v.bottom-footer-v.gridY)//game.puzzle.n))
 v.gridX=w-20-game.puzzle.n*v.cell;return v
end
local function cluePages(w,h)
 local v=layout(w,h);local l=lh(5);local capacity=v.clueH-l-8;local pages={};local used,first=0,0
 for i,c in ipairs(game.puzzle.clues)do
  local height=math.min(capacity,#wrap(i..'. '..Text.clueText(game.puzzle,c),5,w-52)*l+8)
  if i-1>first and used+height>capacity then pages[#pages+1]={first=first,last=i-1};first=i-1;used=0 end;used=used+height
 end
 pages[#pages+1]={first=first,last=#game.puzzle.clues};return pages
end
local function pageIndex(pages)for i,p in ipairs(pages)do if S.clue>=p.first and S.clue<p.last then return i end end;return 1 end
local function popupLines(w)
 local lines={};for i,c in ipairs(game.puzzle.clues)do
  for _,line in ipairs(wrap(i..'. '..Text.clueText(game.puzzle,c),2,w-56))do lines[#lines+1]={text=line,clue=i-1}end
  if i<#game.puzzle.clues then lines[#lines+1]={text='',clue=-1}end
 end;return lines
end
local function popupRows(h)return math.max(1,(h-56-106-90-lh(5))//(lh(2)+4))end
local function focusCycle()S.focus=S.focus=='grid' and 'clues' or S.focus=='clues' and 'tabs' or 'grid';S.tabCursor=game.table end
local function activate()
 local n=S.selected
 if S.screen=='menu'then
  S.selected=0
  if n==0 then S.screen='playing'
  elseif n==1 then S.screen='playing';S.focus='clues';S.clue=0
  elseif n==2 then S.screen='playing';S.focus='tabs';S.tabCursor=game.table
  elseif n==3 then game:undo();S.message='';save();S.screen='playing'
  elseif n==4 then local wrong=game:wrongCount();S.message=wrong>0 and string.format(T.CHECK_BAD,wrong)or T.CHECK_OK;S.screen='playing'
  elseif n==5 then game:hint();S.message=T.HINT_MSG;save();S.screen='playing';checkVictory()
  elseif n==6 or n==7 then openCase(game.level,(game.index+(n==6 and 1 or 199))%200)
  elseif n==8 then S.screen='levels';S.selected=game.level
  elseif n==9 then S.screen='restart'
  elseif n==10 then S.screen='rules';S.helpLine=0
  else leave()end
 elseif S.screen=='tables'then game.table=n;game.cursor=0;save();S.screen='playing';S.selected=0
 elseif S.screen=='levels'then openCase(n,game.positions[n+1]);S.selected=0
 elseif S.screen=='restart'then
  if save(true)then game:reset();S.victoryAnnounced=false;S.victoryPopup=false;S.message='';save();S.screen='playing'end
 end
 if S.screen=='playing'then S.clue=clamp(S.clue,0,#game.puzzle.clues-1);S.tabCursor=game.table end
end
function event(key)
 if key=='long_back'then leave();return end
 if S.screen=='playing'then
  if S.victoryPopup then
   if key=='up'or key=='down'or key=='left'or key=='right'then S.victoryChoice=1-S.victoryChoice
   elseif key=='back'then S.victoryPopup=false;S.screen='menu';S.selected=0
   elseif key=='confirm'and save(true)then
    if S.victoryChoice==0 then openCase(game.level,(game.index+1)%200)else S.victoryPopup=false;S.screen='menu';S.selected=0 end
   end;return
  end
  if S.cluePopup then
   if key=='back'then S.cluePopup=false;return end
   local rows=popupRows(800);local last=math.max(0,#popupLines(480)-rows);local next=S.popupLine
   if key=='up'then next=next-1 elseif key=='down'then next=next+1 elseif key=='left'then next=next-rows elseif key=='right'or key=='confirm'then next=next==last and 0 or next+rows end
   S.popupLine=clamp(next,0,last);return
  end
  if key=='long_confirm'then focusCycle();return end
  if key=='back'then S.screen='menu';S.selected=0;save(true);return end
  if S.focus=='clues'then
   if key=='long_right'then S.cluePopup=true;S.popupLine=0
   elseif key=='up'then S.clue=(S.clue+#game.puzzle.clues-1)%#game.puzzle.clues
   elseif key=='down'then S.clue=(S.clue+1)%#game.puzzle.clues
   elseif key=='left'or key=='right'then local pages=cluePages(480,800);local next=(pageIndex(pages)-1+(key=='right'and 1 or #pages-1))%#pages+1;S.clue=pages[next].first
   elseif key=='confirm'then game.struck[S.clue+1]=1-game.struck[S.clue+1];save()end;return
  end
  if S.focus=='tabs'then
   if key=='left'or key=='up'then S.tabCursor=(S.tabCursor+game.pairCount-1)%game.pairCount
   elseif key=='right'or key=='down'then S.tabCursor=(S.tabCursor+1)%game.pairCount
   elseif key=='confirm'then S.focus='grid';save(true);return else return end
   game.table=S.tabCursor;S.message='';return
  end
  local n=game.puzzle.n;local r,c=game.cursor//n,game.cursor%n
  if key=='up'then r=(r+n-1)%n elseif key=='down'then r=(r+1)%n elseif key=='left'then c=(c+n-1)%n elseif key=='right'then c=(c+1)%n
  elseif key=='confirm'then S.message='';if not game:cycle()and game.marks[game.table+1][game.cursor+1]==3 then S.message=T.HINT_LOCKED end;save();checkVictory();return else return end
  game.cursor=r*n+c;return
 elseif S.screen=='clues'then
  if key=='up'or key=='left'then S.clue=(S.clue+#game.puzzle.clues-1)%#game.puzzle.clues
  elseif key=='down'or key=='right'then S.clue=(S.clue+1)%#game.puzzle.clues
  elseif key=='confirm'then game.struck[S.clue+1]=1-game.struck[S.clue+1];save()
  elseif key=='back'then S.screen='menu';S.selected=1 end;return
 elseif S.screen=='rules'then
  local lines=wrap(T.RULES_TEXT,2,440);local count=math.max(1,(800-56-104)//(lh(2)+3));local last=math.max(0,#lines-count)
  if key=='up'or key=='left'then S.helpLine=math.max(0,S.helpLine-1)
  elseif key=='down'or key=='right'then S.helpLine=math.min(last,S.helpLine+1)
  elseif key=='back'or key=='confirm'then S.screen='menu';S.selected=10 end;return
 end
 if key=='back'then if S.screen=='menu'then S.screen='playing'else S.screen='menu';S.selected=0 end;return end
 local count=S.screen=='menu'and 12 or S.screen=='tables'and game.pairCount or S.screen=='levels'and 3 or 1
 if key=='up'or key=='left'then S.selected=(S.selected+count-1)%count
 elseif key=='down'or key=='right'then S.selected=(S.selected+1)%count
 elseif key=='confirm'then activate()end
end
local function drawGrid(w,h)
 local v=layout(w,h);local p=game.puzzle;local pair=game.pairs[game.table+1];local l=lh(5)
 text(20,v.themeY,truncate(Text.themeTitle(p),2,w-42),2,true)
 paper.rect(16,v.storyY-6,w-32,v.clueY-v.storyY-4,false,false,2)
 local y=v.storyY
 for _,line in ipairs(wrap(Text.themeStory(p),3,w-48))do text(24,y,line,3);y=y+lh(3)end
 y=v.goalY;for _,line in ipairs(wrap(goal(),3,w-48))do text(24,y,line,3);y=y+lh(3)end
 local pages=cluePages(w,h);local page=pageIndex(pages)
 text(20,v.clueY,string.format(T.BOARD_CLUES,page,#pages),5,true)
 if S.focus=='clues'then paper.rect(16,v.clueY,3,l,true)end
 y=v.clueY+l+4
 for i=pages[page].first,pages[page].last-1 do
  local maxLines=math.max(1,(v.clueY+v.clueH-y-6)//l)
  local lines=wrap((i+1)..'. '..Text.clueText(p,p.clues[i+1]),5,w-52,maxLines);local height=#lines*l+6
  if S.focus=='clues'and i==S.clue then paper.rect(16,y-2,w-32,height,false,false,2)end
  for _,line in ipairs(lines)do text(24,y,line,5);if game.struck[i+1]~=0 then paper.line(24,y+th(5)//2,w-24,y+th(5)//2,1)end;y=y+l end;y=y+8
 end
 local chosen=S.focus=='tabs'and S.tabCursor or game.table;local start=chosen//3*3
 paper.rect(16,v.tabsY-7,w-32,2,true);text(20,v.tabsY,T.TABLES,5,true)
 text(v.gridX,v.tabsY,T.BOARD_FIELD..' '..(game.table+1)..'/'..game.pairCount,5,true)
 local tabY=v.tabsY+l+8;local tabH=2*l+12
 paper.rect(20+v.tabW+7,tabY-4,2,math.max(tabH*3,v.gridY+p.n*v.cell-tabY),true)
 for i=start,math.min(start+2,game.pairCount-1)do
  local yy=tabY+(i-start)*tabH;local q=game.pairs[i+1];local active=S.focus=='tabs'and i==S.tabCursor or S.focus~='tabs'and i==game.table
  paper.rect(16,yy,v.tabW,tabH-5,false,false,2)
  if active then paper.rect(16+v.tabW-5,yy+1,5,tabH-7,true)end
  text(23,yy+4,truncate((i+1)..'. '..Text.category(p,q.a),5,v.tabW-14),5)
  text(23,yy+4+l,truncate(Text.category(p,q.b),5,v.tabW-14),5)
 end
 local x0,gy,pitch=v.gridX,v.gridY,v.cell
 for col=0,p.n-1 do
  local lines=wrap(Text.item(p,pair.b,col),5,pitch-4,2);local yy=gy-2-#lines*l
  for _,line in ipairs(lines)do centred(x0+col*pitch,pitch,yy,line,5);yy=yy+l end
 end
 for row=0,p.n-1 do
  local name=truncate(Text.item(p,pair.a,row),5,x0-(20+v.tabW+16)-8)
  text(x0-8-tw(name,5),gy+row*pitch+(pitch-th(5))//2,name,5)
 end
 for j=0,p.n do paper.rect(x0+j*pitch,gy,3,p.n*pitch+3,true);paper.rect(x0,gy+j*pitch,p.n*pitch+3,3,true)end
 for row=0,p.n-1 do for col=0,p.n-1 do
  local x,yy=x0+col*pitch,gy+row*pitch;local c=row*p.n+col;local mark=game.marks[game.table+1][c+1]
  local cx,cy=x+pitch//2,yy+pitch//2;local r=math.max(4,pitch//5)
  if mark==1 then paper.line(cx-r,cy-r,cx+r,cy+r,2);paper.line(cx+r,cy-r,cx-r,cy+r,2)
  elseif mark==2 or mark==3 then paper.line(cx-r,cy,cx-r//3,cy+r,3);paper.line(cx-r//3,cy+r,cx+r,cy-r,3);if mark==3 then paper.line(cx-r,cy+r+4,cx+r,cy+r+4,2)end
  elseif game:ruledOut(game.table,row,col)then paper.rect(cx-1,cy-1,3,3,true)end
  if game:conflict(game.table,row,col)then paper.rect(x+5,yy+5,pitch-9,pitch-9,false,false,1)end
  if S.focus=='grid'and c==game.cursor then paper.rect(x+3,yy+3,pitch-5,pitch-5,false,false,3)end
 end end
 y=gy+p.n*pitch+8;local detail=Text.item(p,pair.a,game.cursor//p.n)..' / '..Text.item(p,pair.b,game.cursor%p.n)
 local status=S.saveFailed and T.SAVE_ERROR or game:solved()and T.SOLVED or S.message
 for _,line in ipairs(wrap(detail,5,p.n*pitch,status==''and 2 or 1))do centred(x0,p.n*pitch,y,line,5);y=y+l end
 if status~=''and y+l<=v.bottom then text(20,y,truncate(status,5,w-40),5)end
end
local function roundedBox(x,y,width,height,r,white,outline)
 paper.rect(x+r,y,width-2*r,height,true,white);paper.rect(x,y+r,width,height-2*r,true,white)
 for _,point in ipairs({{x+r,y+r},{x+width-r-1,y+r},{x+r,y+height-r-1},{x+width-r-1,y+height-r-1}})do paper.circle(point[1],point[2],r,true,white)end
 if outline then
  for _,point in ipairs({{x+r,y+r},{x+width-r-1,y+r},{x+r,y+height-r-1},{x+width-r-1,y+height-r-1}})do paper.circle(point[1],point[2],r,false,false,outline)end
  paper.rect(x+r,y,width-2*r,height,true,white);paper.rect(x,y+r,width,height-2*r,true,white)
  paper.line(x+r,y,x+width-r-1,y,outline);paper.line(x+r,y+height-1,x+width-r-1,y+height-1,outline)
  paper.line(x,y+r,x,y+height-r-1,outline);paper.line(x+width-1,y+r,x+width-1,y+height-r-1,outline)
 end
end
local function popupHeader(x,y,width)
 local tiles=(width-32)//16;local left=x+(width-tiles*16)//2;local bitmap=string.rep('8888222288882222',4)
 for row=0,2 do for col=0,tiles-1 do paper.bitmap(left+col*16,y+2+row*16,16,bitmap)end end
end
local function drawCluePopup(w,h)
 local x,y,width,height=14,106,w-28,h-56-106
 roundedBox(x,y,width,height,12,true,3);popupHeader(x,y,width);centred(x,width,y+10,truncate(title()..' — '..T.CLUES,2,width-28),2)
 local lines=popupLines(w);local rows=popupRows(h);S.popupLine=clamp(S.popupLine,0,math.max(0,#lines-rows));local yy=y+62
 for i=S.popupLine+1,math.min(#lines,S.popupLine+rows)do
  text(x+14,yy,lines[i].text,2)
  if lines[i].clue>=0 and game.struck[lines[i].clue+1]~=0 then paper.line(x+14,yy+th(2)//2,x+width-14,yy+th(2)//2,1)end
  yy=yy+lh(2)+4
 end
 text(x+14,y+height-lh(5)-10,truncate(T.POPUP_SCROLL,5,width-28),5)
end
local function drawVictory(w,h)
 local l=lh(2)+4;local buttonH=l+18;local height=68+2*l+2*buttonH+24;local x,width=24,w-48;local y=(h-48-height)//2
 roundedBox(x,y,width,height,12,true,3);popupHeader(x,y,width);centred(x,width,y+10,title(),2)
 local yy=y+62;for _,line in ipairs(wrap(S.saveFailed and T.SAVE_ERROR or T.VICTORY_MESSAGE,2,width-32,2))do text(x+16,yy,line,2);yy=yy+l end
 local by=y+68+2*l
 for i,label in ipairs({T.NEXT,T.VICTORY_MENU})do local active=i-1==S.victoryChoice
  roundedBox(x+14,by,width-28,buttonH,6,not active,active and nil or 2);centred(x+14,width-28,by+8,truncate(label,2,width-48),2,false,active);by=by+buttonH+6
 end
end
local function drawMenu(w,h)
 local top=110
 if S.screen=='menu'then text(20,top,string.format(T.PROGRESS,game:completedCount(game.level)),5);top=top+lh(5)+10 end
 local count=S.screen=='menu'and #menu or S.screen=='tables'and game.pairCount or 3
 local pitch=math.max(42,lh(2)+18);local pageRows=math.max(1,(h-56-top)//pitch);local first=S.selected//pageRows*pageRows
 for i=first,math.min(count-1,first+pageRows-1)do
  local label
  if S.screen=='menu'then label=menu[i+1]elseif S.screen=='levels'then label=levels[i+1]else local pair=game.pairs[i+1];label=Text.category(game.puzzle,pair.a)..' / '..Text.category(game.puzzle,pair.b)end
  local y=top+(i-first)*pitch;local active=i==S.selected
  paper.rect(16,y,w-32,pitch-5,active,false,2);text(28,y+7,truncate(label,2,w-60),2,false,active)
 end
end
function render(w,h)
 paper.header(title());text(w-20-tw(levels[game.level+1],3),54,levels[game.level+1],3)
 local holds=S.screen=='playing'and not S.cluePopup and not S.victoryPopup
 if paper.controls then paper.controls(holds,holds and S.focus=='clues',S.screen~='playing')end
 if S.screen=='playing'then drawGrid(w,h);if S.cluePopup then drawCluePopup(w,h)end;if S.victoryPopup then drawVictory(w,h)end
 elseif S.screen=='rules'then
  local lines=wrap(T.RULES_TEXT,2,w-40);local rows=math.max(1,(h-56-104)//(lh(2)+3));S.helpLine=clamp(S.helpLine,0,math.max(0,#lines-rows))
  for i=S.helpLine+1,math.min(#lines,S.helpLine+rows)do text(20,104+(i-S.helpLine-1)*(lh(2)+3),lines[i],2)end
 elseif S.screen=='clues'then
  local y=108;text(20,y,string.format(T.CLUE_COUNT,S.clue+1,#game.puzzle.clues),2);y=y+lh(2)+12
  for _,value in ipairs({Text.themeStory(game.puzzle),T.GOAL})do for _,line in ipairs(wrap(value,5,w-40,3))do text(20,y,line,5);y=y+lh(5)end;y=y+6 end
  paper.line(20,y,w-20,y,1);y=y+12
  for _,line in ipairs(wrap(Text.clueText(game.puzzle,game.puzzle.clues[S.clue+1]),2,w-40,math.max(1,(h-56-y)//lh(2))))do text(20,y,line,2);if game.struck[S.clue+1]~=0 then paper.line(20,y+th(2)//2,w-20,y+th(2)//2,1)end;y=y+lh(2)end
 elseif S.screen=='restart'then
  local y=112;for _,line in ipairs(wrap(T.RESET_QUESTION,2,w-40,4))do text(20,y,line,2);y=y+lh(2)+3 end
 else drawMenu(w,h)end
 if S.screen=='playing'then
  if S.victoryPopup then paper.hints(T.MENU,T.SELECT,T.UP,T.DOWN)
  elseif S.cluePopup then paper.hints(T.BACK,T.NEXT_SHORT,T.UP,T.DOWN)
  else paper.hints(T.MENU,S.focus=='grid'and T.MARK or S.focus=='clues'and T.STRIKE or T.BOARD_FIELD,T.LEFT,T.RIGHT)end
 elseif S.screen=='clues'then paper.hints(T.BACK,game.struck[S.clue+1]~=0 and T.RESTORE or T.STRIKE,T.PREV,T.NEXT_SHORT)
 else paper.hints(T.BACK,S.screen=='restart'and T.YES or T.SELECT,T.UP,T.DOWN)end
end
