--[[
Peg Solitaire board layouts and gameplay adapted from:
https://github.com/omer-faruq-xteink/touch-licorice-apps/tree/main/apps/pegsolitaire
Source revision (main.lua blob): 25fbcba06122e566168f00e7cc4d6f936a5c3cf4
Paperio adaptation: external Lua application, button UI, localization and private SD saves.

MIT License

Copyright (c) 2026 Omer Faruk Inel

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
]]
-- Paperio Yoga: executable application, rules and presentation live on the SD card.
-- Rules/layout adapted from Omer Faruk Inel's MIT-licensed Peg Solitaire.
-- Paperio's port, input handling, persistence and Russian presentation: Kapfilm.
local S = {kind=0, cells={}, index={}, pegs={}, jumps={}, history={}, cursor=1,
           picked=0, screen="menu", menu=1, help=0, best={33,15}, saveFailed=false}
local screens={menu=0,playing=1,help=2,restart=3}
local screenNames={[0]="menu","playing","help","restart"}
local storageKeys={[0]="peg-english",[1]="peg-triangle"}
local menuNames={"Продолжить","Отменить ход","Начать заново","Поле","Как играть","Вернуться в каталог"}
local helpText={
  "Оставьте на поле одну фишку.",
  "Выберите фишку кнопкой «Выбор», затем выберите свободную лунку через соседнюю фишку. Перепрыгнутая фишка исчезнет.",
  "На английском поле прыгайте по горизонтали и вертикали. На треугольном поле можно прыгать и по диагонали вдоль рядов.",
  "Идеальное решение: последняя фишка остаётся в лунке, которая была пустой в начале.",
  "Стрелки перемещают курсор. «Назад» отменяет выбор фишки или открывает меню. В меню доступны отмена хода, другое поле и новая партия.",
  "Оба поля сохраняются отдельно. После выхода, сна и повторной установки можно продолжить игру, если сохранения не удалены."
}
local function index(row,col)
  if row<0 or row>(S.kind==0 and 6 or 4) or col<0 or col>(S.kind==0 and 6 or row) then return nil end
  return S.index[row*8+col]
