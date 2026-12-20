#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <map>
#include <functional>
#include <cstdlib>
#include <new>
#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif
#include <utility>
#include <vector>

namespace textadv {
// Large story buffers use external RAM on the Classic. Host tests use ordinary heap.
template<class T> struct ExternalAllocator {
 using value_type=T;
 ExternalAllocator()=default;
 template<class U> ExternalAllocator(const ExternalAllocator<U>&) {}
 T* allocate(std::size_t n) {
  if(n>std::size_t(-1)/sizeof(T)) std::abort();
#if defined(ESP_PLATFORM)
  auto p=static_cast<T*>(heap_caps_malloc(n*sizeof(T), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
  auto p=static_cast<T*>(std::malloc(n*sizeof(T)));
#endif
  if(!p && n) std::abort();
  return p;
 }
 void deallocate(T* p,std::size_t) {std::free(p);}
 template<class U> bool operator==(const ExternalAllocator<U>&) const {return true;}
 template<class U> bool operator!=(const ExternalAllocator<U>&) const {return false;}
};
// Cooperative, screen-independent Z-machine. Story memory is owned by this instance.
class ZMachine {
 public:
  enum class State { Running, Input, Character, Finished, Error };
  enum class DescriptionMode { Unsupported, Brief, Verbose, Superbrief };
  bool load(std::vector<uint8_t> story);
  bool loadExternal(std::vector<uint8_t, ExternalAllocator<uint8_t>> story);
  bool submit(const std::string& command);
  bool submitChar(uint16_t character);
  State run(uint32_t budget = 2000);
  State state() const { return state_; }
  void setEchoInput(bool enabled) { echoInput_ = enabled; }
  std::string takeOutput();
  std::string statusLeft() const;
  // Read-only VM inspection for contextual command pickers. No story code runs.
  uint16_t objectParent(uint16_t id) const { return id && id<=255 && version_==3 ? link(id,1) : 0; }
  bool objectFlag(uint16_t id,unsigned bit) const { return id && id<=255 && version_==3 && attribute(id,bit); }
  std::string objectTitle(uint16_t id) const { return id && id<=255 && version_==3 ? objectName(id) : std::string(); }
  std::vector<uint8_t> objectProperty(uint16_t id,uint16_t num) const {
    std::vector<uint8_t> out;
    if(!id || id>255 || version_!=3)return out;
    const auto prop=findProperty(id,num);
    for(unsigned i=0;i<prop.len;++i)out.push_back(rb(prop.data+i));
    return out;
  }
  // Dictionary tokens have no abbreviations and must bypass prose translation.
  std::string dictionaryWord(uint16_t address) const { return address && address+4u<memory_.size()?decode(address,1).first:std::string(); }
  bool matchesStory(uint16_t release, const std::string& serial, uint16_t checksum) const {
    if(story_.size()<64 || story_[0]!=3 || serial.size()!=6) return false;
    if(((uint16_t(story_[2])<<8)|story_[3])!=release || ((uint16_t(story_[28])<<8)|story_[29])!=checksum) return false;
    for(size_t i=0;i<6;++i)if(story_[18+i]!=uint8_t(serial[i]))return false;
    return true;
  }
  uint32_t restartGeneration() const { return restartGeneration_; }
  uint16_t storyGlobal(unsigned index) const {
    if(memory_.size()<64 || index>=240)return 0;
    const uint32_t address=uint32_t(rw(0x0c))+index*2;
    return address+1<memory_.size()?rw(address):0;
  }
  uint16_t currentRoomId() const { return !memory_.empty() && version_ <= 3 ? rw(rw(0x0c)) : 0; }
  int currentScore() const { return !memory_.empty() && version_<=3 ? static_cast<int16_t>(rw(rw(0x0c)+2)) : 0; }
  bool isPlanetfall() const { return matchesStory(37, "851003", 726); }
  // Supported releases own these preferences in their dynamic globals. Inspect only
  // the exact supported story: other adventures can use different globals.
  // Change modes through normal BRIEF/VERBOSE commands, never by writing here.
  DescriptionMode descriptionMode() const {
    if (memory_.size() < 64) return DescriptionMode::Unsupported;
    const bool zork1 = matchesStory(119, "880429", 48964);
    const bool zork2 = matchesStory(63, "860811", 17554);
    const bool zork3 = matchesStory(25, "860811", 63045);
    if (!zork1 && !zork2 && !zork3 && !isPlanetfall()) return DescriptionMode::Unsupported;
    const unsigned verbose = isPlanetfall() ? 134 : zork3 ? 11 : zork2 ? 9 : 8;
    const unsigned superbrief = isPlanetfall() ? 133 : (zork2 || zork3) ? 4 : 5;
    const uint32_t globals = rw(0x0c);
    if (globals + (verbose + 1) * 2 > memory_.size()) return DescriptionMode::Unsupported;
    if (rw(globals + superbrief * 2)) return DescriptionMode::Superbrief;
    return rw(globals + verbose * 2) ? DescriptionMode::Verbose : DescriptionMode::Brief;
  }
  std::string statusRight() const;
  std::vector<uint8_t> snapshot() const;
  bool restore(const std::vector<uint8_t>& data);
  const std::string& error() const { return error_; }
  bool knowsWord(const std::string& word) const;
  // Translations replace entire encoded strings by byte address; control flow still
  // advances over the original string. Command aliases map displayed input to story tokens.
  void setTranslationLookup(std::function<const char*(uint32_t)> lookup) { translationLookup_ = std::move(lookup); }
  void setTranslations(std::map<uint32_t, std::string> translations) { translations_ = std::move(translations); }
  void setCommandAliases(std::map<std::string, std::string> aliases) { commandAliases_ = std::move(aliases); }
 private:
  uint32_t planetfallTurns_ = 0;
  int lastPlanetfallTime_ = -1;
  struct Frame { uint32_t ret = 0, base = 0; int store = -1; uint16_t nargs = 0; std::vector<uint16_t> locals; };
  struct Prop { uint16_t num = 0; uint32_t data = 0; uint16_t len = 0; };
  struct Stream { uint32_t address = 0, count = 0; };
  std::vector<uint8_t,ExternalAllocator<uint8_t>> story_, memory_;
  std::vector<uint8_t> manualSave_;
  std::function<const char*(uint32_t)> translationLookup_;
  std::map<uint32_t,std::string> translations_;
  std::map<std::string,std::string> commandAliases_;
  std::vector<uint16_t> stack_;
  std::vector<Frame> frames_;
  std::vector<Stream> streams_;
  std::vector<std::string> upper_;
  std::string output_, error_;
  uint32_t pc_ = 0, staticBase_ = 0, identity_ = 0, random_ = 0x12345678, randomSeed_ = 0, randomCount_ = 0;
  uint16_t readText_ = 0, readParse_ = 0, row_ = 1, col_ = 1, upperHeight_ = 0;
  uint8_t version_ = 0, window_ = 0;
  State state_ = State::Error;
  bool echoInput_ = true;
  uint32_t restartGeneration_ = 0;
  static constexpr unsigned Columns = 64, Rows = 40;
  void fail(const std::string& message);
  void reset();
  void setHeader();
  uint8_t rb(uint32_t a) const;
  uint16_t rw(uint32_t a) const;
  void wb(uint32_t a, uint16_t v);
  void ww(uint32_t a, uint16_t v);
  uint32_t unpack(uint16_t p, bool text = false) const;
  uint16_t alphabet(unsigned n, unsigned c) const;
  std::pair<std::string,uint32_t> decode(uint32_t a, unsigned depth = 0) const;
  std::vector<uint16_t> encode(const std::string& word) const;
  static std::string utf8(uint32_t cp);
  std::string zscii(uint16_t c) const;
  void print(const std::string& text);
  uint32_t object(uint16_t o) const;
  uint16_t link(uint16_t o, unsigned n) const;
  void setLink(uint16_t o, unsigned n, uint16_t v);
  uint32_t properties(uint16_t o) const;
  std::string objectName(uint16_t o) const;
  bool attribute(uint16_t o, unsigned n) const;
  void setAttribute(uint16_t o, unsigned n, bool on);
  void remove(uint16_t o);
  void insert(uint16_t o, uint16_t d);
  uint32_t firstProperty(uint16_t o) const;
  Prop propertyAt(uint32_t a) const;
  Prop findProperty(uint16_t o, uint16_t n) const;
  uint16_t propertyLength(uint16_t data) const;
  void push(uint16_t v);
  uint16_t pop();
  uint16_t getvar(uint16_t n, bool peek = false);
  void setvar(uint16_t n, uint16_t v, bool inplace = false);
  void call(uint16_t addr, const std::vector<uint16_t>& args, int store);
  void ret(uint16_t value);
  void branch(bool condition);
  void store(uint16_t value);
  uint16_t lookup(const std::string& word, uint16_t dictionary) const;
  void tokenise(uint16_t text, uint16_t parse, uint16_t dictionary = 0, uint16_t flag = 0);
  void split(unsigned n);
  void eraseUpper();
  uint16_t operand(unsigned type);
  std::vector<uint16_t> operands(unsigned bytes);
  void step();
  void execute(unsigned group, unsigned opcode, const std::vector<uint16_t>& a);
};
}
