// Interactive host runner; story and optional address->translation TSV stay outside firmware.
#include "activities/games/textadv/engine/ZMachine.h"
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
using textadv::ZMachine;
int main(int argc,char**argv) {
  if(argc<2){std::cerr<<"Usage: Zork1Smoke STORY [translations.tsv]\n";return 2;}
  std::ifstream story(argv[1],std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(story),{}};
  ZMachine machine;
  if(!machine.load(std::move(bytes))){std::cerr<<machine.error()<<'\n';return 1;}
  std::map<uint32_t,std::string> translations;
  if(argc>2){std::ifstream file(argv[2]);std::string line;while(std::getline(file,line)){auto tab=line.find('\t');if(tab!=std::string::npos){std::istringstream address(line.substr(0,tab));uint32_t value=0;if(address>>value)translations[value]=line.substr(tab+1);}}machine.setTranslations(std::move(translations));}
  machine.setEchoInput(false);
  auto settle=[&](){unsigned steps=0;while(machine.run(2000)==ZMachine::State::Running){if(++steps>2000){std::cerr<<"Instruction budget exhausted\n";return false;}}std::cout<<machine.takeOutput()<<"\n["<<machine.statusLeft()<<" | "<<machine.statusRight()<<"]\n";if(machine.state()==ZMachine::State::Error){std::cerr<<machine.error()<<'\n';return false;}return true;};
  if(!settle())return 1;
  std::map<std::string,std::vector<uint8_t>> saves;
  std::string command;
  while(std::getline(std::cin,command)){
    std::cout<<"> "<<command<<'\n';
    if(command.rfind("@save ",0)==0){saves[command.substr(6)]=machine.snapshot();continue;}
    if(command.rfind("@restore ",0)==0){auto save=saves.find(command.substr(9));if(save==saves.end() || !machine.restore(save->second)){std::cerr<<"Restore failed\n";return 1;}continue;}
    if(command.rfind("@expect ",0)==0){if(machine.statusLeft().find(command.substr(8))==std::string::npos){std::cerr<<"Expected location: "<<command.substr(8)<<", got "<<machine.statusLeft()<<'\n';return 1;}continue;}
    bool accepted=machine.state()==ZMachine::State::Character?machine.submitChar(command.empty()?13:static_cast<unsigned char>(command.front())):machine.submit(command);
    if(!accepted){std::cerr<<"Not waiting for input\n";return 1;}
    if(!settle())return 1;
  }
}
