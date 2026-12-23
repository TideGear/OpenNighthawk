/* Staged Q21 regression: check_q21 path/to/VGAME.EXE (generated build).
 * With the free-fall bomb (weapon 1Eh) the display pass works out the impact
 * point ([bp-2Eh]/[bp-30h], 0xAD89-0xADD5), and the steering bracket's
 * half-width [DEBE] is computed from it at 0xAEA5-0xAEDB. The original skips
 * the calculation when banked 45 degrees or more. The pass is run from its
 * bank test (0xAD79) in both engines, for nine banks and a spread of heights,
 * pitches and headings:
 *  - below 45 degrees the fix changes nothing;
 *  - at 45 degrees or more with the fix, the impact point is the one the
 *    original works out in level flight, the stack is balanced at 0xAE43 and
 *    no marker was projected or drawn; without it the point stays stale;
 *  - the width that follows is the level flight's at every bank;
 *  - both engines end in the same state. */
#include "fixes.h"
#include "matched.h"
#include "reloc_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static machine_t m;
static int failures;
#undef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); failures++; } } while(0)
enum { STACK=0xF000, FRAME=0xF100, DS_SEG=0x1000+0x1E42 };
static int run(machine_t *mm)
{
    cpu_t *c=&mm->cpu;
    while(c->icount<c->stop_at) {
        if(mm->trap_on && c->seg[S_CS]==mm->trap_cs && c->ip==mm->trap_ip && c->r[R_SP]==mm->trap_sp) return RUN_TRAP;
        if(recomp_override_step(mm)>0) continue;
        if(mm->engine==ENGINE_RECOMP && recomp_run(mm)) continue;
        if(cpu_step(c)) return RUN_FAULT;
    }
    return RUN_SLICE;
}
static void put(uint16_t at,uint16_t v) { seg_write16(&m.cpu,DS_SEG,at,v); }
typedef struct { uint16_t height, pitch, heading; } attitude;
static void prepare(const rc_module *mod,const uint8_t *file,size_t len,const attitude *at,uint16_t bank,int fixed,int engine)
{
    memset(m.mem,0,MEM_SIZE); cpu_init(&m.cpu,m.mem); m.cpu.user=&m;
    m.engine=engine; m.ips=MACHINE_DEFAULT_IPS;
    fixes_enable("all",0); fixes_enable("Q21",fixed);
    recomp_module_load(NULL,&m,"VGAME.EXE",file,len,MODLOAD_EXEC,0x1000,0x1000);
    CHECK(test_load_generated_image(m.mem,MEM_SIZE,mod,0x1000));
    m.cpu.seg[S_CS]=0x1000; m.cpu.seg[S_DS]=m.cpu.seg[S_SS]=(uint16_t)(0x1000+0x1E42);
    m.cpu.r[R_SP]=STACK; m.cpu.r[R_BP]=FRAME; m.cpu.r[R_SI]=0xABCD; m.cpu.r[R_DI]=0x4321;
    m.cpu.icount=1000;
    put(0x2DF2,bank); put(0x2DF0,at->pitch); put(0x2DEE,at->heading); put(0x2DF4,at->height);
    put(0xC0D0,0x4000); put(0xC0DE,0x3000);
    put(0x3D94,3); put((uint16_t)(3*16-0x4D30),0x4040); put((uint16_t)(3*16-0x4D2E),0x3010);     /* the designated target */
    put(FRAME-0x12,0x1E); put(FRAME-0x2E,0x7777); put(FRAME-0x30,0x6666); put(0xDEBE,0x1234);
    put(0x4A10,0x5555); put(0x4A18,0x4444);
}
/* Run from one address of the routine to another on the same stack level (or one word deeper). Translated code
 * does not come back to the dispatcher at every address, so the second engine is stopped by the clock the
 * interpreter took, and must stand at the same place. */
