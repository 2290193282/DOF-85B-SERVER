#include "old_game/economy/equipment/cn_rental_catalog.h"
#include "old_data/PVF/common/rdar_script.h"

#include <climits>
#include <algorithm>
#include <sstream>

namespace cn_rental {
const char kCatalogPath[] = "etc/chnrentsystem/rentsysteminfo.etc";

namespace {
const unsigned int kMaximumTokens = 65536;
const char* const kJobTags[] = {
    "[swordman]", "[fighter]", "[gunner]", "[mage]", "[priest]",
    "[at gunner]", "[thief]", "[at fighter]", "[at mage]",
    "[demonic swordman]", "[creator mage]", "[at swordman]", "[knight]"
};

class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens)
        : tokens_(tokens), at_(0) {}
    bool Parse(Catalog& out) {
        if (tokens_.empty() || tokens_.size() > kMaximumTokens)
            return Fail("empty or oversized token stream");
        std::set<std::string> singletons;
        while (at_ < tokens_.size()) {
            std::string tag;
            if (!Text(Token::Type, tag)) return false;
            if (tag != "[group]" && !singletons.insert(tag).second)
                return Fail("duplicate top-level tag");
            if (tag == "[limit point]") {
                if (!Int(1, INT_MAX, out.limit_points)) return false;
            } else if (tag == "[discount rentalprice]") {
                if (!Int(0, 100, out.discount_percent)) return false;
            } else if (tag == "[discount charge event]") {
                if (!Int(0, 1, out.discount_charge_event)) return false;
            } else if (tag == "[point charge]") {
                bool proper = false, gold = false;
                while (!AtType("[/point charge]")) {
                    std::string mode;
                    if (!Text(Token::String, mode)) return false;
                    if (mode == "pdungeon" && !proper) {
                        proper = true;
                        if (!Int(0, INT_MAX, out.proper_dungeon_points)) return false;
                    } else if (mode == "gold" && !gold) {
                        gold = true;
                        if (!Int(1, INT_MAX, out.gold_per_point)) return false;
                    } else return Fail("unknown or duplicate charge mode");
                }
                ++at_;
                if (!proper || !gold) return Fail("missing charge mode");
            } else if (tag == "[except dungeon]") {
                while (!AtType("[/except dungeon]")) {
                    int dungeon = 0;
                    if (!Int(1, INT_MAX, dungeon)) return false;
                    if (!out.except_dungeons.insert(dungeon).second)
                        return Fail("duplicate excluded dungeon");
                }
                ++at_;
            } else if (tag == "[section]") {
                while (!AtType("[/section]")) {
                    Section row;
                    int count = 0;
                    if (!Int(0, 255, row.id) ||
                        !Int(1, 255, row.minimum_level) ||
                        !Int(1, 255, row.max_selected_total) ||
                        !Int(1, 16, count)) return false;
                    for (int i = 0; i < count; ++i) {
                        int limit = 0;
                        if (!Int(1, 255, limit)) return false;
                        row.package_selection_limits.push_back(limit);
                    }
                    if (!out.sections.empty() &&
                        (row.minimum_level <= out.sections.back().minimum_level ||
                         row.id <= out.sections.back().id))
                        return Fail("duplicate or unsorted section");
                    // Current CMD805's one-item request is verified only with
                    // one selectable package. Refuse future multi-select PVFs.
                    if (row.max_selected_total != 1 || count != 1 ||
                        row.package_selection_limits[0] != 1)
                        return Fail("unsupported multi-package or multi-selection section");
                    out.sections.push_back(row);
                    if (out.sections.size() > 32) return Fail("too many sections");
                }
                ++at_;
            } else if (tag == "[group]") {
                if (!ParseGroup(out)) return false;
            } else return Fail("unknown top-level tag");
        }
        const char* required[] = {"[limit point]", "[discount rentalprice]",
            "[discount charge event]", "[point charge]", "[except dungeon]", "[section]"};
        for (unsigned int i = 0; i < sizeof(required)/sizeof(required[0]); ++i)
            if (!singletons.count(required[i])) return Fail("missing top-level tag");
        if (out.sections.empty() || out.groups.empty()) return Fail("missing rental catalogue");
        for (std::map<uint32_t, Group>::const_iterator it = out.groups.begin();
             it != out.groups.end(); ++it) {
            bool found = false;
            for (unsigned int i = 0; i < out.sections.size(); ++i)
                if (out.sections[i].id == it->second.section) found = true;
            if (!found) return Fail("group references unknown section");
        }
        out.ready = true;
        return true;
    }
    std::string Error() const {
        std::ostringstream message;
        message << reason_ << " at token " << at_;
        return message.str();
    }
private:
    bool ParseGroup(Catalog& out) {
        Group row;
        std::string job;
        if (!Text(Token::String, job)) return false;
        row.job = JobFromTag(job);
        if (row.job < 0) return Fail("unknown job selector");
        if (!Int(0, 255, row.section)) return false;
        std::set<int> item_ids;
        while (!AtType("[/group]")) {
            if (!AtType("[package selection]")) return Fail("missing package selection tag");
            ++at_;
            std::vector<RentalEntry> package;
            while (!AtType("[/package selection]")) {
                RentalEntry entry;
                std::string grows;
                if (!Int(1, INT_MAX, entry.item_id) ||
                    !Int(0, INT_MAX, entry.point_price) ||
                    !Text(Token::String, grows)) return false;
                if (!item_ids.insert(entry.item_id).second) return Fail("duplicate item in group");
                if (grows.size() > 1024) return Fail("oversized recommendation string");
                if (!grows.empty()) {
                    std::string::size_type start = 0;
                    while (start <= grows.size()) {
                        const std::string::size_type end = grows.find(',', start);
                        const std::string value = grows.substr(start, end == std::string::npos ? end : end-start);
                        if (value.empty()) return Fail("empty recommendation entry");
                        entry.recommended_grow_names.push_back(value);
                        if (end == std::string::npos) break;
                        start = end + 1;
                    }
                }
                package.push_back(entry);
                if (package.size() > 1024) return Fail("oversized package");
            }
            ++at_;
            if (package.empty()) return Fail("empty package");
            row.packages.push_back(package);
            if (row.packages.size() != 1) return Fail("unsupported multi-package group");
        }
        ++at_;
        if (row.packages.empty()) return Fail("empty group");
        if (!out.groups.insert(std::make_pair(GroupKey(row.job, row.section), row)).second)
            return Fail("duplicate group key");
        return out.groups.size() <= 416 || Fail("too many groups");
    }
    bool AtType(const char* value) const {
        return at_ < tokens_.size() && tokens_[at_].kind == Token::Type && tokens_[at_].text == value;
    }
    bool Text(Token::Kind kind, std::string& value) {
        if (at_ == tokens_.size() || tokens_[at_].kind != kind)
            return Fail("unexpected string/tag or truncated stream");
        value = tokens_[at_++].text;
        return true;
    }
    bool Int(int minimum, int maximum, int& value) {
        if (at_ == tokens_.size() || tokens_[at_].kind != Token::Integer)
            return Fail("unexpected integer or truncated stream");
        value = tokens_[at_++].integer;
        return (value >= minimum && value <= maximum) || Fail("integer outside bounds");
    }
    bool Fail(const char* reason) { reason_ = reason; return false; }
    const std::vector<Token>& tokens_;
    std::size_t at_;
    std::string reason_;
};

