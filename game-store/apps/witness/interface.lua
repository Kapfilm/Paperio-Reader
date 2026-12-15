-- X4Classic / Русские досье и план места происшествия
local sites={"Архив","Вокзал","Оранжерея","Обсерватория","Типография","Радиостанция"}
local scenes={
 {"Исчезло завещание. У сейфа","найдена сорванная печать."},
 {"Поезд ушёл без проводника.","В кассе остался чужой билет."},
 {"Разбита теплица. На полу","следы земли и белая роза."},
 {"Купол заклинило в полночь.","Кто-то стёр запись сеанса."},
 {"Печатный станок остановлен.","На листах свежие отпечатки."},
 {"Эфир прервал чей-то голос.","Из студии пропала плёнка."}
}
local roles={
 {"архивист","курьер","юрист","историк","охранник","эксперт","нотариус"},
 {"кассир","носильщик","врач","певица","диспетчер","турист","ревизор"},
 {"флорист","садовник","фотограф","химик","ботаник","стажёр","директор"},
 {"инженер","астроном","техник","студентка","вахтёр","метеоролог","профессор"},
 {"редактор","печатник","наборщик","художница","мастер","автор","корректор"},
 {"ведущая","диктор","звукорежиссёр","актриса","механик","журналист","продюсер"}
}
local plans={
 {"Зал","Фонд","Сейф","Холл","Бюро","Пост"},
 {"Касса","Зал","Пост","Кафе","Холл","Склад"},
 {"Сад","Холл","Цех","Зал","Склад","Бар"},
 {"Пост","Зал","Купол","Холл","Бюро","Цех"},
 {"Цех","Склад","Бюро","Холл","Зал","Пост"},
 {"Эфир","Холл","Зал","Бар","Пост","Бюро"}
}
local inside={
 ["Зал"]="в зале",["Фонд"]="в фонде",["Сейф"]="в сейфовой",["Холл"]="в холле",
 ["Бюро"]="в бюро",["Пост"]="на посту",["Касса"]="в кассе",["Кафе"]="в кафе",
 ["Склад"]="на складе",["Сад"]="в саду",["Цех"]="в цехе",["Бар"]="в баре",
 ["Купол"]="под куполом",["Эфир"]="в эфирной"
}
local levels={"Легко","Средне","Сложно"}
local letters={"А","Б","В","Г","Д","Е","Ж"}
local cast={
 {{"Аня","Ани"},{"Борис","Бориса"},{"Вадим","Вадима"},{"Галя","Гали"},{"Денис","Дениса"},{"Егор","Егора"}},
 {{"Алла","Аллы"},{"Богдан","Богдана"},{"Виктор","Виктора"},{"Глаша","Глаши"},{"Дима","Димы"},{"Ефим","Ефима"}},
 {{"Ася","Аси"},{"Бруно","Бруно"},{"Влас","Власа"},{"Грета","Греты"},{"Давид","Давида"},{"Елисей","Елисея"}}
}
local items={"Диван","Стул","Цветок","Шкаф","Стол"}
local with={"диваном","стулом","цветком","шкафом","столом"}
local menu={"Продолжить","Отменить ход","Проверить отметки","Выбрать дело","Обвинить","Досье","Как играть","Предметы и знаки","Начать заново","Выйти в каталог"}
local help={
 {"Кто виновен?",
  "Жертва (Ж) была в комнате наедине с преступником. Разместите всех по уликам. В каждом ряду и столбце ровно один человек. Толстые линии разделяют комнаты.",
  "Ряды считаются сверху, столбцы слева. «Рядом» значит через общую сторону клетки, даже через стену. «Выше» и «левее» задают порядок.",
  "Когда все на местах, откройте меню и выберите «Обвинить»."},
 {"Как вести дело",
  "Стрелками выберите клетку. Нажмите «Выбор», укажите букву и подтвердите. Повтор буквы переносит её. Крестик исключает клетку.",
  "Удерживайте «Выбор» для перехода к уликам и обратно. Стрелки листают улики, короткое нажатие зачёркивает или возвращает улику.",
  "«Назад» открывает меню с досье и списком предметов. Ходы сохраняются автоматически."}
}
local id,n,site,rooms,answer,clues,culprit,furniture,people,area,won
local board,pos,clue,struck,history,completed
local view,selection,pick,chapter,level,number,message

local function person(i)
 return i==n and "Жертва" or people[i][1]
end
local function badge(i)
 return i==n and "Ж" or letters[i]
