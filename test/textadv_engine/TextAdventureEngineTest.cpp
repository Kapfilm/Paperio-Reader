#include "activities/games/textadv/engine/ZMachine.h"
#include <cassert>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
using textadv::ZMachine;
static std::vector<uint8_t> file(const std::string& path) {
  std::ifstream f(path,std::ios::binary);
  return {
    std::istreambuf_iterator<char>(f),{
    }
  };
}
static void settle(ZMachine& z) {
  unsigned slices=0;
  while(z.run(2000)==ZMachine::State::Running && ++slices<1000){
  }
  if(z.state()==ZMachine::State::Error)std::cerr<<z.error()<<'\n';
  assert(z.state()==ZMachine::State::Input || z.state()==ZMachine::State::Character || z.state()==ZMachine::State::Finished);
}
static std::string command(ZMachine& z,const std::string& s){
  assert(z.submit(s));
  settle(z);
  return z.takeOutput();
}
int main(int argc,char**argv) {
  // Tiny executable v3 fixture: print, read input, print, quit.
  std::vector<uint8_t> fixture(512,0);
  fixture[0]=3;
  fixture[7]=64;
  fixture[14]=1;
  fixture[9]=200;
  fixture[13]=210;
  fixture[64]=0xb2;
  fixture[65]=0xb5;
  fixture[66]=0xc5;
  // "hi"
  fixture[67]=0xe4;
  fixture[68]=0x5f;
  fixture[69]=128;
  fixture[70]=160;
  fixture[71]=0xb2;
  fixture[72]=0xb5;
  fixture[73]=0xc5;
  fixture[74]=0xba;
  fixture[128]=32;
  fixture[160]=8;
  ZMachine tiny;
  assert(tiny.load(fixture));
  tiny.setTranslations({
    {
      65,"Привет"
    }
  });
  assert(tiny.run(1)==ZMachine::State::Running);
  assert(tiny.takeOutput()=="Привет");
  assert(tiny.run(1)==ZMachine::State::Input);
  auto saved=tiny.snapshot();
  assert(tiny.submit("look"));
  assert(tiny.run(1)==ZMachine::State::Running);
  assert(tiny.takeOutput()=="look\nhi");
  assert(tiny.run(1)==ZMachine::State::Finished);
  assert(tiny.restore(saved));
  tiny.setTranslationLookup([](uint32_t a)->const char*{
    return a==72?"Мир":nullptr;
  });
  tiny.setCommandAliases({
    {
      "осмотреть","look"
    }
  });
  assert(tiny.submit("осмотреть"));
  tiny.run(100);
  assert(tiny.takeOutput()=="look\nМир");
  auto streamFixture=fixture;
  const uint8_t streamCode[]={0xf3,0x4f,3,0,144,0xb2,0xb5,0xc5,
                              0xf3,0x3f,0xff,0xfd,0x10,144,2,16,0xe5,0xbf,16,0xba};
  std::copy(std::begin(streamCode),std::end(streamCode),streamFixture.begin()+64);
  ZMachine streamMachine;
  assert(streamMachine.load(streamFixture));
  streamMachine.setTranslations({{70,"Перевод"}});
  settle(streamMachine);
  assert(streamMachine.takeOutput()=="h"); // Original 'hi' written to stream 3.
  ZMachine invalid;
  assert(!invalid.load({
  }));
  fixture[0]=6;
  assert(!invalid.load(fixture));
  std::cout<<"PASS: synthetic bytecode, bounded input, Russian overlay/callback/command aliases, snapshots, invalid story\n";
  if(argc<2)return 0;
  auto story=file(argv[1]);
  assert(!story.empty());
  ZMachine z;
  assert(z.load(story));
  assert(z.run(1)==ZMachine::State::Running);
  settle(z);
  auto intro=z.takeOutput();
  assert(intro.find("ZORK")!=std::string::npos || intro.find("Zork")!=std::string::npos);
  assert(z.knowsWord("look"));
  assert(!z.knowsWord("zzqqxxxx"));
  auto initial=z.snapshot();
  assert(!initial.empty());
  auto first=command(z,"look");
  assert(!first.empty());
  auto after=z.snapshot();
  assert(z.restore(initial));
  assert(command(z,"look")==first);
  auto bad=initial;
  bad[bad.size()/2]^=1;
  assert(!z.restore(bad));
  assert(z.state()==ZMachine::State::Input);
  for(size_t i=0;i<initial.size();i+=137){
    auto shortSave=std::vector<uint8_t>(initial.begin(),initial.begin()+i);
    assert(!z.restore(shortSave));
  }
  assert(z.restore(after));
  auto inv=command(z,"inventory");
  assert(!inv.empty());
  if(story.size()==86838) {
    assert(z.restore(initial));
    auto mailbox=command(z,"open mailbox");
    assert(mailbox.find("leaflet")!=std::string::npos);
    auto take=command(z,"take leaflet");
    assert(take.find("Taken")!=std::string::npos);
    auto read=command(z,"read leaflet");
    assert(read.find("WELCOME TO ZORK")!=std::string::npos);
    assert(command(z,"north").find("North of House")!=std::string::npos);
  }
  ZMachine other;
  auto otherStory=story;
  otherStory.back()^=1;
  assert(other.load(otherStory));
  assert(!other.restore(initial));
  std::cout<<"PASS: "<<argv[1]<<" bounded execution, dictionary, commands, deterministic restore, corruption, wrong story rejection\n";
}
