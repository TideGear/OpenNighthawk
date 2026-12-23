/* Staged checks of the fix plan's first wave: check_wave1 path/to/VGAME.EXE path/to/START.EXE (generated build).
 * Each case stages the state just before one faulty instruction, runs the original code to the next decision in
 * both engines with the fix off and on, and compares the outcome with what the rule in docs/bugs.md asks for.
 * Off must show the original's fault; on must show the corrected result; both engines must end in the same state. */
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
static uint64_t took[64]; static int step_;                  /* the interpreter's clock for each step of a case */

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
    recomp_module_load(NULL,&m,p->name,p->file,p->len,MODLOAD_EXEC,CS_SEG,CS_SEG);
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
#define BOTH(id_,prog_) for(int on=0;on<2;on++) for(int e_=(now_id=(id_),now_on=on,fixes_enable("all",0),fixes_enable((id_),on),ENGINE_INTERP); \
    e_<=ENGINE_RECOMP&&(prepare(&(prog_),e_),1);e_++)
static uint16_t near_call(uint16_t ip,int n,const uint16_t *args)         /* a near routine; its return address is 0FF00h */
{
    for(int i=n-1;i>=0;i--) { m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],args[i]); }
    m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],0xFF00);
    return reach(ip,0xFF00,0xFF00,1);
}

