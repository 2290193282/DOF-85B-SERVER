#pragma once
#define major(value) (((value)>>8)&0xff)
#define minor(value) ((value)&0xff)
#define makedev(a,b) (((a)<<8)|(b))
