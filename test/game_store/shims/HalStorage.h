#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace store_test {
inline std::map<std::string,std::vector<uint8_t>> files;
inline std::set<std::string> directories;
inline bool failWrite=false,failClose=false;
inline std::string failRenameOnceTo;
inline size_t readBytes=0;
inline uint64_t freeBytes=16*1024*1024;
inline void resetStorage(){files.clear();directories.clear();readBytes=0;failWrite=failClose=false;failRenameOnceTo.clear();freeBytes=16*1024*1024;}
inline bool isDirectory(const std::string& path){
 if(directories.count(path))return true;
 for(const auto& file:files)if(file.first.rfind(path+"/",0)==0)return true;
 return false;
}
}
class HalFile {
 std::string path_;size_t offset_=0,index_=0;bool open_=false,dir_=false;
 std::vector<std::string> children_;
 public:
 explicit operator bool()const{return open_;}
 void open(std::string path,bool write){path_=std::move(path);offset_=index_=0;open_=true;dir_=false;children_.clear();if(write)store_test::files[path_].clear();}
 void openDirectory(std::string path){open(std::move(path),false);dir_=true;std::set<std::string> children;
  const auto collect=[&](const std::string& name){if(name.rfind(path_+"/",0)!=0)return;const auto end=name.find('/',path_.size()+1);children.insert(name.substr(0,end));};
  for (const auto& f : store_test::files) collect(f.first);
  for (const auto& d : store_test::directories) collect(d);
  children_.assign(children.begin(),children.end());
 }
 bool isDirectory()const{return dir_;}
 void rewindDirectory(){index_=0;}
 HalFile openNextFile(){HalFile f;if(index_>=children_.size())return f;const auto path=children_[index_++];if(store_test::isDirectory(path))f.openDirectory(path);else f.open(path,false);return f;}
 void getName(char* output,size_t size)const{const auto name=path_.substr(path_.find_last_of('/')+1);if(size){std::strncpy(output,name.c_str(),size-1);output[size-1]=0;}}
 size_t size() const{return open_&&!dir_?store_test::files.at(path_).size():0;}
 int read(void* data,size_t n){if(!open_||dir_)return -1;const auto& b=store_test::files.at(path_);n=std::min(n,b.size()-offset_);if(n)std::memcpy(data,b.data()+offset_,n);offset_+=n;store_test::readBytes+=n;return int(n);}
 size_t write(const void* data,size_t n){if(!open_ || store_test::failWrite)return 0;auto& b=store_test::files.at(path_);const auto* p=static_cast<const uint8_t*>(data);b.insert(b.end(),p,p+n);offset_+=n;return n;}
 void flush(){}
 bool close(){open_=false;return !store_test::failClose;}
};
class HalStorage {
 public:
 static HalStorage& getInstance(){static HalStorage s;return s;}
 bool ensureDirectoryExists(const char* path){store_test::directories.insert(path);return true;}
 uint64_t sdFreeBytes(){return store_test::freeBytes;}
 bool exists(const char* p){return store_test::files.count(p)!=0||store_test::isDirectory(p);}
 bool remove(const char* p){return store_test::files.erase(p)!=0;}
 bool removeDir(const char* p){const std::string prefix=std::string(p)+"/";for(const auto& f:store_test::files)if(f.first.rfind(prefix,0)==0)return false;for(const auto& d:store_test::directories)if(d.rfind(prefix,0)==0)return false;store_test::directories.erase(p);return true;}
 bool rename(const char* from,const char* to){if(store_test::failRenameOnceTo==to){store_test::failRenameOnceTo.clear();return false;}if(!store_test::files.count(from) || exists(to))return false;auto n=store_test::files.extract(from);n.key()=to;store_test::files.insert(std::move(n));return true;}
 HalFile open(const char* path){HalFile f;if(store_test::isDirectory(path))f.openDirectory(path);else if(store_test::files.count(path))f.open(path,false);return f;}
 bool openFileForRead(const char*,const char* path,HalFile& file){if(!store_test::files.count(path))return false;file.open(path,false);return true;}
 bool openFileForRead(const char* mod,const std::string& path,HalFile& file){return openFileForRead(mod,path.c_str(),file);}
 bool openFileForWrite(const char*,const char* path,HalFile& file){file.open(path,true);return true;}
 bool openFileForWrite(const char* mod,const std::string& path,HalFile& file){return openFileForWrite(mod,path.c_str(),file);}
};
#define Storage HalStorage::getInstance()

// Arduino.h rewrites calls named word(...), including calls to local lambdas.
// Catch accidental collisions in the host build of the package reader.
#ifndef word
#define word(...) makeWord(__VA_ARGS__)
#endif
