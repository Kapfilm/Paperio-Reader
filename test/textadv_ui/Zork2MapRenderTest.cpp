#define main zork1_visual_reference_main
#include "ZorkMapVisualTest.cpp"
#undef main
#include "activities/games/textadv/Zork2MapRenderer.h"
using Shape=textadv_ui::zork2shape::Shape;
namespace z2=textadv_ui::zork2routes;
namespace view2=textadv_ui::zork2mapview;
struct Renderer:HostRenderer {
  using HostRenderer::HostRenderer;
  int bridges=0;
  void drawLine(int x1,int y1,int x2,int y2,int width,bool black){
    if(!black)++bridges;
    HostRenderer::drawLine(x1,y1,x2,y2,width,black);
  }
  void drawText(int font,int x,int y,const char* text,bool black=true){
    const std::string caption=text;
    const bool port=caption=="Вв." || caption=="Вн." || caption=="Вх." || caption=="Вых.";
    if(port)labels.push_back({x,y,getTextWidth(font,text),getLineHeight(font)});
    HostRenderer::drawText(font,x,y,text,black);
    if(port)labels.pop_back();
  }
};
static void cards(HostRenderer& renderer,const std::vector<z2::Room>& rooms) {
  for(const auto& r:rooms){
    renderer.fillRect(r.x,r.y,r.w,r.h,false);
    textadv_ui::zork2shape::draw(renderer,r.shape,r.x,r.y,r.w,r.h,2);
    renderer.labels.push_back({r.x,r.y,r.w,r.h});
    const std::string title="Комната "+std::to_string(r.id);
    const int tw=renderer.getTextWidth(1,title.c_str());
    renderer.drawText(1,r.x+(r.w-tw)/2,r.y+r.h/2-8,title.c_str());
  }
}
static bool stroke(const HostRenderer& renderer,z2::Point a,z2::Point b,int width) {
  for(const auto& line:renderer.strokes)
    if(line.a.x==a.x && line.a.y==a.y && line.b.x==b.x && line.b.y==b.y && line.width==width)return true;
  return false;
}
int main() {
  const Rect canvas{8,80,464,640};
  // START_ROOM_ZOOM: no traversed links exist when starting a fresh game.
  for(int top : {92,142}){
    ExplorationMap map;
    map.observe(51,"Внутри кургана");
    const Rect area{8,top,464,620-top};
    for(unsigned mask=0;mask<4096;++mask){
      map.rooms[0].describedExits=mask;
      for(bool zoom : {true,false}){
        const int side=zoom?130:67;
        const z2::Room room{51,240-side/2,top+(area.h-side)/2,side,side,Shape::Rectangle};
        Renderer renderer(area);
        const auto result=view2::draw(renderer,map,{room},area,1,zoom);
        assert(result.links==0 && result.exits==0);
        assert(result.hints==__builtin_popcount(mask));
      }
    }
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"A"},{2,1,1,"B"},{3,0,1,"C"},{4,1,0,"D"}};
    map.exits={{1,2,3},{2,1,2},{3,4,3},{4,3,2}};
    std::vector<z2::Room> rooms={{1,30,120,60,60,Shape::Rectangle},{2,360,550,60,60,Shape::Rectangle},
      {3,30,550,60,60,Shape::Rectangle},{4,360,120,60,60,Shape::Rectangle}};
    Renderer r(canvas);for(const auto& room:rooms)textadv_ui::zork2shape::draw(r,room.shape,room.x,room.y,room.w,room.h,1);
    const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.links==2 && r.bridges>0);
    r.save("paperio-zork2-crossing-bridge.pgm");
  }
  {
    // Lava tube: north and up leave the same top edge. The long staircase
    // crosses the short north connection; the final shafts must not restore a T.
    ExplorationMap map;map.rooms={{1,0,0,"Лава"},{2,0,-1,"Охрана"},{3,-1,-3,"Вулкан"}};
    map.exits={{1,2,0},{2,1,1},{1,3,8},{3,1,3}};
    std::vector<z2::Room> rooms={{1,175,334,130,130,Shape::Rectangle},
      {2,175,168,130,130,Shape::Rectangle},{3,17,-164,130,130,Shape::Rectangle}};
    Renderer r(canvas);cards(r,{rooms[0],rooms[1]});
    const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.links==2 && r.bridges>0);
    r.save("paperio-zork2-lava-junction.pgm");
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"Карусель"},{2,-1,1,"Углы"},{3,-1,0,"Помеха"}};
    map.current=1;map.exits={{1,2,2},{2,1,0}};
    std::vector<z2::Room> rooms={{1,300,180,130,130,Shape::Round},
      {2,30,500,130,130,Shape::Angled},{3,155,330,110,110,Shape::Rectangle}};
    Renderer r(canvas);cards(r,rooms);
    const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.exits==2 && stats.links==1 && stats.entries==1 && stats.unknownEntries==0);
    const auto west=z2::port(rooms[0],2),north=z2::port(rooms[1],0);
    assert(stroke(r,west.border,west.lead,2));assert(west.border.y==west.lead.y);
    assert(stroke(r,north.border,north.lead,2));assert(north.border.x==north.lead.x);
    const auto path=z2::connector(z2::route(rooms[0],rooms[1],2,0),rooms);
    assert(!path.empty());
    for(size_t i=1;i<path.size();++i)for(const auto& room:rooms)
      assert(!z2::crossesInterior(path[i-1],path[i],room,5));
    r.save("paperio-zork2-exact-west.pgm");
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"Низ"},{2,-1,-1,"Верх"}};map.current=1;
    map.exits={{1,2,8},{2,1,9}};
    std::vector<z2::Room> rooms={{1,280,500,130,130,Shape::Rectangle},{2,40,160,130,130,Shape::Round}};
    Renderer r(canvas);cards(r,rooms);const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.stairs==2 && stats.links==1 && stats.entries==1);
    const auto up=z2::port(rooms[0],8);assert(up.lead.x==up.border.x && up.lead.y<up.border.y);
    assert(stroke(r,up.border,up.lead,3));
    assert(std::find(r.captions.begin(),r.captions.end(),"Вв.")!=r.captions.end());
    assert(std::find(r.captions.begin(),r.captions.end(),"Вн.")!=r.captions.end());
    r.save("paperio-zork2-exact-stairs.pgm");
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"Здесь"},{2,-1,1,"Там"}};map.exits={{1,2,2}};
    std::vector<z2::Room> rooms={{1,280,180,130,130,Shape::Round},{2,30,500,130,130,Shape::Angled}};
    Renderer r(canvas);cards(r,rooms);const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.exits==1 && stats.entries==0 && stats.unknownEntries==1);
    const auto reverse=z2::port(rooms[1],3);assert(!stroke(r,reverse.border,reverse.lead,2));
    r.save("paperio-zork2-unknown-entry.pgm");
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"Upper"},{2,0,1,"Lower"}};
    map.exits={{1,2,9},{2,1,8}};
    std::vector<z2::Room> rooms={{1,180,100,130,130,Shape::Rectangle},{2,180,266,130,130,Shape::Rectangle}};
    Renderer r(canvas);cards(r,rooms);view2::draw(r,map,rooms,canvas,1);
    std::vector<Rect> captions;
    for(size_t i=0;i<r.captions.size();++i)if(r.captions[i]=="Вв." || r.captions[i]=="Вн."){
      for(const auto& other:captions)assert(!other.overlaps(r.texts[i]));
      captions.push_back(r.texts[i]);
    }
    assert(captions.size()==2);
  }
  // The production clipping path keeps thick strokes, rungs, heads and markers
  // inside the real framebuffer, including rooms touching every viewport edge.
  for(auto shape:{Shape::Round,Shape::Angled,Shape::Rectangle})for(int d=0;d<12;++d){
    ExplorationMap map;map.rooms={{1,0,0,"A"},{2,1,1,"B"}};map.exits={{1,2,uint8_t(d)}};
    std::vector<z2::Room> rooms={{1,8,80,130,130,shape},{2,342,590,130,130,shape}};
    Renderer r(canvas);cards(r,rooms);view2::draw(r,map,rooms,canvas,1);
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"A"}};map.rooms[0].describedExits=(1u<<2)|(1u<<8);
    std::vector<z2::Room> rooms={{1,180,300,130,130,Shape::Round}};
    Renderer r(canvas);cards(r,rooms);const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.hints==2 && stats.exits==0 && stats.links==0);
  }
  // Zoom: links continue to the viewport edge when their other card is
  // offscreen, for either traversal orientation and for real stair ports.
  for(bool reverse:{false,true})for(int direction:{2,8,9})for(bool known:{false,true}){
    ExplorationMap map;map.rooms={{1,0,0,"Visible"},{2,-1,0,"Outside"}};
    const uint16_t from=reverse?2:1,to=reverse?1:2;
    map.exits.push_back({from,to,uint8_t(direction)});
    if(known)map.exits.push_back({to,from,uint8_t(z2::opposite(direction))});
    std::vector<z2::Room> rooms={{1,180,300,130,130,Shape::Round},
                              {2,-100000,300,130,130,Shape::Angled}};
    Renderer r(canvas);cards(r,{rooms[0]});
    const auto stats=view2::draw(r,map,rooms,canvas,1);
    assert(stats.links==1);
    assert(stats.entries==(known?1:0));
    assert(stats.unknownEntries==(known?0:1));
    const int visibleDirection=reverse?z2::opposite(direction):direction;
    const auto port=z2::port(rooms[0],visibleDirection);
    if(!reverse || known)assert(stroke(r,port.border,port.lead,z2::vertical(visibleDirection)?3:2));
    else assert(!stroke(r,port.border,port.lead,2));
    // Work and driver calls remain bounded even for distant projected cards.
    assert(r.strokes.size()<2000);
  }
  {
    ExplorationMap map;map.rooms={{1,0,0,"A"},{2,1,0,"B"}};map.exits={{1,2,3}};
    std::vector<z2::Room> rooms={{1,-1000,300,130,130,Shape::Rectangle},
                              {2,1000,300,130,130,Shape::Rectangle}};
    Renderer r(canvas);assert(view2::draw(r,map,rooms,canvas,1).links==0);
    assert(r.strokes.empty());
  }
  for(int columns:{3,5}){
    const int width=columns==3?130:67;
    ExplorationMap map;std::vector<z2::Room> rooms;
    for(int i=0;i<columns*columns;++i){
      const auto shape=i%3==0?Shape::Round:i%3==1?Shape::Angled:Shape::Rectangle;
      map.rooms.push_back({uint16_t(i+1),i%columns,i/columns,"Room"});
      rooms.push_back({uint16_t(i+1),16+(i%columns)*(width+28),100+(i/columns)*(width+36),width,width,shape});
    }
    const int count=columns*columns;
    for(int i=0;i<count;++i){
      const auto from=uint16_t(i+1),to=uint16_t((i+1)%count+1);
      map.exits.push_back({from,to,uint8_t(i%12)});
      map.exits.push_back({to,from,uint8_t((i+5)%12)});
    }
    Renderer r(canvas);
    for(const auto& room:rooms)textadv_ui::zork2shape::draw(r,room.shape,room.x,room.y,room.w,room.h,1);
    const auto stats=view2::draw(r,map,rooms,canvas,1,false);
    assert(stats.exits==2*count);assert(stats.links==count);
    std::cout<<"Zork II "<<columns<<"-column links="<<stats.links<<"/"<<count<<"\n";
  }
  std::cout<<"Zork II map: exact W/asymmetric entry, stairs, unknown entry, all shapes/12 directions clipped: PASS\n";
}
