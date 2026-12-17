#ifndef OLDSRV_DATAMANAGER_IMAGE_COMMUNICATION_INFO_H_
#define OLDSRV_DATAMANAGER_IMAGE_COMMUNICATION_INFO_H_

#include <stdint.h>
#include <vector>


struct ImageCommunicationPosition {
    ImageCommunicationPosition();

    int32_t x;
    int32_t y;
    int32_t z;
};

struct ImageCommunicationNpc {
    ImageCommunicationNpc();

    int32_t npc_index;
    int32_t position_x;
    int32_t position_y;
    int32_t required_quest_index;
};

typedef std::vector<ImageCommunicationNpc> ImageCommunicationNpcVector;

// IDA_EA: 0x83712FE, 0x8913DBC.
// IDA unit: 99_misc_global/ImageCommunicationData and the B-owned
// DataManager/PVF importer call from CDataManager::init.
struct ImageCommunicationData {
    ImageCommunicationData();

    int32_t charge;                         // +0x00, gold cost
    int32_t summon_time_milliseconds;       // +0x04
    ImageCommunicationPosition summon_position; // +0x08
    ImageCommunicationPosition effect_position; // +0x14
    ImageCommunicationNpcVector npcs;       // +0x20
};

int importImageCommunicationInfo(const char* filename,
                                 ImageCommunicationData* data);

#endif  // OLDSRV_DATAMANAGER_IMAGE_COMMUNICATION_INFO_H_
