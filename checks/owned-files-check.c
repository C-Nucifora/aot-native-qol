#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "aot_owned_files.h"
/* src/owned_files.c: SHA-256 known answers, exact owned-file loading and the
 * supported-executable gate, with one mocked file whose bytes are generated. */
static size_t file_size,position,chunk;
static unsigned opens,closes,fail_open,reads,fail_read,overreport,fail_close;
static unsigned live,fail_alloc,fail_protect,fail_free;
static unsigned long name_length,protect_flags;
static void *protect_at;static size_t protect_size;
static uint8_t byte_at(size_t k){return (uint8_t)(k*7u+(k>>9)+1u);}
void *CreateFileW(const uint16_t *path,unsigned long access,unsigned long share,void *security,unsigned long mode,unsigned long flags,void *t){
    /* Read only, sharing only reads: the file cannot change while it is held. */
    assert(path && path[0]=='C' && access==0x80000000u && share==1 && !security && mode==3 && flags==0x80 && !t && opens==closes);
    if(fail_open)return (void *)(intptr_t)-1;
    opens++;position=0;reads=0;return (void *)0x77;
}
int ReadFile(void *f,void *p,unsigned long n,unsigned long *got,void *o){
    assert(f==(void *)0x77 && opens==closes+1 && p && n && got && !o);
    if(++reads==fail_read)return 0;
    size_t k=file_size-position;if(k>n)k=n;if(k>chunk)k=chunk;
    for(size_t i=0;i<k;i++)((uint8_t *)p)[i]=byte_at(position+i);
    position+=k;*got=(unsigned long)k+(k && overreport);return 1;
}
int CloseHandle(void *f){assert(f==(void *)0x77 && opens==closes+1);closes++;return !fail_close;}
unsigned long GetModuleFileNameW(void *module,uint16_t *out,unsigned long capacity){
    static const char name[]="C:\\g\\aot.exe";
    assert(!module && capacity==1024);
    for(unsigned i=0;i<sizeof(name);i++)out[i]=(uint16_t)name[i];
    return name_length;
}
void *VirtualAlloc(void *p,size_t n,unsigned long type,unsigned long flags){
    assert(!p && n && type==AOT_MEM_RESERVE_COMMIT && flags==AOT_PAGE_READWRITE);
    if(fail_alloc)return 0;
    live++;return malloc(n);
}
int VirtualProtect(void *p,size_t n,unsigned long flags,unsigned long *old){
    protect_at=p;protect_size=n;protect_flags=flags;*old=AOT_PAGE_READWRITE;return !fail_protect;
}
int VirtualFree(void *p,size_t n,unsigned long type){
    assert(p && !n && type==AOT_MEM_RELEASE && live);
    if(fail_free)return 0;
    free(p);live--;return 1;
}
static void reset(size_t size){
    file_size=size;chunk=SIZE_MAX;opens=closes=fail_open=fail_read=overreport=fail_close=0;
    fail_alloc=fail_protect=fail_free=0;protect_at=0;protect_size=0;protect_flags=0;name_length=12;
}
static int digest(const void *p,size_t n,const char *hex){
    uint8_t d[32];char text[65];aot_sha256(p,n,d);
    for(unsigned i=0;i<32;i++)snprintf(text+2*i,3,"%02x",d[i]);
    return !strcmp(text,hex);
}
static int generated(const uint8_t *p,size_t n){
    for(size_t i=0;i<n;i++)if(p[i]!=byte_at(i))return 0;
    return 1;
}
int main(void){
    /* FIPS 180-2 examples, including both two-block paddings, and 10^6 'a'. */
    assert(digest("",0,"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    assert(digest("abc",3,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    assert(digest("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",56,
                  "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));
    assert(digest("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",112,
                  "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"));
    static uint8_t million[1000000];memset(million,'a',sizeof(million));
    assert(digest(million,sizeof(million),"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"));
    /* Every length 0..200, so every padding boundary up to four blocks; the
     * digests are chained into one known answer (computed with Python hashlib). */
    uint8_t pattern[200],chain[201*32];
    for(unsigned i=0;i<200;i++)pattern[i]=(uint8_t)(i*167u+13u);
    for(unsigned n=0;n<=200;n++)aot_sha256(pattern,n,chain+32*n);
    assert(digest(chain,sizeof(chain),"a0b467bb960e58387aceb2f39cbf8fbc0ca59b277b040842812d22b7c7db3ba8"));
    /* Exact loading: refusals before anything is opened. */
    const uint16_t path[]={'C',':','\\','a',0};AotOwnedFile f={0};
    reset(1000);
    assert(aot_file_load_exact(0,8,&f)==AOT_BAD_RANGE && aot_file_load_exact(path,8,0)==AOT_BAD_RANGE);
    assert(aot_file_load_exact(path,0,&f)==AOT_BAD_RANGE && aot_file_load_exact(path,16u*1024u*1024u+1u,&f)==AOT_BAD_RANGE);
    f.bytes=(uint8_t *)&f;assert(aot_file_load_exact(path,8,&f)==AOT_BAD_RANGE && !opens);f.bytes=0;
    /* Exact length delivered in short reads becomes a read-only owned copy. */
    chunk=7;assert(aot_file_load_exact(path,1000,&f)==AOT_OK && f.size==1000 && generated(f.bytes,1000));
    assert(protect_at==f.bytes && protect_size==1000 && protect_flags==0x02 && opens==1 && closes==1 && live==1);
    assert(aot_file_release(&f)==AOT_OK && !f.bytes && !f.size && !live);
    assert(aot_file_release(&f)==AOT_BAD_RANGE && aot_file_release(0)==AOT_BAD_RANGE);
    /* Short, long, failing or over-reporting files are refused; nothing leaks. */
    for(unsigned c=0;c<8;c++){
        reset(c==0?999:c==1?1001:1000);
        if(c==2){chunk=7;fail_read=2;}
        if(c==3)overreport=1;
        if(c==4)fail_close=1;
        if(c==5)fail_protect=1;
        if(c==6)fail_open=1;
        if(c==7)fail_alloc=1;
        assert(aot_file_load_exact(path,1000,&f)==AOT_BAD_RANGE && !f.bytes && !f.size && !live && opens==closes);
        assert(c==6?!opens:opens==1);
    }
    /* 16 MiB is the largest file accepted. */
    reset(16u*1024u*1024u);
    assert(aot_file_load_exact(path,file_size,&f)==AOT_OK && generated(f.bytes,file_size) && aot_file_release(&f)==AOT_OK);
    /* A failed release keeps ownership, so it can be retried. */
    reset(64);assert(aot_file_load_exact(path,64,&f)==AOT_OK);
    fail_free=1;assert(aot_file_release(&f)==AOT_PROTECTION_FAILED && f.bytes && f.size==64 && live==1);
    fail_free=0;assert(aot_file_release(&f)==AOT_OK && !f.bytes && !live);
    /* Supported-executable gate: a full-length executable with other bytes is
     * refused after hashing all of it, and the handle is always closed. */
    reset(13421192);assert(!aot_supported_executable() && position==file_size && opens==1 && closes==1);
    reset(13421191);assert(!aot_supported_executable() && position==file_size && closes==1);
    reset(13421192u+4096u);assert(!aot_supported_executable() && position<file_size && closes==1);
    reset(10);fail_read=1;assert(!aot_supported_executable() && closes==1);
    reset(10);fail_open=1;assert(!aot_supported_executable() && !opens);
    /* Module path: none, or truncated at the 1024-character buffer. */
    reset(10);name_length=0;assert(!aot_supported_executable() && !opens);
    reset(10);name_length=1024;assert(!aot_supported_executable() && !opens);
    reset(10);name_length=1023;assert(!aot_supported_executable() && opens==1 && closes==1);
    puts("owned file checks passed: SHA-256 known answers, exact read-only loading, refusals without leaks, supported-image gate");
    return 0;
}
