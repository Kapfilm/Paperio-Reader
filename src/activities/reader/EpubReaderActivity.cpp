#include "ReaderStatusBarSettings.h"
#include "util/SectionHeading.h"
#include "ReaderBuildBuffer.h"
#include "ReaderIdleRefreshPolicy.h"
#ifndef DEBUG_MEMORY_CONSUMPTION
#define DEBUG_MEMORY_CONSUMPTION 0
#endif

// When 1, draws a small overlay in the status bar showing background-work progress:
//   A<.|x>  next-page pre-render: '.' running/scheduled, 'x' ready
//   B<nn%>  next-section background build percent (omitted when inactive)
// and dumps A/B run+complete counters to serial every ~5s. Diagnostic aid for the
// Background A/B work; compiled out (zero cost) when 0.
#ifndef DEBUG_BACKGROUND_WORK
#define DEBUG_BACKGROUND_WORK 0
#endif

#include "EpubReaderActivity.h"

#include <CooperativeAbort.h>
#include <Epub/FootnotePreviews.h>
#include <Epub/Page.h>
#include <Epub/blocks/TextBlock.h>
#include <Fb2.h>
#include <Fb2StateMigration.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <esp_heap_caps.h>
#include <esp_system.h>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include "ClipSelectionActivity.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DictionaryDefinitionActivity.h"
#include "EpubReaderChapterSelectionActivity.h"
#include "EpubReaderClippingsActivity.h"
#include "EpubReaderFootnotesActivity.h"
#include "EpubReaderPercentSelectionActivity.h"
#include "EpubReaderPrintedPageInputActivity.h"
#include "FinishedBookActivity.h"
#include "FootnoteMenuActivity.h"
#include "GlobalBookmarkIndex.h"
#include "KOReaderCredentialStore.h"
#include "KOReaderDocumentId.h"
#include "MappedInputManager.h"
#include "QrDisplayActivity.h"
#include "QuickOverridesActivity.h"
#include "ReaderActivity.h"
#include "ReaderUtils.h"
#include "ReadingProfilesActivity.h"
#include "ReadingSessionTracker.h"
#include "RecentBooksStore.h"
#include "SdCardFontGlobals.h"
#include "SilentRestart.h"
#include "StarredPagesActivity.h"
#include "WordRef.h"
#include "activities/home/BookInfoActivity.h"
#include "activities/settings/DictionarySelectionActivity.h"
#include "activities/settings/ReadingStatsBookDetailActivity.h"
#include "activities/settings/SettingsSubmenuActivity.h"
#include "clippings/ClippingsManager.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ReaderFontSizeOptions.h"
#include "util/ScreenshotUtil.h"

// Defined further down (near the other font helpers); declared here because
// buildRenderParams() above it needs the ladder.
static FontSizeLadder buildReaderFontSizeLadder(int bodyFontId);

namespace {
constexpr uint8_t PROGRESS_TEXT_ANCHOR_MARKER = 0xA1;
constexpr size_t PROGRESS_BASE_SIZE = 11;

std::array<int, 21> readerStatusBarSnapshot() {
  return {reader_status_bar::effective().statusBarFontSize, reader_status_bar::effective().statusBarItemsPosition,
          reader_status_bar::effective().statusBarChapterPageCount, reader_status_bar::effective().statusBarChapterPageCountPosition,
          reader_status_bar::effective().statusBarBookProgressPercentage, reader_status_bar::effective().statusBarBookProgressPercentagePosition,
          reader_status_bar::effective().statusBarTitle, reader_status_bar::effective().statusBarTitlePosition,
          reader_status_bar::effective().statusBarBattery, reader_status_bar::effective().statusBarBatteryPosition,
          reader_status_bar::effective().statusBarClock, reader_status_bar::effective().statusBarClockPosition,
          reader_status_bar::effective().statusBarBookTitle, reader_status_bar::effective().statusBarBookTitlePosition,
          reader_status_bar::effective().statusBarSectionTitle, reader_status_bar::effective().statusBarSectionTitlePosition,
          reader_status_bar::effective().statusBarUpperProgressBar, reader_status_bar::effective().statusBarUpperProgressBarThickness,
          reader_status_bar::effective().statusBarLowerProgressBar, reader_status_bar::effective().statusBarLowerProgressBarThickness,
          SETTINGS.useClock};
}

std::string bookmarkPageText(const Page& page, size_t limit = std::string::npos) {
  std::string text;
  for (const auto& element : page.elements) {
    if (element->getTag() != TAG_PageLine) continue;
    const auto& line = static_cast<const PageLine&>(*element);
    if (!line.getBlock()) continue;
    const auto& block = *line.getBlock();
    for (uint16_t i = 0; i < block.wordCount(); ++i) {
      for (const unsigned char c : std::string_view(block.wordText(i))) {
        if (c > ' ' && c != '-') {
          if (text.size() == limit) return text;
          text.push_back(static_cast<char>(c));
        }
      }
    }
  }
  return text;
}

std::string capturePageTextAnchor(Section& section, int page) {
  if (page < 0 || page >= section.pageCount || section.hasActiveBuild()) return {};
  const int previousPage = section.currentPage;
  section.currentPage = page;
  const auto content = section.loadPageFromSectionFile();
  section.currentPage = previousPage;
  if (!content) return {};
  auto text = bookmarkPageText(*content, BookmarkStore::MAX_TEXT_ANCHOR_LENGTH + 1);
  size_t length = std::min<size_t>(text.size(), BookmarkStore::MAX_TEXT_ANCHOR_LENGTH);
  while (length < text.size() && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) --length;
  text.resize(length);
  return text;
}

struct TextAnchorMatch {
  std::string_view text;
  int fallbackPage;
  size_t bookmarkIndex = 0;
  std::optional<uint16_t> page = std::nullopt;
};

void findTextAnchorPages(Section& section, std::span<TextAnchorMatch> matches) {
  const int previousPage = section.currentPage;
  const auto loadText = [&section](int page) -> std::optional<std::string> {
    section.currentPage = page;
    const auto content = section.loadPageFromSectionFile();
    if (!content) return std::nullopt;
    return bookmarkPageText(*content);
  };

  // On an unchanged layout most marks still match their recorded page. Sort so
  // multiple bookmarks on the same page share one read.
  std::sort(matches.begin(), matches.end(),
            [](const TextAnchorMatch& a, const TextAnchorMatch& b) { return a.fallbackPage < b.fallbackPage; });
  size_t unresolved = matches.size();
  int loadedPage = -1;
  std::optional<std::string> loadedText;
  for (auto& match : matches) {
    if (match.fallbackPage < 0 || match.fallbackPage >= section.pageCount) continue;
    if (loadedPage != match.fallbackPage) {
      loadedPage = match.fallbackPage;
      loadedText.reset();
      loadedText = loadText(loadedPage);
    }
    if (loadedText && loadedText->find(match.text) != std::string::npos) {
      match.page = static_cast<uint16_t>(loadedPage);
      --unresolved;
    }
  }
  loadedText.reset();

  // One chapter pass serves all unmatched queries in this batch. Keep the
  // page number for every byte of the suffix so anchors can span several
  // short pages. A failed page read breaks the stream, an empty page does not.
  constexpr size_t maxTailLength = BookmarkStore::MAX_TEXT_ANCHOR_LENGTH - 1;
  std::array<uint16_t, maxTailLength> tailPages;
  std::string tail;
  for (uint16_t page = 0; unresolved && page < section.pageCount; ++page) {
    auto text = loadText(page);
    if (!text) {
      tail.clear();
      continue;
    }
    if (text->empty()) continue;
    const size_t previousLength = tail.size();
    text->insert(0, tail);
    for (auto& match : matches) {
      if (match.page == match.fallbackPage) continue;
      // Matches ending entirely in the retained suffix were already visited.
      const size_t start = previousLength >= match.text.size() ? previousLength - match.text.size() + 1 : 0;
      for (auto at = text->find(match.text, start); at != std::string::npos; at = text->find(match.text, at + 1)) {
        const uint16_t found = at < previousLength ? tailPages[at] : page;
        if (!match.page || std::abs(found - match.fallbackPage) < std::abs(*match.page - match.fallbackPage)) {
          match.page = found;
        }
        if (match.page == match.fallbackPage) {
          --unresolved;
          break;
        }
      }
    }
    const size_t tailStart = text->size() > maxTailLength ? text->size() - maxTailLength : 0;
    tail.assign(*text, tailStart, std::string::npos);
    const size_t retained = tailStart < previousLength ? previousLength - tailStart : 0;
    if (tailStart && retained) {
      std::move(tailPages.begin() + tailStart, tailPages.begin() + previousLength, tailPages.begin());
    }
    std::fill(tailPages.begin() + retained, tailPages.begin() + tail.size(), page);
  }
  section.currentPage = previousPage;
}

std::optional<uint16_t> findTextAnchorPage(Section& section, const std::string& anchor, int fallback) {
  if (anchor.empty() || anchor.size() > BookmarkStore::MAX_TEXT_ANCHOR_LENGTH || section.hasActiveBuild()) {
    return std::nullopt;
  }
  TextAnchorMatch match{anchor, fallback};
  findTextAnchorPages(section, {&match, 1});
  return match.page;
}
// pagesPerRefresh now comes from SETTINGS.getRefreshFrequency()

std::string sourceBookPath(const Epub& epub) { return Fb2::resolveOriginalPath(epub.getPath()); }

// Human-readable effective refresh mode for the page-summary diagnostic log.
const char* refreshModeName(HalDisplay::RefreshMode mode) {
  switch (mode) {
    case HalDisplay::FULL_REFRESH:
      return "full";
    case HalDisplay::HALF_REFRESH:
      return "half";
    case HalDisplay::FAST_REFRESH:
      return "fast";
    default:
      return "?";
  }
}

// Parse a printed-page label as a non-negative integer. Returns nullopt for empty strings,
// strings with non-digit characters (e.g. roman "iv"), and overflow. Used both to gate the
// "go to printed page" menu item and to compute min/max for the numeric input.
std::optional<int> parsePrintedPageLabel(const std::string& label) {
  if (label.empty()) return std::nullopt;
  int value = 0;
  for (char c : label) {
    if (c < '0' || c > '9') return std::nullopt;
    value = value * 10 + (c - '0');
    if (value > 999999) return std::nullopt;  // sanity
  }
  return value;
}
// pages per minute, first item is 1 to prevent division by zero if accessed
constexpr int PAGE_TURN_LABELS[] = {1, 1, 3, 6, 12};

// Pre-render of the next page within the current chapter only runs when heap is healthy.
// 44 KB, derived from what the pass actually consumes rather than from what happens to be
// free — this floor was set the other way twice and was wrong both times:
//   2026-06-11 (X3): 64 KB silently disabled Background A whenever steady free dipped to
//     ~65 KB (e.g. right after a cache rebuild), which also starved Background B behind it.
//     Lowered to 56 KB.
//   2026-08-02 (X3): the scaled-glyph mask cache (~4.75 KB, see GfxRenderer) moved steady
//     free down ~5 KB, so even the post-AA peak (~54.9 KB) fell under 56 KB and A stopped
//     running for entire sessions — silently, which is why the skips below now log.
// Measured 2026-08-02 (X3, prerender_begin/after_load/end snapshots, 4 consecutive pages):
//   Page::deserialize      10504-10636 B  (the dominant cost, and the only one that had
//                                          never been measured)
//   prewarm buffers        -448..+1872 B  (net ~neutral: replaces the previous page's)
//   deepest transient      peakTemp, up to 8467 B on this font, inside prewarm decompress
//   => ~23 KB of headroom below the entry point, nothing retained afterwards (the Page dies
//      with the pass; only framebuffer pixels survive).
// 44 KB therefore troughs at ~21 KB worst case, above the ~16 KB the sliced section build
// reserves, and leaves X3 (which enters at 53-55 KB) ~10 KB of margin instead of ~2. The
// transient is also held under RenderLock, so no other reader work can allocate into the dip.
constexpr uint32_t PRE_RENDER_MIN_FREE_HEAP_BYTES = 44 * 1024;
// Idle image warming deliberately keeps both display buffers resident. Start
// only with enough total and contiguous headroom for a single streaming decoder;
// a miss merely leaves the normal foreground image path unchanged.
constexpr uint32_t BG_IMAGE_WARM_MIN_FREE_HEAP_BYTES = 64 * 1024;
constexpr uint32_t BG_IMAGE_WARM_MIN_CONTIG_HEAP_BYTES = 28 * 1024;

// Background B (next-section pre-build) heap gates. Unlike the foreground indexing path,
// B runs with the secondary framebuffer live (~52 KB less headroom). Refuse rather than
// risk OOM — the foreground blocking path remains the fallback. Overridable for tuning.
//
// The sliced build runs in two phases with disjoint peaks (see Section::runBuildParse):
//   extract — holds the inflate ring (sized to the entry, ≤32 KB) + ~2 KB scratch, but
//             no layout working set yet;
//   parse   — holds the parser's layout working set (~20 KB), with no ZIP state.
// Floors derived from measured X3 numbers (2026-06-11 serial logs): setup ≈ 12 KB (CSS
// index + visitor), observed safe min-free ≈ 15 KB → ~16 KB reserve.
// Required free heap = max(BG_BUILD_PARSE_MIN_FREE, BG_BUILD_EXTRACT_BASE + ring).
#ifndef BG_BUILD_PARSE_MIN_FREE_HEAP_BYTES
#define BG_BUILD_PARSE_MIN_FREE_HEAP_BYTES (48 * 1024)  // setup + working set + reserve
#endif
#ifndef BG_BUILD_EXTRACT_BASE_HEAP_BYTES
#define BG_BUILD_EXTRACT_BASE_HEAP_BYTES (30 * 1024)  // setup + scratch + reserve (ring added per target)
#endif
#ifndef BG_BUILD_MIN_CONTIG_HEAP_BYTES
#define BG_BUILD_MIN_CONTIG_HEAP_BYTES (24 * 1024)  // parse-phase floor; raised to ring+8 KB while extracting
#endif
// Extra free-heap floor for a CSS section built with the secondary buffer RESIDENT (which B
// always is — it can't release while displaying). The runtime CSS resolver self-protects below
// ~40 KB free (MIN_FREE_HEAP_FOR_CSS) by skipping disk lookups, producing a css-degraded cache
// the foreground must rebuild — so B grinds for seconds then discards. The parse working set
// peaks at ~25-28 KB, so B must start a CSS build with ≥ ~68 KB free to stay above the resolver
// floor mid-parse. Below this, B refuses (stays in WaitHeap) and lets Background-C build the
// section released — with ~120 KB free — when the reader navigates into it. (X3 docs note CSS
// builds are "impossible" resident below ~68 KB free; this is that line, with a small margin.)
#ifndef BG_BUILD_CSS_MIN_FREE_HEAP_BYTES
#define BG_BUILD_CSS_MIN_FREE_HEAP_BYTES (72 * 1024)
#endif
// Floors for the BORROWED-buffer B build (beginBackgroundBorrow). The gates above size a build
// that allocates from the heap; a borrowed build does not — its parse working set, inflate ring
// and CSS index all bump-allocate inside the lent ~48 KB region (see Section::runBuildParse's
// sharedZipScope and runBuildSetup's setIndexArena/setLeanResolve). What still comes from the
// heap is the small fixed setup (parser object, file handles, std::string paths) plus whatever
// the CSS resolver needs above the LEAN floor it drops to in arena mode. These floors cover that
// remainder with reserve, and are reachable from the ~57 KB reading steady state — which the
// heap-backed floors above are not, on either device.
#ifndef BG_BUILD_BORROW_MIN_FREE_HEAP_BYTES
#define BG_BUILD_BORROW_MIN_FREE_HEAP_BYTES (40 * 1024)
#endif
#ifndef BG_BUILD_BORROW_MIN_CONTIG_HEAP_BYTES
#define BG_BUILD_BORROW_MIN_CONTIG_HEAP_BYTES (12 * 1024)
#endif
// Quiet period after the last page turn before B may take the buffer. B's borrow costs a page's
// AA if the reader turns during it, and the whole slice budget is wasted work when preempted —
// so only start once the reader has settled into a page. Below this the reader is flipping
// (skimming, or holding the button), which is exactly when B should stay out of the way.
#ifndef BG_BUILD_BORROW_QUIET_MS
#define BG_BUILD_BORROW_QUIET_MS 4000UL
#endif
// See backgroundPreemptCount_: give up on a target after this many preempted attempts. Two is
// deliberate — attempt 1 banks the inflated XHTML in the book-keyed HTML cache (kept on abort,
// see Section::abortSectionBuild), so attempt 2 skips inflation and is the one that gets a fair
// shot at the parse. A third would just repeat attempt 2's losing race.
#ifndef BG_BUILD_MAX_PREEMPTIONS
#define BG_BUILD_MAX_PREEMPTIONS 2
#endif
// Per-slice time budget for a Background-B parse step. Conservative start (handoff plan
// suggests 30–50 ms); tune from the DEBUG_BACKGROUND_WORK serial counters.
constexpr uint32_t BG_BUILD_BUDGET_MS = 40;

// Background-B keeps a page-budgeted window of layout ready ahead of the reading position rather
// than a fixed number of sections: it pre-builds whole subsequent spines until roughly this many
// pages of runway exist (counting the current section's unread tail plus the subsequent sections
// built so far), then idles until the reader advances and the window re-anchors. A page budget
// spans spine boundaries naturally — front matter of many tiny one-page spines gets several built,
// while one big chapter already covers the budget on its own. Bounds continuous CPU/SD cost on a
// battery e-reader (vs. indexing the whole book up front).
//
// Adapted from crosspoint-reader's BUILD_WINDOW_AHEAD (PR #2452 by GitHub user itsthisjustin,
// "Lazy incremental EPUB section indexing"); here the window is a page budget that spans spines
// rather than a per-section count.
#ifndef BG_BUILD_LOOKAHEAD_PAGES
#define BG_BUILD_LOOKAHEAD_PAGES 50
#endif

// Foreground in-place section build (the "keep the secondary buffer" path). When heap is
// ample we build the new section WITHOUT releasing the secondary framebuffer, so the chapter's
// first page keeps a valid fast-refresh baseline and avoids the baseline-resetting half-
// refresh. Conservative floors: the foreground build runs at page-turn time with the secondary
// buffer (and possibly a pre-rendered page) resident, so pin above Background-B's idle gate.
// Failure is recoverable — the build retries with the buffer released — so these gate "try in
// place" rather than guaranteeing success; tune from the "Index start mem" serial logs.
#ifndef IN_PLACE_BUILD_MIN_FREE_HEAP_BYTES
#define IN_PLACE_BUILD_MIN_FREE_HEAP_BYTES (60 * 1024)
#endif
#ifndef IN_PLACE_BUILD_MIN_CONTIG_HEAP_BYTES
#define IN_PLACE_BUILD_MIN_CONTIG_HEAP_BYTES (28 * 1024)
#endif
// Extraction and parsing are separate peaks: the inflate ring is released
// before layout parsing starts. Keep the extraction base separate so the
// admission gate can take the maximum instead of adding unrelated peaks.
#ifndef IN_PLACE_BUILD_EXTRACT_BASE_HEAP_BYTES
#define IN_PLACE_BUILD_EXTRACT_BASE_HEAP_BYTES (30 * 1024)
#endif
// CSS books need more margin to build in place: the parse resolves embedded styles, which
// self-degrade below the runtime CSS-resolve floor (CSS_MIN_FREE_HEAP_FOR_CSS ≈ 40 KB). Since
// every build is now two-phase (the inflate ring is released BEFORE the CSS-resolving parse),
// the resolve runs with the ring gone, so a higher free floor keeps it clear of 40 KB; contig is
// pinned at the inflate-ring size (≤32 KB) for the extraction phase. A miss is still caught by
// isCssLowHeapDegraded() and rebuilt with the buffer released.
#ifndef IN_PLACE_BUILD_CSS_MIN_FREE_HEAP_BYTES
#define IN_PLACE_BUILD_CSS_MIN_FREE_HEAP_BYTES (66 * 1024)
#endif
#ifndef IN_PLACE_BUILD_CSS_MIN_CONTIG_HEAP_BYTES
#define IN_PLACE_BUILD_CSS_MIN_CONTIG_HEAP_BYTES (32 * 1024)
#endif
// Proactive low-heap guard for a resident (AA-buffer-kept) Background-C build. The in-place start
// floors can't bound the parse's transient working set, which can ride free heap well down on a
// big chapter (a 123 KB CSS section was observed dipping to ~24 KB). If the between-slice baseline
// falls below these, abandon the resident build and rebuild on the released path (frees the
// ~48 KB buffer) before an allocation fails. Pinned below typical mid-build baselines so a build
// that is coping is not aborted, but above the ~13-15 KB zone where heap-pressure faults appear.
#ifndef RESIDENT_BUILD_ABORT_FREE_HEAP_BYTES
#define RESIDENT_BUILD_ABORT_FREE_HEAP_BYTES (30 * 1024)
#endif
#ifndef RESIDENT_BUILD_ABORT_CONTIG_HEAP_BYTES
#define RESIDENT_BUILD_ABORT_CONTIG_HEAP_BYTES (16 * 1024)
#endif

constexpr uint16_t FOOTNOTE_PREVIEW_MAX_PAGES = 3;

#ifdef ENABLE_BOOT_HEAP_DIAGNOSTICS
// Temporary corruption tripwire: walks the entire heap and names the checkpoint that
// sees damage. DANGEROUS on this platform: the ESP32-C3 startup-stack heap region
// ([SOC_ROM_STACK_START - SOC_ROM_STACK_SIZE, SOC_ROM_STACK_START)) carries trampled
// TLSF metadata from boot, and tlsf_check chasing its garbage pointers crashes the
// walker (observed: Load access fault inside block_is_free on X4, decoded via
// addr2line). Only enable for dedicated diagnostics sessions, never in normal builds —
// gated on the same flag as the BootHeapProbe static-init probes.
void checkHeapIntegrity(const char* checkpoint) {
  static bool corruptSeen = false;
  if (heap_caps_check_integrity_all(true)) {
    return;
  }
  LOG_ERR("ERS", "HEAP CORRUPT at checkpoint: %s%s", checkpoint, corruptSeen ? " (repeat)" : " <-- FIRST");
  corruptSeen = true;
}
#else
inline void checkHeapIntegrity(const char*) {}
#endif

#if DEBUG_MEMORY_CONSUMPTION
void logReaderMemSnapshot(const char* stage) {
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  LOG_DBG("ERS", "Reader mem[%s]: free=%lu contig=%lu", stage, freeHeap, contigHeap);
}
#else
inline void logReaderMemSnapshot(const char*) {}
#endif

// Computes the [0..100] EPUB progress percent. Returns 0 when pageCount is unknown (sync/bookmark
// pre-render writes), in which case the next saveProgress() will overwrite progress.bin with the
// real value before the user can leave the reader.
uint8_t epubProgressPercentByte(const Epub& epub, const int spineIndex, const int currentPage, const int pageCount) {
  if (pageCount <= 0) {
    return 0;
  }
  const float chapterProgress = static_cast<float>(currentPage) / static_cast<float>(pageCount);
  return ReaderUtils::fractionProgressPercentByte(epub.calculateProgress(spineIndex, chapterProgress));
}

// EPUB pagination is built one spine item (usually one chapter) at a time, so the
// exact page count of untouched chapters is not available without laying out the
// whole book up front. Estimate the book-wide count from the current chapter's
// actual rendered page density. This keeps the home-screen counter consistent with
// the selected font, margins and line spacing while avoiding a costly full-book pass.
bool epubBookPageEstimate(const Epub& epub, const int spineIndex, const int currentPage, const int pageCount,
                          int& bookCurrentPage, int& bookTotalPages) {
  bookCurrentPage = 0;
  bookTotalPages = 0;
  if (pageCount <= 0 || currentPage < 0) return false;

  size_t spineSize = 0;
  const size_t bookSize = epub.getBookSize();
  if (bookSize == 0 || !epub.getSpineItemInflatedSize(spineIndex, &spineSize) || spineSize == 0) return false;

  const uint64_t estimated =
      (static_cast<uint64_t>(bookSize) * static_cast<uint64_t>(pageCount) + spineSize / 2) / spineSize;
  if (estimated == 0 || estimated > UINT16_MAX) return false;

  const float chapterProgress = std::min(1.0f, static_cast<float>(currentPage + 1) / static_cast<float>(pageCount));
  const float bookProgress = epub.calculateProgress(spineIndex, chapterProgress);
  bookTotalPages = static_cast<int>(estimated);
  bookCurrentPage = std::clamp(static_cast<int>(bookProgress * bookTotalPages + 0.5f), 1, bookTotalPages);
  return true;
}

int clampPercent(int percent) {
  if (percent < 0) {
    return 0;
  }
  if (percent > 100) {
    return 100;
  }
  return percent;
}

int getImageOnlyPageYOffset(const Page& page, const int viewportHeight) {
  if (viewportHeight <= 0 || page.elements.empty()) {
    return 0;
  }

  const bool imageOnlyPage = std::all_of(
      page.elements.begin(), page.elements.end(),
      [](const std::shared_ptr<PageElement>& element) { return element && element->getTag() == TAG_PageImage; });
  if (!imageOnlyPage) {
    return 0;
  }

  int16_t imgX, imgY, imgW, imgH;
  if (!page.getImageBoundingBox(imgX, imgY, imgW, imgH) || imgH >= viewportHeight) {
    return 0;
  }

  const int centeredTop = (viewportHeight - imgH) / 2;
  return std::max(0, centeredTop - static_cast<int>(imgY));
}

}  // namespace

void EpubReaderActivity::onEnter() {
  Activity::onEnter();
  logReaderMemSnapshot("onEnter_begin");
  // Bisect anchor: corruption already present HERE means the writer ran before the
  // reader (Home sidecar JPEG conversion / thumb generation are prime suspects — see
  // the long-standing "heap may be corrupt after image decode failures" note below).
  checkHeapIntegrity("reader_onEnter");
  secondaryBufferDegraded_ = !renderer.hasSecondaryBuffer();
  if (secondaryBufferDegraded_ && !renderer.isX3()) {
    renderer.setSingleBufferFastDiff(true);
  }
  // Cold open: arm the dramatic-transition HALF for the first section entry only (cleared by any
  // non-incremental entry in buildSection). Also clear any stale post-popup HALF left armed if the
  // previous reader session was abandoned mid-build.
  coldOpenHalfRefreshArmed_ = true;
  forceHalfRefreshAfterPopup_ = false;
  // Start the refresh cadence at the configured frequency so the first page uses a fast
  // differential. RED RAM is valid: the previous activity's last displayBuffer() called
  // syncRedRamFromFrameBuffer(). If the previous activity set a HALF_REFRESH override via
  // enforceExitFullRefresh(), consumeRefreshOverride() will honour it on the first display call.
  pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();

  // Drop any input events that arrived from the activity that launched us (e.g. a wake-up power
  // button hold) before they reach the page-turn handling — see ReaderUtils::InputDrainGuard.
  inputDrainGuard.arm();

  if (!epub) {
    return;
  }

  // Configure screen orientation based on settings
  // NOTE: This affects layout math and must be applied before any render calls.
  {
    RenderLock lock(*this);
    ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
  }
  logReaderMemSnapshot("onEnter_after_orientation");

  epub->setupCacheDir();
  logReaderMemSnapshot("onEnter_after_setupCacheDir");

  if (getEffectiveImageRendering() != CrossPointSettings::IMAGES_SUPPRESS) {
    // Just loads images.bin (or starts an empty cache) — no whole-ZIP scan. Image
    // dimensions are resolved + cached lazily as section indexing first hits each image.
    epub->loadImageManifest();
    logReaderMemSnapshot("onEnter_after_image_manifest");
  }

  // Never apply v29 virtual-spine coordinates to the native-chapter package.
  // The converter archived the whole old cache and recovered only the source
  // chapter. Annotations retain their originals in that archive, not false
  // page/word coordinates in the new layout.
  if (Fb2StateMigration::needsReaderMigration(epub->getCachePath())) {
    const std::string source = sourceBookPath(*epub);
    if (!ClippingStore::archiveForBook(source, Fb2StateMigration::backupPath(epub->getCachePath()))) {
      fb2MigrationFailed = true;
      requestUpdate();
      return;
    }
    GLOBAL_BOOKMARKS.removeBySourcePath(source);
    if (APP_STATE.pendingBookmarkJump.bookPath == source) APP_STATE.pendingBookmarkJump.clear();
    if (APP_STATE.koReaderSyncSession.epubPath == epub->getPath()) APP_STATE.koReaderSyncSession.clear();
    APP_STATE.saveToFile();
    if (!Fb2StateMigration::markReaderMigrated(epub->getCachePath())) {
      fb2MigrationFailed = true;
      requestUpdate();
      return;
    }
  }
  fb2MigrationNotice = Fb2StateMigration::needsNotice(epub->getCachePath());

  // Load the persistent baseline (progress.bin) first. Pending session state
  // (sync result, bookmark jump) is then overlaid on top — this is the only order
  // that lets a Kind::Paragraph / Kind::ListItem navTarget set by applyPendingSyncSession
  // survive into render(). The previous order (apply then load) clobbered the LUT
  // target with Kind::Page from progress.bin, which is why XPath-precision sync
  // silently degraded to the rough page estimate.
  FsFile f;
  bool hadSavedProgress = false;
  if (Storage.openFileForRead("ERS", epub->getCachePath() + "/progress.bin", f)) {
    uint8_t data[6];
    int dataSize = f.read(data, 6);
    if (dataSize == 4 || dataSize == 6) {
      currentSpineIndex = data[0] + (data[1] << 8);
      navTarget = NavigationTarget::makePage(data[2] + (data[3] << 8));
      navTarget.cachedSpineIdx = currentSpineIndex;
      hadSavedProgress = true;
      LOG_DBG("ERS", "Loaded cache: %d, %d", currentSpineIndex, navTarget.page);
    }
    if (dataSize == 6) {
      navTarget.cachedPageCount = data[4] + (data[5] << 8);
      uint8_t header[2];
      if (f.size() > PROGRESS_BASE_SIZE && f.seek(PROGRESS_BASE_SIZE) &&
          f.read(header, sizeof(header)) == sizeof(header) && header[0] == PROGRESS_TEXT_ANCHOR_MARKER &&
          header[1] > 0 && header[1] <= BookmarkStore::MAX_TEXT_ANCHOR_LENGTH) {
        std::string text(header[1], '\0');
        if (f.read(reinterpret_cast<uint8_t*>(text.data()), text.size()) == static_cast<int>(text.size())) {
          const int pageCount = navTarget.cachedPageCount;
          navTarget = NavigationTarget::makeTextAnchor(std::move(text), navTarget.page);
          navTarget.cachedPageCount = pageCount;
          navTarget.cachedSpineIdx = currentSpineIndex;
        }
      }
    }
    f.close();
  }
  indexingPolicy_.begin(hadSavedProgress);
  if (currentSpineIndex < 0 || currentSpineIndex >= epub->getSpineItemsCount()) {
    LOG_ERR("ERS", "Invalid saved spine index %d (valid 0..%d), resetting to start", currentSpineIndex,
            epub->getSpineItemsCount() > 0 ? epub->getSpineItemsCount() - 1 : 0);
    currentSpineIndex = 0;
    navTarget = NavigationTarget::makePage(0);
  }

  applyPendingSyncSession();
  applyPendingBookmarkJump();
  logReaderMemSnapshot("onEnter_after_pending_sync");

  // True first open only: no progress.bin record. Skip the front matter to the text reference.
  // A saved position of spine 0 (reading the cover/chapter 0) must NOT be overridden — the old
  // `currentSpineIndex == 0` test couldn't tell "never opened" from "saved at chapter 0" and
  // bounced the reader to the text start on every reopen at the cover.
  if (!hadSavedProgress && currentSpineIndex == 0 && footnoteHistory.empty()) {
    int textSpineIndex = epub->getSpineIndexForTextReference();
    if (textSpineIndex != 0) {
      currentSpineIndex = textSpineIndex;
      LOG_DBG("ERS", "Opened for first time, navigating to text reference at index %d", textSpineIndex);
    }
  }
  logReaderMemSnapshot("onEnter_after_progress_load");

  // Load bookmarks for this book
  bookmarkStore.load(epub->getCachePath());
  logReaderMemSnapshot("onEnter_after_bookmarks_loaded");
  const std::string sourcePath = sourceBookPath(*epub);
  if (!clippingStore.loadForBook(sourcePath, epub->getTitle(), epub->getAuthor())) {
    LOG_ERR("CLIP", "Could not load highlights for %s", sourcePath.c_str());
  }

  // Keep the prepared package path as the active-reader resume target.  FB2 books are
  // represented by an unpacked package.epub while they are open; saving the original
  // .fb2 here made deep-sleep wake route through the converter again while the device
  // was still restoring the reader, which is both unnecessarily expensive and prone
  // to watchdog resets on large books.  Recent-books, stats and user-facing actions
  // still use sourcePath below, so the original FB2 remains the public identity.
  APP_STATE.openEpubPath = epub->getPath();
  APP_STATE.saveToFile();
  std::string series = epub->getSeries();
  if (!series.empty() && !epub->getSeriesIndex().empty()) {
    series += " #" + epub->getSeriesIndex();
  }
  // Persist the actual source type. A generic `book.zip` can contain either
  // FB2 or EPUB; the prepared FB2 package has a different path, which makes
  // this distinction reliable after a successful open and avoids re-probing
  // the archive from the Mini home-screen renderer.
  const char* sourceFormat = sourcePath == epub->getPath() ? "EPUB" : "FB2";
  RECENT_BOOKS.addBook(sourcePath, epub->getTitle(), epub->getAuthor(), series,
                       ReaderActivity::coverThumbPlaceholder(sourcePath), sourceFormat);
  const RecentBook currentBook = RECENT_BOOKS.getBookByPath(sourcePath);
  bookEmbeddedStyleOverride = currentBook.embeddedStyleOverride;
  bookImageRenderingOverride = currentBook.imageRenderingOverride;
  bookFontFamilyOverride = currentBook.fontFamilyOverride;
  bookSdFontFamilyOverride = currentBook.sdFontFamilyOverride;
  bookFontSizeOverride = currentBook.fontSizeOverride;
  bookFontPointSizeOverride = currentBook.fontPointSizeOverride;
  bookLineHeightPercentOverride = currentBook.lineHeightPercentOverride;
  bookTextOverrides = currentBook.textOverrides;
  bookStatusBarSettings = currentBook.statusBarSettings;
  reader_status_bar::activate(bookStatusBarSettings, sourcePath);
  bookBionicReadingOverride = currentBook.bionicReadingOverride;
  bookParagraphAlignmentOverride = currentBook.paragraphAlignmentOverride;
  bookTextAntiAliasingOverride = currentBook.textAntiAliasingOverride;
  bookHyphenationOverride = currentBook.hyphenationOverride;
  bookFontSizeNormalizationOverride = currentBook.fontSizeNormalizationOverride;
  bookGuideDotsOverride = currentBook.guideDotsOverride;
  bookInlineFootnotePreviewsOverride = currentBook.inlineFootnotePreviewsOverride;
  // Prime the footnote-cache flag with one existence probe so Background-B is not
  // needlessly gated on an already-gathered book (the gather itself runs lazily at
  // the first preview-enabled foreground build).
  footnotePreviewCacheReady_ = FootnotePreviews::cacheExists(epub->getCachePath());
  logReaderMemSnapshot("onEnter_after_recent_books");

  // Start a reading-stats session. We use the cheap filename-based hash here:
  // computing the content hash would re-read the file on every reader open,
  // and a renamed book getting a new stats entry is acceptable — it'll still
  // accumulate going forward.
  globalReadingSessionTracker().begin(KOReaderDocumentId::calculateFromFilename(sourcePath), epub->getTitle(),
                                      epub->getAuthor());

  // Trigger first update
  logReaderMemSnapshot("onEnter_before_request_update");
  requestUpdate();
  logReaderMemSnapshot("onEnter_ready");
  checkHeapIntegrity("reader_onEnter_ready");
}

EpubReaderActivity::~EpubReaderActivity() { reader_status_bar::deactivate(bookStatusBarSettings); }

void EpubReaderActivity::onExit() {
  Activity::onExit();
  logReaderMemSnapshot("onExit_before_release");
  // Save a text anchor when leaving the book, before global settings can
  // change the layout. Never replace a pending reflow target with an unfinished page.
  if (section && readerPhase_ == ReaderPhase::READING && !section->hasActiveBuild() &&
      footnoteHistory.empty() && !isFullNoteView() && annotationAnchor().empty() &&
      currentSpineIndex == lastRenderedSpineIndex_ && section->currentPage == lastRenderedPageIndex_ &&
      section->pageCount == lastRenderedPageCount_) {
    const int page = section->currentPage;
    saveProgress(currentSpineIndex, page, section->pageCount, capturePageTextAnchor(*section, page));
    pendingProgressSave.pending.store(false, std::memory_order_relaxed);
  } else if (pendingProgressSave.pending.load(std::memory_order_acquire)) {
    pendingProgressSave.pending.store(false, std::memory_order_relaxed);
    saveProgress(pendingProgressSave.spineIndex, pendingProgressSave.page, pendingProgressSave.pageCount);
  }

  // Return Background-B's borrowed buffer while book orientation, highlights,
  // fonts and section are still available to reconstruct the displayed page.
  resetBackgroundBuild();

  // If a pre-render left the next page in the frame buffer, redraw the current page so the
  // next activity (notably SleepActivity's OVERLAY mode) sees what the user was looking at.
  // Must run before section.reset() and the orientation reset below.
  restoreCurrentPageToBufferIfPreRendered();

  renderer.setTextDarkness(SETTINGS.textDarkness);

  // Save bookmarks before exit
  bookmarkStore.save();
  clippingStore.unload();
  if (epub && !fb2MigrationFailed) {
    GLOBAL_BOOKMARKS.syncFromStore(bookmarkStore, sourceBookPath(*epub), epub->getCachePath(), epub->getTitle(), false);
  }

  // Reset orientation back to portrait for the rest of the UI
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  APP_STATE.readerActivityLoadCount = 0;
  APP_STATE.saveToFile();
  // Release any deferred AA page before tearing down the section/epub.
  pendingGrayscale_ = {};
  section.reset();  // also aborts an in-flight Background-C build of the current section
  // Background-C may have BORROWED the secondary buffer for headroom (lent, not freed); the
  // build is now aborted (section.reset above released into the arena), so hand the block back.
  // The return cannot fail — the region never entered the heap.
  if (secondaryBorrowed_) {
    buildScratch_.reset();
    renderer.returnSecondaryBuffer();
    secondaryBorrowed_ = false;
    secondaryBufferDegraded_ = false;
    LOG_INF("ERS", "onExit: returned secondary buffer borrowed by Background-C");
  } else if (secondaryBufferDegraded_ && !renderer.hasSecondaryBuffer()) {
    // Background-C may INSTEAD have RELEASED the secondary buffer for headroom; the build is now
    // aborted, so restore the global "buffer resident" invariant before the next activity renders.
    // `else if` because borrowed and released are alternatives, never both: returning a borrow
    // above already makes the buffer resident. That used to be expressed by the borrow branch
    // clearing secondaryBufferDegraded_, which left this branch's reachability depending on a
    // flag write two lines up rather than on the state it actually tests.
    if (reallocSecondaryEvictingCaches()) {
      LOG_INF("ERS", "onExit: restored secondary buffer released by Background-C");
    }
    secondaryBufferDegraded_ = false;
  }
  // Restore the display-global single-buffer fast-diff flag unconditionally. Background-C
  // (buildSection) sets it true alongside its release; the two designed restore sites
  // (recoverSecondaryBufferIfNeeded, compileSectionCache) clear it, but exiting mid-build
  // reaches neither. The flag lives on the shared EInkDisplay and outlives this activity,
  // so a stale true would make the next activity's first FAST refresh diff against the
  // controller's retained RED RAM instead of its host baseline (ghosting). No-op on X3.
  renderer.setSingleBufferFastDiff(false);
  UITheme::getInstance().getMutableTheme().onBookWillClose(epub ? sourceBookPath(*epub) : "", epub.get(), nullptr,
                                                           nullptr);
  epub.reset();
  currentPageFootnotes.clear();
  currentPageFootnotes.shrink_to_fit();
  // The tracker owns its metadata; load history only after reader allocations are gone.
  if (!fb2MigrationFailed) globalReadingSessionTracker().end();
  reader_status_bar::deactivate(bookStatusBarSettings);
}