static void countermeasures(void)
{
    static const uint16_t set[][8]={   /* kind and timer of the four records */
        {0,0,1,5,2,7,0,0},{0,0,1,1,2,7,1,3},{0,0,0,0,2,1,1,1},{0,0,1,0,2,4,2,9},{0,0,1,1,2,1,1,1},{0,0,0,0,0,0,0,0} };
    for(unsigned s=0;s<sizeof set/sizeof set[0];s++) for(int which=0;which<2;which++) BOTH(which?"D110T":"D110",vgame) {
        for(int k=0;k<4;k++) { put((uint16_t)(0x39DE +12*k),set[s][2*k]); put((uint16_t)(0x39E0+12*k),set[s][2*k+1]); }
        CHECK(near_call(0x4738,0,NULL)==0xFF00);
        int counted=0;
        for(int k=0;k<4;k++) {
            const uint16_t was=set[s][2*k+1]; const int runs_now=was&&(!counted||(which&&on)); if(was) counted=1;
            const uint16_t timer=(uint16_t)(was-(runs_now?1:0));
            CHECK(get((uint16_t)(0x39E0+12*k))==timer);
            CHECK(get((uint16_t)(0x39DE +12*k))==(!which&&on&&runs_now&&!timer?0:set[s][2*k]));
        }
        same();
    }
    /* D121: stock of 3; what is free decides. The round stays unless a record is free. */
    for(uint16_t kind=1;kind<4;kind++) for(int busy=0;busy<16;busy++) for(int damage=0;damage<2;damage++) BOTH("D121",vgame) {
        for(int k=0;k<4;k++) put((uint16_t)(0x39E0+12*k),busy>>k&1?20:0);
        put((uint16_t)(0x3668+2*kind),3); put(0x3664,damage?0x40:0); bp(4,kind); bp(-4,0xFFFF);
        const int full=kind==3?(busy&1)&&!damage:(busy>>1)==7;
        CHECK(reach(0x4637,0x4644,0x4655,0)==(on&&full?0x4655:0x4644));
        CHECK(get((uint16_t)(0x3668+2*kind))==(on&&full?3:2));
        same();
    }
    /* D122 again, from the entry of the routine that places a flare or chaff: a missile that followed the old one in
     * this record loses its mark, the other missiles keep theirs. */
    for(uint16_t kind=1;kind<3;kind++) for(uint16_t slot=0;slot<8;slot++) for(uint16_t k=1;k<4;k++) BOTH("D122",vgame) {
        for(int i=0;i<4;i++) put((uint16_t)(0x39E0+12*i),i==k?0:20);
        put(0x368E,8); put(0x3686,1); bp(4,kind); bp(-4,0xFFFF);
        bp(-0x1E,slot); bp(-0x22,k); m.cpu.r[R_AX]=1; CHECK(reach(0x71B4,0x71B7,0x71B7,0)==0x71B7);
        bp(-4,0xFFFF); bp(-2,0);
        CHECK(reach(0x4657,0x470B,0x470B,0)==0x470B);
        CHECK(bpv(-4)==k&&get((uint16_t)(0x39DE +12*k))==kind&&get((uint16_t)(0x39E0+12*k))==(9-2)*8);
        put((uint16_t)(0x3C3A+28*slot),8000); put((uint16_t)(0x3C3C+28*slot),8000); put((uint16_t)(0x3C40+28*slot),10); put((uint16_t)(0x3C42+28*slot),0); put((uint16_t)(0x3C48+28*slot),100);
        const uint16_t a[5]={slot,8100,9000,1000,0}; for(int i=4;i>=0;i--) { m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],a[i]); }
        CHECK(reach(0x71A7,0x71AA,0x71AA,0)==0x71AA);
        CHECK(get((uint16_t)(0x3C48+28*slot))==(on?100:0));
        same();
    }
    /* D122: a missile heading north, a flare 1,000 cells behind it, seen before or not. */
    for(uint16_t slot=0;slot<8;slot++) for(uint16_t k=1;k<4;k++) for(int seen=0;seen<4;seen++) BOTH("D122",vgame) {
        const uint16_t r=(uint16_t)(28*slot);
        for(int i=0;i<8;i++) { m.cpu.r[R_DI]=(uint16_t)(28*i); m.cpu.r[R_AX]=100; CHECK(reach(0x551B,0x551F,0x551F,0)==0x551F); }
        bp(-0x1E,slot); bp(-0x22,k);
        if(seen) { m.cpu.r[R_AX]=1; CHECK(reach(0x71B4,0x71B7,0x71B7,0)==0x71B7); }
        if(seen==2) { m.cpu.r[R_DI]=r; m.cpu.r[R_AX]=100; CHECK(reach(0x6661,0x6665,0x6665,0)==0x6665); }      /* launched anew */
        if(seen==3) { bp(-4,k); m.cpu.r[R_BX]=(uint16_t)(12*k); m.cpu.r[R_AX]=1; CHECK(reach(0x46AF,0x46B3,0x46B3,0)==0x46B3); }  /* a new flare */
        put((uint16_t)(0x3C3A+r),8000); put((uint16_t)(0x3C3C+r),8000); put((uint16_t)(0x3C40+r),10); put((uint16_t)(0x3C42+r),0); put((uint16_t)(0x3C48+r),100);
        const uint16_t a[5]={slot,8100,9000,1000,0}; for(int i=4;i>=0;i--) { m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],a[i]); }
        CHECK(reach(0x71A7,0x71AA,0x71AA,0)==0x71AA);
        CHECK(m.cpu.r[R_AX]==0&&get((uint16_t)(0x3C48+r))==(on&&seen!=1?100:0));
        same();
    }
}

