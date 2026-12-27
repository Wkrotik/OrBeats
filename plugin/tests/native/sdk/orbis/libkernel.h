#pragma once
#include <stddef.h>
#include <stdint.h>
using OrbisKernelModule = int32_t;
using OrbisPthread = void*;
struct OrbisKernelModuleSegmentInfo { void* address; uint32_t size; int32_t prot; };
struct OrbisKernelModuleInfo { size_t size; char name[256]; OrbisKernelModuleSegmentInfo segmentInfo[4]; uint32_t segmentCount; uint8_t fingerprint[20]; };
enum OrbisNotificationRequestType { NotificationRequest = 0 };
struct OrbisNotificationRequest { OrbisNotificationRequestType type; int32_t targetId; char message[1024]; uint8_t useIconImageUri; char iconUri[1024]; };
extern "C" {
int sceKernelOpen(const char*,int,int);
int64_t sceKernelRead(int,void*,size_t);
int64_t sceKernelWrite(int,const void*,size_t);
int sceKernelClose(int);
int sceKernelMkdir(const char*,int);
int sceKernelRename(const char*,const char*);
int sceKernelUnlink(const char*);
int sceKernelQueryMemoryProtection(void*,void**,void**,int32_t*);
int sceKernelSendNotificationRequest(int,struct OrbisNotificationRequest*,size_t,int);
int sceKernelFchmod(int,int);
int sceKernelMmap(void*,size_t,int,int,int,int64_t,void**);
int sceKernelMunmap(void*,size_t);
int sceKernelMprotect(const void*,size_t,int);
int sceKernelGetModuleList(OrbisKernelModule*,size_t,size_t*);
int sceKernelGetModuleInfo(OrbisKernelModule,OrbisKernelModuleInfo*);
int sceKernelDlsym(OrbisKernelModule,const char*,void**);
int sceKernelUsleep(uint32_t);
int scePthreadCreate(OrbisPthread*,const void*,void*(*)(void*),void*,const char*);
int scePthreadJoin(OrbisPthread,void**);
uint64_t sceKernelGetProcessTime();
}
