#include "health.h"
#include <assert.h>
using namespace OrBeatsExtras;
struct Object { unsigned char bytes[0x160]; };
static Object flow,health,other;
static int bad_field=0,bad_namespace=0,bad_class=0;
static void* klass(void* o){return o;}
static const char* name(void* o){return bad_class?"Other":o==&flow?"HealthWarningFlowCoordinator":o==&health?"HealthWarningViewController":"EulaViewController";}
static const char* ns(void*){return bad_namespace?"Foreign":"";}
static void* field(void*,const char* n){return (void*)n;}
static size_t offset(void* n){
 if(bad_field)return 0;
 if(!strcmp((char*)n,"_healthWarningViewController"))return 0xd8;
 if(!strcmp((char*)n,"_duration"))return 0x88;
 if(!strcmp((char*)n,"_requiresInteraction"))return 0xb8;
 if(!strcmp((char*)n,"_dismissCoroutine"))return 0xc0;
 return 0;
}
static Api a={klass,name,ns,field,offset};
static void reset(){
 memset(&flow,0,sizeof(flow));memset(&health,0,sizeof(health));
 void* h=&health;memcpy(flow.bytes+0xd8,&h,8);
 float seconds=5;memcpy(health.bytes+0x88,&seconds,4);health.bytes[0xb8]=1;
 bad_field=bad_namespace=bad_class=0;
}
int main(){
 reset();assert(prepare_health(a,true,&health));
 assert(health.bytes[0xb8]==0);float duration;memcpy(&duration,health.bytes+0x88,4);assert(duration==0.25f);
 reset();Object before=health;assert(!prepare_health(a,false,&health));assert(!memcmp(&before,&health,sizeof(health)));
 assert(!prepare_health(a,true,&other));assert(!memcmp(&before,&health,sizeof(health)));
 reset();bad_field=1;assert(!prepare_health(a,true,&health));
 reset();bad_namespace=1;assert(!prepare_health(a,true,&health));
 reset();bad_class=1;assert(!prepare_health(a,true,&health));
 reset();void* p=&other;health.bytes[0xb8]=2;assert(!prepare_health(a,true,&health));
 reset();memcpy(health.bytes+0xc0,&p,8);assert(!prepare_health(a,true,&health));
 reset();float negative=-1;memcpy(health.bytes+0x88,&negative,4);assert(!prepare_health(a,true,&health));
 reset();uint32_t nan=0x7fc00000;memcpy(health.bytes+0x88,&nan,4);assert(!prepare_health(a,true,&health));
 assert(!prepare_health(a,true,NULL));assert(!prepare_health(a,true,NULL));
 reset();Api empty={};assert(!prepare_health(empty,true,&health));
}