static void counter_and_seekers(void)
{
    static const uint16_t frames[]={0,1,4000,32767,32768,40001,50000,65535};
    for(unsigned f=0;f<8;f++) for(uint16_t s=8;s<=30;s+=7) BOTH("D111",vgame) {
        const uint16_t v=frames[f]; put(0x3D8E,v); put(0x368E,s); put(0xB198,s); put(0xB19A,1);
        CHECK(reach(0x6275,0x6282,0x6282,0)==0x6282); if(on||v<32768) CHECK(m.cpu.r[R_DX]==v%(16*s));
        CHECK(reach(0x47D6,0x47E3,0x47E3,0)==0x47E3); if(on||v<32768) CHECK(bpv(-0xA)==(v>>1)%s); else CHECK(!bpv(-0xA)||bpv(-0xA)>0x8000);
        CHECK(reach(0xB00E,0xB016,0xB016,0)==0xB016); if(on||v<32768) CHECK(m.cpu.r[R_DX]==v%s);
        same();
    }
    /* D112 and D114: a missile due south of the jet flying north at it, the jet turning full circle. */
    static const struct { uint16_t type; int16_t kind; int tail; } M[]={{16,-1,1},{17,0,0},{9,-1,1},{7,0,0},{32,0,0},{39,0,0},{1,1,0},{4,3,0}};
    for(unsigned i=0;i<8;i++) for(uint32_t h=0;h<0x10000;h+=0x400) BOTH("D112",vgame) {
        put(0x3C4A,M[i].type); put(0x3C3A,8000); put(0x3C3C,9000); put(0x3C40,20); put(0x3C48,100); put(0x3C42,0); put(0x2DEE,(uint16_t)h);
        const uint16_t a[5]={0,8000,8000,1000,(uint16_t)M[i].kind};
        CHECK(near_call(0x7243,5,a)==0xFF00);
        int d=(int16_t)(uint16_t)(0-h); if(d<0&&d!=-32768) d=-d;
        const int limited=on?M[i].tail:M[i].kind==0;
        CHECK(m.cpu.r[R_AX]==(limited&&d>0x2000?0:1));
        same();
    }
    for(uint32_t h=0x7FFE;h<=0x8002;h++) BOTH("D114",vgame) {                /* the missile's own heading: the jet is behind it */
        put(0x3C4A,1); put(0x3C3A,8000); put(0x3C3C,9000); put(0x3C40,20); put(0x3C48,100); put(0x3C42,(uint16_t)h);
        const uint16_t a[5]={0,8000,8000,1000,1};
        CHECK(near_call(0x7243,5,a)==0xFF00);
        CHECK(m.cpu.r[R_AX]==(!on&&h==0x8000?1:0));
        same();
    }
}

static void own_switches(void)
{
    for(uint32_t w=0;w<0x400;w++) BOTH("D113",vgame) {
        put(0x9B34,(uint16_t)w); put(0x3D8A,10);
        CHECK(reach(0x4566,0x45AB,0x45AB,0)==0x45AB);
        CHECK(get(0x3D8A)==((on?!(w&1):!w)?30:10));
        same();
    }
    for(uint32_t r=0;r<0x10000;r+=0x1000) BOTH("D114",vgame) {               /* weapon release, refused beyond 67.5 degrees of roll */
        put(0x2DF2,(uint16_t)r); const int d=abs((int16_t)r);
        CHECK(reach(0x7668,0x7675,0x76A2,0)==(d<=0x3000||(r==0x8000&&!on)?0x7675:0x76A2));
        same();
    }
    for(uint32_t r=0x7F00;r<=0x8100;r+=0x100) BOTH("D114",vgame) {           /* ejection and photo tests use the same answer */
        put(0x2DF2,(uint16_t)r); put(0x2DF0,0);
        CHECK(reach(0xCD2A,0xCD46,0xCD46,0)==0xCD46);
        CHECK(((int16_t)m.cpu.r[R_AX]>0)==(on||r!=0x8000));
        put(0x952E,(uint16_t)r); put(0x2DEE,0);
        CHECK(reach(0xA66E,0xA67D,0xA67D,0)==0xA67D);
        CHECK(((int16_t)m.cpu.r[R_AX]>0)==(on||r!=0x8000));
        same();
    }
    for(int busy=0;busy<16;busy++) for(int tank=0;tank<2;tank++) BOTH("D123",vgame) {
        for(int i=0;i<4;i++) put((uint16_t)(0x3C48+28*(8+i)),busy>>i&1?500:0);
        put(0x3680,2); put(0x3672+8,5); m.cpu.r[R_BX]=8; bp(-2,tank?0xFFFE:7);
        const int full=busy==15&&!tank;
        CHECK(reach(0x76F4,0x76F8,0x78FA,0)==(on&&full?0x78FA:0x76F8));
        CHECK(get(0x3672+8)==(on&&full?5:4));
        same();
    }
    /* D163: a target whose class is c; every weapon keeps its row but the two Rockeyes. */
    for(uint16_t w=0;w<16;w++) for(uint16_t c=0;c<16;c++) BOTH("D163",vgame) {
        const uint16_t row=on&&w==7?11:on&&w==11?7:w;
        put((uint16_t)(5*16-0x4D24),3); put((uint16_t)(0x3-0x39D0),c);
        const uint16_t a[2]={w,5}; const uint8_t want=mem_read8(&m.cpu,phys(ds,(uint16_t)(0x3898+16*row+c)));
        CHECK(near_call(0x8A67,2,a)==0xFF00);
        CHECK(m.cpu.r[R_AX]==(uint16_t)(int16_t)(int8_t)want);
        same();
    }
    for(uint16_t w=0;w<16;w++) for(uint16_t c=0;c<16;c++) BOTH("D163",start) {
        const uint16_t row=on&&w==7?11:on&&w==11?7:w; const uint8_t want=mem_read8(&m.cpu,phys(ds,(uint16_t)(0x1D86+16*row+c)));
        m.cpu.r[R_SI]=(uint16_t)(16*w); m.cpu.r[R_BX]=c;
        CHECK(reach(0x52B2,0x52B6,0x52B6,0)==0x52B6&&(uint8_t)m.cpu.r[R_AX]==want);
        CHECK(reach(0x52EA,0x52EE,0x52EE,0)==0x52EE&&(uint8_t)m.cpu.r[R_AX]==want&&m.cpu.r[R_SI]==16*w);
        same();
    }
}

