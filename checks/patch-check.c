#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aot_mod.h"
/* src/patch.c against a three-page image with per-page protection. Bytes may
 * change only while their page is PAGE_EXECUTE_READWRITE. */
_Static_assert(sizeof(uintptr_t)==8,"64-bit host addresses");
#define SIZE 0x3000u
static const unsigned long original_protection[3]={0x20,0x02,0x20};
static uint8_t *image,pristine[SIZE],shadow[SIZE];
static unsigned long protection[3];
static unsigned protects,caches,fail_protect,fail_protect2,fail_cache;
static unsigned allocs,frees,alloc_limit,misplace;
static uintptr_t accept_from,accept_only,last_request,freed;
static unsigned page(const void *p,size_t n){
    size_t offset=(size_t)((const uint8_t *)p-image);
    assert(offset<SIZE && n && (offset&4095u)+n<=4096u);return (unsigned)(offset/4096u);
}
static void observe(unsigned k){
    if(protection[k]!=AOT_PAGE_EXECUTE_READWRITE)assert(!memcmp(image+4096*k,shadow+4096*k,4096));
    memcpy(shadow+4096*k,image+4096*k,4096);
}
int VirtualProtect(void *p,size_t n,unsigned long flags,unsigned long *old){
    unsigned k=page(p,n);observe(k);
    if(++protects==fail_protect || protects==fail_protect2)return 0;
    *old=protection[k];protection[k]=flags;return 1;
}
void *GetCurrentProcess(void){return (void *)(intptr_t)-1;}
int FlushInstructionCache(void *process,const void *p,size_t n){
    assert(process==(void *)(intptr_t)-1);observe(page(p,n));return ++caches!=fail_cache;
}
void *VirtualAlloc(void *p,size_t n,unsigned long type,unsigned long flags){
    uintptr_t at=(uintptr_t)p;
    assert(n && type==AOT_MEM_RESERVE_COMMIT && flags==AOT_PAGE_READWRITE && !(at&0xffffu));
    /* Candidates rise in 64 KiB steps and the walk must stop at its window. */
    assert(!allocs || at==last_request+0x10000u);
    last_request=at;assert(++allocs<=alloc_limit);
    if(misplace){misplace=0;return (void *)(uintptr_t)0x10000u;}
    return (accept_only?at==accept_only:at>=accept_from)?p:0;
}
int VirtualFree(void *p,size_t n,unsigned long type){
    assert(!n && type==AOT_MEM_RELEASE);freed=(uintptr_t)p;frees++;return 1;
}
static void reset(void){
    memcpy(image,pristine,SIZE);memcpy(shadow,pristine,SIZE);
    memcpy(protection,original_protection,sizeof(protection));
    protects=caches=fail_protect=fail_protect2=fail_cache=0;
}
static AotPatch at(uint32_t rva,uint8_t n){
    AotPatch p={rva,n,{0},{0}};
    for(unsigned i=0;i<n;i++){p.expected[i]=image[rva+i];p.replacement[i]=(uint8_t)~image[rva+i];}
    return p;
}
/* Whole image equals pristine plus the replacements selected by applied. */
static int state(const AotPatch *p,size_t count,int applied){
    uint8_t want[SIZE];memcpy(want,pristine,SIZE);
    if(applied)for(size_t i=0;i<count;i++)memcpy(want+p[i].rva,p[i].replacement,p[i].length);
    for(unsigned k=0;k<3;k++)if(protection[k]!=original_protection[k])return 0;
    return !memcmp(image,want,SIZE) && !memcmp(shadow,image,SIZE);
}
static void *near(uintptr_t low,uintptr_t high,size_t bytes,uintptr_t from,uintptr_t only,unsigned limit){
    allocs=frees=0;freed=0;accept_from=from;accept_only=only;alloc_limit=limit;
    return aot_allocate_near(low,high,bytes);
}
static int reachable(void *v,uintptr_t low,uintptr_t high,size_t bytes){
    int32_t d;uintptr_t first=(uintptr_t)v,last=first+bytes-1u;
    return aot_rel32(low,first,&d) && aot_rel32(low,last,&d) && aot_rel32(high,first,&d) && aot_rel32(high,last,&d);
}
int main(void){
    image=aligned_alloc(4096,SIZE);assert(image);
    for(unsigned i=0;i<SIZE;i++)pristine[i]=(uint8_t)(i*13u+7u);
    reset();
    /* Two patches share page 0 (one ends exactly at its end); one has 16 bytes. */
    AotPatch p[3]={at(0x100,5),at(0xffb,5),at(0x1800,16)};
    assert(aot_apply(image,SIZE,p,3)==AOT_OK && state(p,3,1) && protects==6 && caches==3);
    assert(aot_apply(image,SIZE,p,3)==AOT_SIGNATURE_MISMATCH && protects==6 && state(p,3,1));
    assert(aot_revert(image,SIZE,p,3)==AOT_OK && state(p,3,0) && protects==12 && caches==6);
    assert(aot_revert(image,SIZE,p,3)==AOT_SIGNATURE_MISMATCH && protects==12 && state(p,3,0));
    /* Each failure point at the first, middle and last patch, in both directions:
     * kind 0 = unprotect fails, 1 = cache flush fails, 2 = reprotect fails. */
    for(unsigned direction=0;direction<2;direction++)
    for(unsigned k=0;k<3;k++)for(unsigned kind=0;kind<3;kind++){
        reset();if(direction)assert(aot_apply(image,SIZE,p,3)==AOT_OK);
        protects=caches=0;
        if(kind==0)fail_protect=2*k+1;else if(kind==1)fail_cache=k+1;else fail_protect=2*k+2;
        AotStatus r=direction?aot_revert(image,SIZE,p,3):aot_apply(image,SIZE,p,3);
        assert(r==(kind==1?AOT_CACHE_FAILED:AOT_PROTECTION_FAILED) && state(p,3,(int)direction));
    }
    /* A failed rollback write, or a failed final reprotect, is reported as such. */
    reset();fail_cache=2;fail_protect=5;assert(aot_apply(image,SIZE,p,3)==AOT_ROLLBACK_FAILED);
    reset();fail_cache=1;fail_protect=5;assert(aot_apply(image,SIZE,p,3)==AOT_ROLLBACK_FAILED);
    /* Every patch is validated before the first write. */
    reset();AotPatch late[3]={p[0],p[1],p[2]};late[2].expected[15]^=1;
    assert(aot_apply(image,SIZE,late,3)==AOT_SIGNATURE_MISMATCH && !protects && state(p,3,0));
    late[2]=p[2];late[2].length=17;assert(aot_apply(image,SIZE,late,3)==AOT_BAD_RANGE && !protects);
    late[2].length=0;assert(aot_apply(image,SIZE,late,3)==AOT_BAD_RANGE && !protects && state(p,3,0));
    /* Image bounds and page crossing. */
    AotPatch q=at(SIZE-4,4);assert(aot_apply(image,SIZE,&q,1)==AOT_OK && state(&q,1,1));
    reset();q.rva=SIZE-3;assert(aot_apply(image,SIZE,&q,1)==AOT_BAD_RANGE);
    q.rva=SIZE;assert(aot_apply(image,SIZE,&q,1)==AOT_BAD_RANGE);
    q.rva=UINT32_MAX;assert(aot_apply(image,SIZE,&q,1)==AOT_BAD_RANGE);
    /* An image size that is not page-aligned: the end is checked on its own. */
    q=at(0x2fec,4);assert(aot_apply(image,0x2ff0,&q,1)==AOT_OK && state(&q,1,1));
    reset();q.rva=0x2fed;assert(aot_apply(image,0x2ff0,&q,1)==AOT_BAD_RANGE && !protects);
    q=at(0xffc,5);assert(aot_apply(image,SIZE,&q,1)==AOT_BAD_RANGE);
    q=at(0x1ff1,16);assert(aot_apply(image,SIZE,&q,1)==AOT_BAD_RANGE && !protects && state(&q,1,0));
    /* Overlap in any order and position; touching ranges are not overlap. */
    AotPatch o[3]={at(0x200,5),at(0x300,2),at(0x204,2)};
    assert(aot_apply(image,SIZE,o,3)==AOT_OVERLAPPING_PATCH && !protects);
    o[2]=at(0x1ff,2);assert(aot_apply(image,SIZE,o,3)==AOT_OVERLAPPING_PATCH && !protects);
    o[2]=at(0x201,1);assert(aot_apply(image,SIZE,o,3)==AOT_OVERLAPPING_PATCH && !protects);
    o[2]=o[1];assert(aot_apply(image,SIZE,o,3)==AOT_OVERLAPPING_PATCH && !protects);
    o[0]=at(0x202,1);o[2]=at(0x200,5);assert(aot_apply(image,SIZE,o,3)==AOT_OVERLAPPING_PATCH && !protects);
    o[0]=at(0x205,2);o[2]=at(0x200,5);assert(aot_apply(image,SIZE,o,3)==AOT_OK && state(o,3,1));
    reset();o[0]=at(0x200,5);o[2]=at(0x205,2);assert(aot_apply(image,SIZE,o,3)==AOT_OK && state(o,3,1));
    /* Count limits: 0 is a no-op, 192 is the maximum transaction. */
    reset();assert(aot_apply(image,SIZE,p,0)==AOT_OK && !protects && state(p,3,0));
    static AotPatch many[193];
    for(unsigned i=0;i<193;i++)many[i]=at(i*63u,1);
    assert(aot_apply(image,SIZE,many,193)==AOT_BAD_RANGE && !protects && state(many,193,0));
    assert(aot_apply(image,SIZE,many,192)==AOT_OK && protects==384 && caches==192 && state(many,192,1));
    reset();assert(aot_apply(image,SIZE,many,192)==AOT_OK);protects=caches=0;fail_protect=383;
    assert(aot_revert(image,SIZE,many,192)==AOT_PROTECTION_FAILED && state(many,192,1));
    reset();fail_protect=383;assert(aot_apply(image,SIZE,many,192)==AOT_PROTECTION_FAILED && state(many,192,0));
    /* rel32 limits, including both ends of the address space. */
    int32_t d;
    assert(aot_rel32(0x100000000u,0x100000000u,&d) && d==0);
    assert(aot_rel32(0x100000000u,0x17fffffffu,&d) && d==INT32_MAX);
    assert(!aot_rel32(0x100000000u,0x180000000u,&d));
    assert(aot_rel32(0x100000000u,0x80000000u,&d) && d==INT32_MIN);
    assert(!aot_rel32(0x100000000u,0x7fffffffu,&d));
    assert(aot_rel32(UINTPTR_MAX-5u,UINTPTR_MAX,&d) && d==5);
    assert(aot_rel32(5,0,&d) && d==-5 && !aot_rel32(UINTPTR_MAX,0,&d) && !aot_rel32(0,UINTPTR_MAX,&d));
    /* allocate_near refuses impossible windows without allocating. */
    const uintptr_t low=0x140001000u,high=0x140a8914cu,start=0xc0a90000u;
    const uintptr_t last_slot=(low+INT32_MAX-52u)&~(uintptr_t)0xffffu;
    assert(!near(low,high,0,0,0,0) && !near(high,low,53,0,0,0) && !allocs);
    assert(!near(low,UINTPTR_MAX-INT32_MAX+1u,1,0,0,0) && !near(low,high,SIZE_MAX,0,0,0) && !allocs);
    assert(!near(0x10000u,0x200000000u,1,0,0,0) && !allocs);
    /* The first free slot is the lowest one reachable from the highest caller. */
    void *v=near(low,high,53,0,0,1);
    assert((uintptr_t)v==start && allocs==1 && reachable(v,low,high,53));
    /* Only the last legal 64 KiB slot is free. */
    v=near(low,high,53,0,last_slot,1u<<20);
    assert((uintptr_t)v==last_slot && allocs==(last_slot-start)/0x10000u+1u && reachable(v,low,high,53));
    assert(!reachable((void *)(last_slot+0x10000u),low,high,53));
    /* Nothing free: every slot is tried once and the walk ends at the window. */
    assert(!near(low,high,53,UINTPTR_MAX,0,1u<<20) && allocs==(last_slot-start)/0x10000u+1u && !frees);
    /* A block placed elsewhere is released and the walk continues. */
    misplace=1;v=near(low,high,53,0,0,2);
    assert((uintptr_t)v==start+0x10000u && frees==1 && freed==0x10000u && reachable(v,low,high,53));
    /* Low windows never start at the null page; the top window cannot wrap. */
    v=near(0x1000u,0x2000u,16,0,0,1);assert((uintptr_t)v==0x10000u && reachable(v,0x1000u,0x2000u,16));
    const uintptr_t top=UINTPTR_MAX-INT32_MAX,top_slot=(top-0x1000u+INT32_MAX)&~(uintptr_t)0xffffu;
    const unsigned top_slots=(unsigned)((top_slot-0xffffffff00010000u)/0x10000u+1u);
    assert(!near(top-0x1000u,top,1,UINTPTR_MAX,0,top_slots) && allocs==top_slots);
    v=near(top-0x1000u,top,1,0,top_slot,top_slots);
    assert((uintptr_t)v==top_slot && reachable(v,top-0x1000u,top,1));
    free(image);
    puts("patch checks passed: validation before writes, page-protection rollback at every point, bounds, overlap, 192 limit, rel32, near allocation window");
    return 0;
}