// This target's legacy CItem ABI has no equipment-effect prohibition member.
// Read only that PVF rule into the rental owner instead of adding an ABI field
// or assuming every future version of a rental item forbids the operation.
bool ReadEquipmentEffectRestriction(const std::string& path, bool* forbidden) {
    if (!forbidden || !loadRDARScriptFile("", path.c_str())) return false;
    bool inside=false,seen=false,valid=true;
    *forbidden=false;
    unsigned int count=0;
    for (;;) {
        int integer=0;float real=0;std::string text;
        const DNFLEX_TOKEN type=ScanAll(&integer,&real,&text);
        if (type==DNF_TOK_EOF) { if (inside) valid=false; break; }
        if (type==DNF_TOK_ERROR || ++count>65536) {valid=false;break;}
        if (type==DNF_TOK_TYPE) {
            if (text=="[impossible contents]") {
                if (seen||inside) {valid=false;break;}
                inside=true;seen=true;
            } else if (inside) {
                if (text!="[/impossible contents]") {valid=false;break;}
                inside=false;
            }
        } else if (inside) {
            if (type!=DNF_TOK_STRING) {valid=false;break;}
            if (text=="equipment effect chn") *forbidden=true;
        }
    }
    unloadRDARScriptFile();
    return valid;
}

bool ImportEquipmentRules(Catalog& catalog) {
    std::set<int> ids;
    for (std::map<uint32_t,Group>::const_iterator g=catalog.groups.begin();g!=catalog.groups.end();++g)
        for (unsigned int p=0;p<g->second.packages.size();++p)
            for (unsigned int i=0;i<g->second.packages[p].size();++i)
                ids.insert(g->second.packages[p][i].item_id);
    if (!loadRDARScriptFile("", "equipment/equipment.lst")) return false;
    std::map<int,std::string> paths;
    bool valid=true;
    unsigned int count=0;
    for (;;) {
        int id=0;float real=0;std::string path;
        const DNFLEX_TOKEN id_type=ScanAll(&id,&real,&path);
        if (id_type==DNF_TOK_EOF) break;
        if ((id_type!=DNF_TOK_DECIMAL&&id_type!=DNF_TOK_HEXADECIMAL)||id<=0||++count>262144) {valid=false;break;}
        int ignored=0;
        if (ScanAll(&ignored,&real,&path)!=DNF_TOK_STRING) {valid=false;break;}
        if (!ids.count(id)) continue;
        std::replace(path.begin(),path.end(),'\\','/');
        if (path.empty()||path.size()>512||path[0]=='/'||path.find(':')!=std::string::npos||
            path.find("..")!=std::string::npos||path.size()<4||path.substr(path.size()-4)!=".equ"||
            !paths.insert(std::make_pair(id,"equipment/"+path)).second) {valid=false;break;}
    }
    unloadRDARScriptFile();
    if (!valid||paths.size()!=ids.size()) return false;
    for (std::map<int,std::string>::const_iterator i=paths.begin();i!=paths.end();++i) {
        bool forbidden=false;
        if (!ReadEquipmentEffectRestriction(i->second,&forbidden)) return false;
        if (forbidden) catalog.forbidden_equipment_effects.insert(i->first);
    }
    catalog.equipment_rules_loaded=true;
    return true;
}
}  // namespace

