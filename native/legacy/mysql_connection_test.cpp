#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "windows_mysql_api.hpp"
int main(){
    const char* password=std::getenv("DNF_TEST_SQL_PASSWORD");
    if(!password)return 2;
    MYSQL* db=mysql_init(nullptr);if(!db)return 3;
    if(!mysql_real_connect(db,"127.0.0.1","dnf12win",password,"d_taiwan",3306,nullptr,0)){
        std::fprintf(stderr,"native MySQL connection failed: %u %s\n",mysql_errno(db),mysql_error(db));mysql_close(db);return 1;
    }
    if(mysql_get_client_version()!=60111||!db->net.vio||!db->server_version||db->protocol_version!=10||db->status!=MYSQL_STATUS_READY||!mysql_thread_id(db)){
        std::fprintf(stderr,"handle ABI: client=%lu vio=%d version=%d protocol=%u status=%d connection=%lu sizeofMYSQL=%u\n",mysql_get_client_version(),db->net.vio!=nullptr,db->server_version!=nullptr,db->protocol_version,static_cast<int>(db->status),mysql_thread_id(db),static_cast<unsigned>(sizeof(MYSQL)));return 4;
    }
    if(mysql_query(db,"SELECT CAST(18446744073709551615 AS UNSIGNED) AS test_number, 'native' AS test_text, NULL AS test_null"))return 5;
    MYSQL_RES* result=mysql_store_result(db);if(!result||mysql_num_fields(result)!=3||mysql_num_rows(result)!=1)return 6;
    MYSQL_FIELD* fields=mysql_fetch_fields(result);MYSQL_ROW row=mysql_fetch_row(result);unsigned long* lengths=mysql_fetch_lengths(result);
    if(!fields||!row||!lengths||std::strcmp(fields[0].name,"test_number")||std::strcmp(fields[1].name,"test_text")||std::strcmp(fields[2].name,"test_null")||fields[0].type!=MYSQL_TYPE_LONGLONG||std::strcmp(row[0],"18446744073709551615")||std::strcmp(row[1],"native")||row[2]||lengths[0]!=20||lengths[1]!=6||lengths[2]!=0)return 7;
    mysql_free_result(result);
    if(mysql_query(db,"SELECT COUNT(*) FROM dnf_event_info WHERE start_date <> '0000-00-00'"))return 8;
    result=mysql_store_result(db);if(!result||mysql_num_fields(result)!=1)return 9;mysql_free_result(result);
    my_bool disabled=0;if(mysql_options(db,MYSQL_OPT_RECONNECT,&disabled)||db->reconnect)return 10;
    std::printf("Native Connector/C 6.1.11 connected to MySQL %s; handle/field/row ABI, zero-date schedule and reconnect pin passed\n",mysql_get_server_info(db));mysql_close(db);return 0;
}
