#pragma once
#include <map>
#include <string>
#include <cstdint>
namespace prefs_test {inline std::map<std::string,uint8_t> values;inline bool fail=false;}
class Preferences {
 std::string name;
 public:
 bool begin(const char* ns,bool=false){name=ns;return !prefs_test::fail;}
 bool isKey(const char* key)const{return prefs_test::values.count(name+"/"+key)!=0;}
 bool remove(const char* key){return !prefs_test::fail && prefs_test::values.erase(name+"/"+key)!=0;}
 void end(){name.clear();}
};