Catalog::Catalog() : ready(false), equipment_rules_loaded(false), limit_points(0), discount_percent(0),
    discount_charge_event(0), proper_dungeon_points(0), gold_per_point(0) {}

int JobFromTag(const std::string& tag) {
    for (unsigned int i = 0; i < sizeof(kJobTags)/sizeof(kJobTags[0]); ++i)
        if (tag == kJobTags[i]) return static_cast<int>(i);
    return -1;
}

uint32_t GroupKey(int job, int section) {
    if (job < 0 || job >= 13 || section < 0 || section > 255) return UINT32_MAX;
    return (static_cast<uint32_t>(section) << 16) | static_cast<uint32_t>(job);
}

const Section* Catalog::FindSection(int level) const {
    if (!ready || level <= 0 || level > 255) return 0;
    for (std::vector<Section>::const_reverse_iterator it=sections.rbegin(); it!=sections.rend(); ++it)
        if (level >= it->minimum_level) return &*it;
    return 0;
}

const RentalEntry* Catalog::FindEntry(int job, int level, int item_id,
                                     uint32_t* group_key, unsigned int* package_index) const {
    const Section* section = FindSection(level);
    if (!section || job < 0 || job >= 13 || item_id <= 0) return 0;
    const uint32_t key = GroupKey(job, section->id);
    std::map<uint32_t, Group>::const_iterator group = groups.find(key);
    if (group == groups.end()) return 0;
    for (unsigned int p=0; p<group->second.packages.size(); ++p)
        for (unsigned int i=0; i<group->second.packages[p].size(); ++i)
            if (group->second.packages[p][i].item_id == item_id) {
                if (group_key) *group_key = key;
                if (package_index) *package_index = p;
                return &group->second.packages[p][i];
            }
    return 0;
}

