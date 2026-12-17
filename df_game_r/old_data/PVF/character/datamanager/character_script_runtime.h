#ifndef OLDSRV_DATAMANAGER_CHARACTER_SCRIPT_RUNTIME_H_
#define OLDSRV_DATAMANAGER_CHARACTER_SCRIPT_RUNTIME_H_

#include "old_game/player/core/character_script_growth_data.h"

#include <cstdio>
#include <utility>
#include <vector>


int ImportCharacterScript(STCharacterScript* script, const char* filename);
int exportCharacterScript(STCharacterScript* script, const char* src);
int exportCharacterStatusScript(FILE* stream, STRDCharacterStatus* status);
size_t exportCharacterGiveSkillScript(
    FILE* stream,
    std::vector<std::pair<int, int> >* skills);

#endif  // OLDSRV_DATAMANAGER_CHARACTER_SCRIPT_RUNTIME_H_