void EpubReaderActivity::loop() {
  if (!epub) {
    // Should never happen
    finish();
    return;
  }

  // Debug-only: periodic serial dump of background-work counters (no-op in release).
  serviceBackgroundDebugLog();

  if (pendingProgressSave.pending.load(std::memory_order_acquire)) {
    pendingProgressSave.pending.store(false, std::memory_order_relaxed);
    saveProgress(pendingProgressSave.spineIndex, pendingProgressSave.page, pendingProgressSave.pageCount);
  }

  // Deferred by the render task (renderFinishedBookPass) because it ends in pushActivity().
  // After the progress flush and before input handling: this is the reader's LAST loop() pass —
  // the launch pushes it onto the activity stack, which stops loop() being called — so anything
  // still owed must be flushed above, and nothing below it will run again.
  if (finishedBookLaunchPending_) {
    serviceFinishedBookLaunch();
    return;
  }

  if (inputDrainGuard.shouldDrain(mappedInput)) {
    buttonEvents.drain();
    return;
  }

  if (fb2MigrationNotice || fb2MigrationFailed) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      finish();
    } else if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) && !fb2MigrationFailed) {
      RenderLock lock(*this);
      if (Fb2StateMigration::acknowledgeNotice(epub->getCachePath())) {
        fb2MigrationNotice = false;
      } else {
        fb2MigrationFailed = true;
      }
      requestUpdate();
    }
    buttonEvents.drain();
    return;
  }

  if (footnoteHistory.empty() && automaticPageTurnActive) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      buttonEvents.drain();
      stopAutomaticPageTurn();
      // updates chapter title space to indicate page turn disabled
      requestUpdate();
      return;
    }

    // Do not let unrelated renders restart the automatic-turn countdown.  The old code
    // sampled the render mutex on every loop tick and assigned lastPageTurnTime whenever it
    // happened to be busy.  A next-page pre-render, deferred AA pass, or the once-per-minute
    // clock/battery redraw could therefore keep moving a one-minute deadline forward forever.
    // This looked like a reader freeze after enough pages for the two minute cadences to line
    // up.  Only consult the mutex once the turn is actually due; if it is busy, retain the
    // expired deadline and retry on the next loop tick.
    const unsigned long now = millis();
    if (section && (now - lastPageTurnTime) >= pageTurnDuration && !RenderLock::peek()) {
      // Rate-limit the attempt before pageTurn(): advancing can legitimately fail while an
      // incremental section is resolving a non-page target, or at a malformed/empty chapter.
      // Leaving an expired deadline in that case made every loop iteration call pageTurn()
      // and return before the normal button-event path.  After a long unattended session that
      // presented as a completely frozen reader until reset.  A successful turn writes the
      // timestamp again, so this only changes the failure path.
      lastPageTurnTime = now;
      pageTurn(true);
      return;
    }
    // If the render task is busy, or a cross-chapter turn has temporarily cleared `section`,
    // keep running the ordinary input/background path below.  The expired deadline is retained
    // while the mutex is busy, so the turn is retried promptly once rendering settles, but user
    // input can still stop auto-turning or leave the reader instead of being starved by retries.
  }

  bool buttonPrevTurn = false;
  bool buttonNextTurn = false;
  using BA = CrossPointSettings::BUTTON_ACTION;

  ButtonEventManager::ButtonEvent ev;
  while (buttonEvents.consumeEvent(ev)) {
    if (ev.button == MappedInputManager::Button::Confirm) {
      if (ev.type == ButtonEventManager::PressType::Long && KOREADER_STORE.hasCredentials()) {
        launchKOReaderSync(SyncLaunchMode::COMPARE);
        return;
      }
      if (ev.type == ButtonEventManager::PressType::Short) {
        if (pageHasPlaceholders) {
          forceLoadLargeImages = true;
          if (section && section->hasActiveBuild()) { buildDisplayedPage_ = -1; buildImageRetryAt_ = 0; }
          pageHasPlaceholders = false;
          requestUpdate();
          return;
        }
        openReaderMenu();
        return;
      }
    }

    if (ev.button == MappedInputManager::Button::Back) {
      if (ev.type == ButtonEventManager::PressType::Long) {
        if (!gpio.deviceIsX4()) ReaderUtils::enforceExitFullRefresh(renderer);
        if (tryAutoPushOnClose()) return;
        onGoHome();
        return;
      }
      if (ev.type == ButtonEventManager::PressType::Short) {
        if (!footnoteHistory.empty()) {
          restoreSavedPosition();
          return;
        }
        if (!gpio.deviceIsX4()) ReaderUtils::enforceExitFullRefresh(renderer);
        if (tryAutoPushOnClose()) return;
        finish();
        return;
      }
    }

    // Built-in default for a long-press on a page-turn button is chapter skip
    // (prev for Left/PageBack, next for Right/PageForward). Non-default long
    // actions are dispatched by the global handler in main.cpp and never reach
    // here, so a Long event arriving for these buttons with the setting at
    // BTN_DEFAULT is the built-in case. The FSM emits no Short for a press that
    // already produced a Long, so the release cannot also turn the page.
    if (ev.type == ButtonEventManager::PressType::Long) {
      const bool prevChapter =
          (ev.button == MappedInputManager::Button::PageBack && SETTINGS.btnLongPageBack == BA::BTN_DEFAULT) ||
          (ev.button == MappedInputManager::Button::Left && SETTINGS.btnLongLeft == BA::BTN_DEFAULT);
      const bool nextChapter =
          (ev.button == MappedInputManager::Button::PageForward && SETTINGS.btnLongPageForward == BA::BTN_DEFAULT) ||
          (ev.button == MappedInputManager::Button::Right && SETTINGS.btnLongRight == BA::BTN_DEFAULT);
      if (prevChapter || nextChapter) {
        onButtonAction(nextChapter ? BA::BTN_NEXT_SECTION : BA::BTN_PREV_SECTION);
        return;
      }
    }

    // Page turns for all four navigation buttons come from the event queue, so a burst of
    // presses during a slow slice (AA pass, pre-render, section build) is replayed press by
    // press instead of collapsing into one. A non-default short action never arrives here —
    // main.cpp dispatches it globally — but the setting is re-checked so a future caller
    // that pushes events directly cannot turn a remapped button into a page turn.
    if (ev.type == ButtonEventManager::PressType::Short) {
      if ((ev.button == MappedInputManager::Button::PageBack && SETTINGS.btnShortPageBack == BA::BTN_DEFAULT) ||
          (ev.button == MappedInputManager::Button::Left && SETTINGS.btnShortLeft == BA::BTN_DEFAULT)) {
        buttonPrevTurn = true;
        continue;
      }
      if ((ev.button == MappedInputManager::Button::PageForward && SETTINGS.btnShortPageForward == BA::BTN_DEFAULT) ||
          (ev.button == MappedInputManager::Button::Right && SETTINGS.btnShortRight == BA::BTN_DEFAULT)) {
        buttonNextTurn = true;
        continue;
      }
    }
  }

  auto [prevTriggered, nextTriggered] = ReaderUtils::detectTiltPageTurn();
  if (!prevTriggered && !nextTriggered) {
    if (!buttonPrevTurn && !buttonNextTurn) {
      // Input-idle and no page turn pending: hand the idle slice to the background
      // routines (deferred AA, then Background A pre-render, then Background B).
      serviceBackgroundWork();
      return;
    }
    prevTriggered = buttonPrevTurn;
    nextTriggered = buttonNextTurn;
  }
  if (!prevTriggered && !nextTriggered) {
    return;
  }

  // At end of the book, forward button opens the finished-book flow and back returns to last page
  if (currentSpineIndex > 0 && currentSpineIndex >= epub->getSpineItemsCount()) {
    if (nextTriggered) {
      const int lastSpineIndex = epub->getSpineItemsCount() - 1;
      int lastPageIndex = 0;
      int lastPageCount = 0;
      if (section && currentSpineIndex == lastSpineIndex) {
        lastPageCount = section->pageCount;
        lastPageIndex = std::max(0, section->pageCount - 1);
      }
      writeReaderProgressCache(epub->getCachePath(), lastSpineIndex, lastPageIndex, lastPageCount, 100);

      BookFinished::launchFinishedBookFlow(*this, renderer, mappedInput, sourceBookPath(*epub), epub->getSeries(),
                                           epub->getSeriesIndex(), epub->getAuthor());
    } else {
      currentSpineIndex = epub->getSpineItemsCount() - 1;
      navTarget = NavigationTarget::makeLastPage();
      requestUpdate();
    }
    return;
  }

  // No current section, attempt to rerender the book
  if (!section) {
    requestUpdate();
    return;
  }

  if (prevTriggered) {
    pageTurn(false);
  } else {
    pageTurn(true);
  }
}

void EpubReaderActivity::serviceBackgroundWork() {
  // Priority order, highest first. Each routine self-gates on its own pending state and
  // is expected to do a bounded amount of work and return so the next loop tick can
  // service input. Background A is already scheduled inside render() via pendingPreRender
  // and runs as the PreRender pass when requestUpdate() fires; from the idle loop we run
  // the deferred AA pass first, then Background B (next-section pre-build) — B also
  // self-gates on A having finished, since A drives perceived page-turn speed.
  runDeferredGrayscalePass();
  if (pendingGrayscale_.active) {
    return;  // AA still owed (display bus busy); it keeps priority over B/C
  }
  // Background C (build of the section the reader is waiting on) takes priority over A and B:
  // the user has nothing to read until it produces pages. A/B are look-ahead work for a section
  // that is already displayed, so they only matter once the current section is built.
  if (section && section->hasActiveBuild()) {
    stepCurrentSectionBuild();
    return;
  }
  stepBackgroundSectionBuild();
}

void EpubReaderActivity::serviceBackgroundDebugLog() {
#if DEBUG_BACKGROUND_WORK
  const unsigned long now = millis();
  if (lastBgDebugLogMs_ != 0UL && (now - lastBgDebugLogMs_) < 5000UL) {
    return;
  }
  lastBgDebugLogMs_ = now;
  // B state + gate inputs so a stalled B explains itself from the log alone (e.g. parked
  // in waitheap because free/contig sit below the BG_BUILD_* floors, or css=1 with too
  // little heap for Section::heapAllowsEmbeddedStyle()).
  static constexpr const char* kBStateNames[] = {"probe", "waitheap", "building", "settled"};
  LOG_INF(
      "ERS",
      "BG work: A runs=%lu completes=%lu | B runs=%lu completes=%lu state=%s spine=%d css=%d borrow=%d preempt=%u | "
      "preReady=%d buildPct=%d free=%lu contig=%lu",
      static_cast<unsigned long>(bgCounters_.aRuns), static_cast<unsigned long>(bgCounters_.aCompletes),
      static_cast<unsigned long>(bgCounters_.bRuns), static_cast<unsigned long>(bgCounters_.bCompletes),
      kBStateNames[static_cast<uint8_t>(backgroundBuildState_)], backgroundBuildSpineIndex_,
      lastRenderStats.embeddedStyle ? 1 : 0, backgroundBorrowActive_ ? 1 : 0,
      static_cast<unsigned>(backgroundPreemptCount_),
      (preRenderedPage.ready && preRenderedPage.spineIndex == currentSpineIndex) ? 1 : 0, backgroundBuildPercent_,
      static_cast<unsigned long>(esp_get_free_heap_size()),
      static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
  checkHeapIntegrity("idle_5s");
#endif
}

void EpubReaderActivity::runDeferredGrayscalePass() {
  // Guard: do not start the AA pass while the render task is still inside
  // completeDisplay() — both paths touch the SPI display bus and must not
  // run concurrently. isRefreshPending() is true from triggerDisplay() until
  // completeDisplay() clears it; when it returns false the render task has
  // finished all post-waveform SPI work and it is safe to issue new SPI writes.
  if (!pendingGrayscale_.active || !pendingGrayscale_.page || renderer.isRefreshPending()) {
    return;
  }
  // Serialize deferred AA with the render task. This prevents loop-side
  // grayscale SPI/framebuffer work from racing with render() updates.
  RenderLock lock;
  // Re-check under the lock: the render task may have flipped these between the
  // unlocked test above and acquiring the lock.
  // cppcheck-suppress knownConditionTrueFalse ; render task mutates these concurrently
  if (!pendingGrayscale_.active || !pendingGrayscale_.page || renderer.isRefreshPending()) {
    return;
  }
  // Full clock for the pass, as for the Background-B/C build slices. Usually redundant — the AA
  // pass is normally owed within IDLE_POWER_SAVING_MS of the page turn that armed it, so the idle
  // saver has not downclocked yet (device trace 2026-08-07: AA ran ~1.7 s after the button press,
  // at 160 MHz). It matters in the case this pass is built around: AA self-gates on
  // !isRefreshPending(), and on X3 that stays asserted for the whole multi-second waveform, so a
  // HALF or full refresh can defer AA past the 3 s threshold and into low-power mode.
  // Taken after the early returns above so the idle ticks (the overwhelmingly common case) never
  // toggle the clock, and safe to take here because the render lock is already held, which the
  // render task's own per-render power lock also requires. The waveform waits this pass triggers
  // still downclock normally: they run on this same task, so enterWaveformWait() sees its own
  // lock owner rather than a foreign one.
  HalPowerManager::Lock powerLock;
  pendingGrayscale_.active = false;
  renderer.setFastGrayscaleLut(pendingGrayscale_.fastLut);
  const int fontId = pendingGrayscale_.fontId;
  const int marginLeft = pendingGrayscale_.marginLeft;
  const int contentTop = pendingGrayscale_.contentTop;
  const Page* pagePtr = pendingGrayscale_.page.get();
  // This pass runs ON the loop task, so while it is in flight no input is sampled or dispatched
  // at all (measured: 1237 ms max loop duration on X3; a measurement at full clock on X3
  // 2026-08-07 showed ~530 ms — planes 133 + gray 230 + restore 49). The plane render therefore
  // aborts per element, and a bailed plane forces the pass to abort regardless of what the
  // predicate says — never let a partially drawn plane reach the panel.
  bool planeAborted = false;
  const auto gt = renderer.renderGrayscalePlanesSequential(
      [&](GfxRenderer::RenderMode) {
        if (!pagePtr->renderTextOnly(renderer, fontId, marginLeft, contentTop, /*abortable=*/true)) {
          planeAborted = true;
          return;
        }
        pagePtr->renderImagesFromGrayscaleCache(renderer, marginLeft, contentTop);
      },
      [&] { return planeAborted || aaPreemptedByNavigation(); });
  pendingGrayscale_.page.reset();
  LOG_DBG("ERS", "Deferred AA%s: planes=%lums gray=%lums restore=%lums", gt.aborted ? " ABORTED" : "", gt.planesMs,
          gt.displayMs, gt.restoreMs);
  checkHeapIntegrity("after_deferred_aa");
  // The AA cleanup just reseeded frameBuffer from frameBufferActive (the current page),
  // so the buffer state is now correct for a pre-render. On X3, render() holds off the
  // PreRender pass while a deferred AA is owed (see the guard there); kick it now so a
  // pre-render armed during that window actually runs against the freshly-settled buffer.
  // X4 never holds off the pre-render (the guard is X3-only there), so this re-request
  // would just be a redundant trigger — skip it to keep X4's refresh sequence unchanged.
  if (renderer.isX3() && pendingPreRender) {
    requestUpdate();
  }
}

Section::BuildParams EpubReaderActivity::makeSectionBuildParams() const {
  const RenderLayout layout = computeRenderLayout();
  Section::BuildParams p;
  p.fontId = getEffectiveReaderFontId();
  p.lineCompression = getEffectiveReaderLineCompression();
  p.extraParagraphSpacing = BookTextOverrides::value(bookTextOverrides.paragraphSpacing, SETTINGS.extraParagraphSpacing);
  p.paragraphAlignment = getEffectiveParagraphAlignment();
  p.viewportWidth = layout.viewportWidth;
  p.viewportHeight = layout.viewportHeight;
  p.hyphenationEnabled = getEffectiveHyphenation();
  p.fontSizeNormalization = getEffectiveFontSizeNormalization();
  p.embeddedStyle = lastRenderStats.embeddedStyle;
  p.bionicReadingEnabled = getEffectiveBionicReading();
  p.inlineFootnotePreviews = footnoteHistory.empty() && getEffectiveInlineFootnotePreviews();
  p.imageRendering = lastRenderStats.imageRendering;
  p.fontSizeLadder = buildReaderFontSizeLadder(p.fontId);
  p.previewAnchor = pendingFootnotePreviewAnchor;
  p.previewMaxPages = p.previewAnchor.empty() ? 0 : FOOTNOTE_PREVIEW_MAX_PAGES;
  return p;
}

void EpubReaderActivity::startActivityForResult(std::unique_ptr<Activity>&& activity,
                                                ActivityResultHandler resultHandler) {
  // See the header: B's borrow must not outlive the reader being the top activity, or every
  // redraw the child makes runs a HALF waveform. No-op unless B currently holds the block.
  //
  // endBackgroundBorrow() rather than resetBackgroundBuild(): the former discards only a build
  // that is still live, and keeps a COMPLETED one for buildSection() to adopt. Resetting would
  // throw that finished section away and make the next page turn rebuild it — paying for the
  // refresh fix with a page-turn stall.
  //
  // Under the render lock, like every other endBackgroundBorrow() call site. This runs on the
  // loop task, and the render task calls the same function from recoverSecondaryBufferIfNeeded()
  // at the top of every render(). Its `if (!backgroundBorrowActive_) return;` is a plain bool,
  // not a guard against concurrency: unlocked, both tasks pass it and both run the teardown —
  // double-destroying backgroundSection_ and buildScratch_ (two frees into TLSF, which corrupts
  // the free list and hangs a later malloc) while returnSecondaryBuffer() memcpy's 48 KB into a
  // framebuffer the render task is using.
  {
    RenderLock lock(*this);
    if (backgroundBorrowActive_) {
      LOG_INF("ERS", "Overlay '%s' opening; returning Background-B's borrowed buffer so its refreshes stay fast",
              activity ? activity->getName().c_str() : "<null>");
    }
    // Not a preemption. backgroundPreemptCount_ measures one specific thing — a build that keeps
    // losing the race against page turns — and BG_BUILD_MAX_PREEMPTIONS (2) makes B abandon the
    // spine to the foreground once it is hit. An overlay opening says nothing about whether the
    // parse fits between two turns, so letting it burn that budget would mean two visits to the
    // reader menu permanently demote the next section to a blocking Background-C build with its
    // popup. Restore the count so B resumes with exactly the budget it had.
    pendingGrayscale_ = {};  // Never apply an old page's deferred AA after the child closes.
    const uint8_t preemptionsBeforeOverlay = backgroundPreemptCount_;
    endBackgroundBorrow();
    backgroundPreemptCount_ = preemptionsBeforeOverlay;
    // The child overlays the page the user sees, not Background-A's next page.
    restoreCurrentPageToBufferIfPreRendered();
  }
  Activity::startActivityForResult(std::move(activity), std::move(resultHandler));
}

void EpubReaderActivity::resetBackgroundBuild() {
  endBackgroundBorrow();       // returns the lent buffer (and aborts the build) if B held it
  backgroundSection_.reset();  // ~Section aborts a partial build and deletes its partial file
  backgroundBuildSpineIndex_ = -1;
  backgroundCountAnchor_.clear();
  backgroundBuildInflatedSize_ = 0;
  backgroundBuildGateCheckMs_ = 0;
  backgroundBuildState_ = BackgroundBuildState::Probe;
  backgroundBuildPercent_ = -1;
  backgroundPreemptCount_ = 0;
}

bool EpubReaderActivity::beginBackgroundBorrow() {
  if (!reader_build::allowBackgroundBorrow(gpio.deviceIsX4())) return false;
  if (backgroundBorrowActive_ || secondaryBorrowed_ || !backgroundSection_) {
    return false;  // already lent (to B or to C) — never two arenas over one region
  }
  size_t borrowedSize = 0;
  uint8_t* borrowed = reader_build::borrowBackgroundBuffer(renderer, &borrowedSize);
  if (!borrowed) {
    return false;  // no secondary buffer to lend (X3 baseline, or already released for a C build)
  }
  buildScratch_ = makeUniqueNoThrow<BuildArena>(borrowed, borrowedSize);
  if (!buildScratch_ || !buildScratch_->valid()) {
    buildScratch_.reset();
    renderer.returnSecondaryBuffer();  // cannot fail: the region never entered the heap
    return false;
  }
  backgroundSection_->setExternalBuildScratch(buildScratch_.get());
  secondaryBorrowed_ = true;
  backgroundBorrowActive_ = true;
  // The displayed X4 frame was seeded into RED before lending its host copy.
  // Returning the buffer can therefore safely use the controller baseline for
  // the next FAST refresh, even if write contains a next-page pre-render.
  secondaryBufferDegraded_ = true;
  LOG_INF("ERS", "Background-B: borrowed secondary buffer for spine %d build (%u bytes, free=%lu contig=%lu)",
          backgroundBuildSpineIndex_, static_cast<uint32_t>(borrowedSize),
          static_cast<unsigned long>(esp_get_free_heap_size()),
          static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
  return true;
}

void EpubReaderActivity::endBackgroundBorrow() {
  if (!backgroundBorrowActive_) {
    return;
  }
  // Order matters: the build allocates INSIDE the region being handed back, so it must be torn
  // down first. ~Section aborts the in-flight build (releasing into the arena) and deletes the
  // partial cache file; the book-keyed inflated-HTML cache survives when phase (a) completed,
  // so a later attempt skips re-inflation (see Section::abortSectionBuild).
  const bool buildWasLive = backgroundSection_ && backgroundSection_->hasActiveBuild();
  if (backgroundSection_) {
    backgroundSection_->setExternalBuildScratch(nullptr);
    // Only a LIVE build still points into the region. A finished one tore its state down in
    // stepSectionBuild (buildState_.reset() before Done/Failed), so the Section is arena-free
    // and worth keeping — buildSection() can still adopt it as a completed target.
    if (buildWasLive) {
      backgroundSection_.reset();
    }
  }
  buildScratch_.reset();
  // Returning the secondary seeds it from write, which can still be the next
  // pre-rendered page. Restore the reader page before declaring it resident.
  restoreCurrentPageToBufferIfPreRendered();
  renderer.returnSecondaryBuffer();  // cannot fail: the region never entered the heap
  backgroundBorrowActive_ = false;
  secondaryBorrowed_ = false;
  secondaryBufferDegraded_ = false;
  backgroundBuildPercent_ = -1;
  // A build that was still live has been discarded: count the preemption and re-probe the target
  // (phase (a) may have banked the inflated HTML, so the retry can be much cheaper). The counter
  // is deliberately NOT reset here — it is what stops this from looping forever on a spine whose
  // parse cannot fit between two page turns.
  if (buildWasLive) {
    backgroundPreemptCount_++;
    backgroundBuildState_ = BackgroundBuildState::Probe;
    backgroundBuildGateCheckMs_ = 0;
  }
  LOG_INF("ERS", "Background-B: returned secondary buffer (spine %d, %s, preemptions=%u)", backgroundBuildSpineIndex_,
          buildWasLive ? "build discarded" : "no build live", static_cast<unsigned>(backgroundPreemptCount_));
}

void EpubReaderActivity::stepBackgroundSectionBuild() {
  // FB2 chapter preparation currently shares too little headroom with a live reader.
  // Build chapters on demand until speculative preparation is validated on hardware.
  if (!epub || epub->isFb2Package() || !section || readerPhase_ != ReaderPhase::READING || !footnoteHistory.empty() ||
      !pendingFootnotePreviewAnchor.empty()) {
    return;
  }
  // Never bake a preview-enabled section variant before footnotes.bin exists: the pages
  // would be cached preview-less under the previews-on hash and stay that way. The gather
  // is foreground-only (first preview-enabled build); B just waits for it.
  if (getEffectiveInlineFootnotePreviews() && !footnotePreviewCacheReady_) {
    return;
  }
  // Background A keeps priority: it determines perceived page-turn speed, and its total
  // cost is small against a multi-second page-read window. Wait until its pass has run
  // (pendingPreRender clears whether or not it produced a ready page).
  if (pendingPreRender || usePreRenderedBuffer) {
    return;
  }
  // B does SD I/O only, no SPI — but it must not contend with the render task for the
  // render lock while a waveform (or a render) is in flight: a blocked loop task cannot
  // service input. Skip the tick instead; idle ticks are plentiful while the user reads.
  // Note RenderLock::peek() returns true when the mutex is HELD (busy), not when free.
  if (mappedInput.hasPendingInput() || gpio.isAnyPressed() ||
      renderer.isRefreshPending() || RenderLock::peek()) {
    return;
  }
  // Don't start a heap-hungry build slice while the render task is decoding an image:
  // both compete for the same ~48-52 KB contiguous block. RenderLock::peek() above already
  // excludes this in practice (renderContents() holds the lock for the whole warm pass), but
  // check explicitly too — see the comment on imageProcessingActive_.
  if (imageProcessingActive_) {
    return;
  }
  // One lock for the whole step: every branch below touches the SD (even discarding a
  // stale build removes its partial file) and the parse slice reads glyph metrics from
  // the shared renderer, so all of it must be serialised against the render task.
  RenderLock lock;
  // Re-check under the lock: the render task may have scheduled A or started a refresh
  // between the unlocked test above and acquiring the lock (mirrors runDeferredGrayscalePass).
  // cppcheck-suppress knownConditionTrueFalse ; render task mutates these concurrently
  if (pendingPreRender || mappedInput.hasPendingInput() || gpio.isAnyPressed() || renderer.isRefreshPending()) {
    return;
  }

  // Background A re-arm (one retry per displayed page): A's pass runs right after the
  // page render, while the deferred AA still holds the just-rendered page (~10 KB) —
  // its heap floor can refuse at that moment (measured 55.9 KB free vs the 56 KB floor)
  // and nothing retries it. Done HERE, under the render lock, because it dereferences
  // section state the render task mutates — an earlier unlocked version in
  // serviceBackgroundWork() raced buildSection's reassignment of `section`. B keeps
  // waiting behind pendingPreRender until the retry has run, preserving A's priority.
  if (!preRenderedPage.ready && section->currentPage + 1 < section->pageCount &&
      esp_get_free_heap_size() >= PRE_RENDER_MIN_FREE_HEAP_BYTES &&
      (preRenderRearmSpine_ != currentSpineIndex || preRenderRearmPage_ != section->currentPage)) {
    preRenderRearmSpine_ = currentSpineIndex;
    preRenderRearmPage_ = section->currentPage;
    pendingPreRender = true;
    requestUpdate();
    return;
  }

  const int spineCount = epub->getSpineItemsCount();
  // Re-anchor the lookahead window whenever the reading position moves (any navigation):
  // the per-target state held below is then stale, and the cursor restarts at the new +1.
  if (backgroundBuildBaseSpine_ != currentSpineIndex) {
    resetBackgroundBuild();
    backgroundBuildBaseSpine_ = currentSpineIndex;
    backgroundBuildSpineIndex_ = currentSpineIndex + 1;
    backgroundWindowPagesBuilt_ = 0;
  }
  updateChapterPagination();
  const int countTarget=chapterBounds_?chapterPages_.pending(currentSpineIndex):-1;
  if(countTarget>=0 && (backgroundBuildState_==BackgroundBuildState::Probe ||
                        backgroundBuildState_==BackgroundBuildState::Settled) &&
     backgroundBuildSpineIndex_!=countTarget){
    resetBackgroundBuild();backgroundBuildSpineIndex_=countTarget;
  }
  // Walk forward from currentSpineIndex+1 to the book end. The cursor advances as each target
  // settles (Settled case below); already-cached spines settle for free in Probe.
  // A finished prefix target must reach Settled even after it is no longer
  // pending; otherwise a direct chapter jump would strand the lookahead cursor.
  if(reader_build::needsBackgroundReanchor(currentSpineIndex,backgroundBuildSpineIndex_,countTarget,
                                         backgroundBuildState_==BackgroundBuildState::Settled)){
    resetBackgroundBuild();backgroundBuildSpineIndex_=currentSpineIndex+1;
  }
  if(backgroundBuildSpineIndex_<0 || backgroundBuildSpineIndex_>=spineCount)return;
  // Page-budget gate: stop pre-building once ~BG_BUILD_LOOKAHEAD_PAGES of runway is laid out ahead
  // of the reader — the current section's unread tail plus the subsequent sections built so far.
  // Only gate at a section boundary (state==Probe, no build in flight) so a section in progress is
  // never abandoned mid-build; the runway shrinks as the reader advances, re-opening the window.
  if (backgroundBuildState_ == BackgroundBuildState::Probe) {
    const int currentTailPages = (section && section->pageCount > 0)
                                     ? std::max(0, static_cast<int>(section->pageCount) - 1 - section->currentPage)
                                     : 0;
    if (backgroundBuildSpineIndex_!=countTarget &&
        currentTailPages + backgroundWindowPagesBuilt_ >= BG_BUILD_LOOKAHEAD_PAGES) {
      return;
    }
  }
  const int targetSpine = backgroundBuildSpineIndex_;

  switch (backgroundBuildState_) {
    case BackgroundBuildState::Settled: {
      // Target indexed (freshly built or already cached): advance the cursor to the next
      // section. The window/navigation guard above stops the walk at the window or book end.
      if(chapterPages_.contains(targetSpine))chapterPages_.block(targetSpine);
      const int next = std::max(targetSpine + 1,currentSpineIndex + 1);
      resetBackgroundBuild();
      backgroundBuildSpineIndex_ = next;
      return;  // re-probe `next` on the following tick
    }

    case BackgroundBuildState::Probe: {
      // One SD probe per target: if the exact cache variant already exists there is
      // nothing to pre-build.
      backgroundSection_ = std::make_unique<Section>(epub, targetSpine, renderer);
      const Section::BuildParams p = makeSectionBuildParams();
      // Counting needs only a validated total and the two chapter anchors, not
      // every page offset, printed label and TOC boundary of this file.
      bool cached = false;
      if(targetSpine==countTarget && chapterBounds_){
        const auto& bounds=*chapterBounds_;
        const auto summary=[&]{
          HalPowerManager::Lock powerLock;
          return backgroundSection_->readPaginationSummary(p,
              targetSpine==bounds.startSpine?bounds.startAnchor:std::string{},
              targetSpine==bounds.endSpine?bounds.endAnchor:std::string{});
        }();
        if(summary && summary->startPage && summary->endPage){
          chapterPages_.record(targetSpine,*summary->startPage,*summary->endPage,true);
          backgroundWindowPagesBuilt_+=reader_build::lookaheadContribution(currentSpineIndex,targetSpine,summary->pageCount);
          backgroundSection_.reset();
          backgroundBuildState_=BackgroundBuildState::Settled;
          return;
        }
        // A broken TOC anchor can still resolve via the full, sorted boundary
        // map; preserve that fallback. A cache miss goes straight to the build.
        if(summary)cached=backgroundSection_->loadSectionFile(p);
      }else cached=backgroundSection_->loadSectionFile(p);
      if (cached && !backgroundSection_->isEmbeddedStyleFallback() &&
          !backgroundSection_->isTruncatedCache() && !backgroundSection_->isCssLowHeapDegraded()) {
        recordChapterSection(targetSpine,*backgroundSection_);
        backgroundWindowPagesBuilt_ += reader_build::lookaheadContribution(currentSpineIndex,targetSpine,backgroundSection_->pageCount);  // already-built runway counts toward the budget
        backgroundSection_.reset();
        backgroundBuildState_ = BackgroundBuildState::Settled;
      } else {
        // The inflate ring is sized to the entry, so the extraction heap gate needs the
        // uncompressed size (one central-dir scan, once per target spine).
        backgroundBuildInflatedSize_ = 0;
        epub->getItemSize(epub->getSpineItem(targetSpine).href, &backgroundBuildInflatedSize_);
        backgroundBuildState_ = BackgroundBuildState::WaitHeap;
      }
      return;  // one bounded step per tick
    }

    case BackgroundBuildState::WaitHeap: {
      // Re-check at most ~1×/s: the gates walk the heap free-list, and their outcome
      // only changes when other allocations move — not per ~70 ms loop tick.
      const unsigned long now = millis();
      if (backgroundBuildGateCheckMs_ != 0 && now - backgroundBuildGateCheckMs_ < 1000UL) {
        return;
      }
      backgroundBuildGateCheckMs_ = now;
      // Give-up latch: this target has already burned its retry budget being preempted. Leave it
      // to Background-C (the reader gets the popup, exactly as before this feature) and move the
      // cursor on, rather than re-losing the same race for the rest of the chapter.
      if (backgroundPreemptCount_ >= BG_BUILD_MAX_PREEMPTIONS) {
        LOG_INF("ERS", "Background build spine=%d abandoned after %u preemptions; leaving it to foreground",
                targetSpine, static_cast<unsigned>(backgroundPreemptCount_));
        backgroundSection_.reset();
        backgroundBuildState_ = BackgroundBuildState::Settled;
        return;
      }
      // Preferred path: build inside the BORROWED secondary framebuffer. This is what makes B
      // viable at all on the reading heap — the arena absorbs the parse working set, the inflate
      // ring and the CSS index, so the heap-backed floors below (which the ~57 KB/~24 KB reading
      // steady state cannot reach) stop being the binding constraint. Only once the reader has
      // settled on a page: the borrow costs this page's AA if a turn lands during it.
      // beginBackgroundBorrow() self-declines when there is no secondary buffer to lend (X3
      // baseline, or a Background-C build already holds it), so this needs no device split.
      if ((now - lastPageTurnTime) >= BG_BUILD_BORROW_QUIET_MS &&
          esp_get_free_heap_size() >= BG_BUILD_BORROW_MIN_FREE_HEAP_BYTES &&
          heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT) >=
              BG_BUILD_BORROW_MIN_CONTIG_HEAP_BYTES &&
          beginBackgroundBorrow()) {
        backgroundBuildState_ = BackgroundBuildState::Building;
        return;
      }
      const uint32_t ringBytes =
          static_cast<uint32_t>(std::min<size_t>(32768, std::max<size_t>(backgroundBuildInflatedSize_, 512)));
      const uint32_t freeHeap = esp_get_free_heap_size();
      const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
      if (freeHeap <
              std::max<uint32_t>(BG_BUILD_PARSE_MIN_FREE_HEAP_BYTES, BG_BUILD_EXTRACT_BASE_HEAP_BYTES + ringBytes) ||
          contigHeap < std::max<uint32_t>(BG_BUILD_MIN_CONTIG_HEAP_BYTES, ringBytes + 8 * 1024)) {
        return;
      }
      // Refuse — don't let startBuild silently downgrade — when the book wants embedded
      // CSS but the heap can't fit it: a no-CSS background build would only produce the
      // fallback variant and the foreground would still rebuild with CSS on entry.
      // (Silent: state=waitheap + free/contig in the 5 s BG debug line tell the story.)
      if (lastRenderStats.embeddedStyle) {
        const CssParser* css = epub->getCssParser();
        if (!Section::heapAllowsEmbeddedStyle(css ? css->ruleCount() : 0)) {
          return;
        }
        // Reached only when the borrow above was unavailable, i.e. B is building RESIDENT out of
        // the heap: a CSS parse below ~68 KB free would then dip under the runtime CSS-resolve
        // floor mid-parse and come out css-degraded — seconds of work B discards. Refuse here and
        // let Background-C build it released (clean) on navigation. (A borrowed build resolves CSS
        // from the arena at the lower lean floor, so it never consults this gate.)
        if (freeHeap < BG_BUILD_CSS_MIN_FREE_HEAP_BYTES) {
          return;
        }
      }
      backgroundBuildState_ = BackgroundBuildState::Building;
      return;
    }

    case BackgroundBuildState::Building: {
      const std::string countAnchor=chapterBounds_ && targetSpine==chapterBounds_->endSpine
                                        ?chapterBounds_->endAnchor:std::string{};
      if(countAnchor!=backgroundCountAnchor_){
        backgroundCountAnchor_=countAnchor;
        backgroundSection_->watchBuildAnchor(countAnchor);
      }
      // Layout needs glyph metrics only (advance/kerning), never bitmaps — but the
      // reading-path prewarm leaves SD-font styles wired to a page-scoped FULL (bitmap)
      // cache covering only the displayed page's glyphs, and ensureFontReady's mmap
      // metadata fast-path no-ops when any cache is already wired. The build's layout
      // then misses on nearly every glyph and pulls BITMAPS through the 8-slot overflow
      // loader (~180 ms each; measured 7.4 s of a 9.6 s background build). Reset
      // accumulation so the parser's next metadata-only prewarm re-wires the
      // flash-resident full metric tables — the same thing the foreground indexing path
      // does before createSectionFile. Re-done every slice because an interleaved page
      // render re-enters page mode; for mmap fonts the re-wire is pointer assignments,
      // and the next foreground render rebuilds its page cache in its normal prewarm.
      renderer.clearFontAccumulation();
#if DEBUG_BACKGROUND_WORK
      bgCounters_.bRuns++;
#endif
      Section::BuildStep step;
      {
        // Run the slice at the normal clock. B is idle-time work by definition, so main.cpp's
        // idle power saver has already dropped the CPU to LOW_POWER_FREQ (10 MHz) by the time it
        // gets here — and BG_BUILD_BUDGET_MS is wall-clock, checked between ~1 KB visitor chunks.
        // At 10 MHz a single chunk's layout can run well past the whole budget on its own: measured
        // on device, 40 ms slices became 1220 ms loop stalls and a 57-page section took 28 s.
        // Holding the clock for the slice restores the intended granularity, and race-to-idle also
        // costs LESS energy than grinding at 10 MHz for 10x the wall time. Scoped to the slice
        // rather than the whole build so the render task's own per-render power lock (and the
        // waveform-wait downclock that depends on no foreign lock being held) still work normally;
        // safe because B only reaches here holding the render lock, which that path also needs.
        // Deliberately NOT taken for the Probe/WaitHeap ticks, which idle for minutes at a time
        // and would otherwise toggle the CPU clock on every loop iteration for no work.
        HalPowerManager::Lock powerLock;
        step = backgroundSection_->stepSectionBuild(makeSectionBuildParams(),
              reader_build::backgroundSliceBudget(gpio.deviceIsX4()));
      }
      checkHeapIntegrity("after_b_slice");
      if (step == Section::BuildStep::More) {
        // A heap-backed Background-B build can lose the headroom that admitted it
        // after an interleaved page render. Borrowed builds use their arena and do
        // not need this guard. Nothing is waiting for B, so abandon it cleanly and
        // let the foreground path rebuild if the reader reaches this chapter.
        if (!backgroundBorrowActive_) {
          const uint32_t bFree = esp_get_free_heap_size();
          const uint32_t bContig = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
          if (bFree < RESIDENT_BUILD_ABORT_FREE_HEAP_BYTES || bContig < RESIDENT_BUILD_ABORT_CONTIG_HEAP_BYTES) {
            LOG_INF("ERS", "Background build spine=%d low heap mid-build (free=%lu contig=%lu); discarding",
                    targetSpine, static_cast<unsigned long>(bFree), static_cast<unsigned long>(bContig));
            backgroundSection_->abortSectionBuild();
            backgroundSection_.reset();
            backgroundBuildPercent_ = -1;
            backgroundBuildState_ = BackgroundBuildState::Settled;
            return;
          }
        }
        // Heap can drop after the WaitHeap gate passed (an interleaved page render allocates).
        // The moment the CSS resolver starts skipping lookups the result is doomed to be
        // css-degraded and discarded — bail now instead of grinding through the rest of the
        // build. Background-C will rebuild it released (clean) when the reader navigates in.
        if (backgroundSection_->activeBuildCssDegraded()) {
          LOG_INF("ERS", "Background build spine=%d css-degrading mid-build; aborting early for foreground rebuild",
                  targetSpine);
          backgroundSection_->abortSectionBuild();
          backgroundSection_.reset();
          endBackgroundBorrow();  // no build left to discard; just hands the block back
          backgroundBuildPercent_ = -1;
          backgroundBuildState_ = BackgroundBuildState::Settled;
          return;
        }
        // The chapter can end near the start of a file containing many later
        // chapters. Publish its exact prefix as soon as that anchor's page is
        // emitted; finish the reusable file cache independently in idle time.
        const auto* part=chapterPages_.part(targetSpine);
        if(!backgroundCountAnchor_.empty() && part && !part->exact && part->end<0 &&
           backgroundSection_->getBuiltAnchorPage()){
          recordChapterSection(targetSpine,*backgroundSection_);
        }
        backgroundBuildPercent_ = static_cast<int8_t>(backgroundSection_->activeBuildPercent());
        return;
      }

      backgroundBuildPercent_ = -1;
      if (step == Section::BuildStep::Done) {
        if (backgroundSection_->isTruncatedCache() || backgroundSection_->isCssLowHeapDegraded()) {
          // Memory ran short mid-parse: either pages are missing (truncated) or CSS
          // lookups were skipped (styles silently absent from the cached pages). Don't
          // hand either to the foreground: its blocking path runs with the secondary
          // buffer released (~52 KB more headroom) and will likely build it clean.
          LOG_INF("ERS", "Background build spine=%d %s; discarding for foreground rebuild", targetSpine,
                  backgroundSection_->isTruncatedCache() ? "truncated" : "css-degraded");
          backgroundSection_->clearCache();
          backgroundSection_.reset();
        } else {
#if DEBUG_BACKGROUND_WORK
          bgCounters_.bCompletes++;
#endif
          recordChapterSection(targetSpine,*backgroundSection_);
          backgroundWindowPagesBuilt_ += reader_build::lookaheadContribution(currentSpineIndex,targetSpine,backgroundSection_->pageCount);  // count this section toward the page budget
          LOG_INF("ERS", "Background build spine=%d complete: %u pages", targetSpine, backgroundSection_->pageCount);
        }
      } else {
        LOG_ERR("ERS", "Background build spine=%d failed", targetSpine);
        backgroundSection_.reset();
      }
      // Terminal for this target: the build state is torn down either way, so give the borrowed
      // framebuffer back at once rather than holding it across the Settled tick — AA is off for
      // every render until it returns. A completed backgroundSection_ survives this (it no longer
      // references the arena) so buildSection() can still adopt it.
      endBackgroundBorrow();
      // Flush any image dimensions this background build resolved (valid regardless of the
      // build's outcome). One write per completed background section, under the render lock.
      epub->persistImageManifest();
      backgroundBuildState_ = BackgroundBuildState::Settled;
      return;
    }
  }
}

void EpubReaderActivity::stepCurrentSectionBuild() {
  if (!epub || !section || !section->hasActiveBuild()) {
    return;
  }
  // Don't contend with the render task for the lock while a refresh/render is in flight: a
  // blocked loop task can't service input. peek() is true when the mutex is HELD (busy).
  if (renderer.isRefreshPending() || RenderLock::peek()) {
    return;
  }
  // Don't start a build slice while the render task is mid image-decode — see the comment
  // on imageProcessingActive_ in renderContents().
  if (imageProcessingActive_) {
    return;
  }
  RenderLock lock;
  // Re-check under the lock: the render task may have started a refresh, turned a page, or
  // finished/aborted the build between the unlocked test above and acquiring the lock.
  // cppcheck-suppress knownConditionTrueFalse ; render task mutates these concurrently
  if (!section || !section->hasActiveBuild() || renderer.isRefreshPending()) {
    return;
  }

  // Discard the in-flight build and re-render with more headroom. Two retry flavours, chosen by
  // the caller via `retryIncremental`:
  //  - true  (low-heap abort of a RESIDENT build): retry as IncrementalReleased — the release
  //    frees the ~52 KB the build was starved of, and the build stays sliced so the first page
  //    still appears mid-build. Latched via forceReleasedBuildSpine_.
  //  - false (parse failure / truncated / css-degraded): retry on the old blocking released path
  //    (latched via forceBlockingBuildSpine_; compileSectionCache honours the latch by forcing
  //    the buffer release).
  const auto fallbackToReleasedRebuild = [&](const char* reason, const bool retryIncremental) {
    LOG_ERR("ERS", "Background-C spine=%d %s; falling back to released %s rebuild", currentSpineIndex, reason,
            retryIncremental ? "incremental" : "blocking");
    section->clearCache();
    section.reset();  // aborts the in-flight build, releasing into the scratch arena
    // If this build ran inside the BORROWED secondary buffer, hand it back before the released
    // rebuild: borrow only gives phase-b reading-heap (~62 KB), so CSS-heavy books that need the
    // full freed block (~90 KB) fall back here to the legacy release path, which needs the buffer
    // back on the heap first. The return cannot fail (the region never entered the heap). Leave a
    // clean flag state; compileSectionCache re-establishes release/degraded/fast-diff as needed.
    if (secondaryBorrowed_) {
      buildScratch_.reset();
      renderer.returnSecondaryBuffer();
      secondaryBorrowed_ = false;
      secondaryBufferDegraded_ = false;
      renderer.setSingleBufferFastDiff(false);
      LOG_INF("ERS", "Background-C spine=%d: returned borrowed secondary buffer before released rebuild",
              currentSpineIndex);
    }
    if (retryIncremental) {
      forceReleasedBuildSpine_ = currentSpineIndex;
    } else {
      forceBlockingBuildSpine_ = currentSpineIndex;
    }
    readerPhase_ = ReaderPhase::READING;
    buildingPopupShown_ = false;
    buildDisplayedPage_ = -1;
    buildLastPaintedPage_ = -1;
    buildLastPaintedHadImages_ = false;
    buildImageRetryAt_ = 0;
    buildResolvedAnchor_ = false;
    backgroundBuildPercent_ = -1;
    requestUpdate();  // -> BuildSection -> released (incremental or blocking) build
  };

  // Layout needs glyph metrics only; reset accumulation so the next prewarm re-wires the
  // flash-resident metric tables rather than the page-scoped bitmap cache (see
  // stepBackgroundSectionBuild for the full rationale).
  renderer.clearFontAccumulation();
#if DEBUG_BACKGROUND_WORK
  bgCounters_.bRuns++;
#endif
  Section::BuildStep step;
  {
    // Full clock for the slice, same reasoning as the Background-B slice: this runs on the loop
    // task, and a build long enough to matter has already passed IDLE_POWER_SAVING_MS with no
    // button press, so main.cpp's idle saver has dropped the CPU to LOW_POWER_FREQ. The wall-clock
    // BG_BUILD_BUDGET_MS is only checked between ~1 KB visitor chunks, so at 10 MHz one chunk
    // overruns the whole budget and the slice stops being a slice. Worse here than for B: this is
    // the build the reader is actually waiting on behind the "Indexing" popup.
    HalPowerManager::Lock powerLock;
    step = section->stepSectionBuild(makeSectionBuildParams(), BG_BUILD_BUDGET_MS);
  }
  checkHeapIntegrity("after_c_slice");

  if (step == Section::BuildStep::More) {
    // Proactive low-heap guard: while the build is resident (AA buffer kept), bail to the released
    // path before heap reaches the fault zone. Only meaningful when the buffer is still resident —
    // a build already running released has that headroom and should ride it out.
    if (!secondaryBufferDegraded_ && (esp_get_free_heap_size() < RESIDENT_BUILD_ABORT_FREE_HEAP_BYTES ||
                                      heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT) <
                                          RESIDENT_BUILD_ABORT_CONTIG_HEAP_BYTES)) {
      fallbackToReleasedRebuild("low heap mid-build", /*retryIncremental=*/true);
      return;
    }
    backgroundBuildPercent_ = static_cast<int8_t>(section->activeBuildPercent());
    // If the page the user is waiting on just became readable, ask the render task to draw it.
    const int want = sectionBuildDisplayTarget();
    if (want >= 0 && want < static_cast<int>(section->activeBuildPageCount()) && want != buildDisplayedPage_) {
      requestUpdate();
    }
    return;
  }

  backgroundBuildPercent_ = -1;

  // Failed, or finished but truncated / CSS-degraded: discard and retry on the released path. The
  // latch (set inside the helper) stops buildSection from re-entering Background-C for this spine.
  if (step == Section::BuildStep::Failed || section->isTruncatedCache() || section->isCssLowHeapDegraded()) {
    fallbackToReleasedRebuild(step == Section::BuildStep::Failed ? "failed" : "incomplete",
                              /*retryIncremental=*/false);
    return;
  }

  // Done & clean: the on-disk LUT is written and `section` is now a complete cache. Resolve the
  // navigation target now that the final page count is known, then transition to reading.
#if DEBUG_BACKGROUND_WORK
  bgCounters_.bCompletes++;
#endif
  LOG_INF("ERS", "Background-C spine=%d complete: %u pages", currentSpineIndex, section->pageCount);
  epub->persistImageManifest();
  readerPhase_ = ReaderPhase::READING;

  // A page turn during the build can run past the end and cross into the next
  // spine. A saved page that no longer fits the new layout must instead
  // resolve proportionally and stay within the original chapter.
  const int spineCount = epub->getSpineItemsCount();
  if (navTarget.kind == NavigationTarget::Kind::Page && buildPageTurned_) {
    if (section->currentPage >= section->pageCount) {
      if (currentSpineIndex + 1 < spineCount) {
        navTarget = NavigationTarget::makePage(0);
        currentSpineIndex++;
        section.reset();
      } else if (currentSpineIndex + 1 == spineCount) {
        navTarget = NavigationTarget::makeLastPage();
        currentSpineIndex++;
        section.reset();
      } else {
        section->currentPage = std::max(0, section->pageCount - 1);
      }
    } else if (section->currentPage < 0) {
      section->currentPage = 0;
    }
  } else if (!buildResolvedAnchor_) {
    navTarget.resolveInto(*section, currentSpineIndex);
  }
  completedBuildDisplayPage_ = (renderer.isX3() || buildLastPaintedHadImages_) && section && !buildingPopupShown_
                                   ? buildLastPaintedPage_ : -1;
  remapBookmarksForSection();
  anchorNavTargetToCurrentPage();
  forceLoadLargeImages = false;
  pageHasPlaceholders = false;
  buildingPopupShown_ = false;
  buildDisplayedPage_ = -1;
  buildLastPaintedPage_ = -1;
  buildLastPaintedHadImages_ = false;
  buildImageRetryAt_ = 0;
  buildResolvedAnchor_ = false;
  requestUpdate();  // -> Normal pass renders the resolved page (with AA)
}

