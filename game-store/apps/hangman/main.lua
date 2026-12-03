-- Paperio Hangman: game, words and interface are installed on SD.
-- Copyright (c) 2026 Kapfilm. MIT License.
-- Permission is hereby granted, free of charge, to any person obtaining a copy
-- of this software and associated documentation files (the "Software"), to deal
-- in the Software without restriction, including without limitation the rights
-- to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
-- of the Software, and to permit persons to whom the Software is furnished to
-- do so, subject to the following conditions: The above copyright notice and
-- this permission notice shall be included in all copies or substantial portions
-- of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
-- EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
-- MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
-- IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
-- DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
-- ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
-- DEALINGS IN THE SOFTWARE.
local banks={{{{{"ELEPHANT","Largest land animal"},{"PENGUIN","A bird that swims"},{"DOLPHIN","Clever sea mammal"},{"HAMSTER","Small pet with cheek pouches"},{"GIRAFFE","The tallest animal"},{"OCTOPUS","Sea animal with eight arms"}},{{"VOLCANO","A mountain that erupts"},{"RAINBOW","Colours after rain"},{"OCEAN","Vast body of salt water"},{"FOREST","A large area of trees"},{"THUNDER","The sound after lightning"},{"GLACIER","A slowly moving river of ice"}},{{"COMPASS","Shows directions"},{"LANTERN","A portable light"},{"KEYBOARD","Keys used for typing"},{"TELESCOPE","Makes distant things look near"},{"BACKPACK","A bag carried on the back"},{"UMBRELLA","Used when it rains"}}},{{{"AXOLOTL","Amphibian that keeps its juvenile features"},{"PANGOLIN","Mammal protected by overlapping scales"},{"CASSOWARY","Large flightless bird with a casque"},{"NARWHAL","Arctic whale with a long tusk"},{"CHINCHILLA","Andean rodent with extremely dense fur"},{"ORANGUTAN","Great ape native to Asian rainforests"},{"ARMADILLO","Mammal covered with bony armour"},{"PLATYPUS","Egg-laying mammal with a broad bill"}},{{"PERMAFROST","Ground that remains frozen for years"},{"EQUINOX","Day when light and darkness are nearly equal"},{"ESTUARY","Where a river meets the sea"},{"ARCHIPELAGO","A group of islands"},{"AVALANCHE","A fast-moving mass descending a mountain"},{"GEYSER","A hot spring that erupts intermittently"},{"TUNDRA","Treeless biome of the far north"},{"BIOSPHERE","All regions of Earth where life exists"}},{{"BAROMETER","Instrument that measures air pressure"},{"PERISCOPE","Optical device used to see over obstacles"},{"ABACUS","Ancient calculating frame with beads"},{"COMPRESSOR","Machine that raises the pressure of a gas"},{"CARABINER","Metal loop with a spring-loaded gate"},{"METRONOME","Device that marks a steady musical beat"},{"SEXTANT","Navigation instrument using celestial angles"},{"KALEIDOSCOPE","Tube that forms changing symmetrical patterns"}}}},{{{{"СЛОН","Самое крупное животное на суше"},{"ПИНГВИН","Птица, которая отлично плавает"},{"ДЕЛЬФИН","Умное морское млекопитающее"},{"ХОМЯК","Питомец с защёчными мешками"},{"ЖИРАФ","Самое высокое животное"},{"ОСЬМИНОГ","Морское животное с восемью щупальцами"}},{{"ВУЛКАН","Гора, которая извергается"},{"РАДУГА","Цветная дуга после дождя"},{"ОКЕАН","Огромный водоём с солёной водой"},{"ЛЕС","Большая территория, покрытая деревьями"},{"ГРОЗА","Дождь с громом и молниями"},{"ЛЕДНИК","Медленно движущаяся масса льда"}},{{"КОМПАС","Показывает стороны света"},{"ФОНАРЬ","Переносной источник света"},{"КЛАВИАТУРА","Клавиши для набора текста"},{"ТЕЛЕСКОП","Приближает далёкие объекты"},{"РЮКЗАК","Сумка, которую носят за спиной"},{"ЗОНТ","Защищает от дождя"}}},{{{"АКСОЛОТЛЬ","Земноводное, сохраняющее признаки личинки"},{"ПАНГОЛИН","Млекопитающее, покрытое крупными чешуйками"},{"КАЗУАР","Крупная нелетающая птица с шлемом на голове"},{"НАРВАЛ","Арктический кит с длинным бивнем"},{"ШИНШИЛЛА","Горный грызун с очень густым мехом"},{"ОРАНГУТАН","Человекообразная обезьяна из лесов Азии"},{"БРОНЕНОСЕЦ","Млекопитающее с костяным панцирем"},{"УТКОНОС","Яйцекладущее млекопитающее с широким клювом"}},{{"МЕРЗЛОТА","Грунт, остающийся замёрзшим много лет"},{"РАВНОДЕНСТВИЕ","День, когда светлое и тёмное время почти равны"},{"ЭСТУАРИЙ","Устье реки, расширяющееся к морю"},{"АРХИПЕЛАГ","Группа близко расположенных островов"},{"ЛАВИНА","Масса снега, быстро сходящая со склона"},{"ГЕЙЗЕР","Источник, периодически выбрасывающий горячую воду"},{"ТУНДРА","Безлесная природная зона Крайнего Севера"},{"БИОСФЕРА","Область планеты, где существует жизнь"}},{{"БАРОМЕТР","Прибор для измерения атмосферного давления"},{"ПЕРИСКОП","Оптический прибор для наблюдения из укрытия"},{"СЧЁТЫ","Старинное приспособление для вычислений"},{"КОМПРЕССОР","Машина для сжатия и подачи газа"},{"КАРАБИН","Металлическая петля с подпружиненной защёлкой"},{"МЕТРОНОМ","Прибор, задающий равномерный музыкальный темп"},{"СЕКСТАНТ","Навигационный прибор для измерения углов"},{"КАЛЕЙДОСКОП","Трубка с меняющимися симметричными узорами"}}}}}
-- END WORD BANK
local S,P,stats={},{},{}
local alphabetText={"ABCDEFGHIJKLMNOPQRSTUVWXYZ","АБВГДЕЁЖЗИЙКЛМНОПРСТУФХЦЧШЩЪЫЬЭЮЯ"}
local categories={"Животные","Природа","Предметы"}
local screens={menu=0,playing=1,won=2,lost=3,stats=4,entry=5,ready=6}
local screenNames={[0]="menu","playing","won","lost","stats","entry","ready"}
local function letters(text)
 local t={};if not utf8.len(text) then return nil end
 for _,c in utf8.codes(text) do t[#t+1]=utf8.char(c) end;return t
end
local function alphabet(lang) return letters(alphabetText[lang+1]) end
local function bank(lang,cat,diff) return banks[lang+1][diff+1][cat+1] end
local function currentWord() return S.custom~="" and S.custom or bank(S.lang,S.cat,S.diff)[S.index+1][1] end
local function maxMisses() return S.diff==1 and 5 or 6 end
local function hintAvailable() return S.custom=="" and S.diff==0 end
local function guessed(i) return (S.mask & (1<<i))~=0 end
local function contains(i)
 local wanted=alphabet(S.lang)[i+1];return currentWord():find(wanted,1,true)~=nil
end
local function solved()
 local chars=letters(currentWord());local charsAlphabet=alphabet(S.lang)
 for _,char in ipairs(chars) do
  for i,c in ipairs(charsAlphabet) do if c==char and not guessed(i-1) then return false end end
 end;return true
end
local function validCustom(word,lang,empty)
 if empty and word=="" then return true end
 local chars=letters(word);if not chars or #chars<3 or #chars>14 then return false end
 local allowed={};for _,char in ipairs(alphabet(lang)) do allowed[char]=true end
 for _,char in ipairs(chars) do if not allowed[char] then return false end end;return true
end
local function prefBytes() return string.char(2,P.lang,P.cat,P.diff) end
local function statsBytes() return string.char(1)..string.pack('<I4I4',stats.wins,stats.losses) end
local function boardBytes()
 if not S.active or S.custom~="" then return 'completed' end
 return string.char(2,S.lang,S.cat,S.diff,S.index,S.misses,S.cursor,S.hint and 1 or 0)..string.pack('<I8',S.mask)
end
local savedBoard,savedPrefs,savedStats
local function save(force)
 local good=true
 local function write(key,value,previous)
  if force or previous~=value then if not paper.save(key,value) then good=false;return previous end end;return value
 end
 savedPrefs=write('hangman-prefs',prefBytes(),savedPrefs)
 savedStats=write('hangman-stats',statsBytes(),savedStats)
 if S.custom=="" then savedBoard=write('hangman',boardBytes(),savedBoard) end
 S.saveFailed=not good;return good
end
local function finish(won)
 S.screen=won and 'won' or 'lost';S.active=false
 if S.custom=="" then
  if won then stats.wins=math.min(4294967295,stats.wins+1) else stats.losses=math.min(4294967295,stats.losses+1) end
 end
 save()
end
local function guess(i)
 if S.screen~='playing' or i<0 or i>=#alphabet(S.lang) or guessed(i) then return end
 S.mask=S.mask | (1<<i)
 if not contains(i) then S.misses=S.misses+1 end
 if solved() then finish(true) elseif S.misses>=maxMisses() then finish(false) else save() end
end
local function hint()
 if not hintAvailable() or S.hint then return end
 S.hint=true;local options={}
 for i=0,#alphabet(S.lang)-1 do if not guessed(i) and contains(i) then options[#options+1]=i end end
 if #options>0 then S.mask=S.mask | (1<<options[math.random(#options)]) end
 if solved() then finish(true) else save() end
end
local function start(custom)
 if not save(true) then return end
 S.lang=P.lang;S.cat=P.cat;S.diff=custom and 0 or P.diff;S.custom=custom or '';S.index=math.random(#bank(S.lang,S.cat,S.diff))-1
 S.misses=0;S.cursor=0;S.mask=0;S.hint=false;S.screen='playing';S.active=true;save()
end
local function move(dx,dy,count,cursor)
 if dx~=0 then return (cursor+dx+count)%count end
 local rows=(count+6)//7;local row=(cursor//7+dy+rows)%rows
 return math.min(row*7+cursor%7,count-1)
end
local function mainItems()
 local items={}
 if S.active then items[#items+1]={'continue','Продолжить'} end
 for _,item in ipairs({{'new','Новая игра'},{'two','Для двоих'},{'difficulty','Сложность: '..(P.diff==1 and 'Сложная' or 'Лёгкая')},{'language','Язык: '..(P.lang==1 and 'Русский' or 'Английский')},{'category','Тема: '..categories[P.cat+1]},{'stats','Статистика'},{'exit','Вернуться в каталог'}}) do items[#items+1]=item end
 return items
end
local function readPrefs(data)
 if type(data)~='string' or (#data~=3 and #data~=4) then return false end
 local version,lang,cat,diff=data:byte(1,4);diff=version==1 and 0 or diff
 if (version~=1 and version~=2) or #data~=(version==1 and 3 or 4) or lang>1 or cat>2 or diff>1 then return false end
 P.lang=lang;P.cat=cat;P.diff=diff;return true
end
local function readStats(data)
 if type(data)~='string' or #data~=9 or data:byte(1)~=1 then return false end
 stats.wins,stats.losses=string.unpack('<I4I4',data,2);return true
end
local function readBoard(data)
 if type(data)~='string' or (#data~=15 and #data~=16) then return false end
 local v=data:byte(1);if v~=1 and v~=2 or #data~=(v==1 and 15 or 16) then return false end
 local lang,cat=data:byte(2,3);local diff=v==1 and 0 or data:byte(4);local at=v==1 and 4 or 5
 local index,misses,cursor,hintUsed=data:byte(at,at+3)
 if lang>1 or cat>2 or diff>1 or index>=#bank(lang,cat,diff) or misses>(diff==1 and 5 or 6) or hintUsed>1 then return false end
 local mask=string.unpack('<I8',data,at+4);if mask<0 or mask>>#alphabet(lang)~=0 then return false end
 S.lang=lang;S.cat=cat;S.diff=diff;S.index=index;S.misses=misses;S.mask=mask;S.hint=hintUsed==1;S.custom='';S.cursor=cursor<#alphabet(lang)+(diff==0 and 1 or 0) and cursor or 0
 S.active=true;S.screen='playing'
 if solved() then S.active=false;S.screen='won' elseif misses>=maxMisses() then S.active=false;S.screen='lost' end
 return true
end
function serialize()
 return string.pack('<c4BBBBBBBBI8I4I4BBBBBBs2s2','HNG1',screens[S.screen],S.lang,S.cat,S.diff,S.index,S.misses,S.cursor,S.hint and 1 or 0,S.mask,stats.wins,stats.losses,S.active and 1 or 0,S.selected,S.entryCursor,P.lang,P.cat,P.diff,S.custom,S.entry)
end
local function restore(data)
 if type(data)~='string' or #data<38 or #data>100 or data:sub(1,4)~='HNG1' then return false end
 local len=data:byte(35)+data:byte(36)*256;if len>28 or #data<38+len then return false end
 local at=37+len;local second=data:byte(at)+data:byte(at+1)*256;if second>28 or #data~=38+len+second then return false end
 local _,screen,lang,cat,diff,index,misses,cursor,hintUsed,mask,wins,losses,active,selected,entryCursor,pl,pc,pd,custom,entry=string.unpack('<c4BBBBBBBBI8I4I4BBBBBBs2s2',data)
 if not screenNames[screen] or lang>1 or cat>2 or diff>1 or index>=#bank(lang,cat,diff) or misses>(diff==1 and 5 or 6) or cursor>#alphabet(lang) or hintUsed>1 or mask<0 or mask>>#alphabet(lang)~=0 or active>1 or selected<1 or selected>8 or pl>1 or pc>2 or pd>1 or entryCursor>=#alphabet(pl)+2 then return false end
 if not validCustom(custom,lang,true) or cursor>=#alphabet(lang)+(custom=='' and diff==0 and 1 or 0) then return false end
 if screen==1 and active~=1 or (screen==2 or screen==3) and active~=0 then return false end
 local entryChars=letters(entry);if not entryChars or #entryChars>14 then return false end
 local allowed={};for _,char in ipairs(alphabet(pl)) do allowed[char]=true end;for _,char in ipairs(entryChars) do if not allowed[char] then return false end end
 S.lang=lang;S.cat=cat;S.diff=diff;S.index=index;S.misses=misses;S.cursor=cursor;S.mask=mask;S.hint=hintUsed==1;S.custom=custom;S.entry=entry;S.entryCursor=entryCursor;S.screen=screenNames[screen];S.selected=selected;S.active=active==1
 P.lang=pl;P.cat=pc;P.diff=pd;stats.wins=wins;stats.losses=losses
 if S.screen=='playing' and (solved() or S.misses>=maxMisses()) then S.active=false;S.screen=solved() and 'won' or 'lost' end
 return true
end
function init(saved,resume)
 S={lang=0,cat=0,diff=0,index=0,misses=0,cursor=0,hint=false,mask=0,custom='',entry='',entryCursor=0,selected=1,active=false,screen='menu',saveFailed=false}
 P={lang=0,cat=0,diff=0};stats={wins=0,losses=0}
 if not restore(saved) then
  for _,suffix in ipairs({'','-backup','-temporary'}) do if readPrefs(paper.load('hangman-prefs'..suffix)) then break end end
  for _,suffix in ipairs({'','-backup','-temporary'}) do if readStats(paper.load('hangman-stats'..suffix)) then break end end
  for _,suffix in ipairs({'','-backup','-temporary'}) do local bytes=paper.load('hangman'..suffix);if bytes=='completed' or readBoard(bytes) then break end end
  if not resume then S.screen='menu' end
 elseif not resume then S.screen='menu' end
 savedBoard=boardBytes();savedPrefs=prefBytes();savedStats=statsBytes()
end
local function returnToMenu()
 if S.custom~='' then
  local restored=false
  for _,suffix in ipairs({'','-backup','-temporary'}) do local bytes=paper.load('hangman'..suffix);if bytes=='completed' then break end;if readBoard(bytes) then restored=true;break end end
  if not restored then S.custom='';S.active=false end
 end
 S.screen='menu';S.selected=1
end
local function leave() if save(true) then paper.exit() end end
function event(key)
 if key=='long_back' then leave();return end
 if S.screen=='menu' then
  local items=mainItems();S.selected=math.min(S.selected,#items)
  if key=='up' or key=='left' then S.selected=(S.selected+#items-2)%#items+1
  elseif key=='down' or key=='right' then S.selected=S.selected%#items+1
  elseif key=='back' then leave()
  elseif key=='confirm' then
   local action=items[S.selected][1]
   if action=='continue' then S.screen='playing'
   elseif action=='new' then start()
   elseif action=='two' then S.entry='';S.entryCursor=0;S.screen='entry'
   elseif action=='difficulty' then P.diff=1-P.diff;save()
   elseif action=='language' then P.lang=1-P.lang;save()
   elseif action=='category' then P.cat=(P.cat+1)%3;save()
   elseif action=='stats' then S.screen='stats'
   else leave() end
  end
 elseif S.screen=='playing' then
  local count=#alphabet(S.lang)+(hintAvailable() and 1 or 0)
  if key=='back' then returnToMenu()
  elseif key=='confirm' then if S.cursor==#alphabet(S.lang) then hint() else guess(S.cursor) end
  elseif key=='left' or key=='right' or key=='up' or key=='down' then S.cursor=move(key=='left' and -1 or key=='right' and 1 or 0,key=='up' and -1 or key=='down' and 1 or 0,count,S.cursor) end
 elseif S.screen=='won' or S.screen=='lost' then
  if key=='back' then returnToMenu()
  elseif key=='confirm' then if S.custom~='' then S.entry='';S.entryCursor=0;S.screen='entry' else start() end end
 elseif S.screen=='stats' then if key=='back' or key=='confirm' then S.screen='menu' end
 elseif S.screen=='ready' then
  if key=='back' then S.screen='entry' elseif key=='confirm' then start(S.entry) end
 elseif S.screen=='entry' then
  local chars=alphabet(P.lang);local count=#chars+2
  if key=='back' then S.screen='menu';S.selected=1
  elseif key=='left' or key=='right' or key=='up' or key=='down' then S.entryCursor=move(key=='left' and -1 or key=='right' and 1 or 0,key=='up' and -1 or key=='down' and 1 or 0,count,S.entryCursor)
  elseif key=='confirm' then
   if S.entryCursor<#chars then if utf8.len(S.entry)<14 then S.entry=S.entry..chars[S.entryCursor+1] end
   elseif S.entryCursor==#chars then local at=utf8.offset(S.entry,-1);if at then S.entry=S.entry:sub(1,at-1) end
   elseif utf8.len(S.entry)>=3 then S.screen='ready' end
  end
 end
end
local function wrap(text,columns)
 local result,line={},''
 for word in text:gmatch('%S+') do
  if utf8.len(line)>0 and utf8.len(line)+1+utf8.len(word)>columns then result[#result+1]=line;line='' end
  line=line..(#line>0 and ' ' or '')..word
 end;if #line>0 then result[#result+1]=line end;return result
end
local function textLines(text,x,y,font,pitch,columns,maxLines)
 local lines=wrap(text,columns);for i=1,math.min(#lines,maxLines or #lines) do paper.text(x,y+(i-1)*pitch,lines[i],font,false) end
end
local function drawAlphabet(lang,cursor,entry,top)
 local chars=alphabet(lang);local count=#chars+(entry and 2 or hintAvailable() and 1 or 0)
 local width=448//7
 for i=0,count-1 do
  local x=16+i%7*width;local y=top+(i//7)*46;local active=i==cursor
  paper.rect(x+2,y+2,width-4,42,active,false,1)
  local label=i<#chars and chars[i+1] or i==#chars and (entry and 'X' or '?') or 'OK'
  paper.text(x+(width-(utf8.len(label)*11))//2,y+8,label,i>=#chars and 3 or 2,active)
  if not entry and not active and (i<#chars and guessed(i) or i==#chars and S.hint) then paper.line(x+8,y+36,x+width-9,y+36,2) end
 end
end
local function drawWord(y,reveal)
 local chars=letters(currentWord());local pitch=math.min(30,448//#chars);local x0=(480-pitch*#chars)//2
 for i,char in ipairs(chars) do
  local found=false;for n,c in ipairs(alphabet(S.lang)) do if c==char and guessed(n-1) then found=true end end
  paper.text(x0+(i-1)*pitch+2,y,(reveal or found) and char or '_',2,false)
 end
end
local function gallows()
 local x,y=145,165;paper.line(x-40,y+170,x+120,y+170,3);paper.line(x,y+170,x,y,3);paper.line(x,y,x+100,y,3);paper.line(x+100,y,x+100,y+28,2)
 if S.misses>=1 then paper.circle(x+100,y+48,20,false,false,2) end
 if S.misses>=2 then paper.line(x+100,y+68,x+100,y+115,3) end
 if S.misses>=3 then paper.line(x+100,y+78,x+75,y+98,3) end
 if S.misses>=4 then paper.line(x+100,y+78,x+125,y+98,3) end
 if S.misses>=5 then paper.line(x+100,y+115,x+77,y+145,3) end
 if S.misses>=6 or S.diff==1 and S.misses>=5 then paper.line(x+100,y+115,x+123,y+145,3) end
end
local function menuLabel(text,width)
 if paper.text_width(text,2)<=width then return text end
 local out='';for _,cp in utf8.codes(text)do local next=out..utf8.char(cp);if paper.text_width(next..'…',2)>width then break end;out=next end
 return out..'…'
end
function render(width,height)
 paper.header('Виселица')
 if S.screen=='menu' then
  local items=mainItems();local top=110;local pitch=math.max(42,paper.line_height(2)+18)
  local rows=math.max(1,(height-56-top)//pitch);local first=((S.selected-1)//rows)*rows+1
  for i=first,math.min(#items,first+rows-1)do local y=top+(i-first)*pitch;local active=i==S.selected
   paper.rect(16,y,width-32,pitch-5,active,false,2);paper.text(28,y+7,menuLabel(items[i][2],width-60),2,active)
  end
  paper.hints('Назад','Выбор','Вверх','Вниз')
 elseif S.screen=='stats' then
  paper.text(24,140,'Побед: '..stats.wins,1,false);paper.text(24,200,'Поражений: '..stats.losses,1,false);paper.hints('Назад','Назад','','')
 elseif S.screen=='entry' then
  textLines('Первый игрок: загадайте слово из 3–14 букв.',20,110,2,36,29,3)
  paper.text(20,245,S.entry~='' and S.entry or 'Введите слово',2,false);drawAlphabet(P.lang,S.entryCursor,true,385)
  paper.hints('Назад','Выбор','Влево','Вправо')
 elseif S.screen=='ready' then
  textLines('Слово скрыто. Передайте ридер второму игроку и нажмите «Играть».',24,240,1,46,24,6)
  paper.hints('Назад','Играть','','')
 else
  paper.text(20,106,S.custom~='' and 'Для двоих' or categories[S.cat+1]..' · '..(S.diff==1 and 'Сложная' or 'Лёгкая'),3,false)
  paper.text(20,137,'Ошибки: '..S.misses..' / '..maxMisses(),3,false);gallows();drawWord(365,S.screen~='playing')
  if S.screen=='playing' then
   if S.hint and S.custom=='' then textLines(bank(S.lang,S.cat,S.diff)[S.index+1][2],20,410,3,28,35,3) end
   drawAlphabet(S.lang,S.cursor,false,505);paper.hints('Меню','Выбор','Влево','Вправо')
  else
   paper.text(24,470,S.screen=='won' and 'Слово отгадано!' or 'Попробуйте ещё раз',1,false)
   if S.custom=='' then paper.text(24,530,'Побед: '..stats.wins,3,false);paper.text(24,565,'Поражений: '..stats.losses,3,false) end
   paper.hints('Меню','Ещё','','')
  end
 end
 if S.saveFailed then paper.text(20,height-75,'Не удалось сохранить игру',3,false) end
end