static int32_t expected_signal(int range,int dist,int k,int quality,int skill)   /* 5582 for a pulse radar and a jet side-on */
{
    const int32_t e=(int32_t)((int64_t)(range-dist)*(k*(2*skill+quality+1))/range);
    return ((e>>1)*((0x40+0x20)>>1))>>4;
}
static void detection(void)
{
    /* D115: an F-5's radar, 40 km, on Elite over ground of strength 12. */
    for(int km=0;km<500;km+=km>480?1:7) BOTH("D115",vgame) {
        put(0x3686,3); put(0xC0D0,1000); put(0xC0DE,31500); put(0x2DF4,1000); put(0x2DEE,0x4000); put(0x9924,0x100); put(0x9926,0x8000);
        mem_write8(&m.cpu,phys(ds,(uint16_t)(0xB1A0+(31500>>11)*16+(1000>>11))),12);
        const uint16_t a[6]={1000,(uint16_t)(31500-64*km),1000,22,0xE500,0xE502};
        CHECK(near_call(0x5582,6,a)==0xFF00);
        const int32_t want=expected_signal(40,km,12,3,3);
        CHECK(get(0xE502)==km);
        if(on||(want*16<=32767&&want*16>=-32768)) CHECK((int16_t)m.cpu.r[R_AX]==want);
        if(on&&km>40) CHECK((int16_t)m.cpu.r[R_AX]<=0);
        same();
    }
    for(uint32_t v=0;v<6;v++) BOTH("D116",vgame) {
        static const uint16_t from[]={5,1,0,0xFFFF,0x8000,0x8001}; put(0x3D98,from[v]);
        CHECK(reach(0x5286,0x528A,0x528A,0)==0x528A);
        CHECK(get(0x3D98)==(on&&(int16_t)from[v]<0?from[v]:(uint16_t)(from[v]-1)));
        same();
    }
    for(uint16_t n=5;n<60;n+=9) for(uint16_t pick=1;pick<=n;pick++) BOTH("D131",vgame) {
        put(0xC0E0,n); m.cpu.r[R_BX]=pick; bp(-0xE,0x7777);
        const int empty=on&&pick==n;
        CHECK(reach(0x5974,0x5977,0x5960,0)==(empty?0x5960:0x5977)); CHECK(bpv(-0xE)==(empty?0x7777:pick));
        same();
    }
    /* D169: the first thing the scan does with each type of aircraft. */
    for(uint16_t type=0;type<29;type++) for(uint16_t slot=0;slot<13;slot+=6) BOTH("D169",vgame) {
        const uint16_t r=(uint16_t)(36*slot); const int friend_=type==8||type==10||type==21||type==28;
        put((uint16_t)(0xC180+r),type); put((uint16_t)(0xC182+r),0x020F); put((uint16_t)(0xC18C+r),240);
        m.cpu.r[R_SP]-=4; put(m.cpu.r[R_SP],0xFF00); put((uint16_t)(m.cpu.r[R_SP]+2),slot);
        const uint16_t sp=m.cpu.r[R_SP];
        if(on&&friend_) CHECK(reach(0x63F2,0xFF00,0xFF00,1)==0xFF00);
        else { m.cpu.r[R_SP]=sp; m.cpu.ip=0x63F2; CHECK(recomp_override_step(&m)<=0); }
        CHECK(get((uint16_t)(0xC18C+r))==(on&&friend_?0:240)&&get((uint16_t)(0xC182+r))==(on&&friend_?0x0207:0x020F));
        same();
    }
    /* D170 in the air: signal, EMV, radar, distance and night decide. */
    static const int16_t signals[]={-300,-2,0,1,30}; static const uint16_t radars[]={0,0xFFFF,5,19,16};
    for(int s=0;s<5;s++) for(int r=0;r<5;r++) for(int emv=70;emv<=130;emv+=30) for(int km=1;km<900;km=km<10?km+1:km*3) for(uint16_t night=0;night<2;night++) BOTH("D170",vgame) {
        put(0x3D8A,(uint16_t)emv); put(0x368A,night); put(0xC0D0,1000); put(0xC0DE,(uint16_t)(1000+64*km)); put(0xC16C+72,1000); put(0xC16E +72,1000);
        bp(4,2); bp(-0x14,radars[r]); bp(-0x1C,(uint16_t)signals[s]); bp(-0x10,0x7FFF);
        const int sum=signals[s]+emv>100, eye=r<2&&km<(night?4:8);
        const uint16_t want=(on?sum&&(signals[s]>0||eye):sum)?0x6513:0x66CD;
        CHECK(reach(0x6504,0x6513,0x66CD,0)==want);
        CHECK(bpv(-0x10)==(on&&signals[s]<=0&&r<2?km:0x7FFF));
        same();
    }
    for(int s=0;s<5;s++) for(int emv=70;emv<=130;emv+=10) BOTH("D170",vgame) {
        const int sum=signals[s]+emv>100, seen=sum&&(!on||signals[s]>0);
        put(0x3D8A,(uint16_t)emv); bp(-0x2A,(uint16_t)signals[s]);
        CHECK(reach(0x53D1,0x53DF,0x5566,0)==(seen?0x53DF:0x5566));
        m.cpu.r[R_AX]=(uint16_t)signals[s];
        CHECK(reach(0x5678,0x5681,0x5684,0)==(seen?0x5681:0x5684));
        same();
    }
    /* An aircraft radar looks forward only, the Mainstay's (16) all round: the aircraft turns through a full
     * circle with the jet due north of it. D114 closes the hole exactly behind. */
    static const uint16_t looks[]={5,19,16};
    for(int r=0;r<3;r++) for(uint32_t h=0;h<0x10000;h+=0x80) BOTH("D114",vgame) {
        put(0xC17A+72,(uint16_t)h); m.cpu.r[R_SI]=72; bp(-0x14,looks[r]); bp(-0xA,0); bp(-0x1C,50);
        CHECK(reach(0x6452,0x6489,0x6489,0)==0x6489);
        const int d=abs((int16_t)(uint16_t)h), ahead=(d>>8)<=0x30;
        CHECK(bpv(-0x1C)==(r==2||ahead||(h==0x8000&&!on)?50:0));
        same();
    }
}