// Translate an absolute percent into a spine index plus a normalized position
// within that spine so we can jump after the section is loaded.
void EpubReaderActivity::jumpToPercent(int percent) {
  if (!epub) {
    return;
  }

  const size_t bookSize = epub->getBookSize();
  if (bookSize == 0) {
    return;
  }

  // Normalize input to 0-100 to avoid invalid jumps.
  percent = clampPercent(percent);

  // Convert percent into a byte-like absolute position across the spine sizes.
  // Use an overflow-safe computation: (bookSize / 100) * percent + (bookSize % 100) * percent / 100
  size_t targetSize =
      (bookSize / 100) * static_cast<size_t>(percent) + (bookSize % 100) * static_cast<size_t>(percent) / 100;
  if (percent >= 100) {
    // Ensure the final percent lands inside the last spine item.
    targetSize = bookSize - 1;
  }

  const int spineCount = epub->getSpineItemsCount();
  if (spineCount == 0) {
    return;
  }

  int targetSpineIndex = spineCount - 1;
  size_t prevCumulative = 0;

  for (int i = 0; i < spineCount; i++) {
    const size_t cumulative = epub->getCumulativeSpineItemSize(i);
    if (targetSize <= cumulative) {
      // Found the spine item containing the absolute position.
      targetSpineIndex = i;
      prevCumulative = (i > 0) ? epub->getCumulativeSpineItemSize(i - 1) : 0;
      break;
    }
  }

  const size_t cumulative = epub->getCumulativeSpineItemSize(targetSpineIndex);
  const size_t spineSize = (cumulative > prevCumulative) ? (cumulative - prevCumulative) : 0;
  float spineProgress =
      (spineSize == 0) ? 0.0f : static_cast<float>(targetSize - prevCumulative) / static_cast<float>(spineSize);
  if (spineProgress < 0.0f)
    spineProgress = 0.0f;
  else if (spineProgress > 1.0f)
    spineProgress = 1.0f;

  // Reset state so render() reloads and repositions on the target spine.
  {
    RenderLock lock(*this);
    currentSpineIndex = targetSpineIndex;
    navTarget = NavigationTarget::makePercent(spineProgress);
    section.reset();
  }
}

void EpubReaderActivity::openChapterSelection() {
  if (!epub) return;
  const int tocIndex = section ? section->getTocIndexForPage(section->currentPage)
                               : epub->getTocIndexForSpineIndex(currentSpineIndex);
  startActivityForResult(std::make_unique<EpubReaderChapterSelectionActivity>(
                             renderer, mappedInput, epub, sourceBookPath(*epub), currentSpineIndex, tocIndex),
                         [this](const ActivityResult& result) {
                           if (!result.isCancelled) selectChapter(std::get<ChapterResult>(result.data));
                         });
}

void EpubReaderActivity::selectChapter(const ChapterResult& chapter) {
  RenderLock lock(*this);
  ReaderUtils::requestReaderTransitionRefresh(renderer);
  const auto page = chapter.tocIndex && chapter.spineIndex == currentSpineIndex && section &&
                            !section->hasActiveBuild()
                        ? section->getPageForTocIndex(*chapter.tocIndex)
                        : std::nullopt;
  if (page) {
    section->currentPage = *page;
    anchorNavTargetToCurrentPage();
    forceLoadLargeImages = false;
    pageHasPlaceholders = false;
    return;
  }
  navTarget = chapter.tocIndex ? NavigationTarget::makeTocIndex(*chapter.tocIndex) : NavigationTarget::makePage(0);
  if (chapter.spineIndex == currentSpineIndex && section && section->hasActiveBuild() && !epub->isFb2Package()) {
    // A menu jump within this still-building EPUB spine can use its live anchor
    // table. Preserve already indexed pages instead of restarting the whole build.
    if (chapter.tocIndex) {
      auto entry = epub->getTocItem(*chapter.tocIndex);
      if (entry.anchor.empty()) navTarget = NavigationTarget::makePage(0);
      else section->watchBuildAnchor(std::move(entry.anchor));
    }
    if (navTarget.kind == NavigationTarget::Kind::Page) section->currentPage = 0;
    buildDisplayedPage_ = -1;
    buildLastPaintedPage_ = -1;
    buildLastPaintedHadImages_ = false;
    buildImageRetryAt_ = 0;
    buildResolvedAnchor_ = false;
    buildPageTurned_ = false;
    forceLoadLargeImages = false;
    pageHasPlaceholders = false;
    return;
  }
  currentSpineIndex = chapter.spineIndex;
  section.reset();
}

