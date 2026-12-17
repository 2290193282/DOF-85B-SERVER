#ifndef CN12_EVENT363_POLICY_H
#define CN12_EVENT363_POLICY_H
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
namespace event363 {
enum{kEvent=363,kCommand=678,kNotification=615,kDirect=5,kMail=4,kGoals=9};
struct Token{int kind,value;std::string text;explicit Token(int n):kind(0),value(n){}Token(int k,const std::string&s):kind(k),value(0),text(s){}};
struct Rule{uint32_t job,minimum,threshold[9],item[9];bool valid;Rule();};
bool ParseRule(const std::vector<Token>&,Rule&);
// User-approved: daily direct claims reset at06:00 UTC+8, clear count persists;
// mailed milestones are once per character/campaign, not account-wide.
uint32_t BusinessDay(uint32_t utc_seconds);
uint32_t VisibleMask(uint32_t current_day,uint32_t stored_day,uint32_t direct_mask,uint32_t mail_mask);
bool Eligible(const Rule&,uint32_t selector,uint32_t job,uint32_t level,uint32_t clears,uint32_t claimed_mask);
bool ReadRequestBytes(const uint8_t*,size_t,uint32_t*selector);
std::vector<uint8_t> Notification(uint32_t clears,uint32_t mask);
}
#endif
