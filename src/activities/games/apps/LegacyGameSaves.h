#pragma once
#include <string>
#include <utility>
#include <vector>
namespace paperio_apps {
inline std::vector<std::pair<std::string,std::string>> legacyGameSaves(const std::string& id){
 if(id=="yoga")return {{"peg-english","peg-english"},{"peg-triangle","peg-triangle"},{"peg-prefs","peg-prefs"}};
 if(id=="fifteen")return {{"fifteen","fifteen"},{"fifteen_prefs","fifteen-prefs"}};
 if(id=="kakuro")return {{"kakuro_v2","kakuro-v2"},{"kakuro_v2_stats","kakuro-v2-stats"}};
 if(id=="lamplighter")return {{"lamplighter","lamplighter"}};
 if(id=="casefiles")return {{"casefiles","casefiles"}};
 if(id=="delve")return {{"delve-a","delve-a"},{"delve-b","delve-b"}};
 if(id=="sudoku")return {{"sudoku","sudoku"},{"sudoku_stats","sudoku-stats"}};
 if(id=="sokoban")return {{"sokoban","sokoban"}};
 if(id=="hangman")return {{"hangman","hangman"},{"hangman_stats","hangman-stats"},{"hangman_prefs","hangman-prefs"}};
 return {};
}
}
