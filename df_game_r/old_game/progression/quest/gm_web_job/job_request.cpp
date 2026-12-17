#include "old_game/progression/quest/gm_web_job/job_request.h"

#include <cstring>
#include <set>

namespace gm_web_job {
namespace {

bool Nonzero(const Digest& value) {
  for (size_t index = 0; index < sizeof(value.bytes); ++index)
    if (value.bytes[index]) return true;
  return false;
}


void Number(Bytes& bytes, uint64_t value, unsigned count) {
  for (unsigned index = 0; index < count; ++index)
    bytes.push_back(static_cast<uint8_t>(value >> (index * 8u)));
}


void Raw(Bytes& bytes, const void* input, size_t count) {
  const uint8_t* value = static_cast<const uint8_t*>(input);
  bytes.insert(bytes.end(), value, value + count);
}


class Reader {
public:
  explicit Reader(const Bytes& bytes) : bytes_(bytes), position_(0), valid_(true) {}


  uint64_t Number(unsigned count) {
    if (!valid_ || count > 8u || count > bytes_.size() - position_) {
      valid_ = false;
      return 0;
    }
    uint64_t value = 0;
    for (unsigned index = 0; index < count; ++index)
      value |= static_cast<uint64_t>(bytes_[position_++]) << (index * 8u);
    return value;
  }


  bool Raw(void* output, size_t count) {
    if (!valid_ || count > bytes_.size() - position_) {
      valid_ = false;
      return false;
    }
    if (count) std::memcpy(output, &bytes_[position_], count);
    position_ += count;
    return true;
  }


  bool Done() const {
    return valid_ && position_ == bytes_.size();
  }


private:
  const Bytes& bytes_;
  size_t position_;
  bool valid_;
};

}  // namespace

Request::Request() : version(kRequestVersion), authenticated_uid(0), character_no(0),
    server_group(-1), mode(0), closure(0), include_periodic(false) {}


bool ValidRequest(const Request& request) {
  if (request.version != kRequestVersion || !Nonzero(request.job_key) ||
      !Nonzero(request.pvf_hash) || !Nonzero(request.rule_hash) ||
      !request.authenticated_uid || !request.character_no || request.server_group < 0 ||
      request.server_group >= 18 || (request.mode != kSelected && request.mode != kAllApplicable) ||
      request.closure > kBoth || request.selected.size() > kMaximumSelections ||
      request.choices.size() > kMaximumChoices ||
      (request.mode == kSelected ? request.selected.empty() : !request.selected.empty())) return false;
  uint16_t previous = 0;
  for (size_t index = 0; index < request.selected.size(); ++index) {
    if (!request.selected[index] || request.selected[index] >= 30000u || request.selected[index] <= previous)
      return false;
    previous = request.selected[index];
  }
  std::set<uint64_t> choices;
  uint64_t previous_choice = 0;
  for (size_t index = 0; index < request.choices.size(); ++index) {
    const Choice& choice = request.choices[index];
    if (!choice.node_id || choice.node_id >= 30000u || choice.group >= 512u ||
        (choice.kind != kRewardSelection && choice.kind != kPrerequisiteBranch) ||
        (choice.kind == kRewardSelection ? choice.selection < -1 || choice.selection > 32767 :
                                         choice.selection < 0 || choice.selection >= 512)) return false;
    const uint64_t key = (static_cast<uint64_t>(choice.node_id) << 24u) |
                        (static_cast<uint64_t>(choice.kind) << 16u) | choice.group;
    if (!choices.insert(key).second || (index && key <= previous_choice)) return false;
    previous_choice = key;
  }
  return true;
}


bool EncodeRequest(const Request& request, Bytes& bytes) {
  bytes.clear();
  if (!ValidRequest(request)) return false;
  Number(bytes, 0x314a5747u, 4);
  Number(bytes, request.version, 2);
  Raw(bytes, request.job_key.bytes, 32);
  Number(bytes, request.authenticated_uid, 8);
  Number(bytes, request.character_no, 4);
  Number(bytes, static_cast<uint32_t>(request.server_group), 4);
  Raw(bytes, request.pvf_hash.bytes, 32);
  Raw(bytes, request.rule_hash.bytes, 32);
  Number(bytes, request.mode, 1);
  Number(bytes, request.closure, 1);
  Number(bytes, request.include_periodic ? 1u : 0u, 1);
  Number(bytes, request.selected.size(), 2);
  Number(bytes, request.choices.size(), 2);
  for (size_t index = 0; index < request.selected.size(); ++index)
    Number(bytes, request.selected[index], 2);
  for (size_t index = 0; index < request.choices.size(); ++index) {
    const Choice& choice = request.choices[index];
    Number(bytes, choice.node_id, 2);
    Number(bytes, choice.kind, 1);
    Number(bytes, choice.group, 2);
    Number(bytes, static_cast<uint32_t>(choice.selection), 4);
  }
  return bytes.size() <= kMaximumRequestBytes;
}


bool DecodeRequest(const Bytes& bytes, Request& output) {
  if (bytes.empty() || bytes.size() > kMaximumRequestBytes) return false;
  Reader reader(bytes);
  Request request;
  if (reader.Number(4) != 0x314a5747u) return false;
  request.version = static_cast<uint16_t>(reader.Number(2));
  reader.Raw(request.job_key.bytes, 32);
  request.authenticated_uid = reader.Number(8);
  request.character_no = static_cast<uint32_t>(reader.Number(4));
  request.server_group = static_cast<int32_t>(reader.Number(4));
  reader.Raw(request.pvf_hash.bytes, 32);
  reader.Raw(request.rule_hash.bytes, 32);
  request.mode = static_cast<uint8_t>(reader.Number(1));
  request.closure = static_cast<uint8_t>(reader.Number(1));
  const uint8_t periodic = static_cast<uint8_t>(reader.Number(1));
  if (periodic > 1u) return false;
  request.include_periodic = periodic == 1u;
  const uint32_t selections = static_cast<uint32_t>(reader.Number(2));
  const uint32_t choices = static_cast<uint32_t>(reader.Number(2));
  if (selections > kMaximumSelections || choices > kMaximumChoices) return false;
  for (uint32_t index = 0; index < selections; ++index)
    request.selected.push_back(static_cast<uint16_t>(reader.Number(2)));
  for (uint32_t index = 0; index < choices; ++index) {
    Choice choice;
    choice.node_id = static_cast<uint16_t>(reader.Number(2));
    choice.kind = static_cast<uint8_t>(reader.Number(1));
    choice.group = static_cast<uint16_t>(reader.Number(2));
    choice.selection = static_cast<int32_t>(reader.Number(4));
    request.choices.push_back(choice);
  }
  if (!reader.Done() || !ValidRequest(request)) return false;
  Bytes canonical;
  if (!EncodeRequest(request, canonical) || canonical != bytes) return false;
  output = request;
  return true;
}


bool RequestHash(const Request& request, Digest& hash) {
  Bytes bytes;
  return EncodeRequest(request, bytes) && gm_reward_owner::Hash(bytes, hash);
}


bool SameRequestedOwner(const Request& request, const Identity& identity) {
  return ValidRequest(request) && gm_reward_owner::ValidIdentity(identity) &&
      request.authenticated_uid == identity.authenticated_uid &&
      request.character_no == identity.character_no && request.server_group == identity.server_group;
}


}  // namespace gm_web_job
