#pragma once
#include <cstdint>
#include <vector>
namespace storyart {
enum Kind : uint32_t { Cover, Room, Event, Ending };
struct Picture {
  uint32_t kind, trigger, crc, offset;
  unsigned width() const { return kind==Cover || kind==Ending ? 480 : 448; }
  unsigned bytes() const { return width()==480 ? 48000 : 14112; }
};
inline uint32_t crc32(const uint8_t* p, unsigned n) {
  uint32_t c=~0u;
  while(n--) {
    c ^= *p++;
    for(int b=0;b<8;++b) c=(c>>1)^((c&1)?0xedb88320u:0u);
  }
  return ~c;
}
struct Index {
  std::vector<Picture> entries;
  // One-based IDs preserve zero as "no picture".
  uint8_t find(Kind kind,uint32_t trigger,unsigned after=0) const {
    for(unsigned i=after;i<entries.size();++i)
      if(entries[i].kind==kind && entries[i].trigger==trigger) return i+1;
    return 0;
  }
  bool inlineScene(unsigned id) const {
    return id && id<=entries.size() && entries[id-1].width()==448;
  }
  template<class File> bool load(File& f, uint32_t start) {
    entries.clear();
    uint8_t buf[12];
    auto le=[](const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);};
    if(!f.seek(start)||f.read(buf,8)!=8||le(buf)!=0x31545241u)return false;
    const auto count=le(buf+4);
    if(!count||count>32)return false;
    uint32_t offset=start+8+count*12;
    for(unsigned i=0;i<count;++i){
      if(f.read(buf,12)!=12||le(buf)>Ending)return false;
      Picture pic{le(buf),le(buf+4),le(buf+8),offset};
      offset+=pic.bytes();
      if(offset>f.size())return false;
      entries.push_back(pic);
    }
    return offset==f.size();
  }
};
}
