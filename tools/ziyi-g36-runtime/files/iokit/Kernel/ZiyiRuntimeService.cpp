/* SPDX-License-Identifier: GPL-2.0-only
 * Source-defined discovery ancestry for the real Ziyi NativeAdreno ABI.
 * No Apple private vtable/class size declaration is imported or guessed.
 */
#include "ZiyiRuntimeBoot.h"
#include "GPUStatus.h"
#include "NativeAdrenoABI.h"
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSData.h>
#include <mach/kmod.h>
#include <string.h>
extern "C" void proc_selfname(char *,int);
extern "C" int proc_selfpid(void);
extern "C" kmod_info_t g_kernel_kmod_info;
extern "C" void ziyi_runtime_service_static_init(void)
 __asm__("__GLOBAL__sub_I_ZiyiRuntimeService.cpp");

class IOAccelerator : public IOService {
 OSDeclareDefaultStructors(IOAccelerator)
};
class IOAcceleratorES : public IOAccelerator {
 OSDeclareDefaultStructors(IOAcceleratorES)
};
class AGXDeviceUserClient : public IOUserClient {
 OSDeclareDefaultStructors(AGXDeviceUserClient)
 bool closing_=false;
 unsigned clientIndex_=2;
 int ownerPid_=0;
public:
 void setClient(unsigned index,int pid){clientIndex_=index;ownerPid_=pid;}
 bool admitted() const;
 IOReturn clientClose() APPLE_KEXT_OVERRIDE;
 IOReturn clientMemoryForType(UInt32,IOOptionBits *,IOMemoryDescriptor **) APPLE_KEXT_OVERRIDE;
 IOReturn externalMethod(uint32_t,IOExternalMethodArguments *,IOExternalMethodDispatch *,OSObject *,void *) APPLE_KEXT_OVERRIDE;
};
class AGXAccelerator : public IOAcceleratorES {
 OSDeclareDefaultStructors(AGXAccelerator)
public:
 IOReturn newUserClient(task_t,void *,UInt32,OSDictionary *,IOUserClient **) APPLE_KEXT_OVERRIDE;
};
OSDefineMetaClassAndStructors(IOAccelerator,IOService)
OSDefineMetaClassAndStructors(IOAcceleratorES,IOAccelerator)
OSDefineMetaClassAndStructors(AGXDeviceUserClient,IOUserClient)
OSDefineMetaClassAndStructors(AGXAccelerator,IOAcceleratorES)

