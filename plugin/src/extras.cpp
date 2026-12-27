#include <orbis/libkernel.h>
#include <orbis/_types/errors.h>
#include <GoldHEN/Detour.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <atomic>
#include "../addons/addons.h"
#include "extras.h"
#include "health.h"
#include "health_activation.h"
#include "leaderboard.h"
#include "promo.h"

namespace {
using namespace OrBeatsExtras;
static Detour hook;
static void* health_original=NULL;
static bool installed=false,skip_health=false;
static OrBeatsSettings settings;
static void(*write_log)(const char*)=NULL;
static const BsdAdditive::RuntimeLibrary* songs=NULL;
static std::atomic<bool> stopping(false);
static OrbisPthread startup_thread=NULL;
static bool startup_started=false;
static Api api={};
static OrbisKernelModule handle=0;
static OrbisKernelModuleInfo module={};
static void log(const char* message) { if(write_log)write_log(message); }
static bool executable(const void* p,size_t n) {
    uintptr_t value=(uintptr_t)p;
    for(uint32_t i=0;i<module.segmentCount;++i){
        const OrbisKernelModuleSegmentInfo& s=module.segmentInfo[i];
        uintptr_t base=(uintptr_t)s.address;
        if((s.prot&5)==5 && value>=base && value-base<=s.size && n<=s.size-(value-base))return true;
    }
    return false;
}
static void* symbol(const char* name) {
    void* p=NULL;
    return sceKernelDlsym(handle,name,&p)==0 && p && executable(p,1)?p:NULL;
}
enum class ModuleState { Missing, Found, Refused };
static ModuleState find_module() {
    OrbisKernelModule handles[256];size_t count=0;unsigned matches=0;
    int result=sceKernelGetModuleList(handles,256,&count);
    if(result<0 || count>256){
        char text[128];snprintf(text,sizeof(text),"module enumeration refused: result=0x%x count=%llu",(unsigned)result,(unsigned long long)count);log(text);
        return ModuleState::Refused;
    }
    OrbisKernelModuleInfo selected={};OrbisKernelModule selected_handle=0;
    for(size_t i=0;i<count;++i){
        OrbisKernelModuleInfo info={};info.size=sizeof(info);
        result=sceKernelGetModuleInfo(handles[i],&info);
        if(result<0){
            char text[128];snprintf(text,sizeof(text),"module info refused: handle=%u result=0x%x",handles[i],(unsigned)result);log(text);
            return ModuleState::Refused;
        }
        if(!memchr(info.name,0,sizeof(info.name)))return ModuleState::Refused;
        if(strcmp(info.name,"Il2CppUserAssemblies.prx"))continue;
        if(++matches>1 || !info.segmentCount || info.segmentCount>4)return ModuleState::Refused;
        selected=info;selected_handle=handles[i];
    }
    if(!matches)return ModuleState::Missing;
    module=selected;handle=selected_handle;
    if(!executable(module.segmentInfo[0].address,1))return ModuleState::Refused;
    return ModuleState::Found;
}
static void health_activate(void* self,bool first,bool added,bool enabling,const void* method) {
    log("health activation callback entered");
    bool armed=prepare_health(api,skip_health,self);
    log(armed?"health-only native auto-dismiss armed":"health state/schema refused; preserving warning");
    ((void(*)(void*,bool,bool,bool,const void*))health_original)(self,first,added,enabling,method);
}
static void install_hooks() {
    uintptr_t base=(uintptr_t)module.segmentInfo[0].address;
    char message[160];
    snprintf(message,sizeof(message),"game module ready: handle=%d base=0x%llx segments=%u",(int)handle,(unsigned long long)base,module.segmentCount);
    log(message);
    if(stopping.load())return;
    if(settings.hide_promotion){
        bool promo=install_promo(base,symbol,executable,log);
        log(promo?"promo initialization completed":"promo initialization refused; see preceding diagnostics");
    }
    if(stopping.load())return;
    if(settings.scoresaber){
        bool leaderboard=install_leaderboard(base,symbol,executable,log,songs);
        log(leaderboard?"leaderboard initialization completed":"leaderboard initialization refused; see preceding diagnostics");
    }
    if(stopping.load())return;
    if(!skip_health){log("health warning kept by setting; no health hook");return;}
    for(size_t i=0;i<sizeof(kCode)/sizeof(kCode[0]);++i){
        if(kCode[i].rva>UINTPTR_MAX-base){log("invalid code range");return;}
        const unsigned char* p=(const unsigned char*)(base+kCode[i].rva);
        if(!executable(p,kCode[i].bytes) || fnv(p,kCode[i].bytes)!=kCode[i].hash){
            log("2.04 code signature mismatch/conflicting hook; health disabled");return;
        }
    }
    api.object_class=(void*(*)(void*))symbol("il2cpp_object_get_class");
    api.class_name=(const char*(*)(void*))symbol("il2cpp_class_get_name");
    api.class_namespace=(const char*(*)(void*))symbol("il2cpp_class_get_namespace");
    api.class_field=(void*(*)(void*,const char*))symbol("il2cpp_class_get_field_from_name");
    api.field_offset=(size_t(*)(void*))symbol("il2cpp_field_get_offset");
    if(!api.object_class || !api.class_name || !api.class_namespace || !api.class_field || !api.field_offset){
        log("required IL2CPP exports unavailable; health disabled");return;
    }
    unsigned char relocated[kHealthTrampolineBytes];uintptr_t flag=0;
    const uintptr_t target=base+kCode[1].rva;
    if(!health_activation_trampoline((const unsigned char*)target,target,relocated,sizeof(relocated),flag)){
        log("health activation prefix relocation refused");return;
    }
    bool readable=false;
    for(uint32_t i=0;i<module.segmentCount;++i){
        const auto& part=module.segmentInfo[i];uintptr_t begin=(uintptr_t)part.address;
        if((part.prot&1) && flag>=begin && flag-begin<part.size)readable=true;
    }
    if(!readable){log("health activation flag outside readable game image");return;}
    if(sceKernelMmap(NULL,sizeof(relocated),7,0x1002,-1,0,&health_original)<0 || !health_original){
        health_original=NULL;log("health activation trampoline allocation failed");return;
    }
    memcpy(health_original,relocated,sizeof(relocated));
    // SDK's copied stub cannot relocate the RIP-relative CMP. Keep that stub
    // intact for restore semantics, but invoke our explicitly relocated copy.
    Detour_Construct(&hook,DetourMode_x64);
    if(!Detour_DetourFunction(&hook,target,(void*)health_activate)){
        sceKernelMunmap(health_original,sizeof(relocated));health_original=NULL;
        log("health activation detour install failed");return;
    }
    installed=true;log("health-only activation hook installed; no agreement or tracking hooks");
}
static void* initialize(void*) {
    // GoldHEN starts plugins before the game's IL2CPP image is necessarily
    // loaded. Wait off the loader thread, for absence only; never retry a
    // duplicate/invalid module or failed code guard. No managed/UI calls here.
    log("startup worker entered; waiting up to 10 seconds for unique game module");
    const unsigned pause=settings.camera?1000:20000,attempts=10000000/pause;  // The camera has to be earlier than the engine.
    for(unsigned attempt=0;attempt<=attempts;++attempt){
        if(stopping.load()){log("startup cancelled before module readiness");return NULL;}
        ModuleState state=find_module();
        if(state==ModuleState::Found){
            if(settings.camera)addons_early(handle,log);
            install_hooks();
            if(settings.camera)while(!stopping.load() && !addons_early_done())if(sceKernelUsleep(1000)<0)break;
            log("startup worker finished");return NULL;
        }
        if(state==ModuleState::Refused){log("module enumeration/identity invalid or ambiguous; no hooks installed");return NULL;}
        if(attempt==attempts)break;
        if(sceKernelUsleep(pause)<0){log("startup wait failed; no hooks installed");return NULL;}
    }
    log("game module readiness deadline expired; no hooks installed");
    return NULL;
}
}
void start_extras(const OrBeatsSettings& wanted,void(*logger)(const char*),const BsdAdditive::RuntimeLibrary* library) {
    if(startup_started || installed || leaderboard_has_hooks() || promo_has_hooks())return;
    settings=wanted;write_log=logger;songs=library;skip_health=wanted.skip_health_warning;
    if(!wanted.scoresaber && !wanted.skip_health_warning && !wanted.hide_promotion && !wanted.camera)return;
    stopping.store(false);
    if(scePthreadCreate(&startup_thread,NULL,initialize,NULL,"OrBeatsInit")!=0){
        log("startup worker creation failed; no hooks installed");return;
    }
    startup_started=true;
}
bool stop_extras() {
    // Cancel and join startup BEFORE considering unload. If any hook was
    // installed, still refuse live unload: callbacks may be executing.
    stopping.store(true);
    if(startup_started){
        if(scePthreadJoin(startup_thread,NULL)!=0){log("startup join failed; unload refused");return false;}
        startup_started=false;startup_thread=NULL;
    }
    if(installed || leaderboard_has_hooks() || promo_has_hooks()){log("live unload refused; close the game first");return false;}
    return true;
}
