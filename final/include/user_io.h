#ifndef USER_IO_H
#define USER_IO_H
/* All persistent paths are UTF-8, including Chinese Windows account names. */
#include <stdio.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
static inline int user_wide(const char *s, wchar_t *w) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, 2048);
}
static inline FILE *user_open(const char *p, const char *mode) {
    wchar_t w[2048], m[2048];
    return user_wide(p,w) && user_wide(mode,m) ? _wfopen(w,m) : NULL;
}
static inline int user_remove(const char *p) { wchar_t w[2048]; return user_wide(p,w) ? _wremove(w) : -1; }
static inline int user_replace(const char *a, const char *b) {
    wchar_t x[2048], y[2048];
    return user_wide(a,x) && user_wide(b,y) && MoveFileExW(x,y,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
static inline int user_mkdir(const char *p) {
    wchar_t w[2048]; return user_wide(p,w) && (CreateDirectoryW(w,NULL) || GetLastError()==ERROR_ALREADY_EXISTS);
}
static inline int64_t user_mtime(const char *p) {
    wchar_t w[2048]; WIN32_FILE_ATTRIBUTE_DATA d;
    if (!user_wide(p,w) || !GetFileAttributesExW(w,GetFileExInfoStandard,&d)) return 0;
    ULARGE_INTEGER t; t.LowPart=d.ftLastWriteTime.dwLowDateTime; t.HighPart=d.ftLastWriteTime.dwHighDateTime;
    return (int64_t)(t.QuadPart/10000000ULL)-11644473600LL;
}
#else
#include <sys/stat.h>
#define user_open fopen
#define user_remove remove
static inline int user_replace(const char *a,const char *b) { return rename(a,b)==0; }
static inline int user_mkdir(const char *p) { struct stat s; return mkdir(p,0700)==0 || stat(p,&s)==0; }
static inline int64_t user_mtime(const char *p) { struct stat s; return stat(p,&s)==0 ? s.st_mtime : 0; }
#endif
static inline int user_exists(const char *p) {
#ifdef _WIN32
    wchar_t w[2048]; return user_wide(p,w)&&GetFileAttributesW(w)!=INVALID_FILE_ATTRIBUTES;
#else
    struct stat s;return stat(p,&s)==0;
#endif
}
static inline int user_copy(const char *a,const char *b) {
    FILE *in=user_open(a,"rb"); if(!in)return 0;
    FILE *out=user_open(b,"wb"); if(!out){fclose(in);return 0;}
    char buf[4096]; size_t n; int ok=1;
    while((n=fread(buf,1,sizeof buf,in))!=0) if(fwrite(buf,1,n,out)!=n){ok=0;break;}
    if(ferror(in))ok=0;
    fclose(in); if(fflush(out)!=0)ok=0; if(fclose(out)!=0)ok=0;
    return ok;
}
/* Preserve the previous backup even when the copy fails midway. */
static inline int user_copy_atomic(const char *source,const char *dest) {
    char temporary[2080];if(snprintf(temporary,sizeof temporary,"%s.tmp",dest)>=(int)sizeof temporary)return 0;
    int ok=user_copy(source,temporary)&&user_replace(temporary,dest);
    if(!ok)user_remove(temporary);
    return ok;
}
#endif
