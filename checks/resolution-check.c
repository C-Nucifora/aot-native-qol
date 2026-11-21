#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "aot_resolution.h"
/* src/resolution.c: extended tables and displacement encoding against a
 * SYNTHETIC module base and manifest. Nothing is patched or allocated, so the
 * memory calls patch.c links against must never run. */
int VirtualProtect(void *p,size_t n,unsigned long f,unsigned long *o){(void)p;(void)n;(void)f;(void)o;assert(!"unused");return 0;}
void *VirtualAlloc(void *p,size_t n,unsigned long t,unsigned long f){(void)p;(void)n;(void)t;(void)f;assert(!"unused");return 0;}
int VirtualFree(void *p,size_t n,unsigned long t){(void)p;(void)n;(void)t;assert(!"unused");return 0;}
void *GetCurrentProcess(void){assert(!"unused");return 0;}
int FlushInstructionCache(void *h,const void *p,size_t n){(void)h;(void)p;(void)n;assert(!"unused");return 0;}
static const AotResolution stock[11]={
    {640,360,480},{800,450,600},{1024,576,768},{1280,720,720},{1280,720,768},{1280,720,960},
    {1280,720,1024},{1600,900,900},{1600,900,1200},{1920,1080,1080},{1920,1080,1200}};
static AotCapability capability[11];
static AotResolutionTables storage;
static AotPatch patches[8];
static AotTableReference reference(uint32_t rva,uint8_t length,uint8_t offset,AotTableKind table,uint8_t interior,uint32_t context){
    AotTableReference r={{rva,length,{0},{0}},table,offset,interior,context};
    for(unsigned i=0;i<length;i++)r.guard.expected[i]=(uint8_t)(0x40+i);
    return r;
}
static uintptr_t origin(uintptr_t base,const AotTableReference *r){
    return base+(r->context_rva==AOT_REFERENCE_MODULE_BASE?0:r->context_rva?r->context_rva:r->guard.rva+r->guard.length);
}
static uintptr_t target(const AotTableReference *r){
    return (r->table==AOT_TABLE_SIZE?(uintptr_t)storage.sizes:(uintptr_t)storage.capabilities)+r->interior;
}
/* Output patch i is the guard with only its little-endian rel32 replaced. */
static int encoded(uintptr_t base,const AotTableReference *r,const AotPatch *p){
    if(p->rva!=r->guard.rva || p->length!=r->guard.length || memcmp(p->expected,r->guard.expected,AOT_MAX_PATCH_BYTES))return 0;
    uint32_t d=(uint32_t)(target(r)-origin(base,r));
    for(unsigned i=0;i<p->length;i++){
        unsigned k=i-r->displacement_offset;
        uint8_t want=k<4?(uint8_t)(d>>(8*k)):r->guard.expected[i];
        if(p->replacement[i]!=want)return 0;
    }
    return 1;
}
static int prepare(uintptr_t base,const AotResolution *original,const AotTableReference *refs,size_t count){
    memset(&storage,0xa5,sizeof(storage));memset(patches,0xa5,sizeof(patches));
    return aot_resolution_prepare(base,&storage,original,capability,refs,count,patches,8);
}
static int untouched(void){
    const uint8_t *s=(const uint8_t *)&storage,*p=(const uint8_t *)patches;
    for(size_t i=0;i<sizeof(storage);i++)if(s[i]!=0xa5)return 0;
    for(size_t i=0;i<sizeof(patches);i++)if(p[i]!=0xa5)return 0;
    return 1;
}
int main(void){
    for(unsigned i=0;i<11;i++)capability[i]=(AotCapability){stock[i].width,stock[i].alternate_height,(uint8_t)(i&1),{0}};
    /* Instruction-end, module-base and context origins; both tables; the
     * largest interiors; a displacement in the last four bytes of 16. */
    AotTableReference refs[4]={reference(0x1000,7,3,AOT_TABLE_SIZE,0,0),
        reference(0x2000,8,4,AOT_TABLE_CAPABILITY,7,AOT_REFERENCE_MODULE_BASE),
        reference(0x3000,10,6,AOT_TABLE_SIZE,4,0x3010),reference(0x4000,16,12,AOT_TABLE_CAPABILITY,0,0)};
    const uintptr_t base=(uintptr_t)&storage-0x10000000u;
    assert(prepare(base,stock,refs,4));
    for(unsigned i=0;i<4;i++)assert(encoded(base,&refs[i],&patches[i]));
    for(unsigned i=0;i<11;i++){
        assert(!memcmp(&storage.sizes[i],&stock[i],sizeof(stock[i])));
        assert(!memcmp(&storage.capabilities[i],&capability[i],sizeof(capability[i])));
    }
    const AotResolution qhd={2560,1440,1440},uhd={3840,2160,2160};const AotCapability none={0};
    assert(!memcmp(&storage.sizes[11],&qhd,sizeof(qhd)) && !memcmp(&storage.sizes[12],&uhd,sizeof(uhd)));
    assert(!memcmp(&storage.capabilities[11],&none,sizeof(none)) && !memcmp(&storage.capabilities[12],&none,sizeof(none)));
    assert(prepare(base,stock,refs,0) && !memcmp(&storage.sizes[12],&uhd,sizeof(uhd)));
    /* The rel32 limit exactly: module-base origin INT32_MAX below the target. */
    AotTableReference edge=reference(0x10,6,2,AOT_TABLE_CAPABILITY,7,AOT_REFERENCE_MODULE_BASE);
    const uintptr_t far=target(&edge)-INT32_MAX;
    assert(prepare(far,stock,&edge,1) && encoded(far,&edge,&patches[0]) && patches[0].replacement[5]==0x7f);
    assert(!prepare(far-1u,stock,&edge,1) && untouched());
    /* Refusals publish neither tables nor patches, even when only the last
     * reference is bad. */
    AotTableReference bad[4];AotResolution changed[11];
    for(unsigned c=0;c<9;c++){
        memcpy(bad,refs,sizeof(bad));memcpy(changed,stock,sizeof(changed));
        if(c==0)bad[3].guard.length=17;
        if(c==1)bad[3].displacement_offset=13;
        if(c==2)bad[3].table=(AotTableKind)2;
        if(c==3)bad[2].interior=5;
        if(c==4)bad[3].interior=8;
        if(c==5)bad[3].context_rva=0xfffffff0u;
        if(c==6)changed[10].alternate_height=1080;
        if(c==7)changed[0].width=641;
        if(c==8)changed[5].height=721;
        assert(!prepare(base,changed,bad,4) && untouched());
    }
    assert(!aot_resolution_prepare(base,&storage,stock,capability,refs,9,patches,8));
    assert(!aot_resolution_prepare(base,0,stock,capability,refs,4,patches,8));
    assert(!aot_resolution_prepare(base,&storage,0,capability,refs,4,patches,8));
    assert(!aot_resolution_prepare(base,&storage,stock,0,refs,4,patches,8));
    assert(!aot_resolution_prepare(base,&storage,stock,capability,0,4,patches,8));
    assert(!aot_resolution_prepare(base,&storage,stock,capability,refs,4,0,8));
    /* Capability keeps stock matching: width and ALTERNATE height, within the desktop. */
    assert(prepare(base,stock,refs,4));
    uint32_t modes[512];
    for(unsigned i=0;i<256;i++){modes[2*i]=1024;modes[2*i+1]=768;}
    modes[0]=1920;modes[1]=1080;modes[2]=2560;modes[3]=1440;
    assert(aot_resolution_capability(&storage,11,modes,2,2560,1440));
    assert(storage.capabilities[11].width==2560 && storage.capabilities[11].height==1440 && storage.capabilities[11].supported==1);
    /* A smaller desktop clears a capability published earlier. */
    assert(!aot_resolution_capability(&storage,11,modes,2,1920,1080) && !memcmp(&storage.capabilities[11],&none,sizeof(none)));
    assert(!aot_resolution_capability(&storage,12,modes,2,3840,2160) && !storage.capabilities[12].supported);
    modes[0]=640;modes[1]=360;assert(!aot_resolution_capability(&storage,0,modes,1,1920,1080) && !storage.capabilities[0].supported);
    modes[1]=480;assert(aot_resolution_capability(&storage,0,modes,1,1920,1080));
    assert(storage.capabilities[0].width==640 && storage.capabilities[0].height==480 && storage.capabilities[0].supported==1);
    modes[510]=3840;modes[511]=2160;assert(aot_resolution_capability(&storage,12,modes,256,3840,2160));
    AotCapability kept=storage.capabilities[12];
    assert(!aot_resolution_capability(&storage,12,modes,257,3840,2160) && !memcmp(&storage.capabilities[12],&kept,sizeof(kept)));
    assert(!aot_resolution_capability(&storage,13,modes,2,3840,2160) && !aot_resolution_capability(0,0,modes,2,3840,2160));
    assert(!aot_resolution_capability(&storage,0,0,2,3840,2160) && storage.capabilities[0].supported==1);
    puts("resolution checks passed: stock table guard, 13-entry tables, rel32 encoding per origin, refusal before publication, stock mode matching");
    return 0;
}
