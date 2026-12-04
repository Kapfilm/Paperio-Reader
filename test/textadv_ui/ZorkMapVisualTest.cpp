#include "activities/games/textadv/ZorkMapRenderer.h"
#include <builtinFonts/notosans_8_regular.h>
#include <EpdFont.h>
#include <Utf8.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
using namespace textadv_ui;
using namespace textadv_ui::atlasview;

// Exact built-in 8pt Noto Sans glyphs and metrics. This host renderer exercises
// the production templated drawPlot(), rather than a second layout mockup.
class HostRenderer {
 public:
  static constexpr int Width=480, Height=800;
  EpdFont font{&notosans_8_regular};
  Rect canvas;
  bool schematicMode=false;
  std::vector<uint8_t> pixels=std::vector<uint8_t>(Width*Height,255);
  std::vector<Rect> labels,texts,blackCards;
  std::vector<std::pair<Rect,int>> frames;
  std::vector<std::string> captions;
  struct Line {Point a,b;int width;};
  std::vector<Line> strokes;
  explicit HostRenderer(Rect area):canvas(area){}
  int getTextWidth(int,const char* text) const {int w=0,h=0;font.getTextDimensions(text,&w,&h);return w;}
  int getLineHeight(int) const {return font.data->advanceY;}
  std::string truncatedText(int id,const char* text,int width) const {
    if(!text || width<=0)return {};
    std::string s=text; if(getTextWidth(id,s.c_str())<=width)return s;
    while(!s.empty() && getTextWidth(id,(s+"…").c_str())>=width)utf8RemoveLastChar(s);
    return s.empty()?"…":s+"…";
  }
  std::vector<std::string> wrappedText(int id,const char* text,int width,int maxLines) const {
    std::vector<std::string> lines;
    if(!text || width<=0 || maxLines<=0)return lines;
    std::string remaining=text,current;
    while(!remaining.empty()) {
      if(int(lines.size())==maxLines-1){lines.push_back(truncatedText(id,(current.empty()?remaining:current+" "+remaining).c_str(),width));return lines;}
      auto space=remaining.find(' ');std::string word=remaining.substr(0,space);
      if(space==std::string::npos)remaining.clear();else remaining.erase(0,space+1);
      const auto test=current.empty()?word:current+" "+word;
      if(getTextWidth(id,test.c_str())<=width)current=test;
      else if(!current.empty()) {
        lines.push_back(current);
        if(getTextWidth(id,word.c_str())>width){lines.push_back(truncatedText(id,word.c_str(),width));current.clear();if(int(lines.size())>=maxLines)return lines;}
        else current=word;
      } else {lines.push_back(truncatedText(id,word.c_str(),width));return lines;}
    }
    if(!current.empty() && int(lines.size())<maxLines)lines.push_back(current);
    return lines;
  }
  void pixel(int x,int y,bool black) {
    if(!canvas.contains(x,y)) { std::cerr<<"pixel outside plot: "<<x<<","<<y<<" canvas "<<canvas.x<<","<<canvas.y<<","<<canvas.w<<","<<canvas.h<<"\n";assert(false); }
    pixels[y*Width+x]=black?0:255;
  }
  void fillRect(int x,int y,int w,int h,bool black) {
    assert(canvas.contains(Rect{x,y,w,h}));
    if(black && w>20 && h>20)blackCards.push_back({x,y,w,h});
    for(int iy=y;iy<y+h;++iy)for(int ix=x;ix<x+w;++ix)pixel(ix,iy,black);
  }
  void drawRect(int x,int y,int w,int h,int thickness,bool black) {
    assert(canvas.contains(Rect{x,y,w,h}));
    frames.push_back({{x,y,w,h},thickness});
    if(w>20 && h>20){
      const Rect box{x,y,w,h};bool nested=false;
      for(const auto& previous:labels){if(schematicMode && previous.contains(box)){nested=true;break;}assert(!box.overlaps(previous));}
      if(!nested)labels.push_back(box);
    }
    for(int k=0;k<thickness;++k){
      for(int ix=x+k;ix<x+w-k;++ix){pixel(ix,y+k,black);pixel(ix,y+h-1-k,black);}
      for(int iy=y+k;iy<y+h-k;++iy){pixel(x+k,iy,black);pixel(x+w-1-k,iy,black);}
    }
  }
  void drawRoundedRect(int x,int y,int w,int h,int thickness,int radius,bool black) {
    drawRect(x,y,w,h,thickness,black); // record the same containing label box
    const auto inside=[&](int px,int py,int inset){
      if(px<x+inset || py<y+inset || px>=x+w-inset || py>=y+h-inset)return false;
      const int r=std::max(0,radius-inset);
      const int cx=std::clamp(px,x+inset+r,x+w-inset-r-1);
      const int cy=std::clamp(py,y+inset+r,y+h-inset-r-1);
      return (px-cx)*(px-cx)+(py-cy)*(py-cy)<=r*r;
    };
    for(int py=y;py<y+h;++py)for(int px=x;px<x+w;++px)
      pixel(px,py,inside(px,py,0) && !inside(px,py,thickness)?black:false);
  }
  void drawLine(int x1,int y1,int x2,int y2,int width,bool black) {
    assert(canvas.contains(x1,y1)&&canvas.contains(x2,y2));
    strokes.push_back({{x1,y1},{x2,y2},width});
    int dx=std::abs(x2-x1),sx=x1<x2?1:-1,dy=-std::abs(y2-y1),sy=y1<y2?1:-1,err=dx+dy;
    for(;;){
      for(int oy=-width/2;oy<width-width/2;++oy)for(int ox=-width/2;ox<width-width/2;++ox)pixel(x1+ox,y1+oy,black);
      if(x1==x2 && y1==y2)break;
      const int twice=err*2;if(twice>=dy){err+=dy;x1+=sx;}if(twice<=dx){err+=dx;y1+=sy;}
    }
  }
  void drawText(int id,int x,int y,const char* text,bool black=true) {
    const Rect box{x,y,getTextWidth(id,text),getLineHeight(id)};assert(canvas.contains(box));texts.push_back(box);captions.push_back(text);
    const std::vector<std::string> directions={"С","Ю","З","В","СВ","СЗ","ЮВ","ЮЗ","Вв.","Вн.","Вход","Выход"};
    const bool direction=schematicMode && std::find(directions.begin(),directions.end(),text)!=directions.end();
    if(!direction && std::string(text)!="БЕЛЫЙ ДОМ" && std::string(text)!="ДОМ"){
      bool inside=false;for(const auto& label:labels)if(label.contains(box)){inside=true;break;}
      assert(inside); // every room label fits the rectangle actually drawn
    }
    const unsigned char* at=reinterpret_cast<const unsigned char*>(text);
    int advance=0;uint32_t previous=0;uint16_t previousAdvance=0;
    while(*at){auto cp=utf8NextCodepoint(&at);const auto* g=font.getGlyph(cp);assert(g);
      if(previous)advance+=fp4::toPixel(int(previousAdvance)+font.getKerning(previous,cp));
      const int gx=x+advance+g->left,gy=y+font.data->ascender-g->top;
      const auto* bits=font.data->bitmap+g->dataOffset;
      for(int row=0;row<g->height;++row)for(int col=0;col<g->width;++col){const int p=row*g->width+col;if(bits[p/8]&(0x80>>(p%8)))pixel(gx+col,gy+row,black);}
      previous=cp;previousAdvance=g->advanceX;
    }
  }
  void validate() const {
    for(size_t i=0;i<captions.size();++i)if(captions[i]=="ДОМ" || captions[i]=="БЕЛЫЙ ДОМ")
      for(const auto& box:labels)assert(!texts[i].overlaps(box));
  }
  void save(const std::string& path) const {
    std::ofstream out(path,std::ios::binary);out<<"P5\n"<<Width<<" "<<Height<<"\n255\n";out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size());assert(out);
  }
};
static ExplorationMap fullMap() {
  ExplorationMap map;
  for(const auto& p:zork1atlas::Places)map.observe(p.id,p.label);
  const ExplorationMap::Exit exits[]={
  {64,137,0},
  {64,209,1},
  {64,137,4},
  {64,209,6},
  {64,87,2},
  {64,244,7},
  {64,244,10},
  {244,64,4},
  {137,64,7},
  {137,85,6},
  {137,64,2},
  {137,85,3},
  {137,238,0},
  {209,64,2},
  {209,85,3},
  {209,85,4},
  {209,64,5},
  {209,221,1},
  {85,137,0},
  {85,209,1},
  {85,209,7},
  {85,137,5},
  {85,128,3},
  {85,27,2},
  {85,27,10},
  {87,160,0},
  {87,238,3},
  {87,221,1},
  {32,167,3},
  {32,128,1},
  {32,238,2},
  {167,32,0},
  {167,32,1},
  {167,32,2},
  {221,128,0},
  {221,87,2},
  {221,209,5},
  {238,5,8},
  {238,160,0},
  {238,32,3},
  {238,137,1},
  {238,87,2},
  {5,238,9},
  {160,32,3},
  {160,87,2},
  {160,238,1},
  {128,22,3},
  {128,32,0},
  {128,221,1},
  {128,85,2},
  {27,85,3},
  {27,75,2},
  {27,85,11},
  {27,187,8},
  {27,220,9},
  {187,27,9},
  {75,27,3},
  {75,117,2},
  {33,127,0},
  {33,247,1},
  {33,75,8},
  {127,33,1},
  {127,130,3},
  {127,104,2},
  {247,33,0},
  {247,122,3},
  {122,247,2},
  {122,220,0},
  {220,122,1},
  {104,127,3},
  {104,104,0},
  {104,19,1},
  {104,193,2},
  {19,104,1},
  {19,54,3},
  {54,19,2},
  {54,193,0},
  {54,218,8},
  {193,54,2},
  {193,104,0},
  {193,147,3},
  {147,193,1},
  {218,141,3},
  {218,54,0},
  {218,134,7},
  {141,218,2},
  {134,218,9},
  {134,158,3},
  {134,134,2},
  {134,81,8},
  {158,51,8},
  {158,134,2},
  {158,50,3},
  {158,170,1},
  {50,158,4},
  {50,50,2},
  {50,143,6},
  {143,50,0},
  {81,134,0},
  {81,34,3},
  {81,161,1},
  {81,42,2},
  {81,81,5},
  {34,81,3},
  {34,161,2},
  {34,152,8},
  {152,216,4},
  {152,34,9},
  {152,161,5},
  {152,42,7},
  {216,152,7},
  {216,160,8},
  {42,152,7},
  {42,161,3},
  {42,81,8},
  {42,153,0},
  {153,42,1},
  {161,81,3},
  {161,42,9},
  {161,34,1},
  {161,152,2},
  {51,170,2},
  {51,51,5},
  {51,158,4},
  {51,158,1},
  {170,51,2},
  {170,158,1},
  {170,78,6},
  {78,170,5},
  {78,117,3},
  {78,82,8},
  {117,78,2},
  {117,78,10},
  {117,75,3},
  {82,78,9},
  {123,162,6},
  {123,106,7},
  {123,178,3},
  {123,67,2},
  {123,95,0},
  {95,191,0},
  {95,123,1},
  {95,86,8},
  {95,86,2},
  {191,4,0},
  {191,95,1},
  {67,123,3},
  {86,95,9},
  {86,95,3},
  {110,139,0},
  {110,102,2},
  {110,62,3},
  {52,145,2},
  {52,228,0},
  {52,176,3},
  {62,110,0},
  {62,4,9},
  {62,4,1},
  {62,102,2},
  {176,52,0},
  {176,145,2},
  {176,38,9},
  {139,110,1},
  {139,31,2},
  {228,15,0},
  {228,52,1},
  {145,52,0},
  {145,176,3},
  {102,110,0},
  {102,62,3},
  {4,62,8},
  {4,191,1},
  {130,15,3},
  {130,127,2},
  {130,106,9},
  {130,106,0},
  {15,205,3},
  {15,130,2},
  {15,175,0},
  {15,228,1},
  {15,69,6},
  {162,123,5},
  {162,178,3},
  {162,175,7},
  {162,205,9},
  {25,205,2},
  {25,184,3},
  {205,25,3},
  {205,15,2},
  {205,162,8},
  {175,106,0},
  {175,162,4},
  {175,15,1},
  {106,123,4},
  {106,130,7},
  {106,130,8},
  {106,175,1},
  {38,176,8},
  {38,13,10},
  {38,13,1},
  {13,38,11},
  {13,38,0},
  {69,15,5},
  {69,11,3},
  {241,2,2},
  {241,2,8},
  {11,69,2},
  {11,18,9},
  {18,2,1},
  {18,2,9},
  {2,241,9},
  {2,241,3},
  {2,18,0},
  {2,18,11},
  {2,18,8},
  {2,129,1},
  {129,2,0},
  {129,176,9},
  {178,162,1},
  {178,111,9},
  {178,111,3},
  {178,120,0},
  {178,123,2},
  {120,178,1},
  {120,224,0},
  {120,224,3},
  {224,120,1},
  {224,120,2},
  {111,178,0},
  {111,178,8},
  {37,111,2},
  {37,174,9},
  {174,45,9},
  {45,182,9},
  {45,184,2},
  {184,166,1},
  {184,25,2},
  {166,184,0},
  {182,53,9},
  {182,166,2},
  {182,30,3},
  {53,40,3},
  {40,30,0},
  {40,47,1},
  {30,155,4},
  {30,40,1},
  {155,30,7},
  {47,202,2},
  {47,40,0},
  {47,202,8},
  {202,125,2},
  {202,47,3},
  {125,202,8},
  {125,202,4},
  {125,202,3},
  {125,74,7},
  {74,21,8},
  {74,125,0},
  {21,22,8},
  {21,74,9},
  {22,21,3},
  {22,21,9},
  {22,128,5},
  {22,221,2},
  {188,31,1},
  {188,171,10},
  {188,171,2},
  {171,235,0},
  {171,188,3},
  {235,171,1},
  {235,245,3},
  {245,235,2},
  {245,93,0},
  {93,46,9},
  {93,245,1},
  {46,93,8},
  {46,173,3},
  {16,72,9},
  {16,3,8},
  {72,156,1},
  {72,8,2},
  {72,16,8},
  {156,72,0},
  {8,72,3},
  {8,249,2},
  {249,89,1},
  {249,8,11},
  {249,8,3},
  {89,249,0},
  {173,46,0},
  {173,173,3},
  {173,90,4},
  {90,90,0},
  {90,173,1},
  {90,112,6},
  {112,112,1},
  {112,3,7},
  {112,90,3},
  {3,112,0},
  {3,3,2},
  {3,16,9},
  {31,139,3},
  {31,188,0},
  {31,33,9},
  };
  map.exits.assign(std::begin(exits),std::end(exits));map.current=64;return map;
}
int main() {
  // North in the real maze (54 -> 193) leads to a room drawn northeast.
  // All compass departures must stay true even with that schematic endpoint.
  for(int direction=0;direction<8;++direction){
    ExplorationMap journal;journal.observe(54,"Лабиринт 3");journal.observe(193,"Лабиринт 4");journal.current=54;
    journal.exits={{54,193,uint8_t(direction)}};
    HostRenderer renderer({20,120,440,450});drawPlot(renderer,journal,0,true,renderer.canvas);
    const auto* place=zork1atlas::find(54);const auto bounds=zork1atlas::bounds(place->area);
    const auto view=viewport(renderer.canvas,bounds.left,bounds.top,bounds.right,bounds.bottom,true,place->x,place->y);
    const auto start=view.project(place->x,place->y),port=directionPort(start,direction);
    bool found=false;
    for(const auto& stroke:renderer.strokes)if(stroke.width==3 && stroke.a.x==start.x && stroke.a.y==start.y && stroke.b.x==port.x && stroke.b.y==port.y)found=true;
    assert(found);assert(renderer.pixels[port.y*HostRenderer::Width+port.x]==0);
    if(direction==0)renderer.save("/private/tmp/paperio-atlas-maze-direction-closeup.pgm");
  }
  {
    ExplorationMap journal;journal.observe(33,"Подвал");journal.observe(75,"Гостиная");journal.current=33;journal.exits={{33,75,8}};
    HostRenderer renderer({20,120,440,450});const auto stats=drawPlot(renderer,journal,0,true,renderer.canvas);
    assert(stats.rooms==1); // no house/surface room appears through a stair link
    const auto* place=zork1atlas::find(33);const auto bounds=zork1atlas::bounds(place->area);
    const auto view=viewport(renderer.canvas,bounds.left,bounds.top,bounds.right,bounds.bottom,true,place->x,place->y);
    const auto start=view.project(place->x,place->y),port=directionPort(start,8,34);
    size_t segmentIndex=0;
    for(const auto& segment:ladderSegments(start,port)){
      bool found=false;for(const auto& stroke:renderer.strokes)
        if(stroke.width==(segmentIndex==0?3:2) && stroke.a.x==segment.a.x && stroke.a.y==segment.a.y && stroke.b.x==segment.b.x && stroke.b.y==segment.b.y)found=true;
      assert(found);++segmentIndex;
    }
    renderer.save("/private/tmp/paperio-atlas-cellar-ladder-closeup.pgm");
  }
  const auto map=fullMap();int cases=0;
  HostRenderer metrics({0,0,480,800});
  for(const char* caption:{"Вверх/Вниз — места; удерж. Выбор — вы здесь","Стрелка — направление; пунктир — схема"}) {
    const int width=metrics.getTextWidth(UI_HINT_FONT_ID,caption);
    std::cout<<"Footer "<<width<<"px: "<<caption<<"\n";assert(width<=448);
  }
  for(const char* text:{"Пути: Север: Лабиринт 4; Вверх: Гостиная (поверхность)",
                       "Стрелка — направление; пунктир — схема","Подземелье / крупно"}){
    auto cursor=reinterpret_cast<const unsigned char*>(text);
    while(*cursor){const auto cp=utf8NextCodepoint(&cursor);assert(metrics.font.getGlyph(cp));}
  }
  for(int height:{300,450,560})for(bool zoomed:{false,true})for(size_t i=0;i<map.rooms.size();++i){
    HostRenderer renderer({20,120,440,height});const auto stats=drawPlot(renderer,map,int(i),zoomed,renderer.canvas);
    renderer.validate();
    if(renderer.blackCards.size()!=1){const auto* p=zork1atlas::find(map.rooms[i].id);std::cerr<<"Missing selected card: id="<<p->id<<" area="<<int(p->area)<<" zoom="<<zoomed<<" height="<<height<<" cards="<<renderer.blackCards.size()<<"\n";assert(false);}
    assert(stats.rooms>0 && stats.labels>0);assert(stats.labels<=stats.rooms);
    if(!zoomed){const int counts[]={20,58,19,13};assert(stats.rooms==counts[zork1atlas::find(map.rooms[i].id)->area]);}
    ++cases;
  }
  // The initial position must be meaningful without pre-revealing every room.
  ExplorationMap initial;initial.observe(64,"К западу от дома");
  HostRenderer first({20,120,440,450});auto stats=drawPlot(first,initial,0,false,first.canvas);assert(stats.rooms==1 && first.blackCards.size()==1);
  for(const auto& caption:first.captions)assert(caption=="ДОМ" || caption=="БЕЛЫЙ ДОМ" || caption=="Западнее" || caption=="дома");
  first.save("/private/tmp/paperio-atlas-initial-overview.pgm");
  for(bool zoomed:{false,true}) {
    HostRenderer renderer({20,120,440,450});drawPlot(renderer,map,map.index(64),zoomed,renderer.canvas);
    renderer.save(zoomed?"/private/tmp/paperio-atlas-surface-closeup.pgm":"/private/tmp/paperio-atlas-surface-overview.pgm");
  }
  for(uint16_t id:{uint16_t(54),uint16_t(33)})for(bool zoomed:{false,true}){
    auto explored=map;explored.current=id;
    HostRenderer renderer({20,120,440,450});drawPlot(renderer,explored,explored.index(id),zoomed,renderer.canvas);
    renderer.save(std::string("/private/tmp/paperio-atlas-")+(id==54?"maze":"cellar")+(zoomed?"-closeup.pgm":"-overview.pgm"));
  }
  // An old save first opened indoors has no record of the starting exterior.
  // The house must still orient the player without revealing other rooms.
  for(uint16_t id:{uint16_t(27),uint16_t(75),uint16_t(187)}){
    ExplorationMap legacy;legacy.observe(id,zork1atlas::find(id)->label);
    HostRenderer renderer({20,120,440,300});const auto stats=drawPlot(renderer,legacy,0,false,renderer.canvas);
    assert(stats.rooms==1);
    assert(std::find(renderer.captions.begin(),renderer.captions.end(),"ДОМ")!=renderer.captions.end());
  }
  for(unsigned area=1;area<4;++area){
    for(size_t i=0;i<map.rooms.size();++i){
      const auto* place=zork1atlas::find(map.rooms[i].id);
      if(!place || place->area!=area)continue;
      HostRenderer renderer({20,120,440,300});drawPlot(renderer,map,int(i),false,renderer.canvas);
      renderer.save(("/private/tmp/paperio-atlas-area-"+std::to_string(area)+".pgm").c_str());break;
    }
  }
  std::cout<<"PASS: "<<cases<<" production scenes, actual Noto 8pt bitmap, plot bounds, label bounds and overlap checks\n";
  return 0;
}
