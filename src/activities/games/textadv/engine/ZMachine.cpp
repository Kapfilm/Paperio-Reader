// Native adaptation of zmachine.lua by Omer Faruq Inel (MIT); see LICENSE.txt.
#if defined(FREEINK_DEVICE_X4CLASSIC) || defined(PAPERIO_TEXTADV_HOST)
#include "ZMachine.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <limits>
namespace textadv {
  namespace {
    constexpr uint32_t MaxStory = 512 * 1024, MaxStack = 16384, MaxFrames = 1024;
    constexpr uint32_t MaxOutput = 64 * 1024;
    constexpr uint16_t Unicode[] = {
      0xe4,0xf6,0xfc,0xc4,0xd6,0xdc,0xdf,0xbb,0xab,0xeb,0xef,0xff,0xcb,0xcf,0xe1,0xe9,0xed,0xf3,0xfa,0xfd,0xc1,0xc9,0xcd,0xd3,0xda,0xdd,0xe0,0xe8,0xec,0xf2,0xf9,0xc0,0xc8,0xcc,0xd2,0xd9,0xe2,0xea,0xee,0xf4,0xfb,0xc2,0xca,0xce,0xd4,0xdb,0xe5,0xc5,0xf8,0xd8,0xe3,0xf1,0xf5,0xc3,0xd1,0xd5,0xe6,0xc6,0xe7,0xc7,0xfe,0xf0,0xde,0xd0,0xa3,0x153,0x152,0xa1,0xbf
    };
    int signedWord(uint16_t n) {
      return n >= 0x8000 ? int(n)-65536 : n;
    }
    template<class Alloc> uint32_t hashBytes(const std::vector<uint8_t, Alloc>& v) {
      uint32_t h=2166136261u;
      for (auto b:v) h=(h^b)*16777619u;
      return h;
    }
  }
  void ZMachine::fail(const std::string& message) {
    if(state_!=State::Error) error_=message;
    state_=State::Error;
  }
  uint8_t ZMachine::rb(uint32_t a) const {
    return a<memory_.size()?memory_[a]:0;
  }
  uint16_t ZMachine::rw(uint32_t a) const {
    return uint16_t((rb(a)<<8)|rb(a+1));
  }
  void ZMachine::wb(uint32_t a,uint16_t v) {
    if(a>=staticBase_ || a>=memory_.size()) {
      fail("Write outside dynamic memory");
      return;
    }
    memory_[a]=uint8_t(v);
  }
  void ZMachine::ww(uint32_t a,uint16_t v) {
    wb(a,v>>8);
    wb(a+1,v);
  }
  bool ZMachine::load(std::vector<uint8_t> story) {
    if (story.size() > MaxStory) return loadExternal({});
    return loadExternal({story.begin(), story.end()});
  }
  bool ZMachine::loadExternal(std::vector<uint8_t, ExternalAllocator<uint8_t>> story) {
    state_=State::Running;
    error_.clear();
    if(story.size()<64 || story.size()>MaxStory) {
      fail("Invalid story size");
      return false;
    }
    const unsigned v=story[0];
    if(v!=3 && v!=4 && v!=5 && v!=7 && v!=8) {
      fail("Unsupported Z-machine version");
      return false;
    }
    const unsigned base=(story[14]<<8)|story[15];
    if(base<64 || base>story.size()) {
      fail("Invalid story memory layout");
      return false;
    }
    version_=uint8_t(v);
    identity_=hashBytes(story);
    story_=std::move(story);
    staticBase_=base;
    manualSave_.clear();
    reset();
    return state_!=State::Error;
  }
  void ZMachine::reset() {
    planetfallTurns_=0;
    lastPlanetfallTime_=-1;
    ++restartGeneration_;
    memory_=story_;
    stack_.clear();
    frames_.clear();
    streams_.clear();
    upper_.clear();
    output_.clear();
    error_.clear();
    upperHeight_=0;
    window_=0;
    row_=col_=1;
    readText_=readParse_=0;
    state_=State::Running;
    randomSeed_=randomCount_=0;
    random_=identity_^0x9e3779b9u;
    pc_=rw(6);
    setHeader();
    if(pc_>=memory_.size()) fail("Invalid start address");
  }
  void ZMachine::setHeader() {
    wb(1,version_<=3 ? (rb(1)&~0x70)|0x20 : 0);
    wb(0x10,rb(0x10)&~1);
    if(version_>=4) {
      wb(0x1e,6);
      wb(0x1f,'A');
      wb(0x20,Rows);
      wb(0x21,Columns);
    }
    if(version_>=5) {
      ww(0x22,Columns);
      ww(0x24,Rows);
      wb(0x26,1);
      wb(0x27,1);
      wb(0x2c,9);
      wb(0x2d,2);
    }
    wb(0x32,1);
    wb(0x33,1);
  }
  uint32_t ZMachine::unpack(uint16_t p,bool text) const {
    if(version_<=3)return 2u*p;
    if(version_<=5)return 4u*p;
    if(version_==7)return 4u*p+8u*rw(text?0x2a:0x28);
    return 8u*p;
  }
  std::string ZMachine::utf8(uint32_t c) {
    std::string s;
    if(c<0x80)s+=char(c);
    else if(c<0x800) {
      s+=char(0xc0|(c>>6));
      s+=char(0x80|(c&63));
    }
    else if(c<0x10000) {
      s+=char(0xe0|(c>>12));
      s+=char(0x80|((c>>6)&63));
      s+=char(0x80|(c&63));
    }
    else if(c<=0x10ffff) {
      s+=char(0xf0|(c>>18));
      s+=char(0x80|((c>>12)&63));
      s+=char(0x80|((c>>6)&63));
      s+=char(0x80|(c&63));
    }
    return s;
  }
  std::string ZMachine::zscii(uint16_t c) const {
    if(c==13)return "\n";
    if(c>=32 && c<=126)return std::string(1,char(c));
    if(c>=155 && c<=223) {
      uint32_t ext=version_>=5?rw(0x36):0;
      uint32_t table=ext && rw(ext)>=3?rw(ext+6):0;
      if(table && c-155<rb(table)) return utf8(rw(table+1+(c-155)*2));
      return utf8(Unicode[c-155]);
    }
    return {
    };
  }
  uint16_t ZMachine::alphabet(unsigned n,unsigned c) const {
    if(c<6 || c>31 || n>2)return 0;
    uint16_t table=version_>=5?rw(0x34):0;
    if(table)return rb(table+n*26+c-6);
    static const char* alpha[]={
      "abcdefghijklmnopqrstuvwxyz","ABCDEFGHIJKLMNOPQRSTUVWXYZ"," \n0123456789.,!?_#'\"/\\-:()"
    };
    if(n==2 && c==7)return 13;
    return uint8_t(alpha[n][c-6]);
  }
  std::pair<std::string,uint32_t> ZMachine::decode(uint32_t a,unsigned depth) const {
    if(depth>8 || a>=memory_.size())return {
      {
      },a
    };
    const uint32_t originalAddress=a;
    std::string out;
    int shift=-1,abbrev=0,zh=-2;
    for(unsigned words=0; words<8192 && a+1<memory_.size() && out.size()<MaxOutput; ++words) {
      uint16_t word=rw(a);
      a+=2;
      for(int k=2;k>=0;--k) {
        unsigned c=(word>>(k*5))&31;
        unsigned cur=shift<0?0:unsigned(shift);
        shift=-1;
        if(zh==-1)zh=int(c);
        else if(zh>=0) {
          out+=zscii(uint16_t((zh<<5)|c));
          zh=-2;
        }
        else if(abbrev) {
          out+=decode(2u*rw(rw(0x18)+2*(32*(abbrev-1)+c)),depth+1).first;
          abbrev=0;
        }
        else if(c==0)out+=' ';
        else if(c<=3) {
          if(!depth)abbrev=int(c);
        }
        else if(c==4)shift=1;
        else if(c==5)shift=2;
        else if(cur==2 && c==6)zh=-1;
        else out+=zscii(alphabet(cur,c));
      }
      if(word&0x8000)break;
    }
    // Stream 3 is story-owned working memory, not visible prose. Replacing its
    // bytes with UTF-8 would change game logic (or store '?' for every byte).
    if(depth==0 && streams_.empty()) {
      const char* replacement=translationLookup_?translationLookup_(originalAddress):nullptr;
      if(replacement)out=replacement;
      else {
        auto translated=translations_.find(originalAddress);
        if(translated!=translations_.end())out=translated->second;
      }
    }
    return {
      out,a
    };
  }
  std::vector<uint16_t> ZMachine::encode(const std::string& word) const {
    unsigned n=version_<=3?6:9;
    std::vector<unsigned> chars;
    for(unsigned char ch:word) {
      bool found=false;
      for(unsigned alpha=0;alpha<3 && !found;++alpha)for(unsigned c=6;c<=31;++c) {
        if(alpha==2 && c<=7)continue;
        if(alphabet(alpha,c)==ch) {
          if(alpha)chars.push_back(alpha+3);
          chars.push_back(c);
          found=true;
          break;
        }
      }
      if(!found) {
        chars.push_back(5);
        chars.push_back(6);
        chars.push_back(ch>>5);
        chars.push_back(ch&31);
      }
      if(chars.size()>=n)break;
    }
    while(chars.size()<n)chars.push_back(5);
    std::vector<uint16_t> result;
    for(unsigned i=0;i<n;i+=3)result.push_back(uint16_t((chars[i]<<10)|(chars[i+1]<<5)|chars[i+2]));
    result.back()|=0x8000;
    return result;
  }
  void ZMachine::print(const std::string& s) {
    if(!streams_.empty()) {
      auto& t=streams_.back();
      // Zork uses ASCII output streams; preserve UTF-8 externally, map non-ASCII safely in memory streams.
      for(unsigned char c:s) {
        if((c&0xc0)==0x80)continue;
        wb(t.address+2+t.count,c=='\n'?13:(c>=128?'?':c));
        ++t.count;
      }
    }
    else if(window_==1) {
      for(char c:s) {
        if(c=='\n'){
          ++row_;
          col_=1;
        }
        else {
          if(row_ && row_<=upper_.size() && col_ && col_<=Columns)upper_[row_-1][col_-1]=c;
          ++col_;
        }
      }
    }
    else {
      if(output_.size()+s.size()>MaxOutput) {
        fail("Story output exceeds limit");
        return;
      }
      output_+=s;
    }
  }
  std::string ZMachine::takeOutput() {
    std::string result;
    result.swap(output_);
    return result;
  }
  uint32_t ZMachine::object(uint16_t o) const {
    return rw(0x0a)+(version_<=3?62u+uint32_t(o-1)*9:126u+uint32_t(o-1)*14);
  }
  uint16_t ZMachine::link(uint16_t o,unsigned n) const {
    if(!o)return 0;
    auto a=object(o);
    return version_<=3?rb(a+3+n):rw(a+4+2*n);
  }
  void ZMachine::setLink(uint16_t o,unsigned n,uint16_t v) {
    if(!o){
      fail("Null object link");
      return;
    }
    auto a=object(o);
    if(version_<=3)wb(a+3+n,v);
    else ww(a+4+2*n,v);
  }
  uint32_t ZMachine::properties(uint16_t o) const {
    return rw(object(o)+(version_<=3?7:12));
  }
  std::string ZMachine::objectName(uint16_t o) const {
    if(!o)return {
    };
    auto p=properties(o);
    return rb(p)?decode(p+1).first:std::string();
  }
  bool ZMachine::attribute(uint16_t o,unsigned n) const {
    return o && n<(version_<=3?32:48) && (rb(object(o)+(n>>3))&(0x80>>(n&7)));
  }
  void ZMachine::setAttribute(uint16_t o,unsigned n,bool on) {
    if(!o)return;
    if(n>=(version_<=3?32u:48u)){
      fail("Invalid attribute");
      return;
    }
    auto a=object(o)+(n>>3);
    auto b=rb(a);
    wb(a,on?b|(0x80>>(n&7)):b&~(0x80>>(n&7)));
  }
  void ZMachine::remove(uint16_t o) {
    auto p=link(o,1);
    if(!p)return;
    auto first=link(p,3);
    if(first==o)setLink(p,3,link(o,2));
    else {
      unsigned limit=0;
      for(auto x=first;x && limit++<65536;x=link(x,2))if(link(x,2)==o){
        setLink(x,2,link(o,2));
        break;
      }
    }
    setLink(o,1,0);
    setLink(o,2,0);
  }
  void ZMachine::insert(uint16_t o,uint16_t d) {
    remove(o);
    setLink(o,2,link(d,3));
    setLink(d,3,o);
    setLink(o,1,d);
  }
  uint32_t ZMachine::firstProperty(uint16_t o) const {
    auto p=properties(o);
    return p+1+2*rb(p);
  }
  ZMachine::Prop ZMachine::propertyAt(uint32_t a) const {
    auto b=rb(a);
    if(!b)return {
    };
    if(version_<=3)return {
      uint16_t(b&31),a+1,uint16_t((b>>5)+1)
    };
    if(b&0x80) {
      auto len=rb(a+1)&63;
      return {
        uint16_t(b&63),a+2,uint16_t(len?len:64)
      };
    }
    return {
      uint16_t(b&63),a+1,uint16_t(b&0x40?2:1)
    };
  }
  ZMachine::Prop ZMachine::findProperty(uint16_t o,uint16_t n) const {
    if(!o)return {
    };
    auto a=firstProperty(o);
    for(unsigned i=0;i<64;++i) {
      auto p=propertyAt(a);
      if(!p.num || p.num<n)return {
      };
      if(p.num==n)return p;
      a=p.data+p.len;
    }
    return {
    };
  }
  uint16_t ZMachine::propertyLength(uint16_t data) const {
    if(!data)return 0;
    auto b=rb(data-1);
    if(version_<=3)return (b>>5)+1;
    if(b&0x80)return (b&63)?b&63:64;
    return b&0x40?2:1;
  }
  void ZMachine::push(uint16_t v) {
    if(stack_.size()>=MaxStack){
      fail("Stack limit");
      return;
    }
    stack_.push_back(v);
  }
  uint16_t ZMachine::pop() {
    unsigned base=frames_.empty()?0:frames_.back().base;
    if(stack_.size()<=base){
      fail("Stack underflow");
      return 0;
    }
    auto v=stack_.back();
    stack_.pop_back();
    return v;
  }
  uint16_t ZMachine::getvar(uint16_t n,bool peek) {
    if(n==0){
      if(!peek)return pop();
      if(stack_.empty()){
        fail("Empty stack");
        return 0;
      }
      return stack_.back();
    }
    if(n<16){
      if(frames_.empty() || n>frames_.back().locals.size()){
        fail("Invalid local variable");
        return 0;
      }
      return frames_.back().locals[n-1];
    }
    return rw(rw(0x0c)+2*(n-16));
  }
  void ZMachine::setvar(uint16_t n,uint16_t v,bool inplace) {
    if(!n){
      if(!inplace)push(v);
      else if(stack_.empty())fail("Empty stack");
      else stack_.back()=v;
    }
    else if(n<16){
      if(frames_.empty() || n>frames_.back().locals.size())fail("Invalid local variable");
      else frames_.back().locals[n-1]=v;
    }
    else if(n<=255)ww(rw(0x0c)+2*(n-16),v);
    else fail("Invalid variable");
  }
  void ZMachine::call(uint16_t addr,const std::vector<uint16_t>& args,int target) {
    if(!addr){
      if(target>=0)setvar(target,0);
      return;
    }
    auto a=unpack(addr);
    auto nl=rb(a++);
    if(nl>15 || a>=memory_.size() || frames_.size()>=MaxFrames){
      fail("Invalid routine");
      return;
    }
    Frame f;
    f.ret=pc_;
    f.store=target;
    f.base=stack_.size();
    f.nargs=args.size();
    for(unsigned i=0;i<nl;++i){
      f.locals.push_back(version_<=4?rw(a):0);
      if(version_<=4)a+=2;
    }
    for(unsigned i=0;i<std::min(args.size(),f.locals.size());++i)f.locals[i]=args[i];
    frames_.push_back(std::move(f));
    pc_=a;
  }
  void ZMachine::ret(uint16_t value) {
    if(frames_.empty()){
      state_=State::Finished;
      return;
    }
    auto f=frames_.back();
    frames_.pop_back();
    stack_.resize(f.base);
    pc_=f.ret;
    if(f.store>=0)setvar(f.store,value);
  }
  void ZMachine::branch(bool condition) {
    auto b=rb(pc_++);
    int off;
    if(b&0x40)off=b&63;
    else{
      off=((b&63)<<8)|rb(pc_++);
      if(off>=0x2000)off-=0x4000;
    }
    if(condition==bool(b&0x80)){
      if(off==0 || off==1)ret(off);
      else pc_=uint32_t(int64_t(pc_)+off-2);
    }
  }
  void ZMachine::store(uint16_t value) {
    auto n=rb(pc_++);
    setvar(n,value);
  }
  uint16_t ZMachine::lookup(const std::string& word,uint16_t dict) const {
    if(!dict)dict=rw(8);
    auto base=dict+1+rb(dict);
    auto len=rb(base);
    int count=signedWord(rw(base+1));
    auto first=base+3;
    auto enc=encode(word);
    if(len<enc.size()*2)return 0;
    auto cmp=[&](uint32_t e){
      for(unsigned k=0;k<enc.size();++k){
        auto w=rw(e+2*k);
        if(w!=enc[k])return w<enc[k]?-1:1;
      }
      return 0;
    };
    if(count<0){
      for(int i=0;i<-count;++i)if(cmp(first+i*len)==0)return uint16_t(first+i*len);
      return 0;
    }
    int lo=0,hi=count-1;
    while(lo<=hi){
      int mid=(lo+hi)/2,c=cmp(first+mid*len);
      if(!c)return uint16_t(first+mid*len);
      if(c<0)lo=mid+1;
      else hi=mid-1;
    }
    return 0;
  }
  bool ZMachine::knowsWord(const std::string& word) const {
    return !memory_.empty() && lookup(word,0)!=0;
  }
  void ZMachine::tokenise(uint16_t text,uint16_t parse,uint16_t dict,uint16_t flag) {
    if(!parse)return;
    if(!dict)dict=rw(8);
    std::string s;
    unsigned off=version_<=4?1:2;
    if(version_<=4){
      for(unsigned i=1;i<=255 && rb(text+i);++i)s+=char(rb(text+i));
    }
    else for(unsigned i=0;i<rb(text+1);++i)s+=char(rb(text+2+i));
    std::array<bool,256> sep{
    };
    for(unsigned i=1;i<=rb(dict);++i)sep[rb(dict+i)]=true;
    unsigned count=0,i=0,max=rb(parse);
    while(i<s.size() && count<max){
      if(s[i]==' '){
        ++i;
        continue;
      }
      auto start=i;
      bool single=sep[uint8_t(s[i])];
      ++i;
      if(!single)while(i<s.size() && s[i]!=' ' && !sep[uint8_t(s[i])])++i;
      auto d=lookup(s.substr(start,i-start),dict);
      auto e=parse+2+count*4;
      if(!flag || d){
        ww(e,d);
        wb(e+2,i-start);
        wb(e+3,start+off);
      }++count;
    }
    wb(parse+1,count);
  }
  bool ZMachine::submit(const std::string& command) {
    if(state_!=State::Input)return false;
    std::string input=command;
    auto alias=commandAliases_.find(input);
    if(alias!=commandAliases_.end())input=alias->second;
    std::string s;
    for(unsigned char c:input)if(c>=32 && c<=126)s+=char(std::tolower(c));
    auto first=s.find_first_not_of(' ');
    if(first==std::string::npos)s.clear();
    else s=s.substr(first,s.find_last_not_of(' ')-first+1);
    unsigned max=rb(readText_);
    if(version_<=4)max=max?max-1:0;
    if(s.size()>max)s.resize(max);
    state_=State::Running;
    for(unsigned i=0;i<s.size();++i)wb(readText_+(version_<=4?1:2)+i,uint8_t(s[i]));
    if(version_<=4)wb(readText_+s.size()+1,0);
    else wb(readText_+1,s.size());
    if(echoInput_) print(s+"\n");
    tokenise(readText_,readParse_);
    if(version_>=5)store(13);
    return state_!=State::Error;
  }
  bool ZMachine::submitChar(uint16_t c) {
    if(state_!=State::Character)return false;
    state_=State::Running;
    store(c);
    return state_!=State::Error;
  }
  std::string ZMachine::statusLeft() const {
    if(memory_.empty())return {
    };
    if(version_<=3)return objectName(rw(rw(0x0c)));
    std::string out;
    for(const auto& row:upper_){
      auto end=row.find_last_not_of(' ');
      if(end!=std::string::npos){
        if(!out.empty())out+=' ';
        out+=row.substr(0,end+1);
      }
    }
    return out;
  }
  std::string ZMachine::statusRight() const {
    if(memory_.empty() || version_>3)return {
    };
    auto g=rw(0x0c);
    int a=signedWord(rw(g+2));
    unsigned b=isPlanetfall()?planetfallTurns_:rw(g+4);
    char s[80];
    if(rb(1)&2)std::snprintf(s,sizeof(s),"%d:%02u",a,b);
    else std::snprintf(s,sizeof(s),"Score: %d  Moves: %u",a,b);
    return s;
  }
  void ZMachine::split(unsigned n) {
    n=std::min(n,Rows);
    upperHeight_=n;
    upper_.resize(n,std::string(Columns,' '));
    if(version_==3)eraseUpper();
  }
  void ZMachine::eraseUpper() {
    for(auto& row:upper_)row.assign(Columns,' ');
  }
  uint16_t ZMachine::operand(unsigned type) {
    if(type==0){
      auto x=rw(pc_);
      pc_+=2;
      return x;
    }
    auto x=rb(pc_++);
    return type==1?x:getvar(x);
  }
  std::vector<uint16_t> ZMachine::operands(unsigned bytes) {
    std::vector<uint16_t>a;
    std::array<uint8_t,2>t{
    };
    for(unsigned i=0;i<bytes;++i)t[i]=rb(pc_++);
    for(unsigned i=0;i<bytes;++i)for(int s=6;s>=0;s-=2){
      auto type=(t[i]>>s)&3;
      if(type==3)return a;
      a.push_back(operand(type));
    }
    return a;
  }
  void ZMachine::step() {
    if(pc_>=memory_.size()){
      fail("Instruction outside story");
      return;
    }
    auto op=rb(pc_++);
    unsigned group,n;
    std::vector<uint16_t>a;
    if(op==0xbe && version_>=5){
      group=4;
      n=rb(pc_++);
      a=operands(1);
    }
    else if(op>=0xc0){
      n=op&31;
      group=op<0xe0?2:3;
      a=operands(op>=0xe0 && (n==12 || n==26)?2:1);
    }
    else if(op>=0x80){
      auto type=(op>>4)&3;
      n=op&15;
      group=type==3?0:1;
      if(type!=3)a.push_back(operand(type));
    }
    else{
      n=op&31;
      group=2;
      a.push_back(operand(op&0x40?2:1));
      a.push_back(operand(op&0x20?2:1));
    }
    if(state_==State::Running)execute(group,n,a);
  }
  ZMachine::State ZMachine::run(uint32_t budget) {
    for(uint32_t i=0;i<std::min<uint32_t>(budget,100000u) && state_==State::Running;++i)step();
    return state_;
  }
  void ZMachine::execute(unsigned group,unsigned n,const std::vector<uint16_t>& args) {
    auto arg=[&](unsigned i,uint16_t fallback=0)->uint16_t{
      return i<args.size()?args[i]:fallback;
    };
    const uint16_t x=arg(0),y=arg(1),z=arg(2);
    const int sx=signedWord(x),sy=signedWord(y);
    auto callArgs=[&](int target){
      std::vector<uint16_t>a;
      if(args.size()>1)a.assign(args.begin()+1,args.end());
      call(x,a,target);
    };
    if(group==2) {
      if(args.size()<2){
        fail("Missing operands");
        return;
      }
      switch(n) {
        case 1:{
          bool same=false;
          for(unsigned i=1;i<args.size();++i)same|=args[i]==x;
          branch(same);
          break;
        }
        case 2:branch(sx<sy);
        break;
        case 3:branch(sx>sy);
        break;
        case 4:case 5:{
          int v=signedWord(uint16_t(getvar(x,true)+(n==4?-1:1)));
          setvar(x,v,true);
          branch(n==4?v<sy:v>sy);
          break;
        }
        case 6:branch(link(x,1)==y);
        break;
        case 7:branch((x&y)==y);
        break;
        case 8:store(x|y);
        break;
        case 9:store(x&y);
        break;
        case 10:branch(attribute(x,y));
        break;
        case 11:setAttribute(x,y,true);
        break;
        case 12:setAttribute(x,y,false);
        break;
        case 13:setvar(x,y,true);
        break;
        case 14:if(x && y)insert(x,y);
        break;
        case 15:store(rw(uint16_t(x+2*sy)));
        break;
        case 16:store(rb(uint16_t(x+sy)));
        break;
        case 17:{
          auto p=findProperty(x,y);
          store(!p.data?rw(rw(0xa)+2*(y-1)):p.len==1?rb(p.data):rw(p.data));
          break;
        }
        case 18:store(findProperty(x,y).data);
        break;
        case 19:{
          auto p=firstProperty(x);
          if(y){
            bool found=false;
            for(unsigned i=0;i<64;++i){
              auto v=propertyAt(p);
              if(!v.num)break;
              p=v.data+v.len;
              if(v.num==y){
                found=true;
                break;
              }
            }
            if(!found){
              fail("Property not found");
              return;
            }
          }
          store(propertyAt(p).num);
          break;
        }
        case 20:store(sx+sy);
        break;
        case 21:store(sx-sy);
        break;
        case 22:store(sx*sy);
        break;
        case 23:case 24:if(!y)fail("Division by zero");
        else store(n==23?sx/sy:sx%sy);
        break;
        case 25:{
          auto target=rb(pc_++);
          call(x,{
            y
          },target);
          break;
        }
        case 26:call(x,{
          y
        },-1);
        break;
        case 27:break;
        case 28:if(!y || y>frames_.size()){
          fail("Invalid catch frame");
          break;
        }
        while(frames_.size()>y)frames_.pop_back();
        ret(x);
        break;
        default:fail("Unknown 2OP opcode");
      }
    }
    else if(group==1) {
      if(args.empty()){
        fail("Missing operand");
        return;
      }
      switch(n) {
        case 0:branch(!x);
        break;
        case 1:case 2:{
          auto v=link(x,n==1?2:3);
          store(v);
          branch(v!=0);
          break;
        }
        case 3:store(link(x,1));
        break;
        case 4:store(propertyLength(x));
        break;
        case 5:case 6:setvar(x,getvar(x,true)+(n==5?1:-1),true);
        break;
        case 7:print(decode(x).first);
        break;
        case 8:{
          auto target=rb(pc_++);
          call(x,{
          },target);
          break;
        }
        case 9:if(x)remove(x);
        break;
        case 10:print(objectName(x));
        break;
        case 11:ret(x);
        break;
        case 12:pc_=uint32_t(int64_t(pc_)+sx-2);
        break;
        case 13:print(decode(unpack(x,true)).first);
        break;
        case 14:store(getvar(x,true));
        break;
        case 15:if(version_<=4)store(~x);
        else call(x,{
        },-1);
        break;
        default:fail("Unknown 1OP opcode");
      }
    }
    else if(group==0) {
      switch(n) {
        case 0:ret(1);
        break;
        case 1:ret(0);
        break;
        case 2:case 3:{
          auto decoded=decode(pc_);
          pc_=decoded.second;
          print(decoded.first);
          if(n==3){
            print("\n");
            ret(1);
          }
          break;
        }
        case 4:case 12:break;
        case 5:manualSave_=snapshot();
        if(version_<=3)branch(!manualSave_.empty());
        else store(!manualSave_.empty());
        break;
        case 6:if(!manualSave_.empty() && restore(manualSave_)){
          if(version_<=3)branch(true);
          else store(2);
        }
        else{
          if(version_<=3)branch(false);
          else store(0);
        }
        break;
        case 7:reset();
        break;
        case 8:ret(pop());
        break;
        case 9:if(version_<=4)pop();
        else store(frames_.size());
        break;
        case 10:state_=State::Finished;
        break;
        case 11:print("\n");
        break;
        case 13:case 15:branch(true);
        break;
        default:fail("Unknown 0OP opcode");
      }
    }
    else if(group==3) {
      switch(n) {
        case 0:case 12:{
          auto target=rb(pc_++);
          callArgs(target);
          break;
        }
        case 1:ww(uint16_t(x+2*sy),z);
        break;
        case 2:wb(uint16_t(x+sy),z);
        break;
        case 3:{
          auto p=findProperty(x,y);
          if(!p.data)fail("Property not found");
          else if(p.len==1)wb(p.data,z);
          else ww(p.data,z);
          break;
        }
        case 4:readText_=x;
        readParse_=y;
        // Planetfall stores Galactic Standard Time in the moves slot.
        if(isPlanetfall()){
          const int now=storyGlobal(2);
          if(lastPlanetfallTime_>=0 && lastPlanetfallTime_!=now)++planetfallTurns_;
          lastPlanetfallTime_=now;
        }
        state_=State::Input;
        break;
        case 5:print(zscii(x));
        break;
        case 6:print(std::to_string(sx));
        break;
        case 7:if(sx<0){
          randomSeed_=-sx;
          randomCount_=0;
          random_=randomSeed_;
          store(0);
        }
        else if(!sx){
          randomSeed_=0;
          random_^=identity_;
          store(0);
        }
        else if(randomSeed_ && randomSeed_<1000){
          randomCount_=randomCount_%randomSeed_+1;
          store((randomCount_-1)%x+1);
        }
        else{
          random_=random_*1103515245u+12345u;
          store((random_&0x7fffffff)%x+1);
        }
        break;
        case 8:push(x);
        break;
        case 9:{
          auto v=pop();
          setvar(x,v,true);
          break;
        }
        case 10:split(x);
        break;
        case 11:window_=x?1:0;
        if(window_)row_=col_=1;
        break;
        case 13:if(sx==-1){
          split(0);
          eraseUpper();
          window_=0;
        }
        else if(sx==-2 || sx==1)eraseUpper();
        break;
        case 14:case 17:case 18:case 20:case 21:break;
        case 15:if(window_==1){
          row_=x;
          col_=y;
        }
        break;
        case 16:ww(x,row_);
        ww(x+2,col_);
        break;
        case 19:if(sx==3){
          if(streams_.size()>=16)fail("Too many output streams");
          else streams_.push_back({
            y,0
          });
        }
        else if(sx==-3 && !streams_.empty()){
          auto stream=streams_.back();
          streams_.pop_back();
          ww(stream.address,stream.count);
        }
        break;
        case 22:state_=State::Character;
        break;
        case 23:{
          auto form=arg(3,0x82);
          unsigned size=form&127;
          bool found=false;
          for(unsigned i=0;i<z;++i){
            auto e=y+i*size;
            if(x==(form&0x80?rw(e):rb(e))){
              store(e);
              branch(true);
              found=true;
              break;
            }
          }
          if(!found){
            store(0);
            branch(false);
          }
          break;
        }
        case 24:store(~x);
        break;
        case 25:case 26:callArgs(-1);
        break;
        case 27:tokenise(x,y,z,arg(3));
        break;
        case 28:{
          std::string s;
          for(unsigned i=0;i<y;++i)s+=char(rb(x+z+i));
          auto enc=encode(s);
          for(unsigned i=0;i<enc.size();++i)ww(arg(3)+2*i,enc[i]);
          break;
        }
        case 29:{
          int size=signedWord(z);
          unsigned len=size<0?-size:size;
          if(!y){
            for(unsigned i=0;i<len;++i)wb(x+i,0);
          }
          else if(size<0 || x>y){
            for(unsigned i=0;i<len;++i)wb(y+i,rb(x+i));
          }
          else{
            for(unsigned i=len;i>0;--i)wb(y+i-1,rb(x+i-1));
          }
          break;
        }
        case 30:{
          unsigned h=arg(2,1),skip=arg(3);
          if(uint64_t(y)*h>MaxOutput){
            fail("Invalid print table");
            break;
          }
          for(unsigned r=0;r<h;++r){
            std::string s;
            for(unsigned c=0;c<y;++c)s+=zscii(rb(x+r*(y+skip)+c));
            print(s);
            if(r+1<h)print("\n");
          }
          break;
        }
        case 31:branch(!frames_.empty() && x<=frames_.back().nargs);
        break;
        default:fail("Unknown VAR opcode");
      }
    }
    else if(group==4) {
      switch(n) {
        case 0:manualSave_=snapshot();
        store(!manualSave_.empty());
        break;
        case 1:if(!manualSave_.empty() && restore(manualSave_))store(2);
        else store(0);
        break;
        case 2:case 3:{
          int shift=sy;
          int32_t v=n==3?sx:x;
          uint16_t r=0;
          if(shift>=16 || shift<=-16)r=n==3 && shift<0 && sx<0?0xffff:0;
          else if(shift>=0)r=uint16_t(uint32_t(v)<<shift);
          else r=uint16_t(v>>(-shift));
          store(r);
          break;
        }
        case 4:store(x==1?1:0);
        break;
        case 9:store(0xffff);
        break;
        case 10:store(0);
        break;
        case 11:print(utf8(x));
        break;
        case 12:store(x>=32 && x<=126?3:0);
        break;
        case 13:break;
        default:fail("Unknown extended opcode");
      }
    }
  }
  std::vector<uint8_t> ZMachine::snapshot() const {
    if(memory_.empty() || state_==State::Error)return {
    };
    std::vector<uint8_t>b;
    auto put=[&](uint32_t n){
      for(int s=24;s>=0;s-=8)b.push_back(uint8_t(n>>s));
    };
    put(0x50475a31);
    put(identity_);
    put(pc_);
    put(staticBase_);
    put(uint32_t(state_));
    put(readText_);
    put(readParse_);
    put(random_);
    put(randomSeed_);
    put(randomCount_);
    put(window_);
    put(row_);
    put(col_);
    put(upperHeight_);
    put(stack_.size());
    for(auto v:stack_)put(v);
    put(frames_.size());
    for(const auto& f:frames_){
      put(f.ret);
      put(f.base);
      put(f.store<0?0xffffffffu:f.store);
      put(f.nargs);
      put(f.locals.size());
      for(auto v:f.locals)put(v);
    }
    b.insert(b.end(),memory_.begin(),memory_.begin()+staticBase_);
    put(streams_.size());
    for(const auto& s:streams_){
      put(s.address);
      put(s.count);
    }
    put(upper_.size());
    for(const auto& r:upper_){
      put(r.size());
      b.insert(b.end(),r.begin(),r.end());
    }
    if(isPlanetfall())put(planetfallTurns_);
    put(hashBytes(b));
    return b;
  }
  bool ZMachine::restore(const std::vector<uint8_t>& b) {
    // Parse into temporary state and commit only after complete bounded validation.
    if(memory_.empty() || b.size()<68 || b.size()>256*1024)return false;
    size_t pos=0;
    bool ok=true;
    auto get=[&]()->uint32_t{
      if(pos+4>b.size()){
        ok=false;
        return 0;
      }
      uint32_t v=0;
      for(int k=0;k<4;++k)v=(v<<8)|b[pos++];
      return v;
    };
    auto bounded=[&](uint32_t max)->uint32_t{
      auto v=get();
      if(v>max)ok=false;
      return ok?v:0;
    };
    if(get()!=0x50475a31 || get()!=identity_)return false;
    auto pc=bounded(memory_.size()-1),base=get();
    auto st=bounded(uint32_t(State::Finished));
    auto text=bounded(65535),parse=bounded(65535);
    auto rng=get(),seed=get(),count=get();
    auto win=bounded(1),row=bounded(65535),col=bounded(65535),uh=bounded(Rows);
    auto ns=bounded(MaxStack);
    std::vector<uint16_t> stack;
    stack.reserve(ns);
    for(unsigned i=0;i<ns;++i)stack.push_back(bounded(65535));
    auto nf=bounded(MaxFrames);
    std::vector<Frame> frames;
    frames.reserve(nf);
    for(unsigned i=0;i<nf;++i){
      Frame f;
      f.ret=bounded(memory_.size()-1);
      f.base=bounded(ns);
      auto target=get();
      if(target!=0xffffffffu && target>255)ok=false;
      f.store=target==0xffffffffu?-1:int(target);
      f.nargs=bounded(8);
      auto nl=bounded(15);
      for(unsigned j=0;j<nl;++j)f.locals.push_back(bounded(65535));
      frames.push_back(std::move(f));
    }
    if(!ok || base!=staticBase_ || pos+base>b.size())return false;
    std::vector<uint8_t> dynamic(b.begin()+pos,b.begin()+pos+base);
    pos+=base;
    auto nstreams=bounded(16);
    std::vector<Stream> streams;
    for(unsigned i=0;i<nstreams;++i){
      Stream s;
      s.address=bounded(base-1);
      s.count=bounded(base);
      if(uint64_t(s.address)+s.count+2>base)ok=false;
      streams.push_back(s);
    }
    auto nu=bounded(Rows);
    std::vector<std::string> upper;
    for(unsigned i=0;i<nu;++i){
      auto len=bounded(Columns);
      if(len!=Columns || pos+len>b.size())return false;
      upper.emplace_back(b.begin()+pos,b.begin()+pos+len);
      pos+=len;
    }
    const auto turns=isPlanetfall() && pos+8==b.size()?get():0u;
    if(!ok || pos+4!=b.size())return false;
    std::vector<uint8_t> payload(b.begin(),b.begin()+pos);
    if(get()!=hashBytes(payload))return false;
    if(uh!=nu || ((st==uint32_t(State::Input)) && (text<64 || text>=base || (parse && parse>=base))))return false;
    std::copy(dynamic.begin(),dynamic.end(),memory_.begin());
    planetfallTurns_=turns;
    lastPlanetfallTime_=isPlanetfall()?int(storyGlobal(2)):-1;
    pc_=pc;
    stack_=std::move(stack);
    frames_=std::move(frames);
    streams_=std::move(streams);
    upper_=std::move(upper);
    state_=State(st);
    readText_=text;
    readParse_=parse;
    random_=rng;
    randomSeed_=seed;
    randomCount_=count;
    window_=win;
    row_=row;
    col_=col;
    upperHeight_=uh;
    error_.clear();
    output_.clear();
    setHeader();
    return state_!=State::Error;
  }
} // namespace textadv
#endif
