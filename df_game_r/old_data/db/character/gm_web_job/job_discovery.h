#ifndef CN12_GM_WEB_JOB_DISCOVERY_H_
#define CN12_GM_WEB_JOB_DISCOVERY_H_

#include "old_data/db/character/gm_web_job/job_reader.h"

namespace gm_web_job_db {
enum { kAuditJobFinished = 100, kAuditJobRejected = 101, kDiscoveryCandidates = 16 };
struct DiscoveryFacts {
  gm_web_job::Identity owner;
  bool found;
  gm_web_job::Digest job_key;
  gm_web_job::Digest request_hash;
  DiscoveryFacts();
};
gm_web_job::Result DiscoverJob(MySQL*, const gm_web_job::Identity&, const Configuration&, DiscoveryFacts&,
    const gm_web_job::Digest& after = gm_web_job::Digest());
bool EncodeDiscovery(const DiscoveryFacts&, gm_web_job::Bytes&);
bool DecodeDiscovery(const gm_web_job::Bytes&, DiscoveryFacts&);
}  // namespace gm_web_job_db
#endif
