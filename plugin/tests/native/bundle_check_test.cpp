// Every song file is read and checked before the pack is added; one bad file must not add a partial pack.
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <string.h>
#include <vector>
#include <fcntl.h>
#include <stdio.h>
namespace BsdAdditive {
struct ReviewedSong {const char* path;size_t bytes;uint64_t fnv;};

static const ReviewedSong kReviewedSongs[]={
 {"expected proof path0",5,UINT64_C(0xa430d84680aabd0b)},
 {"expected proof path1",5,UINT64_C(0x4f59ff5e730c8af3)}};
inline uint64_t probe_fnv_update(uint64_t state,const unsigned char* bytes,size_t n) {
    for(size_t i=0;i<n;++i) state=(state^bytes[i])*UINT64_C(1099511628211);
    return state;
}}
static std::vector<unsigned char> bytes[2];
static size_t offset=0;static int opens[2]={0,0},current=-1,read_error=-1,closes=0;static bool live=false;
static int sceKernelOpen(const char* p,int flags,int mode){
 assert(!live&&flags==O_RDONLY&&mode==0);
 current=!strcmp(p,BsdAdditive::kReviewedSongs[0].path)?0:1;
 assert(!strcmp(p,BsdAdditive::kReviewedSongs[current].path));offset=0;
 if(opens[current]>=0)live=true;return opens[current];
}
static int64_t sceKernelRead(int fd,void* dest,size_t n){
 assert(live&&fd==0&&n==262144);if(read_error==current)return -5;
 if(offset==bytes[current].size())return 0;
 size_t take=bytes[current].size()-offset;if(take>2)take=2;
 memcpy(dest,bytes[current].data()+offset,take);offset+=take;return take;
}
static int sceKernelClose(int fd){assert(live&&fd==0);live=false;++closes;return 0;}
static struct {size_t count=2;BsdAdditive::ReviewedSong songs[2]={BsdAdditive::kReviewedSongs[0],BsdAdditive::kReviewedSongs[1]};} g_library;
template<typename Check> static int verified_once(const char*,size_t,uint64_t,Check check){return check();}  // Nothing is known yet.
#include "extracted.h"  // additive_one_file_state and additive_probe_file_state from src/main.cpp
int main(){
 opens[0]=opens[1]=(int)0x80020002;assert(additive_probe_file_state()==0&&closes==0);
 opens[0]=-9;assert(additive_probe_file_state()==-1&&closes==0);
 opens[0]=opens[1]=0;bytes[0]={'h','e','l','l','o'};bytes[1]={'w','o','r','l','d'};
 assert(additive_probe_file_state()==1&&closes==2&&!live);
 for(int i=0;i<2;++i){
  closes=0;opens[i]=(int)0x80020002;assert(additive_probe_file_state()==-1&&closes==1&&!live);opens[i]=0;
  closes=0;auto good=bytes[i];bytes[i][0]='x';assert(additive_probe_file_state()==-1&&closes==i+1&&!live);bytes[i]=good;
  closes=0;bytes[i].pop_back();assert(additive_probe_file_state()==-1&&closes==i+1&&!live);bytes[i]=good;
  closes=0;bytes[i].push_back('!');assert(additive_probe_file_state()==-1&&closes==i+1&&!live);bytes[i]=good;
  closes=0;read_error=i;assert(additive_probe_file_state()==-1&&closes==i+1&&!live);read_error=-1;
 }
 puts("file gate fd0/short reads/full digest/truncation/corruption/oversize/errors pass");
}
