#ifndef CN12_GM_WEB_NATIVE_SAVE_BRIDGE_H_
#define CN12_GM_WEB_NATIVE_SAVE_BRIDGE_H_

#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_game/progression/quest/gm_web_job/native_hooks.h"

#include <map>

namespace gm_web_job {

class NativeSaveLiveGate : public gm_legacy_save_ack::LiveGate {
public:
  NativeSaveLiveGate(Owner&, NativeHooks&);
  bool RegisterNormalLoad(CUser*, const Identity&);
  virtual bool Current(CUser*, Identity&) const;
  virtual void Confirmed(CUser*, uint32_t matching_kind_mask,
                         const gm_legacy_save_ack::Ticket&);
  virtual void Deferred(CUser*, uint32_t kind_mask, bool uncertain);

private:
  Owner& owner_;
  NativeHooks& hooks_;
  std::map<CUser*, uint64_t> deferred_epochs_;
};

bool ConfigureNativeSaveBridge(NativeSaveLiveGate&);
bool RegisterNativeLegacySaveOwner(CUser*, const Identity&);

} // namespace gm_web_job
#endif