void EpubReaderActivity::onReaderMenuConfirm(EpubReaderMenuActivity::MenuAction action) {
  switch (action) {
    case EpubReaderMenuActivity::MenuAction::DICTIONARY:
      startClipSelection(ClippingHighlightStyle::Marker, true);
      break;
    case EpubReaderMenuActivity::MenuAction::SELECT_DICTIONARY:
      openDictionarySelection();
      break;
    case EpubReaderMenuActivity::MenuAction::SELECT_CHAPTER:
      openChapterSelection();
      break;
    case EpubReaderMenuActivity::MenuAction::READING_PROFILES:
      startActivityForResult(
          std::make_unique<ReadingProfilesActivity>(renderer, mappedInput), [this](const ActivityResult& result) {
            if (result.isCancelled || !std::holds_alternative<MenuResult>(result.data)) return;
            const auto& profile = std::get<MenuResult>(result.data);
            applyBookReaderOverrides(bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
                                     bookSdFontFamilyOverride, profile.fontSizeOverride, bookBionicReadingOverride,
                                     bookParagraphAlignmentOverride, bookTextAntiAliasingOverride,
                                     bookHyphenationOverride, bookFontSizeNormalizationOverride, bookGuideDotsOverride,
                                     bookInlineFootnotePreviewsOverride, profile.lineHeightPercentOverride);
          });
      break;
    case EpubReaderMenuActivity::MenuAction::FOOTNOTES: {
      openFootnotes();
      break;
    }
    case EpubReaderMenuActivity::MenuAction::GO_TO_PERCENT: {
      float bookProgress = 0.0f;
      if (epub && epub->getBookSize() > 0 && section && section->pageCount > 0) {
        const float chapterProgress = static_cast<float>(section->currentPage) / static_cast<float>(section->pageCount);
        bookProgress = epub->calculateProgress(currentSpineIndex, chapterProgress) * 100.0f;
      }
      const int initialPercent = clampPercent(static_cast<int>(bookProgress + 0.5f));
      startActivityForResult(
          std::make_unique<EpubReaderPercentSelectionActivity>(renderer, mappedInput, initialPercent),
          [this](const ActivityResult& result) {
            if (!result.isCancelled) {
              jumpToPercent(std::get<PercentResult>(result.data).percent);
            }
          });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::GO_TO_PRINTED_PAGE: {
      if (!epub) break;
      // Integer label range for the numeric input's bounds. Streamed (not loadPrintedPageList) so
      // the whole list is never held in RAM — see Epub::hasNumericPrintedPages for why.
      int minLabel = 0;
      int maxLabel = 0;
      if (!epub->getPrintedPageLabelRange(minLabel, maxLabel)) {
        break;  // no integer labels — shouldn't happen if the menu item was shown
      }

      // Pre-fill with the printed page the reader is currently on (or the nearest one before
      // it — rendered device pages rarely carry an anchor themselves, but they sit between
      // two printed pages, so the closest prior anchor is the "you're here" hint). Falls
      // back to the lowest integer label in the book if no prior anchor exists.
      int initialValue = minLabel;
      if (section) {
        if (const auto rawLabel =
                section->getNearestPrintedPageLabelAtOrBefore(static_cast<uint16_t>(section->currentPage))) {
          if (const auto n = parsePrintedPageLabel(*rawLabel)) {
            initialValue = *n;
          }
        }
      }

      startActivityForResult(
          std::make_unique<EpubReaderPrintedPageInputActivity>(renderer, mappedInput, initialValue, minLabel, maxLabel),
          [this](const ActivityResult& result) {
            if (result.isCancelled) return;
            const auto& pick = std::get<PrintedPageResult>(result.data);
            // pick.label is always a numeric string (std::to_string of the picked value). Resolve it
            // back to a (href, anchor) by streaming the list again — no full-list vector retained.
            const auto value = parsePrintedPageLabel(pick.label);
            if (!value) return;
            const auto entry = epub->findPrintedPageByLabel(*value);
            if (!entry) {
              LOG_DBG("ERS", "printed-page jump: label '%s' not found in pagelist", pick.label.c_str());
              return;
            }
            const int spineIdx = epub->resolveHrefToSpineIndex(entry->href);
            if (spineIdx < 0) {
              LOG_DBG("ERS", "printed-page jump: could not resolve spine for href=%s", entry->href.c_str());
              return;
            }
            {
              RenderLock lock(*this);
              currentSpineIndex = spineIdx;
              navTarget =
                  entry->anchor.empty() ? NavigationTarget::makePage(0) : NavigationTarget::makeAnchor(entry->anchor);
              section.reset();
            }
            requestUpdate();
          });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::DISPLAY_QR: {
      if (section && section->currentPage >= 0 && section->currentPage < section->pageCount) {
        auto p = section->loadPageFromSectionFile();
        if (p) {
          std::string fullText;
          for (const auto& el : p->elements) {
            if (el->getTag() == TAG_PageLine) {
              const auto& line = static_cast<const PageLine&>(*el);
              if (line.getBlock()) {
                const auto& block = *line.getBlock();
                const uint16_t wordCount = block.wordCount();
                for (uint16_t i = 0; i < wordCount; ++i) {
                  if (!fullText.empty()) fullText += " ";
                  fullText += block.wordText(i);
                }
              }
            }
          }
          if (!fullText.empty()) {
            startActivityForResult(std::make_unique<QrDisplayActivity>(renderer, mappedInput, fullText),
                                   [this](const ActivityResult& result) {});
            break;
          }
        }
      }
      // If no text or page loading failed, just close menu
      requestUpdate();
      break;
    }
    case EpubReaderMenuActivity::MenuAction::STAR_PAGE:
      toggleCurrentBookmark();
      break;
    case EpubReaderMenuActivity::MenuAction::STARRED_PAGES: {
      startActivityForResult(std::make_unique<StarredPagesActivity>(renderer, mappedInput, bookmarkStore, epub),
                             [this](const ActivityResult& result) {
                               if (!result.isCancelled) {
                                 const auto& starred = std::get<StarredPageResult>(result.data);
                                 openAnnotation(starred.spineIndex, starred.pageNumber, 0, starred.previewAnchor,
                                                starred.fullNote, starred.textAnchor);
                               }
                             });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::CREATE_CLIPPING_MARKER:
      startClipSelection(ClippingHighlightStyle::Marker);
      break;
    case EpubReaderMenuActivity::MenuAction::CREATE_CLIPPING_UNDERLINE:
      startClipSelection(ClippingHighlightStyle::Underline);
      break;
    case EpubReaderMenuActivity::MenuAction::CREATE_CLIPPING_BLACK_MARKER:
      startClipSelection(ClippingHighlightStyle::BlackMarker);
      break;
    case EpubReaderMenuActivity::MenuAction::VIEW_CLIPPINGS: {
      startActivityForResult(std::make_unique<EpubReaderClippingsActivity>(renderer, mappedInput, clippingStore, *epub),
                             [this](const ActivityResult& result) {
                               if (!result.isCancelled) {
                                 const auto& clipping = std::get<ClippingJumpResult>(result.data);
                                 if (clipping.clippingIndex < clippingStore.getAll().size()) {
                                   const auto& saved = clippingStore.getAll()[clipping.clippingIndex];
                                   openAnnotation(clipping.spineIndex, clipping.page, clipping.pageCount,
                                                  saved.previewAnchor, saved.fullNote);
                                 }
                               }
                               requestUpdate();
                             });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::GO_HOME: {
      if (tryAutoPushOnClose()) return;
      onGoHome();
      return;
    }
    case EpubReaderMenuActivity::MenuAction::READING_STATS_FOR_BOOK: {
      // Jump to this book's detail screen using the same filename-hash docId
      // the session was opened with. The in-flight session's time isn't
      // visible here — it lands in the store only when end() runs on reader
      // exit. For a brand-new book that's never been finished a session yet
      // the screen will show "no data"; that's accurate.
      if (!epub) break;
      startActivityForResult(
          std::make_unique<ReadingStatsBookDetailActivity>(
              renderer, mappedInput, KOReaderDocumentId::calculateFromFilename(sourceBookPath(*epub))),
          [this](const ActivityResult&) { requestUpdate(); });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::BOOK_INFO: {
      if (!epub) break;
      startActivityForResult(std::make_unique<BookInfoActivity>(renderer, mappedInput, sourceBookPath(*epub)),
                             [this](const ActivityResult&) { requestUpdate(); });
      break;
    }
    case EpubReaderMenuActivity::MenuAction::MARK_AS_READ: {
      if (!epub) {
        break;
      }
      const int spineCount = epub->getSpineItemsCount();
      if (spineCount > 0) {
        const int lastSpineIndex = spineCount - 1;
        int lastPageIndex = 0;
        int lastPageCount = 0;
        if (section && currentSpineIndex == lastSpineIndex) {
          lastPageCount = section->pageCount;
          lastPageIndex = std::max(0, section->pageCount - 1);
        }
        if (lastPageCount > 0) {
          writeReaderProgressCache(epub->getCachePath(), lastSpineIndex, lastPageIndex, lastPageCount, 100);
        } else {
          writeReaderProgressCache(epub->getCachePath(), lastSpineIndex, 0, 0, 100);
        }
      }
      BookFinished::launchFinishedBookFlow(*this, renderer, mappedInput, sourceBookPath(*epub), epub->getSeries(),
                                           epub->getSeriesIndex(), epub->getAuthor());
      return;
    }
    case EpubReaderMenuActivity::MenuAction::DELETE_CACHE: {
      {
        RenderLock lock(*this);
        if (epub) {
          if (section && !section->hasActiveBuild() && section->currentPage >= 0 &&
              section->currentPage < section->pageCount && footnoteHistory.empty() && !isFullNoteView() &&
              annotationAnchor().empty()) {
            const int page = section->currentPage;
            saveProgress(currentSpineIndex, page, section->pageCount, capturePageTextAnchor(*section, page));
            pendingProgressSave.pending.store(false, std::memory_order_relaxed);
          }
          resetBackgroundBuild();
          section.reset();
          if (!epub->clearCache(/*preserveThumbs=*/true, /*preserveUserState=*/true)) {
            GUI.drawPopup(renderer, tr(STR_ERROR_GENERAL_FAILURE));
            delay(900);
          }
        }
      }
      onGoHome();
      return;
    }
    case EpubReaderMenuActivity::MenuAction::RENDER_BENCHMARK: {
#if ENABLE_BENCHMARKS
      runRenderBenchmark();
#endif  // ENABLE_BENCHMARKS
      break;
    }
    case EpubReaderMenuActivity::MenuAction::SCREENSHOT: {
      {
        RenderLock lock(*this);
        pendingScreenshot = true;
      }
      requestUpdate();
      break;
    }
    case EpubReaderMenuActivity::MenuAction::PULL_REMOTE: {
      // One-tap pull path: run network preconditions and apply remote progress
      // directly instead of showing an intermediate chooser screen.
      if (KOREADER_STORE.hasCredentials()) {
        launchKOReaderSync(SyncLaunchMode::PULL_REMOTE);
      }
      break;
    }
    case EpubReaderMenuActivity::MenuAction::PUSH_LOCAL: {
      // One-tap push path: run network preconditions and upload local progress
      // directly for KOReader-like "sync now" behavior.
      if (KOREADER_STORE.hasCredentials()) {
        launchKOReaderSync(SyncLaunchMode::PUSH_LOCAL);
      }
      break;
    }
  }
}

void EpubReaderActivity::applyPendingBookmarkJump() {
  auto& jump = APP_STATE.pendingBookmarkJump;
  if (!jump.active || !epub || jump.bookPath != sourceBookPath(*epub)) {
    return;
  }
  LOG_DBG("ERS", "Applying pending bookmark jump: spine=%u page=%u", jump.spineIndex, jump.pageNumber);
  if (jump.spineIndex >= static_cast<uint16_t>(epub->getSpineItemsCount())) {
    LOG_ERR("ERS", "Invalid bookmark jump spine index %u, resetting to 0", jump.spineIndex);
    jump.spineIndex = 0;
    jump.pageNumber = 0;
    jump.textAnchor.clear();
  }
  if (!jump.previewAnchor.empty() || jump.fullNote) {
    openAnnotation(jump.spineIndex, jump.pageNumber, 0, jump.previewAnchor, jump.fullNote, jump.textAnchor);
  } else {
    currentSpineIndex = jump.spineIndex;
    navTarget = NavigationTarget::makeTextAnchor(jump.textAnchor, jump.pageNumber);
    navTarget.cachedSpineIdx = jump.spineIndex;
    if (jump.textAnchor.empty() &&
        !writeReaderProgressCache(epub->getCachePath(), jump.spineIndex, jump.pageNumber, 0, 0)) {
      LOG_ERR("ERS", "Failed to persist bookmark jump to progress.bin; live state still seeded");
    }
  }
  jump.clear();
  APP_STATE.saveToFile();
}

void EpubReaderActivity::applyOrientation(const uint8_t orientation) {
  // No-op if the selected orientation matches current settings.
  if (SETTINGS.orientation == orientation) {
    return;
  }

  // Preserve current reading position so we can restore after reflow.
  {
    RenderLock lock(*this);
    preservePositionForRelayout();

    // Persist the selection so the reader keeps the new orientation on next launch.
    SETTINGS.orientation = orientation;
    SETTINGS.saveToFile();

    // Update renderer orientation to match the new logical coordinate system.
    ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);

    // Reset section to force re-layout in the new orientation.
    section.reset();
  }
}

void EpubReaderActivity::stopAutomaticPageTurn() {
  if (!automaticPageTurnActive) {
    return;
  }

  automaticPageTurnActive = false;

  if (UITheme::getStatusBarHeight(true) == UITheme::getStatusBarHeight()) {
    return;
  }

  // Preserve current reading position so we can restore after reflow.
  RenderLock lock(*this);
  preservePositionForRelayout();
  pendingPreRender = false;
  usePreRenderedBuffer = false;
  preRenderedPage.ready = false;
  pendingGrayscale_ = {};
  section.reset();
}

void EpubReaderActivity::toggleAutoPageTurn(const uint8_t selectedPageTurnOption) {
  if (selectedPageTurnOption == 0 || selectedPageTurnOption >= std::size(PAGE_TURN_LABELS)) {
    stopAutomaticPageTurn();
    return;
  }

  lastPageTurnTime = millis();
  // calculates page turn duration by dividing by number of pages
  pageTurnDuration = (1UL * 60 * 1000) / PAGE_TURN_LABELS[selectedPageTurnOption];
  automaticPageTurnActive = true;

  // Reset cached section when automatic page turn adds a forced status item band.
  if (UITheme::getStatusBarHeight(true) != UITheme::getStatusBarHeight()) {
    // Preserve current reading position so we can restore after reflow.
    RenderLock lock(*this);
    preservePositionForRelayout();
    section.reset();
  }
}

void EpubReaderActivity::preservePositionForRelayout() {
  if (!section || section->hasActiveBuild() || section->currentPage < 0 ||
      section->currentPage >= section->pageCount) {
    return;
  }
  const int page = section->currentPage;
  const auto paragraph = section->getParagraphIndexForPage(page);
  auto text = capturePageTextAnchor(*section, page);
  if (!text.empty()) {
    if (footnoteHistory.empty() && !isFullNoteView() && annotationAnchor().empty()) {
      // Preserve the anchor even if reindexing restarts the reader under memory pressure.
      saveProgress(currentSpineIndex, page, section->pageCount, text);
      pendingProgressSave.pending.store(false, std::memory_order_relaxed);
    }
    navTarget = NavigationTarget::makeTextAnchor(std::move(text), page, paragraph);
  } else if (paragraph) {
    navTarget = NavigationTarget::makeParagraph(*paragraph, page);
  } else {
    navTarget = NavigationTarget::makePage(page);
  }
  navTarget.cachedPageCount = section->pageCount;
  navTarget.cachedSpineIdx = currentSpineIndex;
}

void EpubReaderActivity::applyBookReaderOverrides(const int8_t embeddedStyleOverride,
                                                  const int8_t imageRenderingOverride, const int8_t fontFamilyOverride,
                                                  const std::string& sdFontFamilyOverride,
                                                  const int8_t fontSizeOverride, const bool bionicReadingOverride,
                                                  const int8_t paragraphAlignmentOverride,
                                                  const uint8_t fontPointSizeOverride) {
  applyBookReaderOverrides(embeddedStyleOverride, imageRenderingOverride, fontFamilyOverride, sdFontFamilyOverride,
                           fontSizeOverride, static_cast<int8_t>(bionicReadingOverride ? 1 : 0),
                           paragraphAlignmentOverride, bookTextAntiAliasingOverride, bookHyphenationOverride,
                           bookFontSizeNormalizationOverride, bookGuideDotsOverride, bookInlineFootnotePreviewsOverride,
                           bookLineHeightPercentOverride, fontPointSizeOverride);
}

void EpubReaderActivity::applyBookReaderOverrides(
    const int8_t embeddedStyleOverride, const int8_t imageRenderingOverride, const int8_t fontFamilyOverride,
    const std::string& sdFontFamilyOverride, const int8_t fontSizeOverride, const int8_t bionicReadingOverride,
    const int8_t paragraphAlignmentOverride, const int8_t textAntiAliasingOverride, const int8_t hyphenationOverride,
    const int8_t fontSizeNormalizationOverride, const int8_t guideDotsOverride,
    const int8_t inlineFootnotePreviewsOverride, const int16_t lineHeightPercentOverride,
    const uint8_t fontPointSizeOverride, const BookTextOverrides* textOverrides) {
  if (!epub) {
    return;
  }

  // Built-in and SD font overrides are mutually exclusive; explicit built-in wins.
  int8_t normalizedFontFamilyOverride = fontFamilyOverride;
  std::string normalizedSdFontFamilyOverride = sdFontFamilyOverride;
  if (normalizedFontFamilyOverride >= 0) {
    normalizedSdFontFamilyOverride.clear();
  } else if (!normalizedSdFontFamilyOverride.empty()) {
    normalizedFontFamilyOverride = -1;
  }

  // Guide dots are excluded from this comparison on purpose: they are render-time
  // only (see TextBlock::setGuideDots), so a guide-dots-only change must not fall
  // through to the section relayout below.
  const auto& newText = textOverrides ? *textOverrides : bookTextOverrides;
  const bool classic = gpio.deviceIsX4Classic();
  const bool layoutOverridesUnchanged =
      bookTextOverrides.sideMargin == newText.sideMargin && bookTextOverrides.topMargin == newText.topMargin &&
      bookTextOverrides.bottomMargin == newText.bottomMargin &&
      bookTextOverrides.paragraphSpacing == newText.paragraphSpacing &&
      bookEmbeddedStyleOverride == embeddedStyleOverride && bookImageRenderingOverride == imageRenderingOverride &&
      bookFontFamilyOverride == normalizedFontFamilyOverride &&
      bookSdFontFamilyOverride == normalizedSdFontFamilyOverride && bookFontSizeOverride == fontSizeOverride &&
      bookFontPointSizeOverride == fontPointSizeOverride && bookBionicReadingOverride == bionicReadingOverride &&
      bookParagraphAlignmentOverride == paragraphAlignmentOverride &&
      (classic || bookTextAntiAliasingOverride == textAntiAliasingOverride) &&
      bookHyphenationOverride == hyphenationOverride &&
      bookFontSizeNormalizationOverride == fontSizeNormalizationOverride &&
      bookInlineFootnotePreviewsOverride == inlineFootnotePreviewsOverride &&
      bookLineHeightPercentOverride == lineHeightPercentOverride;

  if (layoutOverridesUnchanged && bookGuideDotsOverride == guideDotsOverride && bookTextOverrides == newText &&
      bookTextAntiAliasingOverride == textAntiAliasingOverride) {
    return;
  }

  const bool bookPaintChanged =
      BookTextOverrides::value(bookTextOverrides.darkness, SETTINGS.textDarkness) !=
          BookTextOverrides::value(newText.darkness, SETTINGS.textDarkness) ||
      (classic && getEffectiveTextAntiAliasing() !=
          (BookTextOverrides::value(textAntiAliasingOverride, SETTINGS.textAntiAliasing) != 0));
  bookEmbeddedStyleOverride = embeddedStyleOverride;
  bookImageRenderingOverride = imageRenderingOverride;
  bookFontFamilyOverride = normalizedFontFamilyOverride;
  bookSdFontFamilyOverride = normalizedSdFontFamilyOverride;
  bookFontSizeOverride = fontSizeOverride;
  bookFontPointSizeOverride = fontPointSizeOverride;
  bookBionicReadingOverride = bionicReadingOverride;
  bookParagraphAlignmentOverride = paragraphAlignmentOverride;
  bookTextAntiAliasingOverride = textAntiAliasingOverride;
  bookHyphenationOverride = hyphenationOverride;
  bookFontSizeNormalizationOverride = fontSizeNormalizationOverride;
  bookGuideDotsOverride = guideDotsOverride;
  bookInlineFootnotePreviewsOverride = inlineFootnotePreviewsOverride;
  bookLineHeightPercentOverride = lineHeightPercentOverride;
  bookTextOverrides = newText;
  RECENT_BOOKS.setReaderOverrides(
      sourceBookPath(*epub), bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
      bookSdFontFamilyOverride, bookFontSizeOverride, bookBionicReadingOverride, bookParagraphAlignmentOverride,
      bookTextAntiAliasingOverride, bookHyphenationOverride, bookFontSizeNormalizationOverride, bookGuideDotsOverride,
      bookInlineFootnotePreviewsOverride, bookLineHeightPercentOverride, bookFontPointSizeOverride, &bookTextOverrides);

  if (layoutOverridesUnchanged) {
    if (bookPaintChanged) {
      RenderLock lock(*this);
      pendingPreRender = false;
      usePreRenderedBuffer = false;
      preRenderedPage.ready = false;
      // Repaint the existing page cleanly after switching between gray and
      // B/W ink. The ordinary page-turn cadence resumes after this frame.
      renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
      requestUpdate();
    }
    return;
  }

  // A changed override forces a full section relayout (section.reset() below → rebuild with the
  // "Indexing…" popup). That popup FAST-refreshes against whatever is on the panel; when the change
  // arrived via the full-screen selector, the extra menu/submenu/selector redraws leave the FAST
  // baseline out of sync and the popup box ghosts. Arm a one-shot HALF so drawPopup() establishes a
  // clean baseline — the same deliberate-transition signal the chapter/percent/footnote jumps use
  // (hasRefreshOverridePending() at the popup then also arms forceHalfRefreshAfterPopup_ for the
  // first content page). Reached only when something actually changed (early-out above), so routine
  // no-op reopens of the menu don't pay for it.
  // The reader menu is a lower-screen overlay. A HALF refresh here produces a
  // visible full-panel flash; keep its first paint on the differential fast path.
  renderer.setNextDisplayRefreshMode(HalDisplay::FAST_REFRESH);

  RenderLock lock(*this);
  if (section && !section->hasActiveBuild()) {
    const auto& bookmarks = bookmarkStore.getAll();
    bool migrated = false;
    for (size_t index = 0; index < bookmarks.size(); ++index) {
      const auto& bookmark = bookmarks[index];
      if (bookmark.spineIndex == currentSpineIndex && bookmark.textAnchor.empty() &&
          bookmark.previewAnchor == annotationAnchor() && bookmark.fullNote == isFullNoteView()) {
        migrated |= bookmarkStore.setTextAnchor(index, capturePageTextAnchor(*section, bookmark.pageNumber));
      }
    }
    if (migrated && bookmarkStore.save()) {
      GLOBAL_BOOKMARKS.syncFromStore(bookmarkStore, sourceBookPath(*epub), epub->getCachePath(), epub->getTitle(), false);
    }
  }
  preservePositionForRelayout();
  resetBackgroundBuild();
  preRenderedPage.ready = false;
  section.reset();
  // Resolution only returns an already loaded SD size. Reload after releasing the
  // old layout, while the render lock prevents drawing with stale font pointers.
  ensureSdFontLoadedForPath(sourceBookPath(*epub).c_str());
}

bool EpubReaderActivity::getEffectiveEmbeddedStyle() const {
  if (bookEmbeddedStyleOverride >= 0) {
    return bookEmbeddedStyleOverride != 0;
  }
  return SETTINGS.embeddedStyle != 0;
}

bool EpubReaderActivity::getEffectiveBionicReading() const {
  if (bookBionicReadingOverride >= 0) {
    return bookBionicReadingOverride > 0;
  }
  return SETTINGS.bionicReading;
}

uint8_t EpubReaderActivity::getEffectiveImageRendering() const {
  if (bookImageRenderingOverride >= 0) {
    return static_cast<uint8_t>(bookImageRenderingOverride);
  }
  return SETTINGS.imageRendering;
}

bool EpubReaderActivity::getEffectiveTextAntiAliasing() const {
  if (bookTextAntiAliasingOverride >= 0) {
    return bookTextAntiAliasingOverride != 0;
  }
  return SETTINGS.textAntiAliasing != 0;
}

bool EpubReaderActivity::useSinglePassTextAntialiasing(const Page& page) const {
  return gpio.deviceIsX4Classic() && !renderer.isDarkMode() && getEffectiveTextAntiAliasing() && !page.hasImages() &&
         renderer.getTextDarkness() >= 2;
}

bool EpubReaderActivity::getEffectiveHyphenation() const {
  if (bookHyphenationOverride >= 0) {
    return bookHyphenationOverride != 0;
  }
  return SETTINGS.hyphenationEnabled != 0;
}

bool EpubReaderActivity::getEffectiveFontSizeNormalization() const {
  if (bookFontSizeNormalizationOverride >= 0) {
    return bookFontSizeNormalizationOverride != 0;
  }
  return SETTINGS.fontSizeNormalization != 0;
}

bool EpubReaderActivity::getEffectiveGuideDots() const {
  if (bookGuideDotsOverride >= 0) {
    return bookGuideDotsOverride != 0;
  }
  return SETTINGS.guideDots != 0;
}

bool EpubReaderActivity::getEffectiveInlineFootnotePreviews() const {
  if (bookInlineFootnotePreviewsOverride >= 0) {
    return bookInlineFootnotePreviewsOverride != 0;
  }
  return SETTINGS.inlineFootnotePreviews != 0;
}

uint8_t EpubReaderActivity::getEffectiveParagraphAlignment() const {
  if (bookParagraphAlignmentOverride >= 0) {
    return static_cast<uint8_t>(bookParagraphAlignmentOverride);
  }
  return SETTINGS.paragraphAlignment;
}

float EpubReaderActivity::getEffectiveReaderLineCompression() const {
  if (bookLineHeightPercentOverride >= CrossPointSettings::MIN_LINE_HEIGHT_PERCENT &&
      bookLineHeightPercentOverride <= CrossPointSettings::MAX_LINE_HEIGHT_PERCENT) {
    return static_cast<float>(bookLineHeightPercentOverride) / 100.0f;
  }
  return SETTINGS.getReaderLineCompression();
}

int EpubReaderActivity::getEffectiveReaderFontId() const {
  // Per-book font override: when set, force a specific BUILT-IN family even if
  // an SD card font is the global default. This makes the override predictable
  // ("override forces back to a known built-in") and avoids surprising users
  // who set the override before they had any SD fonts.
  const uint8_t point = bookFontPointSizeOverride ? bookFontPointSizeOverride
                                                  : (bookFontSizeOverride >= 0 ? 0 : SETTINGS.readerFontPointSize);
  const uint8_t fontSize =
      bookFontPointSizeOverride
          ? reader_font_size::nearestNamedSize(bookFontPointSizeOverride)
          : (bookFontSizeOverride >= 0 ? static_cast<uint8_t>(bookFontSizeOverride) : SETTINGS.fontSize);
  if (bookFontFamilyOverride >= 0) {
    return CrossPointSettings::getBuiltinReaderFontId(static_cast<uint8_t>(bookFontFamilyOverride), fontSize);
  }
  if (!bookSdFontFamilyOverride.empty()) {
    const int id = resolveSdCardFontId(bookSdFontFamilyOverride.c_str(), fontSize, point);
    if (id != 0) return id;
  }
  if (SETTINGS.sdFontFamilyName[0] != '\0') {
    const int id = resolveSdCardFontId(SETTINGS.sdFontFamilyName, fontSize, point);
    if (id != 0) return id;
  }
  return CrossPointSettings::getBuiltinReaderFontId(SETTINGS.fontFamily, fontSize);
}

// Sibling-size ladder for a built-in body font: every size of the same family, with its
// point size expressed as a percent of the body's. Deterministic from the fontId ALONE —
// the section-cache property hash deliberately excludes the ladder on that basis, so any
// path that rebuilds a section (foreground, background, sleep) derives an identical ladder
// from the same fontId. Unknown ids (SD-card fonts, one loaded size) get an empty ladder,
// which keeps the pure-scale fallback.
//
// Glyph-cache note: an earlier taller-heading-font attempt thrashed the FontDecompressor's
// four page slots. Two things changed since: FontCacheManager now prewarms per fontId, and
// the parser caps sections at ONE auxiliary font (body R/B/I + aux R = exactly four slots).
static FontSizeLadder buildReaderFontSizeLadder(const int bodyFontId) {
  static constexpr uint8_t kSizeEnums[] = {CrossPointSettings::SMALL, CrossPointSettings::MEDIUM,
                                           CrossPointSettings::LARGE};
  static constexpr uint8_t kPointSizes[] = {12, 14, 16};
  static constexpr uint8_t kFamilies[] = {CrossPointSettings::NOTOSANS};

  FontSizeLadder ladder;
  for (const uint8_t family : kFamilies) {
    for (size_t i = 0; i < sizeof(kSizeEnums); ++i) {
      if (CrossPointSettings::getBuiltinReaderFontId(family, kSizeEnums[i]) != bodyFontId) continue;
      const uint8_t bodyPt = kPointSizes[i];
      for (size_t j = 0; j < sizeof(kSizeEnums); ++j) {
        ladder.addRung(CrossPointSettings::getBuiltinReaderFontId(family, kSizeEnums[j]),
                       static_cast<uint16_t>(kPointSizes[j] * 100 / bodyPt));
      }
      return ladder;
    }
  }
  return ladder;  // SD font or unknown id: empty ladder = scale-only fallback
}

void EpubReaderActivity::NavigationTarget::resolveInto(Section& sec, int spineIndex) const {
  // Resolve to a baseline page first. Each branch records whether it produced a
  // precise page (LUT/anchor hit, percent jump, explicit page) or only an estimate.
  // The estimate path runs cross-spine rescale + clamp at the end; the precise path
  // skips both because LUT pages are already in the target spine's coordinate system.
  bool isEstimate = false;

  switch (kind) {
    case Kind::LastPage: {
      sec.currentPage = (sec.pageCount > 0) ? sec.pageCount - 1 : 0;
      break;
    }

    case Kind::TocIndex: {
      if (const auto p = sec.getPageForTocIndex(tocIndex)) {
        sec.currentPage = *p;
      }
      break;
    }

    case Kind::Anchor: {
      if (const auto p = sec.getPageForAnchor(anchorStr)) {
        sec.currentPage = *p;
        LOG_DBG("ERS", "Resolved anchor '%s' -> page %d", anchorStr.c_str(), *p);
      } else {
        LOG_DBG("ERS", "Anchor '%s' not found; using fallback page %d", anchorStr.c_str(), fallbackPage);
        sec.currentPage = fallbackPage;
        isEstimate = true;
      }
      break;
    }

    case Kind::ListItem: {
      if (const auto p = sec.getPageForListItemIndex(lutIndex)) {
        sec.currentPage = *p;
        LOG_DBG("ERS", "Resolved li[%u] -> page %d", lutIndex, *p);
      } else if (const auto pp = sec.getPageForParagraphIndex(lutIndex)) {
        // Some <li>-anchored XPaths land in books where the LI LUT is empty (no <li>
        // inside <body>'s direct children, or all <li>s skipped). Fall back to the
        // paragraph LUT — the running indices coincide often enough to help, and
        // it's strictly better than dropping back to the estimate.
        sec.currentPage = *pp;
        LOG_DBG("ERS", "Li LUT miss for li[%u]; paragraph LUT -> page %d", lutIndex, *pp);
      } else {
        LOG_DBG("ERS", "Li[%u] not in LUT; using fallback page %d", lutIndex, fallbackPage);
        sec.currentPage = fallbackPage;
        isEstimate = true;
      }
      break;
    }

    case Kind::TextAnchor: {
      auto resolvedPage = findTextAnchorPage(sec, anchorStr, fallbackPage);
      if (!resolvedPage && lutIndex != UINT16_MAX) {
        resolvedPage = sec.getPageForParagraphIndex(lutIndex);
      }
      sec.currentPage = resolvedPage ? *resolvedPage : fallbackPage;
      isEstimate = !resolvedPage;
      break;
    }

    case Kind::Paragraph: {
      if (const auto p = sec.getPageForParagraphIndex(lutIndex)) {
        sec.currentPage = *p;
        LOG_DBG("ERS", "Resolved p[%u] -> page %d", lutIndex, *p);
      } else {
        LOG_DBG("ERS", "Paragraph LUT miss for p[%u]; using fallback page %d", lutIndex, fallbackPage);
        sec.currentPage = fallbackPage;
        isEstimate = true;
      }
      break;
    }

    case Kind::Percent: {
      if (sec.pageCount > 0) {
        int newPage = static_cast<int>(spineProgress * static_cast<float>(sec.pageCount));
        if (newPage >= sec.pageCount) newPage = sec.pageCount - 1;
        sec.currentPage = newPage;
      }
      break;
    }

    case Kind::Page: {
      sec.currentPage = page;
      isEstimate = true;
      break;
    }
  }

  // Cross-font / cross-spine rescaling: only for estimated pages. cachedPageCount
  // is the page count at the time the estimate was made — when it disagrees with
  // the section's current page count (reflow / different spine entirely), rescale
  // the estimate proportionally before clamping.
  if (isEstimate && cachedPageCount > 0 && cachedSpineIdx == spineIndex && sec.pageCount != cachedPageCount) {
    const float progress = static_cast<float>(sec.currentPage) / static_cast<float>(cachedPageCount);
    sec.currentPage = static_cast<int>(progress * static_cast<float>(sec.pageCount));
  }

  // Safety clamp for all paths — a LUT-derived page is also defensively clamped in
  // case the cache is somehow stale.
  if (sec.currentPage < 0) {
    LOG_DBG("ERS", "Clamping negative page %d to 0 (spine=%d cachedPageCount=%d)", sec.currentPage, spineIndex,
            cachedPageCount);
    sec.currentPage = 0;
  }
  if (sec.pageCount > 0 && sec.currentPage >= sec.pageCount) {
    LOG_DBG("ERS", "Clamping page %d to last page %d", sec.currentPage, sec.pageCount - 1);
    sec.currentPage = sec.pageCount - 1;
  }
}

void EpubReaderActivity::anchorNavTargetToCurrentPage() {
  if (!section) return;
  navTarget = NavigationTarget::makePage(section->currentPage);
  // A completed page count lets a later rebuild preserve the proportional
  // position if the layout changes. An active build only knows a partial count.
  if (!section->hasActiveBuild() && section->pageCount > 0) {
    navTarget.cachedPageCount = section->pageCount;
    navTarget.cachedSpineIdx = currentSpineIndex;
  }
}

bool EpubReaderActivity::stepPageState(const bool isForwardTurn) {
  {
    RenderLock lock(*this);
    if (!epub || !section) return false;
    // A note never changes chapters, including while its full text is being built.
    if (!footnoteHistory.empty()) {
      if (section->hasActiveBuild() && navTarget.kind != NavigationTarget::Kind::Page && !buildResolvedAnchor_) {
        return false;
      }
      const int available = section->hasActiveBuild() ? section->activeBuildPageCount() : section->pageCount;
      if (isForwardTurn && section->currentPage + 1 < available)
        ++section->currentPage;
      else if (!isForwardTurn && section->currentPage > 0)
        --section->currentPage;
      else
        return false;
      anchorNavTargetToCurrentPage();
      if (section->hasActiveBuild()) buildPageTurned_ = true;
      lastPageTurnTime = millis();
      forceLoadLargeImages = false;
      pageHasPlaceholders = false;
      return true;
    }
  }
  if (!epub || !section) {
    return false;
  }

  // Background-C in progress: the final page count isn't known yet, so navigate optimistically.
  // An explicit Page or confirmed text anchor has a meaningful position before completion.
  // Other targets are resolved when the build finishes. Forward advances the display
  // cursor (the SectionBuilding pass shows the page once C builds it, or the popup until then);
  // running past the real end is reconciled at completion (clamp / cross to the next spine). Back
  // past page 0 leaves the chapter, aborting the in-flight build via ~Section.
  if (section->hasActiveBuild()) {
    // The lock must cover the GUARDS, not just the mutation: the PreRender pass temporarily
    // sets section->currentPage to the page it is laying out, so a guard evaluated unlocked
    // can pass on that transient value and the mutation then lands on the restored one —
    // observed on-device as a back turn at page 0 reading a transient 1, then decrementing
    // the restored 0 to -1 (a visible "out of bounds" frame).
    RenderLock lock(*this);
    if (!section || !section->hasActiveBuild()) return false;
    if (navTarget.kind != NavigationTarget::Kind::Page && !buildResolvedAnchor_) return false;
    if (isForwardTurn) {
      section->currentPage++;
    } else if (section->currentPage > 0) {
      section->currentPage--;
    } else if (currentSpineIndex > 0) {
      navTarget = NavigationTarget::makeLastPage();
      currentSpineIndex--;
      section.reset();
    } else {
      return false;
    }
    // Persist mid-build turns too: the SectionBuilding pass never arms pendingProgressSave, so
    // without this a sleep/power-off during a long build resumes at the build-entry page (issue
    // #75). pageCount 0 = "unknown until completion" — the loader skips rescaling for it and the
    // first post-build render overwrites with the real count. Skipped when the back-cross branch
    // reset the section (position resolves when the previous spine loads).
    if (section) {
      anchorNavTargetToCurrentPage();
      buildPageTurned_ = true;
      pendingProgressSave.spineIndex = currentSpineIndex;
      pendingProgressSave.page = section->currentPage;
      pendingProgressSave.pageCount = 0;
      pendingProgressSave.pending.store(true, std::memory_order_release);
    }
    lastPageTurnTime = millis();
    forceLoadLargeImages = false;
    pageHasPlaceholders = false;
    return true;
  }

  // Serialize the WHOLE step decision against the render task, guards included: the
  // PreRender pass temporarily writes section->currentPage while laying out the next page,
  // so a guard evaluated outside the lock can pass on that transient value and the mutation
  // then lands on the restored one. Observed on-device: a back turn at page 0 read the
  // pre-render's transient 1, blocked on the lock, then decremented the restored 0 to -1 —
  // a visible "out of bounds" frame. The forward mirror can double-advance past the end.
  RenderLock lock(*this);

  // A 0-page section (permanently unparse-able chapter) has no within-chapter navigation,
  // but the user must still be able to cross spine boundaries to escape it.
  const bool hasPages = section->pageCount > 0;

  // NOTE: section changes served from cache or a completed Background-B build never release
  // the secondary buffer, so RED RAM baseline is intact and the first page uses a normal fast refresh.
  // When the secondary buffer IS released+reallocated (indexing path, image-warm pass, OOM recovery),
  // the release site immediately calls syncRedRamFromFrameBuffer() to restore the correct baseline.
  if (isForwardTurn) {
    if (hasPages && section->currentPage < section->pageCount - 1) {
      section->currentPage++;
    } else if (currentSpineIndex + 1 < epub->getSpineItemsCount()) {
      navTarget = NavigationTarget::makePage(0);
      currentSpineIndex++;
      section.reset();
    } else if (currentSpineIndex + 1 == epub->getSpineItemsCount()) {
      navTarget = NavigationTarget::makeLastPage();
      currentSpineIndex++;
      section.reset();
    } else {
      return false;
    }
  } else {
    if (hasPages && section->currentPage > 0) {
      section->currentPage--;
    } else if (currentSpineIndex > 0) {
      navTarget = NavigationTarget::makeLastPage();
      currentSpineIndex--;
      section.reset();
    } else {
      return false;
    }
  }

  // Cross-spine branches reset section and already carry their own target.
  anchorNavTargetToCurrentPage();
  lastPageTurnTime = millis();
  forceLoadLargeImages = false;
  pageHasPlaceholders = false;
  return true;
}

void EpubReaderActivity::pageTurn(bool isForwardTurn) {
  bool atNoteEnd = false;
  {
    RenderLock lock(*this);
    atNoteEnd = isForwardTurn && !footnoteHistory.empty() && section && !section->hasActiveBuild() &&
                section->currentPage + 1 >= section->pageCount;
  }
  if (atNoteEnd) {
    openFootnoteMenu();
    return;
  }
  // Cancel any pending deferred AA pass — it belongs to the page we're leaving.
  pendingGrayscale_ = {};

  // NOTE: Background-B's borrowed framebuffer is deliberately NOT reclaimed here. This runs on
  // the loop task without the render lock, and handing a framebuffer back from under the render
  // task is not something a flag assignment's worth of racing tolerates. The reclaim belongs to
  // recoverSecondaryBufferIfNeeded(), which render() calls before any pass draws — early enough
  // that this page turn still renders with AA, and serialised by the lock render() already holds.

  // If the "Indexing..." popup is currently on screen and the user turns the page/section now, the
  // destination page replaces a dark popup box on the X4 baseline. Whether it lands via a now-built
  // page (displayBuildPage) or by abandoning the build to an adjacent cached section (renderContents
  // Normal pass), a FAST diff against the popup frame leaves a ghost outline. Arm the post-popup HALF
  // so the replacing page establishes a clean baseline. This is a deliberate navigation away from the
  // popup — NOT the routine forward-reading crossing the cold-open/deliberate-jump gating protects —
  // so it doesn't reintroduce the "every section traversal pays a slow refresh" cost. X3's fast
  // differential reads the controller's DTM1 (drawPopup updated it correctly), so it never ghosts.
  if (!renderer.isX3() && buildingPopupShown_) {
    forceHalfRefreshAfterPopup_ = true;
  }

  auto logPageTurnWindowIfReady = [this]() {
    if (pageTurnStatsWindow.turns < PAGE_TURN_STATS_WINDOW_SIZE) {
      return;
    }
    const unsigned long hitRatePct =
        (static_cast<unsigned long>(pageTurnStatsWindow.preRenderHits) * 100UL) / pageTurnStatsWindow.turns;
    const unsigned long avgPreRenderMs =
        pageTurnStatsWindow.preRenderHits > 0
            ? (pageTurnStatsWindow.totalPreRenderMs / pageTurnStatsWindow.preRenderHits)
            : 0UL;
    const unsigned long avgIdleSlackMs =
        pageTurnStatsWindow.preRenderHits > 0
            ? (pageTurnStatsWindow.totalIdleSlackMs / pageTurnStatsWindow.preRenderHits)
            : 0UL;
    const uint16_t preRenderMisses = pageTurnStatsWindow.preRenderMisses;
    LOG_DBG("ERS",
            "PageTurn agg(%u): turns=%u prerenderHits=%u prerenderMisses=%u hitRatePct=%lu avgPreRenderMs=%lu "
            "avgIdleSlackMs=%lu",
            PAGE_TURN_STATS_WINDOW_SIZE, pageTurnStatsWindow.turns, pageTurnStatsWindow.preRenderHits, preRenderMisses,
            hitRatePct, avgPreRenderMs, avgIdleSlackMs);
    pageTurnStatsWindow = {};
  };

  const bool hadPreRenderedCandidate =
      isForwardTurn && section && preRenderedPage.ready && preRenderedPage.spineIndex == currentSpineIndex;
  const int expectedNextPage = (section ? section->currentPage + 1 : -1);

  if (isForwardTurn && section && preRenderedPage.ready && preRenderedPage.spineIndex == currentSpineIndex &&
      preRenderedPage.pageIndex == section->currentPage + 1) {
    // Fast path: the frame buffer already holds the next page content. Advance state here on the
    // loop task, then hand off to render() via usePreRenderedBuffer — all display work (status
    // bar, flush, AA pass) stays on the render task where it belongs.
    //
    // Serialize the shared-state mutation against the render task: the PreRender pass temporarily
    // writes section->currentPage and rewrites preRenderedPage, so reading/advancing them here
    // without the lock races (stale buffer shown, or a torn section pointer → reboot). Acquire the
    // lock, then re-check the condition under it — the render task may have invalidated the
    // pre-render between the unlocked test above and the lock.
    RenderLock lock;
    // cppcheck-suppress knownConditionTrueFalse ; render task mutates these concurrently
    if (!(section && preRenderedPage.ready && preRenderedPage.spineIndex == currentSpineIndex &&
          preRenderedPage.pageIndex == section->currentPage + 1)) {
      lock.unlock();
      if (!stepPageState(isForwardTurn)) {
        return;
      }
      if (footnoteHistory.empty()) {
        sessionPagesAdvanced++;
        globalReadingSessionTracker().onPageTurn();
      }
      preRenderedPage.ready = false;
      pendingPreRender = false;
      requestUpdate();
      return;
    }
    const unsigned long nowMs = millis();
    const unsigned long idleSlackMs = (preRenderedPage.completedAtMs > 0 && nowMs >= preRenderedPage.completedAtMs)
                                          ? (nowMs - preRenderedPage.completedAtMs)
                                          : 0UL;
    LOG_DBG("ERS", "PageTurn stats: prerendered=1 preRenderMs=%lu idleSlackMs=%lu", preRenderedPage.renderDurationMs,
            idleSlackMs);
    pageTurnStatsWindow.turns++;
    pageTurnStatsWindow.preRenderHits++;
    pageTurnStatsWindow.totalPreRenderMs += preRenderedPage.renderDurationMs;
    pageTurnStatsWindow.totalIdleSlackMs += idleSlackMs;
    LOG_DBG("ERS", "PageTurn summary: hit=1 window=%u/%u nextPage=%d", pageTurnStatsWindow.preRenderHits,
            pageTurnStatsWindow.turns, preRenderedPage.pageIndex);
    logPageTurnWindowIfReady();
    section->currentPage = preRenderedPage.pageIndex;
    anchorNavTargetToCurrentPage();
    preRenderedPage.ready = false;
    usePreRenderedBuffer = true;
    if (footnoteHistory.empty()) {
      sessionPagesAdvanced++;
      globalReadingSessionTracker().onPageTurn();
    }
    lastPageTurnTime = millis();
    requestUpdate();
    return;
  }

  if (!stepPageState(isForwardTurn)) {
    return;
  }

  LOG_DBG("ERS", "PageTurn stats: prerendered=0 candidate=%d expectedNext=%d cachedNext=%d pendingPreRender=%d",
          hadPreRenderedCandidate ? 1 : 0, expectedNextPage, preRenderedPage.pageIndex, pendingPreRender ? 1 : 0);
  pageTurnStatsWindow.turns++;
  pageTurnStatsWindow.preRenderMisses++;
  LOG_DBG("ERS", "PageTurn summary: hit=0 window=%u/%u expectedNext=%d", pageTurnStatsWindow.preRenderHits,
          pageTurnStatsWindow.turns, expectedNextPage);
  logPageTurnWindowIfReady();

  if (footnoteHistory.empty()) {
    sessionPagesAdvanced++;
    globalReadingSessionTracker().onPageTurn();
  }
  // Page state advanced without using a pre-render. Drop any pre-render that was
  // scheduled for the page we just left: otherwise the coalesced render() would
  // classify as a PreRender pass and try to pre-render the *new* current page's
  // next page instead of displaying the page we just navigated to — leaving the
  // previous (now stale) frame on screen. (This is the classic last-page case:
  // turning onto the final page would otherwise show the penultimate page.)
  preRenderedPage.ready = false;
  pendingPreRender = false;
  requestUpdate();
}

bool EpubReaderActivity::reallocSecondaryEvictingCaches() {
  // The FDC page slots are per-page state (every prewarmed render batch-clears and refills
  // them via endScanAndPrewarm), but a render done mid-released-build leaves the last page's
  // ~4 KB slot buffers allocated — frequently inside the released-framebuffer hole this
  // realloc is about to ask back as one contiguous block. Dropping them first is free (the
  // next render re-prewarms regardless) and deterministic, so do it before the first attempt.
  if (FontCacheManager* fontCache = renderer.getFontCacheManager()) {
    fontCache->clearCache();
  }
  if (renderer.reallocSecondaryBuffer()) {
    return true;
  }
  // Still blocked: evict the CSS resolve caches (hot/negative caches, container bucket
  // arrays and the retained selector index all reload lazily from SD, worst case ~240 ms
  // at the next section-build start) and drop Background-B's section — an in-flight B
  // build holds a parser plus its inflate ring, and even a settled one keeps LUT/TOC
  // state; B re-probes on its own cadence, so the only cost is redoing lookahead work.
  // All far cheaper than the recovery reboot this call stands between. Retry once.
  if (epub && epub->getCssParser()) {
    epub->getCssParser()->clearCaches(/*evictEverything=*/true);
  }
  if (backgroundSection_) {
    LOG_INF("ERS", "Dropping Background-B section (spine=%d) for secondary realloc", backgroundBuildSpineIndex_);
    resetBackgroundBuild();
  }
  if (renderer.reallocSecondaryBuffer()) {
    LOG_INF("ERS", "Secondary realloc succeeded after cache eviction");
    return true;
  }
  return false;
}

bool EpubReaderActivity::ensureFootnotePreviewCache() {
  if (!epub || !getEffectiveInlineFootnotePreviews()) {
    return true;
  }
  if (footnotePreviewCacheReady_) {
    return true;
  }
  if (FootnotePreviews::cacheExists(epub->getCachePath())) {
    footnotePreviewCacheReady_ = true;
    return true;
  }
  // One-time whole-book scan (foreground by design — no background variant to keep the
  // build paths simple). An empty result still writes a valid cache, so this runs once
  // per book, not once per open.
  GUI.drawPopup(renderer, tr(STR_GATHERING_FOOTNOTES));
  footnotePreviewCacheReady_ = FootnotePreviews::gather(*epub);
  if (!footnotePreviewCacheReady_) {
    LOG_ERR("ERS", "Footnote preview gather failed; building without previews");
  }
  return footnotePreviewCacheReady_;
}

void EpubReaderActivity::recoverSecondaryBufferIfNeeded() {
  // A render is about to draw page content, and AA is gated on a RESIDENT secondary buffer
  // (see renderContents). If Background-B is building inside the borrowed one, take it back
  // first — otherwise this frame silently renders BW. No-op unless B holds it, which is the
  // normal case: page turns already hand it back in pageTurn(), so what reaches here is the
  // occasional battery/clock-tick Normal render. Deliberately ahead of the Background-C guard
  // below: C's borrow serves a build the reader is watching and must survive; B's is
  // look-ahead that yields to anything the reader can see.
  endBackgroundBorrow();
  // While Background-C is building with the buffer released for headroom, leave it released —
  // reallocating now would reclaim the ~48–52 KB the build is using. The buffer is restored here
  // on the first render after the build ends (hasActiveBuild() goes false).
  if (section && section->hasActiveBuild()) {
    return;
  }
  // Borrowed-buffer path: the build ran inside the LENT secondary framebuffer, so return it
  // instead of reallocating. The region never entered the heap, so returnSecondaryBuffer()
  // cannot fail — no realloc/eviction/forensics/heap-recovery needed here. Drop the section's
  // reference to the scratch arena first, then free the (small, non-owning) arena object, then
  // hand the block back to the display.
  if (secondaryBorrowed_ && !renderer.hasSecondaryBuffer()) {
    if (section) section->setExternalBuildScratch(nullptr);
    buildScratch_.reset();
    renderer.returnSecondaryBuffer();
    secondaryBorrowed_ = false;
    secondaryBufferDegraded_ = false;
    renderer.setSingleBufferFastDiff(false);
    LOG_INF("ERS", "Secondary display buffer returned (borrow); re-enabling normal refresh/AA paths");
    return;
  }
  // Opportunistic recovery: after an OOM during chapter indexing, or after a Background-C
  // released build, restore the secondary buffer when heap is healthy again.
  if (secondaryBufferDegraded_ && !renderer.hasSecondaryBuffer()) {
    if (reallocSecondaryEvictingCaches()) {
      secondaryBufferDegraded_ = false;
      // Undo the IncrementalReleased opt-in (see chooseSectionBuildMode/buildSection): once the
      // secondary buffer is back, double-buffer fast-diff is correct again and this flag would
      // otherwise leave RED RAM reseeding skipped on the normal path. No-op if it was never set
      // (e.g. recovering from an indexing OOM instead of a released build).
      renderer.setSingleBufferFastDiff(false);
      // Do NOT syncRedRamFromFrameBuffer() here: reallocSecondaryBuffer() whitened the new secondary,
      // and syncRedRamFromFrameBuffer() would copy that white into RED RAM, destroying the baseline.
      // RED already holds the last displayed page (kept current by the released build's FAST refreshes;
      // the controller retains it through realloc). Reseeding from white ghosted the next page.
      LOG_INF("ERS", "Secondary display buffer restored; re-enabling normal refresh/AA paths");
    } else {
      const uint32_t freeHeap = esp_get_free_heap_size();
      // X4 can safely keep differential page turns against the controller's
      // retained RED plane while the host-side secondary buffer is unavailable.
      // The old FULL-per-action fallback caused a black flash on every input
      // until a sleep/reboot defragmented the heap.
      if (!renderer.isX3()) {
        renderer.setSingleBufferFastDiff(true);
      }
      // Safe to walk the heap here (unlike the post-index OOM path): this is a routine
      // render-start recovery, not the aftermath of decode failures under pressure.
      const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
      LOG_ERR("ERS", "Secondary display buffer realloc failed (free=%lu contig=%lu); AA stays off, will retry",
              freeHeap, contigHeap);
      // One-shot forensic dump so field logs identify WHAT is pinning the released hole
      // (address + size of every block). Once per boot: the block map barely changes
      // between failed retries and the dump is hundreds of serial lines.
      static bool dumpedHeapOnce = false;
      if (!dumpedHeapOnce) {
        dumpedHeapOnce = true;
        LOG_ERR("ERS", "Heap block dump (one-shot, pin forensics):");
        heap_caps_dump(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
      }
      // Cache eviction plus opportunistic retries did not recover a framebuffer-sized
      // contiguous block, so escalate to a recovery reboot once free heap is plentiful
      // but the block still can't be found.
      maybeRestartForFragmentedHeap(freeHeap, contigHeap);
    }
  } else if (secondaryBufferDegraded_ && renderer.hasSecondaryBuffer()) {
    secondaryBufferDegraded_ = false;
    renderer.setSingleBufferFastDiff(false);
  }
}

void EpubReaderActivity::clampSpineIndex(const int spineCount) {
  // edge case handling for sub-zero spine index
  if (currentSpineIndex < 0) {
    currentSpineIndex = 0;
  }
  // based bounds of book, show end of book screen (spineCount is the finished-book sentinel)
  if (currentSpineIndex > spineCount) {
    currentSpineIndex = spineCount;
  }
}

EpubReaderActivity::RenderLayout EpubReaderActivity::computeRenderLayout() const {
  // Apply screen viewable areas and additional padding
  int orientedMarginTop, orientedMarginRight, orientedMarginBottom, orientedMarginLeft;
  renderer.getOrientedViewableTRBL(&orientedMarginTop, &orientedMarginRight, &orientedMarginBottom,
                                   &orientedMarginLeft);
  const int side = BookTextOverrides::value(bookTextOverrides.sideMargin, SETTINGS.screenMargin);
  const int top = BookTextOverrides::value(bookTextOverrides.topMargin, SETTINGS.screenMarginTop);
  const int bottom = BookTextOverrides::value(bookTextOverrides.bottomMargin, SETTINGS.screenMarginBottom);
  if (!footnoteHistory.empty()) {
    const Rect content = UITheme::getContentRect(renderer, true, false);
    RenderLayout layout;
    // The front-button hint strip rotates with the device; reserve its actual edge.
    layout.marginTop = std::max(orientedMarginTop, content.y) + 32 + top;
    layout.marginLeft = std::max(orientedMarginLeft, content.x) + side;
    layout.marginRight =
        std::max(orientedMarginRight, renderer.getScreenWidth() - content.x - content.width) + side;
    layout.marginBottom =
        std::max(orientedMarginBottom, renderer.getScreenHeight() - content.y - content.height) +
        (bottom ? bottom : side);
    layout.viewportWidth = renderer.getScreenWidth() - layout.marginLeft - layout.marginRight;
    layout.viewportHeight = renderer.getScreenHeight() - layout.marginTop - layout.marginBottom;
    return layout;
  }
  const int statusBarTopHeight = UITheme::getStatusBarTopHeight(automaticPageTurnActive);
  const int statusBarBottomHeight = UITheme::getStatusBarBottomHeight(automaticPageTurnActive);

  orientedMarginTop += BookTextOverrides::verticalPadding(top, side, statusBarTopHeight);
  orientedMarginLeft += side;
  orientedMarginRight += side;
  orientedMarginBottom += BookTextOverrides::verticalPadding(bottom, side, statusBarBottomHeight);

  RenderLayout layout;
  layout.marginTop = orientedMarginTop;
  layout.marginRight = orientedMarginRight;
  layout.marginBottom = orientedMarginBottom;
  layout.marginLeft = orientedMarginLeft;
  layout.viewportWidth = renderer.getScreenWidth() - orientedMarginLeft - orientedMarginRight;
  layout.viewportHeight = renderer.getScreenHeight() - orientedMarginTop - orientedMarginBottom;
  return layout;
}

EpubReaderActivity::RenderPass EpubReaderActivity::classifyRenderPass() const {
  if (currentSpineIndex == epub->getSpineItemsCount()) {
    return RenderPass::FinishedBook;
  }
  // Background-C owns the screen while the current section is being built: draw the requested
  // page from the in-progress LUT, or the indexing popup. Checked ahead of the pre-render /
  // buffer-display passes (which never arm during a build) so a build can never be pre-empted.
  if (section && section->hasActiveBuild()) {
    return RenderPass::SectionBuilding;
  }
  // BufferDisplay is checked before PreRender to preserve the former in-line order
  // (the buffer-display block ran ahead of the pre-render block). It applies only when
  // the prior waveform + post-waveform SPI work has settled; otherwise we fall through
  // to a full render that waits for the waveform naturally. The helper may still bail to
  // Normal at runtime if the page load fails / is an image page.
  if (usePreRenderedBuffer && !renderer.isRefreshPending()) {
    return RenderPass::BufferDisplay;
  }
  if (pendingPreRender) {
    return RenderPass::PreRender;
  }
  if (!section) {
    return RenderPass::BuildSection;
  }
  return RenderPass::Normal;
}

void EpubReaderActivity::renderFinishedBookPass(const int spineCount) {
  // Immediately transition to finished-book flow instead of showing an end-of-book screen
  if (finishedBookActivityStarted_) {
    return;
  }
  finishedBookActivityStarted_ = true;
  const int lastSpineIndex = std::max(0, spineCount - 1);
  writeReaderProgressCache(epub->getCachePath(), lastSpineIndex, 0, 0, 100);
  // Arm only; loop() performs the launch on the loop task (see finishedBookLaunchPending_).
  // This pass used to drop the render lock and call launchFinishedBookFlow() from here, which
  // both mutated ActivityManager's pending-activity state from the wrong task and did SD work
  // (findNextBookInDirectory) on the render task's stack. The lock is now simply kept: nothing
  // below it is long-running any more.
  finishedBookLaunchPending_ = true;
}

void EpubReaderActivity::serviceFinishedBookLaunch() {
  if (!finishedBookLaunchPending_ || !epub) {
    return;
  }
  finishedBookLaunchPending_ = false;
  BookFinished::launchFinishedBookFlow(
      *this, renderer, mappedInput, sourceBookPath(*epub), epub->getSeries(), epub->getSeriesIndex(), epub->getAuthor(),
      [](void* ctx) { static_cast<EpubReaderActivity*>(ctx)->finishedBookActivityStarted_ = false; }, this);
}

bool EpubReaderActivity::renderBufferDisplayPass(const RenderLayout& layout) {
  // Fast-display pass: frame buffer holds pre-rendered content; superimpose live status bar,
  // flush to display, and run the AA pass — all on the render task with no SD font re-read.
  if (!section) {
    return false;
  }
  auto p = section->loadPageFromSectionFile();
  if (!p || p->hasImages()) {
    // Page load failed or was an image page — caller falls through to full render.
    return false;
  }
  // Same reason as in renderContents(): pin the page identity before the pass does any work.
  lastRenderedSpineIndex_ = currentSpineIndex;
  lastRenderedPageIndex_ = section->currentPage;
  lastRenderedPageCount_ = section->pageCount;
  currentPageFootnotes = std::move(p->footnotes);
  displayPreRenderedPage(*p, layout.marginTop, layout.marginRight, layout.marginBottom, layout.marginLeft);

  pendingProgressSave.spineIndex = currentSpineIndex;
  pendingProgressSave.page = section->currentPage;
  pendingProgressSave.pageCount = section->pageCount;
  pendingProgressSave.pending.store(true, std::memory_order_release);

  if (section->currentPage + 1 < section->pageCount) {
    pendingPreRender = true;
    requestUpdate();
  }
  LOG_DBG("ERS", "Page summary: spine=%d page=%d/%d prerendered=1 refresh=%s mode=0x%02X", currentSpineIndex,
          lastRenderedPageIndex_, lastRenderedPageCount_, refreshModeName(lastPageRefreshMode_),
          lastPageDisplayModeByte_);
  return true;
}

void EpubReaderActivity::renderPreRenderPass(const RenderLayout& layout) {
  // Pre-render pass: render next page content into the frame buffer (no status bar, no flush).
  if (!section || preRenderedPage.ready) {
    return;
  }
  const int nextPage = section->currentPage + 1;
  // During an active build use the in-memory LUT via loadPageFromActiveBuild; the on-disk
  // LUT is not written until finalisation so loadPageFromSectionFile would always miss.
  const bool buildActive = section->hasActiveBuild();
  const int availablePages =
      buildActive ? static_cast<int>(section->activeBuildPageCount()) : static_cast<int>(section->pageCount);
  // Both refusals below used to be silent, which cost a whole debugging session: an X3
  // sitting just under the heap floor disabled Background A for every page of a run with
  // nothing in the log to distinguish "declined" from "never scheduled". They log at DBG
  // and fire at most once per requested pass, so they cannot spam.
  if (nextPage >= availablePages) {
    LOG_DBG("ERS", "PreRender skipped: next=%d >= available=%d (buildActive=%d)", nextPage, availablePages,
            buildActive ? 1 : 0);
    return;
  }
  const uint32_t freeHeap = esp_get_free_heap_size();
  if (freeHeap < PRE_RENDER_MIN_FREE_HEAP_BYTES) {
    LOG_DBG("ERS", "PreRender skipped: free=%lu < floor=%lu", static_cast<unsigned long>(freeHeap),
            static_cast<unsigned long>(PRE_RENDER_MIN_FREE_HEAP_BYTES));
    return;
  }
#if DEBUG_BACKGROUND_WORK
  bgCounters_.aRuns++;
#endif
  // Heap telemetry for the floor above. The three snapshots bracket the only two consumers:
  //   begin -> after_load  = Page::deserialize (elements + TextBlock arenas), the one cost
  //                          the floor was never set from any measurement of;
  //   after_load -> end    = the prewarm buffers, whose own sizes the FDC "[prewarm] mem:"
  //                          line already reports (pageBuf / pageGlyphs / peakTemp).
  // The Page dies with `p` at the end of this function, so `end` also shows what is retained
  // (nothing but the pixels in the framebuffer).
  logReaderMemSnapshot("prerender_begin");
  const int savedPage = section->currentPage;
  section->currentPage = nextPage;
  auto p = buildActive ? section->loadPageFromActiveBuild(static_cast<uint16_t>(nextPage))
                       : section->loadPageFromSectionFile();
  section->currentPage = savedPage;
  logReaderMemSnapshot("prerender_after_load");
  if (p && !p->hasImages()) {
    const unsigned long preRenderStart = millis();
    section->currentPage = nextPage;
    renderPageContentOnly(*p, layout.marginTop, layout.marginRight, layout.marginBottom, layout.marginLeft);
    section->currentPage = savedPage;
    logReaderMemSnapshot("prerender_end");
    const unsigned long preRenderDuration = millis() - preRenderStart;
    preRenderedPage = {true, currentSpineIndex, nextPage, preRenderDuration, millis()};
#if DEBUG_BACKGROUND_WORK
    bgCounters_.aCompletes++;
#endif
    LOG_DBG("ERS", "Pre-rendered page %d/%d in %lums", nextPage, section->pageCount - 1, preRenderDuration);
  } else if (p && p->hasImages() && !buildActive) {
    // Image pages cannot use the framebuffer pre-render fast path, but this same
    // idle pass can safely prepare ONE nearest image cache. Keep the secondary
    // framebuffer resident (no visible refresh or baseline change) and decline
    // under pressure rather than disturbing the foreground reader.
    const bool forceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
    if (p->hasUncachedImages(forceLoad, /*monochromeOutput=*/true) && !CooperativeAbort::shouldAbortLongTask()) {
      const uint32_t warmFree = esp_get_free_heap_size();
      const uint32_t warmContig = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
      if (warmFree >= BG_IMAGE_WARM_MIN_FREE_HEAP_BYTES && warmContig >= BG_IMAGE_WARM_MIN_CONTIG_HEAP_BYTES) {
        const int viewportHeight = std::max(0, renderer.getScreenHeight() - layout.marginTop - layout.marginBottom);
        const int contentTop = layout.marginTop + getImageOnlyPageYOffset(*p, viewportHeight);
        CooperativeAbort::clearAborted();
        imageProcessingActive_ = true;
        const unsigned long warmStart = millis();
        const bool attempted = p->warmFirstImageCache(renderer, layout.marginLeft, contentTop, forceLoad,
                                                      /*monochromeOutput=*/true);
        const bool aborted = CooperativeAbort::consumeAborted();
        imageProcessingActive_ = false;
        renderer.clearScreen();  // decoder output is scratch; only its .pxc cache is retained
        if (attempted) {
          LOG_DBG("ERS", "Background image warm page=%d %s in %lums", nextPage, aborted ? "cancelled" : "finished",
                  millis() - warmStart);
        }
      } else {
        LOG_DBG("ERS", "Background image warm skipped: free=%lu contig=%lu", static_cast<unsigned long>(warmFree),
                static_cast<unsigned long>(warmContig));
      }
    }
  }
  checkHeapIntegrity("after_prerender");
}

bool EpubReaderActivity::heapAllowsInPlaceBuild(const bool embeddedStyle, const size_t inflatedSize) const {
  // Mirror the gate Background-B uses to build with the secondary buffer resident: if a CSS
  // book's selector index won't fit alongside the buffer, don't even attempt the in-place
  // build. Then require a free/contig floor pinned above B's idle gate — the foreground build
  // runs at page-turn time with the secondary buffer (and possibly a pre-rendered page) live.
  if (embeddedStyle) {
    const CssParser* css = epub->getCssParser();
    if (!Section::heapAllowsEmbeddedStyle(css ? css->ruleCount() : 0)) {
      return false;
    }
  }
  // The extraction phase holds an inflate ring sized to the entry (≤32 KB) — a per-spine cost the
  // static floors were never tuned for (they fit the common few-KB chapter, where the ring is
  // noise). Add it to the floors the same way Background-B's WaitHeap gate does (ring on top of
  // the base, contig raised to ring + scratch), so a whole-book-in-one-spine entry is sent
  // straight to the released path instead of starting a resident build that is doomed to the
  // low-heap abort (~1.4 s of popup/setup/abort/re-setup waste, observed heap dip to <8 KB free).
  const uint32_t ringBytes = static_cast<uint32_t>(std::min<size_t>(32768, inflatedSize));
  const uint32_t freeFloor =
      std::max<uint32_t>(embeddedStyle ? IN_PLACE_BUILD_CSS_MIN_FREE_HEAP_BYTES : IN_PLACE_BUILD_MIN_FREE_HEAP_BYTES,
                         IN_PLACE_BUILD_EXTRACT_BASE_HEAP_BYTES + ringBytes);
  const uint32_t contigFloor = std::max<uint32_t>(
      embeddedStyle ? IN_PLACE_BUILD_CSS_MIN_CONTIG_HEAP_BYTES : IN_PLACE_BUILD_MIN_CONTIG_HEAP_BYTES,
      ringBytes + 8 * 1024);
  const uint32_t freeHeap = esp_get_free_heap_size();
  const uint32_t contigHeap = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT);
  const bool ok = freeHeap >= freeFloor && contigHeap >= contigFloor;
  // One line per gate evaluation: the resident/released choice and the exact heap-vs-floor
  // arithmetic behind it. This is the first thing to check when a section build takes the wrong
  // path (a resident build starving on the inflate ring cascades into the released rebuild).
  LOG_INF("ERS", "heapAllowsInPlaceBuild=%d css=%d ring=%lu free=%lu(floor=%lu) contig=%lu(floor=%lu)", ok ? 1 : 0,
          embeddedStyle ? 1 : 0, static_cast<unsigned long>(ringBytes), static_cast<unsigned long>(freeHeap),
          static_cast<unsigned long>(freeFloor), static_cast<unsigned long>(contigHeap),
          static_cast<unsigned long>(contigFloor));
  return ok;
}

EpubReaderActivity::SectionBuildMode EpubReaderActivity::chooseSectionBuildMode(const bool embeddedStyle,
                                                                                const size_t inflatedSize) const {
  // A failed Background-C attempt latches the old blocking path for this spine.
  if (forceBlockingBuildSpine_ == currentSpineIndex) return SectionBuildMode::Blocking;
  // The secondary buffer is already LENT to a build arena — either Background-B's, just adopted
  // with its build still live, or a prior C borrow. hasSecondaryBuffer() is false in that state,
  // so this must be tested first: falling through would pick Blocking and index the whole section
  // behind the popup while a perfectly good partial build sits in the arena. Released is what the
  // borrow already implements (single-buffer display semantics, headroom in the lent block).
  if (secondaryBorrowed_) return SectionBuildMode::IncrementalReleased;
  // No secondary buffer to keep or release (already degraded): blocking path reallocs it at the end.
  if (!renderer.hasSecondaryBuffer()) return SectionBuildMode::Blocking;
  // A resident build that aborted on the low-heap guard retries released but still INCREMENTAL:
  // the heapAllowsInPlaceBuild floors below already proved optimistic for this spine (they gate on
  // heap at entry, not on what a big spine's ring + parser actually consume), so don't consult
  // them again — and don't collapse to Blocking, which would index the whole section before the
  // first page appears. Checked after the buffer guard: with the buffer already gone the released
  // headroom exists anyway and the blocking path handles the realloc at the end.
  if (forceReleasedBuildSpine_ == currentSpineIndex) return SectionBuildMode::IncrementalReleased;

  // X3 → always build released. Its differential baseline lives in the controller's DTM1, so
  // keeping the ~52 KB RAM buffer resident buys no display benefit (fast refresh works without it)
  // and only starves the build — exactly the foreground policy (inPlace is X4-only). Releasing
  // also keeps CSS parses above the runtime resolve floor (the resident build css-degraded
  // on-device, then had to be rebuilt blocking). Mid-build BW draws still work off DTM1.
  if (renderer.isX3()) return SectionBuildMode::IncrementalReleased;

  // X4 → keep the secondary buffer resident when the in-place floors fit (fast-refresh baseline
  // re-seeds from it, AA stays live during the build); otherwise release for headroom. This now
  // applies to CSS books too: every build is two-phase, so the inflate ring is released BEFORE the
  // CSS-resolving parse, keeping the resolve clear of the ~40 KB floor when the (higher) CSS
  // in-place floor is met. A resident CSS build that still degrades is caught by
  // isCssLowHeapDegraded() and rebuilt with the buffer released — so this gates "try in place"
  // rather than guaranteeing it. (Historically CSS books always released, from before the build
  // was two-phase, when the ring + parser + resolver were all live at once.)
  return heapAllowsInPlaceBuild(embeddedStyle, inflatedSize) ? SectionBuildMode::IncrementalResident
                                                             : SectionBuildMode::IncrementalReleased;
}

bool EpubReaderActivity::hideChapterIndexingPopup() const {
  if (!epub->isFb2Package()) return !indexingPolicy_.showPopup();
  return !gpio.deviceIsX4() || (lastRenderedSpineIndex_ >= 0 && currentSpineIndex != lastRenderedSpineIndex_);
}

EpubReaderActivity::BuildOutcome EpubReaderActivity::compileSectionCache(const RenderLayout& layout,
                                                                         const bool embeddedStyle,
                                                                         const uint8_t imageRendering) {
  const bool hideChapterPopup = hideChapterIndexingPopup();
  const bool showIndexingPopup = !hideChapterPopup && pendingFootnotePreviewAnchor.empty();
  // Use a cleaner waveform for the indexing popup right after image pages; a FAST popup refresh
  // can leave visible bleed on X3 transitioning image -> text.
  if (showIndexingPopup && pendingHalfRefreshAfterImagePage && SETTINGS.halfRefreshAfterImagePage) {
    renderer.setNextDisplayRefreshMode(HalDisplay::HALF_REFRESH);
    pendingHalfRefreshAfterImagePage = false;
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  }
  // Draw the popup BEFORE any secondary-buffer release: drawPopup() → displayBuffer() →
  // swapBuffers(), and with the buffer released frameBufferActive is null, so swapBuffers()
  // would set frameBuffer = null and crash subsequent rendering. Drawing it here also makes the
  // popup the fast-refresh baseline on the in-place path — the panel shows the popup, and the
  // first page diffs popup → page cleanly with no ghosting.
  // A targeted preview is short and immediately replaces the current page. Painting
  // an indexing popup first caused two e-ink updates for one footnote and was the
  // visible black/white flash reported on reference-heavy books.
  if (showIndexingPopup) {
    GUI.drawPopup(renderer, tr(STR_INDEXING));
  }

  // Layout needs SD font interval tables even after its page cache is cleared.
  // Dropping them here made a new note glyph dereference null fullIntervals on X3;
  // mmap fonts on X4 kept their tables, hiding the invalid lifecycle there.
  renderer.clearFontAccumulation();
  if (!renderer.restoreFontMetadata()) {
    LOG_ERR("ERS", "Could not restore font metadata for section layout");
    return BuildOutcome::Failed;
  }
  readerPhase_ = ReaderPhase::PRECOMPILING;

  // Build params from the current reader state. embeddedStyle and imageRendering come from
  // the caller (may differ from lastRenderStats on the CSS-retry path); viewport comes from
  // the layout already resolved by the caller.
  Section::BuildParams buildParams = makeSectionBuildParams();
  buildParams.embeddedStyle = embeddedStyle;
  buildParams.imageRendering = imageRendering;
  buildParams.viewportWidth = layout.viewportWidth;
  buildParams.viewportHeight = layout.viewportHeight;

  // Prefer to build WITHOUT releasing the secondary buffer when heap is ample, so the chapter's
  // first page keeps a valid fast-refresh baseline. The in-place attempt defers image decode to
  // the lazy per-page path, so a failure here is a graceful parser abort (not a corruption-prone
  // decode under pressure). On X3 we always release: its baseline lives in the controller, so
  // keeping the RAM buffer buys no display benefit, only less headroom.
  bool released = false;
  // Honour the Background-C failure latch: its whole point is retrying with the buffer RELEASED
  // (~52 KB more headroom). Re-consulting heapAllowsInPlaceBuild here would happily go resident
  // again — heap recovers between the abort and this retry — and repeat exactly the starvation
  // that failed (observed on-device: low-heap abort -> "blocking" retry rebuilt in place and
  // ground through the whole spine at <8 KB min free).
  size_t inflatedSize = 0;
  epub->getSpineItemInflatedSize(currentSpineIndex, &inflatedSize);
  const bool inPlace = !renderer.isX3() && renderer.hasSecondaryBuffer() &&
                       forceBlockingBuildSpine_ != currentSpineIndex &&
                       heapAllowsInPlaceBuild(embeddedStyle, inflatedSize);
  // Without a popup refresh, capture the displayed frame before giving up
  // the host copy. The next FAST can then use the controller's RED plane.
  const bool canSeedChapterBaseline = hideChapterPopup && !renderer.isX3() && renderer.hasSecondaryBuffer();
  if (canSeedChapterBaseline && !inPlace) renderer.syncRedRamFromFrameBuffer();
  if (inPlace) {
    LOG_INF("ERS", "Building section in place (secondary buffer kept): free=%lu contig=%lu", esp_get_free_heap_size(),
            heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT));
  } else {
    LOG_INF("ERS", "Index start mem (before fb release): free=%lu", esp_get_free_heap_size());
    renderer.releaseSecondaryBuffer();  // frees ~52 KB for CSS parser + image decoder
    released = true;
    LOG_INF("ERS", "Index start mem (after fb release): free=%lu", esp_get_free_heap_size());
  }

  // Blocking build (the fallback path: X3, tight heap, a failed Background-C attempt, or a
  // CSS-fallback rebuild). Background-C owns the responsive, build-while-you-read case; here we
  // just build to completion. A resumed partial build continues via the same stepSectionBuild
  // state inside createSectionFile.
  const auto runCreate = [&]() { return section->createSectionFile(buildParams, nullptr, /*skipEviction=*/false); };

  const uint32_t createStart = millis();
  bool createOk = runCreate();
  LOG_INF("ERS", "createSectionFile returned %d in %ums (free=%lu)", createOk ? 1 : 0, millis() - createStart,
          esp_get_free_heap_size());
  checkHeapIntegrity("after_createSectionFile");

  if (!createOk && inPlace) {
    // The conservative in-place gate was too optimistic. createSectionFile already reset its
    // build state on failure, so the retry starts clean; free the buffer for the headroom the
    // blocking foreground path has always relied on.
    LOG_INF("ERS", "In-place section build failed; retrying with secondary buffer released (free=%lu)",
            esp_get_free_heap_size());
    if (canSeedChapterBaseline) renderer.syncRedRamFromFrameBuffer();
    renderer.releaseSecondaryBuffer();
    released = true;
    const uint32_t retryStart = millis();
    createOk = runCreate();
    LOG_INF("ERS", "createSectionFile retry returned %d in %ums (free=%lu)", createOk ? 1 : 0, millis() - retryStart,
            esp_get_free_heap_size());
    checkHeapIntegrity("after_createSectionFile_retry");
  }

  // No eager image pre-decode here. Only the dimensions are needed to lay a section out, and
  // those come from the ZIP entry header at parse time (ImageDecoderFactory::getDimensions-
  // FromZipEntry) — nothing about building the section requires an image to be extracted.
  //
  // This pass used to decode EVERY image in the section while the framebuffer was released, on
  // the theory that this is the point of maximum contiguous heap and renderContents' own warm
  // pass would have less headroom. That premise is stale: the per-page warm now BORROWS the
  // secondary framebuffer as a decode arena rather than competing for contiguous heap
  // (docs/memory-allocation-strategy.md §9.3, device-measured on both panels), and it applies
  // exactly the same force-load / monochrome / grayscale policy this pass did.
  //
  // What it cost was time to first page: measured on X4, 72 s before anything appeared — 11
  // pages of images, each decoded twice (1-bit plane plus the AA grayscale plane) at ~0.6-3.2 s
  // per decode, whether or not the reader ever turned to those pages. Per-image cost is
  // unchanged and still amortised by the .pxc; it is now paid by the page that needs it.
  // In-place builds have always behaved this way.

  // Restore the secondary buffer only if we released it. The realloc gives a white baseline that
  // no longer matches the panel, so arm a one-shot half-refresh (X4 only). The in-place path
  // leaves the buffer — and the baseline — untouched, so the first page uses a normal fast
  // refresh.
  const BuildOutcome outcome = createOk ? BuildOutcome::Built : BuildOutcome::Failed;
  if (released) {
    if (!reallocSecondaryEvictingCaches()) {
      LOG_ERR("ERS", "Failed to reallocate secondary display buffer — display quality degraded");
      secondaryBufferDegraded_ = true;
      if (!renderer.isX3()) {
        renderer.setSingleBufferFastDiff(!hideChapterPopup || canSeedChapterBaseline);
      }
      const uint32_t freeAfterIndex = esp_get_free_heap_size();
      // Do NOT call heap_caps_get_largest_free_block here: the heap may be corrupt after image
      // decode failures under pressure, and walking the TLSF free-block list on a corrupt heap
      // causes an interrupt WDT crash. Pass 0 for contigHeap — the restart heuristic treats 0 as
      // "contiguous block definitely too small", which is correct: malloc for ~52 KB just failed.
      LOG_ERR("ERS", "Heap after index: free=%lu", freeAfterIndex);
      if (maybeRestartForFragmentedHeap(freeAfterIndex, 0)) {
        return BuildOutcome::Restarting;
      }
    } else {
      secondaryBufferDegraded_ = false;
      // Symmetric with recoverSecondaryBufferIfNeeded(): a prior IncrementalReleased build may have
      // left single-buffer fast-diff opted in, and a failed opportunistic realloc could route the
      // re-render here instead. Clear it now that the double buffer is back so the next FAST refresh
      // uses the normal host-reseeded baseline, not a stale controller-retained one. No-op if it was
      // never set.
      renderer.setSingleBufferFastDiff(false);
      // Do NOT syncRedRamFromFrameBuffer() here: reallocSecondaryBuffer() whitened the new secondary,
      // and syncRedRamFromFrameBuffer() would copy that white into RED RAM, destroying the baseline.
      // RED already holds the frame displayed before the build (the popup); reseeding from white made
      // the first page after the build diff against white and ghost.
      LOG_DBG("ERS", "Index end mem (after fb realloc): free=%lu", esp_get_free_heap_size());
    }
  }
  checkHeapIntegrity("after_fb_realloc");
  return outcome;
}

bool EpubReaderActivity::buildSection(const RenderLayout& layout) {
  completedBuildDisplayPage_ = -1;
  const int spineCount = epub->getSpineItemsCount();
  if (currentSpineIndex < 0 || currentSpineIndex >= spineCount) {
    LOG_ERR("ERS", "Render rejected invalid spine index %d (valid 0..%d)", currentSpineIndex, spineCount - 1);
    currentSpineIndex = 0;
    navTarget = NavigationTarget::makePage(0);
    automaticPageTurnActive = false;
    requestUpdate();
    return false;
  }

  const uint16_t viewportWidth = layout.viewportWidth;
  const uint16_t viewportHeight = layout.viewportHeight;
  const bool embeddedStyle = lastRenderStats.embeddedStyle;
  const uint8_t imageRendering = lastRenderStats.imageRendering;
  const auto filepath = epub->getSpineItem(currentSpineIndex).href;
  const bool buildingFootnotePreview = !pendingFootnotePreviewAnchor.empty();
  LOG_DBG("ERS", "Loading file: %s, index: %d", filepath.c_str(), currentSpineIndex);
  // Adopt the Background-B Section when entering exactly the spine it was working on: a
  // completed background build turns into a plain cache hit below, and a partial build
  // resumes in the indexing path instead of restarting from scratch. On any other
  // navigation the B state is stale — drop it (aborting a partial build). While a build
  // is live, loadSectionFile must be skipped: it would clobber the live write handle.
  bool resumeBackgroundBuild = false;
  if (!buildingFootnotePreview && backgroundSection_ && backgroundBuildSpineIndex_ == currentSpineIndex) {
    resumeBackgroundBuild = backgroundSection_->hasActiveBuild();
    // Distinguish the three adopt cases for an accurate log: a live partial build (resume), a
    // B-completed section with pages (cache hit follows), or a section B only probed and parked
    // in WaitHeap (no pages — loadSectionFile will miss and a foreground/C build follows).
    const char* adoptKind = resumeBackgroundBuild                 ? "resuming partial build"
                            : (backgroundSection_->pageCount > 0) ? "build complete"
                                                                  : "probed only, will build";
    section = std::move(backgroundSection_);
    // Transfer, don't return: if B was building inside the borrowed secondary framebuffer, the
    // adopted build is still live inside that arena and Background-C wants exactly the same
    // borrow for exactly the same reason. Clearing the B-owns-it flag (leaving secondaryBorrowed_
    // and buildScratch_ intact, now reachable through `section`) hands ownership to C, whose
    // existing return sites — recoverSecondaryBufferIfNeeded, the C fallback paths, onExit —
    // take it from here. Must happen BEFORE resetBackgroundBuild(), which would otherwise call
    // endBackgroundBorrow() and yank the arena out from under the build we just adopted.
    if (backgroundBorrowActive_) {
      backgroundBorrowActive_ = false;
      LOG_INF("ERS", "Background-B borrow transferred to Background-C for spine %d", currentSpineIndex);
    }
    LOG_INF("ERS", "Adopting background section for spine %d (%s)", currentSpineIndex, adoptKind);
  } else {
    section = std::make_unique<Section>(epub, currentSpineIndex, renderer);
  }
  resetBackgroundBuild();
  const unsigned long sectionStart = millis();

  // Preview text is baked into laid-out pages. Prepare its book-level source before
  // probing the preview-enabled section variant so a cache hit can never bypass gather.
  if (footnoteHistory.empty() && getEffectiveInlineFootnotePreviews()) {
    ensureFootnotePreviewCache();
  }

  // A resumed partial Background-B build has no on-disk LUT yet, so skip loadSectionFile (it
  // would clobber the live write handle); it always needs building. Otherwise probe the cache.
  Section::BuildParams probeParams = makeSectionBuildParams();
  probeParams.viewportWidth = viewportWidth;
  probeParams.viewportHeight = viewportHeight;
  probeParams.embeddedStyle = embeddedStyle;
  probeParams.imageRendering = imageRendering;
  const bool cacheHit = !resumeBackgroundBuild && section->loadSectionFile(probeParams);
  const bool cssFallbackRebuild = cacheHit && section->isEmbeddedStyleFallback();
  const bool needBuild = resumeBackgroundBuild || !cacheHit || cssFallbackRebuild;

  // One grep-able line per section entry tying the cache decision to the effective
  // preview inputs — discriminates "stale variant loaded" from "effective value not
  // what the UI shows" from "parser gate leak" in field logs.
  LOG_INF("ERS", "Section probe spine=%d: cacheHit=%d previews=%d (override=%d global=%u)", currentSpineIndex,
          cacheHit ? 1 : 0, getEffectiveInlineFootnotePreviews() ? 1 : 0,
          static_cast<int>(bookInlineFootnotePreviewsOverride), static_cast<unsigned>(SETTINGS.inlineFootnotePreviews));

  if (needBuild) {
    // EPUB and FB2 TOC entries use the same spine/anchor coordinates. Make the
    // requested page eligible for display as soon as it is laid out, instead of
    // holding an EPUB chapter behind the indexing popup until the whole spine ends.
    if (navTarget.kind == NavigationTarget::Kind::TocIndex) {
      auto entry = epub->getTocItem(navTarget.tocIndex);
      if (entry.spineIndex == currentSpineIndex) {
        if (entry.anchor.empty()) {
          navTarget = NavigationTarget::makePage(0);
        } else {
          section->watchBuildAnchor(std::move(entry.anchor));
        }
      }
    }
    lastRenderStats.cacheRebuilt = true;

    // Background-C: build the current section incrementally on the loop task so input stays
    // responsive and pages appear as they are written. Used for the clean cases — a cache miss
    // or a resumed partial B build. The CSS-fallback rebuild keeps the blocking path: the section
    // already shows usable fallback content.
    // The spine's uncompressed size sizes the extraction inflate ring, so the resident/released
    // choice needs it (one central-dir scan; ~zero next to the ~1.4 s a doomed resident attempt
    // wastes). A lookup failure leaves 0 = unknown -> static floors only, the old behaviour.
    size_t inflatedSize = 0;
    epub->getSpineItemInflatedSize(currentSpineIndex, &inflatedSize);
    const SectionBuildMode mode = buildingFootnotePreview ? SectionBuildMode::Blocking
                                                          : ((resumeBackgroundBuild || !cacheHit) && !cssFallbackRebuild
                                                                 ? chooseSectionBuildMode(embeddedStyle, inflatedSize)
                                                                 : SectionBuildMode::Blocking);
    const bool incremental = mode != SectionBuildMode::Blocking;
    bool runBlocking = !incremental;

    // Single grep-able marker for the build mode actually taken for this spine — pairs with the
    // heapAllowsInPlaceBuild line above to explain every section-entry build decision from the log.
    LOG_INF("ERS", "Section build mode spine=%d: %s (cacheHit=%d cssFallback=%d resumeB=%d)", currentSpineIndex,
            mode == SectionBuildMode::Blocking              ? "BLOCKING"
            : mode == SectionBuildMode::IncrementalResident ? "INCR_RESIDENT"
                                                            : "INCR_RELEASED",
            cacheHit ? 1 : 0, cssFallbackRebuild ? 1 : 0, resumeBackgroundBuild ? 1 : 0);

    if (incremental) {
      // Draw the popup BEFORE any secondary-buffer release. drawPopup() overlays the box on the
      // on-screen frame via syncWriteBufferFromDisplayed(), which copies from frameBufferActive —
      // once the secondary buffer is released that copy is gone (the call no-ops) and the box would
      // be composited onto the stale two-refreshes-ago write buffer, ghosting the previous page
      // under the popup. Capture the "dramatic transition" signal first, because the popup's own
      // refresh would otherwise consume the pending exit-full-refresh override:
      //   - cold open of this book (coldOpenHalfRefreshArmed_), or
      //   - a pending exit-full-refresh override left by a deliberate jump (chapter/percent/footnote)
      //     to a possibly-uncached section. Capture it now (a peek, not a consume) so the content
      //     page below can be forced to HALF; without capturing it the content page would fall back
      //     to a FAST diff against the popup frame and ghost its outline.
      const bool showIndexingPopup = !hideChapterIndexingPopup();
      const bool dramaticTransition = coldOpenHalfRefreshArmed_ || renderer.hasRefreshOverridePending();
      coldOpenHalfRefreshArmed_ = false;
      // X4: the dramatic-transition HALF belongs on the first CONTENT page (forceHalfRefreshAfterPopup_
      // below), not the popup. The popup is a transient box over the already-correct current page, so a
      // FAST overlay is clean and instant — drop the pending HALF override here so drawPopup() doesn't
      // spend a second ~1.7s HALF on the popup itself. On X3 the popup's own refresh IS the baseline
      // step (its displayBuffer updates DTM1, which the following FAST content page diffs against), so
      // leave the override for drawPopup() to consume there.
      if (showIndexingPopup) {
        if (!renderer.isX3() && dramaticTransition) renderer.clearRefreshOverride();
        GUI.drawPopup(renderer, tr(STR_INDEXING));
      }

      if (mode == SectionBuildMode::IncrementalReleased) {
        // Tight heap: free the secondary buffer (~48–52 KB) for the build. AA is off until the
        // build ends and recoverSecondaryBufferIfNeeded() reallocates it (marked via
        // secondaryBufferDegraded_); mid-build draws are BW. No display downside on X3 (baseline
        // in controller).
        //
        // X4: a long chapter can keep this build running for many page turns (10s of seconds),
        // and displayBuildPage() requests FAST refreshes via the normal cadence the whole time —
        // without the opt-in below, EInkDisplay::triggerDisplay() silently downgrades every one
        // of those to HALF (no host-side previous-frame copy to diff against), so every mid-build
        // page turn pays the slow waveform. Seed RED RAM from the popup frame now on screen (drawn
        // just above, while the buffer was still resident) BEFORE releasing, then opt in to
        // single-buffer fast differential so FAST refreshes keep diffing against the controller's
        // retained RED RAM copy. Symmetric setSingleBufferFastDiff(false) lives in
        // recoverSecondaryBufferIfNeeded(), the one place this released state gets cleanly restored.
        const uint32_t freeBefore = esp_get_free_heap_size();
        // Already holding the borrow (transferred from Background-B with its build live): the
        // block is lent, buildScratch_ points at it and `section` is already wired to that arena.
        // Re-running the sequence below would re-seed RED RAM from a frame that is no longer the
        // one on screen, and — since borrowSecondaryBuffer() returns null when already lent —
        // fall into releaseSecondaryBuffer() on a buffer the display no longer owns. Just keep
        // the single-buffer display flags asserted and let the adopted build carry on.
        if (secondaryBorrowed_) {
          // The baseline was established before lending the buffer (B or C).
          // Never reseed from write while lent: it can contain a pre-render.
          reader_build::resumeBorrowedBuild(renderer);
          secondaryBufferDegraded_ = true;
          LOG_INF("ERS", "Background-C: building spine %d incrementally, secondary buffer already BORROWED (free=%lu)",
                  currentSpineIndex, static_cast<unsigned long>(freeBefore));
        } else {
          const bool trustworthyBaseline = showIndexingPopup || renderer.hasSecondaryBuffer();
          if (trustworthyBaseline && !renderer.isX3()) renderer.syncRedRamFromFrameBuffer();
          // Prefer BORROWING the secondary buffer over freeing it: the lent block never enters
          // the heap, so a survivor can't split it into a fragmented hole and the return cannot
          // fail (the realloc-failure / heap-recovery-restart class of bugs is impossible). The
          // build's arena bump-allocates inside the lent region instead of the heap. Fall back to
          // the legacy release only when there is no secondary buffer to lend.
          size_t borrowedSize = 0;
          uint8_t* borrowed = renderer.borrowSecondaryBuffer(&borrowedSize);
          if (borrowed) {
            buildScratch_ = makeUniqueNoThrow<BuildArena>(borrowed, borrowedSize);
            section->setExternalBuildScratch(buildScratch_ && buildScratch_->valid() ? buildScratch_.get() : nullptr);
            secondaryBorrowed_ = true;
          } else {
            renderer.releaseSecondaryBuffer();
          }
          // Display semantics are identical to a released buffer (single-buffer mode either way).
          renderer.setSingleBufferFastDiff(trustworthyBaseline);
          secondaryBufferDegraded_ = true;
          LOG_INF("ERS", "Background-C: building spine %d incrementally, secondary buffer %s (free %lu->%lu)",
                  currentSpineIndex, borrowed ? "BORROWED" : "RELEASED", freeBefore, esp_get_free_heap_size());
        }
      } else {
        LOG_INF("ERS", "Background-C: building spine %d incrementally, buffer resident (free=%lu contig=%lu)",
                currentSpineIndex, esp_get_free_heap_size(),
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT));
      }
      // Force the first REAL page that replaces the popup — whether shown by displayBuildPage()
      // (multi-slice build) or directly by renderContents() (build finishes in one slice, e.g. a
      // one-page cover) — to HALF, so a dramatic content change (text popup -> photo) doesn't leave
      // a ghost outline of the popup box, and so released-buffer builds don't compound that ghosting
      // across many subsequent FAST mid-build pages before the periodic full-resync cadence cleans
      // it up. X4 only: its FAST refresh needs a host-side previous-frame copy (or the single-buffer-
      // fast-diff opt-in above) to diff against, so a dramatic frame change can under-drive pixels.
      // X3's fast differential reads the controller's own DTM1 RAM, which drawPopup()'s displayBuffer()
      // call already updated correctly — no host-side baseline gap to paper over, so forcing HALF
      // there is pure unnecessary cost. A routine forward-reading crossing into a still-building
      // Background-B section is NOT dramatic (neither signal is set), so it keeps the fast cadence.
      if (showIndexingPopup && !renderer.isX3() && dramaticTransition) {
        forceHalfRefreshAfterPopup_ = true;
      }
      renderer.clearFontAccumulation();
      readerPhase_ = ReaderPhase::PRECOMPILING;
      // A page target starts at its requested position. A saved text anchor
      // gets a chance to confirm its recorded page when that page is built.
      section->currentPage = (navTarget.kind == NavigationTarget::Kind::Page) ? navTarget.page : 0;
      buildDisplayedPage_ = -1;
      buildLastPaintedPage_ = -1;
      buildLastPaintedHadImages_ = false;
      buildImageRetryAt_ = 0;
      buildResolvedAnchor_ = false;
      buildPageTurned_ = false;
      buildingPopupShown_ = showIndexingPopup;
      // Kick the build off so hasActiveBuild() is true (a resumed B build already is). One slice
      // may already finish a tiny section, in which case we fall through to a normal render.
      Section::BuildStep step = Section::BuildStep::More;
      if (!section->hasActiveBuild()) {
        step = section->stepSectionBuild(makeSectionBuildParams(), BG_BUILD_BUDGET_MS);
      }
      if (step == Section::BuildStep::More) {
        requestUpdate();  // SectionBuilding pass + stepCurrentSectionBuild() take over
        return false;
      }
      readerPhase_ = ReaderPhase::READING;
      if (step == Section::BuildStep::Failed) {
        LOG_ERR("ERS", "Background-C kickoff failed for spine %d; using blocking path", currentSpineIndex);
        // The failed kickoff tore its build state down (releasing into the arena). If we borrowed
        // the secondary buffer above, hand it back before the blocking path: compileSectionCache
        // manages a resident buffer (releases it for real heap), so it must start with the block
        // back on the display. The return cannot fail — the region never entered the heap.
        if (secondaryBorrowed_) {
          section->setExternalBuildScratch(nullptr);
          buildScratch_.reset();
          renderer.returnSecondaryBuffer();
          secondaryBorrowed_ = false;
          secondaryBufferDegraded_ = false;
          renderer.setSingleBufferFastDiff(false);
        }
        forceBlockingBuildSpine_ = currentSpineIndex;
        runBlocking = true;
      }
      // step == Done: tiny section finished in one slice — fall through to resolveInto/return true.
    }

    if (runBlocking) {
      if (!incremental) {
        // Background-C was not chosen (CSS-fallback rebuild, no secondary buffer, or the
        // blocking-fallback latch is set for this spine) — log so the mode is visible in traces.
        LOG_INF("ERS", "Background-C declined for spine %d (cssFallback=%d hasBuf=%d latched=%d); blocking build",
                currentSpineIndex, cssFallbackRebuild ? 1 : 0, renderer.hasSecondaryBuffer() ? 1 : 0,
                forceBlockingBuildSpine_ == currentSpineIndex ? 1 : 0);
      }
      const BuildOutcome outcome = compileSectionCache(layout, embeddedStyle, imageRendering);
      if (outcome == BuildOutcome::Restarting) {
        return false;  // fragmented-heap recovery reboot in progress
      }
      readerPhase_ = ReaderPhase::READING;
      if (outcome == BuildOutcome::Failed) {
        if (buildingFootnotePreview && !footnoteHistory.empty()) {
          restoreNotePosition(std::move(*footnoteHistory.pop()));
          requestUpdate();
          return false;
        }
        if (cssFallbackRebuild) {
          LOG_ERR("ERS", "Failed to rebuild CSS section cache; keeping fallback");
          section->loadSectionFile(probeParams);
        } else {
          LOG_ERR("ERS", "Failed to build section; showing empty chapter");
          // Do NOT reset section: leave it alive with pageCount=0 so getRenderPass()
          // returns Normal on the next cycle (not BuildSection), breaking the retry loop.
          // renderNormalPass handles pageCount==0 gracefully with an "empty chapter" screen.
          requestUpdate();
          return false;
        }
      }
    }
  } else {
    LOG_DBG("ERS", "Cache found, skipping build...");
  }
  // Any section entry that resolved here without an ongoing incremental build (cache hit, blocking
  // build, or a tiny incremental build that finished in one slice) spends the cold-open arm: it is
  // valid for the FIRST section entry only, so a cached re-open's later forward crossings into
  // still-building sections are not mistaken for the dramatic cold-open transition. A multi-slice
  // incremental build returns earlier and has already consumed the arm in its popup branch.
  coldOpenHalfRefreshArmed_ = false;
  lastRenderStats.sectionLoadMs = millis() - sectionStart;

  if (section->isTruncatedCache()) {
    // A partial cache is still usable and is the expected low-memory fallback for
    // unusually large chapters. Keep the diagnostic in the serial log, but do not
    // cover the first lines of the book with a transient on-page warning on every open.
    LOG_INF("ERS", "Section %d uses a truncated low-memory cache", currentSpineIndex);
  }

  // Section is ready (cache hit, blocking build, or a tiny C build that finished in one slice):
  // the Background-C fallback latches for this spine have served their purpose.
  forceBlockingBuildSpine_ = -1;
  forceReleasedBuildSpine_ = -1;

  remapBookmarksForSection();
  LOG_DBG("ERS", "resolveInto: navTarget.kind=%d pageCount=%d", (int)navTarget.kind, (int)section->pageCount);
  navTarget.resolveInto(*section, currentSpineIndex);
  LOG_DBG("ERS", "resolveInto result: currentPage=%d", (int)section->currentPage);
  anchorNavTargetToCurrentPage();
  activeFootnotePreview = buildingFootnotePreview;
  forceLoadLargeImages = false;
  pageHasPlaceholders = false;
  return true;
}

void EpubReaderActivity::renderNormalPass(RenderLock& lock, const RenderLayout& layout) {
  const int orientedMarginTop = layout.marginTop;
  const int orientedMarginRight = layout.marginRight;
  const int orientedMarginBottom = layout.marginBottom;
  const int orientedMarginLeft = layout.marginLeft;

  renderer.clearScreen();

  if (section->pageCount == 0) {
    LOG_DBG("ERS", "No pages to render");
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_EMPTY_CHAPTER), true, EpdFontFamily::BOLD);
    renderStatusBar();
    renderer.displayBuffer();
    automaticPageTurnActive = false;
    return;
  }

  if (section->currentPage < 0 || section->currentPage >= section->pageCount) {
    LOG_DBG("ERS", "Page out of bounds: %d (max %d)", section->currentPage, section->pageCount);
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_OUT_OF_BOUNDS), true, EpdFontFamily::BOLD);
    renderStatusBar();
    renderer.displayBuffer();
    automaticPageTurnActive = false;
    return;
  }

  {
    const unsigned long pageLoadStart = millis();
    auto p = section->loadPageFromSectionFile();
    lastRenderStats.pageLoadMs = millis() - pageLoadStart;
    if (!p) {
      if (pageLoadFailSpine_ != currentSpineIndex || pageLoadFailPage_ != section->currentPage) {
        pageLoadFailSpine_ = currentSpineIndex;
        pageLoadFailPage_ = section->currentPage;
        pageLoadFailStage_ = 1;
      } else if (pageLoadFailStage_ < 2) {
        pageLoadFailStage_ = 2;
      } else {
        pageLoadFailStage_ = 3;
      }
      automaticPageTurnActive = false;

      if (pageLoadFailStage_ == 1) {
        LOG_ERR("ERS", "Page %d load failed (spine %d, free=%lu); evicting caches and retrying", section->currentPage,
                currentSpineIndex, static_cast<unsigned long>(esp_get_free_heap_size()));
        if (FontCacheManager* fontCache = renderer.getFontCacheManager()) {
          fontCache->clearCache();
        }
        if (epub && epub->getCssParser()) {
          epub->getCssParser()->clearCaches(/*evictEverything=*/true);
        }
        resetBackgroundBuild();
        section.reset();
        requestUpdate();
        return;
      }

      if (pageLoadFailStage_ == 2) {
        LOG_ERR("ERS", "Page %d load failed again (spine %d, free=%lu); rebuilding section cache", section->currentPage,
                currentSpineIndex, static_cast<unsigned long>(esp_get_free_heap_size()));
        section->clearCache();
        section.reset();
        requestUpdate();
        return;
      }

      LOG_ERR("ERS", "Page %d unreadable after rebuild (spine %d); stopping retry loop", section->currentPage,
              currentSpineIndex);
      renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_EMPTY_CHAPTER), true, EpdFontFamily::BOLD);
      renderStatusBar();
      renderer.displayBuffer();
      return;
    }

    if (pageLoadFailStage_ != 0) {
      pageLoadFailSpine_ = -1;
      pageLoadFailPage_ = -1;
      pageLoadFailStage_ = 0;
    }

    // Collect footnotes from the loaded page
    currentPageFootnotes = std::move(p->footnotes);
    lastRenderStats.hadImages = p->hasImages();
    lastRenderStats.footnoteCount = static_cast<int>(currentPageFootnotes.size());
    lastRenderStats.spineIndex = currentSpineIndex;
    lastRenderStats.pageIndex = section->currentPage;
    lastRenderStats.pageCount = section->pageCount;
    const auto start = millis();
    renderContents(lock, std::move(p), orientedMarginTop, orientedMarginRight, orientedMarginBottom,
                   orientedMarginLeft);
    lastRenderStats.requestRenderMs = millis() - start;
    LOG_DBG("ERS", "Rendered page in %dms", lastRenderStats.requestRenderMs);
    checkHeapIntegrity("after_page_render");
  }
  // Re-acquire the render lock before any further state mutation.
  // renderContents() released it early (after triggerDisplay) to free the loop
  // task during the waveform. Everything below touches shared reader state and
  // must be serialised against loop()-side mutations.
  {
    RenderLock relock;

    // Defensive guard: section can be invalidated by loop-side flows while the
    // render lock was released during display waveform wait.
    if (!section) {
      LOG_ERR("ERS", "render: section became null after display completion");
      return;
    }

    if (footnoteHistory.empty()) {
      pendingProgressSave.spineIndex = currentSpineIndex;
      pendingProgressSave.page = section->currentPage;
      pendingProgressSave.pageCount = section->pageCount;
      pendingProgressSave.pending.store(true, std::memory_order_release);
    }
    lastRenderStats.freeHeapAfter = esp_get_free_heap_size();
    // Avoid heap walk in the hot render path; largest free block is sampled in index lifecycle logs.
    lastRenderStats.largestFreeBlockAfter = 0;
    lastRenderStats.valid = true;
    if (gpio.deviceIsX4Classic() && lastRenderStats.hadImages) {
      const auto& phases = lastRenderStats.phases;
      LOG_INF("ERS", "Image page timing: prepareMs=%lu bwMs=%lu displayMs=%lu grayMs=%lu totalMs=%lu",
              phases.prewarmMs, phases.bwRenderMs, phases.displayMs,
              phases.grayLsbMs + phases.grayDisplayMs + phases.bwRestoreMs, phases.totalMs);
    }
    const uint32_t totalFontLookups = lastRenderStats.fontCacheHits + lastRenderStats.fontCacheMisses;
    const uint32_t fontHitRatePct =
        totalFontLookups > 0 ? (lastRenderStats.fontCacheHits * 100UL) / totalFontLookups : 0UL;
    LOG_DBG(
        "ERS",
        "Page summary: spine=%d page=%d/%d prerendered=0 refresh=%s mode=0x%02X renderMs=%lu "
        "prewarmMs=%lu bwMs=%lu displayMs=%lu fontHits=%lu fontMisses=%lu fontHitPct=%lu glyphCalls=%lu glyphUs=%lu",
        currentSpineIndex, lastRenderedPageIndex_, lastRenderedPageCount_, refreshModeName(lastPageRefreshMode_),
        lastPageDisplayModeByte_, lastRenderStats.requestRenderMs, lastRenderStats.phases.prewarmMs,
        lastRenderStats.phases.bwRenderMs, lastRenderStats.phases.displayMs, lastRenderStats.fontCacheHits,
        lastRenderStats.fontCacheMisses, fontHitRatePct, lastRenderStats.fontGetBitmapCalls,
        lastRenderStats.fontGetBitmapTimeUs);

    if (pendingScreenshot) {
      // No restoreCurrentPageToBufferIfPreRendered() needed here: we are inside renderContents()
      // right after a fresh full render of the current page, before any pre-render is re-armed,
      // so the frame buffer already holds exactly what is on screen.
      pendingScreenshot = false;
      ScreenshotUtil::takeScreenshot(renderer);
    }

    // Pre-render was already scheduled in renderContents() before the lock was
    // released, so the loop task could start it during the waveform wait.
  }
}

