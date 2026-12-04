-- Paperio Sudoku: rules, generation seeds, menus and saves live on the SD card.
-- Copyright (c) 2026 Kapfilm. MIT License.
-- Permission is hereby granted, free of charge, to any person obtaining a copy
-- of this software and associated documentation files (the "Software"), to deal
-- in the Software without restriction, including without limitation the rights
-- to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
-- of the Software, and to permit persons to whom the Software is furnished to do
-- so, subject to the following conditions: The above copyright notice and this
-- permission notice shall be included in all copies or substantial portions.
-- THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
-- IMPLIED, INCLUDING BUT NOT LIMITED TO MERCHANTABILITY, FITNESS FOR A PARTICULAR
-- PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
-- BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
-- CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
-- SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

local S={fixed={},user={},notes={},solution={},level=0,elapsed=0,cursor=41,notesMode=false,mistakes=0,hints=3,
 screen='menu',selected=1,palette=false,paletteIndex=0,lastDigit=1,hasGame=false,recorded=false,history={},scroll=0,saveFailed=false}
local stats={best={0,0,0},count={0,0,0},started={0,0,0}}
local names={'Лёгкая','Средняя','Сложная'}
local screens={menu=0,playing=1,game_menu=2,won=3,stats=4,restart=5,new=6,rules=7}
local screenNames={[0]='menu','playing','game_menu','won','stats','restart','new','rules'}
local lastTime,lastBoard,lastStats=0,nil,nil
local function now() return paper.time() end
local function clock() local t=now();if S.screen=='playing' and t>=lastTime then S.elapsed=math.min(65535,S.elapsed+t-lastTime) end;lastTime=t end
local function u16(n) return string.char(n%256,n//256) end
local function read16(b,i) local a,c=b:byte(i,i+1);return c and a+256*c or nil end
local function resetStats() stats={best={0,0,0},count={0,0,0},started={0,0,0}} end
local function statsBytes() local t={string.char(1)};for _,array in ipairs({stats.best,stats.count,stats.started}) do for i=1,3 do t[#t+1]=u16(array[i]) end end;return table.concat(t) end
local function decodeStats(b)
 if type(b)~='string' or #b~=19 or b:byte(1)~=1 then return false end
 local p=2;for _,array in ipairs({stats.best,stats.count,stats.started}) do for i=1,3 do array[i]=read16(b,p);p=p+2 end end;return true
end
local function value(i) return S.fixed[i]~=0 and S.fixed[i] or S.user[i] end
local function solved() for i=1,81 do if value(i)~=S.solution[i] then return false end end;return true end
local function validSolution(a)
 for r=0,8 do local row,col,box=0,0,0
  for c=0,8 do
   local x,y,z=a[r*9+c+1],a[c*9+r+1],a[(r//3*3+c//3)*9+(r%3*3+c%3)+1]
   if not x or x<1 or x>9 or not y or y<1 or y>9 or not z or z<1 or z>9 then return false end
   row=row|(1<<x);col=col|(1<<y);box=box|(1<<z)
  end
  if row~=1022 or col~=1022 or box~=1022 then return false end
 end;return true
end
local function boardBytes()
 local t={string.char(1,S.level),u16(S.elapsed),string.char((S.cursor-1)//9,(S.cursor-1)%9,S.notesMode and 1 or 0,S.mistakes,S.hints)}
 for _,array in ipairs({S.fixed,S.user}) do for i=1,81 do t[#t+1]=string.char(array[i]) end end
 for i=1,81 do t[#t+1]=u16(S.notes[i]) end
 for i=1,81 do t[#t+1]=string.char(S.solution[i]) end;return table.concat(t)
end
local function decodeBoard(b)
 if type(b)~='string' or #b~=414 or b:byte(1)~=1 then return false end
 local level,row,col,mode,mistakes,hints=b:byte(2),b:byte(5,9)
 if level>2 or row>8 or col>8 or mode>1 or hints>3 then return false end
 local fixed,user,notes,solution={},{},{},{}
 for i=1,81 do fixed[i]=b:byte(9+i);user[i]=b:byte(90+i);notes[i]=read16(b,172+(i-1)*2);solution[i]=b:byte(333+i)
  if fixed[i]>9 or user[i]>9 or notes[i]>1022 or notes[i]&1~=0 or (fixed[i]~=0 and (fixed[i]~=solution[i] or user[i]~=0 or notes[i]~=0)) then return false end
 end
 if not validSolution(solution) then return false end
 S.fixed,S.user,S.notes,S.solution=fixed,user,notes,solution;S.level=level;S.cursor=row*9+col+1;S.notesMode=mode==1;S.mistakes=mistakes;S.hints=hints;S.elapsed=read16(b,3);S.history={};S.hasGame=true;return true
end
local function save(force)
 clock();local b=S.hasGame and boardBytes() or 'completed';local s=statsBytes();local okay=true
 if force or b~=lastBoard then if paper.save('sudoku',b) then lastBoard=b else okay=false end end
 if force or s~=lastStats then if paper.save('sudoku-stats',s) then lastStats=s else okay=false end end
 S.saveFailed=not okay;return okay
end
local function shuffle(a) for i=#a,2,-1 do local n=math.random(i);a[i],a[n]=a[n],a[i] end;return a end
local ALL=1022
local bitCounts={[0]=0};for i=1,1023 do bitCounts[i]=bitCounts[i>>1]+(i&1) end
local generation=nil
local function emptyBoard()
 S.fixed={};S.solution={};S.user={};S.notes={}
 for r=0,8 do for c=0,8 do local i=r*9+c+1;S.solution[i]=(r*3+r//3+c)%9+1;S.fixed[i]=S.solution[i];S.user[i]=0;S.notes[i]=0 end end
end
local function newSolver(board,limit,randomized)
 local q={board={table.unpack(board)},rows={},cols={},boxes={},stack={},count=0,limit=limit,randomized=randomized,mode='descend',done=false}
 for i=1,9 do q.rows[i]=0;q.cols[i]=0;q.boxes[i]=0 end
 for i=1,81 do local d=q.board[i];if d~=0 then local r,c=(i-1)//9,(i-1)%9;local box=(r//3)*3+c//3+1;local bit=1<<d
  if (q.rows[r+1]|q.cols[c+1]|q.boxes[box])&bit~=0 then q.done=true;return q end
  q.rows[r+1]=q.rows[r+1]|bit;q.cols[c+1]=q.cols[c+1]|bit;q.boxes[box]=q.boxes[box]|bit
 end end;return q
end
local function solverPlace(q,i,d)
 local r,c=(i-1)//9,(i-1)%9;local box=(r//3)*3+c//3+1;local bit=1<<d
 q.board[i]=d;q.rows[r+1]=q.rows[r+1]|bit;q.cols[c+1]=q.cols[c+1]|bit;q.boxes[box]=q.boxes[box]|bit
end
local function solverRemove(q,i,d)
 local r,c=(i-1)//9,(i-1)%9;local box=(r//3)*3+c//3+1;local bit=1<<d
 q.board[i]=0;q.rows[r+1]=q.rows[r+1]~bit;q.cols[c+1]=q.cols[c+1]~bit;q.boxes[box]=q.boxes[box]~bit
end
local function solverPick(q,frame)
 local n=q.randomized and math.random(bitCounts[frame.mask]) or 1
 for d=1,9 do local bit=1<<d;if frame.mask&bit~=0 then n=n-1;if n==0 then frame.mask=frame.mask~bit;frame.digit=d;solverPlace(q,frame.i,d);return end end end
end
local function solverStep(q)
 if q.done then return end
 if q.mode=='backtrack' then
  local frame=q.stack[#q.stack];if not frame then q.done=true;return end
  solverRemove(q,frame.i,frame.digit)
  if frame.mask==0 then q.stack[#q.stack]=nil else solverPick(q,frame);q.mode='descend' end;return
 end
 local best,mask,count=nil,0,10
 for i=1,81 do if q.board[i]==0 then local r,c=(i-1)//9,(i-1)%9;local bits=ALL&~(q.rows[r+1]|q.cols[c+1]|q.boxes[(r//3)*3+c//3+1]);local n=bitCounts[bits]
  if n==0 then q.mode='backtrack';return end
  if n<count then best,mask,count=i,bits,n;if n==1 then break end end
 end end
 if not best then q.count=q.count+1;if not q.answer then q.answer={table.unpack(q.board)} end
  if q.count>=q.limit then q.done=true else q.mode='backtrack' end;return
 end
 local frame={i=best,mask=mask,digit=0};q.stack[#q.stack+1]=frame;solverPick(q,frame)
end
local function finishGeneration()
 local g=generation;S.fixed,S.solution=g.puzzle,g.solution;S.user={};S.notes={};for i=1,81 do S.user[i]=0;S.notes[i]=0 end
 S.level=g.level;S.elapsed=0;S.cursor=41;S.notesMode=false;S.mistakes=0;S.hints=3;S.palette=false;S.paletteIndex=0;S.lastDigit=1;S.history={};S.hasGame=true;S.recorded=false;S.screen='playing';lastTime=now()
 generation=nil;stats.started[S.level+1]=math.min(65535,stats.started[S.level+1]+1);save()
end
local function generationTick()
 local g=generation;if not g then return end
 for step=1,32 do if g.solver.done then break end;solverStep(g.solver) end
 if not g.solver.done then paper.again();return end
 if g.phase=='fill' then
  if g.solver.count~=1 then generation=nil;S.screen='menu';S.saveFailed=true;return end
  g.solution=g.solver.answer;g.puzzle={table.unpack(g.solution)};g.order=shuffle({1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,80,81});g.at=0;g.removed=0;g.phase='dig'
 else
  if g.solver.count==1 then g.removed=g.removed+1 else g.puzzle[g.cell]=g.saved end
 end
 if g.removed>=({38,46,52})[g.level+1] or g.at==81 then finishGeneration();return end
 g.at=g.at+1;g.cell=g.order[g.at];g.saved=g.puzzle[g.cell];g.puzzle[g.cell]=0;g.solver=newSolver(g.puzzle,2,false);paper.again()
end
local function newGame(level)
 if not save(true) then return false end
 local previous=serialize();local board={};for i=1,81 do board[i]=0 end
 generation={previous=previous,level=level,phase='fill',solver=newSolver(board,1,true)};S.screen='generating';paper.again();return true
end
local function remember(i)
 if #S.history==128 then table.remove(S.history,1) end
 S.history[#S.history+1]={i,S.user[i],S.notes[i],S.mistakes,S.hints}
end
local function win()
 if not solved() then return false end
 if not S.recorded then local n=S.level+1;stats.count[n]=math.min(65535,stats.count[n]+1);if stats.best[n]==0 or S.elapsed<stats.best[n] then stats.best[n]=math.max(1,S.elapsed) end;S.recorded=true end
 S.screen='won';S.palette=false;save();return true
end
local function place(i,d)
 if S.fixed[i]~=0 or d<0 or d>9 then return false end
 if S.notesMode and d~=0 and S.user[i]~=0 then return false end
 remember(i)
 if S.notesMode and d~=0 then S.notes[i]=S.notes[i]~(1<<d)
 else S.user[i]=d;S.notes[i]=0;if d~=0 then S.lastDigit=d;if d~=S.solution[i] then S.mistakes=math.min(255,S.mistakes+1) end end end
 save();if solved() then win() end;return true
end
local function undo()
 local p=S.history[#S.history];if not p then return false end;S.history[#S.history]=nil
 S.cursor=p[1];S.user[p[1]]=p[2];S.notes[p[1]]=p[3];S.mistakes=p[4];S.hints=p[5];S.palette=false;S.screen='playing';lastTime=now();save();return true
end
local function hint()
 if S.hints==0 then return false end;local cells={}
 for i=1,81 do if S.fixed[i]==0 and S.user[i]==0 then cells[#cells+1]=i end end
 if #cells==0 then return false end;local i=cells[math.random(#cells)];remember(i);S.user[i]=S.solution[i];S.notes[i]=0;S.cursor=i;S.hints=S.hints-1;save();win();return true
end
local function hasConflict(i,d)
 local r,c=(i-1)//9,(i-1)%9
 for j=1,81 do if i~=j and value(j)==d then local y,x=(j-1)//9,(j-1)%9;if y==r or x==c or (y//3==r//3 and x//3==c//3) then return true end end end;return false
end
local function remaining(d) local n=9;for i=1,81 do if S.solution[i]==d and value(i)==d then n=n-1 end end;return n end
local function mainItems() local a={};if S.hasGame then a[#a+1]='Продолжить' end;for _,name in ipairs(names) do a[#a+1]='Новая: '..name end;a[#a+1]='Статистика';a[#a+1]='Как играть';a[#a+1]='Вернуться в каталог';return a end
local gameItems={'Продолжить','Заметки','Подсказка','Проверить ошибки','Отменить ход','Начать заново','Новая игра','В меню Судоку'}
local function leave() if save(true) then paper.exit() end end
function serialize()
 if generation then return generation.previous end
 clock();local t={'SDK1',boardBytes(),statsBytes(),string.char(screens[S.screen],S.selected,S.palette and 1 or 0,S.paletteIndex,S.lastDigit,S.hasGame and 1 or 0,S.recorded and 1 or 0),u16(S.scroll),u16(#S.history)}
 for _,p in ipairs(S.history) do t[#t+1]=string.char(p[1],p[2])..u16(p[3])..string.char(p[4],p[5]) end;return table.concat(t)
end
local function restore(b)
 if type(b)~='string' or #b<448 or #b>1216 or b:sub(1,4)~='SDK1' then return false end
 if not decodeBoard(b:sub(5,418)) or not decodeStats(b:sub(419,437)) then return false end
 local screen,selected,palette,paletteIndex,lastDigit,hasGame,recorded=b:byte(438,444);local count=read16(b,447)
 if not screenNames[screen] or selected<1 or selected>8 or palette>1 or paletteIndex>9 or lastDigit<1 or lastDigit>9 or hasGame>1 or recorded>1 or count>128 or #b~=448+6*count then return false end
 local history={};for n=1,count do local at=449+(n-1)*6;local i,u,lo,hi,m,h=b:byte(at,at+5);local notes=lo+256*hi;if i<1 or i>81 or S.fixed[i]~=0 or u>9 or notes>1022 or notes&1~=0 or h>3 then return false end;history[n]={i,u,notes,m,h} end
 S.screen=screenNames[screen];S.selected=selected;S.palette=palette==1;S.paletteIndex=paletteIndex;S.lastDigit=lastDigit;S.hasGame=hasGame==1;S.recorded=recorded==1;S.scroll=read16(b,445);S.history=history;return true
end
function init(saved,resume)
 generation=nil;resetStats();emptyBoard()
 S.level=0;S.elapsed=0;S.cursor=41;S.notesMode=false;S.mistakes=0;S.hints=3;S.hasGame=false;S.recorded=false;S.history={};S.screen='menu';S.selected=1;S.palette=false;S.paletteIndex=0;S.lastDigit=1;S.scroll=0;S.saveFailed=false
 if not restore(saved) then
  resetStats();for _,suffix in ipairs({'','-backup','-temporary'}) do if decodeStats(paper.load('sudoku-stats'..suffix)) then break end end
  local found=false;for _,suffix in ipairs({'','-backup','-temporary'}) do local b=paper.load('sudoku'..suffix);if b=='completed' then break end;if decodeBoard(b) then found=true;break end end
  S.hasGame=found;S.screen=resume and found and (solved() and 'won' or 'playing') or 'menu';S.recorded=found and solved()
 end
 if not resume then S.screen='menu';S.selected=1;S.palette=false end;lastTime=now();lastBoard=S.hasGame and boardBytes() or 'completed';lastStats=statsBytes()
end
function event(key)
 if generation then
  if key=='back' or key=='long_back' then local previous=generation.previous;generation=nil;init(previous,true);S.screen='menu';S.selected=1
  elseif key=='tick' then generationTick() else paper.again() end;return
 end
 clock();if key=='long_back' then leave();return end
 if S.screen=='menu' then local items=mainItems();S.selected=math.min(S.selected,#items)
  if key=='up' or key=='left' then S.selected=(S.selected+#items-2)%#items+1 elseif key=='down' or key=='right' then S.selected=S.selected%#items+1
  elseif key=='back' then leave() elseif key=='confirm' then local n=S.selected-(S.hasGame and 1 or 0)
   if n==0 then S.screen=solved() and 'won' or 'playing';lastTime=now() elseif n<=3 then newGame(n-1) elseif n==4 then S.screen='stats' elseif n==5 then S.screen='rules';S.scroll=0 else leave() end
  end
 elseif S.screen=='playing' then
  if key=='back' then if S.palette then S.palette=false else S.screen='game_menu';S.selected=1 end
  elseif key=='undo' then undo()
  elseif key=='confirm' then if S.palette then place(S.cursor,S.paletteIndex==9 and 0 or S.paletteIndex+1);S.palette=false elseif S.fixed[S.cursor]==0 then S.palette=true;S.paletteIndex=S.user[S.cursor]~=0 and 9 or S.lastDigit-1 end
  elseif key=='up' or key=='down' or key=='left' or key=='right' then local dr=key=='up' and -1 or key=='down' and 1 or 0;local dc=key=='left' and -1 or key=='right' and 1 or 0
   if S.palette then S.paletteIndex=((S.paletteIndex//5+dr+2)%2)*5+(S.paletteIndex%5+dc+5)%5 else S.cursor=(((S.cursor-1)//9+dr+9)%9)*9+((S.cursor-1)%9+dc+9)%9+1 end
  end
 elseif S.screen=='game_menu' then
  if key=='up' or key=='left' then S.selected=(S.selected+#gameItems-2)%#gameItems+1 elseif key=='down' or key=='right' then S.selected=S.selected%#gameItems+1
  elseif key=='back' then S.screen='playing';lastTime=now() elseif key=='confirm' then
   if S.selected==1 or S.selected==4 then S.screen='playing';lastTime=now()
   elseif S.selected==2 then S.notesMode=not S.notesMode;S.screen='playing';lastTime=now();save()
   elseif S.selected==3 then hint();if S.screen~='won' then S.screen='playing';lastTime=now() end
   elseif S.selected==5 then undo()
   elseif S.selected==6 then S.screen='restart'
   elseif S.selected==7 then S.screen='new'
   else S.screen='menu';S.selected=1;save() end
  end
 elseif S.screen=='restart' or S.screen=='new' then
  if key=='back' then S.screen='game_menu' elseif key=='confirm' then if S.screen=='new' then newGame(S.level) else for i=1,81 do S.user[i]=0;S.notes[i]=0 end;S.mistakes=0;S.hints=3;S.elapsed=0;S.cursor=41;S.notesMode=false;S.history={};S.palette=false;S.recorded=false;S.screen='playing';lastTime=now();save() end end
 elseif S.screen=='won' then if key=='undo' then undo() elseif key=='confirm' then newGame(S.level) elseif key=='back' then S.screen='menu';S.selected=1 end
 elseif S.screen=='stats' then if key=='back' or key=='confirm' then S.screen='menu';S.selected=1 end
 elseif S.screen=='rules' then if key=='back' then S.screen='menu';S.selected=1 elseif key=='up' or key=='left' then S.scroll=math.max(0,S.scroll-1) elseif key=='down' or key=='right' or key=='confirm' then S.scroll=math.min(100,S.scroll+1) end end
end
local function wrap(text,columns)
 local out,line,length={},'',0;for word in text:gmatch('%S+') do local n=utf8.len(word);if length>0 and length+n+1>columns then out[#out+1]=line;line='';length=0 end;line=line..(length>0 and ' ' or '')..word;length=length+(length>0 and 1 or 0)+n end;if line~='' then out[#out+1]=line end;return out
end
local rules='Заполните поле цифрами от 1 до 9. В каждой строке, столбце и квадрате 3 на 3 каждая цифра встречается один раз. Исходные цифры изменить нельзя. Выберите клетку стрелками, затем нажмите Выбор: откроется панель цифр. X стирает запись. Заметки включаются в меню: выбирайте возможные цифры, повторный выбор убирает заметку. Неправильные цифры отмечены крестом. Ошибки считаются, но партия не прерывается. В каждой партии доступны три подсказки. Меню позволяет отменить ход, начать заново и сохранить игру. Таймер идёт только во время игры, а в меню и во сне останавливается.'
-- Notes use a fixed 10x14-pixel glyph: readable at every interface size.
-- Each bitmap is 16x16, with transparent padding; one draw command per digit.
local noteBitmaps={'0c000c003c003c000c000c000c000c000c000c000c000c003f003f0000000000','3f003f00c0c0c0c000c000c0030003000c000c0030003000ffc0ffc000000000','ff00ff0000c000c000c000c03f003f0000c000c000c000c0ff00ff0000000000','030003000f000f0033003300c300c300ffc0ffc0030003000300030000000000','ffc0ffc0c000c000c000c000ff00ff0000c000c000c000c0ff00ff0000000000','3f003f00c000c000c000c000ff00ff00c0c0c0c0c0c0c0c03f003f0000000000','ffc0ffc000c000c0030003000c000c0030003000300030003000300000000000','3f003f00c0c0c0c0c0c0c0c03f003f00c0c0c0c0c0c0c0c03f003f0000000000','3f003f00c0c0c0c0c0c0c0c03fc03fc000c000c000c000c03f003f0000000000'}
local function noteDigit(x,y,d,white) paper.bitmap(x,y,16,noteBitmaps[d],white or false) end
-- Match the native LightGray fill: one dark pixel in each 2x2 square.
-- Tiling at native pixel scale preserves an even gray texture on e-paper.
local grayTiles={}
local function gray(x,y,width,height)
 for dy=0,height-1,16 do for dx=0,width-1,16 do
  local w,h=math.min(16,width-dx),math.min(16,height-dy)
  local px,py=(x+dx)%2,(y+dy)%2;local key=w..':'..h..':'..px..':'..py
  local bitmap=grayTiles[key]
  if not bitmap then
   local rows={}
   for row=0,15 do
    local mask=0
    if row<h and (py+row)%2==0 then for col=0,w-1 do if (px+col)%2==0 then mask=mask|(1<<(15-col)) end end end
    rows[#rows+1]=string.format('%04x',mask)
   end
   bitmap=table.concat(rows);grayTiles[key]=bitmap
  end
  paper.bitmap(x+dx,y+dy,16,bitmap)
 end end
end
local function ruleLines(width)
 local result,line={},''
 for word in rules:gmatch('%S+')do
  local next=line..(line==''and''or' ')..word
  if line~=''and paper.text_width(next,2)>width then result[#result+1]=line;line=word else line=next end
 end
 if line~=''then result[#result+1]=line end
 return result
end

function render(width,height)
 clock();paper.header('Судоку')
 if S.screen=='generating' then
  paper.text(35,250,'Создаём головоломку...',2,false);paper.text(35,300,'Проверяем единственность',3,false);paper.text(35,335,'решения. Подождите.',3,false);paper.hints('Отмена','','','');return
 elseif S.screen=='playing' or S.screen=='won' then
  paper.text(18,104,names[S.level+1]..' · '..string.format('%02d:%02d',S.elapsed//60,S.elapsed%60),3,false)
  paper.text(260,104,'Ошибки: '..S.mistakes,3,false)
  if S.screen=='won' then paper.rect(18,240,width-36,200,false,false,3);paper.text(40,270,'Судоку решено!',1,false);paper.text(40,328,'Хорошая работа!',2,false);paper.hints('Меню','Новая','','');return end
  local cell=math.min(48,(width-40)//9);local left=(width-cell*9)//2;local top=145
  local row,col=(S.cursor-1)//9,(S.cursor-1)%9
  if not S.palette then
   for n=0,8 do
    if n~=col then gray(left+n*cell+1,top+row*cell+1,cell-2,cell-2) end
    if n~=row then gray(left+col*cell+1,top+n*cell+1,cell-2,cell-2) end
   end
  end
  local selectedDigit=S.palette and S.paletteIndex<9 and S.paletteIndex+1 or 0
  for i=1,81 do local r,c=(i-1)//9,(i-1)%9;local x,y=left+c*cell,top+r*cell
   local cursor=i==S.cursor;local inverted=cursor and not S.palette
   if cursor then
    if inverted then paper.rect(x+1,y+1,cell-2,cell-2,true)
    elseif S.notes[i]~=0 and value(i)==0 then paper.rect(x+1,y+1,cell-2,cell-2,false,false,1)
    else paper.rect(x+2,y+2,cell-4,cell-4,false,false,3) end
   end
   local v=value(i)
   if selectedDigit~=0 and v==selectedDigit then paper.rect(x+2,y+2,cell-4,cell-4,false,false,2) end
   if v~=0 then local font=S.fixed[i]~=0 and 1 or 2;paper.text(x+(cell-18)//2,y+7,tostring(v),font,inverted)
    if S.fixed[i]==0 and v~=S.solution[i] then paper.line(x+5,y+5,x+cell-6,y+cell-6,2);paper.line(x+cell-6,y+5,x+5,y+cell-6,2) end
   else for d=1,9 do if S.notes[i]&(1<<d)~=0 then noteDigit(x+3+((d-1)%3)*14,y+2+((d-1)//3)*15,d,inverted) end end end
  end
  -- Rectangular strokes keep vertical and horizontal separators equally thick.
  for n=0,9 do local stroke=n%3==0 and 3 or 1;local half=stroke//2
   paper.rect(left-half,top+n*cell-half,9*cell+stroke,stroke,true)
   paper.rect(left+n*cell-half,top-half,stroke,9*cell+stroke,true)
  end
  paper.text(20,top+9*cell+8,(S.notesMode and 'Заметки: вкл.' or 'Заметки: выкл.')..' · Подсказки: '..S.hints,3,false)
  local pcell=(width-40)//5;local py=height-178
  for i=0,9 do local x=20+(i%5)*pcell;local y=py+(i//5)*47;local active=S.palette and i==S.paletteIndex
   if not active and i<9 and remaining(i+1)==0 then gray(x+3,y+1,pcell-6,40) end
   paper.rect(x+2,y,pcell-4,42,active,false,2);paper.text(x+pcell//2-9,y+5,i==9 and 'X' or tostring(i+1),1,active)
  end
  paper.hints('Меню',S.palette and 'Ввод' or 'Цифры','Влево','Вправо')
 elseif S.screen=='menu' or S.screen=='game_menu' then
  local items=S.screen=='menu' and mainItems() or gameItems
  local top=110;local pitch=math.max(42,paper.line_height(2)+18)
  local rows=math.max(1,(height-56-top)//pitch);local first=((S.selected-1)//rows)*rows+1
  for i=first,math.min(#items,first+rows-1) do local title=items[i];local y=top+(i-first)*pitch;local active=i==S.selected
   paper.rect(16,y,width-32,pitch-5,active,false,2);paper.text(28,y+7,title,2,active)
  end
  paper.hints('Назад','Выбор','Вверх','Вниз')
 elseif S.screen=='stats' then
  paper.text(20,110,'Статистика',1,false)
  for n=1,3 do local y=170+(n-1)*150;paper.text(20,y,names[n],2,false);paper.text(20,y+40,'Решено: '..stats.count[n]..' · Начато: '..stats.started[n],3,false);paper.text(20,y+75,stats.best[n]>0 and ('Лучшее: '..string.format('%02d:%02d',stats.best[n]//60,stats.best[n]%60)) or 'Рекорда пока нет',3,false) end
  paper.hints('Назад','Назад','','')
 elseif S.screen=='rules' then
  local top=110;local pitch=paper.line_height(2)+4;local lines=ruleLines(width-40)
  local count=math.max(1,(height-56-top)//pitch);S.scroll=math.min(S.scroll,math.max(0,#lines-count))
  for i=S.scroll+1,math.min(#lines,S.scroll+count)do paper.text(20,top+(i-S.scroll-1)*pitch,lines[i],2,false)end
  paper.hints('Назад','Далее','Вверх','Вниз')
 else local text=S.screen=='restart' and 'Начать эту головоломку заново?' or 'Создать новую головоломку?';for i,line in ipairs(wrap(text,25)) do paper.text(20,160+(i-1)*40,line,2,false) end;paper.hints('Отмена','Начать','','') end
 if S.saveFailed then paper.text(20,height-68,'Ошибка сохранения на SD',3,false) end
end
