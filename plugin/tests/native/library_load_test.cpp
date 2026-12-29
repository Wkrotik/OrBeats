// Reading library.bin with file descriptor 0, short reads, errors and damage.
#include "additive_runtime_library.h"
#include <assert.h>
#include <fcntl.h>
#include <vector>
#include <stdlib.h>
#include <algorithm>
static BsdAdditive::RuntimeLibrary g_library;
static std::vector<unsigned char> file;static size_t offset;static int mode,closes;
static int sceKernelOpen(const char* p,int,int){assert(!strcmp(p,BsdAdditive::kLibraryPath));offset=0;
 return mode==1?(int)0x80020002:mode==2?-5:0;}
static int64_t sceKernelRead(int fd,void* out,size_t n){assert(fd==0);if(mode==3)return -5;
 n=std::min(n,std::min((size_t)37,file.size()-offset));memcpy(out,file.data()+offset,n);offset+=n;return n;}
static int sceKernelClose(int fd){assert(fd==0);++closes;return 0;}
static void* mapped=NULL;static size_t mapped_size=0;
static int sceKernelMmap(void*,size_t n,int,int,int,int64_t,void** out){assert(!mapped);if(mode==4)return -12;mapped_size=n;return *out=mapped=malloc(n),0;}
static int sceKernelMunmap(void* p,size_t n){assert(p&&p==mapped&&n==mapped_size);free(p);mapped=NULL;return 0;}
#include "extracted.h"  // WholeFile and additive_load_library from SongCore's songs.cpp
int main(int argc,char** argv){assert(argc==2);FILE* f=fopen(argv[1],"rb");assert(f);
 static unsigned char b[BsdAdditive::kLibraryMaxBytes+1];size_t n=fread(b,1,sizeof(b),f);fclose(f);file.assign(b,b+n);
 mode=0;assert(additive_load_library()==1&&g_library.count==3&&closes==1);
 mode=1;g_library={};assert(additive_load_library()==0&&g_library.count==0&&closes==1); // No list yet: no songs.
 mode=2;g_library={};assert(additive_load_library()==-1&&g_library.count==0&&closes==1);
 mode=3;g_library={};assert(additive_load_library()==-1&&g_library.count==0&&closes==2);
 mode=0;g_library={};file[30]^=1;assert(additive_load_library()==-1&&g_library.count==0&&closes==3);
 file.resize(BsdAdditive::kLibraryMaxBytes+1);assert(additive_load_library()==-1&&closes==4);
 mode=4;assert(additive_load_library()==-1&&closes==5&&!mapped);
}