int EpubReaderActivity::sectionBuildDisplayTarget() const {
  if (navTarget.kind == NavigationTarget::Kind::Page || buildResolvedAnchor_) return section->currentPage;
  // Deserializing an anchor target while the parser is live is optional.
  // Do not wake the render task for it on every slice if heap is too tight.
  if (esp_get_free_heap_size() < PRE_RENDER_MIN_FREE_HEAP_BYTES) return -1;
  if (navTarget.kind == NavigationTarget::Kind::TocIndex) {
    if (const auto page = section->getBuiltAnchorPage()) return *page;
  }
  if (navTarget.kind == NavigationTarget::Kind::TextAnchor &&
      navTarget.anchorStr.size() <= BookmarkStore::MAX_TEXT_ANCHOR_LENGTH) {
    return navTarget.fallbackPage;
  }
  return -1;
}

void EpubReaderActivity::renderSectionBuildingPass(RenderLock& lock, const RenderLayout& layout) {
  if (!section || !section->hasActiveBuild()) {
    // Build finished or was aborted between classifyRenderPass() and here — re-dispatch so the
    // correct pass (Normal, or a fresh BuildSection after a cross/fallback) runs.
    requestUpdate();
    return;
  }

  // Draw a built page target, or confirm a saved text anchor on its recorded
  // page. A text match elsewhere must wait for the complete layout so the
  // closest occurrence wins even when several pages repeat the same text.
  const int target = sectionBuildDisplayTarget();
  const int built = static_cast<int>(section->activeBuildPageCount());
  if (target >= 0 && target < built) {
    if (target == buildDisplayedPage_) {
      return;  // already handled this target (drawn, or an image page we're waiting out)
    }
    auto page = section->loadPageFromActiveBuild(static_cast<uint16_t>(target));
    if (page && (navTarget.kind != NavigationTarget::Kind::TextAnchor ||
                 bookmarkPageText(*page).find(navTarget.anchorStr) != std::string::npos)) {
      bool ready = true;
      if (page->hasImages()) {
        const bool forceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
        const bool needsDecode = page->hasUncachedImages(forceLoad, true);
        if (needsDecode && buildImageRetryAt_ != 0 &&
            static_cast<int32_t>(millis() - buildImageRetryAt_) < 0) return;
        // Keep the parser's arena and borrowed framebuffer intact. Extraction
        // and decoding use their own, non-overlapping heap allocations instead.
        ready = !needsDecode || (esp_get_free_heap_size() >= 64 * 1024 &&
                  heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT) >= 36 * 1024);
        if (ready) {
          HalPowerManager::Lock powerLock;
          imageProcessingActive_ = needsDecode;
          ready = page->prepareImagesDuringBuild(renderer, layout.marginLeft,
                     layout.marginTop + getImageOnlyPageYOffset(*page, layout.viewportHeight), forceLoad);
          imageProcessingActive_ = false;
          checkHeapIntegrity("after_active_build_image_warm");
        }
        if (!ready) buildImageRetryAt_ = millis() + 1000;
      }
      if (ready) {
        buildDisplayedPage_ = target;
        buildImageRetryAt_ = 0;
        buildResolvedAnchor_ = navTarget.kind != NavigationTarget::Kind::Page;
        section->currentPage = target;
        buildLastPaintedPage_ = target;
        buildLastPaintedHadImages_ = page->hasImages();
        buildingPopupShown_ = false;
        displayBuildPage(lock, *page, layout);
        return;
      }
    } else {
      buildDisplayedPage_ = target;  // A saved text anchor did not match this page.
    }
  }

  // Requested page not built or safely decoded yet: show the initial indexing
  // popup once, leaving any already-displayed page underneath it.
  if (!buildingPopupShown_ && !hideChapterIndexingPopup()) {
    GUI.drawPopup(renderer, tr(STR_INDEXING));
    buildingPopupShown_ = true;
  }
}

