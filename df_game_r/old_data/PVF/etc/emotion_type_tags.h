#ifndef OLDSRV_OLD_DATA_PVF_ETC_EMOTION_TYPE_TAGS_H_
#define OLDSRV_OLD_DATA_PVF_ETC_EMOTION_TYPE_TAGS_H_

#include <stdint.h>

#include <string>
#include <vector>

struct stOneEmotionData {
    stOneEmotionData();
    ~stOneEmotionData();
    stOneEmotionData(const stOneEmotionData& other);

    int clear();
    stOneEmotionData& operator=(const stOneEmotionData& other);

    int32_t value_00;
    int32_t value_04;
    std::string value_08;
    std::string value_0c;
    bool value_10;
    bool value_11;
    bool value_12;
    char padding_13;
    std::string value_14;
    std::vector<std::string> values_18;
};

struct stSpecialEmotionData {
    stSpecialEmotionData();
    ~stSpecialEmotionData();

    int32_t emotion_id;
    int32_t condition_value;
    // The CN PVF stores a variable integer condition tuple before the two
    // animation paths.  Its gameplay predicate is not guessed here.
    std::vector<int> condition_parameters;
    std::string embossed_animation;
    std::string normal_animation;
    bool first_flag;
    bool second_flag;
    uint8_t reserved_1e[2];
    std::string display_name;
    std::vector<std::string> aliases;
};

struct stEmotionTypeTagsInfo {
    stEmotionTypeTagsInfo();
    ~stEmotionTypeTagsInfo();

    int clear();
    const stSpecialEmotionData* findSpecialEmotionData(int emotion_id) const;

    std::vector<int> emotion_types;
    std::vector<stOneEmotionData> emotion_data;
    std::vector<stSpecialEmotionData> special_emotion_data;
};

int importEmotionTypeTagsScript(const char* filename,
                                stEmotionTypeTagsInfo* info);

#endif  // OLDSRV_OLD_DATA_PVF_ETC_EMOTION_TYPE_TAGS_H_
