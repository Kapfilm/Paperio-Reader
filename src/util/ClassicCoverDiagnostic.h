#pragma once
#include <Epub.h>
#include <HalStorage.h>
#include "RecentBooksStore.h"
// Invoked only by the development firmware's USB diagnostic command. It checks
// the user's regression book without changing reading progress or annotations.
inline std::string checkClassicRegressionCover() {
  for(const auto& book:RECENT_BOOKS.getBooks()) {
    const auto name=book.title+" "+book.path;
    if(name.find("Конклав")==std::string::npos && name.find("конклав")==std::string::npos &&
       name.find("Conclave")==std::string::npos && name.find("conclave")==std::string::npos)continue;
    Epub epub(book.path,"/.crosspoint");
    if(!epub.loadForCover())return "COVER_CHECK:LOAD_FAILED";
    const auto href=epub.getCoverItemHref();
    const bool extracted=epub.ensureCoverImageCached();
    FsFile cached;
    size_t cachedBytes=0;
    if(Storage.openFileForRead("COVER",epub.getCoverImageCachePath(),cached)){cachedBytes=cached.size();cached.close();}
    const auto thumb = extracted ? epub.generateThumbBmp(200,300,true,false) : ThumbResult::StructurallyAbsent;
    return std::string("COVER_CHECK:")+(extracted && thumb==ThumbResult::Ok ? "OK" : "MISSING")+
           " bytes="+std::to_string(cachedBytes)+" thumb="+std::to_string(static_cast<int>(thumb))+" href="+href;
  }
  return "COVER_CHECK:NOT_IN_RECENT_BOOKS";
}
