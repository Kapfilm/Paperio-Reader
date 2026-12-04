#define main legacy_visual_main
#include "ZorkMapVisualTest.cpp"
#undef main
#include <ArduinoJson.h>
#include <chrono>
#include <set>

int main(){
  std::ifstream input(ZORK_SCHEMATIC_DATA_PATH);assert(input);
  JsonDocument doc;assert(!deserializeJson(doc,input));std::string error;
  assert(textadv_ui::zorkpackage::load(doc.as<JsonVariantConst>(),error));
  assert(zork1atlas::schematic());assert(zork1atlas::areaCount()==5);
  auto map=fullMap();int cases=0;const auto started=std::chrono::steady_clock::now();
  for(int height:{300,450,560})for(bool zoomed:{false,true})for(size_t i=0;i<map.rooms.size();++i){
    map.current=map.rooms[i].id;
    HostRenderer renderer({20,120,440,height});renderer.schematicMode=true;
    const auto stats=drawPlot(renderer,map,int(i),zoomed,renderer.canvas);
    assert(stats.rooms>0);assert(renderer.blackCards.empty());
    if(zoomed){assert(stats.labels>0);assert(!renderer.labels.empty());}
    for(const auto& label:renderer.labels)assert(renderer.canvas.contains(label));
    if(!zoomed){int expected=0;const auto area=zork1atlas::find(map.rooms[i].id)->area;
      for(const auto& p:zork1atlas::Places)if(p.area==area)++expected;
      assert(stats.rooms==expected);
    }
    ++cases;
  }
  // A map journal must never disclose other rooms, or connect through a room
  // which has not been visited merely because the data package knows its ID.
  for(uint16_t id:{uint16_t(64),uint16_t(33),uint16_t(54),uint16_t(178),uint16_t(173)}){
    ExplorationMap single;single.observe(id,zork1atlas::find(id)->label);
    HostRenderer renderer({20,120,440,450});renderer.schematicMode=true;
    const auto stats=drawPlot(renderer,single,0,true,renderer.canvas);assert(stats.rooms==1);
    assert(stats.labels==1);
    renderer.save("/private/tmp/paperio-schematic-single-"+std::to_string(id)+".pgm");
  }
  // Compass north and a ladder up have distinct departure lanes even when
  // both are known from the same room. The destination position cannot tilt N.
  {
    ExplorationMap journal;journal.observe(33,zork1atlas::find(33)->label);
    journal.observe(127,zork1atlas::find(127)->label);journal.observe(75,zork1atlas::find(75)->label);
    journal.current=33;journal.exits={{33,127,0},{33,75,8}};
    HostRenderer renderer({20,120,440,450});renderer.schematicMode=true;
    drawPlot(renderer,journal,journal.index(33),true,renderer.canvas);
    Rect current{};for(const auto& frame:renderer.frames)if(frame.second==3)current=frame.first;
    assert(current.w>0);
    const int northX=current.x+current.w/2,stairsX=northX+current.w/3;
    const auto departure=[&](int x,int width){
      return std::any_of(renderer.strokes.begin(),renderer.strokes.end(),[&](const HostRenderer::Line& stroke){
        return stroke.a.x==x && stroke.a.y==current.y && stroke.b.x==x && stroke.b.y==current.y-12 && stroke.width==width;
      });
    };
    assert(northX!=stairsX);assert(departure(northX,2));assert(departure(stairsX,3));
  }
  for(uint16_t id:{uint16_t(64),uint16_t(75),uint16_t(54),uint16_t(178),uint16_t(173)}){
    map.current=id;HostRenderer renderer({20,120,440,450});renderer.schematicMode=true;
    drawPlot(renderer,map,map.index(id),true,renderer.canvas);
    renderer.save("/private/tmp/paperio-schematic-focus-"+std::to_string(id)+".pgm");
  }
  std::set<unsigned> rendered;
  for(const auto& p:zork1atlas::Places)if(rendered.insert(p.area).second){
    map.current=p.id;const auto selected=map.index(p.id);
    for(bool zoomed:{false,true}){
      HostRenderer renderer({20,120,440,450});renderer.schematicMode=true;
      drawPlot(renderer,map,selected,zoomed,renderer.canvas);
      renderer.save("/private/tmp/paperio-schematic-area-"+std::to_string(p.area)+(zoomed?"-closeup.pgm":"-overview.pgm"));
    }
  }
  const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
  std::cout<<"PASS: "<<cases<<" schematic scenes, actual font, room/label/plot bounds and hidden-room checks in "<<elapsed<<"ms\n";
}