/* D117, D118: enemy cannon rounds. */
static void cannon(void)
{
    for(uint16_t frame=0;frame<64;frame++) for(uint16_t own=4;own<16;own+=5) BOTH("D117",vgame) {
        const uint16_t mine=(uint16_t)(0xE47A+12*(own+(frame>>2&3)));
        put(0x3D8E,frame); put(0xB198,own); for(int k=0;k<20;k++) put((uint16_t)(0xE47A+12*k),1234);
        CHECK(reach(0x5876,0x588C,0x588C,0)==0x588C);
        for(int k=0;k<20;k++) { const uint16_t at=(uint16_t)(0xE47A+12*k); CHECK(get(at)==(at==mine&&!(on&&frame&3)?0:1234)); }
        same();
    }
    for(int p=-0x2000;p<=0x2000;p+=0x80) for(uint16_t i=1;i<12;i+=5) BOTH("D178",vgame) {      /* the round climbs as its fighter does */
        put((uint16_t)(0xC17C+36*i),(uint16_t)p); m.cpu.r[R_SI]=(uint16_t)(36*i); m.cpu.r[R_AX]=14; m.cpu.r[R_CX]=5; bp(-0x2A,14);
        CHECK(reach(0x5BA0,0x5BB9,0x5BB9,0)==0x5BB9);
        const int climb=(int16_t)get((uint16_t)(0xE484+12*5)), up=14*32*sin(p*3.14159265358979/32768)*(on?1:-1);
        CHECK(climb%32==0&&abs(climb-up)<=32&&(abs(p)<0x800||(climb>0)==((p>0)==on)));
        same();
    }
    for(uint16_t own=4;own<16;own+=5) for(uint16_t k=0;k<own+4;k++) BOTH("D117",vgame) {     /* a round on the ground: whose is it? */
        const int enemy=k>=own; put(0xB198,own); bp(-0x24,k); put(0xC0CC,8000); put(0xC0D6,9000);
        if(on&&enemy) CHECK(reach(0xA12D,0xA1D9,0xA1D9,0)==0xA1D9); else CHECK(reach(0xA12D,0xA135,0xA135,-2)==0xA135);
        same();
    }
    for(int far_=0;far_<2;far_++) for(int near_=0;near_<2;near_++) for(uint16_t k=0;k<8;k++) BOTH("D118",vgame) {
        put(0x4A10,far_?160:0xFFFF); bp(-0x38,near_?0:0xFFFF); bp(-0x24,k); put(0xB198,4); bp(-0x1E,1);
        const int seen=far_&&near_;
        CHECK(reach(0xA239,seen?0xA246:0xA1D9,0x9F9C,0)==(seen?0xA246:on?0x9F9C:0xA1D9));
        same();
    }
}

