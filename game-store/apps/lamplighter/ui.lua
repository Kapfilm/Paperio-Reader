local T=LampText
local game=M.new()
local S={screen='menu',cursor=0,selected=0,help=0,lock=false,saveFailed=false}
local screens={menu=0,playing=1,help=2,restart=3}
local screenNames={[0]='menu','playing','help','restart'}
local levels={T.EASY,T.MEDIUM,T.HARD}
local lastPayload=nil
local function tw(s,f)return paper.text_width(s,f)end
local function lh(f)return paper.line_height(f)end
local function clamp(v,a,b)return math.max(a,math.min(b,v))end
local function wrap(s,f,width)
 local out,line={},''
 for paragraph in (s..'\n'):gmatch('(.-)\n')do
  for word in paragraph:gmatch('%S+')do
   if line~='' and tw(line..' '..word,f)>width then out[#out+1]=line;line=''end
   if tw(word,f)>width then
    for _,cp in utf8.codes(word)do local char=utf8.char(cp);if line~=''and tw(line..char,f)>width then out[#out+1]=line;line=''end;line=line..char end
   else line=line..(line==''and''or' ')..word end
  end
  if line~=''then out[#out+1]=line;line=''elseif paragraph==''then out[#out+1]=''end
 end
 return out
end
local function trunc(s,f,width)
 if tw(s,f)<=width then return s end
 local out='';for _,cp in utf8.codes(s)do local next=out..utf8.char(cp);if tw(next..'…',f)>width then break end;out=next end
 return out..'…'
end
local function save(force)
 local payload=game:encode()
 if force or payload~=lastPayload then S.saveFailed=not paper.save('lamplighter',payload);if not S.saveFailed then lastPayload=payload end end
 return not S.saveFailed
end
local function hash(b,n)local h=2166136261;for i=1,n or #b do h=((h~b:byte(i))*16777619)&0xffffffff end;return h end
local function u16(n)return string.char(n&255,(n>>8)&255)end
local function u32(n)return string.char(n&255,(n>>8)&255,(n>>16)&255,(n>>24)&255)end
local function get16(b,p)local a,c=b:byte(p,p+1);return a and c and a|(c<<8)end
local function get32(b,p)local a,c,d,e=b:byte(p,p+3);return a and c and d and e and a|(c<<8)|(d<<16)|(e<<24)end
function serialize()
 local payload=game:encode()
 local b='LUI\1'..u16(#payload)..payload..string.char(screens[S.screen],S.cursor,S.selected,S.lock and 1 or 0)..u16(S.help)
 return b..u32(hash(b))
end
local function restore(b)
 if type(b)~='string'or #b<16 or #b>1400 or b:sub(1,4)~='LUI\1'or get32(b,#b-3)~=hash(b,#b-4)then return false end
 local n=get16(b,5);if not n or #b~=n+16 then return false end
 local p=n+7;local screen,cursor,selected,lock=b:byte(p,p+3);local help=get16(b,p+4)
 if not screenNames[screen]or selected>9 or lock>1 or help>2000 then return false end
 if not game:decode(b:sub(7,n+6))or cursor>=game:cells()then return false end
 S.screen=screenNames[screen];S.cursor=cursor;S.selected=selected;S.lock=lock==1;S.help=help;return true
end
function init(saved,resume)
 game=M.new();S.screen='menu';S.cursor=game:source();S.selected=0;S.help=0;S.lock=false;S.saveFailed=false
 local restored=restore(saved)
 if not restored then
  game=M.new();for _,suffix in ipairs({'','-backup','-temporary'})do if game:decode(paper.load('lamplighter'..suffix))then break end end
  S.cursor=game:source();if resume then S.screen='playing'end
 elseif not resume then S.screen='menu';S.selected=0 end
 lastPayload=game:encode()
end
local function changePuzzle(delta)
 if not save(true)then return end
 game:open(game.level,(game.puzzle+delta+200)%200);S.cursor=game:source();S.lock=false;save(true)
end
local function activate()
 if S.screen=='restart'then
  if S.selected==0 then game:restart();S.cursor=game:source();S.lock=false;save(true)end
  S.screen='menu';S.selected=0;return
 end
 local i=S.selected
 if i==0 then S.screen='playing'
 elseif i==1 then S.lock=not S.lock;S.screen='playing'
 elseif i==2 then game:undo();save();S.screen='playing'
 elseif i==3 then local at=game:hint();if at>=0 then S.cursor=at end;save();S.screen='playing'
 elseif i==4 then changePuzzle(1)
 elseif i==5 then changePuzzle(-1)
 elseif i==6 then S.screen='restart';S.selected=1
 elseif i==7 then
  if save(true)then local level=(game.level+1)%3;game:open(level,game.last[level+1]);S.cursor=game:source();S.lock=false;save(true)end
 elseif i==8 then S.help=0;S.screen='help'
 elseif i==9 then if save(true)then paper.exit()end end
end
function event(key)
 if key=='long_back'then if save(true)then paper.exit()end;return end
 if S.screen=='playing'then
  local n=game:size();local r,c=S.cursor//n,S.cursor%n
  if key=='up'then r=math.max(0,r-1)elseif key=='down'then r=math.min(n-1,r+1)
  elseif key=='left'then c=math.max(0,c-1)elseif key=='right'then c=math.min(n-1,c+1)
  elseif key=='confirm'then
   if game:solved()then changePuzzle(1);return end
   local changed;if S.lock then changed=game:toggleLock(S.cursor)else changed=game:rotate(S.cursor)end
   if changed then save()end;return
  elseif key=='back'then save(true);S.screen='menu';S.selected=0;return
  elseif key=='undo'then game:undo();save();return else return end
  S.cursor=r*n+c;return
 end
 if S.screen=='help'then
  if key=='up'or key=='left'then S.help=math.max(0,S.help-1)
  elseif key=='down'or key=='right'then S.help=math.min(2000,S.help+1)
  elseif key=='back'or key=='confirm'then S.screen='menu';S.selected=0 end;return
 end
 local count=S.screen=='restart'and 2 or 10
 if key=='up'or key=='left'then S.selected=(S.selected+count-1)%count
 elseif key=='down'or key=='right'then S.selected=(S.selected+1)%count
 elseif key=='back'then S.screen='playing'
 elseif key=='confirm'then activate()end
end
local function rect(x,y,w,h,filled,white,stroke)paper.rect(x,y,w,h,filled or false,white or false,stroke or 1)end
local function disk(cx,cy,r,white)
 -- Merge identical adjacent scanlines: exact native pixels, fewer draw calls.
 local start,previous=-r,nil
 for yy=-r,r do
  local xx=r;while xx>0 and xx*xx+yy*yy>r*r do xx=xx-1 end
  if previous and xx~=previous then rect(cx-previous,cy+start,2*previous+1,yy-start,true,white);start=yy end
  previous=xx
 end
 rect(cx-previous,cy+start,2*previous+1,r-start+1,true,white)
end
local function drawGame(w,h)
 paper.header(T.TITLE)
 local font=5;local step=lh(font);local top=100
 local sub=levels[game.level+1]..' · '..(game.puzzle+1)..'/200 · '..T.COMPLETED..' '..game:completedCount(game.level)
 for _,line in ipairs(wrap(sub,font,w-32))do paper.text(16,top,line,font);top=top+step end;top=top+14
 local status=string.format((T.STATUS:gsub('%%lu','%%d')),game:lampCount(true),game:lampCount(false),game.moves)
 local msg=S.saveFailed and T.SAVE_ERROR or game:solved()and T.SOLVED or S.lock and T.LOCK_HELP or T.TURN_HELP
 local statusLines,msgLines=wrap(status,font,w-32),wrap(msg,font,w-32)
 local bottom=h-56-(#statusLines+#msgLines)*step-18
 local n=game:size();local cell=math.max(8,math.min((w-32)//n,(bottom-top)//n,80));local board=cell*n
 local ox=(w-board)//2;local oy=top+math.max(0,(bottom-top-board)//2);local on=game:lit()
 rect(ox,oy,board+1,board+1)
 for row=1,n-1 do for col=1,n-1 do rect(ox+col*cell-1,oy+row*cell-1,2,2,true)end end
 for i=0,game:cells()-1 do
  local x,y=ox+(i%n)*cell,oy+(i//n)*cell;local cx,cy=x+cell//2,y+cell//2
  local stroke=on[i+1]and 6 or 3;local half=stroke//2;local mask=game.tiles[i+1]
  if mask&1~=0 then rect(cx-half,y,stroke,cy-y+1,true)end
  if mask&2~=0 then rect(cx,cy-half,x+cell-cx+1,stroke,true)end
  if mask&4~=0 then rect(cx-half,cy,stroke,y+cell-cy+1,true)end
  if mask&8~=0 then rect(x,cy-half,cx-x+1,stroke,true)end
  rect(cx-half,cy-half,stroke,stroke,true)
 end
 for i=0,game:cells()-1 do
  local x,y=ox+(i%n)*cell,oy+(i//n)*cell;local cx,cy=x+cell//2,y+cell//2
  local r=math.max(4,cell//6);local mask,bits=game.tiles[i+1],0;while mask>0 do bits=bits+(mask&1);mask=mask>>1 end
  if i==game:source()then
   rect(cx-r-2,cy-r-2,2*r+5,2*r+5,true,true);rect(cx-r-2,cy-r-2,2*r+5,2*r+5,false,false,2);rect(cx-r+2,cy-r+2,2*r-3,2*r-3,true)
  elseif bits==1 then disk(cx,cy,r,false);if not on[i+1]then disk(cx,cy,r-2,true)end end
  if game.locks[i+1]>0 then rect(x+cell-7,y+cell-7,3,3,true);if game.locks[i+1]==2 then rect(x+cell-12,y+cell-7,3,3,true)end end
  if i==S.cursor then rect(x+2,y+2,cell-3,cell-3,false,false,2)end
 end
 local y=oy+board+10
 for _,line in ipairs(statusLines)do paper.text(16,y,line,font);y=y+step end;y=y+4
 for _,line in ipairs(msgLines)do paper.text(16,y,line,font);y=y+step end
 paper.hints(T.MENU,game:solved()and T.NEXT_BUTTON or S.lock and T.LOCK_BUTTON or T.ROTATE,T.LEFT,T.RIGHT)
end
local function menuItems()
 if S.screen=='restart'then return {T.RESTART_YES,T.BACK}end
 return {T.CONTINUE,T.LOCK_MODE..': '..(S.lock and T.ON or T.OFF),T.UNDO,T.HINT,T.NEXT,T.PREVIOUS,T.RESTART,T.LEVEL..': '..levels[game.level+1],T.HELP,T.EXIT}
end
local function drawMenu(w,h)
 paper.header(T.TITLE)
 local top=100
 if S.saveFailed then for _,line in ipairs(wrap(T.SAVE_ERROR,3,w-32))do paper.text(16,top,line,3);top=top+lh(3)end;top=top+8 end
 local items=menuItems();local row=math.max(44,lh(2)+14);local count=math.max(1,(h-56-top)//row);local first=(S.selected//count)*count
 for i=first,math.min(#items-1,first+count-1)do
  local y=top+(i-first)*row;local chosen=i==S.selected
  if chosen then rect(12,y,w-24,row-4,true)end
  paper.text(20,y+(row-4-lh(2))//2,trunc(items[i+1],2,w-40),2,chosen)
 end
 if first>0 or first+count<#items then rect(w-8,top+(first*math.max(1,h-56-top))//#items,3,math.max(8,(count*(h-56-top))//#items),true)end
 paper.hints(T.BACK,T.SELECT,T.UP,T.DOWN)
end
local function drawHelp(w,h)
 paper.header(T.HELP)
 local top=100;local step=lh(2)+4;local count=math.max(1,(h-56-top)//step);local lines=wrap(T.HELP_TEXT,2,w-32)
 S.help=clamp(S.help,0,math.max(0,#lines-count))
 for i=S.help+1,math.min(#lines,S.help+count)do paper.text(16,top+(i-S.help-1)*step,lines[i],2)end
 paper.hints(T.BACK,T.BACK,T.UP,T.DOWN)
end
function render(w,h)
 paper.controls(false,false,S.screen~='playing')
 if S.screen=='playing'then drawGame(w,h)elseif S.screen=='help'then drawHelp(w,h)else drawMenu(w,h)end
end
