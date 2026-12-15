#pragma once
#include <algorithm>
#include <optional>
#include <memory>
#include <new>

namespace reader_chapter {
// Page coordinates stay physical in bookmarks/progress; only reader chrome uses
// this logical concatenation. Unknown pieces never masquerade as whole chapters.
class Pagination {
 public:
  struct Part { int start=-1, end=-1; bool exact=false, blocked=false; };
  struct Display { int page=0, total=0; };
 private:
  int first_=0;
  size_t count_=0;
  std::unique_ptr<Part[]> parts_;
 public:
  void reset(int first,int end) {
    first_=first;count_=std::max(0,end-first);
    parts_.reset(count_?new(std::nothrow) Part[count_]:nullptr);
    if(!parts_)count_=0;
  }
  bool contains(int spine) const { return spine>=first_ && spine-first_<int(count_); }
  const Part* part(int spine) const { return contains(spine)?&parts_[spine-first_]:nullptr; }
  void record(int spine,std::optional<int> start,std::optional<int> end,bool complete) {
    if(!contains(spine))return;
    auto& p=parts_[spine-first_];
    p.start=start.value_or(-1);p.end=end.value_or(-1);
    p.exact=complete && p.start>=0 && p.end>=p.start;
  }
  void block(int spine) { if(contains(spine))parts_[spine-first_].blocked=true; }
  int pending(int current) const {
    for(size_t i=0;i<count_;++i)
      if(first_+int(i)!=current && !parts_[i].exact && !parts_[i].blocked)return first_+int(i);
    return -1;
  }
  Display display(int spine,int physicalPage) const {
    Display result;
    if(!contains(spine))return result;
    int prefix=0,total=0;bool prefixKnown=true,allKnown=true;
    for(size_t i=0;i<count_;++i){
      const auto& p=parts_[i];const int at=first_+int(i);
      if(at<spine){if(p.exact)prefix+=p.end-p.start;else prefixKnown=false;}
      if(p.exact)total+=p.end-p.start;else allKnown=false;
    }
    const auto& here=parts_[spine-first_];
    if(prefixKnown && here.start>=0 && physicalPage>=here.start)
      result.page=prefix+physicalPage-here.start+1;
    if(allKnown && total>0){result.total=total;result.page=std::clamp(result.page,1,total);}
    return result;
  }
};
// Shared with the real EPUB-pipeline regression harness. Only cached/emitted
// anchors are accepted, so early reading never needs a synchronous full build.
template<class Chapter,class Section>
void recordSection(Pagination& pages,const Chapter& b,int spine,const Section& value) {
  if(!pages.contains(spine))return;
  if(const auto* part=pages.part(spine);part && part->exact)return;
  std::optional<int> start=0,end;
  if(!value.hasActiveBuild())end=value.pageCount;
  if(spine==b.startSpine && !b.startAnchor.empty()){
    const auto at=value.getKnownPageForAnchor(b.startAnchor);
    start=at?std::optional<int>(*at):std::nullopt;
  }
  bool bounded=false;
  if(spine==b.endSpine && !b.endAnchor.empty()){
    const auto at=value.getKnownPageForAnchor(b.endAnchor);
    end=at?std::optional<int>(*at):std::nullopt;bounded=bool(at);
  }
  // A malformed next TOC link must not conceal a later real boundary in this
  // same file. A file-end fallback would be unsafe for multi-file chapters.
  if(!value.hasActiveBuild() && spine==b.startSpine && spine==b.endSpine && (!start || !end)){
    const auto range=value.getPageRangeForTocIndex(b.tocIndex);
    if(range && range->endPage<value.pageCount){start=range->startPage;end=range->endPage;bounded=true;}
  }
  const bool complete=(!value.hasActiveBuild() || bounded) && !value.isTruncatedCache() &&
                      !value.isCssLowHeapDegraded();
  pages.record(spine,start,end,complete);
}
}