end
local function initialHole() return S.kind==0 and index(3,3) or 1 end
local function reset(kind)
  S.kind=kind;S.cells={};S.index={};S.pegs={};S.jumps={};S.history={}
  for row=0,(kind==0 and 6 or 4) do
    for col=0,(kind==0 and 6 or row) do
      if kind==1 or (row>=2 and row<=4) or (col>=2 and col<=4) then
        local i=#S.cells+1
        S.cells[i]={row=row,col=col};S.index[row*8+col]=i;S.pegs[i]=true
      end
    end
  end
  local directions={{0,2},{0,-2},{2,0},{-2,0}}
  if kind==1 then directions[#directions+1]={2,2};directions[#directions+1]={-2,-2} end
  for from,cell in ipairs(S.cells) do
    S.jumps[from]={}
    for _,d in ipairs(directions) do
      local to=index(cell.row+d[1],cell.col+d[2])
      local over=index(cell.row+d[1]//2,cell.col+d[2]//2)
      if to and over then S.jumps[from][#S.jumps[from]+1]={to=to,over=over} end
    end
  end
  S.pegs[initialHole()]=false;S.cursor=initialHole();S.picked=0
end
local function jumped(from,to)
  if not S.jumps[from] then return nil end
  for _,j in ipairs(S.jumps[from]) do if j.to==to then return j.over end end
end
local function legal(from,to)
  local over=jumped(from,to)
  return over and S.pegs[from] and S.pegs[over] and S.pegs[to]==false
end
local function canJump(from)
  if not S.pegs[from] then return false end
  for _,j in ipairs(S.jumps[from]) do if S.pegs[j.over] and not S.pegs[j.to] then return true end end
  return false
end
local function anyMove()
  for i=1,#S.cells do if canJump(i) then return true end end
  return false
end
local function count()
  local n=0;for i=1,#S.cells do if S.pegs[i] then n=n+1 end end;return n
end
local function jump(from,to)
  if not legal(from,to) then return false end
  S.pegs[from]=false;S.pegs[jumped(from,to)]=false;S.pegs[to]=true
  S.history[#S.history+1]={from=from,to=to};return true
end
local function undo()
  local j=S.history[#S.history]
  if not j then return false end
  S.pegs[j.from]=true;S.pegs[jumped(j.from,j.to)]=true;S.pegs[j.to]=false
  S.history[#S.history]=nil;S.picked=0;return true
end
local function encodeBoard()
  local parts={"PEG",string.char(1,S.kind,#S.history)}
  for _,j in ipairs(S.history) do parts[#parts+1]=string.char(j.from-1,j.to-1) end
  return table.concat(parts)
end
local function decodeBoard(data,kind)
  if type(data)~="string" or #data<6 or #data>68 or data:sub(1,4)~="PEG\1" or
      data:byte(5)~=kind or data:byte(6)>31 or #data~=6+2*data:byte(6) then return false end
  reset(kind)
  for at=7,#data,2 do
    if not jump(data:byte(at)+1,data:byte(at+1)+1) then reset(kind);return false end
  end
  return true
end
local function loadBoard(kind)
  reset(kind)
  for _,suffix in ipairs({"","-backup","-temporary"}) do
    if decodeBoard(paper.load(storageKeys[kind]..suffix),kind) then break end
  end
  S.cursor=initialHole();S.picked=0
end
local function save()
  if not anyMove() then S.best[S.kind+1]=math.min(S.best[S.kind+1],count()) end
  local a=paper.save(storageKeys[S.kind],encodeBoard())
  local b=paper.save("peg-prefs","PEG"..string.char(1,S.kind,S.best[1],S.best[2]))
  S.saveFailed=not(a and b)
  return not S.saveFailed
end
local function restoreState(data)
  if type(data)~="string" or #data<18 or #data>90 or data:sub(1,4)~="YOG\1" then return false end
  local kind,cursor,picked,screen,menu,help,best0,best1=data:byte(5,12)
  if kind>1 or screen>3 or menu<1 or menu>6 or help>80 or best0<1 or best0>33 or best1<1 or best1>15 then return false end
  if not decodeBoard(data:sub(13),kind) then return false end
  if cursor<1 or cursor>#S.cells or picked>#S.cells then return false end
  if picked>0 and not canJump(picked) then picked=0 end
  S.cursor=cursor;S.picked=picked;S.screen=screenNames[screen];S.menu=menu;S.help=help;S.best={best0,best1}
  return true
end
function serialize()
  return "YOG"..string.char(1,S.kind,S.cursor,S.picked,screens[S.screen],S.menu,S.help,S.best[1],S.best[2])..encodeBoard()
end
function init(saved,resume)
  S.best={33,15};S.menu=1;S.help=0;S.saveFailed=false
  local kind=0
  for _,suffix in ipairs({"","-backup","-temporary"}) do
    local prefs=paper.load("peg-prefs"..suffix)
    if type(prefs)=="string" and #prefs==7 and prefs:sub(1,4)=="PEG\1" and prefs:byte(5)<=1 then
      kind=prefs:byte(5)
      if prefs:byte(6)>=1 and prefs:byte(6)<=33 then S.best[1]=prefs:byte(6) end
      if prefs:byte(7)>=1 and prefs:byte(7)<=15 then S.best[2]=prefs:byte(7) end
      break
    end
  end
  if not restoreState(saved) then loadBoard(kind);S.screen=resume and "playing" or "menu" end
  if not resume then S.screen="menu" end
end
local function navigate(dr,dc)
  local origin=S.cells[S.cursor];local current=S.cursor;local score=10000
  local oy=origin.row*2;local ox=S.kind==1 and origin.col*2-origin.row or origin.col*2
  for i,cell in ipairs(S.cells) do
    local y=cell.row*2-oy;local x=(S.kind==1 and cell.col*2-cell.row or cell.col*2)-ox
    local along=dr~=0 and y*dr or x*dc
    local across=math.abs(dr~=0 and x or y)
    if along>0 and along+4*across<score then current=i;score=along+4*across end
  end
  S.cursor=current
end
local function choose()
  if S.pegs[S.cursor] then
    S.picked=S.picked==S.cursor and 0 or (canJump(S.cursor) and S.cursor or 0)
  elseif S.picked>0 and jump(S.picked,S.cursor) then S.picked=0;save() end
end
local function leave()
  if save() then paper.exit() else S.screen="playing" end
end
function event(key)
  if key=="long_back" then leave();return end
  if S.screen=="menu" then
    if key=="up" or key=="left" then S.menu=(S.menu+4)%6+1
    elseif key=="down" or key=="right" then S.menu=S.menu%6+1
    elseif key=="back" then leave()
    elseif key=="confirm" then
      if S.menu==1 then S.screen="playing"
      elseif S.menu==2 then undo();save();S.screen="playing"
      elseif S.menu==3 then S.screen="restart"
      elseif S.menu==4 then
        if save() then loadBoard(1-S.kind);save() else S.screen="playing" end
      elseif S.menu==5 then S.screen="help";S.help=0
      else leave() end
    end
  elseif S.screen=="restart" then
    if key=="confirm" then reset(S.kind);save();S.screen="playing"
    elseif key=="back" then S.screen="menu" end
  elseif S.screen=="help" then
    if key=="up" or key=="left" then S.help=math.max(0,S.help-1)
    elseif key=="down" or key=="right" then S.help=math.min(80,S.help+1)
    elseif key=="back" or key=="confirm" then S.screen="menu" end
  else
    if key=="up" then navigate(-1,0)
    elseif key=="down" then navigate(1,0)
    elseif key=="left" then navigate(0,-1)
    elseif key=="right" then navigate(0,1)
    elseif key=="confirm" then choose()
    elseif key=="undo" then undo();save()
    elseif key=="back" then
      if S.picked>0 then S.picked=0 else S.screen="menu";S.menu=1;save() end
    end
  end
end
local function boardName() return S.kind==0 and "Английское поле" or "Треугольное поле" end
local function wrap(text,columns)
  local lines={};local line="";local length=0
  for word in text:gmatch("%S+") do
    local n=utf8.len(word) or #word
    if length>0 and length+1+n>columns then lines[#lines+1]=line;line="";length=0 end
    line=line..(length>0 and " " or "")..word;length=length+(length>0 and 1 or 0)+n
  end
  if line~="" then lines[#lines+1]=line end
  return lines
end
local function textLines(lines,x,y,font,lineHeight,maxLines)
  for i=1,math.min(#lines,maxLines or #lines) do paper.text(x,y+(i-1)*lineHeight,lines[i],font,false) end
end
local function menuLabel(text,width)
 if paper.text_width(text,2)<=width then return text end
 local out='';for _,cp in utf8.codes(text)do local next=out..utf8.char(cp);if paper.text_width(next..'…',2)>width then break end;out=next end
 return out..'…'
end
function render(width,height)
  paper.header("Йога")
  local lineHeight=40;local columns=math.max(16,(width-40)//15)
  if S.screen=="menu" then
    local top=110;local pitch=math.max(42,paper.line_height(2)+18)
    local rows=math.max(1,(height-56-top)//pitch);local first=((S.menu-1)//rows)*rows+1
    for i=first,math.min(#menuNames,first+rows-1)do local title=menuNames[i]
      if i==4 then title="Поле: "..(S.kind==0 and "Английское" or "Треугольное") end
      local y=top+(i-first)*pitch;local active=i==S.menu
      paper.rect(16,y,width-32,pitch-5,active,false,2)
      paper.text(28,y+7,menuLabel(title,width-60),2,active)
    end
    paper.hints("Назад","Выбор","Вверх","Вниз")
  elseif S.screen=="restart" then
    textLines(wrap("Начать новую партию? Текущая партия на этом поле будет заменена.",columns),20,120,2,lineHeight,8)
    paper.hints("Отмена","Начать","","")
  elseif S.screen=="help" then
    local lines={}
    for _,paragraph in ipairs(helpText) do
      for _,line in ipairs(wrap(paragraph,columns)) do lines[#lines+1]=line end
      lines[#lines+1]=""
    end
    local page=math.max(1,(height-190)//lineHeight)
    S.help=math.min(S.help,math.max(0,#lines-page))
    for i=S.help+1,math.min(#lines,S.help+page) do paper.text(20,112+(i-S.help-1)*lineHeight,lines[i],2,false) end
    paper.hints("Назад","Назад","Вверх","Вниз")
  else
    paper.text(20,106,boardName(),3,false)
    paper.text(20,132,"Фишек: "..count().."   Ходов: "..#S.history,3,false)
    local rows=S.kind==0 and 7 or 5
    local top=170;local bottom=height-190
    local pitch=math.max(14,math.min((width-48)//rows,math.max(1,bottom-top)//rows,66))
    local y0=top+math.max(0,(bottom-top-rows*pitch)//2)+pitch//2
    local x0=(width-rows*pitch)//2+pitch//2
    local radius=math.max(4,pitch//3)
    for i,cell in ipairs(S.cells) do
      local x=S.kind==0 and x0+cell.col*pitch or width//2+(2*cell.col-cell.row)*pitch//2
      local y=y0+cell.row*pitch
      if S.pegs[i] then paper.circle(x,y,radius,false,false,3)
      else paper.circle(x,y,math.max(3,radius//3),true,false,1) end
      if S.picked>0 and legal(S.picked,i) then paper.circle(x,y,radius,false,false,2) end
      if i==S.picked then paper.rect(x-radius-5,y-radius-5,2*radius+11,2*radius+11,false,false,2) end
      if i==S.cursor then local edge=pitch//2-2;paper.rect(x-edge,y-edge,2*edge+1,2*edge+1,false,false,2) end
    end
    local message=S.picked>0 and "Выберите свободную лунку для прыжка." or "Выберите фишку, которой можно прыгнуть."
    if not anyMove() then
      if count()==1 and S.pegs[initialHole()] then message="Идеально! Одна фишка в начальной лунке."
      elseif count()==1 then message="Победа! На поле осталась одна фишка."
      else message="Ходов больше нет. Попробуйте отменить ход." end
    end
    if S.saveFailed then message="Не удалось сохранить игру. Проверьте SD-карту." end
    textLines(wrap(message,columns),20,height-160,2,lineHeight,2)
    if not anyMove() and not S.saveFailed then paper.text(20,height-85,"Лучший результат: "..S.best[S.kind+1],3,false) end
    paper.hints("Меню","Выбор","Влево","Вправо")
  end
end
