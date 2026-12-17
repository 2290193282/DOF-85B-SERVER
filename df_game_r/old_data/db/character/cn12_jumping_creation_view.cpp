#include "old_data/db/character/cn12_jumping_creation_view.h"
#include <zlib.h>
#include <cstring>
#include <map>
#include <set>
#include <sstream>
namespace cn12_jumping_creation_store {
namespace {
uint32_t U32(const uint8_t*p){uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(p[i])<<(i*8);return v;}
void Put(uint8_t*p,uint32_t v,unsigned n){for(unsigned i=0;i<n;++i)p[i]=static_cast<uint8_t>(v>>(i*8));}
std::string N(uint32_t v){std::ostringstream s;s<<v;return s.str();}
bool Num(const std::string&s,uint32_t*out){if(!out||s.empty()||s.size()>10)return false;uint64_t n=0;for(size_t i=0;i<s.size();++i){if(s[i]<'0'||s[i]>'9')return false;n=n*10+unsigned(s[i]-'0');if(n>UINT32_MAX)return false;}*out=static_cast<uint32_t>(n);return true;}
std::string Hex(const std::string&s){static const char h[]="0123456789abcdef";std::string out;out.reserve(s.size()*2);for(size_t i=0;i<s.size();++i){unsigned c=static_cast<unsigned char>(s[i]);out+=h[c>>4];out+=h[c&15];}return "UNHEX('"+out+"')";}
bool Index(const Bytes&b,std::map<uint32_t,Bytes>*out,std::vector<uint32_t>*order){
 if(!out||!order||b.size()!=kViewBytes)return false;
 for(unsigned i=0;i<kViewSlots;++i){const uint8_t*p=&b[i*kViewEntryBytes];uint32_t id=U32(p);if(!id)continue;
  if(out->count(id))return false;(*out)[id]=Bytes(p,p+kViewEntryBytes);order->push_back(id);
 }return true;
}
}
bool DecodeView(const std::string&in,Bytes*out){
 if(!out||in.size()>8192)return false;Bytes result(kViewBytes,0);if(in.empty()){out->swap(result);return true;}
 if(in.size()<5)return false;uint32_t size=U32(reinterpret_cast<const uint8_t*>(in.data()))&0x3fffffffu;
 if(size!=kViewBytes&&size!=148u*kViewSlots)return false;Bytes raw(size,0);uLongf count=size;
 if(uncompress(&raw[0],&count,reinterpret_cast<const Bytef*>(in.data()+4),in.size()-4)!=Z_OK||count!=size)return false;
 if(size==kViewBytes)result.swap(raw);
 else for(unsigned i=0;i<kViewSlots;++i){const uint8_t*src=&raw[i*148];uint8_t*dst=&result[i*156];std::memcpy(dst,src,120);std::memcpy(dst+128,src+120,28);}
 std::map<uint32_t,Bytes> index;std::vector<uint32_t>order;if(!Index(result,&index,&order))return false;out->swap(result);return true;
}
bool EncodeView(const Bytes&raw,std::string*out){
 if(!out||raw.size()!=kViewBytes)return false;std::map<uint32_t,Bytes>index;std::vector<uint32_t>order;if(!Index(raw,&index,&order))return false;
 uLongf size=compressBound(kViewBytes);std::string b(size+4,'\0');Put(reinterpret_cast<uint8_t*>(&b[0]),kViewBytes,4);
 if(compress2(reinterpret_cast<Bytef*>(&b[4]),&size,&raw[0],raw.size(),Z_DEFAULT_COMPRESSION)!=Z_OK)return false;b.resize(size+4);out->swap(b);return true;
}
bool MergeReadyView(Database&db,const Routes&r,uint32_t account,AccountCreationLease&lease,const Bytes*incoming,Bytes*out){
 if(!account||!out||!r.Valid()||!lease.StillOwned())return false;
 const std::string table="`"+r.game_schema+"`.`charac_view`",info="`"+r.game_schema+"`.`charac_info`";Rows rows;
 if(!db.Query("SELECT IFNULL(info,'') FROM "+table+" WHERE m_id="+N(account)+" LIMIT 2",1,&rows)||!lease.StillOwned()||rows.size()>1)return false;
 std::string old;if(!rows.empty()){if(rows[0].size()!=1)return false;old=rows[0][0];}
 Bytes stored;if(!DecodeView(old,&stored))return false;
 std::map<uint32_t,Bytes> prior,offered;std::vector<uint32_t>order,incoming_order;
 if(!Index(stored,&prior,&order))return false;
 if(incoming&&!Index(*incoming,&offered,&incoming_order))return false;
 if(!db.Query("SELECT charac_no,charac_name,job,grow_type,lev,UNIX_TIMESTAMP(create_time) FROM "+info+" WHERE m_id="+N(account)+" AND delete_flag=0 AND cn12_creation_ready=1 ORDER BY charac_no",6,&rows)||!lease.StillOwned()||rows.size()>kViewSlots)return false;
 std::map<uint32_t,Bytes> active;std::vector<uint32_t>active_order;
 for(size_t i=0;i<rows.size();++i){const Row&v=rows[i];uint32_t id=0,job=0,grow=0,level=0,created=0;
  if(v.size()!=6||!Num(v[0],&id)||!id||active.count(id)||v[1].empty()||v[1].size()>19||v[1].find('\0')!=std::string::npos||!Num(v[2],&job)||job>=13||!Num(v[3],&grow)||grow>255||!Num(v[4],&level)||!level||level>85||!Num(v[5],&created))return false;
  Bytes entry(kViewEntryBytes,0);if(offered.count(id))entry=offered[id];else if(prior.count(id))entry=prior[id];
  Put(&entry[0],id,4);std::memset(&entry[4],0,20);std::memcpy(&entry[4],v[1].data(),v[1].size());entry[24]=static_cast<uint8_t>(job);entry[25]=static_cast<uint8_t>(grow);Put(&entry[26],level,2);Put(&entry[144],created,4);
  active[id]=entry;active_order.push_back(id);
 }
 Bytes result(kViewBytes,0);std::set<uint32_t>used;unsigned slot=0;
 // Incoming order is the current user's explicit order when supplied. A
 // stale snapshot still cannot omit newly published active characters.
 const std::vector<uint32_t>&preferred=incoming?incoming_order:order;
 for(unsigned pass=0;pass<2;++pass){const std::vector<uint32_t>&ids=pass?active_order:preferred;for(size_t i=0;i<ids.size();++i){uint32_t id=ids[i];if(!active.count(id)||!used.insert(id).second)continue;if(slot>=kViewSlots)return false;std::memcpy(&result[slot++*kViewEntryBytes],&active[id][0],kViewEntryBytes);}}
 std::string compressed;if(!EncodeView(result,&compressed))return false;
 if(compressed!=old){uint64_t affected=0;if(!lease.StillOwned()||!db.Execute("INSERT INTO "+table+" (m_id,info) SELECT "+N(account)+","+Hex(compressed)+" FROM DUAL WHERE "+lease.GuardPredicate()+" ON DUPLICATE KEY UPDATE info=VALUES(info)",&affected)||!lease.StillOwned())return false;}
 if(!db.Query("SELECT IFNULL(info,'') FROM "+table+" WHERE m_id="+N(account)+" LIMIT 2",1,&rows)||!lease.StillOwned()||rows.size()!=1||rows[0].size()!=1||rows[0][0]!=compressed)return false;
 out->swap(result);return true;
}
bool PersistentViewPublisher::PublishReady(const Plan&p,uint32_t id,AccountCreationLease&lease){
 Bytes out;if(!MergeReadyView(db_,routes_,p.account_id,lease,0,&out))return false;
 for(unsigned i=0;i<kViewSlots;++i)if(U32(&out[i*kViewEntryBytes])==id)return true;return false;
}
}
