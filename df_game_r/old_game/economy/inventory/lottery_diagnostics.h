#ifndef OLDSRV_LOTTERY_DIAGNOSTICS_H_
#define OLDSRV_LOTTERY_DIAGNOSTICS_H_

#include <stdint.h>

namespace lottery_diagnostics {

// Observational only. One line per sampled CMD27 operation, process limit64.
// A thread-local scope joins the prototype roll to its caller's commit result;
// unrelated/nested users and standalone prototype calls cannot share a record.
class Scope {
public:
    Scope(uint32_t source_id, int source_type, int character_no, int slot, bool nkpi);
    ~Scope();
    void Reward(uint32_t item_id, int count);
    void Stage(const char* stage, int error);
    void Committed();
    void Observe(uint32_t source_id, unsigned pairs, uint32_t fallback_id,
                 unsigned fallback_count, unsigned long limit, unsigned long roll,
                 bool relative, int picked_id, int picked_count);
private:
    Scope(const Scope&);
    Scope& operator=(const Scope&);
    Scope* previous_;
    bool enabled_, nkpi_, observed_, relative_, committed_;
    unsigned sample_, pairs_, fallback_count_;
    uint32_t source_, fallback_id_, reward_id_;
    int type_, character_, slot_, picked_id_, picked_count_, reward_count_, error_;
    unsigned long limit_, roll_;
    const char* stage_;
};

void ObserveRoll(uint32_t source_id, unsigned pairs, uint32_t fallback_id,
                 unsigned fallback_count, unsigned long limit, unsigned long roll,
                 bool relative, int picked_id, int picked_count);
void Record7036Load(bool nkpi, unsigned value_count, unsigned pairs,
                    uint32_t fallback_id, unsigned fallback_count,
                    bool adapter_used, bool valid);

}  // namespace lottery_diagnostics
#endif
