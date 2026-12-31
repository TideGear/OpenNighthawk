/* The harness of the fix plan's staged checks (check_wave1.c, check_wave2.c, check_wave3.c): the shipped program in memory, a state
 * set up just before the instruction in question, both engines, the fix off and on. */
#pragma once
#include "fixes.h"
#include "matched.h"
#include "reloc_image.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static machine_t m;
static int failures;
static unsigned runs;
#undef CHECK
#define CHECK(x) do { if (!(x)) { if (failures++ < 40) fprintf(stderr,"line %d (%s, fix %d, engine %d): %s\n",__LINE__,now_id,now_on,m.engine,#x); } } while(0)
static const char *now_id = "";
static int now_on;
enum { STACK=0xF000, FRAME=0xF100, CS_SEG=0x1000 };
typedef struct { const char *name; const rc_module *mod; uint8_t *file; size_t len; uint16_t ds; uint8_t *image; } program;
static program vgame = { "VGAME.EXE", NULL, NULL, 0, 0x1000+0x1E42, NULL }, start = { "START.EXE", NULL, NULL, 0, 0x1000+0x0A95, NULL };
static uint16_t ds;
static uint8_t *saved;
static uint64_t took[4096]; static int step_;                  /* the interpreter's clock for each step of a case */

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
static void put(uint16_t at,uint16_t v) { seg_write16(&m.cpu,ds,at,v); }
static uint16_t get(uint16_t at) { return seg_read16(&m.cpu,ds,at); }
static void bp(int off,uint16_t v) { put((uint16_t)(FRAME+off),v); }        /* SS is DS, as in the game */
static uint16_t bpv(int off) { return get((uint16_t)(FRAME+off)); }
static void prepare(program *p,int engine)
{
    const uint32_t at=(uint32_t)CS_SEG<<4;
    memset(m.mem,0,MEM_SIZE); cpu_init(&m.cpu,m.mem); m.cpu.user=&m;
    m.engine=engine; m.ips=MACHINE_DEFAULT_IPS; m.trap_on=0; ds=p->ds;
    static program *registered;                                     /* once per program: the load hashes the whole file */
    if(registered!=p) { recomp_module_load(NULL,&m,p->name,p->file,p->len,MODLOAD_EXEC,CS_SEG,CS_SEG); registered=p; }
    if(!p->image) {
        CHECK(test_load_generated_image(m.mem,MEM_SIZE,p->mod,CS_SEG));
        p->image=malloc(MEM_SIZE-at); if(!p->image) exit(2);
        memcpy(p->image,m.mem+at,MEM_SIZE-at);
    } else memcpy(m.mem+at,p->image,MEM_SIZE-at);
    m.cpu.seg[S_CS]=CS_SEG; m.cpu.seg[S_DS]=m.cpu.seg[S_SS]=ds; m.cpu.seg[S_ES]=ds;
    m.cpu.r[R_SP]=STACK; m.cpu.r[R_BP]=FRAME; m.cpu.r[R_SI]=0xABCD; m.cpu.r[R_DI]=0x4321;
    m.cpu.icount=1000; step_=0;
}
/* Run from `from` until one of two addresses at the starting stack level plus `deeper` words. The interpreter
 * looks at every instruction; translated code does not stop at addresses, so it gets the interpreter's clock. */
static uint16_t reach(uint16_t from,uint16_t a,uint16_t b,int popped)
{
    cpu_t *c=&m.cpu; const uint64_t t0=c->icount;
    const uint16_t sp=(uint16_t)(c->r[R_SP]+2*popped);
    c->ip=from;
    if(m.engine==ENGINE_RECOMP) { c->stop_at=t0+took[step_++]; run(&m); return c->r[R_SP]==sp ? c->ip : 0; }
    c->stop_at=t0+100000;
    do { if(recomp_override_step(&m)<=0 && cpu_step(c)) return 0; } while(c->icount<c->stop_at && !((c->ip==a||c->ip==b)&&c->r[R_SP]==sp));
    took[step_++]=c->icount-t0;
    return c->ip;
}
static cpu_t reference;
static void same(void)
{
    runs++;
    if(m.engine==ENGINE_INTERP) { reference=m.cpu; memcpy(saved,m.mem,MEM_SIZE); return; }
    CHECK(!memcmp(reference.r,m.cpu.r,sizeof reference.r)&&!memcmp(reference.seg,m.cpu.seg,sizeof reference.seg));
    CHECK(reference.ip==m.cpu.ip&&reference.icount==m.cpu.icount);
    CHECK(!memcmp(saved,m.mem,MEM_SIZE));
}
/* Every case twice (fix off, on) and in both engines. */
/* Only this fix, off or on. F117_STAGE_ALSO names one more that is on throughout: do the two get along? */
static void only(const char *id,int on)
{
    const char *also=getenv("F117_STAGE_ALSO");
    now_id=id; now_on=on; fixes_enable("all",0); fixes_enable(id,on);
    if(also&&*also&&!fixes_enable(also,1)) { fprintf(stderr,"no fix %s\n",also); exit(2); }
}
#define BOTH(id_,prog_) for(int on=0;on<2;on++) for(int e_=(only((id_),on),ENGINE_INTERP); \
    e_<=ENGINE_RECOMP&&(prepare(&(prog_),e_),1);e_++)
static uint16_t near_call(uint16_t ip,int n,const uint16_t *args)         /* a near routine; its return address is 0FF00h */
{
    for(int i=n-1;i>=0;i--) { m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],args[i]); }
    m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],0xFF00);
    return reach(ip,0xFF00,0xFF00,1);
}

static int load(program *p,const char *path)
{
    FILE *f=fopen(path,"rb"); if(!f) return 0;
    fseek(f,0,SEEK_END); const long n=ftell(f); rewind(f);
    p->len=(size_t)n; p->file=n>0?malloc((size_t)n):NULL;
    const int ok=p->file&&fread(p->file,1,(size_t)n,f)==(size_t)n; fclose(f);
    for(unsigned k=0;k<RC_NMODULES;k++) if(!strcmp(RC_MODULES[k]->name,p->name)) p->mod=RC_MODULES[k];
    return ok&&p->mod;
}
