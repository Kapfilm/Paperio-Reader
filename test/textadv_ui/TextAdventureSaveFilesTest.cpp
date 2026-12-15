#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include "activities/games/textadv/TextAdventureSaveFiles.h"
#include "activities/games/textadv/TextAdventureSaveSlots.h"
#include "activities/games/textadv/TextAdventureSleepView.h"
#include "activities/games/textadv/engine/ZMachine.h"

namespace {
constexpr const char* SavePath = "/games/textadv/saves/zork1-ru.save";
constexpr size_t Limit = 1024 * 1024;
using Bytes = std::vector<uint8_t>;

class TextAdventureSaveFiles : public ::testing::Test {
 protected:
  textadv::ZMachine vm;
  void SetUp() override {
    store_test::resetStorage();
    std::ifstream file(TEXTADV_SAVE_STORY_PATH, std::ios::binary);
    ASSERT_TRUE(file.good());
    Bytes story{std::istreambuf_iterator<char>(file), {}};
    ASSERT_TRUE(vm.load(std::move(story)));
    settle();
    vm.takeOutput();
  }
  void settle() {
    for (int i = 0; i < 1000; ++i) {
      if (vm.run(2000) != textadv::ZMachine::State::Running) return;
    }
    FAIL() << "Story did not reach its next prompt";
  }
  std::string command(const char* value) {
    EXPECT_TRUE(vm.submit(value));
    settle();
    return vm.takeOutput();
  }
  bool restore(bool manual) {
    for (const auto& path : textadv_save::candidates(SavePath, manual)) {
      Bytes bytes;
      if (textadv_save::read(path, bytes, Limit) && vm.restore(bytes)) return true;
    }
    return false;
  }
  Bytes payload(const std::string& transcript = {}) {
    const auto state = vm.snapshot();
    Bytes bytes{'P','T','A','S',1};
    const auto put = [&](uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.push_back(uint8_t(value >> (8 * i))); };
    put(state.size()); put(transcript.size()); put(0);
    bytes.insert(bytes.end(), state.begin(), state.end());
    bytes.insert(bytes.end(), transcript.begin(), transcript.end());
    put(textadv_save::slot_detail::hash(bytes.data(), bytes.size()));
    return bytes;
  }
};

TEST_F(TextAdventureSaveFiles, QuickSleepViewReturnsToSamePageAndReplyOfExactAutosave) {
  const std::string transcript="Первая страница\n> взять уголь\nВзято.\nНаграда: +10 очк.\n";
  const size_t before=transcript.find("\n> ");
  const auto encoded=textadv_ui::sleepview::encode(transcript,before,2);
  ASSERT_FALSE(encoded.empty());
  size_t anchor=0; int page=0;
  ASSERT_TRUE(textadv_ui::sleepview::decode(encoded,transcript,anchor,page));
  EXPECT_EQ(anchor,before); EXPECT_EQ(page,2);
  EXPECT_EQ(transcript.substr(anchor),transcript.substr(before));
  // A valid but different save, even with the same text length, cannot borrow
  // a stale page/anchor from the previous sleep transition.
  auto other=transcript; other.back()='!';
  anchor=7;page=9;
  EXPECT_FALSE(textadv_ui::sleepview::decode(encoded,other,anchor,page));
  EXPECT_EQ(anchor,7u);EXPECT_EQ(page,9);
  EXPECT_FALSE(textadv_ui::sleepview::decode(encoded,transcript+"x",anchor,page));
  EXPECT_EQ(anchor,7u);EXPECT_EQ(page,9);
}

TEST_F(TextAdventureSaveFiles, QuickSleepViewRejectsMalformedOrOutOfRangeWithoutMutatingOutput) {
  const std::string transcript="начало\nответ";
  const auto prefix="TAV1:"+std::to_string(transcript.size())+":"+
      std::to_string(textadv_ui::sleepview::transcriptHash(transcript))+":";
  const std::vector<std::string> invalid={
      "", "TAV2:1:2:3:4", "TAV1:", "TAV1:1:2:3", "TAV1:1:2:3:4:5",
      prefix+"-1:0",prefix+"0:-1",prefix+"0:2147483648",prefix+"0:99999999999999999999999",
      prefix+"99999999999999999999999999999999999:0",prefix+"0:",prefix+"0:0x",
      prefix+std::to_string(transcript.size()+1)+":0",prefix+"1:0", // inside UTF-8
      prefix+"0:"+std::to_string(transcript.size()+1),std::string(129,'x')};
  for(const auto& payload:invalid) {
    size_t anchor=3;int page=4;
    EXPECT_FALSE(textadv_ui::sleepview::decode(payload,transcript,anchor,page))<<payload;
    EXPECT_EQ(anchor,3u); EXPECT_EQ(page,4);
  }
  EXPECT_TRUE(textadv_ui::sleepview::encode(transcript,transcript.size()+1,0).empty());
  EXPECT_TRUE(textadv_ui::sleepview::encode(transcript,1,0).empty());
  EXPECT_TRUE(textadv_ui::sleepview::encode(transcript,0,-1).empty());
  size_t anchor=99;int page=99;
  ASSERT_TRUE(textadv_ui::sleepview::decode(textadv_ui::sleepview::encode("",0,0),"",anchor,page));
  EXPECT_EQ(anchor,0u);EXPECT_EQ(page,0);
}

TEST_F(TextAdventureSaveFiles, AutomaticPresenceIncludesMalformedPrimaryBackupAndTemporary) {
  EXPECT_FALSE(textadv_save::automaticExists(SavePath));
  EXPECT_FALSE(textadv_save::automaticExists(""));
  // A manual checkpoint alone is not an automatic continuation.
  store_test::files[textadv_save::path(SavePath, true)] = {0xff};
  EXPECT_FALSE(textadv_save::automaticExists(SavePath));
  for (const auto& path : textadv_save::candidates(SavePath, false)) {
    store_test::files[path] = {}; // Even a failed zero-byte write must be protected.
    EXPECT_TRUE(textadv_save::automaticExists(SavePath));
    store_test::files[path] = {0xff, 0x00};
    EXPECT_TRUE(textadv_save::automaticExists(SavePath));
    store_test::files.erase(path);
    EXPECT_FALSE(textadv_save::automaticExists(SavePath));
  }
}

TEST_F(TextAdventureSaveFiles, TranscriptRewardAfterCapRemainsRestorableWithCorrectReplyAnchor) {
  constexpr size_t cap = 24000;
  std::string transcript(cap-1,'x');
  transcript += '\n';
  const std::string reply = "\n> взять уголь\nВзято.\n";
  size_t replyStart = transcript.size();
  transcript += reply;
  transcript += "Награда: +10 очк. Всего: 100/350.\n";
  textadv_save::trimTranscript(transcript, replyStart, cap);
  ASSERT_LE(transcript.size(), cap);
  EXPECT_EQ(transcript.substr(replyStart, reply.size()), reply);
  EXPECT_NE(transcript.find("Награда: +10"), std::string::npos);
  const auto bytes = payload(transcript);
  EXPECT_TRUE(textadv_save::slot_detail::validPayload(bytes));
  ASSERT_TRUE(textadv_save::write(SavePath, false, bytes, Limit));
  Bytes restored;
  ASSERT_TRUE(textadv_save::read(SavePath, restored, Limit));
  EXPECT_EQ(restored, bytes);
}

TEST_F(TextAdventureSaveFiles, TranscriptImmediateSleepAfterCommandKeepsUtf8BoundaryAndReply) {
  constexpr size_t cap = 24000;
  std::string transcript;
  for (size_t i=0;i<cap/2;++i) transcript += "я";
  const std::string original = transcript;
  const std::string command = "> взять латунный фонарь";
  size_t replyStart = transcript.size();
  transcript += command; // No newline: force trimming through a two-byte codepoint.
  const auto full = transcript;
  size_t erased = full.size()-cap;
  while (erased<full.size() && (static_cast<uint8_t>(full[erased])&0xc0)==0x80) ++erased;
  textadv_save::trimTranscript(transcript,replyStart,cap);
  ASSERT_LE(transcript.size(),cap);
  ASSERT_FALSE(transcript.empty());
  EXPECT_NE((static_cast<uint8_t>(transcript.front())&0xc0),0x80);
  EXPECT_EQ(transcript,full.substr(erased));
  EXPECT_EQ(replyStart,original.size()-erased);
  EXPECT_EQ(transcript.substr(replyStart),command);
  const auto once=transcript;
  const auto anchor=replyStart;
  textadv_save::trimTranscript(transcript,replyStart,cap);
  EXPECT_EQ(transcript,once); EXPECT_EQ(replyStart,anchor);
}

TEST_F(TextAdventureSaveFiles, TranscriptTrimmingClearsDiscardedAnchorAndHandlesZeroLimit) {
  std::string transcript="старый ответ\nновый ответ";
  size_t replyStart=0;
  textadv_save::trimTranscript(transcript,replyStart,std::string("новый ответ").size());
  EXPECT_EQ(transcript,"новый ответ"); EXPECT_EQ(replyStart,0u);
  replyStart=transcript.size()+100;
  textadv_save::trimTranscript(transcript,replyStart,0);
  EXPECT_TRUE(transcript.empty()); EXPECT_EQ(replyStart,0u);
}

TEST_F(TextAdventureSaveFiles, ExistingOversizedJournalRetainsVmAndRemainsSelectableAsManualCheckpoint) {
  std::string transcript(24000,'x');
  transcript += "\nНаграда: +10 очк. Всего: 100/350.\n";
  ASSERT_GT(transcript.size(),24000u);
  const auto state=vm.snapshot();
  const auto bytes=payload(transcript);
  ASSERT_LT(bytes.size(),Limit);
  // Old firmware could write this payload after awarding score or immediately
  // after a command. Its valid VM state must remain recoverable.
  EXPECT_TRUE(textadv_save::slot_detail::validPayload(bytes));
  ASSERT_TRUE(textadv_save::write(SavePath,true,bytes,Limit));
  const auto entries=textadv_save::slots(SavePath,Limit);
  ASSERT_EQ(entries.size(),1u); EXPECT_TRUE(entries[0].legacy);
  Bytes restored;
  ASSERT_TRUE(textadv_save::readSlot(SavePath,0,restored,Limit));
  EXPECT_EQ(restored,bytes);
  command("north");
  ASSERT_TRUE(vm.restore(Bytes(restored.begin()+17,restored.begin()+17+state.size())));
  EXPECT_EQ(vm.snapshot(),state);
  ASSERT_TRUE(textadv_save::writeSlot(SavePath,1,"До сна",100,bytes,Limit));
  ASSERT_TRUE(textadv_save::readSlot(SavePath,1,restored,Limit));
  EXPECT_EQ(restored,bytes);
}

TEST_F(TextAdventureSaveFiles, ManualCheckpointSurvivesDeathAndSubsequentAutomaticSaves) {
  for (const auto* input : {"south", "east", "open window", "west", "west", "take sword"}) command(input);
  ASSERT_EQ(vm.statusLeft(), "Living Room");
  const auto checkpoint = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, true, checkpoint, Limit));
  EXPECT_NE(command("kill self with sword").find("You have died"), std::string::npos);
  ASSERT_NE(vm.statusLeft(), "Living Room");
  ASSERT_TRUE(textadv_save::write(SavePath, false, vm.snapshot(), Limit));
  command("look");
  ASSERT_TRUE(textadv_save::write(SavePath, false, vm.snapshot(), Limit));
  EXPECT_EQ(store_test::files[textadv_save::path(SavePath, true)], checkpoint);
  ASSERT_TRUE(restore(true));
  EXPECT_EQ(vm.statusLeft(), "Living Room");
  EXPECT_EQ(vm.currentScore(), 10);
  EXPECT_NE(command("inventory").find("sword"), std::string::npos);
  // The same checkpoint can be restored repeatedly, not consumed by a restore.
  ASSERT_TRUE(restore(true));
  EXPECT_EQ(vm.snapshot(), checkpoint);
}