// TODO: Failure handling
void EpubReaderActivity::render(RenderLock&& lock) {
  if (!epub) {
    return;
  }

  renderer.setTextDarkness(BookTextOverrides::value(bookTextOverrides.darkness, SETTINGS.textDarkness));

  if (fb2MigrationNotice || fb2MigrationFailed) {
    renderer.clearScreen();
    const char* lines[] = {fb2MigrationFailed ? "Ошибка переноса отметок FB2" : "FB2: цельные главы",
                           fb2MigrationFailed ? "Данные сохранены, книга закрыта." : "Проверьте позицию: начало главы.",
                           "Старые закладки и выделения —",
                           "в резервной папке на SD",
                           "с окончанием .before-native-chapters.",
                           fb2MigrationFailed ? "Назад: закрыть книгу" : "OK: читать     Назад: закрыть книгу"};
    int y = (renderer.getScreenHeight() - 6 * 34) / 2;
    for (const char* line : lines) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line, true);
      y += 34;
    }
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    return;
  }

  recoverSecondaryBufferIfNeeded();

  const int spineCount = epub->getSpineItemsCount();
  if (spineCount <= 0) {
    LOG_ERR("ERS", "EPUB has no spine items, aborting render");
    automaticPageTurnActive = false;
    return;
  }

  clampSpineIndex(spineCount);

  // The finished-book pass needs no layout/stats setup, and only arms a flag — the lock stays
  // held for the rest of this call and is released by the render task as usual.
  if (currentSpineIndex == spineCount) {
    renderFinishedBookPass(spineCount);
    return;
  }

  // Push the render-time guide-dots option before any page draws (the scheduled
  // pre-render also picks it up: it only runs after this). Unlike bionic reading
  // this is not part of the section cache key, so toggling needs no rebuild.
  TextBlock::setGuideDots(getEffectiveGuideDots());

  const RenderLayout layout = computeRenderLayout();
  lastRenderStats = {};
  lastRenderStats.orientation = static_cast<uint8_t>(renderer.getOrientation());
  lastRenderStats.marginTop = layout.marginTop;
  lastRenderStats.marginRight = layout.marginRight;
  lastRenderStats.marginBottom = layout.marginBottom;
  lastRenderStats.marginLeft = layout.marginLeft;
  lastRenderStats.viewportWidth = layout.viewportWidth;
  lastRenderStats.viewportHeight = layout.viewportHeight;
  lastRenderStats.embeddedStyle = getEffectiveEmbeddedStyle();
  lastRenderStats.imageRendering = getEffectiveImageRendering();
  lastRenderStats.effectiveFontId = getEffectiveReaderFontId();
  lastRenderStats.textAntiAliasing = getEffectiveTextAntiAliasing();
  lastRenderStats.freeHeapBefore = esp_get_free_heap_size();
  // Avoid heap walk in the hot render path; largest free block is sampled in index lifecycle logs.
  lastRenderStats.largestFreeBlockBefore = 0;
  // Hold off a pure pre-render while a deferred AA pass is still owed for the
  // CURRENT page. The pre-render writes the next page into frameBuffer, but the
  // deferred AA's cleanup (cleanupGrayscaleWithPreviousBuffer) ends by copying
  // frameBufferActive — the current page — back over frameBuffer. If the pre-render
  // ran first, that copy would clobber the pre-rendered next page, and the next
  // page turn (BufferDisplay) would then flush the stale current page with only a
  // fresh status bar drawn over it (observed on X3 as "every second page doesn't
  // change"). Keep pendingPreRender armed and bail; runDeferredGrayscalePass()
  // re-requests an update once the AA pass has run, at which point the pre-render
  // proceeds against the correct buffer state. Guard only the pre-render: a real
  // page turn (usePreRenderedBuffer / Normal) must still render immediately.
  //
  // X3 only: this ordering hazard exists because X3 keeps _refreshPending asserted
  // for the whole multi-second waveform, which blocks runDeferredGrayscalePass()
  // (it self-gates on !isRefreshPending()) and lets the pre-render slip in ahead of
  // the AA. X4 clears _refreshPending inline in triggerDisplay(), so the deferred AA
  // — which serviceBackgroundWork() runs first — always completes before any
  // pre-render; the guard is unnecessary there and reordering its differential
  // refresh / RED-RAM baseline only reintroduces ghosting.
  if (renderer.isX3() && pendingGrayscale_.active && pendingPreRender && !usePreRenderedBuffer &&
      classifyRenderPass() == RenderPass::PreRender) {
    // Logged so the pre-render chain has no silent link left: a deferred pass that is
    // held here and then never re-kicked is otherwise indistinguishable from one that was
    // never armed. Fires at most once or twice per page, X3 only.
    LOG_DBG("ERS", "PreRender deferred: AA owed");
    return;
  }

  // Classify the pass, then consume the pre-render flags.
  const RenderPass pass = classifyRenderPass();
  pendingPreRender = false;
  usePreRenderedBuffer = false;
  // Any other pass redraws the write framebuffer and flushes/swaps, destroying pre-rendered
  // pixels — so a completed pre-render must be discarded here even when its (spineIndex,
  // pageIndex) still matches the current page. Keeping ready=true across an intervening
  // Normal render (periodic status-bar/battery/clock update) let the next page turn take the
  // BufferDisplay path and flush the STALE current page with only a fresh status bar drawn
  // over it (observed as "page counter advances but content doesn't, every 30-40 pages" —
  // the battery-percent tick cadence). This does not cost the hit: renderContents() re-arms
  // pendingPreRender when ready is false, and the re-render runs during the same render's
  // waveform wait. The BufferDisplay/PreRender passes manage ready themselves.
  if (pass != RenderPass::PreRender && pass != RenderPass::BufferDisplay && preRenderedPage.ready) {
    preRenderedPage.ready = false;
  }

  switch (pass) {
    case RenderPass::FinishedBook:
      // Handled above before layout setup; unreachable here.
      return;
    case RenderPass::PreRender:
      renderPreRenderPass(layout);
      return;
    case RenderPass::BufferDisplay:
      if (renderBufferDisplayPass(layout)) {
        return;
      }
      // Fast path could not be taken (load failed / image page) — fall through to Normal.
      renderNormalPass(lock, layout);
      return;
    case RenderPass::BuildSection:
      if (!buildSection(layout)) {
        return;
      }
      // Flush any image dimensions this build just resolved (foreground path).
      epub->persistImageManifest();
      renderNormalPass(lock, layout);
      return;
    case RenderPass::SectionBuilding:
      renderSectionBuildingPass(lock, layout);
      return;
    case RenderPass::Normal:
      renderNormalPass(lock, layout);
      return;
  }
}

bool EpubReaderActivity::maybeRestartForFragmentedHeap(const uint32_t freeHeap, const uint32_t contigHeap) {
  // Reboot-based defrag should only run when the failure clearly looks like
  // fragmentation (plenty of total heap, but contiguous block too small).
  constexpr uint32_t RESTART_MIN_FREE_HEAP_BYTES = 96 * 1024;
  constexpr uint32_t SECONDARY_BUFFER_BYTES = 52 * 1024;

  if (fragmentationRecoveryRestartAttempted_) {
    return false;
  }
  if (freeHeap < RESTART_MIN_FREE_HEAP_BYTES || contigHeap >= SECONDARY_BUFFER_BYTES) {
    return false;
  }

  fragmentationRecoveryRestartAttempted_ = true;

  // Persist the live position only when it is authoritative. During a section (re)build
  // (readerPhase_ != READING, or section already reset for one) the saved navTarget has not
  // been applied yet — a fresh Section still sits at currentPage 0 — and saving that would
  // clobber the user's real position in progress.bin, which already holds the correct value
  // (issue #75: progress reset to the chapter start after a heap-recovery reboot).
  const int page = (section ? section->currentPage : 0);
  const int pageCount = (section ? section->pageCount : 0);
  if (section && readerPhase_ == ReaderPhase::READING) {
    saveProgress(currentSpineIndex, page, pageCount);
  }

  // Release both framebuffers (primary + secondary already gone) to free ~48 KB
  // more contiguous heap, then do a pre-reboot warm pass for any images that
  // couldn't be decoded with only the secondary released. Pixel writes land in a
  // small scratch buffer (discarded on reboot); we only care about the .pxc files
  // that get written to SD so the next boot can render images without a decoder.
  if (section) {
    const size_t scratchSize = static_cast<size_t>(renderer.getDisplayWidthBytes()) * renderer.getDisplayHeight();
    auto* scratch = static_cast<uint8_t*>(malloc(scratchSize));
    if (scratch && renderer.releaseFrameBuffersWithScratch(scratch, scratchSize)) {
      LOG_ERR("ERS", "Pre-reboot image warm pass: freed primary fb, scratch=%u bytes", scratchSize);
      const bool preRebootForceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
      section->warmAllImageCaches(0, 0, preRebootForceLoad, /*monochromeOutput=*/true);
      // scratch is leaked intentionally — reboot follows immediately
    } else {
      free(scratch);
    }
  }

  LOG_ERR("ERS", "Fragmented heap recovery: free=%lu contig=%lu, restarting directly to reader (spine=%d page=%d/%d)",
          freeHeap, contigHeap, currentSpineIndex, page, pageCount);
  if (trySilentRestartToReaderForHeapRecovery()) {
    return true;
  }
  LOG_ERR("ERS", "Heap recovery restart blocked by safety latch; staying in degraded mode");
  return false;
}

bool EpubReaderActivity::writeReaderProgressCache(const std::string& cachePath, const int spineIndex,
                                                  const int currentPage, const int pageCount, const uint8_t percent,
                                                  const int bookCurrentPage, const int bookTotalPages,
                                                  const std::string& textAnchor) {
  FsFile f;
  if (!Storage.openFileForWrite("ERS", cachePath + "/progress.bin", f)) {
    LOG_ERR("ERS", "Failed to open progress cache: %s", cachePath.c_str());
    return false;
  }

  uint8_t data[PROGRESS_BASE_SIZE];
  data[0] = spineIndex & 0xFF;
  data[1] = (spineIndex >> 8) & 0xFF;
  data[2] = currentPage & 0xFF;
  data[3] = (currentPage >> 8) & 0xFF;
  data[4] = pageCount & 0xFF;
  data[5] = (pageCount >> 8) & 0xFF;
  data[6] = percent;
  data[7] = bookCurrentPage & 0xFF;
  data[8] = (bookCurrentPage >> 8) & 0xFF;
  data[9] = bookTotalPages & 0xFF;
  data[10] = (bookTotalPages >> 8) & 0xFF;
  bool ok = f.write(data, sizeof(data)) == sizeof(data);
  if (ok && !textAnchor.empty() && textAnchor.size() <= BookmarkStore::MAX_TEXT_ANCHOR_LENGTH) {
    const uint8_t header[] = {PROGRESS_TEXT_ANCHOR_MARKER, static_cast<uint8_t>(textAnchor.size())};
    ok = f.write(header, sizeof(header)) == sizeof(header) &&
         f.write(reinterpret_cast<const uint8_t*>(textAnchor.data()), textAnchor.size()) == textAnchor.size();
  }
  return f.close() && ok;
}

void EpubReaderActivity::saveProgress(int spineIndex, int currentPage, int pageCount, const std::string& textAnchor) {
  if (!footnoteHistory.empty()) return;
  const uint8_t percent = epubProgressPercentByte(*epub, spineIndex, currentPage, pageCount);
  int bookCurrentPage = 0;
  int bookTotalPages = 0;
  epubBookPageEstimate(*epub, spineIndex, currentPage, pageCount, bookCurrentPage, bookTotalPages);
  if (!writeReaderProgressCache(epub->getCachePath(), spineIndex, currentPage, pageCount, percent, bookCurrentPage,
                                bookTotalPages, textAnchor)) {
    LOG_ERR("ERS", "Could not save progress!");
    return;
  }
  // pageCount 0 means the percent is the "unknown" placeholder (see epubProgressPercentByte),
  // e.g. a mid-build page turn. Don't push it into the session tracker: recordSession()
  // overwrites the stored per-book progress, so an unknown 0 at session end would regress it.
  if (pageCount > 0) {
    globalReadingSessionTracker().updateProgress(percent);
  }
  LOG_DBG("ERS", "Progress saved: Chapter %d, Page %d (%d%%)", spineIndex, currentPage, percent);
}
void EpubReaderActivity::renderContents(RenderLock& lock, std::unique_ptr<Page> page, const int orientedMarginTop,
                                        const int orientedMarginRight, const int orientedMarginBottom,
                                        const int orientedMarginLeft) {
  const auto t0 = millis();
  logReaderMemSnapshot("render_start");
  // Pin the page identity now, while it still describes what this pass is about to draw.
  if (section) {
    lastRenderedSpineIndex_ = currentSpineIndex;
    lastRenderedPageIndex_ = section->currentPage;
    lastRenderedPageCount_ = section->pageCount;
  }
  auto* fcm = renderer.getFontCacheManager();
  fcm->resetStats();

  const int viewportHeight = std::max(0, renderer.getScreenHeight() - orientedMarginTop - orientedMarginBottom);
  const int contentTop = orientedMarginTop + getImageOnlyPageYOffset(*page, viewportHeight);

  const bool singlePassAa = useSinglePassTextAntialiasing(*page);
  const bool aaEnabledForThisRender = !singlePassAa && !renderer.isDarkMode() && getEffectiveTextAntiAliasing() &&
                                      renderer.hasSecondaryBuffer() && !secondaryBufferDegraded_;
  if (getEffectiveTextAntiAliasing() && !singlePassAa && !aaEnabledForThisRender) {
    LOG_DBG("ERS", "AA skipped: secondary display buffer unavailable/degraded");
  }
  lastRenderStats.textAntiAliasing = aaEnabledForThisRender;

  // Always use 1-bit Atkinson dither for images in the epub reader.
  const bool imageMonochrome = true;

  // Warm any missing image pixel caches BEFORE font prewarm and BW backup chunks
  // reduce heap contig below the ~49 KB the PNG decoder needs. The decode
  // writes pixels into the framebuffer as a side effect, so we reclear before
  // the real BW render begins. Skips when no decode is needed (all images cached
  // or the page is text-only). Mirrors the effectiveForceLoad rule used by the
  // BW render below so placeholder logic is identical.
  //
  // If the secondary frame buffer is allocated (~52 KB on X3, ~48 KB on X4) and
  // the page has images that still need decoding, release it before the warm pass
  // so the PNG/JPEG decoder can use that contiguous block. The secondary buffer
  // is safe to release here because no waveform is pending: displayBuffer() has
  // not been called yet this render cycle. We reallocate after warm completes.
  // This mirrors the same technique used during section indexing (createSectionFile).
  const bool warmForceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
  bool releasedSecondaryForWarm = false;
  // Set for the whole warm pass (decode included, not just the release/realloc bracket):
  // stepBackgroundSectionBuild()/stepCurrentSectionBuild() check this and refuse to start
  // heap-hungry work while it's true. RenderLock already excludes them structurally (both
  // bail on RenderLock::peek(), and this whole pass runs under the lock the render task took
  // before calling renderContents()) — this flag is a second, explicit guard against that
  // invariant silently breaking if a future change adds a yield point in here.
  imageProcessingActive_ = page->hasUncachedImages(warmForceLoad, imageMonochrome);
  if (imageProcessingActive_ && renderer.hasSecondaryBuffer()) {
    renderer.releaseSecondaryBuffer();
    releasedSecondaryForWarm = true;
    LOG_DBG("ERS", "Released secondary buffer for image warm pass");
  }
  page->warmImageCaches(renderer, orientedMarginLeft, contentTop, warmForceLoad, imageMonochrome);
  // Image decode (JPEG/PNG) is the deepest, most heap-hungry work in a render pass
  // and the prime suspect for the lazy multi_heap poisoning assert. Check here, right
  // after the warm/decode pass, so corruption is attributed to the decode rather than
  // to whatever frees next. Mirrors the after_createSectionFile tripwire.
  checkHeapIntegrity("after_image_warm_pass");
  if (releasedSecondaryForWarm) {
    // Safe to evict here: the font prewarm for this page runs AFTER this realloc (image
    // warm is deliberately ordered before it), so cleared glyph slots are rebuilt anyway.
    if (!reallocSecondaryEvictingCaches()) {
      LOG_ERR("ERS", "Failed to reallocate secondary buffer after image warm — display quality degraded");
      secondaryBufferDegraded_ = true;
      if (!renderer.isX3()) {
        renderer.setSingleBufferFastDiff(true);
      }
      const uint32_t freeAfterWarm = esp_get_free_heap_size();
      // See the matching comment in compileSectionCache: do not walk the TLSF free-block
      // list here either, for the same post-decode-failure corruption risk.
      if (maybeRestartForFragmentedHeap(freeAfterWarm, 0)) {
        imageProcessingActive_ = false;
        return;  // fragmented-heap recovery reboot in progress
      }
    }
    // NOTE: do NOT syncRedRamFromFrameBuffer() here. reallocSecondaryBuffer() fills the new
    // secondary with WHITE, and syncRedRamFromFrameBuffer() copies frameBufferActive (that white
    // buffer) into RED RAM — which DESTROYS the correct baseline: RED already holds the previously
    // displayed frame (the page under this one) from its own post-display sync, and _redRamSynced
    // survives release/realloc. Reseeding from the white buffer made the next FAST differential diff
    // the new page against white, so the previous page (e.g. the cover) bled through ("next page
    // overloaded over the cover"). The displayed frame is gone from both host buffers after the
    // release, so the controller's retained RED RAM is the only correct baseline — leave it intact.
  }
  imageProcessingActive_ = false;
  renderer.clearScreen();

  logReaderMemSnapshot("prewarm_begin");

  // Font prewarm: scan pass accumulates text, then prewarm, then real render
  const uint32_t heapBefore = esp_get_free_heap_size();
  auto scope = fcm->createPrewarmScope();
  page->renderTextOnly(renderer, getEffectiveReaderFontId(), orientedMarginLeft, contentTop);  // scan pass
  scope.endScanAndPrewarm();
  const uint32_t heapAfter = esp_get_free_heap_size();
  fcm->logStats("prewarm");
  const auto tPrewarm = millis();

  LOG_DBG("ERS", "Heap: before=%lu after=%lu delta=%ld", heapBefore, heapAfter,
          (int32_t)heapAfter - (int32_t)heapBefore);
  logReaderMemSnapshot("prewarm_end");

  const bool effectiveForceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
  pageHasPlaceholders = page->hasPlaceholderImages(effectiveForceLoad, imageMonochrome);

  const bool repaintBuiltPage = completedBuildDisplayPage_ >= 0 && completedBuildDisplayPage_ == section->currentPage;
  bool forceHalfRefreshThisPage = pendingHalfRefreshAfterImagePage && SETTINGS.halfRefreshAfterImagePage && !repaintBuiltPage;
  pendingHalfRefreshAfterImagePage = false;
  lastRenderStats.imagePageWithAA = false;
  lastRenderStats.forcedHalfRefresh = forceHalfRefreshThisPage;

  logReaderMemSnapshot("before_bw_render");
  renderer.setDitherTextEdges(singlePassAa);
  page->render(renderer, getEffectiveReaderFontId(), orientedMarginLeft, contentTop, effectiveForceLoad,
               imageMonochrome);
  renderer.setDitherTextEdges(false);
  drawClippingHighlights(*page, getEffectiveReaderFontId(), contentTop, orientedMarginLeft);
  // The BW render also touches images (placeholder/cache draws) and runs the full
  // glyph pipeline; check here too so a clean after_image_warm_pass followed by a
  // corrupt reading convicts the BW render rather than the decode.
  checkHeapIntegrity("after_bw_render");
#if DEBUG_BACKGROUND_WORK
  // This page was rendered fresh on the render task (not served from a Background-A
  // pre-render). Mark the overlay as a miss before the status bar draws it.
  backgroundAGlyph_ = '-';
#endif
  renderStatusBar();
  fcm->logStats("bw_render");
  const auto tBwRender = millis();
  logReaderMemSnapshot("after_bw_render");
  // Resolve this page's refresh mode (consuming any force flags), then fire it.
  // With AA enabled on X4 the refresh goes out async so the grayscale planes
  // can render during the waveform (inline AA below); everywhere else the
  // trigger blocks through the waveform exactly as before.
  completedBuildDisplayPage_ = -1;
  HalDisplay::RefreshMode pageRefreshMode;
  if (secondaryBufferDegraded_) {
    // The controller retains the previous frame in RED RAM, so X4 can continue
    // normal FAST turns in single-buffer mode. Keep the user's periodic HALF
    // cadence for ghost clearing instead of flashing FULL on every action.
    pageRefreshMode = repaintBuiltPage ? HalDisplay::FAST_REFRESH
                                       : ReaderUtils::nextRefreshCycleMode(renderer, pagesUntilFullRefresh);
  } else if (forceRefreshModeNextRender_ >= 0) {
    // Manual force-refresh button: apply the requested mode for this one render. A manual refresh
    // gives its own clean baseline, so consume any armed post-popup HALF too rather than letting it
    // carry over and force an unrelated later page to HALF.
    forceHalfRefreshAfterPopup_ = false;
    pageRefreshMode = static_cast<HalDisplay::RefreshMode>(forceRefreshModeNextRender_);
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
    forceRefreshModeNextRender_ = -1;
  } else if (forceHalfRefreshAfterPopup_) {
    // First real page after the indexing popup, shown directly here because the build finished
    // in a single slice (e.g. a one-page cover) and never went through displayBuildPage(). See
    // forceHalfRefreshAfterPopup_.
    forceHalfRefreshAfterPopup_ = false;
    pageRefreshMode = HalDisplay::HALF_REFRESH;
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  } else if (forceHalfRefreshThisPage) {
    pageRefreshMode = HalDisplay::HALF_REFRESH;
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  } else if (repaintBuiltPage) {
    pageRefreshMode = HalDisplay::FAST_REFRESH;
  } else {
    pageRefreshMode = ReaderUtils::nextRefreshCycleMode(renderer, pagesUntilFullRefresh);
  }
  // Inline AA is X4-only: X4 waits out the waveform inside the trigger, so the
  // async split hands that window to the plane renders. X3 returns pre-waveform
  // from its trigger already and keeps the deferred loop-task pass.
  //
  // The inline pass runs under the render lock with no cancellation point, and it is not
  // cheap: only its LSB plane render overlaps the waveform, while the plane SPI writes, the
  // gray flush and the restore write are all additive. So drop it outright when the page is
  // already on its way out — otherwise a burst of turns pays that in full for every
  // intermediate page it immediately discards. Evaluated here, as late as possible, so a
  // gesture that begins during the (long) BW render still counts.
  //
  // X3's deferred pass needs no equivalent gate and keeps its original arming: it is only
  // ever run from the idle loop (which a pending turn makes unreachable) and pageTurn()
  // clears it, so it is already cancellable by design.
  const bool aaPreempted = aaEnabledForThisRender && !renderer.isX3() && aaPreemptedByNavigation();
  if (aaPreempted) {
    LOG_DBG("ERS", "Inline AA skipped: page preempted by navigation");
  }
  const bool inlineAaThisRender = aaEnabledForThisRender && !renderer.isX3() && !aaPreempted;
  const bool deferredAaThisRender = aaEnabledForThisRender && renderer.isX3();
  lastRenderStats.textAntiAliasing = singlePassAa || inlineAaThisRender || deferredAaThisRender;
  if (inlineAaThisRender) {
    renderer.triggerDisplayAsync(pageRefreshMode);
  } else {
    renderer.triggerDisplay(pageRefreshMode);
  }
  // Real content is now on screen; any indexing popup it replaced is gone. Clear the flag for the
  // abandon-to-adjacent-section path, which reaches this Normal pass without going through
  // renderSectionBuildingPass()/displayBuildPage() where buildingPopupShown_ is otherwise reset.
  buildingPopupShown_ = false;
  // Capture this page's refresh mode/byte NOW, before the lock is released and the deferred-AA
  // grayscale display overwrites the renderer's last-mode (which would otherwise mislabel the
  // page summary logged afterwards).
  lastPageRefreshMode_ = renderer.getLastRefreshMode();
  lastPageDisplayModeByte_ = renderer.getLastDisplayModeByte();
  const auto tDisplay = millis();

  // Schedule a half-refresh on the next page turn after an image page to reduce ghosting.
  // Must be checked BEFORE page is moved into pendingGrayscale_ below.
  if (page->hasImages() && !page->allImagesArePlaceholders(effectiveForceLoad, imageMonochrome) &&
      getEffectiveImageRendering() != CrossPointSettings::IMAGES_SUPPRESS) {
    pendingHalfRefreshAfterImagePage = true;
  }

  if (inlineAaThisRender) {
    // Inline AA (X4): the BW waveform is still running from triggerDisplayAsync().
    // Render the grayscale planes now — the LSB plane lands inside the waveform
    // window, so after the wait only the LSB SPI write, the MSB plane and the
    // short gray flush remain. The AA touch-up then reads as the tail of the
    // page refresh instead of a separate later update (issue #71).
    renderer.setFastGrayscaleLut(BookTextOverrides::value(bookTextOverrides.fastAa, SETTINGS.fastAntiAliasing));
    const int aaFontId = getEffectiveReaderFontId();
    const Page* pagePtr = page.get();
    // The per-element abort buys no wall-clock here — this plane render is overlapped with the
    // BW waveform, so bailing early just idles in finishDisplayAsync() for the remainder. It is
    // still worth setting: latching planeAborted means the pass aborts even if the input signal
    // has been drained by the loop task before the predicate below is evaluated.
    bool planeAborted = false;
    const auto gt = renderer.renderGrayscalePlanesInterleaved(
        [&](GfxRenderer::RenderMode) {
          if (!pagePtr->renderTextOnly(renderer, aaFontId, orientedMarginLeft, contentTop, /*abortable=*/true)) {
            planeAborted = true;
            return;
          }
          pagePtr->renderImagesFromGrayscaleCache(renderer, orientedMarginLeft, contentTop);
        },
        // Re-checked here because the up-front gate can only see the gesture as it stands when
        // the render begins; the pass itself is ~1 s long, so most presses during a burst land
        // after that decision and would otherwise be unstoppable.
        [&] { return planeAborted || aaPreemptedByNavigation(); });
    LOG_DBG("ERS", "Inline AA%s: planes=%lums gray=%lums restore=%lums", gt.aborted ? " ABORTED" : "", gt.planesMs,
            gt.displayMs, gt.restoreMs);
    checkHeapIntegrity("after_inline_aa");
    lastRenderStats.usedGrayscale = !gt.aborted;
    lastRenderStats.textAntiAliasing = !gt.aborted;
    lastRenderStats.phases = {tPrewarm - t0, tBwRender - tPrewarm, tDisplay - tBwRender, 0, gt.planesMs, 0,
                              gt.displayMs,  gt.restoreMs,         millis() - t0};
  } else if (deferredAaThisRender) {
    // Deferred grayscale (X3): store context before releasing the lock, so
    // loop() can run the AA pass once the waveform ends. The page is kept
    // alive via shared_ptr.
    pendingGrayscale_.active = true;
    pendingGrayscale_.page = std::move(page);
    pendingGrayscale_.fontId = getEffectiveReaderFontId();
    pendingGrayscale_.marginLeft = orientedMarginLeft;
    pendingGrayscale_.contentTop = contentTop;
    pendingGrayscale_.fastLut = BookTextOverrides::value(bookTextOverrides.fastAa, SETTINGS.fastAntiAliasing);
    lastRenderStats.usedGrayscale = true;
    lastRenderStats.phases = {tPrewarm - t0, tBwRender - tPrewarm, tDisplay - tBwRender, 0, 0, 0, 0, 0, tDisplay - t0};
  }

  indexingPolicy_.pageDisplayed();

  // Collect font stats before releasing the lock (these read renderer state).
  if (const auto* cacheManager = renderer.getFontCacheManager()) {
    if (const auto* decompressor = cacheManager->getDecompressor()) {
      const auto& stats = decompressor->getStats();
      lastRenderStats.fontCacheHits = stats.cacheHits;
      lastRenderStats.fontCacheMisses = stats.cacheMisses;
      lastRenderStats.fontDecompressMs = stats.decompressTimeMs;
      lastRenderStats.fontUniqueGroups = stats.uniqueGroupsAccessed;
      lastRenderStats.fontPageBufferBytes = stats.pageBufferBytes;
      lastRenderStats.fontPageGlyphsBytes = stats.pageGlyphsBytes;
      lastRenderStats.fontPeakTempBytes = stats.peakTempBytes;
      lastRenderStats.fontGetBitmapTimeUs = stats.getBitmapTimeUs;
      lastRenderStats.fontGetBitmapCalls = stats.getBitmapCalls;
    }
  }

  // Schedule the pre-render BEFORE releasing the lock so the loop task can
  // execute it during the waveform wait (~2-4s on X3). frameBuffer is already
  // swapped — the loop task writes into the new (inactive) buffer while the
  // display controller scans the old one. If a page turn fires during the
  // waveform it will clear preRenderedPage.ready and the stale pre-render
  // result is discarded — no correctness issue.
  if (!preRenderedPage.ready && section && section->currentPage + 1 < section->pageCount) {
    pendingPreRender = true;
    requestUpdate();
  }

  // Release the render lock NOW — the waveform is running in hardware and
  // frameBuffer is already swapped. The loop task gets full CPU during the
  // waveform for input handling and pre-render scheduling.
  lock.unlock();

#ifdef ERS_TEST_WIDEN_RENDER_WINDOW_MS
  // TEST HOOK — never defined by any environment in platformio.ini. Holds the mid-render
  // unlocked window open so a transition requested during it deterministically overlaps a live
  // render pass, which is otherwise a ~1-2 s target that has to be hit by hand. Validates
  // RenderLock(ExclusiveActivityAccess): with the guard, the transition logs
  // "Transition waited Nms" and proceeds safely; swap the two ExclusiveActivityAccess call
  // sites in ActivityManager::loop() back to the plain constructor and the same gesture runs
  // the activity's destructor while this pass is still using `this`.
  // Build with: PLATFORMIO_BUILD_FLAGS=-DERS_TEST_WIDEN_RENDER_WINDOW_MS=4000 pio run
  LOG_INF("ERS", "TEST: holding the mid-render unlocked window open for %d ms", ERS_TEST_WIDEN_RENDER_WINDOW_MS);
  delay(ERS_TEST_WIDEN_RENDER_WINDOW_MS);
#endif

  // Sleep until BUSY deasserts, then do post-waveform SPI work (DTM1 resync
  // on X3, conditioning passes, flag updates). SPI ownership transfers back
  // to this task only after completeDisplay() returns.
  renderer.completeDisplay();
}

