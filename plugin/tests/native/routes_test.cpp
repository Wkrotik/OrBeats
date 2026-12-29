// The two asset routes: own songs go to their bundle, everything else is passed on untouched.
#include "additive_song_packs.h"
#include "additive_runtime_library.h"
#include "sample_songs.h"
#include <assert.h>
#include <map>
#include <string>
#include <vector>
#include <stdio.h>
using namespace BsdAdditive;
struct Detour { void* original; };
#define Detour_Stub(d,type,...) (reinterpret_cast<type>((d)->original))(__VA_ARGS__)
static Api g_additive_api = {};
static RuntimeLibrary g_library;
static Detour g_probe_load_detour, g_probe_check_detour;
static bool active=false;
static int additive_probe_active(){return active;}
static int log_write(const char*){return 1;}
static std::map<void*,std::u16string> strings;
static std::vector<char*> allocated;
static std::map<uint32_t,void*> handles;
static uint32_t serial=0;
static int news=0,fail_new=0,root_calls=0,fail_root=0;
static void* make(const char* s){
 if(++news==fail_new)return NULL;
 char* p=new char[8];allocated.push_back(p);std::u16string v;
 for(;*s;++s)v.push_back(*s);strings[p]=v;return p;
}
static int32_t length(void* s){return strings.at(s).size();}
static const uint16_t* chars(void* s){return (const uint16_t*)strings.at(s).data();}
static uint32_t root(void* p,bool pin){assert(pin);if(++root_calls==fail_root)return 0;handles[++serial]=p;return serial;}
static void release(uint32_t h){assert(handles.erase(h)==1);}
static bool equals(void* p,const char* s){return ascii_equals(g_additive_api,p,s);}
static void *seen_self,*seen_id,*seen_path,*seen_asset;
static uintptr_t seen_cancel;static const void* seen_method;
static void* result=(void*)0x123abc;
static int calls=0;
static void* original_load(void* self,void* id,void* path,void* asset,uintptr_t cancel,const void* method){
 ++calls;seen_self=self;seen_id=id;seen_path=path;seen_asset=asset;seen_cancel=cancel;seen_method=method;return result;
}
static void* original_check(void* self,void* id,void* path,uintptr_t cancel,const void* method){
 ++calls;seen_self=self;seen_id=id;seen_path=path;seen_cancel=cancel;seen_method=method;return result;
}
#include "extracted.h"  // additive_probe_load and additive_probe_check from SongCore's songs.cpp
int main(){
 g_library.count=2;for(size_t i=0;i<2;++i)g_library.songs[i]=kReviewedSongs[i];g_additive_api.string_new=make;g_additive_api.string_length=length;g_additive_api.string_chars=chars;
 g_additive_api.gchandle_new=root;g_additive_api.gchandle_free=release;
 g_probe_load_detour.original=(void*)original_load;g_probe_check_detour.original=(void*)original_check;
 void* own=make(kProbeLevelId),*stock=make("100bills"),*path=make("original path"),*asset=make("original asset");
 void* self=(void*)0x987;const void* method=(void*)0xdead;uintptr_t token=0xf123abcd;
 // OFF and other IDs are passed through bit-for-bit; no allocation.
 for(int on=0;on<2;++on){active=on;int n=news;
  assert(additive_probe_load(self,on?stock:own,path,asset,token,method)==result);
  assert(seen_path==path&&seen_asset==asset&&seen_cancel==token&&seen_method==method);
  assert(seen_self==self&&seen_id==(on?stock:own)&&news==n&&handles.empty());
  assert(additive_probe_check(self,on?stock:own,path,token,method)==result);
  assert(seen_path==path&&seen_cancel==token&&seen_method==method&&news==n&&handles.empty());}
 active=true;
 assert(additive_probe_load(self,own,path,asset,token,method)==result);
 assert(equals(seen_path,kProbePath)&&equals(seen_asset,kProbeAsset));
 assert(seen_id==own&&seen_self==self&&seen_cancel==token&&seen_method==method&&handles.empty());
 assert(additive_probe_check(self,own,path,token,method)==result);
 assert(equals(seen_path,kProbePath)&&seen_cancel==token&&handles.empty());
 // Every allocation/root failure forwards ORIGINAL args, real result; no leaks.
 for(int n=1;n<=2;++n){fail_new=news+n;
  assert(additive_probe_load(self,own,path,asset,token,method)==result);
  assert(seen_path==path&&seen_asset==asset&&seen_cancel==token&&handles.empty());fail_new=0;}
 for(int n=1;n<=2;++n){fail_root=root_calls+n;
  assert(additive_probe_load(self,own,path,asset,token,method)==result);
  assert(seen_path==path&&seen_asset==asset&&seen_cancel==token&&handles.empty());fail_root=0;}
 fail_new=news+1;assert(additive_probe_check(self,own,path,token,method)==result);
 assert(seen_path==path&&handles.empty());fail_new=0;
 fail_root=root_calls+1;assert(additive_probe_check(self,own,path,token,method)==result);
 assert(seen_path==path&&handles.empty());fail_root=0;
 result=NULL;assert(additive_probe_load(self,own,path,asset,token,method)==NULL);assert(handles.empty());
 // Different own ID gets a DIFFERENT route; never match prefix-only/lookalikes.
 result=(void*)0x123abc;void* second=make(kReviewedSongs[1].id);
 for(void* id: {own,second,own}){
  const ReviewedSong* p=library_song(g_library,g_additive_api,id);assert(p);
  assert(additive_probe_load(self,id,path,asset,token,method)==result);
  assert(equals(seen_path,p->path)&&equals(seen_asset,p->asset)&&seen_id==id&&seen_cancel==token&&seen_method==method);
  assert(additive_probe_check(self,id,path,token,method)==result&&equals(seen_path,p->path)&&handles.empty());
 }
 for(const char* name: {"bsd_additive_376607927402e50fcf6ab89f_extra","bsd_additive_unreviewed",""}){
  void* id=make(name);int n=news;assert(additive_probe_load(self,id,path,asset,token,method)==result);
  assert(seen_path==path&&seen_asset==asset&&news==n&&seen_id==id&&handles.empty());
 }
 active=false;assert(additive_probe_check(self,second,path,token,method)==result&&seen_path==path);
 assert(calls==23);
 for(char* p:allocated)delete[] p;
 puts("real wrapper passthrough, cancellation, async result and allocation/root checks passed");
}