namespace {
AGXAccelerator *published;
bool classInitializationAttempted;
unsigned publicationStage,classStage,classPresent,classOwned;
uint32_t publicationCode,classCode;
int publicationRefused(unsigned stage,uint32_t code){publicationStage=stage;publicationCode=code;ziyi_gpu_diag_publication(stage,code);return 0;}
int processPids[2];
const OSMetaClass *findClass(const char *name){
 const OSSymbol*s=OSSymbol::withCString(name);if(!s)return nullptr;
 const OSMetaClass*m=OSMetaClass::getMetaClassWithName(s);s->release();return m;
}
bool initializeClasses(){
 classStage=1;
 const char*names[]={"IOAccelerator","IOAcceleratorES","AGXDeviceUserClient","AGXAccelerator"};
 const OSMetaClass*expected[]={IOAccelerator::metaClass,IOAcceleratorES::metaClass,AGXDeviceUserClient::metaClass,AGXAccelerator::metaClass};
 unsigned present=0,owned=0;
 for(unsigned i=0;i<4;i++){const OSMetaClass*m=findClass(names[i]);if(m)++present;if(m==expected[i])++owned;}
 classPresent=present;classOwned=owned;
 if(present){classStage=2;return present==4&&owned==4;}
 if(classInitializationAttempted){classStage=3;return false;}classInitializationAttempted=true;
 classStage=4;void*handle=OSMetaClass::preModLoad(g_kernel_kmod_info.name);if(!handle)return false;
 classStage=5;ziyi_runtime_service_static_init();
 classStage=6;classCode=OSMetaClass::postModLoad(handle);if(classCode!=kOSReturnSuccess)return false;
 classStage=7;classPresent=classOwned=0;
 for(unsigned i=0;i<4;i++){const OSMetaClass*m=findClass(names[i]);if(m)++classPresent;if(m==expected[i])++classOwned;}
 if(classPresent!=4||classOwned!=4)return false;
 classStage=8;return true;
}
int admittedProcess(){
 char name[32]={};proc_selfname(name,sizeof(name));
 if(strcmp(name,"backboardd")==0)return 0;
 if(strcmp(name,"GPUBuddy")==0)return 1;
 return -1;
}
bool admitCurrentProcess(){
 int index=admittedProcess(),pid=proc_selfpid();if(index<0||pid<=0)return false;
 int expected=0;
 if(__atomic_compare_exchange_n(&processPids[index],&expected,pid,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
 return expected==pid;
}
bool validBundle(const char*name){
 const char prefix[]="NativeAdrenoMetal-g36-";
 if(!name||strncmp(name,prefix,sizeof(prefix)-1))return false;
 for(unsigned i=0;i<8;i++){
  char c=name[sizeof(prefix)-1+i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
 }
 return name[sizeof(prefix)-1+8]==0;
}
}
bool AGXDeviceUserClient::admitted() const{
 int index=admittedProcess();
 return !__atomic_load_n(&closing_,__ATOMIC_ACQUIRE)&&index>=0&&clientIndex_==static_cast<unsigned>(index)&&ownerPid_==proc_selfpid()&&
  __atomic_load_n(&processPids[index],__ATOMIC_ACQUIRE)==ownerPid_;
}


/* G38: selector zero is the single framed v1 endpoint on this private client.
 * Never reinterpret a direct method as another method. Payload sizes and
 * object/fence ownership remain enforced by the shared runtime. */
static unsigned g38Progress,g38FirstError;
extern "C" unsigned ziyi_g38_progress(unsigned *failure){
 *failure=__atomic_load_n(&g38FirstError,__ATOMIC_RELAXED);
 return __atomic_load_n(&g38Progress,__ATOMIC_RELAXED);
}
static int g38Dispatch(unsigned client,uint32_t selector,const void *input,size_t bytes,void *output,size_t *outBytes){
 if(!selector){
  uint32_t header[2];
  if(!input||bytes<sizeof(header)||bytes>sizeof(header)+sizeof(NativeAdrenoAbiSubmit))return kIOReturnBadArgument;
  memcpy(header,input,sizeof(header));
  if(header[0]!=0x4e544e4cu)return kIOReturnBadArgument;
  if(header[1]==UINT32_MAX){
   if(bytes!=sizeof(header)||*outBytes)return kIOReturnBadArgument;
   if(!client)__atomic_fetch_or(&g38Progress,2u,__ATOMIC_RELAXED);
   return kIOReturnSuccess;
  }
  selector=header[1];
  if(!selector||selector>NativeAdrenoMethodGetDeviceInfo)return kIOReturnUnsupported;
  bytes-=sizeof(header);input=bytes?static_cast<const uint8_t*>(input)+sizeof(header):nullptr;
  if(!client&&selector==NativeAdrenoMethodBoAlloc){
   unsigned bits=256u|(((uintptr_t)input&7u)?512u:0u);
   __atomic_fetch_or(&g38Progress,bits,__ATOMIC_RELAXED);
  }
 }
 /* MIG in-band buffers are byte streams. The ABI structs below need 8-byte alignment.
  * Bound stack use to one v1 request and the largest supported v1 reply. */
 alignas(8) uint8_t request[sizeof(NativeAdrenoAbiSubmit)];
 alignas(8) uint8_t reply[sizeof(NativeAdrenoAbiMetadata)]={};
 if(bytes>sizeof(request)||(bytes&&!input)||(*outBytes&&!output))return kIOReturnBadArgument;
 if(bytes)memcpy(request,input,bytes);
 size_t cap=*outBytes<sizeof(reply)?*outBytes:sizeof(reply);
 size_t used=cap;
 int result=ziyi_gpu_runtime_method_for_client(client,selector,bytes?request:nullptr,bytes,cap?reply:nullptr,&used);
 *outBytes=0;
 if(!result){
  if(used>cap)return kIOReturnBadArgument;
  if(used)memcpy(output,reply,used);
  *outBytes=used;
 }
 if(!client&&selector<=NativeAdrenoMethodGetDeviceInfo){
  if(!result){
   unsigned bit=selector==NativeAdrenoMethodQuery?4u:selector==NativeAdrenoMethodGetDeviceInfo?8u:
    selector==NativeAdrenoMethodBoAlloc?16u:selector==NativeAdrenoMethodBoMap?32u:
    selector==NativeAdrenoMethodSubmit?64u:selector==NativeAdrenoMethodWaitFence?128u:0u;
   if(bit)__atomic_fetch_or(&g38Progress,bit,__ATOMIC_RELAXED);
  }else if(selector!=NativeAdrenoMethodGetTimestamp&&selector!=NativeAdrenoMethodWaitFence){
   unsigned expected=0;
   __atomic_compare_exchange_n(&g38FirstError,&expected,(selector<<16)|((unsigned)result&65535u),false,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
  }
 }
 return result;
}
// G42. Receive diagnostic rows only. Never grant a connection for markers.
static unsigned g42Busy, g42Len;
static bool g42Receiving;
static char g42Row[91], g42Rows[5][91];
static void g42Receive(unsigned word) {
 if (__atomic_exchange_n(&g42Busy,1u,__ATOMIC_ACQUIRE)) return;
 if (word>=0xc000u && word<0xc030u) {
  unsigned slot=5;
  if(g42Receiving && g42Len>=3){
   char a=g42Row[0], b=g42Row[1];
   if(a=='S' && b==' ')slot=0;
   if(a=='S' && b=='R')slot=1;
   if(a=='F' && b==' ')slot=2;
   if(a=='P' && (b=='0'||b=='1') && g42Row[2]==' ')slot=3+(b-'0');
   if(slot<5){g42Row[g42Len]=0;memcpy(g42Rows[slot],g42Row,g42Len+1);}
  }
  g42Len=0;g42Receiving=true;
 }else if(g42Receiving && word>=0x8000u && word<0xc000u){
  for(unsigned i=0;i<2;i++){
   unsigned ch=(word>>(i?0:7))&127;
   if(i && !ch)break;
   if(ch<32 || ch>126 || g42Len>=90){g42Receiving=false;break;}
   g42Row[g42Len++]=(char)(ch>='a'&&ch<='z'?ch-32:ch);
  }
 }
 __atomic_store_n(&g42Busy,0u,__ATOMIC_RELEASE);
}
extern "C" void ziyi_g42_read(unsigned phase,char *out){
 if(__atomic_exchange_n(&g42Busy,1u,__ATOMIC_ACQUIRE))return;
 for(unsigned i=0;i<5;i++){
  const char *p=g42Rows[(phase+i)%5];
  if(!p[0])continue;
  unsigned j=0;
  for(;j<89 && p[j];j++)out[j]=p[j];
  out[j]=0;break;
 }
 __atomic_store_n(&g42Busy,0u,__ATOMIC_RELEASE);
}
IOReturn AGXAccelerator::newUserClient(task_t task,void*securityID,UInt32 type,
 OSDictionary*properties,IOUserClient**handler){
 if(handler)*handler=nullptr;
 if(handler && task && (type>>16)==0x4147u && admittedProcess()==0 && ziyi_gpu_runtime_ready())g42Receive(type&65535u);
 if(!handler||!task||type!=0x4147)return kIOReturnUnsupported;
 if(!ziyi_gpu_runtime_ready()||!admitCurrentProcess())return kIOReturnNotPrivileged;
 AGXDeviceUserClient*client=new AGXDeviceUserClient;if(!client)return kIOReturnNoMemory;
 if(!client->initWithTask(task,securityID,type,properties)){
  client->release();return kIOReturnBadArgument;
 }
 if(!client->attach(this)){client->release();return kIOReturnNoResources;}
 if(!client->start(this)){client->detach(this);client->release();return kIOReturnNotReady;}
 client->setClient(static_cast<unsigned>(admittedProcess()),proc_selfpid());
 if(admittedProcess()==0)__atomic_fetch_or(&g38Progress,1u,__ATOMIC_RELAXED);
 *handler=client;return kIOReturnSuccess;
}
IOReturn AGXDeviceUserClient::clientClose(){
 __atomic_store_n(&closing_,true,__ATOMIC_RELEASE);
 /* The queue and every BO remain kernel-owned across an uncertain/crashed
  * client. Do not turn disappearance of a CPU connection into DMA completion.
  * Normal KMD teardown unmaps CPU views and frees its BOs before closing. */
 terminate();return kIOReturnSuccess;
}
IOReturn AGXDeviceUserClient::clientMemoryForType(UInt32 type,IOOptionBits*options,IOMemoryDescriptor**memory){
 if(memory)*memory=nullptr;
 if(!memory||!options)return kIOReturnBadArgument;
 if(!admitted()||!ziyi_gpu_runtime_ready())return kIOReturnNotReady;
 size_t bytes=0;
 auto*descriptor=static_cast<IOBufferMemoryDescriptor*>(ziyi_gpu_runtime_memory_for_type_for_client(clientIndex_,type,&bytes));
 if(!descriptor||!bytes||(bytes&16383)){
  if(descriptor)descriptor->release();return kIOReturnNotReady;
 }
 *memory=descriptor; /* runtime returns one retained descriptor reference. */
 *options=kIOMapAnywhere|kIOMapWriteCombineCache;
 return kIOReturnSuccess;
}
IOReturn AGXDeviceUserClient::externalMethod(uint32_t selector,IOExternalMethodArguments*args,
 IOExternalMethodDispatch*,OSObject*,void*){
 if(!admitted()||!args)return kIOReturnNotReady;
 if(args->scalarInputCount||args->scalarOutputCount||args->structureInputDescriptor||args->structureOutputDescriptor||
    args->structureInputSize>262144||args->structureOutputSize>262144)return kIOReturnBadArgument;
 size_t outputBytes=args->structureOutputSize;
 const int result=g38Dispatch(clientIndex_,selector,args->structureInput,args->structureInputSize,args->structureOutput,&outputBytes);
 args->structureOutputSize=static_cast<uint32_t>(outputBytes);
 return static_cast<IOReturn>(result);
}

extern "C" int ziyi_gpu_runtime_allow_service_open(void*object,uint32_t type){
 return published&&object==published&&type==0x4147&&ziyi_gpu_runtime_ready()&&admitCurrentProcess();
}
extern "C" int ziyi_gpu_runtime_allow_client_open(void*object,uint32_t type){
 if(!published||!object||type!=0x4147||!ziyi_gpu_runtime_ready())return 0;
 auto*client=OSDynamicCast(AGXDeviceUserClient,static_cast<IOUserClient*>(object));
 return client&&client->getProvider()==published&&client->admitted();
}
extern "C" int ziyi_gpu_runtime_publish(void){return 0;} /* Unversioned publication stays closed. */
extern "C" void ziyi_gpu_runtime_print_publication_diagnostic(void){
 IOLog("ZIYI G36 publisher stage=%u code=%08x class=%u ccode=%08x present=%u owned=%u\n",
  publicationStage,publicationCode,classStage,classCode,classPresent,classOwned);
}
extern "C" int ziyi_gpu_runtime_publish_with_bundle(const char*basename){
 if(published||!ziyi_gpu_runtime_ready()||!validBundle(basename))return publicationRefused(1,kIOReturnNotReady);
 NativeAdrenoAbiDeviceInfo facts{};size_t bytes=sizeof(facts);
 int result=ziyi_gpu_runtime_method(NativeAdrenoMethodGetDeviceInfo,nullptr,0,&facts,&bytes);
 if(result!=kIOReturnSuccess)return publicationRefused(2,(uint32_t)result);
 if(bytes!=sizeof(facts)||facts.chip_id!=0x06060201||facts.flags!=NativeAdrenoDeviceClientIova)return publicationRefused(3,kIOReturnBadArgument);
 if(!initializeClasses())return publicationRefused(4,classCode);
 IOService*provider=IOService::getPlatform();if(!provider)return publicationRefused(5,kIOReturnNotReady);
 AGXAccelerator*service=new AGXAccelerator;
 if(!service)return publicationRefused(6,kIOReturnNoMemory);
 if(!service->init()){service->release();return publicationRefused(7,kIOReturnNoResources);}
 service->setName("AGXAccelerator");
 if(!service->setProperty("MetalPluginName",basename)||
    !service->setProperty("MetalPluginClassName","NativeAdrenoMetalDevice")||
    !service->setProperty("NativeSandboxGrantProcess","backboardd,GPUBuddy")||
    !service->setProperty("NativeSandboxGrantConnectType",0x4147,32)||
    !service->setProperty("ChipId",facts.chip_id,32)||
    !service->setProperty("ZiyiCPUPageBytes",16384,32)||
    !service->setProperty("ZiyiGPUPageBytes",4096,32)||
    !service->setProperty("ZiyiNativeAdrenoABI",1,32)){
  service->release();return publicationRefused(8,kIOReturnNoResources);
 }
 if(!service->attach(provider)){service->release();return publicationRefused(9,kIOReturnNoResources);}
 if(!service->start(provider)){service->detach(provider);service->release();return publicationRefused(10,kIOReturnNotReady);}
 published=service;service->registerService();publicationStage=11;publicationCode=0;ziyi_gpu_diag_published();
 IOLog("ZIYI G36 real NativeAdreno runtime service published; Metal proof pending GPUBuddy\n");
 return 1;
}

/* Diagnostics and the verified app's location do not depend on accelerator
 * publication, class initialization or a GPU lock. Registry data is copied. */
extern "C" void ziyi_gpu_diag_publish_snapshot(void){
 IORegistryEntry*root=IORegistryEntry::getRegistryRoot();if(!root)return;
 gpd_status status{};gpd_facts facts{};ziyi_gpu_diag_snapshot(&status);ziyi_gpu_diag_facts(&facts);
 root->setProperty(GPD_STATUS_PROPERTY,&status,(unsigned)sizeof(status));
 root->setProperty("ZiyiGPUDeviceFacts",&facts,(unsigned)sizeof(facts));
}
extern "C" int ziyi_gpu_diag_app(const char*path,const uint8_t binary[32],const uint8_t info[32]){
 const char prefix[]="/Applications/GPUBuddy-g36-";
 if(!path||!binary||!info||strncmp(path,prefix,sizeof(prefix)-1))return 0;
 const char*p=path+sizeof(prefix)-1;for(unsigned i=0;i<8;i++)if(!((p[i]>='0'&&p[i]<='9')||(p[i]>='a'&&p[i]<='f')))return 0;
 if(strcmp(p+8,".app"))return 0;
 IORegistryEntry*root=IORegistryEntry::getRegistryRoot();if(!root)return 0;
 // XNU 8796's byte overload takes void*. OSData's const API copies both
 // caller-owned hashes, and registry properties retain their own references.
 OSData*binaryData=OSData::withBytes(binary,32);if(!binaryData)return 0;
 OSData*infoData=OSData::withBytes(info,32);if(!infoData){binaryData->release();return 0;}
 bool hashes=root->setProperty(GPD_APP_BINARY_HASH_PROPERTY,binaryData)&&root->setProperty(GPD_APP_INFO_HASH_PROPERTY,infoData);
 binaryData->release();infoData->release();
 if(!hashes||!root->setProperty(GPD_APP_PATH_PROPERTY,path))return 0;
 ziyi_gpu_diag_mark_assets();ziyi_gpu_diag_publish_snapshot();return 1;
}
