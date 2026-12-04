#pragma once
#include <cstdint>
#include <string>
namespace paperio_apps {
inline uint32_t saveChecksum(const std::string& data){uint32_t value=2166136261u;for(unsigned char c:data)value=(value^c)*16777619u;return value;}
inline std::string packSave(const std::string& data){
  std::string out="PAS1";const auto hash=saveChecksum(data);
  for(unsigned i=0;i<4;++i)out+=char(hash>>(i*8));
  return out+data;
}
inline bool unpackSave(const std::string& stored,std::string& data){
  if(stored.size()<8 || stored.compare(0,4,"PAS1"))return false;
  uint32_t hash=0;for(unsigned i=0;i<4;++i)hash|=uint32_t(static_cast<unsigned char>(stored[4+i]))<<(i*8);
  const auto payload=stored.substr(8);if(saveChecksum(payload)!=hash)return false;
  data=payload;return true;
}
}