/* D168, D174: every enemy missile type, from a site and from an aircraft. The rule: far from the player, a missile
 * that needs its launcher keeps homing only while the launcher lives and tracks the player. */
static void launchers(void)
{
    static const uint16_t distance[]={0,512,513,5000};
    for(int which=0;which<2;which++) for(uint16_t type=1;type<40;type++) for(int d=0;d<4;d++) for(int state=0;state<4;state++)
    for(int from=0;from<5;from++) BOTH(which?"D174":"D168",vgame) {
        if(type>=22&&type<=30) continue;                                     /* the player's own weapons */
        static const int16_t who[]={7,0,-5,1,2}; const int tracks=state&1, dead=state>>1;
        const uint16_t kind=get((uint16_t)(0x33A0+18*type)); const int own=(int16_t)kind<=0||type==21;
        const int16_t launcher=who[from];
        for(int k=0;k<12;k++) { put((uint16_t)(0xB2D6+16*k),(uint16_t)((tracks?0x10:0)|(dead?0x80:0)|1)); put((uint16_t)(0xC182+36*k),(uint16_t)((tracks?8:0)|(dead?0x20:0)|3)); }
        bp(-0x12,type); bp(-0x1E,3); bp(-0x10,distance[d]); bp(-6,1); bp(-0x24,kind); put(0x3C50+28*3,(uint16_t)launcher);
        CHECK(reach(0x71C8,0x7209,0x7209,0)==0x7209);
        const int asks=distance[d]>512&&launcher!=1&&launcher!=2;
        const int homes=!asks||(which==0&&on&&own)||(tracks&&!(which==1&&on&&dead));
        CHECK(bpv(-6)==homes);
        same();
    }
}

