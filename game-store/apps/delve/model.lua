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