TEST_F(TextAdventureSaveFiles, OldAutomaticSaveContinuesButIsNotPretendedToBeAManualCheckpoint) {
  const auto initial = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, false, initial, Limit));
  command("north");
  EXPECT_FALSE(restore(true));
  ASSERT_TRUE(restore(false));
  EXPECT_EQ(vm.snapshot(), initial);
}

TEST_F(TextAdventureSaveFiles, FailedManualWriteKeepsCheckpointAndAutomaticSave) {
  const auto checkpoint = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, true, checkpoint, Limit));
  command("north");
  const auto automatic = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, false, automatic, Limit));
  store_test::failWrite = true;
  EXPECT_FALSE(textadv_save::write(SavePath, true, automatic, Limit));
  store_test::failWrite = false;
  EXPECT_EQ(store_test::files[SavePath], automatic);
  ASSERT_TRUE(restore(true));
  EXPECT_EQ(vm.snapshot(), checkpoint);
}

TEST_F(TextAdventureSaveFiles, FailedCheckpointCommitRestoresPreviousPrimary) {
  const auto initial = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, true, initial, Limit));
  command("north");
  store_test::failRenameOnceTo = textadv_save::path(SavePath, true);
  EXPECT_FALSE(textadv_save::write(SavePath, true, vm.snapshot(), Limit));
  ASSERT_TRUE(restore(true));
  EXPECT_EQ(vm.snapshot(), initial);
}

