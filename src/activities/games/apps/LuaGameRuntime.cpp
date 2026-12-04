#if (defined(FREEINK_DEVICE_X4CLASSIC) && FREEINK_DEVICE_X4CLASSIC) || defined(PAPERIO_LUA_HOST)
#include "LuaGameRuntime.h"
#include <climits>
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <limits>
#include <algorithm>
#if FREEINK_DEVICE_X4CLASSIC
#include <esp_heap_caps.h>
#include <esp_random.h>
#endif

namespace paperio_apps {
namespace {
LuaGameRuntime* runtime(lua_State* state){return *static_cast<LuaGameRuntime**>(lua_getextraspace(state));}
int integer(lua_State* state,int index,int minimum,int maximum){
  const auto n=luaL_checkinteger(state,index);
  if(n<minimum || n>maximum)luaL_error(state,"coordinate or option out of range");
  return static_cast<int>(n);
}
bool boolean(lua_State* state,int index,bool fallback=false){
  if(lua_isnoneornil(state,index))return fallback;
  luaL_checktype(state,index,LUA_TBOOLEAN);return lua_toboolean(state,index);
}
const char* string(lua_State* state,int index,size_t limit,size_t* size=nullptr){
  luaL_checktype(state,index,LUA_TSTRING);
  size_t n=0;const auto* text=lua_tolstring(state,index,&n);
  if(n>limit)luaL_error(state,"text too large");
  if(size)*size=n;
  return text;
}
bool keyAllowed(const char* key,size_t size){
  if(!size || size>40)return false;
  for(size_t i=0;i<size;++i)if(!(key[i]>='a' && key[i]<='z') && !(key[i]>='0' && key[i]<='9') && key[i]!='-')return false;
  return true;
}
}
LuaGameRuntime::~LuaGameRuntime(){reset();}
void LuaGameRuntime::reset(){
  if(state_)lua_close(state_);
  state_=nullptr;used_=0;exitRequested_=false;drawing_=false;wantsTick_=false;holds_=0;repeatsArrows_=true;instructions_=0;
  frame_.clear();pendingFrame_.clear();loadSource_={};drawBytes_=0;storageScratch_.clear();callText_.clear();callName_.clear();
}
void* LuaGameRuntime::allocate(void* context,void* pointer,size_t oldSize,size_t newSize){
  auto* self=static_cast<LuaGameRuntime*>(context);
  if(!pointer)oldSize=0;
  if(!newSize){std::free(pointer);self->used_-=oldSize;return nullptr;}
  if(newSize>HeapLimit || self->used_-oldSize>HeapLimit-newSize)return nullptr;
#if FREEINK_DEVICE_X4CLASSIC
  void* next=heap_caps_realloc(pointer,newSize,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  void* next=std::realloc(pointer,newSize);
#endif
  if(next)self->used_=self->used_-oldSize+newSize;
  return next;
}
void LuaGameRuntime::instructionHook(lua_State* state,lua_Debug*){
  auto* self=runtime(state);self->instructions_+=1000;
  if(self->instructions_>200000)luaL_error(state,"game instruction budget exceeded");
}
int LuaGameRuntime::bootstrap(lua_State* state){
  for(const auto& lib:std::initializer_list<std::pair<const char*,lua_CFunction>>{
      {LUA_GNAME,luaopen_base},{LUA_TABLIBNAME,luaopen_table},{LUA_STRLIBNAME,luaopen_string},
      {LUA_MATHLIBNAME,luaopen_math},{LUA_UTF8LIBNAME,luaopen_utf8}}){
    luaL_requiref(state,lib.first,lib.second,1);lua_pop(state,1);
  }
  // No file loading, arbitrary bytecode, GC controls or protected calls which
  // could catch an instruction-limit error forever. Libraries have no native IO.
  for(const char* name:{"dofile","loadfile","load","collectgarbage","pcall","xpcall","print","warn","setmetatable","getmetatable"}){
    lua_pushnil(state);lua_setglobal(state,name);
  }
  lua_getglobal(state,LUA_STRLIBNAME);lua_pushnil(state);lua_setfield(state,-2,"dump");lua_pop(state,1);
  lua_newtable(state);
  int op=0;
  for(const char* name:{"text","rect","line","circle","header","hints","exit","load","save","time","again","bitmap","date","seed","controls","text_width","line_height","text_height"}){
    lua_pushinteger(state,op++);lua_pushcclosure(state,api,1);lua_setfield(state,-2,name);
  }
  lua_setglobal(state,"paper");
  return 0;
}
int LuaGameRuntime::dispatch(lua_State* state){
  auto* self=runtime(state);
  if(self->callName_=="$load"){
    const auto source=self->loadSource_;
    if(luaL_loadbufferx(state,source.data(),source.size(),"@game.lua","t")!=LUA_OK)return lua_error(state);
    lua_call(state,0,0);return 0;
  }
  lua_getglobal(state,self->callName_.c_str());
  if(!lua_isfunction(state,-1))return luaL_error(state,"missing game callback: %s",self->callName_.c_str());
  if(self->callName_=="init"){
    lua_pushlstring(state,self->callText_.data(),self->callText_.size());lua_pushboolean(state,self->callResume_);
    lua_call(state,2,0);
  } else if(self->callName_=="event"){
    lua_pushlstring(state,self->callText_.data(),self->callText_.size());lua_call(state,1,0);
  } else if(self->callName_=="render"){
    lua_pushinteger(state,self->callWidth_);lua_pushinteger(state,self->callHeight_);lua_call(state,2,0);
  } else {lua_call(state,0,1);return 1;}
  return 0;
}
bool LuaGameRuntime::run(const char* name,int results,std::string& error){
  if(!state_){error="game is not loaded";return false;}
  if(std::strcmp(name,"init")==0 || std::strcmp(name,"event")==0)wantsTick_=false;
  callName_=name;instructions_=0;storageOperations_=0;lua_settop(state_,0);lua_sethook(state_,instructionHook,LUA_MASKCOUNT,1000);
  lua_pushcfunction(state_,dispatch);
  const int result=lua_pcall(state_,0,results,0);
  lua_sethook(state_,nullptr,0,0);
  if(result!=LUA_OK){
    wantsTick_=false;
    const char* text=lua_type(state_,-1)==LUA_TSTRING?lua_tostring(state_,-1):"game callback failed";
    error=text?std::string(text).substr(0,512):"game callback failed";lua_settop(state_,0);return false;
  }
  error.clear();return true;
}
bool LuaGameRuntime::load(std::string_view source,std::string& error){
  reset();
  if(source.empty() || source.size()>SourceLimit){error="invalid game source size";return false;}
  state_=lua_newstate(allocate,this);
  if(!state_){error="not enough memory for game";return false;}
  *static_cast<LuaGameRuntime**>(lua_getextraspace(state_))=this;
  lua_pushcfunction(state_,bootstrap);
  if(lua_pcall(state_,0,0,0)!=LUA_OK){error="cannot initialize game runtime";reset();return false;}
  loadSource_=source;
  const bool ok=run("$load",0,error);loadSource_={};
  if(!ok)reset();
  return ok;
}
bool LuaGameRuntime::init(const std::string& saved,bool resume,std::string& error){
  if(saved.size()>SaveLimit){error="save is too large";return false;}
  callText_=saved;callResume_=resume;return run("init",0,error);
}
bool LuaGameRuntime::event(const std::string& key,std::string& error){
  if(key.empty() || key.size()>32){error="invalid input event";return false;}
  callText_=key;return run("event",0,error);
}
bool LuaGameRuntime::render(int width,int height,std::string& error){
  if(width<1 || height<1 || width>4096 || height>4096){error="invalid display size";return false;}
  callWidth_=width;callHeight_=height;pendingFrame_.clear();drawBytes_=0;drawing_=true;
  const bool ok=run("render",0,error);drawing_=false;
  if(ok)frame_.swap(pendingFrame_);
  pendingFrame_.clear();return ok;
}
bool LuaGameRuntime::serialize(std::string& saved,std::string& error){
  if(!run("serialize",1,error))return false;
  if(lua_type(state_,-1)!=LUA_TSTRING){lua_settop(state_,0);error="invalid save returned by game";return false;}
  size_t size=0;const auto* value=lua_tolstring(state_,-1,&size);
  if(size>SaveLimit){lua_settop(state_,0);error="save is too large";return false;}
  saved.assign(value,size);lua_settop(state_,0);return true;
}
int LuaGameRuntime::api(lua_State* state){
  auto* self=runtime(state);const int operation=static_cast<int>(lua_tointeger(state,lua_upvalueindex(1)));
  if(operation==14){
    self->holds_=uint8_t((boolean(state,1)?1:0)|(boolean(state,2)?2:0));self->repeatsArrows_=boolean(state,3,true);return 0;
  }
  if(operation==15){
    size_t length=0;const auto* text=string(state,1,1024,&length);const int font=integer(state,2,1,5);
    int width=0;
    if(self->textWidth_)width=self->textWidth_(std::string(text,length),font);
    else{for(size_t i=0;i<length;++i)if((static_cast<unsigned char>(text[i])&0xc0)!=0x80)++width;width*=font==4?6:12;}
    lua_pushinteger(state,std::clamp(width,0,65536));return 1;
  }
  if(operation==16 || operation==17){
    const int font=integer(state,1,1,5);int height=font==4?12:font==1?32:26;
    if(operation==16 && self->lineHeight_)height=self->lineHeight_(font);
    if(operation==17 && self->textHeight_)height=self->textHeight_(font);
    lua_pushinteger(state,std::clamp(height,1,512));return 1;
  }
  if(operation==12){lua_pushinteger(state,self->date_?self->date_():0);return 1;}
  if(operation==13){
    uint32_t seed=0;
    if(self->seed_)seed=self->seed_();
#if FREEINK_DEVICE_X4CLASSIC
    else seed=esp_random();
#else
    else seed=uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()) ^ uint32_t(reinterpret_cast<uintptr_t>(self));
#endif
    lua_pushinteger(state,static_cast<lua_Integer>(seed));return 1;
  }
  if(operation==10){self->wantsTick_=true;return 0;}
  if(operation==9){
    const auto seconds=self->clock_?self->clock_():uint64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    lua_pushinteger(state,static_cast<lua_Integer>(seconds));return 1;
  }
  if(operation==6){self->exitRequested_=true;return 0;}
  if(operation==7 || operation==8){
    if(++self->storageOperations_>32)return luaL_error(state,"storage operation budget exceeded");
    size_t length=0;const auto* key=string(state,1,40,&length);
    if(!keyAllowed(key,length))return luaL_error(state,"invalid save key");
    if(operation==7){
      self->storageScratch_=self->load_?self->load_(std::string(key,length)):std::string();
      if(self->storageScratch_.size()>SaveLimit)return luaL_error(state,"save is too large");
      lua_pushlstring(state,self->storageScratch_.data(),self->storageScratch_.size());return 1;
    }
    size_t size=0;const auto* data=string(state,2,SaveLimit,&size);
    lua_pushboolean(state,self->save_ && self->save_(std::string(key,length),std::string(data,size)));return 1;
  }
  if(!self->drawing_)return luaL_error(state,"drawing is only allowed in render");
  if(self->pendingFrame_.size()>=1024)return luaL_error(state,"too many drawing commands");
  int x=0,y=0,w=0,h=0,x2=0,y2=0,r=0,width=1,font=2;
  bool filled=false,white=false;const char* text="";size_t textSize=0;
  const char* hints[4]={"","","",""};size_t hintSizes[4]{};
  switch(operation){
    case 0:
      x=integer(state,1,-4096,8192);y=integer(state,2,-4096,8192);text=string(state,3,1024,&textSize);
      font=lua_isnoneornil(state,4)?2:integer(state,4,1,5);white=boolean(state,5);break;
    case 1:
      x=integer(state,1,-4096,8192);y=integer(state,2,-4096,8192);w=integer(state,3,0,4096);h=integer(state,4,0,4096);
      filled=boolean(state,5);white=boolean(state,6);width=lua_isnoneornil(state,7)?1:integer(state,7,1,12);break;
    case 2:
      x=integer(state,1,-4096,8192);y=integer(state,2,-4096,8192);x2=integer(state,3,-4096,8192);y2=integer(state,4,-4096,8192);
      width=lua_isnoneornil(state,5)?1:integer(state,5,1,12);break;
    case 3:
      x=integer(state,1,-4096,8192);y=integer(state,2,-4096,8192);r=integer(state,3,0,1024);filled=boolean(state,4);white=boolean(state,5);
      width=lua_isnoneornil(state,6)?1:integer(state,6,1,12);break;
    case 4:text=string(state,1,1024,&textSize);break;
    case 5:for(int i=0;i<4;++i){hints[i]=string(state,i+1,128,&hintSizes[i]);textSize+=hintSizes[i];}break;
    case 11:
      x=integer(state,1,-4096,8192);y=integer(state,2,-4096,8192);w=h=integer(state,3,1,128);
      text=string(state,4,64,&textSize);white=boolean(state,5);
      if(textSize!=64)return luaL_error(state,"bitmap must contain 16 hexadecimal rows");
      for(size_t i=0;i<textSize;++i)if(!((text[i]>='0' && text[i]<='9') || (text[i]>='a' && text[i]<='f') || (text[i]>='A' && text[i]<='F')))return luaL_error(state,"invalid bitmap data");
      break;
    default:return luaL_error(state,"unknown drawing command");
  }
  if(self->drawBytes_+textSize>65536)return luaL_error(state,"drawing text budget exceeded");
  DrawCommand command;
  command.kind=operation==11?DrawCommand::Kind::Bitmap:static_cast<DrawCommand::Kind>(operation);command.x=x;command.y=y;command.w=w;command.h=h;
  command.x2=x2;command.y2=y2;command.r=r;command.width=width;command.font=font;command.filled=filled;command.white=white;
  if(operation==5){for(int i=0;i<4;++i)command.hints[i].assign(hints[i],hintSizes[i]);}
  else command.text.assign(text,textSize);
  self->drawBytes_+=textSize;self->pendingFrame_.push_back(std::move(command));return 0;
}
}

#endif
