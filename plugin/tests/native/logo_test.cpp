#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <fcntl.h>
#include <unistd.h>
#include "additive_menu_files.h"
#include "orbeats_branding.h"
static bool fail_write=false,fail_rename=false;
static int open_read(const char*p){return open(p,O_RDONLY);}
static int64_t read_bytes(int fd,void*p,size_t n){return read(fd,p,n);}
static void close_read(int fd){close(fd);}
static BsdAdditive::MenuFileIo kMenuIo={open_read,read_bytes,close_read,malloc,free};
static int log_write(const char*){return 0;}
static int sceKernelOpen(const char*p,int flags,int mode){return open(p,flags,mode);}
static int64_t sceKernelRead(int fd,void*p,size_t n){return read(fd,p,n);}
static int64_t sceKernelWrite(int fd,const void*p,size_t n){return fail_write?-1:write(fd,p,n>4096?4096:n);}
static int sceKernelClose(int fd){return close(fd);}
static int sceKernelRename(const char*a,const char*b){return fail_rename?-1:rename(a,b);}
static int sceKernelUnlink(const char*p){return unlink(p);}
#include "extracted.h"  // additive_read_menu from SongCore, prepare_notification_icon from src/main.cpp
static void put(const char*p,const char*s){FILE*f=fopen(p,"wb");assert(f);assert(fwrite(s,1,strlen(s),f)==strlen(s));fclose(f);}
static std::string get(const char*p){FILE*f=fopen(p,"rb");assert(f);std::string s;char b[4096];size_t n;while((n=fread(b,1,sizeof(b),f)))s.append(b,n);fclose(f);return s;}
int main(int argc,char**argv){
 assert(argc==3);const char*path=argv[1];const char*stage=argv[2];
 assert(additive_read_menu(BsdAdditive::kMenuPack,NULL)==1);
 BsdAdditive::MediaBytes bytes={};assert(additive_read_menu(BsdAdditive::kMenuPack,&bytes)==1);
 assert(bytes.size==OrBeatsBrand::kLogoBytes&&!memcmp(bytes.data,OrBeatsBrand::kLogoPng,bytes.size));
 assert(additive_read_menu(BsdAdditive::kMenuPack,&bytes)==-1);free((void*)bytes.data);
 assert(prepare_notification_icon());assert(get(path)==std::string((const char*)OrBeatsBrand::kLogoPng,OrBeatsBrand::kLogoBytes));
 put(stage,"half written");assert(prepare_notification_icon());assert(get(stage)=="half written"); // Up to date: nothing to write.
 put(path,"old icon");assert(prepare_notification_icon());assert(get(path)!="old icon"&&access(stage,F_OK)!=0); // Replaces both.
 put(path,"old icon");fail_write=true;assert(!prepare_notification_icon());assert(get(path)=="old icon"&&access(stage,F_OK)!=0);
 fail_write=false;fail_rename=true;assert(!prepare_notification_icon());assert(get(path)=="old icon"&&access(stage,F_OK)!=0);
 fail_rename=false;assert(prepare_notification_icon());assert(get(path)==std::string((const char*)OrBeatsBrand::kLogoPng,OrBeatsBrand::kLogoBytes));
 puts("branding copy/partial-write/readback/rename/fallback checks passed");
}