/* D169N: a neutral aircraft that has seen the player leaves the alarm alone. */
static void neutrals(void)
{
    for(uint16_t type=0;type<29;type++) for(uint16_t slot=1;slot<13;slot+=5) BOTH("D169N",vgame) {
        put((uint16_t)(0xC180+36*slot),type); bp(4,slot); put(0xB2B2,777); put(0x3D90,5); put(0xE56C,40); put(0x3686,1); put(0x3688,1);
        for(int k=0;k<40;k++) { put((uint16_t)(0xB2D4+16*k),1); put((uint16_t)(0xB2D8+16*k),5); }
        CHECK(reach(0x654F,0x6552,0x6552,0)==0x6552);
        const int quiet=on&&(type==24||type==27);
        CHECK(get(0x3D90)==(quiet?5:777)&&get(0xB2D8+16*9)==(quiet?5:16));
        same();
    }
}

/* D175 to D177: the corrected words and nothing else, read from the start of each program. */
static void numbers(void)
{
    static const struct { const char *id; uint16_t at, was, now; } W[]={
        {"D175",0x35E0,0,0xFFFF},{"D175",0x365E,0,0xFFFF},{"D176",0x33B4,4,1},{"D177",0x3408,125,150},{"D177",0x2F0E,250,290},{"D177",0x2F10,5,6},
        {"D177",0x2F2E,1,0},{"D177",0x2F58,0,1},{"D177R",0x31EC,0,5},{"D177R",0x318C,0xFFFF,19} };
    static const struct { uint16_t at, was, now; } S[]={ {0x1B1C,150,150},{0x1622,290,290},{0x1624,6,6},{0x1642,1,0},{0x166C,0,1} };
    static const char *ids[]={"D175","D176","D177","D177R"};
    static uint16_t before[0x500];
    for(int i=0;i<4;i++) BOTH(ids[i],vgame) {
        for(int k=0;k<0x500;k++) before[k]=get((uint16_t)(0x2E00+2*k));
        for(int k=0;k<10;k++) { CHECK(get(W[k].at)==W[k].was); if(on&&!strcmp(ids[i],W[k].id)) before[(W[k].at-0x2E00)/2]=W[k].now; }
        CHECK(reach(0x0010,0x0041,0x0041,-4)==0x0041);                     /* from the routine's entry, as the game does */
        for(int k=0;k<0x500;k++) CHECK(get((uint16_t)(0x2E00+2*k))==before[k]);
        same();
    }
    BOTH("D177",start) {
        for(int k=0;k<0x500;k++) before[k]=get((uint16_t)(0x1500+2*k));
        for(int k=0;k<5;k++) { CHECK(get(S[k].at)==S[k].was); if(on) before[(S[k].at-0x1500)/2]=S[k].now; }
        CHECK(reach(0x0010,0x7312,0x7312,-1)==0x7312);
        for(int k=0;k<0x500;k++) CHECK(get((uint16_t)(0x1500+2*k))==before[k]);
        same();
    }
}

/* D177R: which way do the new radars look? The game's own movement code (5FFBh) flies the aircraft one step on
 * each heading; then the jet is put all round it, 50 km away and side-on, and the game's own scan (63F2h) decides.
 * Seen within the cone about the direction of flight, never outside it; the Mainstay (5) sees all round. */