TEST_F(TextAdventureSaveFiles, InvalidManualPrimaryFallsBackToManualBackupNotAutosave) {
  const auto initial = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, true, initial, Limit));
  command("north");
  ASSERT_TRUE(textadv_save::write(SavePath, true, vm.snapshot(), Limit));
  command("east");
  ASSERT_TRUE(textadv_save::write(SavePath, false, vm.snapshot(), Limit));
  store_test::files[textadv_save::path(SavePath, true)] = {0, 1, 2};
  ASSERT_TRUE(restore(true));
  EXPECT_EQ(vm.snapshot(), initial);
}

TEST_F(TextAdventureSaveFiles, NamedSlotsKeepDistinctProgressAndUseOpaqueFixedPaths) {
  const auto initial = payload();
  const auto automatic = vm.snapshot();
  ASSERT_TRUE(textadv_save::write(SavePath, false, automatic, Limit));
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Дом — 07.12.2026", 1807000000, initial, Limit));
  command("north"); const auto later = payload();
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 2, "../../особое имя", 1807001000, later, Limit));
  const auto slots = textadv_save::slots(SavePath);
  ASSERT_EQ(slots.size(), 2u);
  EXPECT_EQ(slots[0].id, 2u); EXPECT_EQ(slots[0].name, "../../особое имя");
  EXPECT_EQ(slots[1].id, 1u); EXPECT_EQ(slots[1].timestamp, 1807000000u);
  EXPECT_EQ(textadv_save::slotPath(SavePath, 1), std::string(SavePath) + ".slot01");
  EXPECT_EQ(textadv_save::slotPath(SavePath, 20), std::string(SavePath) + ".slot20");
  EXPECT_EQ(store_test::files[SavePath], automatic);
  Bytes restored;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit)); EXPECT_EQ(restored, initial);
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 2, restored, Limit)); EXPECT_EQ(restored, later);
  EXPECT_FALSE(textadv_save::slotPath(SavePath, 21).size());
}

