#include "common/types/compiler_symbol.h"
#ifndef OLDSRV_DATAMANAGER_WORLD_MAP_SCRIPT_H_
#define OLDSRV_DATAMANAGER_WORLD_MAP_SCRIPT_H_


struct WorldMapScript;

// IDA_EA: initWorldMapScript @0x8AB000C.
int initWorldMapScript(char* src, char* filename)
    __asm__(DNF_COMPILER_SYMBOL("_Z18initWorldMapScriptPcS_"));
// IDA_EA: loadWorldMapCoordPattern @0x8AB0234.
int loadWorldMapCoordPattern()
    __asm__(DNF_COMPILER_SYMBOL("_Z24loadWorldMapCoordPatternv"));
// IDA_EA: importWorldMapScript @0x8AB0388.
int importWorldMapScript(WorldMapScript* script, const char* filename)
    __asm__(DNF_COMPILER_SYMBOL("_Z20importWorldMapScriptP14WorldMapScriptPKc"));

#endif  // OLDSRV_DATAMANAGER_WORLD_MAP_SCRIPT_H_
