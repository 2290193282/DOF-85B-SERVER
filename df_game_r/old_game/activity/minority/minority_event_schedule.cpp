#include "old_game/activity/minority/minority_event_schedule.h"

#include <limits.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

#include "old_game/activity/minority/minority_event_state.h"

namespace activity {
namespace minority {
namespace {

bool IsCommentOrEmpty(const std::string& line) {
    const std::string::size_type first =
        line.find_first_not_of(" \t\r\n");
    return first == std::string::npos || line[first] == '#';
}

bool ParseUnsignedDecimal(const std::string& text,
                          uint64_t maximum,
                          uint64_t* output) {
    if (!output || text.empty()) return false;
    uint64_t value = 0u;
    for (std::string::const_iterator digit = text.begin();
         digit != text.end(); ++digit) {
        if (*digit < '0' || *digit > '9') return false;
        const uint64_t next = static_cast<uint64_t>(*digit - '0');
        if (value > (maximum - next) / 10u) return false;
        value = value * 10u + next;
    }
    *output = value;
    return true;
}

bool IsValidEntry(const MinorityEventScheduleEntry& entry) {
    return entry.schedule_id != 0u && entry.server_group >= 0 &&
           entry.server_group <
               minority_event_db::kMaximumServerGroupCount &&
           entry.event_round != 0u && entry.random_seed != 0u &&
           entry.prepare_at != 0u &&
           entry.prepare_at < entry.voting_at &&
           entry.voting_at < entry.result_at;
}

bool ScheduleLess(const MinorityEventScheduleEntry& left,
                  const MinorityEventScheduleEntry& right) {
    if (left.server_group != right.server_group) {
        return left.server_group < right.server_group;
    }
    if (left.prepare_at != right.prepare_at) {
        return left.prepare_at < right.prepare_at;
    }
    return left.schedule_id < right.schedule_id;
}

}  // namespace

MinorityEventScheduleEntry::MinorityEventScheduleEntry()
    : schedule_id(0u),
      prepare_at(0u),
      voting_at(0u),
      result_at(0u),
      server_group(-1),
      random_seed(0u),
      event_round(0u),
      reserved() {}

bool LoadMinorityEventSchedule(
    const char* filename,
    std::vector<MinorityEventScheduleEntry>* output) {
    if (!filename || !filename[0] || !output) return false;
    std::ifstream stream(filename);
    if (!stream.is_open()) return false;

    std::vector<MinorityEventScheduleEntry> candidate;
    std::string line;
    while (std::getline(stream, line)) {
        if (IsCommentOrEmpty(line)) continue;

        std::string schedule_id_text;
        std::string server_group_text;
        std::string event_round_text;
        std::string random_seed_text;
        std::string prepare_at_text;
        std::string voting_at_text;
        std::string result_at_text;
        std::string trailing;
        std::istringstream fields(line);
        if (!(fields >> schedule_id_text >> server_group_text >>
              event_round_text >> random_seed_text >> prepare_at_text >>
              voting_at_text >> result_at_text) || (fields >> trailing)) {
            return false;
        }

        uint64_t schedule_id = 0u;
        uint64_t server_group = 0u;
        uint64_t event_round = 0u;
        uint64_t random_seed = 0u;
        uint64_t prepare_at = 0u;
        uint64_t voting_at = 0u;
        uint64_t result_at = 0u;
        if (!ParseUnsignedDecimal(schedule_id_text, UINT64_MAX,
                                  &schedule_id) ||
            !ParseUnsignedDecimal(server_group_text, INT_MAX,
                                  &server_group) ||
            !ParseUnsignedDecimal(event_round_text, UCHAR_MAX,
                                  &event_round) ||
            !ParseUnsignedDecimal(random_seed_text, UINT_MAX,
                                  &random_seed) ||
            !ParseUnsignedDecimal(prepare_at_text, UINT64_MAX,
                                  &prepare_at) ||
            !ParseUnsignedDecimal(voting_at_text, UINT64_MAX,
                                  &voting_at) ||
            !ParseUnsignedDecimal(result_at_text, UINT64_MAX,
                                  &result_at)) {
            return false;
        }

        MinorityEventScheduleEntry entry;
        entry.schedule_id = schedule_id;
        entry.server_group = static_cast<int32_t>(server_group);
        entry.event_round = static_cast<uint8_t>(event_round);
        entry.random_seed = static_cast<uint32_t>(random_seed);
        entry.prepare_at = prepare_at;
        entry.voting_at = voting_at;
        entry.result_at = result_at;
        if (!IsValidEntry(entry)) return false;
        candidate.push_back(entry);
    }
    if (!stream.eof() || candidate.empty()) return false;

    std::sort(candidate.begin(), candidate.end(), ScheduleLess);
    for (size_t index = 1u; index < candidate.size(); ++index) {
        const MinorityEventScheduleEntry& previous = candidate[index - 1u];
        const MinorityEventScheduleEntry& current = candidate[index];
        if (previous.server_group == current.server_group &&
            (previous.schedule_id >= current.schedule_id ||
             previous.prepare_at >= current.prepare_at ||
             previous.result_at >= current.prepare_at)) {
            return false;
        }
    }

    output->swap(candidate);
    return true;
}

bool SelectMinorityEventSchedule(
    const std::vector<MinorityEventScheduleEntry>& schedules,
    int32_t server_group,
    uint64_t now,
    MinorityEventScheduleEntry* output) {
    if (!output || server_group < 0 ||
        server_group >= minority_event_db::kMaximumServerGroupCount ||
        now == 0u) {
        return false;
    }
    const MinorityEventScheduleEntry* selected = 0;
    for (std::vector<MinorityEventScheduleEntry>::const_iterator entry =
             schedules.begin();
         entry != schedules.end(); ++entry) {
        if (entry->server_group == server_group &&
            entry->prepare_at <= now &&
            (!selected || entry->prepare_at > selected->prepare_at)) {
            selected = &*entry;
        }
    }
    if (!selected) return false;
    *output = *selected;
    return true;
}

bool BuildMinorityEventScheduleControl(
    const pvf::minority::MinorityEventScript& script,
    const MinorityEventScheduleEntry& schedule,
    minority_event_db::ScheduleControlRequest* output) {
    if (!output || !IsValidEntry(schedule)) return false;

    MinorityEventState state;
    if (!state.BeginRound(script, schedule.event_round,
                          schedule.random_seed) ||
        state.offers().size() !=
            static_cast<size_t>(minority_event_db::kQuestionCount)) {
        return false;
    }

    minority_event_db::ScheduleControlRequest candidate;
    memset(&candidate, 0, sizeof(candidate));
    candidate.magic = minority_event_db::kScheduleControlMagic;
    candidate.version = minority_event_db::kMessageVersion;
    candidate.server_group = schedule.server_group;
    candidate.schedule_id = schedule.schedule_id;
    candidate.event_round = schedule.event_round;
    candidate.random_seed = schedule.random_seed;
    candidate.reward_item_id = state.reward_item_id();
    candidate.reward_item_count = state.reward_item_count();
    candidate.reward_stipulation = state.reward_stipulation();
    candidate.prepare_at = schedule.prepare_at;
    candidate.voting_at = schedule.voting_at;
    candidate.result_at = schedule.result_at;
    for (int sequence = 0;
         sequence < minority_event_db::kQuestionCount; ++sequence) {
        const QuestionOffer& offer =
            state.offers()[static_cast<size_t>(sequence)];
        minority_event_db::QuestionSnapshot& question =
            candidate.questions[sequence];
        question.question_sequence = offer.question_sequence;
        question.question_id = offer.sub_question_id;
        for (int selection = 0;
             selection < minority_event_db::kSelectionCount; ++selection) {
            question.selection_ids[selection] =
                offer.selection_ids[selection];
        }
    }
    if (!minority_event_db::IsValidScheduleControlRequest(candidate)) {
        return false;
    }
    *output = candidate;
    return true;
}

}  // namespace minority
}  // namespace activity