void EpubReaderActivity::displayBuildPage(RenderLock& lock, const Page& page, const RenderLayout& layout) {
  // The build is paused by RenderLock. Image pages arrive with their mono
  // pixel caches prepared, without borrowing or resetting the parser's memory.
  // As with normal rendering, clear the warm-pass framebuffer before drawing.
  const int viewportHeight = std::max(0, renderer.getScreenHeight() - layout.marginTop - layout.marginBottom);
  const int contentTop = layout.marginTop + getImageOnlyPageYOffset(page, viewportHeight);

  auto* fcm = renderer.getFontCacheManager();
  auto scope = fcm->createPrewarmScope();
  page.renderTextOnly(renderer, getEffectiveReaderFontId(), layout.marginLeft, contentTop);  // scan pass
  scope.endScanAndPrewarm();

  renderer.clearScreen();
  renderer.setDitherTextEdges(useSinglePassTextAntialiasing(page));
  const bool forceLoad = forceLoadLargeImages || !SETTINGS.largeImagePlaceholder;
  pageHasPlaceholders = page.hasPlaceholderImages(forceLoad, true);
  page.render(renderer, getEffectiveReaderFontId(), layout.marginLeft, contentTop, forceLoad, true);
  renderer.setDitherTextEdges(false);
  drawClippingHighlights(page, getEffectiveReaderFontId(), contentTop, layout.marginLeft);
  renderStatusBar();
  const bool cleanAfterImage = pendingHalfRefreshAfterImagePage && SETTINGS.halfRefreshAfterImagePage;
  pendingHalfRefreshAfterImagePage = false;
  if (forceHalfRefreshAfterPopup_ || cleanAfterImage) {
    // First real page after the indexing popup: establish a clean baseline (see
    // forceHalfRefreshAfterPopup_) instead of compounding onto the popup's FAST refresh.
    forceHalfRefreshAfterPopup_ = false;
    renderer.triggerDisplay(HalDisplay::HALF_REFRESH);
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  } else {
    ReaderUtils::triggerWithRefreshCycle(renderer, pagesUntilFullRefresh);
  }
  if (page.hasImages() && !page.allImagesArePlaceholders(forceLoad, true) && SETTINGS.halfRefreshAfterImagePage) {
    pendingHalfRefreshAfterImagePage = true;
  }
  indexingPolicy_.pageDisplayed();
  // Release the lock before the (blocking) waveform wait so stepCurrentSectionBuild() can run a
  // build slice on the loop task while the panel refreshes — the same hand-off renderContents()
  // uses for Background-A.
  lock.unlock();
  renderer.completeDisplay();
}

void EpubReaderActivity::renderPageContentOnly(const Page& page, const int orientedMarginTop,
                                               const int orientedMarginRight, const int orientedMarginBottom,
                                               const int orientedMarginLeft) {
  // This path also restores a page after a menu/preview changed renderer state.
  renderer.setTextDarkness(BookTextOverrides::value(bookTextOverrides.darkness, SETTINGS.textDarkness));

  auto* fcm = renderer.getFontCacheManager();
  fcm->resetStats();

  const int viewportHeight = std::max(0, renderer.getScreenHeight() - orientedMarginTop - orientedMarginBottom);
  const int contentTop = orientedMarginTop + getImageOnlyPageYOffset(page, viewportHeight);

  auto scope = fcm->createPrewarmScope();
  page.renderTextOnly(renderer, getEffectiveReaderFontId(), orientedMarginLeft, contentTop);
  scope.endScanAndPrewarm();

  renderer.clearScreen();
  renderer.setDitherTextEdges(useSinglePassTextAntialiasing(page));
  page.render(renderer, getEffectiveReaderFontId(), orientedMarginLeft, contentTop);
  renderer.setDitherTextEdges(false);
  drawClippingHighlights(page, getEffectiveReaderFontId(), contentTop, orientedMarginLeft);
  // Status bar intentionally omitted — superimposed at display time with live values.
}

bool EpubReaderActivity::aaPreemptedByNavigation() const {
  // 1) An update is already queued — a turn has completed and its render is waiting.
  if (isUpdateSuperseded()) {
    return true;
  }
  // 2) The sampler has seen a press the loop task has not drained yet. Covers the first
  //    ~10 ms of a gesture, before the press reaches the live-state snapshot below.
  if (mappedInput.hasPendingInput()) {
    return true;
  }
  // 3) A navigation button is down. This is the window the queued-update signal alone
  //    misses: a page turn is only classified on RELEASE, so between press and release
  //    nothing else indicates that the page on screen is about to be replaced — which is
  //    exactly when the AA pass would start and then be unstoppable.
  //
  //    Bounded by LONG_PRESS_MS: past that threshold the Long event has already fired and
  //    been acted on (chapter skip, or whatever the button is mapped to), so continuing to
  //    hold no longer predicts a further turn. Without the bound, a chapter skip performed
  //    with the button still held would suppress the AA of the page it lands on and nothing
  //    would render it again.
  using B = MappedInputManager::Button;
  const bool navigationHeld = mappedInput.isPressed(B::PageForward) || mappedInput.isPressed(B::PageBack) ||
                              mappedInput.isPressed(B::Left) || mappedInput.isPressed(B::Right);
  return navigationHeld && mappedInput.getHeldTime() < ButtonEventManager::LONG_PRESS_MS;
}

void EpubReaderActivity::displayPreRenderedPage(const Page& page, const int orientedMarginTop,
                                                const int orientedMarginRight, const int orientedMarginBottom,
                                                const int orientedMarginLeft) {
  const int viewportHeight = std::max(0, renderer.getScreenHeight() - orientedMarginTop - orientedMarginBottom);
  const int contentTop = orientedMarginTop + getImageOnlyPageYOffset(page, viewportHeight);

#if DEBUG_BACKGROUND_WORK
  // This page is being served from the Background-A pre-render buffer (a hit) — set the
  // overlay glyph BEFORE renderStatusBar() draws it, so the status bar reflects that
  // background rendering produced this page.
  backgroundAGlyph_ = 'x';
#endif
  renderStatusBar();

  // Pre-rendered pages are text-only (image pages are excluded from pre-rendering), so
  // imagePageWithAA never applies here. The image-page follow-up half-refresh can still carry
  // over if the previous page had images; honour and clear it here so the pre-render path
  // doesn't skip it.
  const bool forceHalfRefreshThisPage = pendingHalfRefreshAfterImagePage && SETTINGS.halfRefreshAfterImagePage;
  pendingHalfRefreshAfterImagePage = false;
  if (secondaryBufferDegraded_) {
    ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh);
  } else if (forceHalfRefreshThisPage) {
    renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    pagesUntilFullRefresh = SETTINGS.getRefreshFrequency();
  } else {
    ReaderUtils::displayWithRefreshCycle(renderer, pagesUntilFullRefresh);
  }
  // Capture before the AA replay below overwrites the renderer's last-mode (see renderContents).
  lastPageRefreshMode_ = renderer.getLastRefreshMode();
  lastPageDisplayModeByte_ = renderer.getLastDisplayModeByte();

  // Same gate as renderContents(), and this is the path that matters most for it: a fast
  // forward burst is exactly what hits the pre-render cache, and the replay below costs a
  // glyph re-warm scan, two plane renders, the plane SPI writes and a gray flush — all on a
  // page the next turn is about to replace. It is inline and uncancellable on both devices,
  // so unlike renderContents() this gate applies to X3 too. The BW refresh above has already
  // completed, so checking here also catches a gesture that began during it. Skipping leaves
  // precisely the state the AA-disabled path leaves (no plane render means nothing for the
  // grayscale cleanup to undo), so no buffer or RED-RAM baseline is disturbed.
  const bool aaPreempted = aaPreemptedByNavigation();
  if (aaPreempted) {
    LOG_DBG("ERS", "AA replay skipped: page preempted by navigation");
  }
  if (!aaPreempted && !useSinglePassTextAntialiasing(page) && getEffectiveTextAntiAliasing() &&
      renderer.hasSecondaryBuffer() && !secondaryBufferDegraded_) {
    const int fontId = getEffectiveReaderFontId();
    // Re-warm the page's glyph BITMAPS before the AA replay. The pre-render pass warmed
    // them, but background work since may have dropped or re-wired the cache (B's
    // build slices reset the font accumulation to the metadata-only flash tables) —
    // and replaying against a metadata-only table dereferences a null bitmap base
    // (observed: Load access fault at glyph->dataOffset + heap corruption). When the
    // cache is still warm this is nearly free via the prewarm coverage fast-path.
    {
      auto* fcm = renderer.getFontCacheManager();
      auto scope = fcm->createPrewarmScope();
      page.renderTextOnly(renderer, fontId, orientedMarginLeft, contentTop);  // scan pass
      scope.endScanAndPrewarm();
    }
    renderer.setFastGrayscaleLut(BookTextOverrides::value(bookTextOverrides.fastAa, SETTINGS.fastAntiAliasing));
    // No waveform to hide behind on this path (displayBuffer() above already returned), so the
    // per-element abort translates directly into saved wall-clock on both devices.
    bool planeAborted = false;
    const auto gt = renderer.renderGrayscalePlanesSequential(
        [&](GfxRenderer::RenderMode) {
          planeAborted = !page.renderTextOnly(renderer, fontId, orientedMarginLeft, contentTop, /*abortable=*/true);
        },
        [&] { return planeAborted || aaPreemptedByNavigation(); });
    if (gt.aborted) {
      LOG_DBG("ERS", "AA replay aborted mid-pass: page preempted by navigation");
    }
    // timings not otherwise recorded for the pre-rendered path
  }
  checkHeapIntegrity("after_bufferdisplay_aa");
}

void EpubReaderActivity::restoreCurrentPageToBufferIfPreRendered() {
  if (!section || !epub) return;

  if (renderer.hasSecondaryBuffer() && !secondaryBufferDegraded_) {
    // The displayed buffer is authoritative, including the status bar. The write
    // buffer can contain an older frame even when no next-page pre-render ran.
    renderer.syncWriteBufferFromDisplayed();
  } else {
    // Background work can borrow/release the displayed buffer. Reconstruct the
    // current page before returning that buffer (which seeds it from write).
    // An active section has no final on-disk page table yet.
    const RenderLayout layout = computeRenderLayout();
    auto p = section->hasActiveBuild() ? section->loadPageFromActiveBuild(static_cast<uint16_t>(section->currentPage))
                                       : section->loadPageFromSectionFile();
    if (!p) return;
    renderPageContentOnly(*p, layout.marginTop, layout.marginRight, layout.marginBottom, layout.marginLeft);
    renderStatusBar();
  }
  preRenderedPage.ready = false;
  pendingPreRender = false;
  usePreRenderedBuffer = false;
}

void EpubReaderActivity::updateChapterPagination() const {
  if(!epub || !section || epub->isFb2Package() || !footnoteHistory.empty())return;
  const auto key=Section::buildParamsKey(makeSectionBuildParams());
  const int toc=section->getTocIndexForPage(section->currentPage);
  if(!chapterBounds_ || chapterBounds_->tocIndex!=toc || chapterParamsKey_!=key){
    chapterBounds_=epub->getLogicalTocChapter(toc);
    chapterParamsKey_=key;
    if(chapterBounds_){
      const auto& b=*chapterBounds_;
      chapterPages_.reset(b.startSpine,b.endSpine+(b.endAnchor.empty()?0:1));
    }else chapterPages_.reset(0,0);
  }
  if(chapterBounds_)recordChapterSection(currentSpineIndex,*section);
}
void EpubReaderActivity::recordChapterSection(int spine,const Section& value) const {
  if(chapterBounds_)reader_chapter::recordSection(chapterPages_,*chapterBounds_,spine,value);
}

void EpubReaderActivity::renderStatusBar() const {
  if (!footnoteHistory.empty()) {
    const auto layout = computeRenderLayout();
    char title[160];
    const char* label =
        footnoteHistory.size() == 1 && !originFootnotes_.empty() ? originFootnotes_[originFootnoteIndex_].number : "";
    snprintf(title, sizeof(title), "%s %s  %d/%d", tr(STR_FOOTNOTES), label, section ? section->currentPage + 1 : 0,
             section ? section->pageCount : 0);
    renderer.drawCenteredText(UI_10_FONT_ID, layout.marginTop - 30, title);
    const auto labels = mappedInput.mapLabels(tr(STR_BACK), tr(STR_MENU), tr(STR_NOTE_PREV_PAGE_SHORT),
                                              tr(STR_NOTE_NEXT_PAGE_SHORT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, /*equalWidths=*/true);
    return;
  }
  // Calculate progress in book. During an active section build pageCount only reflects pages
  // built so far, not the final chapter length, so show a byte-based estimate ("page X of ~Y")
  // instead of the misleading watermark. estimatedTotalPages() returns 0 while it's still too
  // early to project, which suppresses the fraction/progress (same as a plain pageCount of 0).
  const bool building = section->hasActiveBuild();
  const int currentPage = section->currentPage + 1;
  const int displayPageCount = building ? section->estimatedTotalPages() : section->pageCount;
  const float pageCount = static_cast<float>(displayPageCount);
  const float sectionChapterProg = (pageCount > 0) ? (static_cast<float>(currentPage) / pageCount) : 0;
  const float bookProgress = epub->calculateProgress(currentSpineIndex, sectionChapterProg) * 100;

  std::string title;

  if (automaticPageTurnActive) {
    title = tr(STR_AUTO_TURN_ENABLED) + std::to_string(60 * 1000 / pageTurnDuration);
  } else if (reader_status_bar::effective().statusBarTitle == CrossPointSettings::STATUS_BAR_TITLE::CHAPTER_TITLE) {
    const int tocIndex =
        section ? section->getTocIndexForPage(section->currentPage) : epub->getTocIndexForSpineIndex(currentSpineIndex);
    if (tocIndex == -1) {
      title = tr(STR_UNNAMED);
    } else {
      const auto tocItem = epub->getTocItem(tocIndex);
      title = tocItem.title;
    }
  } else if (reader_status_bar::effective().statusBarTitle == CrossPointSettings::STATUS_BAR_TITLE::BOOK_TITLE) {
    title = epub->getTitle();
  }

  std::string sectionHeading;
  if (reader_status_bar::effective().statusBarSectionTitle) {
    const int tocIndex = section->getTocIndexForPage(section->currentPage);
    if (sectionHeadingTocIndex != tocIndex) {
      sectionHeadingTocIndex = tocIndex;
      cachedSectionHeading = status_bar::sectionHeading(tocIndex, epub->getTocItemsCount(),
          [this](int index) { return epub->getTocItem(index); }, epub->getTitle());
    }
    sectionHeading = cachedSectionHeading;
  }

  const bool isStarred =
      section && bookmarkStore.has(static_cast<uint16_t>(currentSpineIndex),
                                   static_cast<uint16_t>(section->currentPage), annotationAnchor(), isFullNoteView());
  int chapterPage=currentPage,chapterTotal=displayPageCount;
  bool chapterApproximate=building;
  if(!epub->isFb2Package()){
    updateChapterPagination();
    if(chapterBounds_){
      const auto count=chapterPages_.display(currentSpineIndex,section->currentPage);
      chapterPage=count.page;chapterTotal=count.total;chapterApproximate=false;
    }
  }
  GUI.drawStatusBar(renderer, bookProgress, chapterPage, chapterTotal, title, 0, isStarred, {},
                    /*fillMargin=*/true, /*pageCountApproximate=*/chapterApproximate, epub->getTitle(), sectionHeading);

#if DEBUG_BACKGROUND_WORK
  renderBackgroundDebugOverlay();
#endif

  lastStatusBarPage = currentPage;
  lastStatusBarBattery = reader_status_bar::effective().statusBarBattery ? static_cast<int>(powerManager.getBatteryPercentage()) : -1;
  if (SETTINGS.useClock && reader_status_bar::effective().statusBarClock && HalClock::isSynced()) {
    const time_t now = HalClock::now();
    lastStatusBarClockMinute = now > 0 ? static_cast<int>(now / 60) : -1;
  } else {
    lastStatusBarClockMinute = -1;
  }
}

void EpubReaderActivity::renderBackgroundDebugOverlay() const {
#if DEBUG_BACKGROUND_WORK && DEBUG_BACKGROUND_OVERLAY
  // Background A state is latched per displayed page into backgroundAGlyph_ (see the
  // field comment), set just before renderStatusBar() draws it. The live scheduling
  // flags are cleared at the top of render() before this draws, so they always read
  // idle; latching at display time gives a glyph that is correct and visible:
  //   'x' hit  — this page was served from the Background-A pre-render buffer
  //   '-' miss — this page was rendered fresh (first page, heap-gated, or no pre-render)
  const char aGlyph = backgroundAGlyph_;

  // B is sampled from its state machine rather than the live percent alone: the overlay
  // only draws when a page renders, and B works precisely while the reader is idle — a
  // build usually finishes between two page turns, so a percent-only chip was almost
  // never visible (percent resets to -1 on completion). States:
  //   Bp      — probing whether the next section is already cached
  //   Bw      — waiting for the heap gates
  //   B<nn>%  — build in flight (percent of the chapter consumed)
  //   B+      — build complete, Section held for adoption on the next chapter cross
  //   B.      — settled with nothing held (already cached, refused, or failed)
  // Render task holds the render lock here and B mutates only under it, so the reads
  // are consistent.
  char bBuf[8];
  switch (backgroundBuildState_) {
    case BackgroundBuildState::Probe:
      snprintf(bBuf, sizeof(bBuf), "p");
      break;
    case BackgroundBuildState::WaitHeap:
      snprintf(bBuf, sizeof(bBuf), "w");
      break;
    case BackgroundBuildState::Building:
      snprintf(bBuf, sizeof(bBuf), "%d%%", backgroundBuildPercent_ >= 0 ? backgroundBuildPercent_ : 0);
      break;
    case BackgroundBuildState::Settled:
      snprintf(bBuf, sizeof(bBuf), "%s", backgroundSection_ ? "+" : ".");
      break;
  }

  // Build a compact "A<x|-> B<state>" string and draw it at the top-left of the content
  // area, over whatever the status bar drew. Intentionally crude — a diagnostic aid.
  char buf[24];
  snprintf(buf, sizeof(buf), "A%c B%s", aGlyph, bBuf);
  // Draw near the top-left corner; UI_10_FONT_ID is the small status font used elsewhere.
  renderer.drawText(UI_10_FONT_ID, 4, 2, buf, true, EpdFontFamily::BOLD);
#endif
}

bool EpubReaderActivity::shouldSkipPeriodicUpdate() const {
  if (!footnoteHistory.empty()) return true;  // Note chrome has no ticking clock/battery.
  if (lastStatusBarPage < 0) return false;    // no baseline yet — let the first render happen
  const int currentPage = section ? section->currentPage + 1 : -1;
  if (currentPage != lastStatusBarPage) return false;
  if (ReaderIdleRefreshPolicy::deferStatusUpdate(FREEINK_DEVICE_X4CLASSIC, lastStatusBarPage, currentPage)) return true;
  if (reader_status_bar::effective().statusBarBattery) {
    if (static_cast<int>(powerManager.getBatteryPercentage()) != lastStatusBarBattery) return false;
  }
  if (SETTINGS.useClock && reader_status_bar::effective().statusBarClock && HalClock::isSynced()) {
    const time_t now = HalClock::now();
    const int minute = now > 0 ? static_cast<int>(now / 60) : -1;
    if (minute != lastStatusBarClockMinute) return false;
  }
  return true;
}

void EpubReaderActivity::resetNoteRenderState() {
  // Note navigation uses the normal page-refresh cadence. Baseline ownership
  // is maintained by the display layer; do not flash on every note round-trip.
  currentPageFootnotes.clear();
  pendingPreRender = false;
  usePreRenderedBuffer = false;
  preRenderedPage.ready = false;
  pendingGrayscale_ = {};
  pendingProgressSave.pending.store(false, std::memory_order_release);
  resetBackgroundBuild();
  forceLoadLargeImages = false;
  pageHasPlaceholders = false;
}

void EpubReaderActivity::navigateToHref(const std::string& hrefStr, const bool savePosition) {
  RenderLock lock(*this);
  if (!epub || !section) return;
  const int target = epub->resolveHrefToSpineIndex(hrefStr, currentSpineIndex);
  if (target < 0 || (savePosition && footnoteHistory.full())) {
    GUI.drawPopup(renderer, target < 0 ? tr(STR_NOTE_LINK_UNAVAILABLE) : tr(STR_NOTE_HISTORY_FULL));
    requestUpdate();
    return;
  }
  std::string anchor;
  if (const auto hash = hrefStr.find('#'); hash != std::string::npos) {
    anchor = FsHelpers::decodeUriEscapes(hrefStr.substr(hash + 1));
  }
  if (savePosition) {
    SavedPosition position;
    position.spineIndex = currentSpineIndex;
    position.pageNumber = section->currentPage;
    position.pageCount = section->hasActiveBuild() ? 0 : section->pageCount;
    position.paragraph = section->getParagraphIndexForPage(section->currentPage);
    position.previewAnchor = pendingFootnotePreviewAnchor;
    position.noteAnchor = footnoteAnchor_;
    if (footnoteHistory.empty()) {
      // Commit the source before changing any state: sleep/reboot in a note resumes the book.
      saveProgress(currentSpineIndex, section->currentPage, position.pageCount);
      originFootnotes_ = currentPageFootnotes;
      for (int i = 0; i < static_cast<int>(originFootnotes_.size()); ++i) {
        if (hrefStr == originFootnotes_[i].href) originFootnoteIndex_ = i;
      }
    }
    footnoteHistory.push(std::move(position));
  }
  resetNoteRenderState();
  footnoteAnchor_ = anchor;
  pendingFootnotePreviewAnchor = savePosition ? anchor : std::string{};
  activeFootnotePreview = false;
  navTarget = anchor.empty() ? NavigationTarget::makePage(0) : NavigationTarget::makeAnchor(std::move(anchor));
  currentSpineIndex = target;
  section.reset();
  requestUpdate();
}

void EpubReaderActivity::openFootnotes() {
  if (!epub || currentPageFootnotes.empty()) return;
  if (currentPageFootnotes.size() == 1) {
    navigateToHref(currentPageFootnotes.front().href, true);
    return;
  }
  std::vector<std::string> previews(currentPageFootnotes.size());
  FootnotePreviews::Lookup lookup;
  if (lookup.open(epub->getCachePath(), epub.get(), currentSpineIndex)) {
    // This is only the selection-list excerpt. Full inline notes are streamed by
    // the section parser; never load every long note into this menu's RAM vector.
    for (size_t i = 0; i < currentPageFootnotes.size(); ++i) lookup.preview(currentPageFootnotes[i].href, previews[i]);
  }
  startActivityForResult(std::make_unique<EpubReaderFootnotesActivity>(renderer, mappedInput, currentPageFootnotes,
                                                                       std::move(previews), rememberedFootnoteIndex()),
                         [this](const ActivityResult& result) {
                           rememberFootnoteIndex(result);
                           if (!result.isCancelled) navigateToHref(std::get<FootnoteResult>(result.data).href, true);
                         });
}

void EpubReaderActivity::openFullFootnote() {
  RenderLock lock(*this);
  if (footnoteHistory.empty()) return;
  resetNoteRenderState();
  pendingFootnotePreviewAnchor.clear();
  activeFootnotePreview = false;
  navTarget = footnoteAnchor_.empty() ? NavigationTarget::makePage(0) : NavigationTarget::makeAnchor(footnoteAnchor_);
  section.reset();
  requestUpdate();
}

void EpubReaderActivity::switchFootnote(int delta) {
  RenderLock lock(*this);
  if (footnoteHistory.empty() || originFootnotes_.empty()) return;
  const int index = std::clamp(originFootnoteIndex_ + delta, 0, static_cast<int>(originFootnotes_.size()) - 1);
  if (index == originFootnoteIndex_ && footnoteHistory.size() == 1) return;
  const std::string href = originFootnotes_[index].href;
  const int target = epub->resolveHrefToSpineIndex(href, footnoteHistory.root().spineIndex);
  if (target < 0) {
    GUI.drawPopup(renderer, tr(STR_NOTE_LINK_UNAVAILABLE));
    requestUpdate();
    return;
  }
  footnoteHistory.keepRoot();
  originFootnoteIndex_ = index;
  resetNoteRenderState();
  const auto hash = href.find('#');
  footnoteAnchor_ = hash == std::string::npos ? "" : FsHelpers::decodeUriEscapes(href.substr(hash + 1));
  pendingFootnotePreviewAnchor = footnoteAnchor_;
  activeFootnotePreview = false;
  currentSpineIndex = target;
  navTarget = footnoteAnchor_.empty() ? NavigationTarget::makePage(0) : NavigationTarget::makeAnchor(footnoteAnchor_);
  section.reset();
  requestUpdate();
}

const std::string& EpubReaderActivity::annotationAnchor() const {
  return isFullNoteView() ? footnoteAnchor_ : pendingFootnotePreviewAnchor;
}

void EpubReaderActivity::openAnnotation(const int spine, const int page, const int pageCount, const std::string& anchor,
                                        const bool fullNote, const std::string& textAnchor) {
  RenderLock lock(*this);
  if (!epub || spine < 0 || spine >= epub->getSpineItemsCount()) return;
  const bool note = fullNote || !anchor.empty();
  if (note && footnoteHistory.empty()) {
    SavedPosition source;
    source.spineIndex = currentSpineIndex;
    source.pageNumber = section ? section->currentPage : navTarget.page;
    source.pageCount = section ? section->pageCount : navTarget.cachedPageCount;
    if (section) {
      source.paragraph = section->getParagraphIndexForPage(section->currentPage);
      saveProgress(currentSpineIndex, source.pageNumber, source.pageCount);
    }
    footnoteHistory.push(std::move(source));
  } else if (note) {
    footnoteHistory.keepRoot();
  } else {
    while (!footnoteHistory.empty()) footnoteHistory.pop();
  }
  resetNoteRenderState();
  originFootnotes_.clear();
  originFootnoteIndex_ = 0;
  pendingFootnotePreviewAnchor = fullNote ? std::string{} : anchor;
  footnoteAnchor_ = anchor;
  activeFootnotePreview = false;
  currentSpineIndex = spine;
  navTarget = NavigationTarget::makeTextAnchor(textAnchor, page);
  navTarget.cachedPageCount = pageCount;
  navTarget.cachedSpineIdx = spine;
  section.reset();
  requestUpdate();
}

void EpubReaderActivity::remapBookmarksForSection() {
  if (!section || section->hasActiveBuild()) return;
  // Bound the stack use even when a book has hundreds of bookmarks.
  std::array<TextAnchorMatch, 32> matches;
  size_t count = 0;
  const auto remapBatch = [&]() {
    findTextAnchorPages(*section, {matches.data(), count});
    for (size_t i = 0; i < count; ++i) {
      if (matches[i].page) bookmarkStore.remapPage(matches[i].bookmarkIndex, *matches[i].page);
    }
    count = 0;
  };

  const auto& bookmarks = bookmarkStore.getAll();
  const auto& preview = annotationAnchor();
  const bool fullNote = isFullNoteView();
  for (size_t index = 0; index < bookmarks.size(); ++index) {
    const auto& bookmark = bookmarks[index];
    if (bookmark.spineIndex != currentSpineIndex || bookmark.previewAnchor != preview ||
        bookmark.fullNote != fullNote || bookmark.textAnchor.empty() ||
        bookmark.textAnchor.size() > BookmarkStore::MAX_TEXT_ANCHOR_LENGTH) {
      continue;
    }
    matches[count++] = {bookmark.textAnchor, bookmark.pageNumber, index};
    if (count == matches.size()) remapBatch();
  }
  if (count) remapBatch();
}

void EpubReaderActivity::toggleCurrentBookmark() {
  RenderLock lock(*this);
  if (!footnoteHistory.empty() || !epub || !section || section->hasActiveBuild() || section->currentPage < 0 ||
      section->currentPage >= section->pageCount)
    return;
  bookmarkStore.toggle(static_cast<uint16_t>(currentSpineIndex), static_cast<uint16_t>(section->currentPage),
                       annotationAnchor(), isFullNoteView(),
                       capturePageTextAnchor(*section, section->currentPage));
  if (bookmarkStore.save()) {
    GLOBAL_BOOKMARKS.syncFromStore(bookmarkStore, sourceBookPath(*epub), epub->getCachePath(), epub->getTitle(), false);
  } else {
    GUI.drawPopup(renderer, tr(STR_ERROR_GENERAL_FAILURE));
    delay(900);
  }
  requestUpdate();
}

void EpubReaderActivity::runFootnoteAction(const uint8_t action) {
  switch (action) {
    case FootnoteMenuActivity::HIGHLIGHT:
      openClipStylePicker();
      break;
    case FootnoteMenuActivity::DICTIONARY:
      startClipSelection(ClippingHighlightStyle::Marker, true);
      break;
    default:
      break;
  }
}

void EpubReaderActivity::openFootnoteMenu() {
  startActivityForResult(
      std::make_unique<FootnoteMenuActivity>(renderer, mappedInput, activeFootnotePreview,
                                             !currentPageFootnotes.empty(), originFootnotes_.size() > 1),
      [this](const ActivityResult& result) {
        if (result.isCancelled || !std::holds_alternative<MenuResult>(result.data)) return;
        switch (std::get<MenuResult>(result.data).action) {
          case FootnoteMenuActivity::HIGHLIGHT:
            runFootnoteAction(FootnoteMenuActivity::HIGHLIGHT);
            break;
          case FootnoteMenuActivity::DICTIONARY:
            runFootnoteAction(FootnoteMenuActivity::DICTIONARY);
            break;
          case FootnoteMenuActivity::SELECT_DICTIONARY:
            openDictionarySelection();
            break;
          case FootnoteMenuActivity::FULL_TEXT:
            openFullFootnote();
            break;
          case FootnoteMenuActivity::LINKS:
            openFootnotes();
            break;
          case FootnoteMenuActivity::PREVIOUS_NOTE:
            switchFootnote(-1);
            break;
          case FootnoteMenuActivity::NEXT_NOTE:
            switchFootnote(1);
            break;
          case FootnoteMenuActivity::RETURN_TO_BOOK:
            footnoteHistory.keepRoot();
            restoreSavedPosition();
            break;
        }
      });
}

int EpubReaderActivity::rememberedFootnoteIndex() {
  const int page = section ? section->currentPage : -1;
  if (footnoteListSpine_ != currentSpineIndex || footnoteListPage_ != page) {
    footnoteListSpine_ = currentSpineIndex;
    footnoteListPage_ = page;
    footnoteListSelectedIndex_ = 0;
  }
  if (currentPageFootnotes.empty()) return 0;
  footnoteListSelectedIndex_ =
      std::clamp(footnoteListSelectedIndex_, 0, static_cast<int>(currentPageFootnotes.size()) - 1);
  return footnoteListSelectedIndex_;
}

void EpubReaderActivity::rememberFootnoteIndex(const ActivityResult& result) {
  if (const auto* footnote = std::get_if<FootnoteResult>(&result.data)) {
    footnoteListSelectedIndex_ = footnote->selectedIndex;
  }
}

void EpubReaderActivity::restoreNotePosition(SavedPosition pos) {
  // Caller holds RenderLock (also used by the build-failure path on the render task).
  resetNoteRenderState();
  currentSpineIndex = pos.spineIndex;
  pendingFootnotePreviewAnchor = std::move(pos.previewAnchor);
  footnoteAnchor_ = std::move(pos.noteAnchor);
  activeFootnotePreview = false;
  navTarget = NavigationTarget::makePage(pos.pageNumber);
  navTarget.cachedPageCount = pos.pageCount;
  navTarget.cachedSpineIdx = pos.spineIndex;
  lastPageTurnTime = millis();
  section.reset();
  if (footnoteHistory.empty()) {
    footnoteListSpine_ = pos.spineIndex;
    footnoteListPage_ = pos.pageNumber;
    footnoteListSelectedIndex_ = originFootnoteIndex_;
    std::vector<FootnoteEntry>().swap(originFootnotes_);
  }
}

void EpubReaderActivity::restoreSavedPosition() {
  RenderLock lock(*this);
  if (auto position = footnoteHistory.pop()) {
    restoreNotePosition(std::move(*position));
    requestUpdate();
  }
}

bool EpubReaderActivity::drawCurrentPageToBuffer(const std::string& filePath, GfxRenderer& renderer) {
  // Resolve per-book overrides FIRST: every layout input below must be the EFFECTIVE value
  // (global setting resolved against the book override), mirroring the reader's
  // getEffective*() helpers. Passing raw SETTINGS values here diverges the section property
  // hash from the reader's whenever an override is set, and this path then silently rebuilds
  // a duplicate section variant during sleep preparation.
  const RecentBook currentBook = RECENT_BOOKS.getBookByPath(filePath);
  const bool effectiveEmbeddedStyle =
      currentBook.embeddedStyleOverride >= 0 ? currentBook.embeddedStyleOverride != 0 : SETTINGS.embeddedStyle != 0;
  const bool effectiveHyphenation =
      currentBook.hyphenationOverride >= 0 ? currentBook.hyphenationOverride != 0 : SETTINGS.hyphenationEnabled != 0;
  const bool effectiveFontSizeNormalization = currentBook.fontSizeNormalizationOverride >= 0
                                                  ? currentBook.fontSizeNormalizationOverride != 0
                                                  : SETTINGS.fontSizeNormalization != 0;
  const bool effectiveBionicReading =
      currentBook.bionicReadingOverride >= 0 ? currentBook.bionicReadingOverride != 0 : SETTINGS.bionicReading != 0;
  const bool effectiveInlineFootnotePreviews = currentBook.inlineFootnotePreviewsOverride >= 0
                                                   ? currentBook.inlineFootnotePreviewsOverride != 0
                                                   : SETTINGS.inlineFootnotePreviews != 0;
  const uint8_t effectiveParagraphAlignment = currentBook.paragraphAlignmentOverride >= 0
                                                  ? static_cast<uint8_t>(currentBook.paragraphAlignmentOverride)
                                                  : SETTINGS.paragraphAlignment;
  const uint8_t effectiveImageRendering = currentBook.imageRenderingOverride >= 0
                                              ? static_cast<uint8_t>(currentBook.imageRenderingOverride)
                                              : SETTINGS.imageRendering;

  auto epub = std::make_shared<Epub>(filePath, "/.crosspoint");
  // Load CSS when embeddedStyle is effectively enabled, as createSectionFile may need it to
  // rebuild the cache.
  if (!epub->load(true, !effectiveEmbeddedStyle)) {
    LOG_DBG("SLP", "EPUB: failed to load %s", filePath.c_str());
    return false;
  }

  epub->setupCacheDir();

  // Load saved spine index and page number
  int spineIndex = 0, pageNumber = 0;
  FsFile f;
  if (Storage.openFileForRead("SLP", epub->getCachePath() + "/progress.bin", f)) {
    uint8_t data[6];
    if (f.read(data, 6) >= 4) {
      spineIndex = (int)((uint32_t)data[0] | ((uint32_t)data[1] << 8));
      pageNumber = (int)((uint32_t)data[2] | ((uint32_t)data[3] << 8));
    }
    f.close();
  }
  if (spineIndex < 0 || spineIndex >= epub->getSpineItemsCount()) spineIndex = 0;

  // Apply the reader orientation so margins match what the reader would produce
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);

  // Use the same per-book margins as the reader when loading a sleep overlay.
  const auto& text = currentBook.textOverrides;
  const int side = BookTextOverrides::value(text.sideMargin, SETTINGS.screenMargin);
  const int top = BookTextOverrides::value(text.topMargin, SETTINGS.screenMarginTop);
  const int bottom = BookTextOverrides::value(text.bottomMargin, SETTINGS.screenMarginBottom);
  int marginTop, marginRight, marginBottom, marginLeft;
  renderer.getOrientedViewableTRBL(&marginTop, &marginRight, &marginBottom, &marginLeft);
  marginTop += BookTextOverrides::verticalPadding(top, side, UITheme::getStatusBarTopHeight());
  marginLeft += side;
  marginRight += side;
  marginBottom += BookTextOverrides::verticalPadding(bottom, side, UITheme::getStatusBarBottomHeight());

  const uint16_t viewportWidth = renderer.getScreenWidth() - marginLeft - marginRight;
  const uint16_t viewportHeight = renderer.getScreenHeight() - marginTop - marginBottom;

  // Load or rebuild the section cache. Rebuilding is needed when the cache is missing or stale
  // (e.g. after a firmware update). A no-op popup callback avoids any UI during sleep preparation.
  const bool hasLocalSdOverride = !currentBook.sdFontFamilyOverride.empty();
  const uint8_t effectiveFontFamily =
      currentBook.fontFamilyOverride >= 0 ? static_cast<uint8_t>(currentBook.fontFamilyOverride) : SETTINGS.fontFamily;
  const uint8_t effectiveFontSize =
      currentBook.fontPointSizeOverride
          ? reader_font_size::nearestNamedSize(currentBook.fontPointSizeOverride)
          : (currentBook.fontSizeOverride >= 0 ? static_cast<uint8_t>(currentBook.fontSizeOverride)
                                               : SETTINGS.fontSize);
  const uint8_t effectivePointSize = currentBook.fontPointSizeOverride
                                         ? currentBook.fontPointSizeOverride
                                         : (currentBook.fontSizeOverride >= 0 ? 0 : SETTINGS.readerFontPointSize);
  int effectiveFontId = 0;
  if (hasLocalSdOverride && currentBook.fontFamilyOverride < 0) {
    effectiveFontId =
        resolveSdCardFontId(currentBook.sdFontFamilyOverride.c_str(), effectiveFontSize, effectivePointSize);
  }
  if (effectiveFontId == 0 && currentBook.fontFamilyOverride >= 0) {
    effectiveFontId = CrossPointSettings::getBuiltinReaderFontId(effectiveFontFamily, effectiveFontSize);
  }
  if (effectiveFontId == 0 && SETTINGS.sdFontFamilyName[0] != '\0') {
    effectiveFontId = resolveSdCardFontId(SETTINGS.sdFontFamilyName, effectiveFontSize, effectivePointSize);
  }
  if (effectiveFontId == 0) {
    effectiveFontId = CrossPointSettings::getBuiltinReaderFontId(SETTINGS.fontFamily, effectiveFontSize);
  }
  if (effectiveFontId == 0) {
    effectiveFontId = SETTINGS.getReaderFontId();
  }
  const float effectiveLineCompression =
      currentBook.lineHeightPercentOverride >= CrossPointSettings::MIN_LINE_HEIGHT_PERCENT &&
              currentBook.lineHeightPercentOverride <= CrossPointSettings::MAX_LINE_HEIGHT_PERCENT
          ? static_cast<float>(currentBook.lineHeightPercentOverride) / 100.0f
          : SETTINGS.getReaderLineCompression();
  auto section = std::make_unique<Section>(epub, spineIndex, renderer);
  Section::BuildParams p;
  p.fontId = effectiveFontId;
  p.lineCompression = effectiveLineCompression;
  p.extraParagraphSpacing = BookTextOverrides::value(currentBook.textOverrides.paragraphSpacing, SETTINGS.extraParagraphSpacing);
  p.paragraphAlignment = effectiveParagraphAlignment;
  p.viewportWidth = viewportWidth;
  p.viewportHeight = viewportHeight;
  p.hyphenationEnabled = effectiveHyphenation;
  p.fontSizeNormalization = effectiveFontSizeNormalization;
  p.embeddedStyle = effectiveEmbeddedStyle;
  p.bionicReadingEnabled = effectiveBionicReading;
  p.inlineFootnotePreviews = effectiveInlineFootnotePreviews;
  p.imageRendering = effectiveImageRendering;
  p.fontSizeLadder = buildReaderFontSizeLadder(effectiveFontId);
  if (!section->loadSectionFile(p)) {
    LOG_DBG("SLP", "EPUB: section cache not found for spine %d, rebuilding", spineIndex);
    if (!section->createSectionFile(p, nullptr, /*skipEviction=*/false)) {
      LOG_ERR("SLP", "EPUB: failed to rebuild section cache for spine %d", spineIndex);
      return false;
    }
  }

  if (pageNumber < 0 || pageNumber >= section->pageCount) pageNumber = 0;
  section->currentPage = pageNumber;

  // During an active build the on-disk LUT is not yet written; load from the in-memory LUT.
  auto page = section->hasActiveBuild() ? section->loadPageFromActiveBuild(static_cast<uint16_t>(pageNumber))
                                        : section->loadPageFromSectionFile();
  if (!page) {
    LOG_DBG("SLP", "EPUB: failed to load page %d", pageNumber);
    return false;
  }

  const int imageOnlyOffset = getImageOnlyPageYOffset(*page, viewportHeight);
  const int renderMarginTop = marginTop + imageOnlyOffset;
  renderer.clearScreen();
  page->render(renderer, effectiveFontId, marginLeft, renderMarginTop);
  // No displayBuffer call — caller (SleepActivity) handles that after compositing the overlay
  return true;
}

