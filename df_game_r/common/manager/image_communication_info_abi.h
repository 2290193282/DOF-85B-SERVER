#ifndef OLDSRV_GLOBAL_IMAGE_COMMUNICATION_INFO_ABI_H_
#define OLDSRV_GLOBAL_IMAGE_COMMUNICATION_INFO_ABI_H_


// Declaration-only A/public bridge to the B-owned ImageCommunicationData value.
// IDA_EA: 0x83712FE
// IDA_NAME: _ZN22ImageCommunicationDataC2Ev
// CDataManager embeds this object at old offset +0xB4C4.  The DNF12 value is
// 0x2C bytes (legacy 0x04 plus 0x28); the canonical B layout owns the resulting
// cumulative offset update.
struct ImageCommunicationData;


#endif  // OLDSRV_GLOBAL_IMAGE_COMMUNICATION_INFO_ABI_H_
