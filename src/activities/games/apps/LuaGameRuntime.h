#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

struct lua_State;
struct lua_Debug;
namespace paperio_apps {
struct DrawCommand {
  enum class Kind { Text, Rect, Line, Circle, Header, Hints, Bitmap };
  Kind kind=Kind::Text;
  int x=0,y=0,w=0,h=0,x2=0,y2=0,r=0,width=1,font=2;
  bool filled=false,white=false;
  std::string text;
  std::array<std::string,4> hints;
};
class LuaGameRuntime {
 public:
  using Load=std::function<std::string(const std::string&)>;
  using Save=std::function<bool(const std::string&,const std::string&)>;
  static constexpr size_t HeapLimit=512*1024, SourceLimit=128*1024, SaveLimit=16*1024;
  LuaGameRuntime()=default;
  ~LuaGameRuntime();
  LuaGameRuntime(const LuaGameRuntime&)=delete;
  LuaGameRuntime& operator=(const LuaGameRuntime&)=delete;
  void setTextWidth(std::function<int(const std::string&,int)> fn){textWidth_=std::move(fn);}
  void setLineHeight(std::function<int(int)> fn){lineHeight_=std::move(fn);}
  void setTextHeight(std::function<int(int)> fn){textHeight_=std::move(fn);}
  uint8_t requestedHolds()const{return holds_;}
  bool repeatsArrows()const{return repeatsArrows_;}
  void setDate(std::function<uint32_t()> date){date_=std::move(date);}
  void setSeed(std::function<uint32_t()> seed){seed_=std::move(seed);}
  void setClock(std::function<uint64_t()> clock){clock_=std::move(clock);}
  void setStorage(Load load,Save save){load_=std::move(load);save_=std::move(save);}
  bool load(std::string_view source,std::string& error);
  bool init(const std::string& saved,bool resume,std::string& error);
  bool event(const std::string& key,std::string& error);
  bool render(int width,int height,std::string& error);
  bool serialize(std::string& saved,std::string& error);
  const std::vector<DrawCommand>& frame() const{return frame_;}
  bool wantsTick() const{return wantsTick_;}
  bool exitRequested() const{return exitRequested_;}
  size_t heapBytes() const{return used_;}
  void reset();
 private:
  lua_State* state_=nullptr;
  size_t used_=0,drawBytes_=0;
  int instructions_=0,storageOperations_=0;
  bool exitRequested_=false,drawing_=false,wantsTick_=false;
  uint8_t holds_=0;bool repeatsArrows_=true;
  std::function<int(const std::string&,int)> textWidth_;
  std::function<int(int)> lineHeight_,textHeight_;
  std::function<uint64_t()> clock_;
  std::function<uint32_t()> date_,seed_;
  Load load_;
  Save save_;
  std::string storageScratch_;
  std::vector<DrawCommand> frame_,pendingFrame_;
  std::string callText_,callName_;
  std::string_view loadSource_;
  int callWidth_=0,callHeight_=0;
  bool callResume_=false;
  bool run(const char* name,int results,std::string& error);
  static int dispatch(lua_State*);
  static int bootstrap(lua_State*);
  static void* allocate(void* context,void* pointer,size_t oldSize,size_t newSize);
  static void instructionHook(lua_State*,lua_Debug*);
  static int api(lua_State*);
};
}