bool Catalog::IsRentalItem(int item_id) const {
    if (!ready || item_id <= 0) return false;
    for (std::map<uint32_t, Group>::const_iterator g=groups.begin(); g!=groups.end(); ++g)
        for (unsigned int p=0; p<g->second.packages.size(); ++p)
            for (unsigned int i=0; i<g->second.packages[p].size(); ++i)
                if (g->second.packages[p][i].item_id == item_id) return true;
    return false;
}

bool Catalog::ForbidsEquipmentEffect(int item_id) const {
    return IsRentalItem(item_id) &&
        (!equipment_rules_loaded || forbidden_equipment_effects.count(item_id)!=0);
}

bool ParseCatalog(const std::vector<Token>& tokens, Catalog* output, std::string* error) {
    if (!output) { if (error) *error="null catalogue output"; return false; }
    *output = Catalog();
    Catalog candidate;
    Parser parser(tokens);
    if (!parser.Parse(candidate)) { if (error) *error=parser.Error(); return false; }
    *output = candidate;
    if (error) error->clear();
    return true;
}

bool ImportCatalog(Catalog* output, std::string* error) {
    if (!output) { if (error) *error="null catalogue output"; return false; }
    *output = Catalog();
    if (!loadRDARScriptFile("", kCatalogPath)) {
        if (error) *error="cannot load rental PVF catalogue";
        return false;
    }
    std::vector<Token> tokens;
    bool valid = true;
    for (;;) {
        int integer=0; float real=0; std::string text;
        const DNFLEX_TOKEN type=ScanAll(&integer, &real, &text);
        if (type == DNF_TOK_EOF) break;
        if (tokens.size() >= kMaximumTokens) { valid=false; break; }
        if (type == DNF_TOK_DECIMAL || type == DNF_TOK_HEXADECIMAL)
            tokens.push_back(Token(integer));
        else if (type == DNF_TOK_TYPE) tokens.push_back(Token(Token::Type,text));
        else if (type == DNF_TOK_STRING) tokens.push_back(Token(Token::String,text));
        else { valid=false; break; }
    }
    unloadRDARScriptFile();
    if (!valid) { if (error) *error="unsupported or oversized rental PVF token stream"; return false; }
    Catalog candidate;
    if (!ParseCatalog(tokens, &candidate, error)) return false;
    if (!ImportEquipmentRules(candidate)) {
        if (error) *error="missing or malformed rental equipment PVF rules";
        return false;
    }
    *output=candidate;
    return true;
}

bool CanAddPoints(int current, int amount, int cap, int* after) {
    if (cap <= 0 || current < 0 || current > cap || amount <= 0 || amount > cap-current) return false;
    if (after) *after=current+amount;
    return true;
}

bool GoldChargeCost(int amount, int gold_per_point, int* total) {
    if (amount <= 0 || gold_per_point <= 0 || amount > INT_MAX/gold_per_point) return false;
    if (total) *total=amount*gold_per_point;
    return true;
}

bool ResetLeaseDeadline(int now, int* deadline) {
    if (now <= 0 || now > INT_MAX-kLeaseSeconds) return false;
    if (deadline) *deadline=now+kLeaseSeconds;
    return true;
}

bool RentalPointCost(const Catalog& catalog, const RentalEntry& entry,
                     bool event_318_active, int* cost) {
    if (!catalog.ready || entry.point_price < 0 || catalog.discount_percent < 0 || catalog.discount_percent > 100)
        return false;
    int value=entry.point_price;
    if (event_318_active && catalog.discount_percent != 0)
        value=static_cast<int>(static_cast<int64_t>(value)*(100-catalog.discount_percent)/100);
    if (cost) *cost=value;
    return true;
}
}  // namespace cn_rental