static void aim(void)
{
    static const uint16_t types[]={15,12,5}; const double turn=6.283185307179586;
    int seen=0,unseen=0;
    for(int t=0;t<3;t++) for(int heading=0;heading<64;heading+=3) for(int round_=0;round_<48;round_++) BOTH("D177R",vgame) {
        const uint16_t r=36*2; const double a=turn*round_/48;
        if(on) fixes_enable("D114",1);
        CHECK(reach(0x0019,0x0027,0x0027,0)==0x0027);
        put(0x368E,8); bp(-0x22,2); bp(-0x20,800); put(0xC17A+r,(uint16_t)(heading<<10)); put(0xC180+r,types[t]);
        put(0xC172+r,0); put(0xC174+r,8); put(0xC176+r,0); put(0xC178+r,8); put(0xC170+r,1000);
        CHECK(reach(0x5FFB,0x606B,0x606B,0)==0x606B);
        const int fx=(int)(get(0xC172+r)+65536*get(0xC174+r))-(8<<16), fy=(int)(get(0xC176+r)+65536*get(0xC178+r))-(8<<16);
        CHECK(fx||fy);
        const int jx=(int)(3200*sin(a)), jy=(int)(3200*cos(a));
        put(0xC0D0,(uint16_t)(get(0xC16C+r)+jx)); put(0xC0DE,(uint16_t)(get(0xC16E +r)+jy)); put(0x2DF4,1000);
        put(0x9520,types[t]); put(0x3686,1); put(0x3D8A,40); put(0x9924,0x100); put(0x9926,0x8000);
        for(int k=0;k<256;k++) mem_write8(&m.cpu,phys(ds,(uint16_t)(0xB1A0+k)),12);
        put(0x2DEE,(uint16_t)(int)(65536*(a/turn)+0x4000));                  /* the bearing's sign does not matter side-on */
        m.cpu.r[R_SP]-=4; put(m.cpu.r[R_SP],0xFF00); put((uint16_t)(m.cpu.r[R_SP]+2),2);
        CHECK(reach(0x63F2,0x6489,0x6504,-18)!=0);
        const uint16_t frame=m.cpu.r[R_BP]; const int signal=(int16_t)get((uint16_t)(frame-0x1C));
        double off=fabs(atan2(fx,fy)-atan2(jx,jy)); if(off>turn/2) off=turn-off;
        off*=360/turn;
        if(!on) CHECK(types[t]==5?signal>0:signal==0);
        else if(types[t]==5||off<66) { CHECK(signal>0); seen++; }
        else if(off>72) { CHECK(signal==0); unseen++; }
        same();
    }
    CHECK(seen>1000&&unseen>1000);
}

static void bases(void)
{
    enum { AT=0xE084, N=12 };
    for(unsigned seed=1;seed<200;seed++) for(uint16_t pick=3;pick<N;pick+=4) BOTH("D172",start) {
        unsigned x=seed*2654435761u; int good[N]={0},any=0;
        put(AT,N); bp(-0xC,pick); bp(-0x44,1);
        for(int i=3;i<N;i++) {
            static const uint16_t flags[]={0x0001,0x0801,0x0000,0x0401}; x^=x<<13; x^=x>>17; x^=x<<5;
            const uint16_t f=flags[x&3], taken=(uint16_t)(x>>8&1);
            put((uint16_t)(16*i-0x341A),f); put((uint16_t)(16*i-0x3416),taken); good[i]=(f&0x801)==1&&!taken; any+=good[i];
        }
        uint16_t want=pick; if(on&&!good[pick]&&any) do want=want+1<N?(uint16_t)(want+1):3; while(!good[want]);
        CHECK(reach(0x4D13,0x4D19,0x4D19,0)==0x4D19); CHECK(bpv(-0xC)==want);
        same();
    }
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
int main(int argc,char **argv)
{
    if(argc!=3&&argc!=4) { fprintf(stderr,"usage: check_wave1 path/to/VGAME.EXE path/to/START.EXE [one group]\n"); return 2; }
    m.mem=calloc(1,MEM_SIZE); saved=malloc(MEM_SIZE);
    if(!m.mem||!saved||!load(&vgame,argv[1])||!load(&start,argv[2])) return 2;
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    struct { const char *name; void (*test)(void); } T[]={{"countermeasures",countermeasures},{"seekers",counter_and_seekers},{"switches",own_switches},{"detection",detection},{"cannon",cannon},{"launchers",launchers},{"neutrals",neutrals},{"numbers",numbers},{"aim",aim},{"bases",bases}};
    for(unsigned i=0;i<sizeof T/sizeof T[0];i++) { if(argc==4&&strcmp(argv[3],T[i].name)) continue; const int f=failures; const unsigned r=runs; T[i].test(); printf("%s: %u runs, %d failures\n",T[i].name,runs-r,failures-f); fflush(stdout); }
    recomp_shutdown(&m);
    printf("wave 1: %u staged runs, both engines; %d failures\n",runs,failures);
    return failures?1:0;
}