end
local function item(j) return furniture:byte(j)-48 end
local function room(j) return rooms:byte(j)-48 end
local function describe(code)
 local op=code:sub(1,1)
 local i,j=code:byte(2,3)
 i,j=i-48,j-48
 local a=person(i)
 if op=="R" then return a.." — ряд "..j
 elseif op=="C" then return a.." — столбец "..j
 elseif op=="A" then return a..(j==4 and " рядом со " or " рядом с ")..with[j]
 elseif op=="F" then return a..(j==1 and " на диване" or " на стуле")
 elseif op=="S" then return a..(j==4 and " в ряду со " or " в ряду с ")..with[j]
 elseif op=="D" then return a..(j==4 and " в столбце со " or " в столбце с ")..with[j]
 elseif op=="I" then return a.." "..inside[area[j]]
 elseif op=="N" then return a.." не "..inside[area[j]] end
 local b=j==n and "жертвы" or people[j][2]
 local phrases={U=" выше ",L=" левее ",V=" на ряд выше ",H=" на столбец левее "}
 return a..phrases[op]..b
end

local function replace(s,i,c) return s:sub(1,i-1)..c..s:sub(i+1) end
local function validBoard(s)
 return #s==n*n and not s:find("[^0-"..n.."x]")
end
local function correct()
 for i=1,n do
  local j=answer[i]
  if board:sub(j,j)~=tostring(i) then return false end
 end
 return true
end
local function reset()
 board=string.rep("0",n*n)
 pos,clue,struck,history=1,1,0,{}
 view,message,won="board","",false
