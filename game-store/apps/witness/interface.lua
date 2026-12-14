-- X4Classic. The firmware writes serialize() atomically after each event.
local sites={"Архив","Вокзал","Оранжерея","Обсерватория","Типография","Радиостанция"}
local levels={"Легко","Средне","Сложно"}
local letters={"А","Б","В","Г","Д","Е","Ж"}
local menu={"Продолжить","Отменить ход","Проверить отметки","Выбрать дело","Начать заново","Как играть","Выйти в каталог"}
local help={
 {"Кто видел вспышку?",
  "Окно есть только в одной комнате. Её клетки отмечены точками в углу. В ней был ровно один человек. Найдите его по показаниям.",
  "Расставьте все буквы на плане. В каждой строке и каждом столбце должен быть ровно один человек. Жирные линии разделяют комнаты.",
  "Ряды считаются сверху, столбцы слева. «Выше» и «левее» задают порядок, даже если люди в разных комнатах."},
 {"Как вести дело",
  "Стрелками выберите клетку. Нажмите «Выбор», укажите букву и подтвердите. Повторная установка буквы переносит её. Крестик исключает клетку.",
  "Удерживайте «Выбор» для перехода к уликам и обратно. Стрелки листают улики, короткое нажатие зачёркивает или возвращает улику.",
  "«Назад» открывает меню. Можно отменить ход, проверить отметки или выбрать дело. Прогресс сохраняется автоматически."}
}
local id,n,site,rooms,answer,clues,witness
local board,pos,clue,struck,history,completed
local view,selection,pick,chapter,level,number,message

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
 view,message="board",""
