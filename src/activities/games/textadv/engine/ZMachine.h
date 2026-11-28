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
  bool load(std::vector<uint8_t> story);
  bool submit(const std::string& command);
  bool submitChar(uint16_t character);
  State run(uint32_t budget = 2000);
  State state() const { return state_; }
  void setEchoInput(bool enabled) { echoInput_ = enabled; }
  std::string takeOutput();
  std::string statusLeft() const;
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