end
local function open(k,data)
 id,n=k,5+(k-1)//200
 local coords,codes
 site,rooms,coords,codes,furniture=witnessCase(id)
 area,people=plans[site],cast[(id-1)//6%3+1]
 answer,clues={},{}
 for i,code in ipairs(codes) do clues[i]=describe(code) end
 for i=1,n do
  local r,c=coords:byte(i*2-1,i*2)
  answer[i]=(r-49)*n+c-48
 end
 for i=1,n-1 do
  if room(answer[i])==room(answer[n]) then culprit=i end
 end
 reset()
 local marks,p,q,bits,closed,past=data:match("^([0-7x]+):(%d+):(%d+):(%d+):([01]):([0-7x]*)$")
 if marks and validBoard(marks) then
  board=marks
  pos=math.max(1,math.min(n*n,tonumber(p)))
  clue=math.max(1,math.min(#clues,tonumber(q)))
  struck=tonumber(bits)% (1<<#clues)
  for j=1,math.min(#past,n*n*64),n*n do
   local s=past:sub(j,j+n*n-1)
   if validBoard(s) then history[#history+1]=s end
  end
  won=closed=="1" and correct()
  if won then view="won" end
 end
end
local function state()
 return table.concat({board,pos,clue,struck,won and 1 or 0,table.concat(history)},":")
end
function serialize()
 return "W2:"..id..":"..completed..":"..state()
end
function init(saved,resume)
 local k,done,data=saved:match("^W2:(%d+):([01]*):?(.*)$")
 k=tonumber(k)
 local fresh=not k or k<1 or k>600
 completed=(done and #done==600) and done or string.rep("0",600)
 open(fresh and 1 or k,data or "")
 selection,pick,chapter,level,number=1,1,1,1,1
 if fresh then view="dossier" end
end
local function switch(k)
 if k==id then view=won and "won" or "board";return end
 if not paper.save("scene-"..id,state()) then
  view,message="board","Ошибка записи на карту памяти"
  return
 end
 local saved=paper.load("scene-"..k)
 open(k,saved)
 if saved=="" then view="dossier" end
end
local function mark()
 local value=pick<=n and tostring(pick) or pick==n+1 and "x" or "0"
 local nextBoard=board
 if pick<=n then
  if item(pos)>2 then message="Клетка занята предметом";return end
  for j=1,n*n do
   local s=board:sub(j,j)
   if j~=pos and s~="0" and s~="x" and s~=value and
     ((j-1)//n==(pos-1)//n or (j-1)%n==(pos-1)%n) then
    message="Ряд или столбец уже занят"
    return
   end
  end
  nextBoard=board:gsub(value,"0")
 end
 nextBoard=replace(nextBoard,pos,value)
 if nextBoard==board then return end
 if #history>=64 then table.remove(history,1) end
 history[#history+1]=board
 board=nextBoard
 won=false
 if select(2,board:gsub("[1-7]",""))==n then message="Меню — Обвинить" end
end
local function undo()
 view="board"
 if #history>0 then board=table.remove(history);won=false else message="Нет ходов для отмены" end
end
local function check()
 local count=0
 for j=1,n*n do
  local mark=board:sub(j,j)
  if mark=="x" then
   for i=1,n do if answer[i]==j then count=count+1 end end
  elseif mark~="0" and answer[tonumber(mark)]~=j then count=count+1 end
 end
 message=count==0 and "Ошибок в отметках нет" or "Неверных отметок  "..count
end
function event(key)
 if key=="long_back" then paper.exit();return end
 message=""
 local step=(key=="up" or key=="left") and -1 or (key=="down" or key=="right") and 1 or 0
 local horizontal=key=="left" or key=="right"
 local ok,back=key=="confirm",key=="back"
 if view=="board" or view=="clues" then
  if key=="long_confirm" then view=view=="board" and "clues" or "board"
  elseif key=="undo" then undo()
  elseif view=="clues" then
   if back then view="board"
   elseif ok then struck=struck~(1<<(clue-1))
   else clue=(clue-1+step)%#clues+1 end
  elseif back then selection,view=1,"menu"
  elseif ok then view,pick="pick",1
  elseif horizontal then pos=(pos-1)//n*n+(pos-1+step)%n+1
  else pos=(pos-1+step*n)%(n*n)+1 end
 elseif view=="pick" then
  if back then view="board"
  elseif ok then view="board";mark()
  else pick=(pick-1+step)%(n+2)+1 end
 elseif view=="menu" then
  if back then view="board"
  elseif ok then
   view="board"
   if selection==2 then undo()
   elseif selection==3 then check()
   elseif selection==4 then level,number,view=n-4,(id-1)%200+1,"choose"
   elseif selection==5 then
    if select(2,board:gsub("[1-7]",""))==n then pick,view=1,"accuse"
    else message="Сначала расставьте всех" end
   elseif selection==6 then view="dossier"
   elseif selection==7 then view,chapter="help",1
   elseif selection==8 then view="legend"
   elseif selection==9 then view="reset"
   elseif selection==10 then paper.exit() end
  else selection=(selection-1+step)%#menu+1 end
 elseif view=="dossier" or view=="legend" then
  if back or ok then view="board" end
 elseif view=="accuse" then
  if back then view="board"
  elseif ok then
   view="board"
   if not correct() then message="Проверьте расстановку"
   elseif pick~=culprit then message="Это не виновник"
   else
    completed=replace(completed,id,"1")
    view,won="won",true
   end
  else pick=(pick-1+step)%(n-1)+1 end
 elseif view=="choose" then
  if back then view="menu"
  elseif ok then view="number"
  else level=(level-1+step)%3+1 end
 elseif view=="number" then
  if back then view="choose"
  elseif ok then switch((level-1)*200+number)
  else number=(number-1+step*(horizontal and 10 or 1))%200+1 end
 elseif view=="reset" then
  if back then view="menu" elseif ok then reset() end
 elseif view=="help" then
  if back or (ok and chapter==2) then view="board"
  elseif ok or step~=0 then chapter=3-chapter end
 elseif view=="won" then
  if ok then switch(id%600+1) elseif back then selection,view=1,"menu" end
 end
end

local P=paper
local function label(cx,cy,s,f,white)
 f=f or 2
 P.text(cx-P.text_width(s,f)//2,cy-P.text_height(f)//2,s,f,white or false)
end
local function icon(i,x,y)
 if i==1 then
  P.rect(x-13,y-10,27,18,false,false,2)
  P.rect(x-17,y-4,6,14,true)
  P.rect(x+12,y-4,6,14,true)
  P.line(x-11,y,x+11,y,2)
  P.line(x,y-9,x,y,2)
  P.rect(x-13,y+8,3,5,true)
  P.rect(x+11,y+8,3,5,true)
 elseif i==2 then
  P.rect(x-9,y-12,19,11,false,false,2)
  P.rect(x-10,y,21,4,true)
  P.rect(x-9,y+4,3,9,true)
  P.rect(x+7,y+4,3,9,true)
 elseif i==3 then
  P.line(x,y+1,x,y-13,2)
  P.line(x,y+1,x-9,y-7,2)
  P.line(x,y+1,x+9,y-7,2)
  P.circle(x-10,y-8,3,true)
  P.circle(x+10,y-8,3,true)
  P.rect(x-9,y+1,19,3,true)
  P.rect(x-6,y+4,13,9,false,false,2)
 elseif i==4 then
  P.rect(x-12,y-13,25,27,false,false,2)
  P.line(x-10,y,x+10,y,2)
  for k=-7,5,4 do
   P.rect(x+k,y-9,2,9,true)
   P.rect(x+k+2,y+3,2,9,true)
  end
 elseif i==5 then
  P.rect(x-16,y-8,33,5,true)
  P.rect(x-13,y-3,3,15,true)
  P.rect(x+11,y-3,3,15,true)
 end
end
local function token(i,x,y)
 if i==n then P.circle(x,y,16,true)
 else P.circle(x,y,16,true,true);P.circle(x,y,16,false,false,2) end
 label(x,y-2,badge(i),3,i==n)
end
local function grid(w)
 local step=392//n
 local side=n*step
 local x0,y0=(w-side)//2,154
 for i=1,n do
  local mid=(i-1)*step+step//2
  label(x0+mid,y0-17,tostring(i),3)
  label(x0-20,y0+mid,tostring(i),3)
 end
 local named={}
 for j=1,n*n do
  local x,y=x0+(j-1)%n*step,y0+(j-1)//n*step
  local ri=room(j)
  P.rect(x,y,step+1,step+1,false)
  if j>n and ri~=room(j-n) then P.rect(x-1,y-2,step+4,5,true) end
  if (j-1)%n>0 and ri~=room(j-1) then P.rect(x-2,y-1,5,step+4,true) end
  local cursor=j==pos and view~="clues"
  if cursor then
   P.rect(x+4,y+4,step-7,step-7,false,false,3)
   P.rect(x+4,y+4,8,8,true)
   P.rect(x+step-11,y+step-11,8,8,true)
  end
  local cx,cy=x+step//2,y+step//2
  if not named[ri] then
   named[ri]=true
   local title=area[ri]
   local large=(step>=64 or board:sub(j,j)=="0") and P.text_width(title,3)<=step-12
   label(cx,y+(large and (step>=64 and 15 or 12) or 11),title,large and 3 or 4)
   cy=cy+(large and (step>=64 and 9 or 8) or 5)
  end
  local m=board:sub(j,j)
  icon(item(j),cx,cy)
  if m=="x" then
   P.line(cx-12,cy-12,cx+12,cy+12,3)
   P.line(cx-12,cy+12,cx+12,cy-12,3)
  elseif m~="0" then token(tonumber(m),cx,cy) end
 end
 P.rect(x0-2,y0-2,side+5,side+5,false,false,5)
end
local function drawBoard(w,h)
 label(w//2,102,sites[site].."   ·   "..levels[n-4].."   "..((id-1)%200+1).."/200",3)
 grid(w)
 local here=area[room(pos)].."   ·   "..(items[item(pos)] or "Пол")
 if view=="pick" then
  label(w//2,574,pick<=n and person(pick) or pick==n+1 and "Исключить клетку" or "Очистить клетку")
  local step=(w-24)//(n+2)
  for i=1,n+2 do
   local x=(w-step*(n+2))//2+(i-1)*step
   P.rect(x+2,608,step-4,58,i==pick,false,2)
   label(x+step//2,637,i<=n and badge(i) or i==n+1 and "×" or "–",1,i==pick)
  end
  label(w//2,700,here,3)
  P.hints("Назад","Выбор","Влево","Вправо")
  return
 end
 local focus=view=="clues"
 local pitch=math.max(P.line_height(2),33)
 local rows=math.max(1,(h-690)//pitch)
 local start=((clue-1)//rows)*rows+1
 local last=math.min(start+rows-1,#clues)
 for i=start,last do
  local y=554+(i-start)*pitch
  if focus and i==clue then P.rect(10,y,w-20,pitch,false,false,2) end
  label(37,y+pitch//2,tostring(i),3)
  local f=P.text_width(clues[i],2)<=w-84 and 2 or 3
  P.text(66,y+(pitch-P.text_height(f))//2,clues[i],f)
  if struck & (1<<(i-1))~=0 then P.line(64,y+pitch//2,68+P.text_width(clues[i],f),y+pitch//2,2) end
 end
 P.line(16,h-131,w-16,h-131,1)
 label(w//2,h-114,here.."    "..start.."–"..last.."/"..#clues,3)
 label(w//2,h-82,message~="" and message or focus and "Удерживайте «Выбор» для поля" or "Удерживайте «Выбор» для улик",3)
 if focus then P.hints("Поле","Метка","Пред.","След.")
 else P.hints("Меню","Клетка","Влево","Вправо") end
end
local function dossier(w)
 label(w//2,119,sites[site].."   ·   Дело № "..((id-1)%200+1),2)
 label(w//2,173,scenes[site][1],2)
 label(w//2,207,scenes[site][2],2)
 P.line(24,238,w-24,238,2)
 for i=1,n do
  local y=270+(i-1)*51
  token(i,50,y)
  local line=i==n and "Жанна — "..roles[site][7].." (жертва)" or person(i).." — "..roles[site][i]
  local f=P.text_width(line,2)<=w-103 and 2 or 3
  P.text(86,y-P.text_height(f)//2,line,f)
 end
 P.line(24,607,w-24,607,2)
 label(w//2,639,"Кто остался с жертвой наедине?")
 label(w//2,685,"Правила и предметы в меню",3)
 P.hints("Поле","Играть","","")
end
local function legend(w)
 label(w//2,129,"Предметы и знаки",1)
 for i=1,5 do
  local y=200+(i-1)*60
  icon(i,58,y)
  P.text(100,y-P.text_height(2)//2,items[i]..(i<3 and " — можно сидеть" or " — место занято"),2)
 end
 P.line(30,480,w-30,480,2)
 token(1,58,528)
 token(n,58,584)
 P.text(100,514,"Подозреваемый",2)
 P.text(100,570,"Жертва",2)
 label(w//2,652,"Стены показаны жирными линиями",3)
 P.hints("Поле","Поле","","")
end
local function drawHelp(w)
 local page=help[chapter]
 label(w//2,135,page[1].."   "..chapter.."/2",1)
 local y=184
 for i=2,#page do
  local line=""
  for word in page[i]:gmatch("%S+") do
   local nextLine=line=="" and word or line.." "..word
   if P.text_width(nextLine,2)>w-52 then
    P.text(26,y,line,2)
    y=y+P.line_height(2)
    line=word
   else line=nextLine end
  end
  P.text(26,y,line,2)
  y=y+P.line_height(2)+15
 end
 P.hints("Поле",chapter==1 and "Далее" or "Играть","Пред.","След.")
end
function render(w,h)
 P.header("Последний свидетель")
 P.controls(view=="board" or view=="clues",false,true)
 if view=="dossier" then dossier(w)
 elseif view=="legend" then legend(w)
 elseif view=="help" then drawHelp(w)
 elseif view=="menu" or view=="choose" then
  local list=view=="menu" and menu or levels
  local index=view=="menu" and selection or level
  label(w//2,140,view=="menu" and "Расследование" or "Сложность",1)
  for i,title in ipairs(list) do
   local y=171+(i-1)*49
   if view=="choose" then
    local size=tostring(i+4)
    title=title.."     "..size.." × "..size
   end
   P.rect(24,y,w-48,46,i==index,false,2)
   label(w//2,y+22,title,2,i==index)
  end
  local _,count=completed:gsub("1","")
  label(w//2,h-100,"Раскрыто дел   "..count.." из 600")
  P.hints("Назад","Выбор","Вверх","Вниз")
 elseif view=="number" then
  label(w//2,165,levels[level],1)
  label(w//2,260,"Дело № "..number.." из 200",1)
  local k=(level-1)*200+number
  label(w//2,320,sites[witnessCase(k)])
  if completed:sub(k,k)=="1" then label(w//2,375,"Дело раскрыто") end
  label(w//2,510,"Вверх и вниз меняют номер на 1")
  label(w//2,560,"Влево и вправо — на 10")
  P.hints("Назад","Открыть","– 10","+ 10")
 elseif view=="accuse" then
  label(w//2,133,"Кто виновен?",1)
  label(w//2,193,"Кто был наедине с жертвой?")
  for i=1,n-1 do
   local y=240+(i-1)*71
   P.rect(36,y,w-72,61,i==pick,false,2)
   label(w//2,y+29,badge(i).."   "..person(i),2,i==pick)
  end
  P.hints("Назад","Виновен","Вверх","Вниз")
 elseif view=="won" then
  label(w//2,178,"Дело раскрыто!",1)
  P.circle(w//2,290,49,false,false,4)
  label(w//2,290,badge(culprit),1)
  label(w//2,403,person(culprit).." — "..roles[site][culprit])
  label(w//2,466,"В этой комнате были только")
  label(w//2,504,person(culprit).." и жертва.")
  label(w//2,580,"Место — «"..area[room(answer[n])].."»",1)
  P.hints("Меню","Далее","","")
 elseif view=="reset" then
  label(w//2,350,"Стереть все отметки этого дела?")
  P.hints("Назад","Стереть","","")
 else drawBoard(w,h) end
end
