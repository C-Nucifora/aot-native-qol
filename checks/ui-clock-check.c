#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_clock.h"
#include "ui_clock_provider.h"
#define FIELD(o,t,n) (*(t *)((uint8_t *)(o)+(n)))
static float received;static unsigned calls;
static unsigned long thread=77;static int permitted=1;
unsigned long GetCurrentThreadId(void){return thread;}
static int permit(void *context){assert(context==(void *)9);return permitted;}
static int native_update(void *root,float seconds){(void)root;received=seconds;calls++;return 37;}
static int read_clock(void *context,void *root,UiClockSample *out){(void)root;*out=*(UiClockSample *)context;return 1;}
static int near(float a,float b){return fabsf(a-b)<0.000001f;}
int main(void){
    UiClockSample sample={1./240,1.f/60,1,1,1,1,1,1};
    uintptr_t table[4]={0,0,0,(uintptr_t)native_update};void *root=table;
    UiClockAdapter adapter={read_clock,&sample};
    for(unsigned rate=60;rate<=240;rate+=60){
        sample.elapsed_seconds=1./rate;double total=0;
        for(unsigned i=0;i<rate;i++)total+=ui_clock_seconds(1.f/60,&sample);
        assert(fabs(total-1)<0.000001);
    }
    sample.elapsed_seconds=1./240;
    assert(ui_clock_update(&adapter,&root,1.f/60)==37&&calls==1&&near(received,1.f/240));
    /* Already measured / pacing0 / native30 / paused UI remain unchanged. */
    sample.elapsed_seconds=1./120;assert(near(ui_clock_seconds(1.f/240,&sample),1.f/240));sample.elapsed_seconds=1./240;
    sample.pacing_mode=0;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));sample.pacing_mode=1;
    sample.native_mode=2;assert(near(ui_clock_seconds(1.f/30,&sample),1.f/30));sample.native_mode=1;
    sample.time_scale=0;assert(ui_clock_seconds(0,&sample)==0);
    sample.time_scale=.25f;assert(near(ui_clock_seconds(.25f/60,&sample),.25f/240));
    /* Time scale is corrected only within (0,16]; outside it passes through. */
    sample.time_scale=16;assert(near(ui_clock_seconds(16.f/60,&sample),16.f/240));
    sample.time_scale=17;assert(near(ui_clock_seconds(17.f/60,&sample),17.f/60));
    sample.time_scale=0;assert(ui_clock_seconds(1e-8f,&sample)==1e-8f);
    sample.time_scale=1;sample.sim_seconds=1.f/240;
    sample.elapsed_seconds=1./120;assert(near(ui_clock_seconds(1.f/240,&sample),1.f/240));sample.elapsed_seconds=1./240;sample.sim_seconds=1.f/60;
    sample.current_frame=0;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));sample.current_frame=1;
    sample.authorized=0;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));sample.authorized=1;
    sample.owner_thread=0;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));sample.owner_thread=1;
    sample.elapsed_seconds=NAN;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));
    sample.elapsed_seconds=INFINITY;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));
    sample.elapsed_seconds=-1;assert(near(ui_clock_seconds(1.f/60,&sample),1.f/60));
    sample.elapsed_seconds=.2;assert(near(ui_clock_seconds(1.f/60,&sample),.05));
    sample.elapsed_seconds=0;assert(ui_clock_seconds(1.f/60,&sample)==0);
    /* Native provider: only the three proven UI roots, on the clock owner
     * thread, with permission; each clock field comes from its own offset. */
    uint8_t *image=calloc(1,0xc7a46c);assert(image);
    void *roots[4]={table,table,table,table};UiClockSample got;
    FIELD(image,void *,0xc209f0)=&roots[0];FIELD(image,void *,0xc209e8)=&roots[1];FIELD(image,void *,0xc20a08)=&roots[2];
    FIELD(image,unsigned,0xc7a468)=1;FIELD(image,unsigned,0xc48d78)=1;
    FIELD(image,float,0xc7a420)=1.f/60;FIELD(image,float,0xc7a424)=1.f/240;FIELD(image,float,0xc7a428)=1;
    UiClockProvider provider={image,77,permit,(void *)9};
    for(unsigned i=0;i<3;i++){
        memset(&got,0,sizeof(got));
        assert(ui_clock_read_native(&provider,&roots[i],&got) && got.authorized && got.owner_thread && got.current_frame);
        assert(got.native_mode==1 && got.pacing_mode==1 && got.sim_seconds==1.f/60 && got.elapsed_seconds==(double)(1.f/240) && got.time_scale==1);
    }
    FIELD(image,unsigned,0xc7a468)=2;FIELD(image,unsigned,0xc48d78)=0;FIELD(image,float,0xc7a428)=.5f;
    assert(ui_clock_read_native(&provider,&roots[0],&got) && got.native_mode==2 && got.pacing_mode==0 && got.time_scale==.5f);
    FIELD(image,unsigned,0xc7a468)=1;FIELD(image,unsigned,0xc48d78)=1;FIELD(image,float,0xc7a428)=1;
    assert(!ui_clock_read_native(&provider,&roots[3],&got));
    thread=78;assert(!ui_clock_read_native(&provider,&roots[0],&got));thread=77;
    permitted=0;assert(!ui_clock_read_native(&provider,&roots[0],&got));permitted=1;
    assert(!ui_clock_read_native(0,&roots[0],&got) && !ui_clock_read_native(&provider,&roots[0],0));
    provider.permit=0;assert(!ui_clock_read_native(&provider,&roots[0],&got));provider.permit=permit;
    provider.image=0;assert(!ui_clock_read_native(&provider,&roots[0],&got));provider.image=image;
    /* End to end: a proven root is corrected once; an unproven root, another
     * thread, native 30 Hz or pacing 0 pass the native delta through. */
    UiClockAdapter native={ui_clock_read_native,&provider};calls=0;
    assert(ui_clock_update(&native,&roots[1],1.f/60)==37 && calls==1 && near(received,1.f/240));
    assert(ui_clock_update(&native,&roots[3],1.f/60)==37 && calls==2 && near(received,1.f/60));
    thread=78;assert(ui_clock_update(&native,&roots[2],1.f/60)==37 && calls==3 && near(received,1.f/60));thread=77;
    FIELD(image,unsigned,0xc7a468)=2;assert(ui_clock_update(&native,&roots[0],1.f/30)==37 && near(received,1.f/30));
    FIELD(image,unsigned,0xc7a468)=1;FIELD(image,unsigned,0xc48d78)=0;
    assert(ui_clock_update(&native,&roots[0],1.f/60)==37 && calls==5 && near(received,1.f/60));
    free(image);
    puts("UI clock host cases passed: real-time duration, no double correction, native30, pause/time scale, permission/frame gates, native provider roots/thread/fields");
}