void EpubReaderActivity::openQuickOverrides() {
  ReaderUtils::requestReaderTransitionRefresh(renderer);
  startActivityForResult(
      std::make_unique<QuickOverridesActivity>(
          renderer, mappedInput, bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
          bookSdFontFamilyOverride, bookFontSizeOverride, bookBionicReadingOverride, bookGuideDotsOverride,
          bookParagraphAlignmentOverride, bookTextAntiAliasingOverride, bookHyphenationOverride,
          bookFontSizeNormalizationOverride, bookInlineFootnotePreviewsOverride, bookFontPointSizeOverride,
          bookLineHeightPercentOverride),
      [this](const ActivityResult& result) {
        const auto& menu = std::get<MenuResult>(result.data);
        applyBookReaderOverrides(
            menu.embeddedStyleOverride, menu.imageRenderingOverride, menu.fontFamilyOverride, menu.sdFontFamilyOverride,
            menu.fontSizeOverride, static_cast<int8_t>(menu.bionicReadingOverride), menu.paragraphAlignmentOverride,
            menu.textAntiAliasingOverride, menu.hyphenationOverride, menu.fontSizeNormalizationOverride,
            menu.guideDotsOverride, menu.inlineFootnotePreviewsOverride, menu.lineHeightPercentOverride,
            menu.fontPointSizeOverride);
      });
}

void EpubReaderActivity::openClipStylePicker() {
  std::vector<SettingInfo> choices;
  choices.reserve(3);
  choices.push_back(SettingInfo::Action(StrId::STR_HIGHLIGHT_MARKER, SettingAction::None));
  choices.push_back(SettingInfo::Action(StrId::STR_HIGHLIGHT_UNDERLINE, SettingAction::None));
  choices.push_back(SettingInfo::Action(StrId::STR_HIGHLIGHT_BLACK_MARKER, SettingAction::None));

  startActivityForResult(std::make_unique<SettingsSubmenuActivity>(renderer, mappedInput, StrId::STR_CREATE_CLIPPING,
                                                                   std::move(choices), nullptr, false),
                         [this](const ActivityResult& result) {
                           const auto* menu = std::get_if<MenuResult>(&result.data);
                           if (!menu || menu->nameId < 0) {
                             requestUpdate();
                             return;
                           }
                           switch (static_cast<StrId>(menu->nameId)) {
                             case StrId::STR_HIGHLIGHT_MARKER:
                               startClipSelection(ClippingHighlightStyle::Marker);
                               break;
                             case StrId::STR_HIGHLIGHT_UNDERLINE:
                               startClipSelection(ClippingHighlightStyle::Underline);
                               break;
                             case StrId::STR_HIGHLIGHT_BLACK_MARKER:
                               startClipSelection(ClippingHighlightStyle::BlackMarker);
                               break;
                             default:
                               requestUpdate();
                               break;
                           }
                         });
}

void EpubReaderActivity::openDictionarySelection() {
  startActivityForResult(std::make_unique<DictionarySelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult&) {
                           SETTINGS.saveToFile();
                           requestUpdate();
                         });
}

void EpubReaderActivity::startClipSelection(const ClippingHighlightStyle highlightStyle, const bool dictionaryLookup) {
  if (!section || !epub || section->pageCount == 0 || section->hasActiveBuild()) {
    requestUpdate();
    return;
  }

  // Background-B may currently be building inside the lent secondary framebuffer.
  // A child activity does not run this reader's recoverSecondaryBufferIfNeeded(), so
  // return the block before entering the dictionary flow instead of leaving ~48-52 KB
  // unavailable for DictZip's 32 KB inflate ring.
  if (dictionaryLookup) endBackgroundBorrow();

  std::vector<WordRef> words;
  const RenderLayout layout = computeRenderLayout();
  const int readerFontId = getEffectiveReaderFontId();
  const int startPage = section->currentPage;
  std::string chapterTitle;
  constexpr size_t MAX_SELECTABLE_WORDS_PER_PAGE = 160;
  constexpr size_t MIN_SELECTION_HEAP_RESERVE = 12 * 1024;
  constexpr size_t TWO_PAGE_HEAP_RESERVE = 20 * 1024;
  auto selectionFits = [](const size_t wordCapacity, const size_t heapReserve) {
    const size_t wordVectorBytes = sizeof(WordRef) * wordCapacity;
    return esp_get_free_heap_size() >= wordVectorBytes + heapReserve &&
           heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT) >= wordVectorBytes;
  };

  // Prefer the original two-page selection range, but do not reject a perfectly
  // usable current-page selection merely because the heap cannot hold both pages.
  // Opening the style picker can leave the small ESP heap more fragmented even
  // after the picker itself has been destroyed.
  int selectablePageCount = dictionaryLookup ? 1 : 2;
  size_t maxSelectableWords = MAX_SELECTABLE_WORDS_PER_PAGE * selectablePageCount;
  if (!selectionFits(maxSelectableWords, TWO_PAGE_HEAP_RESERVE)) {
    selectablePageCount = 1;
    maxSelectableWords = MAX_SELECTABLE_WORDS_PER_PAGE;
  }

  // As a last resort temporarily lend the secondary framebuffer's ~48-52 KB to
  // the selector. The reader restores it on the first render after the selector
  // closes, through recoverSecondaryBufferIfNeeded().
  if (!selectionFits(maxSelectableWords, MIN_SELECTION_HEAP_RESERVE) && renderer.hasSecondaryBuffer() &&
      renderer.releaseSecondaryBuffer()) {
    secondaryBufferDegraded_ = true;
    renderer.setSingleBufferFastDiff(true);
    LOG_INF("CLIP", "Released secondary buffer for text selection");
  }

  if (!selectionFits(maxSelectableWords, MIN_SELECTION_HEAP_RESERVE)) {
    const size_t wordVectorBytes = sizeof(WordRef) * maxSelectableWords;
    LOG_ERR("CLIP", "Not enough heap for selection: need=%u free=%u contig=%u", static_cast<unsigned>(wordVectorBytes),
            static_cast<unsigned>(esp_get_free_heap_size()),
            static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
    GUI.drawPopup(renderer, tr(STR_MEMORY_ERROR));
    delay(900);
    requestUpdate();
    return;
  }

  {
    RenderLock lock(*this);
    const int viewportHeight = std::max(0, renderer.getScreenHeight() - layout.marginTop - layout.marginBottom);
    words.reserve(maxSelectableWords);

    for (int relativePage = 0; relativePage < selectablePageCount && startPage + relativePage < section->pageCount;
         ++relativePage) {
      section->currentPage = startPage + relativePage;
      auto page = section->loadPageFromSectionFile();
      if (!page) {
        if (relativePage == 0) {
          section->currentPage = startPage;
          requestUpdate();
          return;
        }
        break;
      }

      const int contentTop = layout.marginTop + getImageOnlyPageYOffset(*page, viewportHeight);
      const size_t pageWordLimit = words.size() + MAX_SELECTABLE_WORDS_PER_PAGE;
      uint16_t pageWordIndex = 0;
      bool previousLineContinues = false;
      bool previousInsertedHyphen = false;

      for (const auto& element : page->elements) {
        if (element->getTag() != TAG_PageLine) continue;
        const auto& line = static_cast<const PageLine&>(*element);
        if (!line.getBlock()) continue;
        const TextBlock& block = *line.getBlock();
        const RenderStyle& renderStyle = block.getRenderStyle();
        const int effectiveFontId = renderStyle.headingFontId != 0 ? renderStyle.headingFontId : readerFontId;
        const float blockScale = renderStyle.fontSizeMultiplier;
        const float maxScale = blockScale * (block.maxSizePct() / 100.0f);
        const int lineAscender = maxScale == 1.0f ? renderer.getFontAscenderSize(effectiveFontId)
                                                  : renderer.getFontAscenderSizeScaled(effectiveFontId, maxScale);

        for (uint16_t i = 0; i < block.wordCount() && words.size() < pageWordLimit; ++i) {
          const char* text = block.wordText(i);
          bool visible = false;
          for (const char* p = text; *p; ++p) {
            if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
              visible = true;
              break;
            }
          }
          if (!visible) continue;

          const float scale = blockScale * (block.wordSizePct(i) / 100.0f);
          const auto style = block.wordStyle(i);
          const int ascender = scale == 1.0f ? renderer.getFontAscenderSize(effectiveFontId)
                                             : renderer.getFontAscenderSizeScaled(effectiveFontId, scale);
          int wordY = contentTop + line.yPos + lineAscender - ascender;
          if ((style & EpdFontFamily::SUP) != 0) {
            wordY -= renderer.getFontAscenderSize(effectiveFontId) * 2 / 5;
          } else if ((style & EpdFontFamily::SUB) != 0) {
            wordY += renderer.getFontAscenderSize(effectiveFontId) / 4;
          }
          int wordWidth = scale == 1.0f ? renderer.getTextWidth(effectiveFontId, text, style)
                                        : renderer.getTextWidthScaled(effectiveFontId, text, style, scale);
          if (i + 1 < block.wordCount() && block.wordXpos(i + 1) > block.wordXpos(i)) {
            wordWidth = std::min(wordWidth, static_cast<int>(block.wordXpos(i + 1) - block.wordXpos(i)));
          }
          if (wordWidth <= 0) continue;

          WordRef word;
          word.x = layout.marginLeft + line.xPos + block.wordXpos(i);
          word.y = wordY;
          word.w = wordWidth;
          word.h = std::max(renderer.getLineHeight(effectiveFontId), ascender + 4);
          word.pageIndex = relativePage;
          word.effectiveFontId = effectiveFontId;
          word.scale = scale;
          word.pageWordIndex = pageWordIndex++;
          word.text = text;
          word.style = style;
          if (!words.empty() && words.back().pageIndex == relativePage && word.y != words.back().y) {
            word.joinsPreviousWord = i == 0 && previousLineContinues;
            word.removesPreviousHyphen = word.joinsPreviousWord && previousInsertedHyphen;
            const int indentThreshold = renderer.getLineHeight(readerFontId) / 2;
            word.paragraphStart = word.x > words.back().x + indentThreshold;
          }
          words.push_back(std::move(word));
        }
        previousLineContinues = block.continuesOnNextLine();
        previousInsertedHyphen = block.endsWithInsertedHyphen();
      }
    }
    section->currentPage = startPage;

    const int tocIndex = epub->getTocIndexForSpineIndex(currentSpineIndex);
    if (tocIndex >= 0) chapterTitle = epub->getTocItem(tocIndex).title;
  }

  if (words.empty()) {
    GUI.drawPopup(renderer, tr(STR_NO_SELECTABLE_TEXT));
    delay(900);
    requestUpdate();
    return;
  }

  startActivityForResult(
      std::make_unique<ClipSelectionActivity>(renderer, mappedInput, std::move(words), readerFontId, *section,
                                              startPage, layout.marginTop, layout.marginLeft, dictionaryLookup),
      [this, chapterTitle = std::move(chapterTitle), highlightStyle, dictionaryLookup](const ActivityResult& result) {
        if (!result.isCancelled) {
          const auto& clip = std::get<ClippingResult>(result.data);
          if (dictionaryLookup) {
            // StarDict articles are extracted before they are copied into the definition
            // string.  Temporarily release the secondary display buffer so the extractor
            // and large articles both get a contiguous allocation.  The reader owns the
            // degraded flag and restores the buffer on its first render after this child
            // activity closes.
            if (renderer.hasSecondaryBuffer() && renderer.releaseSecondaryBuffer()) {
              secondaryBufferDegraded_ = true;
              renderer.setSingleBufferFastDiff(true);
              LOG_INF(
                  "DICT", "Released secondary buffer for lookup: free=%lu contig=%lu",
                  static_cast<unsigned long>(esp_get_free_heap_size()),
                  static_cast<unsigned long>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_DEFAULT)));
            }
            startActivityForResult(std::make_unique<DictionaryDefinitionActivity>(renderer, mappedInput, clip.text),
                                   [this](const ActivityResult&) { requestUpdate(); });
            return;
          }
          const auto addResult = clippingStore.addClipping(
              static_cast<uint16_t>(currentSpineIndex), clip.sectionPage, clip.endSectionPage, clip.sectionPageCount,
              clip.startPageWordIndex, clip.endPageWordIndex, clip.wordCount, chapterTitle.c_str(), clip.paragraphIndex,
              clip.text, highlightStyle, annotationAnchor(), isFullNoteView());
          const bool exported = addResult == ClippingStore::AddResult::Added &&
                                ClippingsManager::appendKindleExport(epub->getTitle(), epub->getAuthor(), chapterTitle,
                                                                     static_cast<int>(clip.sectionPage) + 1, clip.text);
          GUI.drawPopup(renderer, addResult == ClippingStore::AddResult::LimitReached
                                      ? tr(STR_CLIPPING_LIMIT_REACHED)
                                      : (addResult == ClippingStore::AddResult::Added
                                             ? (exported ? tr(STR_CLIPPING_SAVED) : tr(STR_CLIPPING_EXPORT_FAILED))
                                             : tr(STR_CLIPPING_FAILED)));
          delay(900);
        }
        requestUpdate();
      });
}

void EpubReaderActivity::drawClippingHighlights(const Page& page, const int fontId, const int contentTop,
                                                const int marginLeft) const {
  if (!section || clippingStore.empty() || section->pageCount == 0 || section->currentPage < 0) return;
  const uint16_t currentPage = static_cast<uint16_t>(section->currentPage);
  const uint16_t currentPageCount = static_cast<uint16_t>(section->pageCount);
  uint16_t pageWordIndex = 0;
  const auto highlightState = [&](const uint16_t wordIndex, uint8_t& current, uint8_t& next) {
    current = 0;
    next = 0;
    for (const Clipping& clipping : clippingStore.getAll()) {
      if (clipping.previewAnchor != annotationAnchor() || clipping.fullNote != isFullNoteView() ||
          clipping.spineIndex != static_cast<uint16_t>(currentSpineIndex) || clipping.pageCount != currentPageCount ||
          currentPage < clipping.startPage || currentPage > clipping.endPage) {
        continue;
      }
      const uint16_t first = currentPage == clipping.startPage ? clipping.startWordIndex : 0;
      const uint16_t last = currentPage == clipping.endPage ? clipping.endWordIndex : UINT16_MAX;
      const uint8_t styleBit = static_cast<uint8_t>(1U << static_cast<uint8_t>(clipping.highlightStyle));
      if (wordIndex >= first && wordIndex <= last) current |= styleBit;
      if (wordIndex != UINT16_MAX && static_cast<uint16_t>(wordIndex + 1) >= first &&
          static_cast<uint16_t>(wordIndex + 1) <= last) {
        next |= styleBit;
      }
    }
  };

  for (const auto& element : page.elements) {
    if (element->getTag() != TAG_PageLine) continue;
    const auto& line = static_cast<const PageLine&>(*element);
    if (!line.getBlock()) continue;
    const TextBlock& block = *line.getBlock();
    const RenderStyle& renderStyle = block.getRenderStyle();
    const int effectiveFontId = renderStyle.headingFontId != 0 ? renderStyle.headingFontId : fontId;
    const float blockScale = renderStyle.fontSizeMultiplier;
    const float maxScale = blockScale * (block.maxSizePct() / 100.0f);
    const int lineAscender = maxScale == 1.0f ? renderer.getFontAscenderSize(effectiveFontId)
                                              : renderer.getFontAscenderSizeScaled(effectiveFontId, maxScale);

    for (uint16_t i = 0; i < block.wordCount(); ++i) {
      const char* text = block.wordText(i);
      bool visible = false;
      for (const char* p = text; *p; ++p) {
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
          visible = true;
          break;
        }
      }
      if (!visible) continue;

      uint8_t highlighted;
      uint8_t nextHighlighted;
      highlightState(pageWordIndex, highlighted, nextHighlighted);
      if (highlighted) {
        const auto style = block.wordStyle(i);
        const float scale = blockScale * (block.wordSizePct(i) / 100.0f);
        const int ascender = scale == 1.0f ? renderer.getFontAscenderSize(effectiveFontId)
                                           : renderer.getFontAscenderSizeScaled(effectiveFontId, scale);
        int wordY = contentTop + line.yPos + lineAscender - ascender;
        if ((style & EpdFontFamily::SUP) != 0) {
          wordY -= renderer.getFontAscenderSize(effectiveFontId) * 2 / 5;
        } else if ((style & EpdFontFamily::SUB) != 0) {
          wordY += renderer.getFontAscenderSize(effectiveFontId) / 4;
        }
        const int measuredWordWidth = scale == 1.0f ? renderer.getTextWidth(effectiveFontId, text, style)
                                                    : renderer.getTextWidthScaled(effectiveFontId, text, style, scale);
        int markerWidth = measuredWordWidth;
        int underlineWidth = measuredWordWidth;
        int blackMarkerWidth = measuredWordWidth;
        if (i + 1 < block.wordCount() && block.wordXpos(i + 1) > block.wordXpos(i)) {
          const int distanceToNext = static_cast<int>(block.wordXpos(i + 1) - block.wordXpos(i));
          markerWidth = (nextHighlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::Marker))) != 0
                            ? distanceToNext
                            : std::min(markerWidth, distanceToNext);
          underlineWidth = (nextHighlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::Underline))) != 0
                               ? distanceToNext
                               : std::min(underlineWidth, distanceToNext);
          blackMarkerWidth = (nextHighlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::BlackMarker))) != 0
                                 ? distanceToNext
                                 : std::min(blackMarkerWidth, distanceToNext);
        }
        const int wordX = marginLeft + line.xPos + block.wordXpos(i);
        const int wordHeight = std::max(renderer.getLineHeight(effectiveFontId), ascender + 4);
        if ((highlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::Marker))) != 0) {
          renderer.fillRectDither(wordX, wordY, markerWidth, wordHeight, Color::LightGray);
          if (scale == 1.0f) {
            renderer.drawText(effectiveFontId, wordX, wordY, text, true, style);
          } else {
            renderer.drawTextScaled(effectiveFontId, wordX, wordY, text, true, style, scale);
          }
        }
        const bool hasBlackMarker =
            (highlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::BlackMarker))) != 0;
        if (hasBlackMarker) {
          // Solid inverse highlight: repaint the word cell black, then cut the
          // glyphs back out in white. Extending to the next selected word keeps
          // inter-word spaces black and produces one continuous marker stroke.
          renderer.fillRect(wordX, wordY, blackMarkerWidth, wordHeight, true);
          if (scale == 1.0f) {
            renderer.drawText(effectiveFontId, wordX, wordY, text, false, style);
          } else {
            renderer.drawTextScaled(effectiveFontId, wordX, wordY, text, false, style, scale);
          }
        }
        if ((highlighted & (1U << static_cast<uint8_t>(ClippingHighlightStyle::Underline))) != 0) {
          const int underlineY = wordY + ascender + 3;
          renderer.drawLine(wordX, underlineY, wordX + underlineWidth, underlineY, 2, !hasBlackMarker);
        }
      }
      ++pageWordIndex;
    }
  }
}

void EpubReaderActivity::openReaderMenu() {
  if (!footnoteHistory.empty()) {
    openFootnoteMenu();
    return;
  }
  const int currentPage = section ? section->currentPage + 1 : 0;
  const int totalPages = section ? section->pageCount : 0;

  if (!epub) {
    return;
  }

  // Background-B may be indexing the next chapter inside the lent secondary
  // framebuffer. The reader's normal render path returns that buffer before it
  // draws, but a pushed child activity bypasses that path. Leaving the buffer
  // lent makes every FAST update in the reader menu, chapter selector and its
  // settings screens fall back to a slow flashing refresh until the book is
  // reopened. Pre-empt only this speculative build and restore the normal
  // double-buffer display before launching the menu; the current section and
  // reading position are unaffected.
  endBackgroundBorrow();

  float bookProgress = 0.0f;
  if (epub->getBookSize() > 0 && section && section->pageCount > 0) {
    const float chapterProgress = static_cast<float>(section->currentPage) / static_cast<float>(section->pageCount);
    bookProgress = epub->calculateProgress(currentSpineIndex, chapterProgress) * 100.0f;
  }
  const int bookProgressPercent = clampPercent(static_cast<int>(bookProgress + 0.5f));
  const bool isCurrentPageStarred =
      section && bookmarkStore.has(static_cast<uint16_t>(currentSpineIndex),
                                   static_cast<uint16_t>(section->currentPage), annotationAnchor(), isFullNoteView());

  // Show the "Go to printed page" item only when this book has at least one integer-labelled
  // entry in pagelist.bin. Roman-only or empty page lists are excluded — the numeric input
  // dialog can't address them anyway. Streamed (not loadPrintedPageList) so opening the menu never
  // reserves the whole list: that ~200 KB contiguous allocation aborts the firmware via uncaught
  // bad_alloc when the menu is opened mid section-build on a long book (heap fragmented to tens of
  // KB) — the tag 2.05 "Confirm reboots" crash.
  const bool hasPrintedPages = epub->hasNumericPrintedPages();

  // The reader menu is painted with displayWindow(), so it does not consume
  // the renderer's one-shot refresh override. Arming HALF_REFRESH here would
  // leave it pending until the reader is shown again and make closing the menu
  // flash the whole panel black. Keep the return paint differential instead:
  // it restores the page over the former menu area without a black transition.
  renderer.setNextDisplayRefreshMode(HalDisplay::FAST_REFRESH);
  const auto statusBarBefore = readerStatusBarSnapshot();
  const int statusBarTopBefore = UITheme::getStatusBarTopHeight(automaticPageTurnActive);
  const int statusBarBottomBefore = UITheme::getStatusBarBottomHeight(automaticPageTurnActive);
  startActivityForResult(
      std::make_unique<EpubReaderMenuActivity>(
          renderer, mappedInput, epub->getTitle(), currentPage, totalPages, bookProgressPercent, SETTINGS.orientation,
          !currentPageFootnotes.empty(), bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
          bookSdFontFamilyOverride, bookFontSizeOverride, bookLineHeightPercentOverride,
          bookBionicReadingOverride, bookGuideDotsOverride, bookParagraphAlignmentOverride,
          bookTextAntiAliasingOverride, bookHyphenationOverride, bookFontSizeNormalizationOverride,
          bookInlineFootnotePreviewsOverride, !bookmarkStore.isEmpty(), isCurrentPageStarred, hasPrintedPages,
          !clippingStore.empty(), bookFontPointSizeOverride, bookTextOverrides),
      [this, statusBarBefore, statusBarTopBefore, statusBarBottomBefore](const ActivityResult& result) {
        const auto& menu = std::get<MenuResult>(result.data);
        applyBookReaderOverrides(
            menu.embeddedStyleOverride, menu.imageRenderingOverride, menu.fontFamilyOverride, menu.sdFontFamilyOverride,
            menu.fontSizeOverride, static_cast<int8_t>(menu.bionicReadingOverride), menu.paragraphAlignmentOverride,
            menu.textAntiAliasingOverride, menu.hyphenationOverride, menu.fontSizeNormalizationOverride,
            menu.guideDotsOverride, menu.inlineFootnotePreviewsOverride, menu.lineHeightPercentOverride,
            menu.fontPointSizeOverride, &menu.textOverrides);
        applyOrientation(menu.orientation);
        toggleAutoPageTurn(menu.pageTurnOption);
        if (readerStatusBarSnapshot() != statusBarBefore) {
          RenderLock lock(*this);
          const bool rowGeometryChanged =
              statusBarTopBefore != UITheme::getStatusBarTopHeight(automaticPageTurnActive) ||
              statusBarBottomBefore != UITheme::getStatusBarBottomHeight(automaticPageTurnActive);
          if (rowGeometryChanged) {
            preservePositionForRelayout();
            section.reset();
          }
          pendingPreRender = false;
          usePreRenderedBuffer = false;
          preRenderedPage.ready = false;
          pendingGrayscale_ = {};
          requestUpdate();
        }

        if (!result.isCancelled) {
          onReaderMenuConfirm(static_cast<EpubReaderMenuActivity::MenuAction>(menu.action));
        }
      });
}

void EpubReaderActivity::onButtonAction(const CrossPointSettings::BUTTON_ACTION action) {
  using BA = CrossPointSettings::BUTTON_ACTION;
  if (!footnoteHistory.empty()) {
    switch (action) {
      case BA::BTN_CREATE_CLIPPING:
        runFootnoteAction(FootnoteMenuActivity::HIGHLIGHT);
        return;
      case BA::BTN_DICTIONARY_LOOKUP:
        runFootnoteAction(FootnoteMenuActivity::DICTIONARY);
        return;
      case BA::BTN_DICTIONARY_SELECT:
        openDictionarySelection();
        return;
      case BA::BTN_PAGE_FORWARD:
        pageTurn(true);
        return;
      case BA::BTN_PAGE_BACK:
        pageTurn(false);
        return;
      case BA::BTN_FOOTNOTES:
        openFootnotes();
        return;
      case BA::BTN_NEXT_SECTION:
        switchFootnote(1);
        return;
      case BA::BTN_PREV_SECTION:
        switchFootnote(-1);
        return;
      case BA::BTN_KOREADER_PULL:
      case BA::BTN_KOREADER_PUSH:
        // Explicit sync uses the root main-text position, not the note being viewed.
        break;
      default:
        openFootnoteMenu();
        return;
    }
  }
  switch (action) {
    case BA::BTN_PAGE_FORWARD:
      pageTurn(true);
      break;
    case BA::BTN_PAGE_BACK:
      pageTurn(false);
      break;
    case BA::BTN_PAGE_FORWARD_10:
      for (int i = 0; i < 10; i++) {
        if (!stepPageState(true)) break;
      }
      requestUpdate();
      break;
    case BA::BTN_PAGE_BACK_10:
      for (int i = 0; i < 10; i++) {
        if (!stepPageState(false)) break;
      }
      requestUpdate();
      break;
    case BA::BTN_STAR_PAGE:
      toggleCurrentBookmark();
      break;
    case BA::BTN_FOOTNOTES:
      openFootnotes();
      break;
    case BA::BTN_OPEN_TOC:
      if (epub) ReaderUtils::requestReaderTransitionRefresh(renderer);
      openChapterSelection();
      break;
    case BA::BTN_NEXT_SECTION:
    case BA::BTN_PREV_SECTION: {
      const bool forward = (action == BA::BTN_NEXT_SECTION);
      ReaderUtils::requestReaderTransitionRefresh(renderer);
      {
        RenderLock lock(*this);
        if (section && section->pageCount > 0) {
          const int curTocIndex = section->getTocIndexForPage(section->currentPage);
          const int tocCount = epub->getTocItemsCount();
          const int step = forward ? 1 : -1;
          int nextTocIndex = curTocIndex + step;
          while (curTocIndex >= 0 && nextTocIndex >= 0 && nextTocIndex < tocCount) {
            const auto entry = epub->getTocItem(nextTocIndex);
            if (!entry.href.empty() || entry.spineIndex >= 0) break;
            nextTocIndex += step;
          }
          if (curTocIndex < 0) {
            navTarget = NavigationTarget::makePage(0);
            currentSpineIndex = forward ? currentSpineIndex + 1 : currentSpineIndex - 1;
            section.reset();
          } else if (nextTocIndex >= 0 && nextTocIndex < tocCount) {
            const int newSpineIndex = epub->getSpineIndexForTocIndex(nextTocIndex);
            if (newSpineIndex == currentSpineIndex) {
              if (const auto resolvedPage = section->getPageForTocIndex(nextTocIndex)) {
                section->currentPage = *resolvedPage;
                anchorNavTargetToCurrentPage();
                forceLoadLargeImages = false;
                pageHasPlaceholders = false;
              }
            } else {
              navTarget = NavigationTarget::makeTocIndex(nextTocIndex);
              currentSpineIndex = newSpineIndex;
              section.reset();
            }
          } else if (forward) {
            navTarget = NavigationTarget::makePage(0);
            currentSpineIndex = epub->getSpineItemsCount();
            section.reset();
          } else {
            navTarget = NavigationTarget::makePage(0);
            currentSpineIndex = epub->getTocItem(curTocIndex).spineIndex - 1;
            section.reset();
          }
        } else {
          navTarget = NavigationTarget::makePage(0);
          currentSpineIndex = forward ? currentSpineIndex + 1 : currentSpineIndex - 1;
          section.reset();
        }
      }
      requestUpdate();
      break;
    }
    case BA::BTN_EXIT_READER:
      ReaderUtils::enforceExitFullRefresh(renderer);
      if (tryAutoPushOnClose()) break;
      finish();
      break;
    case BA::BTN_READER_MENU:
      if (epub) {
        openReaderMenu();
      }
      break;
    case BA::BTN_TOGGLE_BIONIC_READING:
      if (epub) {
        applyBookReaderOverrides(bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
                                 bookSdFontFamilyOverride, bookFontSizeOverride, !getEffectiveBionicReading(),
                                 bookParagraphAlignmentOverride, bookFontPointSizeOverride);
        requestUpdate();
      }
      break;
    case BA::BTN_CYCLE_FONT_SIZE:
      if (epub) {
        const uint8_t current =
            (bookFontSizeOverride >= 0) ? static_cast<uint8_t>(bookFontSizeOverride) : SETTINGS.fontSize;
        const int8_t next = static_cast<int8_t>((current + 1) % CrossPointSettings::FONT_SIZE_COUNT);
        applyBookReaderOverrides(bookEmbeddedStyleOverride, bookImageRenderingOverride, bookFontFamilyOverride,
                                 bookSdFontFamilyOverride, next, bookBionicReadingOverride,
                                 bookParagraphAlignmentOverride);
        requestUpdate();
      }
      break;
    case BA::BTN_CYCLE_ORIENTATION:
      if (epub) {
        const uint8_t nextOrientation =
            static_cast<uint8_t>((SETTINGS.orientation + 1) % CrossPointSettings::ORIENTATION_COUNT);
        applyOrientation(nextOrientation);
        requestUpdate();
      }
      break;
    case BA::BTN_KOREADER_SYNC:
      launchKOReaderSync(SyncLaunchMode::COMPARE);
      break;
    case BA::BTN_KOREADER_PULL:
      if (KOREADER_STORE.hasCredentials()) launchKOReaderSync(SyncLaunchMode::PULL_REMOTE);
      break;
    case BA::BTN_KOREADER_PUSH:
      if (KOREADER_STORE.hasCredentials()) launchKOReaderSync(SyncLaunchMode::PUSH_LOCAL);
      break;
    case BA::BTN_QUICK_OVERRIDES:
      if (epub) {
        openQuickOverrides();
      }
      break;
    case BA::BTN_CREATE_CLIPPING:
      if (epub) {
        openClipStylePicker();
      }
      break;
    case BA::BTN_DICTIONARY_LOOKUP:
      if (epub) {
        startClipSelection(ClippingHighlightStyle::Marker, true);
      }
      break;
    case BA::BTN_DICTIONARY_SELECT:
      if (epub) openDictionarySelection();
      break;
    case BA::BTN_FORCE_REFRESH:
    case BA::BTN_FORCE_FAST_REFRESH:
      // Re-display the CURRENT page to clear ghosting — do NOT raw displayBuffer() (the
      // framebuffer may hold a Background-A pre-render of the *next* page, which would look
      // like a page turn). Clear the pre-render flags so classifyRenderPass() picks a Normal
      // render of the current page, request the forced mode for that render, and re-render.
      pendingPreRender = false;
      usePreRenderedBuffer = false;
      preRenderedPage.ready = false;
      forceRefreshModeNextRender_ = static_cast<int8_t>(
          action == BA::BTN_FORCE_FAST_REFRESH ? HalDisplay::FAST_REFRESH : HalDisplay::HALF_REFRESH);
      requestUpdate();
      break;
    default:
      break;
  }
}
