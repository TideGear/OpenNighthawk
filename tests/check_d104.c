/* Staged D104 regression: check_d104 path/to/ISOUND.117 (generated build).
 * Calls the PC speaker driver's request entry (019C:008E) as the game does, the airspeed pushed before request 17h, in both
 * engines with D104 off and on, whole and one instruction at a time. Off, the engine speed word [0250] becomes 23 whatever the
 * speed; on, it is the airspeed up to 700. Registers, flags, clock and memory agree between the engines, and the fix changes
 * nothing but that word (and the clock by the clamp's one instruction). */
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
enum { LOAD=0x1000, CODE=LOAD+0x019C, STACK_SEG=0x5000, STACK=0xF000, BACK_SEG=0x4000 };
static int run(machine_t *mm)
{
    cpu_t *c=&mm->cpu;
    while(c->icount<c->stop_at) {
        if(c->seg[S_CS]==BACK_SEG) return RUN_TRAP;
        if(mm->trap_on && c->seg[S_CS]==mm->trap_cs && c->ip==mm->trap_ip && c->r[R_SP]==mm->trap_sp) return RUN_TRAP;
        if(recomp_override_step(mm)>0) continue;
        if(mm->engine==ENGINE_RECOMP && recomp_run(mm)) continue;
        if(cpu_step(c)) return RUN_FAULT;
    }
    return RUN_SLICE;
}
static uint16_t prepare(const rc_module *mod,const uint8_t *file,size_t len,uint16_t speed,int fixed,int engine)
{
    memset(m.mem,0,MEM_SIZE); cpu_init(&m.cpu,m.mem); m.cpu.user=&m;
    m.engine=engine; m.ips=MACHINE_DEFAULT_IPS;
    for(unsigned k=0;k<8;k++) m.cpu.r[k]=(uint16_t)(0x1111*(k+1));
    m.cpu.seg[S_SS]=STACK_SEG; m.cpu.seg[S_DS]=m.cpu.seg[S_ES]=0x6000; m.cpu.r[R_SP]=STACK;
    fixes_enable("all",0); fixes_enable("D104",fixed);
    recomp_module_load(NULL,&m,"ISOUND.117",file,len,MODLOAD_OVERLAY,LOAD,LOAD);
    CHECK(test_load_generated_image(m.mem,MEM_SIZE,mod,LOAD));
    cpu_push16(&m.cpu,speed); cpu_push16(&m.cpu,0x17);
    cpu_push16(&m.cpu,BACK_SEG); cpu_push16(&m.cpu,0);
    m.cpu.seg[S_CS]=CODE; m.cpu.ip=0x008E; m.cpu.icount=1000; m.trap_on=0;
    return seg_read16(&m.cpu,CODE,0x009D);                 /* mov ax, DS (relocated) at 009C */
}
int main(int argc,char **argv)
{
    if(argc!=2) { fprintf(stderr,"usage: check_d104 path/to/ISOUND.117\n"); return 2; }
    FILE *f=fopen(argv[1],"rb"); if(!f) return 2;
    fseek(f,0,SEEK_END); long len=ftell(f); rewind(f); if(len<=0) return 2;
    uint8_t *file=malloc((size_t)len),*saved=malloc(MEM_SIZE);
    m.mem=calloc(1,MEM_SIZE); if(!file||!saved||!m.mem) return 2;
    if(fread(file,1,(size_t)len,f)!=(size_t)len) return 2; fclose(f);
    const rc_module *mod=NULL;
    for(unsigned k=0;k<RC_NMODULES;k++) if(!strcmp(RC_MODULES[k]->name,"ISOUND.117")) mod=RC_MODULES[k];
    if(!mod) return 2;
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    unsigned checks=0;
    static const uint16_t speeds[]={0,1,23,176,450,699,700,701,2000,0xFFFF};
    for(unsigned k=0;k<sizeof speeds/sizeof *speeds;k++) for(int fixed=0;fixed<2;fixed++) {
        cpu_t reference={0};
        for(int engine=ENGINE_INTERP;engine<=ENGINE_RECOMP;engine++) for(int single=0;single<2;single++) {
            const uint16_t ds=prepare(mod,file,(size_t)len,speeds[k],fixed,engine);
            for(int n=0;n<500 && m.cpu.seg[S_CS]!=BACK_SEG;n++) { m.cpu.stop_at=m.cpu.icount+(single?1:200); run(&m); }
            CHECK(m.cpu.seg[S_CS]==BACK_SEG && m.cpu.ip==0 && m.cpu.r[R_SP]==STACK-4);
            const uint16_t want=!fixed?23:(int16_t)speeds[k]>700?700:speeds[k];
            CHECK(seg_read16(&m.cpu,ds,0x0250)==want);
            if(engine==ENGINE_INTERP && !single) { reference=m.cpu; memcpy(saved,m.mem,MEM_SIZE); }
            else {
                CHECK(!memcmp(reference.r,m.cpu.r,sizeof reference.r) && !memcmp(reference.seg,m.cpu.seg,sizeof reference.seg));
                CHECK(reference.flags==m.cpu.flags && reference.icount==m.cpu.icount);
                CHECK(!memcmp(saved,m.mem,MEM_SIZE));
            }
            checks++;
        }
    }
    recomp_shutdown(&m); free(m.mem); free(file); free(saved);
    printf("D104: %u staged runs; both states/engines, whole and single-step; %d failures\n",checks,failures);
    return failures?1:0;
}
