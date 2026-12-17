#pragma once
#include "glibc_abi.hpp"
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <climits>
namespace dnf { namespace tss {
namespace calendar {
inline long long days(int year,unsigned month,unsigned day){year-=month<=2;int era=(year>=0?year:year-399)/400;unsigned y=year-era*400;unsigned d=(153*(month+(month>2?-3:9))+2)/5+day-1;return era*146097ll+y*365+y/4-y/100+d-719468;}
inline void civil(long long value,int& year,unsigned& month,unsigned& day){value+=719468;long long era=(value>=0?value:value-146096)/146097;unsigned d=static_cast<unsigned>(value-era*146097),y=(d-d/1460+d/36524-d/146096)/365;year=static_cast<int>(y+era*400);unsigned doy=d-(365*y+y/4-y/100),m=(5*doy+2)/153;day=doy-(153*m+2)/5+1;month=m+(m<10?3:-9);year+=month<=2;}
inline int weekday(long long value){return static_cast<int>(((value+4)%7+7)%7);}
struct Parser{
    GlibcTm& out;bool year_seen=false,month_seen=false,day_seen=false,yday_seen=false,weekday_seen=false,hour12=false;
    int century=-1,short_year=-1,meridian=-1,week=-1,week_type=0,iso_year=INT_MIN;
    explicit Parser(GlibcTm& value):out(value){}
    static bool number(const char*& text,int& value,int low,int high,unsigned width){while(std::isspace(static_cast<unsigned char>(*text)))++text;if(!std::isdigit(static_cast<unsigned char>(*text)))return false;value=0;for(unsigned n=0;n<width&&std::isdigit(static_cast<unsigned char>(*text));++n)value=value*10+(*text++-'0');return value>=low&&value<=high;}
    static bool literal_name(const char*& text,const char* name){unsigned n=0;for(;name[n];++n)if(!text[n]||std::tolower(static_cast<unsigned char>(text[n]))!=std::tolower(static_cast<unsigned char>(name[n])))return false;text+=n;return true;}
    static int name(const char*& text,const char* const* full,const char* const* brief,unsigned count){for(unsigned i=0;i<count;++i){const char* p=text;if(literal_name(p,full[i])){text=p;return i;}}for(unsigned i=0;i<count;++i){const char* p=text;if(literal_name(p,brief[i])){text=p;return i;}}return -1;}
    const char* parse(const char* text,const char* format){
        static const char* const months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
        static const char* const short_months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
        static const char* const weekdays[]={"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
        static const char* const short_days[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        for(;*format;++format){if(std::isspace(static_cast<unsigned char>(*format))){while(std::isspace(static_cast<unsigned char>(*text)))++text;continue;}if(*format!='%'){if(*text++!=*format)return nullptr;continue;}++format;if(*format=='E'||*format=='O')++format;int value=0;const char* expanded=nullptr;
            switch(*format){
            case '%':if(*text++!='%')return nullptr;break;
            case 'n':case 't':while(std::isspace(static_cast<unsigned char>(*text)))++text;break;
            case 'Y':if(!number(text,value,0,9999,4))return nullptr;out.year=value-1900;year_seen=true;century=short_year=-1;break;
            case 'C':if(!number(text,century,0,99,2))return nullptr;year_seen=true;break;
            case 'y':if(!number(text,short_year,0,99,2))return nullptr;year_seen=true;break;
            case 'm':if(!number(text,value,1,12,2))return nullptr;out.mon=value-1;month_seen=true;break;
            case 'd':case 'e':if(!number(text,out.mday,1,31,2))return nullptr;day_seen=true;break;
            case 'H':case 'k':if(!number(text,out.hour,0,23,2))return nullptr;hour12=false;break;
            case 'I':case 'l':if(!number(text,out.hour,1,12,2))return nullptr;hour12=true;break;
            case 'M':if(!number(text,out.min,0,59,2))return nullptr;break;
            case 'S':if(!number(text,out.sec,0,60,2))return nullptr;break;
            case 'j':if(!number(text,value,1,366,3))return nullptr;out.yday=value-1;yday_seen=true;break;
            case 'w':if(!number(text,out.wday,0,6,1))return nullptr;weekday_seen=true;break;
            case 'u':if(!number(text,value,1,7,1))return nullptr;out.wday=value%7;weekday_seen=true;break;
            case 'a':case 'A':value=name(text,weekdays,short_days,7);if(value<0)return nullptr;out.wday=value;weekday_seen=true;break;
            case 'b':case 'B':case 'h':value=name(text,months,short_months,12);if(value<0)return nullptr;out.mon=value;month_seen=true;break;
            case 'p':{const char* p=text;if(literal_name(p,"AM"))meridian=0;else if(literal_name(p,"PM"))meridian=1;else return nullptr;text=p;break;}
            case 'F':expanded="%Y-%m-%d";break;
            case 'D':case 'x':expanded="%m/%d/%y";break;
            case 'R':expanded="%H:%M";break;
            case 'T':case 'X':expanded="%H:%M:%S";break;
            case 'r':expanded="%I:%M:%S %p";break;
            case 'c':expanded="%a %b %e %H:%M:%S %Y";break;
            case 'U':case 'W':if(!number(text,week,0,53,2))return nullptr;week_type=*format;break;
            case 'V':if(!number(text,week,1,53,2))return nullptr;week_type='V';break;
            case 'G':if(!number(text,iso_year,0,9999,4))return nullptr;break;
            case 'g':if(!number(text,iso_year,0,99,2))return nullptr;iso_year+=iso_year<=68?2000:1900;break;
            case 'z':{if(*text=='Z'){out.gmtoff=0;++text;break;}int sign=*text=='-'?-1:(*text=='+'?1:0);if(!sign)return nullptr;++text;int hour,minute;if(!number(text,hour,0,23,2))return nullptr;if(*text==':')++text;if(!number(text,minute,0,59,2))return nullptr;out.gmtoff=sign*(hour*3600+minute*60);break;}
            case 'Z':{const char* begin=text;while(std::isalpha(static_cast<unsigned char>(*text))||*text=='_'||*text=='/'||*text=='+'||*text=='-')++text;if(text==begin)return nullptr;break;}
            case 's':{char* end;long long seconds=std::strtoll(text,&end,10);if(end==text||seconds<INT32_MIN||seconds>INT32_MAX)return nullptr;std::time_t t=static_cast<std::time_t>(seconds);auto local=std::localtime(&t);if(!local)return nullptr;out.sec=local->tm_sec;out.min=local->tm_min;out.hour=local->tm_hour;out.mday=local->tm_mday;out.mon=local->tm_mon;out.year=local->tm_year;out.wday=local->tm_wday;out.yday=local->tm_yday;out.isdst=local->tm_isdst;text=end;year_seen=month_seen=day_seen=true;break;}
            default:return nullptr;
            }
            if(expanded){text=parse(text,expanded);if(!text)return nullptr;}
        }return text;
    }
    void finish(){
        if(short_year>=0)out.year=short_year+(century>=0?century*100-1900:(short_year<=68?100:0));else if(century>=0)out.year=century*100-1900;
        if(hour12)out.hour=out.hour%12+(meridian>0?12:0);
        int year=out.year+1900;long long day=0;bool derive=false;
        if(week>=0&&weekday_seen&&(year_seen||iso_year!=INT_MIN)){
            if(week_type=='V'){if(iso_year==INT_MIN)iso_year=year;long long jan4=days(iso_year,1,4);day=jan4-(weekday(jan4)+6)%7+(week-1)*7+(out.wday+6)%7;}
            else{long long jan1=days(year,1,1);int first=week_type=='U'?(7-weekday(jan1))%7:(7-(weekday(jan1)+6)%7)%7;day=jan1+first+(week-1)*7+(week_type=='U'?out.wday:(out.wday+6)%7);}
            int y;unsigned m,d;civil(day,y,m,d);out.year=y-1900;out.mon=m-1;out.mday=d;year=y;derive=true;
        }else if(year_seen&&month_seen&&day_seen){day=days(year,out.mon+1,out.mday);derive=true;}
        else if(year_seen&&yday_seen){day=days(year,1,1)+out.yday;int y;unsigned m,d;civil(day,y,m,d);out.mon=m-1;out.mday=d;derive=true;}
        else if(year_seen){day=days(year,out.mon+1,out.mday);derive=true;}
        if(derive){out.yday=static_cast<int>(day-days(year,1,1));out.wday=weekday(day);}
    }
};
}
inline char* ParseCalendarTime(const char* text,const char* format,GlibcTm* output){if(!text||!format||!output)return nullptr;calendar::Parser parser(*output);const char* result=parser.parse(text,format);if(result)parser.finish();return const_cast<char*>(result);}
} }
