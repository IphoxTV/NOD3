#pragma once
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <errno.h>
#define _O_WRONLY O_WRONLY
#define _O_CREAT O_CREAT
#define _O_EXCL O_EXCL
#define _O_BINARY 0
#define _SH_DENYNO 0
#define _S_IREAD 0400
#define _S_IWRITE 0200
typedef int errno_t;
static inline errno_t _sopen_s(int*fd,const char*path,int flags,int share,int mode){(void)share;*fd=open(path,flags,mode);return *fd<0?errno:0;}
static inline FILE* _fdopen(int fd,const char*mode){return fdopen(fd,mode);}
static inline int _close(int fd){return close(fd);}
static inline int _commit(int fd){return fsync(fd);}
static inline int _stricmp(const char*a,const char*b){return strcasecmp(a,b);}
#include <strings.h>
#include <stdlib.h>
static inline long long _strtoi64(const char*s,char**e,int b){return strtoll(s,e,b);}
static inline int _fileno(FILE*f){return fileno(f);}
