-- Paperio Fifteen: rules, button interface and saved games run from the SD card.
-- Copyright (c) 2026 Kapfilm. Distributed under the MIT license.
local S={tiles={},blank=16,moves=0,mode=0,history={},screen="menu",menu=1,help=0,hasGame=false,saveFailed=false}
local screens={menu=0,playing=1,restart=2,help=3,won=4}
local screenNames={[0]="menu","playing","restart","help","won"}
local helpText={
 "Расставьте фишки по порядку: от 1 до 15. Пустая клетка должна оказаться справа внизу.",
 "Стрелки сдвигают соседнюю фишку в пустую клетку. За один ход перемещается одна фишка.",
 "В режиме «Пустая клетка» стрелка указывает, куда передвинуть пустое место. В режиме «Фишки» стрелка указывает направление движения самой фишки.",
 "«Назад» открывает меню. Кнопка «Новая» предлагает начать заново. Короткое нажатие кнопки питания отменяет последний ход; отмена также доступна в меню.",
 "Партия и режим управления сохраняются на SD-карте. Играть можно без интернета. Сохранения можно оставить при удалении игры."
}
local function u32(n) return string.char(n%256,(n//256)%256,(n//65536)%256,(n//16777216)%256) end
local function read32(data,at)
 local a,b,c,d=data:byte(at,at+3);if not d then return nil end
 return a+b*256+c*65536+d*16777216
end
local function solved()
 for i=1,15 do if S.tiles[i]~=i then return false end end
 return S.tiles[16]==0
end
local function validTiles(tiles)
 if #tiles~=16 then return false end
 local seen={};local inversions=0;local blank=0
 for i,v in ipairs(tiles) do
  if type(v)~="number" or v<0 or v>15 or v%1~=0 or seen[v] then return false end
  seen[v]=true;if v==0 then blank=i else for j=1,i-1 do if tiles[j]>v then inversions=inversions+1 end end end
 end
 -- On an even-width board, inversions + blank row counted from bottom is odd.
 return (inversions+4-(blank-1)//4)%2==1,blank
end
local function adjacent(a,b) return math.abs((a-1)//4-(b-1)//4)+math.abs((a-1)%4-(b-1)%4)==1 end
local function boardBytes()
 local parts={string.char(1)};for _,v in ipairs(S.tiles) do parts[#parts+1]=string.char(v) end
 parts[#parts+1]=u32(S.moves);return table.concat(parts)
end
local function decodeBoard(data)
 if type(data)~="string" or #data~=21 or data:byte(1)~=1 then return false end
 local tiles={data:byte(2,17)};local valid,blank=validTiles(tiles)
 if not valid then return false end
 S.tiles=tiles;S.blank=blank;S.moves=read32(data,18);S.history={};S.hasGame=not solved();return true
end
local function save()
 local a=paper.save("fifteen",S.hasGame and boardBytes() or "completed")
 local b=paper.save("fifteen-prefs",string.char(1,S.mode))
 S.saveFailed=not(a and b);return not S.saveFailed
end
local function newGame()
 S.tiles={};for i=1,15 do S.tiles[i]=i end;S.tiles[16]=0;S.blank=16
 local previous=0
 for step=1,320 do
  local candidates={};local row=(S.blank-1)//4;local col=(S.blank-1)%4
  for _,delta in ipairs({-4,4,-1,1}) do
   local next=S.blank+delta
   if (delta==-4 and row>0 or delta==4 and row<3 or delta==-1 and col>0 or delta==1 and col<3) and next~=previous then candidates[#candidates+1]=next end
  end
  local next=candidates[math.random(#candidates)]
  previous=S.blank;S.tiles[S.blank],S.tiles[next]=S.tiles[next],S.tiles[S.blank];S.blank=next
 end
 if solved() then S.tiles[S.blank],S.tiles[S.blank-4]=S.tiles[S.blank-4],S.tiles[S.blank];S.blank=S.blank-4 end
 S.moves=0;S.history={};S.hasGame=true;S.screen="playing";save()
end
local function move(dr,dc)
 local sign=S.mode==1 and -1 or 1
 local row=(S.blank-1)//4+dr*sign;local col=(S.blank-1)%4+dc*sign
 if row<0 or row>3 or col<0 or col>3 then return false end
 local next=row*4+col+1
 if #S.history==1024 then table.remove(S.history,1) end
 S.history[#S.history+1]=S.blank
 S.tiles[S.blank],S.tiles[next]=S.tiles[next],S.tiles[S.blank];S.blank=next
 S.moves=math.min(4294967295,S.moves+1)
 if solved() then S.hasGame=false;S.screen="won" end
 save();return true
end
local function undo()
 local old=S.history[#S.history];if not old then return false end
 S.history[#S.history]=nil
 S.tiles[S.blank],S.tiles[old]=S.tiles[old],S.tiles[S.blank];S.blank=old;S.moves=math.max(0,S.moves-1)
 S.hasGame=true;S.screen="playing";save();return true
end
local function menuItems()
 local items={}
 if S.hasGame then items[#items+1]={"continue","Продолжить"};items[#items+1]={"undo","Отменить ход"} end
 items[#items+1]={"new","Новая игра"};items[#items+1]={"controls","Управление"};items[#items+1]={"help","Как играть"};items[#items+1]={"exit","Вернуться в каталог"}
 return items
end
local function restoreState(data)
 if type(data)~="string" or #data<30 or #data>1054 or data:sub(1,4)~="FIF\1" then return false end
 local mode,screen,menu,hasGame=data:byte(5,8)
 if mode>1 or screen>4 or menu<1 or menu>6 or hasGame>1 then return false end
 local moves=read32(data,9);local tiles={data:byte(13,28)}
 local valid,blank=validTiles(tiles);if not valid then return false end
 local count=data:byte(29)+256*data:byte(30)
 if count>1024 or #data~=30+count or count>moves then return false end
 local history={};local check={table.unpack(tiles)};local position=blank
 for i=count,1,-1 do
  local old=data:byte(30+i);if old<1 or old>16 or not adjacent(position,old) then return false end
  check[position],check[old]=check[old],check[position];position=old;history[i]=old
 end
 local isSolved=true;for i=1,15 do if tiles[i]~=i then isSolved=false end end;isSolved=isSolved and tiles[16]==0
 if (not isSolved and hasGame==0) or (not isSolved and screen==4) then return false end
 S.tiles=tiles;S.blank=blank;S.moves=moves;S.mode=mode;S.history=history
 S.screen=screenNames[screen];S.menu=menu;S.hasGame=hasGame==1
 if solved() then S.hasGame=false;if S.screen=="playing" then S.screen="won" end
 elseif not S.hasGame then return false end
 S.menu=math.min(S.menu,#menuItems());return true
end
function serialize()
 local parts={"FIF"..string.char(1,S.mode,screens[S.screen],S.menu,S.hasGame and 1 or 0),u32(S.moves)}
 for _,v in ipairs(S.tiles) do parts[#parts+1]=string.char(v) end
 parts[#parts+1]=string.char(#S.history%256,#S.history//256)
 for _,v in ipairs(S.history) do parts[#parts+1]=string.char(v) end
 return table.concat(parts)
end
function init(saved,resume)
 S.mode=0;S.screen="menu";S.menu=1;S.help=0;S.saveFailed=false;S.history={};S.hasGame=false
 S.tiles={};for i=1,15 do S.tiles[i]=i end;S.tiles[16]=0;S.blank=16;S.moves=0
 for _,suffix in ipairs({"","-backup","-temporary"}) do
  local prefs=paper.load("fifteen-prefs"..suffix)
  if type(prefs)=="string" and #prefs==2 and prefs:byte(1)==1 and prefs:byte(2)<=1 then S.mode=prefs:byte(2);break end
 end
 if not restoreState(saved) then
  for _,suffix in ipairs({"","-backup","-temporary"}) do
   local data=paper.load("fifteen"..suffix)
   if data=="completed" or decodeBoard(data) then break end
  end
  S.screen=resume and S.hasGame and "playing" or "menu"
 end
 if not resume then S.screen="menu" end
end
local function leave() if save() then paper.exit() end end
function event(key)
 if key=="long_back" then leave();return end
 if S.screen=="menu" then
  local items=menuItems();S.menu=math.min(S.menu,#items)
  if key=="up" or key=="left" then S.menu=(S.menu+#items-2)%#items+1
  elseif key=="down" or key=="right" then S.menu=S.menu%#items+1
  elseif key=="back" then leave()
  elseif key=="confirm" then
   local action=items[S.menu][1]
   if action=="continue" then S.screen="playing"
   elseif action=="undo" then undo()
   elseif action=="new" then if S.hasGame then S.screen="restart" else newGame() end
   elseif action=="controls" then S.mode=1-S.mode;save()
   elseif action=="help" then S.screen="help";S.help=0
   else leave() end
  end
 elseif S.screen=="restart" then
  if key=="confirm" then newGame() elseif key=="back" then S.screen="menu" end
 elseif S.screen=="help" then
  if key=="up" or key=="left" then S.help=math.max(0,S.help-1)
  elseif key=="down" or key=="right" then S.help=math.min(80,S.help+1)
  elseif key=="back" or key=="confirm" then S.screen="menu" end
 elseif S.screen=="won" then
  if key=="confirm" then newGame() elseif key=="undo" then undo() elseif key=="back" then S.screen="menu";S.menu=1 end
 else
  if key=="up" then move(-1,0) elseif key=="down" then move(1,0)
  elseif key=="left" then move(0,-1) elseif key=="right" then move(0,1)
  elseif key=="undo" then undo()
  elseif key=="back" then S.screen="menu";S.menu=1
  elseif key=="confirm" then S.screen="restart" end
 end
end
local function wrap(text,columns)
 local lines={};local line="";local length=0
 for word in text:gmatch("%S+") do
  local n=utf8.len(word) or #word
  if length>0 and length+1+n>columns then lines[#lines+1]=line;line="";length=0 end
  line=line..(length>0 and " " or "")..word;length=length+(length>0 and 1 or 0)+n
 end
 if line~="" then lines[#lines+1]=line end;return lines
end
local function lines(text,x,y,font,pitch,columns,maxLines)
 local list=wrap(text,columns)
 for i=1,math.min(#list,maxLines or #list) do paper.text(x,y+(i-1)*pitch,list[i],font,false) end
end
local function menuLabel(text,width)
 if paper.text_width(text,2)<=width then return text end
 local out='';for _,cp in utf8.codes(text)do local next=out..utf8.char(cp);if paper.text_width(next..'…',2)>width then break end;out=next end
 return out..'…'
end
function render(width,height)
 paper.header("Пятнашки")
 local columns=math.max(16,(width-40)//16)
 if S.screen=="menu" then
  local items=menuItems();local top=110;local pitch=math.max(42,paper.line_height(2)+18)
  local rows=math.max(1,(height-56-top)//pitch);local first=((S.menu-1)//rows)*rows+1
  for i=first,math.min(#items,first+rows-1)do local item=items[i];local title=item[2]
   if item[1]=="controls" then title="Управление: "..(S.mode==0 and "пустая клетка" or "фишки") end
   local y=top+(i-first)*pitch;local active=i==S.menu
   paper.rect(16,y,width-32,pitch-5,active,false,2)
   paper.text(28,y+7,menuLabel(title,width-60),2,active)
  end
  paper.hints("Назад","Выбор","Вверх","Вниз")
 elseif S.screen=="restart" then
  lines("Начать новую партию? Текущая партия будет заменена.",20,130,2,40,columns,6)
  paper.hints("Отмена","Начать","","")
 elseif S.screen=="help" then
  local list={}
  for _,text in ipairs(helpText) do for _,line in ipairs(wrap(text,columns)) do list[#list+1]=line end;list[#list+1]="" end
  local page=math.max(1,(height-190)//40);S.help=math.min(S.help,math.max(0,#list-page))
  for i=S.help+1,math.min(#list,S.help+page) do paper.text(20,112+(i-S.help-1)*40,list[i],2,false) end
  paper.hints("Назад","Назад","Вверх","Вниз")
 elseif S.screen=="won" then
  paper.rect(20,height//2-100,width-40,200,false,false,3)
  paper.text(40,height//2-70,"Головоломка решена!",1,false)
  paper.text(40,height//2-16,"Ходов: "..S.moves,2,false)
  paper.hints("Меню","Новая","","")
 else
  paper.text(20,106,"Ходов: "..S.moves,2,false)
  paper.text(20,146,S.mode==0 and "Управление: пустая клетка" or "Управление: фишки",3,false)
  local gap=6;local cell=math.min((width-48-3*gap)//4,(height-290-3*gap)//4)
  local size=cell*4+gap*3;local x0=(width-size)//2;local y0=190+math.max(0,(height-120-size-190)//2)
  for i,v in ipairs(S.tiles) do if v~=0 then
   local x=x0+((i-1)%4)*(cell+gap);local y=y0+((i-1)//4)*(cell+gap)
   paper.rect(x,y,cell,cell,false,false,2)
   paper.text(x+(cell-(v>9 and 34 or 18))//2,y+(cell-32)//2,tostring(v),1,false)
  end end
  if not S.saveFailed then paper.text(20,height-95,"В меню доступна отмена хода",3,false) end
  paper.hints("Меню","Новая","Влево","Вправо")
 end
 if S.saveFailed then lines("Не удалось сохранить игру. Проверьте SD-карту.",20,height-95,3,30,columns,2) end
end
