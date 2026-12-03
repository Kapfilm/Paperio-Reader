-- Paperio Delve: model, UI, translation and pixel art live on SD.
-- MIT License
-- 
-- Copyright (c) 2026 Omer Faruk Inel
-- 
-- Permission is hereby granted, free of charge, to any person obtaining a copy
-- of this software and associated documentation files (the "Software"), to deal
-- in the Software without restriction, including without limitation the rights
-- to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
-- copies of the Software, and to permit persons to whom the Software is
-- furnished to do so, subject to the following conditions:
-- 
-- The above copyright notice and this permission notice shall be included in all
-- copies or substantial portions of the Software.
-- 
-- THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
-- IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
-- FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
-- AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
-- LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
-- OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
-- SOFTWARE.
local DelveText={
 ["TITLE"]="Delve: Подземелье",
 ["MENU"]="Меню",
 ["DAILY"]="Подземелье дня",
 ["HELP"]="Как играть",
 ["NEXT"]="Далее",
 ["PAGE"]="Страница %d/%d",
 ["BAG"]="Рюкзак",
 ["WAIT"]="Ждать один ход",
 ["REST"]="Отдохнуть",
 ["DESCEND"]="Спуститься",
 ["INSPECT"]="Осмотреть врагов",
 ["NW"]="Шаг вверх-влево",
 ["NE"]="Шаг вверх-вправо",
 ["SW"]="Шаг вниз-влево",
 ["SE"]="Шаг вниз-вправо",
 ["TITLE_MENU"]="Главное меню игры",
 ["NEW_CONFIRM"]="Начать заново?",
 ["LOSE_RUN"]="Текущее путешествие будет потеряно.",
 ["STATS"]="Походы: %d · Победы: %d · Глубина: %d",
 ["STATUS"]="Этаж %d/10 · Уровень %d · Золото %d",
 ["HP_TORCH"]="Жизнь %d/%d · Факел %d",
 ["EQUIPMENT"]="Урон %d–%d · Защита %d.",
 ["DROP_HINT"]="Выберите предмет: применить или выбросить.",
 ["EMPTY_BAG"]="Рюкзак пуст",
 ["NO_ENEMIES"]="Врагов поблизости не видно",
 ["ENEMY_INFO"]="Жизнь %d/%d · Урон %d–%d.",
 ["WON"]="Амулет найден!",
 ["LOST"]="Путешествие окончено",
 ["END_STATS"]="Этаж: %d · Ходы: %d · Золото: %d · Побеждено: %d",
 ["SAVE_ERROR"]="Не удалось сохранить на SD. Проверьте карту.",
 ["HELP_1"]="Найдите Амулет на десятом этаже. Направления двигают героя; шаг на врага — удар, на дверь — открыть. После каждого действия ходят монстры. Столкновение со стеной ход не тратит. «Назад» открывает меню, «Выбор» — рюкзак.",
 ["HELP_2"]="Факел теряет единицу за ход. Ниже 100 свет слабеет; при нуле видно лишь рядом, здоровье не восстанавливается. Новые факелы дают 200 единиц. Отдых лечит до 40 ходов, но прекращается при виде врага. Меню не тратит ходы. На лестнице выберите «Спуститься».",
 ["HELP_3"]="Предметы подбираются шагом. Выберите предмет в рюкзаке, затем «Применить» или «Выбросить». Применение пьёт зелье, читает свиток или надевает снаряжение. Свойства неизвестных зелий и свитков открываются после применения. В рюкзаке 12 мест. Золото и факелы не занимают место.",
 ["HELP_4"]="Смерть завершает поход. Игра сохраняется каждые 10 ходов, при спуске, открытии меню и выходе; доступны «Продолжить» и новый поход. «Подземелье дня» использует дату ридера: сначала настройте часы. Осмотр врагов показывает их силу и повадки. Delve — адаптация игры Омера Фарука Инела (MIT).",
 ["RAT"]="Крыса",
 ["BAT"]="Летучая мышь",
 ["SNAKE"]="Змея",
 ["GOBLIN"]="Гоблин",
 ["SKELETON"]="Скелет",
 ["ORC"]="Орк",
 ["TROLL"]="Тролль",
 ["WRAITH"]="Призрак",
 ["DRAGON"]="Дракон",
 ["NOTE_RAT"]="Быстро теряет след, раненая убегает.",
 ["NOTE_BAT"]="Двигается беспорядочно, быстро теряет след.",
 ["NOTE_SNAKE"]="Может не заметить героя; преследует недолго.",
 ["NOTE_GOBLIN"]="Крадёт золото и убегает. Отступает при ранении.",
 ["NOTE_SKELETON"]="Долго преследует даже за пределами видимости.",
 ["NOTE_ORC"]="Сильный противник с хорошей защитой.",
 ["NOTE_TROLL"]="Каждый ход восстанавливает здоровье.",
 ["NOTE_WRAITH"]="Гасит факел ударами и долго преследует.",
 ["NOTE_DRAGON"]="Охраняет Амулет на десятом этаже.",
 ["P_HEAL"]="Зелье лечения",
 ["P_EXTRA"]="Зелье сильного лечения",
 ["P_STRENGTH"]="Зелье силы",
 ["P_LIFE"]="Зелье жизни",
 ["P_POISON"]="Зелье яда",
 ["S_TELEPORT"]="Свиток телепортации",
 ["S_WEAPON"]="Свиток зачарования оружия",
 ["S_ARMOUR"]="Свиток зачарования брони",
 ["S_LIGHT"]="Свиток света",
 ["S_MAP"]="Свиток карты",
 ["S_SLEEP"]="Свиток сна",
 ["RED"]="красное",
 ["BLUE"]="синее",
 ["GREEN"]="зелёное",
 ["YELLOW"]="жёлтое",
 ["MURKY"]="мутное",
 ["UNKNOWN_POTION"]="Неизвестное зелье:",
 ["UNKNOWN_SCROLL"]="Неизвестный свиток",
 ["DAGGER"]="Кинжал",
 ["SWORD"]="Короткий меч",
 ["MACE"]="Булава",
 ["AXE"]="Топор",
 ["GREATSWORD"]="Большой меч",
 ["LEATHER"]="Кожаная броня",
 ["STUDDED"]="Усиленная кожа",
 ["CHAIN"]="Кольчуга",
 ["SPLINT"]="Пластинчатая броня",
 ["PLATE"]="Латы",
 ["TORCH"]="Факел",
 ["GOLD"]="Золото",
 ["AMULET"]="Амулет",
 ["MSG_ENTER"]="Вы вошли в подземелье. Найдите лестницу.",
 ["MSG_WELCOME"]="Путешествие продолжается.",
 ["MSG_BLOCKED"]="Сюда пройти нельзя.",
 ["MSG_DOOR"]="Дверь открыта.",
 ["MSG_STAIRS"]="Лестница вниз. Спуск — через меню.",
 ["MSG_DESCEND"]="Вы спустились на этаж %d.",
 ["MSG_LAST"]="Десятый этаж. Здесь находится Амулет.",
 ["MSG_MISS"]="Вы промахнулись.",
 ["MSG_HIT"]="Вы наносите %d урона.",
 ["MSG_KILLED"]="противник повержен.",
 ["MSG_ENEMY_MISS"]="Противник промахнулся.",
 ["MSG_ENEMY_HIT"]="Противник наносит %d урона.",
 ["MSG_STOLEN"]="Гоблин унёс %d золота.",
 ["MSG_DRAIN"]="Призрак ослабляет пламя факела.",
 ["MSG_LOW"]="Факел догорает.",
 ["MSG_DARK"]="Факел погас.",
 ["MSG_GOLD"]="Найдено золото: %d.",
 ["MSG_TORCH"]="Новый факел: +200 света.",
 ["MSG_PICKED"]="Подобрано:",
 ["MSG_FULL"]="Рюкзак полон. Освободите место.",
 ["MSG_VICTORY"]="Амулет ваш. Победа!",
 ["MSG_DEAD"]="Герой погиб.",
 ["MSG_LEVEL"]="Ваш уровень повышен до %d.",
 ["MSG_HEAL"]="Зелье лечения: здоровье восстановлено.",
 ["MSG_EXTRA"]="Сильное лечение: жизнь полностью восстановлена.",
 ["MSG_STRONG"]="Зелье силы: удары стали сильнее.",
 ["MSG_LIFE"]="Зелье жизни: запас здоровья увеличен.",
 ["MSG_POISON"]="Это яд! Вы теряете здоровье.",
 ["MSG_TELEPORT"]="Телепортация перенесла вас в другое место.",
 ["MSG_WEAPON"]="Оружие зачаровано: урон увеличен.",
 ["MSG_ARMOUR"]="Броня зачарована: защита увеличена.",
 ["MSG_LIGHT"]="Свиток света усилил факел.",
 ["MSG_MAP"]="Карта подземелья открыта.",
 ["MSG_SLEEP"]="Видимые враги погрузились в сон.",
 ["MSG_EQUIP"]="Снаряжение заменено. Старое — в рюкзаке.",
 ["MSG_DROP"]="Предмет оставлен на земле.",
 ["MSG_NODROP"]="Здесь нельзя оставить предмет.",
 ["MSG_REST"]="Отдых: прошло ходов %d.",
 ["MSG_UNSAFE"]="Нельзя отдыхать, пока рядом виден враг.",
 ["MSG_NOSTAIRS"]="Здесь нет лестницы вниз.",
 ["MSG_GIVEUP"]="Путешествие прервано.",
 ["USE"]="Применить",
 ["DROP"]="Выбросить",
 ["HP_VALUE"]="Жизнь %d/%d",
 ["TORCH_VALUE"]="Факел %d",
 ["SETTINGS"]="Настройки игры",
 ["SCALE"]="Масштаб",
 ["NORMAL"]="Обычный",
 ["LARGE"]="Крупный",
 ["SCALE_HELP"]="Выбор переключает масштаб поля и верхних показателей. Настройка сохраняется; поход продолжается с того же места.",
 ["SCALE_SAVE_ERROR"]="Не удалось сохранить масштаб. Текущий размер действует до выхода из игры.",
 ["BACK"]="Назад",
 ["SELECT"]="Выбор",
 ["UP"]="Вверх",
 ["DOWN"]="Вниз",
 ["LEFT"]="Влево",
 ["RIGHT"]="Вправо",
 ["CONTINUE"]="Продолжить",
 ["NEW"]="Новая игра",
 ["EXIT"]="Вернуться в каталог",
 ["RESUME"]="Продолжить",
 ["CANCEL"]="Отмена",
}
local art={
 hero="03c407e4042405a407e403ce0ff81de017e017e035a007e00660066006600e70",
 door="ffff8001bffda185a185a185a185a185a195a195a185a185a185a185bffdffff",
 open_door="ffff8001b001a801a401a401a401a401ac01ac01a401a401a401a801b0018001",
 stairs="00000000000f0009000900790041004103c1020102011e0110011001f001ffff",
 rat="00000000000000000000003000480fc410122001200750188fe084404cc00000",
 bat="0000000000008002c243e3c7f5afffffeff7c7e383c101800000000000000000",
 snake="0000007c00d600fe807c40302030006007c00c000c0007f0001800183ff84000",
 goblin="000003c087e1ca53781e05a003c00ff017e827e427e607e6066006600e700000",
 skeleton="07e008100b500b50081005a003c001801ff813c817e813c80180066004200c30",
 orc="001c07be0fc814a8102817a80fc83ff05fe85fe857a817a00fc00cc00cc01ce0",
 troll="03c00ff01248100817e825a47ffc9ff99ff99ff9dffb1ff80e700c300c301c38",
 wraith="03c007e00e700c300a500810181828144812081008101008100824242a54318c",
 dragon="0020006070e0a9e0fbe03bf01ffc0ffc0ffe07fe03fd0319031a073800000000",
 potion="000003c002400180018002400420081008101ff81ff81ff80ff007e000000000",
 scroll="000000003ffc400a5f0a200a2fcc20082f8820082fe820087ff0a0087ff00000",
 gold="000000000000000003c0042007e03c2043e07e3c42427e7e42423c3c00000000",
 sword="00000006000a00140028005000a00140228015000a0014003400620040000000",
 armour="00001c3827e440024812781e08100bd008100bd008100bd008100ff000000000",
 torch="01000300038005c004c0038007e003c001800180018001800180018001800000",
 amulet="1008081004200240018003c00420099012481428142812480990042003c00000",
}
-- Delve model adapted from the MIT-licensed Paperio C++ port.
local M={Width=15,Height=19,Cells=285,LastDepth=10}
local function enum(names)local out={};for i,v in ipairs(names)do out[v]=i-1 end;return out end
M.Tile=enum{'Rock','Floor','Door','Open','Stairs'}
M.Kind=enum{'Rat','Bat','Snake','Goblin','Skeleton','Orc','Troll','Wraith','Dragon'}
M.ItemKind=enum{'Potion','Scroll','Weapon','Armour','Torch','Gold','Amulet'}
M.Event=enum{'Enter','Welcome','Blocked','Door','Stairs','Descend','LastFloor','Miss','Hit','Killed','EnemyMiss','EnemyHit','Stolen','TorchDrain','LowTorch','NoTorch','Gold','Torch','Picked','FullBag','Victory','Dead','LevelUp','Heal','ExtraHeal','Strength','Life','Poison','Teleport','WeaponGlow','ArmourGlow','Light','Map','Sleep','Equipped','Dropped','CannotDrop','Rested','UnsafeRest','NoStairs','GiveUp'}
local T,K,I,E=M.Tile,M.Kind,M.ItemKind,M.Event
local dirs={{-1,-1},{0,-1},{1,-1},{-1,0},{1,0},{-1,1},{0,1},{1,1}}
local rawRules={
 {4,1,3,0,2,1,3,3,30,true},{3,1,2,0,2,1,4,2,30,false,true},
 {7,2,4,1,4,2,5,5,20},{9,2,4,1,6,3,6,6,10,true,false,true},
 {14,3,6,2,9,4,8,15,0},{18,4,7,3,13,5,9,7,0},
 {28,5,9,3,20,7,10,6,0,false,false,false,true},
 {20,4,8,4,24,8,10,20,0,false,false,false,false,true},
 {60,7,12,5,50,99,99,3,0,false,false,false,false,false,true}}