static uint64_t took[2];
static int until(uint16_t from,uint16_t to,uint16_t depth,int leg)
{
    if(m.engine==ENGINE_RECOMP) {
        m.cpu.ip=from; m.trap_on=0; m.cpu.stop_at=m.cpu.icount+took[leg]; run(&m);
        return m.cpu.ip==to && m.cpu.r[R_SP]==(uint16_t)(STACK-depth);
    }
    const uint64_t start=m.cpu.icount;
    m.cpu.ip=from; m.trap_on=1; m.trap_cs=0x1000; m.trap_ip=to; m.trap_sp=(uint16_t)(STACK-depth);
    m.cpu.stop_at=m.cpu.icount+20000;
    const int r=run(&m); m.trap_on=0; took[leg]=m.cpu.icount-start; return r==RUN_TRAP;
}
static void equal(const cpu_t *c,const uint8_t *memory)
{
    CHECK(!memcmp(c->r,m.cpu.r,sizeof c->r));
    CHECK(!memcmp(c->seg,m.cpu.seg,sizeof c->seg));
    CHECK(c->flags==m.cpu.flags && c->ip==m.cpu.ip && c->icount==m.cpu.icount);
    CHECK(!memcmp(memory,m.mem,MEM_SIZE));
}
int main(int argc,char **argv)
{
    if(argc!=2) { fprintf(stderr,"usage: check_q21 path/to/VGAME.EXE\n"); return 2; }
    FILE *f=fopen(argv[1],"rb"); if(!f) return 2;
    fseek(f,0,SEEK_END); long len=ftell(f); rewind(f); if(len<=0) return 2;
    uint8_t *file=malloc((size_t)len),*saved=malloc(MEM_SIZE);
    m.mem=calloc(1,MEM_SIZE); if(!file||!saved||!m.mem) return 2;
    if(fread(file,1,(size_t)len,f)!=(size_t)len) return 2; fclose(f);
    const rc_module *mod=NULL;
    for(unsigned k=0;k<RC_NMODULES;k++) if(!strcmp(RC_MODULES[k]->name,"VGAME.EXE")) mod=RC_MODULES[k];
    if(!mod) return 2;
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    unsigned checks=0;
    /* [2DF2] is the signed bank; the original's test is |bank| >= 2000h with the 16-bit abs, compared signed. */
    const uint16_t banks[]={0,0x1FFF,0xE001,0x2000,0xE000,0x4000,0x7FFF,0xC000,0x8000};
    const int steep[]={0,0,0,1,1,1,1,1,0};      /* 8000h: abs stays negative, so it passes the original's signed test */
    static const attitude at[]={{400*4,0,0},{3000,0,0x2345},{3000,0xF800,0x9000},{12000,0x0800,0xC123},{200,0xE000,0x7FFF},{30000,0,0x4000}};
    for(unsigned a=0;a<sizeof at/sizeof at[0];a++) {
        /* What the original works out in level flight. */
        prepare(mod,file,(size_t)len,&at[a],0,0,ENGINE_INTERP);
        CHECK(until(0xAD79,0xADD8,2,0));
        const uint16_t x=seg_read16(&m.cpu,DS_SEG,FRAME-0x2E),y=seg_read16(&m.cpu,DS_SEG,FRAME-0x30);
        CHECK(x!=0x7777&&y!=0x6666);
        CHECK(until(0xAEA5,0xAEDE,2,1));
        const uint16_t width=seg_read16(&m.cpu,DS_SEG,0xDEBE);
        uint64_t gentle=0;
        for(unsigned k=0;k<sizeof banks/sizeof banks[0];k++) for(int fixed=0;fixed<2;fixed++) {
            cpu_t reference={0};
            for(int engine=ENGINE_INTERP;engine<=ENGINE_RECOMP;engine++) {
                prepare(mod,file,(size_t)len,&at[a],banks[k],fixed,engine);
                if(steep[k]) CHECK(until(0xAD79,0xAE43,0,0)); else CHECK(until(0xAD79,0xADD8,2,0));
                const uint16_t nx=seg_read16(&m.cpu,DS_SEG,FRAME-0x2E),ny=seg_read16(&m.cpu,DS_SEG,FRAME-0x30);
                if(steep[k]&&!fixed) CHECK(nx==0x7777&&ny==0x6666); else CHECK(nx==x&&ny==y);
                CHECK(seg_read16(&m.cpu,DS_SEG,0x4A10)==0x5555&&seg_read16(&m.cpu,DS_SEG,0x4A18)==0x4444);  /* nothing projected yet */
                if(!steep[k]) { if(!fixed) gentle=m.cpu.icount; else CHECK(m.cpu.icount==gentle); }       /* below 45 degrees: the original's clock */
                if(engine==ENGINE_INTERP) { reference=m.cpu; memcpy(saved,m.mem,MEM_SIZE); } else equal(&reference,saved);
                CHECK(until(0xAE9F,0xAEDE,steep[k]?0:2,1));
                if(!steep[k]||fixed) CHECK(seg_read16(&m.cpu,DS_SEG,0xDEBE)==width);
                checks++;
            }
        }
    }
    recomp_shutdown(&m); free(m.mem); free(file); free(saved);
    printf("Q21: %u staged runs; both engines; the impact point and the bracket's width are the level flight's at every bank, and the marker stays hidden when banked 45 degrees or more; %d failures\n",checks,failures);
    return failures?1:0;
}
