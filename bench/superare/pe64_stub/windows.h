#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
typedef void* HANDLE; typedef void* HMODULE; typedef void* HWND;
typedef unsigned long DWORD; typedef unsigned int UINT; typedef int BOOL;
typedef long LONG; typedef unsigned long ULONG; typedef unsigned short WORD;
typedef unsigned char BYTE; typedef char CHAR; typedef wchar_t WCHAR;
typedef const char* LPCSTR; typedef char* LPSTR; typedef const wchar_t* LPCWSTR; typedef wchar_t* LPWSTR;
typedef void* LPVOID; typedef const void* LPCVOID; typedef size_t SIZE_T;
typedef struct { DWORD LowPart; LONG HighPart; } LARGE_INTEGER_PART;
typedef union { struct { DWORD LowPart; LONG HighPart; }; long long QuadPart; } LARGE_INTEGER;
typedef struct { DWORD dwLowDateTime; DWORD dwHighDateTime; } FILETIME;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime; FILETIME ftLastAccessTime; FILETIME ftLastWriteTime; DWORD nFileSizeHigh; DWORD nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime; FILETIME ftLastAccessTime; FILETIME ftLastWriteTime; DWORD nFileSizeHigh; DWORD nFileSizeLow; DWORD dwReserved0; DWORD dwReserved1; char cFileName[260]; char cAlternateFileName[14]; } WIN32_FIND_DATAA;
typedef struct { DWORD dwVolumeSerialNumber; DWORD nFileIndexHigh; DWORD nFileIndexLow; } BY_HANDLE_FILE_INFORMATION;
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define OPEN_ALWAYS 4
#define FILE_ATTRIBUTE_NORMAL 128
#define FILE_ATTRIBUTE_DIRECTORY 16
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8
#define STD_INPUT_HANDLE ((DWORD)-10)
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define CP_UTF8 65001
#define MB_ERR_INVALID_CHARS 8
#define WC_ERR_INVALID_CHARS 128
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ALREADY_EXISTS 183
#define ERROR_FILE_EXISTS 80
#define MAX_PATH 260
static inline HANDLE CreateFileA(const char*a,DWORD b,DWORD c,void*d,DWORD e,DWORD f,HANDLE g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return INVALID_HANDLE_VALUE;}
static inline HANDLE CreateFileW(const wchar_t*a,DWORD b,DWORD c,void*d,DWORD e,DWORD f,HANDLE g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return INVALID_HANDLE_VALUE;}
static inline BOOL CloseHandle(HANDLE h){(void)h;return 1;}
static inline DWORD GetCurrentProcessId(void){return 1;}
static inline DWORD GetModuleFileNameA(HMODULE m,char*b,DWORD c){(void)m;ssize_t n=readlink("/proc/self/exe",b,c-1);if(n<0){if(c)b[0]=0;return 0;}b[n]=0;return (DWORD)n;}
static inline BOOL MoveFileExA(const char*a,const char*b,DWORD c){(void)c;return rename(a,b)==0;}
static inline BOOL DeleteFileA(const char*a){return remove(a)==0;}
static inline DWORD GetLastError(void){return 0;}
static inline BOOL GetFileInformationByHandle(HANDLE h,BY_HANDLE_FILE_INFORMATION*i){(void)h;(void)i;return 0;}
static inline BOOL GetFileAttributesExA(const char*a,int b,void*c){(void)a;(void)b;(void)c;return 0;}
static inline BOOL GetFileAttributesExW(const wchar_t*a,int b,void*c){(void)a;(void)b;(void)c;return 0;}
#define GetFileExInfoStandard 0
static inline int MultiByteToWideChar(UINT a,DWORD b,const char*c,int d,wchar_t*e,int f){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;return 0;}
static inline int WideCharToMultiByte(UINT a,DWORD b,const wchar_t*c,int d,char*e,int f,const char*g,int*h){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h;return 0;}
static inline void Sleep(DWORD ms){(void)ms;}
static inline BOOL QueryPerformanceCounter(LARGE_INTEGER*i){i->QuadPart=0;return 1;}
static inline BOOL QueryPerformanceFrequency(LARGE_INTEGER*i){i->QuadPart=1000000;return 1;}
typedef unsigned long long SOCKET;
#define INVALID_SOCKET ((SOCKET)-1)
#define SOCKET_ERROR -1
