// Reading library.bin with file descriptor 0, short reads, errors and damage, and reading it again after a song was installed while the game runs.
#include "additive_runtime_library.h"
#include "verified_files.h"
#include <assert.h>
#include <fcntl.h>
#include <map>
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
static std::map<void*,size_t> mapped;static int mappings,fail_mapping;  // fail_mapping: which one from now on.
static int sceKernelMmap(void*,size_t n,int,int,int,int64_t,void** out){if(mode==4||++mappings==fail_mapping)return -12;*out=malloc(n);mapped[*out]=n;return 0;}
static int sceKernelMunmap(void* p,size_t n){assert(mapped.count(p)&&mapped[p]==n);mapped.erase(p);free(p);return 0;}
static struct { void* state; bool usable; bool ready() const { return usable; } } g_loaders;
static int g_probe_contexts[BsdAdditive::kMaxGeneratedLevels];
static char g_left_out[BsdAdditive::kMaxGeneratedLevels][38];
static size_t g_left_out_count;
static const char* gone = "";  // The song whose file is not there.
static int playlists, described, asked;
static bool file_stamp(const char* path, size_t, uint64_t, BsdAdditive::FileStamp*) { return ++asked, !*gone || !strstr(path, gone); }
static void load_playlists() { ++playlists; }
static void describe_songs() { ++described; }
static void log_write(const char*) {}
#include "extracted.h"  // WholeFile, additive_load_library and read_songs_again from SongCore's songs.cpp
static void again() {
 using namespace BsdAdditive;
 mode=0;g_library={};assert(additive_load_library()==1&&g_library.count==3);closes=0;
 char id[3][38];for(int i=0;i<3;++i)strcpy(id[i],g_library.songs[i].id);
 assert(read_songs_again()&&g_library.count==3&&!asked&&playlists==1&&described==1&&closes==1&&mapped.empty()); // Known ones are not even looked at.
 // The last two are new. One of them has no file.
 const auto only_first=[&]{g_library.count=1;asked=0;g_left_out_count=0;gone="";};
 only_first();assert(read_songs_again()&&g_library.count==3&&asked==2&&!strcmp(g_library.songs[0].id,id[0])&&!strcmp(g_library.approved[2],id[2])&&g_library.songs[2].id==g_library.ids[2]);
 only_first();gone=id[1];assert(read_songs_again()&&g_library.count==2&&!strcmp(g_library.songs[1].id,id[2]));
 only_first();strcpy(g_left_out[0],id[2]);g_left_out_count=1;assert(read_songs_again()&&g_library.count==2&&asked==1&&!strcmp(g_library.songs[1].id,id[1])); // Damaged at the start.
 g_library.count=0;g_left_out_count=0;assert(read_songs_again()&&g_library.count==3); // The first songs ever.
 // What can't be read, or a game that keeps its songs in memory, changes nothing.
 only_first();playlists=described=0;
 for(int m=1;m<=4;++m){mode=m;assert(!read_songs_again()&&g_library.count==1&&!strcmp(g_library.songs[0].id,id[0])&&mapped.empty());}
 mode=0;file[30]^=1;assert(!read_songs_again()&&g_library.count==1&&!strcmp(g_library.songs[0].id,id[0])&&mapped.empty());file[30]^=1;
 mappings=0,fail_mapping=2;assert(!read_songs_again()&&mappings==2&&g_library.count==1&&mapped.empty());fail_mapping=0; // The file is read, but there is no memory for the list.
 g_loaders={&mode,false};assert(!read_songs_again()&&g_library.count==1);g_loaders.usable=true;assert(read_songs_again()&&g_library.count==3);g_loaders={};
 assert(playlists==1&&described==1);closes=0;g_library={};
}
int main(int argc,char** argv){assert(argc==2);FILE* f=fopen(argv[1],"rb");assert(f);
 static unsigned char b[BsdAdditive::kLibraryMaxBytes+1];size_t n=fread(b,1,sizeof(b),f);fclose(f);file.assign(b,b+n);
 again();
 mode=0;assert(additive_load_library()==1&&g_library.count==3&&closes==1);
 mode=1;g_library={};assert(additive_load_library()==0&&g_library.count==0&&closes==1); // No list yet: no songs.
 mode=2;g_library={};assert(additive_load_library()==-1&&g_library.count==0&&closes==1);
 mode=3;g_library={};assert(additive_load_library()==-1&&g_library.count==0&&closes==2);
 mode=0;g_library={};file[30]^=1;assert(additive_load_library()==-1&&g_library.count==0&&closes==3);
 file.resize(BsdAdditive::kLibraryMaxBytes+1);assert(additive_load_library()==-1&&closes==4);
 mode=4;assert(additive_load_library()==-1&&closes==5&&mapped.empty());
}
