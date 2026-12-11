/* NOD3 shared typed-IR C11 execution support (macro A).
 * Semantics match the supported GP36 PE64 subset, not full General.
 * Packed logical text layout: uint64 length followed by bytes.
 * Ownership: immutable strings, process lifetime, nominal 64 MiB budget.
 */
#ifndef NOD3_IR36_C11_RUNTIME_H
#define NOD3_IR36_C11_RUNTIME_H
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#include <errno.h>
#endif
#define N3C_SAFE INT64_C(9007199254740991)
#define N3C_CAP 32768u
#define N3C_BUDGET (64u*1024u*1024u)
typedef struct { uint64_t len; unsigned char data[]; } N3CText;
typedef struct { uint64_t len; unsigned char data[512]; } N3CTextLiteral;
static size_t n3c_allocated = 0;
static void n3c_fail(void){ exit(2); }
/* Literal structs and flexible-array heap blocks share a wire layout.
 * Read through memcpy/unsigned char to avoid incompatible-struct aliasing.
 */
static uint64_t n3c_len(const N3CText* p){
    uint64_t n=0;memcpy(&n,p,sizeof(n));return n;
}
static const unsigned char* n3c_bytes(const N3CText* p){
    return ((const unsigned char*)p)+sizeof(uint64_t);
}
static N3CText* n3c_alloc(size_t n){
    if(n < sizeof(uint64_t) || n > N3C_BUDGET ||
       n3c_allocated > N3C_BUDGET-n)n3c_fail();
    N3CText* p=(N3CText*)calloc(1,n);
    if(!p)n3c_fail();
    n3c_allocated+=n;
    return p;
}
static int64_t n3c_add(int64_t a,int64_t b){
    if((b>0&&a>N3C_SAFE-b)||(b<0&&a< -N3C_SAFE-b))n3c_fail();
    return a+b;
}
static int64_t n3c_sub(int64_t a,int64_t b){
    if((b<0&&a>N3C_SAFE+b)||(b>0&&a< -N3C_SAFE+b))n3c_fail();
    return a-b;
}
static int64_t n3c_mul(int64_t a,int64_t b){
    int64_t aa=a<0?-a:a, bb=b<0?-b:b;
    if(bb!=0&&aa>N3C_SAFE/bb)n3c_fail();
    return a*b;
}
static int64_t n3c_div(int64_t a,int64_t b){
    if(b==0||a%b!=0)n3c_fail();
    return a/b;
}
static int64_t n3c_mod(int64_t a,int64_t b){
    if(b==0)n3c_fail();
    return a%b;
}
static int64_t n3c_neg(int64_t a){return -a;}
static N3CText* n3c_string(int64_t value) {
    if(!value)n3c_fail();
    return (N3CText*)(intptr_t)value;
}
static int64_t n3c_concat(int64_t left,int64_t right){
    const N3CText* a=n3c_string(left),*b=n3c_string(right);
    uint64_t an=n3c_len(a),bn=n3c_len(b);
    if(an>=N3C_CAP||bn>=N3C_CAP||an+bn>=N3C_CAP)n3c_fail();
    size_t n=(size_t)(an+bn);
    N3CText* p=n3c_alloc(n+8u);
    p->len=n;
    if(an)memcpy(p->data,n3c_bytes(a),(size_t)an);
    if(bn)memcpy(p->data+an,n3c_bytes(b),(size_t)bn);
    return (int64_t)(intptr_t)p;
}
static int64_t n3c_text_eq(int64_t left,int64_t right){
    const N3CText* a=n3c_string(left),*b=n3c_string(right);
    uint64_t n=n3c_len(a);
    return n==n3c_len(b) && memcmp(n3c_bytes(a),n3c_bytes(b),(size_t)n)==0;
}
static void n3c_stdout_write(const void* bytes,size_t len){
#if defined(_WIN32)
    HANDLE h=GetStdHandle(STD_OUTPUT_HANDLE);
    if(h==NULL||h==INVALID_HANDLE_VALUE||len>UINT32_MAX)n3c_fail();
    DWORD written=0;
    if(!WriteFile(h,bytes,(DWORD)len,&written,NULL)||written!=len)n3c_fail();
#else
    const unsigned char* p=(const unsigned char*)bytes;
    while(len){
        ssize_t n=write(STDOUT_FILENO,p,len);
        if(n<=0)n3c_fail();
        len-=(size_t)n;p+=n;
    }
#endif
}
static void n3c_print_int(int64_t value){
    char buf[64];int n=snprintf(buf,sizeof(buf),"%lld\n",(long long)value);
    if(n<0||(size_t)n>=sizeof(buf))n3c_fail();
    n3c_stdout_write(buf,(size_t)n);
}
static void n3c_print_text(int64_t value){
    const N3CText* t=n3c_string(value);
    n3c_stdout_write(n3c_bytes(t),(size_t)n3c_len(t));
    n3c_stdout_write("\n",1);
}
static int64_t n3c_read_stdin(void){
    N3CText* p=n3c_alloc(N3C_CAP+8u);
#if defined(_WIN32)
    HANDLE h=GetStdHandle(STD_INPUT_HANDLE);
    DWORD n=0;
    if(h==NULL||h==INVALID_HANDLE_VALUE||
       !ReadFile(h,p->data,N3C_CAP,&n,NULL)||n>=N3C_CAP)n3c_fail();
    p->len=n;
#else
    ssize_t n=read(STDIN_FILENO,p->data,N3C_CAP);
    if(n<0||(size_t)n>=N3C_CAP)n3c_fail();
    p->len=(size_t)n;
#endif
    return (int64_t)(intptr_t)p;
}
static int64_t n3c_read_text(const char* path){
#if defined(_WIN32)
    HANDLE h=CreateFileA(path,GENERIC_READ|GENERIC_WRITE,0,NULL,
                         OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)n3c_fail();
    DWORD len=GetFileSize(h,NULL);
    if(len>=N3C_CAP){CloseHandle(h);n3c_fail();}
    N3CText* p=n3c_alloc((size_t)len+8u);
    p->len=len;
    DWORD got=0;
    BOOL ok=ReadFile(h,p->data,len,&got,NULL);
    BOOL closed=CloseHandle(h);
    if(!ok||!closed||got!=len)n3c_fail();
#else
    FILE* f=fopen(path,"rb+");
    if(!f)f=fopen(path,"wb+");
    if(!f)n3c_fail();
    if(fseek(f,0,SEEK_END))n3c_fail();
    long len=ftell(f);
    if(len<0||len>=N3C_CAP||fseek(f,0,SEEK_SET))n3c_fail();
    N3CText* p=n3c_alloc((size_t)len+8u);
    p->len=(size_t)len;
    if(fread(p->data,1,(size_t)len,f)!=(size_t)len||fclose(f))n3c_fail();
#endif
    return (int64_t)(intptr_t)p;
}
static void n3c_write_text(const char* path,int64_t value,int append){
    const N3CText* p=n3c_string(value);
    uint64_t len=n3c_len(p);
    const unsigned char* bytes=n3c_bytes(p);
#if defined(_WIN32)
    char temp[256];
    const char* target=path;
    if(!append){
        int n=snprintf(temp,sizeof(temp),"%s.tmp",path);
        if(n<0||(size_t)n>=sizeof(temp))n3c_fail();
        target=temp;
    }
    HANDLE h=CreateFileA(target,append?FILE_APPEND_DATA:GENERIC_WRITE,0,NULL,
                         append?OPEN_ALWAYS:CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)n3c_fail();
    DWORD written=0;
    BOOL ok=WriteFile(h,bytes,(DWORD)len,&written,NULL);
    BOOL closed=CloseHandle(h);
    if(!ok||!closed||written!=len)n3c_fail();
    if(!append&&!MoveFileExA(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        DeleteFileA(temp);n3c_fail();
    }
#else
    if(!append){
        char temp[256];
        int n=snprintf(temp,sizeof(temp),"%s.tmp",path);
        if(n<0||(size_t)n>=sizeof(temp))n3c_fail();
        FILE* f=fopen(temp,"wb");
        if(!f)n3c_fail();
        if(fwrite(bytes,1,(size_t)len,f)!=(size_t)len||
           fflush(f)||fclose(f)||rename(temp,path))n3c_fail();
    }else{
        FILE* f=fopen(path,"ab");
        if(!f)n3c_fail();
        if(fwrite(bytes,1,(size_t)len,f)!=(size_t)len||fclose(f))n3c_fail();
    }
#endif
}
static int64_t n3c_state_load(const char* path){
#if defined(_WIN32)
    HANDLE h=CreateFileA(path,GENERIC_READ|GENERIC_WRITE,0,NULL,
                         OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)n3c_fail();
    DWORD len=GetFileSize(h,NULL), got=0;
    int64_t value=0;
    if(len!=0&&len!=8){CloseHandle(h);n3c_fail();}
    BOOL ok=TRUE;
    if(len==8)ok=ReadFile(h,&value,8,&got,NULL);
    BOOL closed=CloseHandle(h);
    if(!ok||!closed||(len==8&&got!=8)||value>N3C_SAFE||value< -N3C_SAFE)n3c_fail();
    return value;
#else
    FILE* f=fopen(path,"rb+");
    if(!f)f=fopen(path,"wb+");
    if(!f)n3c_fail();
    int64_t value=0;size_t n=fread(&value,1,8,f);
    int extra=fgetc(f);
    if(fclose(f)||extra!=EOF||(n!=0&&n!=8)||value>N3C_SAFE||value< -N3C_SAFE)n3c_fail();
    return value;
#endif
}
static void n3c_state_save(const char* path,int64_t value){
    if(value>N3C_SAFE||value< -N3C_SAFE)n3c_fail();
    char temp[256];
    int n=snprintf(temp,sizeof(temp),"%s.tmp",path);
    if(n<0||(size_t)n>=sizeof(temp))n3c_fail();
#if defined(_WIN32)
    HANDLE h=CreateFileA(temp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)n3c_fail();
    DWORD written=0;
    BOOL ok=WriteFile(h,&value,8,&written,NULL);
    BOOL closed=CloseHandle(h);
    if(!ok||!closed||written!=8||!MoveFileExA(temp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))n3c_fail();
#else
    FILE* f=fopen(temp,"wb");
    if(!f||fwrite(&value,1,8,f)!=8||fflush(f)||fclose(f)||rename(temp,path))n3c_fail();
#endif
}
#endif