TEST_F(TextAdventureSaveFiles, NamedSlotRewriteRenamesAtomicallyAndRetainsBackup) {
  const auto before = payload();
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 3, "Перед троллем", 100, before, Limit));
  command("north"); const auto after = payload();
  store_test::failRenameOnceTo = textadv_save::slotPath(SavePath, 3);
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 3, "Новое имя", 200, after, Limit));
  Bytes restored; textadv_save::Slot meta;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 3, restored, Limit, &meta));
  EXPECT_EQ(restored, before); EXPECT_EQ(meta.name, "Перед троллем"); EXPECT_EQ(meta.timestamp, 100u);
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 3, "Другое имя", 100, before, Limit));
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 3, restored, Limit, &meta));
  EXPECT_EQ(restored, before); EXPECT_EQ(meta.name, "Другое имя"); EXPECT_EQ(meta.timestamp, 100u);
}

TEST_F(TextAdventureSaveFiles, FailedNamedWriteDoesNotDamageAnExistingSlotOrAutosave) {
  const auto initial = payload();
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "До ошибки", 1, initial, Limit));
  ASSERT_TRUE(textadv_save::write(SavePath, false, initial, Limit));
  command("north"); const auto next = payload();
  store_test::failWrite = true;
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 1, "Не записано", 2, next, Limit));
  store_test::failWrite = false;
  Bytes restored; textadv_save::Slot meta;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit, &meta));
  EXPECT_EQ(restored, initial); EXPECT_EQ(meta.name, "До ошибки");
  EXPECT_EQ(store_test::files[SavePath], initial);
}

