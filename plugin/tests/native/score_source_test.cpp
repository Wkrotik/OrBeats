#include "source_identity.h"
#include <assert.h>
#include <stdio.h>
using namespace OrBeatsExtras;
int main(int argc,char** argv){
 assert(argc==2);FILE* f=fopen(argv[1],"rb");assert(f);unsigned char bytes[159];size_t n=fread(bytes,1,sizeof(bytes),f);fclose(f);
 char hash[41];const char* id="bsd_additive_aaaaaaaaaaaaaaaaaaaaaaaa";
 const char* bundle="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
 assert(source_identity(bytes,n,id,bundle,31,hash));assert(!strcmp(hash,"cccccccccccccccccccccccccccccccccccccccc"));
 for(size_t i=0;i<158;++i){unsigned char original=bytes[i];bytes[i]^=1;assert(!source_identity(bytes,n,id,bundle,31,hash));assert(hash[0]==0);bytes[i]=original;}
 assert(!source_identity(bytes,n-1,id,bundle,31,hash));assert(!source_identity(bytes,n+1,id,bundle,31,hash));
 assert(!source_identity(bytes,n,"../foreign",bundle,31,hash));assert(!source_identity(bytes,n,id,bundle,1,hash));
}
