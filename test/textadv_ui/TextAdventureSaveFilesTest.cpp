#include <gtest/gtest.h>
#include <fstream>
#include <iterator>
#include "activities/games/textadv/TextAdventureSaveFiles.h"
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
};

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
}  // namespace
