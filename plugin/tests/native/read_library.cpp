// read_library <library.bin> <1 valid | 0 damaged> [folder with the songs' files]
// Prints what the plugin sees. The app's tests use it on the files that the app writes.
#include "additive_runtime_library.h"
#include <assert.h>
#include <stdio.h>
#include "playlists.h"
#include "source_identity.h"
#include "settings.h"
using namespace BsdAdditive;
// The game opens a song only when size and checksum are the ones in the list.
static void check_file(const char* folder,const char* path,size_t bytes,uint64_t fnv){
 char name[600];const char* start=strstr(path,"/additive/");assert(start);snprintf(name,sizeof(name),"%s/%s",folder,start+10);
 FILE* f=fopen(name,"rb");assert(f);uint64_t hash=UINT64_C(14695981039346656037);size_t all=0;
 static unsigned char part[65536];for(size_t n;(n=fread(part,1,sizeof(part),f));all+=n)hash=probe_fnv_update(hash,part,n);
 fclose(f);assert(all==bytes&&hash==fnv);
}
int main(int argc,char** argv){
 assert(argc>=3);FILE* f=fopen(argv[1],"rb");assert(f);
 unsigned char b[kLibraryMaxBytes+1];size_t n=fread(b,1,sizeof(b),f);fclose(f);
 static RuntimeLibrary r={};bool ok=decode_library(r,b,n);assert(ok==(argv[2][0]=='1'));
 if(ok){for(size_t i=0;i<r.count;++i){assert(r.approved[i]==r.songs[i].id);
   printf("%s %s %u %s\n",r.songs[i].id,r.songs[i].title,r.songs[i].difficulty_mask,r.songs[i].path);
   if(r.songs[i].environment)printf("environment=%s\n",r.songs[i].environment);
   if(r.mods[i])printf("mods=%u\n",r.mods[i]);
   if(r.songs[i].modes)printf("modes=%u\n",r.songs[i].modes->flags);}}
 for(size_t i=0;argc==4&&i<r.count;++i){char path[600],hash[41];snprintf(path,sizeof(path),"%s/%s-score-source.bin",argv[3],r.songs[i].id);
  const ReviewedSong& s=r.songs[i];check_file(argv[3],s.path,s.bytes,s.fnv);check_file(argv[3],s.cover.path,s.cover.bytes,s.cover.fnv);check_file(argv[3],s.preview.path,s.preview.bytes,s.preview.fnv);
  f=fopen(path,"rb");assert(f);n=fread(b,1,sizeof(b),f);fclose(f);
  assert(OrBeatsExtras::source_identity(b,n,r.songs[i].id,r.songs[i].sha256,r.songs[i].difficulty_mask,hash));printf("score=%s\n",hash);}
 if(argc==4){char path[600];snprintf(path,sizeof(path),"%s/packs.bin",argv[3]);static Playlists lists;static unsigned char all[1<<20];
  if((f=fopen(path,"rb"))){n=fread(all,1,sizeof(all),f);fclose(f);assert(decode_playlists(lists,r,all,n));
   for(size_t i=0;i<lists.count;++i){check_file(argv[3],lists.pictures[i].path,lists.pictures[i].bytes,lists.pictures[i].fnv);
    printf("pack=%s|%s|",lists.packs[i].id,lists.packs[i].name);for(size_t j=0;j<lists.packs[i].count;++j)printf(" %s",r.songs[lists.packs[i].songs[j]].title);puts("");}}}
 if(argc==4){char path[600],text[1024]={};snprintf(path,sizeof(path),"%s/../settings.json",argv[3]);
  if((f=fopen(path,"rb"))){n=fread(text,1,sizeof(text)-1,f);fclose(f);OrBeatsSettings s=parse_settings(text);
   printf("settings=%d%d%d%d%d%d%d%d%d%d\n",s.songs,s.own_tab,s.scoresaber,s.skip_health_warning,s.hide_promotion,s.mods,s.mods_page,s.custom_models,s.replays,s.camera);}}
}