TEST_F(TextAdventureSaveFiles, NamedSlotsRecoverBackupWithItsMatchingNameAndDate) {
  const auto initial = payload();
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Первое", 100, initial, Limit));
  command("north");
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Второе", 200, payload(), Limit));
  auto& primary = store_test::files[textadv_save::slotPath(SavePath, 1)];
  primary.back() ^= 1; // Header is intact; only the VM payload checksum is damaged.
  Bytes restored; textadv_save::Slot meta;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit, &meta));
  EXPECT_EQ(restored, initial); EXPECT_EQ(meta.name, "Первое"); EXPECT_EQ(meta.timestamp, 100u);
}

TEST_F(TextAdventureSaveFiles, ValidOuterEnvelopeWithInvalidInnerSaveStillFallsBack) {
  const auto initial = payload();
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Первое", 1, initial, Limit));
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Второе", 2, initial, Limit));
  auto& bytes = store_test::files[textadv_save::slotPath(SavePath, 1)];
  const size_t nameBytes = textadv_save::slot_detail::number(bytes.data() + 16, 2), start = 30 + nameBytes;
  bytes[start + 4] = 9; // Unsupported PTAS version, re-seal the outer envelope.
  textadv_save::slot_detail::put(bytes.data() + 22, textadv_save::slot_detail::hash(bytes.data() + start, bytes.size() - start), 4);
  auto hash = textadv_save::slot_detail::hash(bytes.data(), 26);
  hash = textadv_save::slot_detail::hash(bytes.data() + 30, nameBytes, hash);
  textadv_save::slot_detail::put(bytes.data() + 26, hash, 4);
  Bytes restored; textadv_save::Slot meta;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit, &meta));
  EXPECT_EQ(restored, initial); EXPECT_EQ(meta.name, "Первое");
}

TEST_F(TextAdventureSaveFiles, NamedSlotRecoversAnInterruptedFirstCommitAndRejectsCorruptMetadata) {
  const auto initial = payload(); const auto paths = textadv_save::slotCandidates(SavePath, 7);
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 7, "После реки", 10, initial, Limit));
  store_test::files[paths[2]] = store_test::files[paths[0]];
  store_test::files.erase(paths[0]);
  auto entries = textadv_save::slots(SavePath); ASSERT_EQ(entries.size(), 1u); EXPECT_EQ(entries[0].id, 7u);
  Bytes restored; ASSERT_TRUE(textadv_save::readSlot(SavePath, 7, restored, Limit)); EXPECT_EQ(restored, initial);
  store_test::files[paths[2]][30] ^= 1; // Name no longer matches its metadata checksum.
  EXPECT_TRUE(textadv_save::slots(SavePath).empty());
  restored = {1,2,3}; EXPECT_FALSE(textadv_save::readSlot(SavePath, 7, restored, Limit)); EXPECT_EQ(restored, (Bytes{1,2,3}));
}

