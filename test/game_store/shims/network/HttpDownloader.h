#pragma once
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "activities/games/store/GameStoreModel.h"
namespace store_test {
struct Response {std::vector<uint8_t> bytes;size_t chunk=17;size_t failAfter=static_cast<size_t>(-1);};
inline std::map<std::string,Response> responses;
}
class HttpDownloader {
 public:
 using DataCallback=std::function<bool(const uint8_t*,size_t)>;
 struct VerifiedFetchStatus {int result=0,responseStatus=0,tlsError=0;};
 static bool fetchUrlVerified(const std::string& url,const DataCallback& sink,bool=false,const std::string& = "",const std::string& = "",VerifiedFetchStatus* status=nullptr){
   auto lookup=url;
   const auto prefix=std::string(game_store::CatalogUrl)+"?refresh=";
   if(url.rfind(prefix,0)==0 && !url.substr(prefix.size()).empty() &&
      url.find_first_not_of("0123456789",prefix.size())==std::string::npos)lookup=game_store::CatalogUrl;
   auto it=store_test::responses.find(lookup);
   if(it==store_test::responses.end()){if(status)*status={-1,0,0};return false;}
   if(status)*status={200,200,0};
   const auto& response=it->second;size_t at=0;
   while(at<response.bytes.size()){
     if(at>=response.failAfter){if(status)status->result=-1;return false;}
     const auto n=std::min(response.chunk,response.bytes.size()-at);
     if(!sink(response.bytes.data()+at,n)){if(status)status->result=-6;return false;}at+=n;
   }
   return true;
 }
};
