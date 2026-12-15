#include "activities/games/textadv/engine/ZMachine.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
using VM=textadv::ZMachine;
static void settle(VM& vm) {
  for(int i=0;i<1000;++i) {
    if(vm.run(2000)!=VM::State::Running) { assert(vm.state()==VM::State::Input); return; }
  }
  assert(false && "Story did not reach prompt");
}
static std::string command(VM& vm,const std::string& text) {
  assert(vm.submit(text));settle(vm);return vm.takeOutput();
}
static unsigned moves(const VM& vm) {
  const auto status=vm.statusRight();const auto at=status.find("Moves:");
  assert(at!=std::string::npos);return unsigned(std::stoul(status.substr(at+6)));
}
int main(int argc,char**argv) {
  assert(argc==2 || argc==3);
  const bool zork2=argc==3 && std::string(argv[2])=="zork2";
  const std::string roomText=zork2 ? "phosphorescent" : "large trees";
  std::ifstream file(argv[1],std::ios::binary);
  const std::vector<uint8_t> story{std::istreambuf_iterator<char>(file),{}};
  VM vm;
  assert(vm.descriptionMode()==VM::DescriptionMode::Unsupported);
  assert(vm.load(story));settle(vm);vm.takeOutput();
  assert(vm.descriptionMode()==VM::DescriptionMode::Brief);
  const auto initial=vm.snapshot();const auto initialMoves=moves(vm);
  command(vm,"verbose");assert(vm.descriptionMode()==VM::DescriptionMode::Verbose);
  assert(moves(vm)==initialMoves);
  const auto verbose=vm.snapshot();
  command(vm,"brief");assert(vm.descriptionMode()==VM::DescriptionMode::Brief);
  assert(moves(vm)==initialMoves);
  command(vm,"superbrief");assert(vm.descriptionMode()==VM::DescriptionMode::Superbrief);
  assert(moves(vm)==initialMoves);
  assert(vm.restore(verbose));assert(vm.descriptionMode()==VM::DescriptionMode::Verbose);
  // Visit and revisit the same outdoor room in both modes. Only verbose
  // repeats the room description; LOOK stays full in either mode.
  command(vm,"south");command(vm,"north");
  const auto full=command(vm,"south");
  assert(full.find(roomText)!=std::string::npos);
  command(vm,"brief");command(vm,"north");
  const auto shortText=command(vm,"south");
  assert(shortText.find(roomText)==std::string::npos);
  assert(command(vm,"look").find(roomText)!=std::string::npos);
  assert(vm.restore(initial));assert(vm.descriptionMode()==VM::DescriptionMode::Brief);
  command(vm,"verbose");command(vm,"restart");
  // Restart is confirmed through a normal line prompt.
  if(vm.descriptionMode()==VM::DescriptionMode::Verbose) command(vm,"yes");
  assert(vm.descriptionMode()==VM::DescriptionMode::Brief);
  auto other=story;other[18]^=1;
  VM unsupported;assert(unsupported.load(std::move(other)));
  assert(unsupported.descriptionMode()==VM::DescriptionMode::Unsupported);
  std::cout<<"PASS: exact story gate, native modes, no moves, repeated room text, LOOK, snapshot restore, restart\n";
}
