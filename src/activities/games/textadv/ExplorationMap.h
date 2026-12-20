#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <string>
#include <vector>

namespace textadv_ui {
// A journal of observed rooms and traversed, directed exits. Never reads the
// story's exit tables: puzzles and unexplored destinations remain undisclosed.
class ExplorationMap {
 public:
  struct Room { uint16_t id; int x, y; std::string name; uint16_t describedExits = 0; };
  struct Exit { uint16_t from, to; uint8_t direction; };
  std::vector<Room> rooms;
  std::vector<Exit> exits;
  uint16_t current = 0;
  uint32_t seenEvents = 0, finalEvent = 0;
  static int direction(const std::string& command) {
    static const char* names[] = {"north","south","west","east","northeast","northwest","southeast","southwest","up","down","in","out"};
    static const char* shortNames[] = {"n","s","w","e","ne","nw","se","sw","u","d","in","out"};
    for (int i=0;i<12;++i) if(command==names[i] || command==shortNames[i]) return i;
    return -1;
  }
  static const char* label(int d) {
    static const char* labels[] = {"С","Ю","З","В","СВ","СЗ","ЮВ","ЮЗ","Вверх","Вниз","Внутрь","Наружу"};
    return d>=0 && d<12 ? labels[d] : "";
  }
  int index(uint16_t id) const {
    for(size_t i=0;i<rooms.size();++i) if(rooms[i].id==id) return int(i);
    return -1;
  }
  void observe(uint16_t id, const std::string& name, int d = -1) {
    if(!id || name.empty() || name.size()>512) return;
    const auto previous=current;
    const int old=index(previous);
    int at=index(id);
    if(at<0) {
      if(rooms.size()>=512) return;
      int x=0,y=0;
      if(old>=0 && d>=0 && d<12) {
        static const int dx[]={0,0,-1,1,1,-1,1,-1,1,-1,1,-1};
        static const int dy[]={-1,1,0,0,-1,-1,1,1,-1,1,1,-1};
        x=rooms[old].x+dx[d]; y=rooms[old].y+dy[d];
      } else x=int(rooms.size())*2;
      const auto occupied=[&](int a,int b){for(const auto& r:rooms) if(r.x==a && r.y==b) return true; return false;};
      // Labyrinths and non-Euclidean exits can collide; IDs, not coordinates,
      // identify rooms. Displace only the new room, preserving known routes.
      const int anchorX=x,anchorY=y;
      for(int radius=1;occupied(x,y);++radius) {
        bool found=false;
        for(int oy=-radius;oy<=radius && !found;++oy) for(int ox=-radius;ox<=radius;++ox) {
          if(std::abs(ox)!=radius && std::abs(oy)!=radius) continue;
          if(!occupied(anchorX+ox,anchorY+oy)){x=anchorX+ox;y=anchorY+oy;found=true;break;}
        }
      }
      rooms.push_back({id,x,y,name});
    } else rooms[at].name=name;
    current=id;
    if(old>=0 && previous!=id && d>=0 && d<12 && exits.size()<4096) {
      const auto same=[&](const Exit& e){return e.from==previous && e.to==id && e.direction==d;};
      if(std::find_if(exits.begin(),exits.end(),same)==exits.end()) exits.push_back({previous,id,uint8_t(d)});
    }
  }
  std::vector<uint8_t> encode() const {
    std::vector<uint8_t> out;
    const auto put=[&](uint16_t n){out.push_back(uint8_t(n));out.push_back(uint8_t(n>>8));};
    const bool hints=std::any_of(rooms.begin(),rooms.end(),[](const Room& r){return r.describedExits!=0;});
    put(hints?2:1);put(current);put(uint16_t(rooms.size()));put(uint16_t(exits.size()));
    for(const auto& r:rooms){put(r.id);put(uint16_t(r.x));put(uint16_t(r.y));put(uint16_t(r.name.size()));out.insert(out.end(),r.name.begin(),r.name.end());if(hints)put(r.describedExits);}
    for(const auto& e:exits){put(e.from);put(e.to);put(e.direction);}
    if (seenEvents || finalEvent) {
      put(0x5241); put(0x3154);
      put(seenEvents); put(seenEvents >> 16); put(finalEvent); put(finalEvent >> 16);
    }
    return out;
  }
  bool decode(const std::vector<uint8_t>& data) {
    size_t p=0;
    const auto get=[&](){if(p+2>data.size()){p=data.size()+1;return uint16_t(0);}uint16_t n=data[p]|uint16_t(data[p+1])<<8;p+=2;return n;};
    if(data.size()<8) return false;
    const auto version=get();if(version!=1 && version!=2)return false;
    ExplorationMap result; result.current=get();const auto nr=get(),ne=get();
    if(nr>512 || ne>4096) return false;
    for(unsigned i=0;i<nr;++i){const auto id=get();const int x=int16_t(get()),y=int16_t(get());const auto n=get();
      if(!id || result.index(id)>=0 || n==0 || n>512 || p+n>data.size() || std::abs(x)>2048 || std::abs(y)>2048) return false;
      for(const auto& r:result.rooms) if(r.x==x && r.y==y) return false;
      result.rooms.push_back({id,x,y,std::string(data.begin()+p,data.begin()+p+n)});p+=n;
      if(version==2){const auto mask=get();if(mask>4095)return false;result.rooms.back().describedExits=mask;}
    }
    for(unsigned i=0;i<ne;++i){const auto from=get(),to=get(),d=get();if(result.index(from)<0 || result.index(to)<0 || from==to || d>=12)return false;result.exits.push_back({from,to,uint8_t(d)});}
    if(p+12==data.size() && get()==0x5241 && get()==0x3154) {
      result.seenEvents=get(); result.seenEvents|=uint32_t(get())<<16;
      result.finalEvent=get(); result.finalEvent|=uint32_t(get())<<16;
    }
    if(p!=data.size() || (result.current && result.index(result.current)<0)) return false;
    *this=std::move(result);return true;
  }
};
}