TEST_F(TextAdventureSaveFiles, TwentyNamedSlotsListOnlyBoundedMetadataAndKeepAnotherStorySeparate) {
  const auto initial = payload();
  for (unsigned id = 1; id <= textadv_save::MaxSlots; ++id)
    ASSERT_TRUE(textadv_save::writeSlot(SavePath, id, "Место " + std::to_string(id), id, initial, Limit));
  const std::string other = "/games/textadv/saves/other.save";
  ASSERT_TRUE(textadv_save::writeSlot(other, 1, "Другой мир", 999, initial, Limit));
  store_test::readBytes = 0;
  const auto entries = textadv_save::slots(SavePath);
  ASSERT_EQ(entries.size(), 20u); EXPECT_EQ(entries.front().id, 20u); EXPECT_EQ(entries.back().id, 1u);
  EXPECT_LT(store_test::readBytes, 4096u);
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 21, "Лишнее", 21, initial, Limit));
  ASSERT_TRUE(textadv_save::removeSlot(SavePath, 1));
  EXPECT_EQ(textadv_save::slots(SavePath).size(), 19u); EXPECT_EQ(textadv_save::slots(other).size(), 1u);
}

TEST_F(TextAdventureSaveFiles, LegacyManualCheckpointRemainsSelectableAndNeverDeletesAutosave) {
  const auto initial = payload();
  ASSERT_TRUE(textadv_save::write(SavePath, true, initial, Limit));
  ASSERT_TRUE(textadv_save::write(SavePath, false, initial, Limit));
  auto entries = textadv_save::slots(SavePath); ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].id, 0u); EXPECT_TRUE(entries[0].legacy);
  Bytes restored; ASSERT_TRUE(textadv_save::readSlot(SavePath, 0, restored, Limit)); EXPECT_EQ(restored, initial);
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 0, "Нельзя", 1, initial, Limit));
  ASSERT_TRUE(textadv_save::removeSlot(SavePath, 0)); EXPECT_TRUE(textadv_save::slots(SavePath).empty());
  EXPECT_EQ(store_test::files[SavePath], initial);
}

TEST_F(TextAdventureSaveFiles, NamesDatesAndPayloadBoundariesRejectMalformedInputWithoutWriting) {
  const auto initial = payload();
  for (const auto& name : {std::string(), std::string(161, 'x'), std::string(" "), std::string("bad\nname"), std::string("a\0b",3), std::string("\xc0\xaf",2)})
    EXPECT_FALSE(textadv_save::writeSlot(SavePath, 1, name, 1, initial, Limit));
  EXPECT_FALSE(textadv_save::writeSlot("", 1, "Место", 1, initial, Limit));
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 1, "Место", 1, initial, initial.size() - 1));
  EXPECT_FALSE(textadv_save::writeSlot(SavePath, 1, "Место", 1, Bytes{1,2,3}, Limit));
  EXPECT_TRUE(store_test::files.empty());
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Место", UINT64_MAX, initial, Limit));
  Bytes restored; textadv_save::Slot meta;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit, &meta)); EXPECT_EQ(meta.timestamp, UINT64_MAX);
}
TEST_F(TextAdventureSaveFiles, NamedSlotsSupportTheReadersExternalRamAllocator) {
  using ExternalBytes = std::vector<uint8_t,textadv::ExternalAllocator<uint8_t>>;
  const auto original = payload();
  const ExternalBytes external(original.begin(), original.end());
  ASSERT_TRUE(textadv_save::writeSlot(SavePath, 1, "Память ридера", 100, external, Limit));
  ExternalBytes restored;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 1, restored, Limit));
  EXPECT_EQ(restored, external);
}
TEST_F(TextAdventureSaveFiles, CorruptLegacyMetadataIsSkippedAndBackupCanStillBeRestored) {
  const auto original = payload();
  ASSERT_TRUE(textadv_save::write(SavePath, true, original, Limit));
  ASSERT_TRUE(textadv_save::write(SavePath, true, original, Limit));
  store_test::files[textadv_save::path(SavePath,true)] = Bytes(100, 0xff);
  const auto entries = textadv_save::slots(SavePath);
  ASSERT_EQ(entries.size(), 1u); EXPECT_TRUE(entries[0].legacy);
  Bytes restored;
  ASSERT_TRUE(textadv_save::readSlot(SavePath, 0, restored, Limit)); EXPECT_EQ(restored, original);
  store_test::files[textadv_save::path(SavePath,true)+".bak"] = Bytes(100, 0xff);
  EXPECT_TRUE(textadv_save::slots(SavePath).empty());
}
}  // namespace