local rules={}
for i,row in ipairs(rawRules)do local r={};for j,key in ipairs{'hp','lo','hi','def','xp','from','to','patience','ignore','coward','erratic','thief','regen','dark','guard'}do if j<=9 then r[key]=row[j] or 0 else r[key]=row[j]==true end end;rules[i]=r end
local weapons={{1,4},{2,6},{3,7},{4,9},{5,11}}
local function clamp(n,a,b)return math.max(a,math.min(n,b))end
local function zeros(n)local t={};for i=1,n do t[i]=0 end;return t end
local function mixed(seed,salt)seed=seed%2147483646+1;seed=seed*16807%2147483647;seed=(seed+salt%1000003)%2147483646+1;seed=seed*16807%2147483647;return seed*16807%2147483647 end
function M.index(x,y)return y*15+x+1 end
function M.inside(x,y)return x>=0 and x<15 and y>=0 and y<19 end
function M.rule(kind)return rules[kind+1]end
local G={};G.__index=G
local function fresh()return {seed=1,rng=1,turns=0,gold=0,kills=0,daily=0,hp=20,maxHp=20,xp=0,strength=0,torch=300,depth=1,x=1,y=1,level=1,regen=0,weapon=0,weaponPlus=0,armour=0,armourPlus=0,won=0,dead=0,map=zeros(285),seen=zeros(285),visible=zeros(285),colours=zeros(5),knownPotions=zeros(5),labels=zeros(6),knownScrolls=zeros(6),monsters={},items={},bag={}}end
-- The runtime removes setmetatable from downloaded programs; use explicit methods.
function M.new()local g={run=fresh(),messages={}};for k,v in pairs(G)do if type(v)=='function'then g[k]=v end end;return g end
function G:next()self.run.rng=self.run.rng*16807%2147483647;return self.run.rng end
function G:random(lo,hi)return lo+self:next()%(hi-lo+1)end
function G:chance(p)return self:random(0,99)<p end
function G:say(event,value,subject)if #self.messages>=4 then table.remove(self.messages,1)end;self.messages[#self.messages+1]={event=event,value=value or 0,subject=subject or 0}end
function G:tile(x,y)return M.inside(x,y) and self.run.map[M.index(x,y)] or T.Rock end
function G:canStep(x,y,dx,dy)if not M.inside(x+dx,y+dy)or self:tile(x+dx,y+dy)==T.Rock then return false end;if dx~=0 and dy~=0 then local a,b=self:tile(x,y),self:tile(x+dx,y+dy);if a==T.Door or a==T.Open or b==T.Door or b==T.Open then return false end end;return true end
function G:monsterAt(x,y)for n,m in ipairs(self.run.monsters)do if m.x==x and m.y==y then return n end end;return 0 end
function G:itemAt(x,y)for n,it in ipairs(self.run.items)do if it.x==x and it.y==y then return n end end;return 0 end
function G:radius()return self.run.torch>=100 and 5 or self.run.torch>0 and 3 or 1 end
function G:attackLow()local r=self.run;return weapons[r.weapon+1][1]+r.weaponPlus+r.strength+(r.level-1)//2 end
function G:attackHigh()local r=self.run;return weapons[r.weapon+1][2]+r.weaponPlus+r.strength+(r.level-1)//2 end
function G:defence()local r=self.run;return r.armour+1+r.armourPlus end
function G:hitChance()return math.min(95,75+2*(self.run.level-1))end
function G:visibleEnemies()local n=0;for _,m in ipairs(self.run.monsters)do if self.run.visible[M.index(m.x,m.y)]~=0 then n=n+1 end end;return n end
function G:active()return self.run.dead==0 and self.run.won==0 end
function G:distances(x,y,seenOnly)
 local d={};for i=1,285 do d[i]=-1 end;if not M.inside(x,y)then return d end
 local map,seen=self.run.map,self.run.seen
 local q={M.index(x,y)};d[q[1]]=0;local h=1
 while h<=#q do local p=q[h];h=h+1;local px,py=(p-1)%15,(p-1)//15;local a=map[p]
  for _,v in ipairs(dirs)do local dx,dy=v[1],v[2];local nx,ny=px+dx,py+dy
   if nx>=0 and nx<15 and ny>=0 and ny<19 then local ni=ny*15+nx+1;local b=map[ni]
    if b~=T.Rock and not(dx~=0 and dy~=0 and(a==T.Door or a==T.Open or b==T.Door or b==T.Open))and d[ni]<0 and(not seenOnly or seen[ni]~=0)then d[ni]=d[p]+1;q[#q+1]=ni end
   end
  end
 end;return d
end

function G:start(seed,daily)
 self.restCount=nil;self.run=fresh();local r=self.run;r.seed=seed%2147483646+1;r.rng=mixed(r.seed,4242);r.daily=daily or 0
 for i=1,5 do r.colours[i]=i-1 end
 for i=5,2,-1 do local n=self:random(0,i-1)+1;r.colours[i],r.colours[n]=r.colours[n],r.colours[i]end
 for i=1,6 do r.labels[i]=self:random(0,25)end
 r.knownPotions[1]=1;r.bag[1]={kind=I.Potion,type=0,plus=0,x=0,y=0,amount=0};self.messages={};self:enterLevel(1);self:say(E.Enter)
end
function G:enterLevel(depth)
 self.restCount=nil;local r=self.run;r.depth=clamp(depth,1,10);r.map=zeros(285);r.seen=zeros(285);r.visible=zeros(285);r.monsters={};r.items={}
 local combat=r.rng;r.rng=mixed(r.seed,depth);local rooms={}
 for attempt=1,300 do if #rooms>=7 then break end
  local room={x=0,y=0,w=self:random(3,6),h=self:random(3,5)};room.x=self:random(1,15-room.w-1);room.y=self:random(1,19-room.h-1);local clear=true
  for _,q in ipairs(rooms)do if not(room.x+room.w<q.x-1 or room.x-1>q.x+q.w or room.y+room.h<q.y-1 or room.y-1>q.y+q.h)then clear=false;break end end
  if clear then rooms[#rooms+1]=room end
 end
 if #rooms<2 then rooms={{x=1,y=1,w=5,h=5},{x=8,y=12,w=5,h=5}}end
 -- Stable insertion sort matches std::sort's small-range insertion path.
 for i=2,#rooms do local room=rooms[i];local j=i;while j>1 and room.x*2+room.w<rooms[j-1].x*2+rooms[j-1].w do rooms[j]=rooms[j-1];j=j-1 end;rooms[j]=room end
 for _,room in ipairs(rooms)do for y=room.y,room.y+room.h-1 do for x=room.x,room.x+room.w-1 do r.map[M.index(x,y)]=T.Floor end end end
 local corridor={};local function dig(x,y)local at=M.index(x,y);if r.map[at]==T.Rock then r.map[at]=T.Floor;corridor[at]=true end end
 local function join(a,b)local x,y=a.x+a.w//2,a.y+a.h//2;local tx,ty=b.x+b.w//2,b.y+b.h//2
  while x~=tx do dig(x,y);x=x+(x<tx and 1 or -1)end;while y~=ty do dig(x,y);y=y+(y<ty and 1 or -1)end;dig(x,y)
 end
 for i=2,#rooms do join(rooms[i-1],rooms[i])end;join(rooms[1],rooms[#rooms])
 for y=1,17 do for x=1,13 do if corridor[M.index(x,y)]and self:chance(35)then
  local across=self:tile(x-1,y)~=T.Rock and self:tile(x+1,y)~=T.Rock and self:tile(x,y-1)==T.Rock and self:tile(x,y+1)==T.Rock
  local down=self:tile(x,y-1)~=T.Rock and self:tile(x,y+1)~=T.Rock and self:tile(x-1,y)==T.Rock and self:tile(x+1,y)==T.Rock
  if across or down then r.map[M.index(x,y)]=T.Door end
 end end end
 r.x=rooms[1].x+rooms[1].w//2;r.y=rooms[1].y+rooms[1].h//2
 local d=self:distances(r.x,r.y);local far=M.index(r.x,r.y)
 for i=1,285 do if d[i]>d[far]and r.map[i]==T.Floor then far=i end end
 local fx,fy=(far-1)%15,(far-1)//15
 if depth<10 then r.map[far]=T.Stairs else
  r.items[1]={kind=I.Amulet,type=0,plus=0,x=fx,y=fy,amount=0};local placed=false
  for _,v in ipairs(dirs)do local x,y=fx+v[1],fy+v[2];if self:tile(x,y)==T.Floor and not(x==r.x and y==r.y)then r.monsters[#r.monsters+1]={x=x,y=y,kind=K.Dragon,hp=60,awake=0,sleep=0,lost=0};placed=true;break end end
  if not placed then r.monsters[#r.monsters+1]={x=fx,y=fy,kind=K.Dragon,hp=60,awake=0,sleep=0,lost=0}end
 end
 local function spot(safe)
  for n=1,500 do local x,y=self:random(1,13),self:random(1,17)
   if self:tile(x,y)==T.Floor and self:monsterAt(x,y)==0 and self:itemAt(x,y)==0 and not(x==r.x and y==r.y)and(not safe or math.abs(x-r.x)+math.abs(y-r.y)>=6)then return x,y end
  end;return nil
 end
 local kinds={};for i=1,8 do if depth>=rules[i].from and depth<=rules[i].to then kinds[#kinds+1]=i-1 end end
 for i=1,3+depth//2 do local x,y=spot(true);if x then local kind=kinds[self:random(0,#kinds-1)+1];r.monsters[#r.monsters+1]={x=x,y=y,kind=kind,hp=M.rule(kind).hp,awake=0,sleep=0,lost=0}end end
 local function put(kind,typ,amount)local x,y=spot(false);if x then r.items[#r.items+1]={kind=kind,type=typ or 0,plus=0,x=x,y=y,amount=amount or 0}end end
 put(I.Potion,self:random(0,4));if self:chance(50)then put(I.Potion,self:random(0,4))end
 if depth>=2 or self:chance(50)then put(I.Scroll,self:random(0,5))end
 put(I.Gold,0,self:random(3,8)*depth);put(I.Gold,0,self:random(3,8)*depth);put(I.Torch);if self:chance(30)then put(I.Torch)end
 if self:chance(45)then local kind=self:chance(50)and I.Weapon or I.Armour;local typ=clamp(depth//2+self:random(-1,1),0,4);put(kind,typ)end
 r.rng=combat;self:updateSight()
end
function G:clearLine(tx,ty)
 local r=self.run;local x,y=r.x,r.y;local dx,dy=math.abs(tx-x),-math.abs(ty-y);local sx,sy=x<tx and 1 or -1,y<ty and 1 or -1;local e=dx+dy
 while true do if x==tx and y==ty then return true end;if(x~=r.x or y~=r.y)and(self:tile(x,y)==T.Rock or self:tile(x,y)==T.Door)then return false end
  local twice=e*2;if twice>=dy then e=e+dy;x=x+sx end;if twice<=dx then e=e+dx;y=y+sy end
 end
end
function G:updateSight()
 local r=self.run;r.visible=zeros(285);local radius=self:radius()
 for y=math.max(0,r.y-radius),math.min(18,r.y+radius)do for x=math.max(0,r.x-radius),math.min(14,r.x+radius)do local dx,dy=x-r.x,y-r.y
  if dx*dx+dy*dy<=radius*radius+radius and self:clearLine(x,y)then local p=M.index(x,y);r.visible[p]=1;r.seen[p]=1 end
 end end
end
function G:gainXp(n)local r=self.run;r.xp=r.xp+n;while r.level<50 and r.xp>=5*r.level*(r.level+3)//2 do r.level=r.level+1;r.maxHp=r.maxHp+5;r.hp=math.min(r.maxHp,r.hp+5);self:say(E.LevelUp,r.level)end end
function G:attackMonster(n)
 local r=self.run;local m=r.monsters[n];local rule=M.rule(m.kind);m.awake=1;m.sleep=0
 if not self:chance(self:hitChance())then self:say(E.Miss,0,m.kind);return end
 local damage=math.max(1,self:random(self:attackLow(),self:attackHigh())-self:random(0,rule.def));m.hp=m.hp-damage;self:say(E.Hit,damage,m.kind)
 if m.hp<=0 then self:say(E.Killed,0,m.kind);r.kills=r.kills+1;self:gainXp(rule.xp);table.remove(r.monsters,n)end
end
function G:attackHero(n)
 local r=self.run;local m=r.monsters[n];local rule=M.rule(m.kind)
 if not self:chance(70)then self:say(E.EnemyMiss,0,m.kind);return end
 local damage=math.max(1,self:random(rule.lo,rule.hi)-self:random(0,self:defence()));r.hp=r.hp-damage;self:say(E.EnemyHit,damage,m.kind)
 if rule.dark then r.torch=math.max(0,r.torch-15);self:say(E.TorchDrain)end
 if rule.thief and r.gold>0 and self:chance(40)then local loss=math.min(r.gold,self:random(5,15)*r.depth);r.gold=r.gold-loss;m.hp=0;self:say(E.Stolen,loss)end
end
function G:monstersAct()
 local r=self.run;if #r.monsters==0 then return end;local d=self:distances(r.x,r.y)
 for n,m in ipairs(r.monsters)do if r.hp<=0 then break end;if m.hp>0 then local rule=M.rule(m.kind);if rule.regen and m.hp<rule.hp then m.hp=m.hp+1 end
  local adjacent=math.abs(m.x-r.x)<=1 and math.abs(m.y-r.y)<=1
  local function free(dx,dy)local x,y=m.x+dx,m.y+dy;return self:canStep(m.x,m.y,dx,dy)and self:monsterAt(x,y)==0 and not(x==r.x and y==r.y)end
  local function move(dx,dy)m.x=m.x+dx;m.y=m.y+dy;if self:tile(m.x,m.y)==T.Door then r.map[M.index(m.x,m.y)]=T.Open end end
  local function wander()local v=dirs[self:random(0,7)+1];if free(v[1],v[2])and self:tile(m.x+v[1],m.y+v[2])~=T.Door then move(v[1],v[2])end end
  local function follow(sign)local here=d[M.index(m.x,m.y)];local best=here*sign;local bx,by=0,0;if here<0 then return false end
   for _,v in ipairs(dirs)do local x,y=m.x+v[1],m.y+v[2];if M.inside(x,y)then local dv=d[M.index(x,y)];if dv>=0 and dv*sign<best and free(v[1],v[2])then best=dv*sign;bx,by=v[1],v[2]end end end
   if bx~=0 or by~=0 then move(bx,by);return true end;return false
  end
  if m.sleep>0 then m.sleep=m.sleep-1 else
   local sees=r.visible[M.index(m.x,m.y)]~=0
   if m.awake==0 then
    if sees and(adjacent or self:chance(35))and(adjacent or not self:chance(rule.ignore))then m.awake=1;m.lost=0 elseif not rule.guard and self:chance(25)then wander()end
   else
    m.lost=sees and 0 or math.min(255,m.lost+1)
    if m.lost>rule.patience or(m.lost>0 and self:chance(10))then m.awake=0;m.lost=0
    elseif rule.coward and m.hp*3<=rule.hp then if not follow(-1)and adjacent then self:attackHero(n)end
    elseif rule.erratic and self:chance(50)then wander()
    elseif adjacent and self:canStep(m.x,m.y,r.x-m.x,r.y-m.y)then self:attackHero(n)
    else follow(1)end
   end
  end
 end end
 for n=#r.monsters,1,-1 do if r.monsters[n].hp<=0 then table.remove(r.monsters,n)end end
end
function G:endTurn(skipSight)
 if not self:active()then return end;local r=self.run;r.turns=(r.turns+1)&0xffffffff;self:monstersAct()
 if r.hp<=0 then r.dead=1;self:say(E.Dead);return end
 if r.torch>0 then r.torch=r.torch-1;if r.torch==100 then self:say(E.LowTorch)end;if r.torch==0 then self:say(E.NoTorch)end;r.regen=(r.regen+1)%256;if r.regen>=math.max(3,9-r.level)then r.regen=0;if r.hp<r.maxHp then r.hp=r.hp+1 end end end
 if not skipSight then self:updateSight()end
end
function G:pickup()
 local r=self.run;local n=self:itemAt(r.x,r.y);if n==0 then return end;local it=r.items[n]
 if it.kind==I.Gold then r.gold=(r.gold+it.amount)&0xffffffff;self:say(E.Gold,it.amount)
 elseif it.kind==I.Torch then r.torch=math.min(600,r.torch+200);self:say(E.Torch)
 elseif it.kind==I.Amulet then r.won=1;self:say(E.Victory)
 else if #r.bag>=12 then self:say(E.FullBag);return end;r.bag[#r.bag+1]=it;self:say(E.Picked,it.type,it.kind)end
 table.remove(r.items,n)
end
function G:step(dx,dy)
 self.messages={};if not self:active()or math.abs(dx)>1 or math.abs(dy)>1 or(dx==0 and dy==0)then return false end
 local r=self.run;local x,y=r.x+dx,r.y+dy;if not self:canStep(r.x,r.y,dx,dy)then self:say(E.Blocked);return false end
 local n=self:monsterAt(x,y);if n>0 then self:attackMonster(n);self:endTurn();return true end
 if self:tile(x,y)==T.Door then r.map[M.index(x,y)]=T.Open;self:say(E.Door);self:endTurn();return true end
 r.x,r.y=x,y;self:pickup();if self:active()then if self:tile(x,y)==T.Stairs then self:say(E.Stairs)end;self:endTurn()end;return true
end
function G:descend()self.messages={};local r=self.run;if not self:active()or self:tile(r.x,r.y)~=T.Stairs or r.depth>=10 then self:say(E.NoStairs);return false end;self:enterLevel(r.depth+1);self:say(r.depth==10 and E.LastFloor or E.Descend,r.depth);return true end
function G:wait()self.messages={};if self:active()then self:pickup();self:endTurn()end end
function G:beginRest()
 self.messages={};self.restCount=nil;if not self:active()then return false end
 if self:visibleEnemies()>0 then self:say(E.UnsafeRest);return false end
 self.restCount=0;return true
end
function G:restTick()
 if self.restCount==nil then return false end
 self:endTurn();self.restCount=self.restCount+1
 if self:active()and self.run.hp<self.run.maxHp and self:visibleEnemies()==0 and self.restCount<40 then return true end
 if self:active()then self:say(E.Rested,self.restCount)end;self.restCount=nil;return false
end
function G:cancelRest()self.restCount=nil end
function G:rest()
 if not self:beginRest()then return end
 if #self.run.monsters==0 then
  local n=0;repeat self:endTurn(true);n=n+1 until not(self:active()and self.run.hp<self.run.maxHp and n<40)
  self:updateSight();if self:active()then self:say(E.Rested,n)end;self.restCount=nil
 else while self:restTick()do end end
end
function G:useItem(n)
 self.messages={};local r=self.run;if not self:active()or n<1 or n>#r.bag then return false end;local it=table.remove(r.bag,n)
 if it.kind==I.Potion then r.knownPotions[it.type+1]=1
  if it.type==0 then r.hp=math.min(r.maxHp,r.hp+15);self:say(E.Heal)
  elseif it.type==1 then r.maxHp=r.maxHp+2;r.hp=r.maxHp;self:say(E.ExtraHeal)
  elseif it.type==2 then r.strength=r.strength+1;self:say(E.Strength)
  elseif it.type==3 then r.maxHp=r.maxHp+5;r.hp=r.maxHp;self:say(E.Life)
  else r.hp=r.hp-5;self:say(E.Poison)end
  if r.hp<=0 then r.dead=1;self:say(E.Dead);return true end
 elseif it.kind==I.Scroll then r.knownScrolls[it.type+1]=1
  if it.type==0 then local spots={};for i=1,285 do if r.map[i]==T.Floor and self:monsterAt((i-1)%15,(i-1)//15)==0 then spots[#spots+1]=i end end;if #spots>0 then local p=spots[self:random(0,#spots-1)+1];r.x,r.y=(p-1)%15,(p-1)//15 end;self:say(E.Teleport)
  elseif it.type==1 then r.weaponPlus=math.min(50,r.weaponPlus+1);self:say(E.WeaponGlow)
  elseif it.type==2 then r.armourPlus=math.min(50,r.armourPlus+1);self:say(E.ArmourGlow)
  elseif it.type==3 then r.torch=math.min(600,r.torch+150);self:say(E.Light)
  elseif it.type==4 then for i=1,285 do if r.map[i]~=T.Rock then r.seen[i]=1;for _,v in ipairs(dirs)do local x,y=(i-1)%15+v[1],(i-1)//15+v[2];if M.inside(x,y)then r.seen[M.index(x,y)]=1 end end end end;self:say(E.Map)
  else for _,m in ipairs(r.monsters)do if r.visible[M.index(m.x,m.y)]~=0 then m.sleep=12;m.awake=0 end end;self:say(E.Sleep)end
 elseif it.kind==I.Weapon then r.bag[#r.bag+1]={kind=I.Weapon,type=r.weapon,plus=r.weaponPlus,x=0,y=0,amount=0};r.weapon,r.weaponPlus=it.type,it.plus;self:say(E.Equipped)
 elseif it.kind==I.Armour then r.bag[#r.bag+1]={kind=I.Armour,type=r.armour,plus=r.armourPlus,x=0,y=0,amount=0};r.armour,r.armourPlus=it.type,it.plus;self:say(E.Equipped)
 else return false end
 self:updateSight();self:endTurn();return true
end
function G:dropItem(n)
 self.messages={};local r=self.run;if not self:active()or n<1 or n>#r.bag then return false end
 if self:itemAt(r.x,r.y)>0 or self:tile(r.x,r.y)==T.Stairs or #r.items>=32 then self:say(E.CannotDrop);return false end
 local it=table.remove(r.bag,n);it.x,it.y=r.x,r.y;r.items[#r.items+1]=it;self:say(E.Dropped);self:endTurn();return true
end
function G:giveUp()if self:active()then self.run.dead=1;self.messages={};self:say(E.GiveUp)end end
local function digest(s)local h=2166136261;for i=1,#s do h=((h~s:byte(i))*16777619)&0xffffffff end;return h end
local function u32(v)return string.pack('<I4',v&0xffffffff)end
function G:encode()
 local r=self.run;local b={'DLV'..string.char(2)}
 for _,key in ipairs{'seed','rng','turns','gold','kills','daily'}do b[#b+1]=u32(r[key])end
 for _,key in ipairs{'hp','maxHp','xp','strength','torch','depth','x','y','level','regen','weapon','weaponPlus','armour','armourPlus','won','dead'}do b[#b+1]=u32(key=='hp'and math.max(0,r[key])or r[key])end
 for _,key in ipairs{'map','seen','colours','knownPotions','labels','knownScrolls'}do local values=r[key];for i=1,#values do b[#b+1]=string.char(values[i])end end
 b[#b+1]=u32(#r.monsters);for _,m in ipairs(r.monsters)do for _,key in ipairs{'x','y','kind','hp','awake','sleep','lost'}do b[#b+1]=u32(m[key])end end
 for _,list in ipairs{r.items,r.bag}do b[#b+1]=u32(#list);for _,it in ipairs(list)do for _,key in ipairs{'kind','type','plus','x','y','amount'}do b[#b+1]=u32(it[key])end end end
 local payload=table.concat(b);return payload..u32(digest(payload))
end
function G:decode(data)
 if type(data)~='string'or #data<700 or #data>8192 or data:sub(1,4)~='DLV'..string.char(2)then return false end
 local hash=string.unpack('<I4',data,#data-3);if hash~=digest(data:sub(1,-5))then return false end
 local g=M.new();local r=g.run;local p=5;local valid=true
 local function get(maximum)if p+3>#data then valid=false;return 0 end;local v=string.unpack('<I4',data,p);p=p+4;if maximum and v>maximum then valid=false end;return v end
 for _,key in ipairs{'seed','rng','turns','gold','kills','daily'}do r[key]=get()end
 local fields={'hp','maxHp','xp','strength','torch','depth','x','y','level','regen','weapon','weaponPlus','armour','armourPlus','won','dead'}
 local limits={1000,1000,30000,100,600,10,14,18,50,255,4,50,4,50,1,1}
 for i,key in ipairs(fields)do r[key]=get(limits[i])end;if not valid then return false end
 local lengths={285,285,5,5,6,6};local maxima={4,1,4,1,25,1}
 for n,key in ipairs{'map','seen','colours','knownPotions','labels','knownScrolls'}do local v={};for i=1,lengths[n]do if p>#data then return false end;v[i]=data:byte(p);p=p+1;if v[i]>maxima[n]then return false end end;r[key]=v end
 local count=get();if count>16 then return false end;r.monsters={}
 for i=1,count do local m={};for n,key in ipairs{'x','y','kind','hp','awake','sleep','lost'}do m[key]=get(({14,18,8,1000,1,12,255})[n])end
  if not valid or m.hp<1 or m.hp>M.rule(m.kind).hp or g:tile(m.x,m.y)==T.Rock or g:monsterAt(m.x,m.y)>0 or(m.x==r.x and m.y==r.y)then return false end;r.monsters[#r.monsters+1]=m
 end
 for _,key in ipairs{'items','bag'}do local bag=key=='bag';count=get();if count>(bag and 12 or 32)then return false end;local list={};r[key]=list
  for i=1,count do local it={};for n,field in ipairs{'kind','type','plus','x','y','amount'}do it[field]=get(({6,5,50,14,18,65535})[n])end
   if not valid or it.type>(it.kind==I.Scroll and 5 or 4)or(bag and it.kind>I.Armour)or(not bag and(g:tile(it.x,it.y)==T.Rock or g:itemAt(it.x,it.y)>0))then return false end;list[#list+1]=it
  end
 end
 if not valid or p~=#data-3 or r.seed<1 or r.seed>=2147483647 or r.rng<1 or r.rng>=2147483647 or r.depth<1 or r.maxHp<1 or r.hp>r.maxHp or r.level<1 or(r.won==1 and r.dead==1)or(r.dead==0 and r.hp==0)or g:tile(r.x,r.y)==T.Rock then return false end
 g:updateSight();g:say(E.Welcome,r.depth);self.run,self.messages=g.run,g.messages;self.restCount=nil;return true
end
function M.decode(data)local g=M.new();if g:decode(data)then return g end;return nil end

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