end
local function open(k,data)
 id,n=k,5+(k-1)//200
 local coords
 site,rooms,coords,clues=witnessCase(id)
 answer={}
 for i=1,n do
  local r,c=coords:byte(i*2-1,i*2)
  local j=(r-49)*n+c-48
  answer[i]=j
  if rooms:sub(j,j)=="1" then witness=letters[i] end
 end
 reset()
 local marks,p,q,bits,past=data:match("^([0-7x]+):(%d+):(%d+):(%d+):([0-7x]*)$")
 if marks and validBoard(marks) then
  board=marks
  pos=math.max(1,math.min(n*n,tonumber(p)))
  clue=math.max(1,math.min(#clues,tonumber(q)))
  struck=tonumber(bits)% (1<<#clues)
  for j=1,math.min(#past,n*n*64),n*n do
   local s=past:sub(j,j+n*n-1)
   if validBoard(s) then history[#history+1]=s end
  end
  if correct() then view="won" end
 end
end
local function state()
 return table.concat({board,pos,clue,struck,table.concat(history)},":")
end
function serialize()
 return "W1:"..id..":"..completed..":"..state()
end
function init(saved,resume)
 local k,done,data=saved:match("^W1:(%d+):([01]*):?(.*)$")
 k=tonumber(k)
 local fresh=not k or k<1 or k>600
 completed=(done and #done==600) and done or string.rep("0",600)
 open(fresh and 1 or k,data or "")
 selection,pick,chapter,level,number=1,1,1,1,1
 if fresh then view="help" end
end
local function switch(k)
 if k==id then view=correct() and "won" or "board";return end
 if not paper.save("case-"..id,state()) then
  view,message="board","Ошибка записи на карту памяти"
  return
 end
 open(k,paper.load("case-"..k))
end
local function mark()
 local value=pick<=n and tostring(pick) or pick==n+1 and "x" or "0"
 local nextBoard=board
 if pick<=n then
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
 if correct() then
  completed=replace(completed,id,"1")
  view="won"
 elseif select(2,board:gsub("[1-7]",""))==n then message="Есть ошибка в расстановке" end
end
local function undo()
 view="board"
 if #history>0 then board=table.remove(history) else message="Нет ходов для отмены" end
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
   elseif selection==5 then view="reset"
   elseif selection==6 then view,chapter="help",1
   elseif selection==7 then paper.exit() end
  else selection=(selection-1+step)%#menu+1 end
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
local function grid(w)
 local step=350//n
 local side=n*step
 local x0,y0=(w-side)//2,165
 for i=1,n do
  local mid=(i-1)*step+step//2
  label(x0+mid,y0-18,tostring(i),3)
  label(x0-20,y0+mid,tostring(i),3)
 end
 for j=1,n*n do
  local x,y=x0+(j-1)%n*step,y0+(j-1)//n*step
  local room=rooms:sub(j,j)
  P.rect(x,y,step+1,step+1,false)
  if j>n and room~=rooms:sub(j-n,j-n) then P.rect(x-1,y-2,step+4,5,true) end
  if (j-1)%n>0 and room~=rooms:sub(j-1,j-1) then P.rect(x-2,y-1,5,step+4,true) end
  local cursor=j==pos and view~="clues"
  if cursor then P.rect(x+5,y+5,step-9,step-9,true) end
  if room=="1" then P.circle(x+11,y+11,3,true,cursor) end
  local m=board:sub(j,j)
  if m~="0" then label(x+step//2,y+step//2,m=="x" and "×" or letters[tonumber(m)],1,cursor) end
 end
 P.rect(x0-2,y0-2,side+5,side+5,false,false,5)
end
local function drawBoard(w,h)
 local title=sites[site].."  ·  "..levels[n-4].."  ·  "..((id-1)%200+1).."/200"
 label(w//2,114,title,2)
 grid(w)
 if view=="pick" then
  label(w//2,555,pick<=n and "Поставить букву" or pick==n+1 and "Исключить клетку" or "Очистить клетку")
  local step=(w-24)//(n+2)
  for i=1,n+2 do
   local x=(w-step*(n+2))//2+(i-1)*step
   P.rect(x+2,593,step-4,58,i==pick,false,2)
   label(x+step//2,622,i<=n and letters[i] or i==n+1 and "×" or "–",1,i==pick)
  end
  label(w//2,700,"Повтор буквы перенесёт её",3)
  P.hints("Назад","Выбор","Влево","Вправо")
  return
 end
 local focus=view=="clues"
 local pitch=math.max(P.line_height(2),32)
 local rows=math.max(1,(h-145-526)//pitch)
 local start=((clue-1)//rows)*rows+1
 for i=start,math.min(start+rows-1,#clues) do
  local y=526+(i-start)*pitch
  if focus and i==clue then P.rect(12,y,w-24,pitch,false,false,2) end
  label(45,y+pitch//2,tostring(i),3)
  P.text(78,y+(pitch-P.text_height(2))//2,clues[i],2)
  if struck & (1<<(i-1))~=0 then P.line(74,y+pitch//2,80+P.text_width(clues[i],2),y+pitch//2,2) end
 end
 P.line(16,h-141,w-16,h-141,1)
 label(w//2,h-120,"Улики   "..start.."–"..math.min(start+rows-1,#clues).." из "..#clues,3)
 label(w//2,h-84,message~="" and message or focus and "Удерживайте «Выбор» для поля" or "Удерживайте «Выбор» для улик",3)
 if focus then P.hints("Поле","Метка","Пред.","След.")
 else P.hints("Меню","Клетка","Влево","Вправо") end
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
 if view=="help" then drawHelp(w)
 elseif view=="menu" or view=="choose" then
  local list=view=="menu" and menu or levels
  local index=view=="menu" and selection or level
  label(w//2,140,view=="menu" and "Расследование" or "Сложность",1)
  for i,title in ipairs(list) do
   local y=195+(i-1)*65
   if view=="choose" then
    local size=tostring(i+4)
    title=title.."     "..size.." × "..size
   end
   P.rect(24,y,w-48,56,i==index,false,2)
   label(w//2,y+28,title,2,i==index)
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
 elseif view=="won" then
  label(w//2,270,"Дело раскрыто!",1)
  P.circle(w//2,385,50,false,false,4)
  label(w//2,385,witness,1)
  label(w//2,500,"Свидетель найден у окна")
  P.hints("Меню","Далее","","")
 elseif view=="reset" then
  label(w//2,350,"Стереть все отметки этого дела?")
  P.hints("Назад","Стереть","","")
 else drawBoard(w,h) end
end
