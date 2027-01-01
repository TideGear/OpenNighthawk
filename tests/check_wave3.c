/* Staged checks of the fix plan's third wave: check_wave3 DIR_WITH_THE_GAME [one group] (generated build).
 * As check_wave1: the state just before one faulty instruction, the original code run to the next decision in both
 * engines with the fix off and on. The sound drivers' fixes are in check_drivers.c; whole screens, the MIDI output
 * and the clocks were checked in the running game (docs/bugs.md has the results). */
#include "staged.h"

static int bits_set(unsigned v) { int n = 0; for (; v; v &= v - 1u) n++; return n; }

static program end_ = { "END.EXE", NULL, NULL, 0, 0x1000+0x05FA, NULL }, logo = { "MPS_LOGO.EXE", NULL, NULL, 0, 0x1000+0x0045, NULL };
static uint32_t seed=1;
static uint32_t rnd(void) { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed; }
static void put8(uint16_t at,uint8_t v) { mem_write8(&m.cpu,phys(ds,at),v); }
static uint8_t get8(uint16_t at) { return mem_read8(&m.cpu,phys(ds,at)); }
static void clock_is(uint32_t t) { mem_write16(&m.cpu,0x46C,(uint16_t)t); mem_write16(&m.cpu,0x46E,(uint16_t)(t>>16)); }

/* D134: a hit on a building, its copy's mark set or not. */
static void copies(void)
{
    enum { OBJECT=0xD000 };
    for(int type=1;type<0x80;type++) for(int mark=0;mark<2;mark++) {
        const uint16_t seen=(uint16_t)(type|(mark?0x80:0));
        BOTH("D134",vgame) {
            put(0x9F40,OBJECT); put(OBJECT,seen); put8((uint16_t)(0xC0E6+type),5); put8((uint16_t)(0xC0E6+0x80+type),9);
            CHECK(reach(0x74CC,0x74DA,0x74DA,-2)==0x74DA);
            const uint16_t counted=on?(uint16_t)type:seen;
            CHECK(get(m.cpu.r[R_SP])==2&&get((uint16_t)(m.cpu.r[R_SP]+2))==counted);
            CHECK(get8((uint16_t)(0xC0E6+type))==5+(counted==type)&&get8((uint16_t)(0xC0E6+0x80+type))==9+(counted!=type));
            same();
        }
        BOTH("D134",vgame) {
            put(0x9F40,OBJECT); put(OBJECT,seen); put(0x3D96,1);
            CHECK(reach(0xB8E3,0xB8EF,0xB8EF,0)==0xB8EF);
            CHECK(get(0xB2DC)==(on?type:seen)+0x100);
            same();
        }
    }
    /* The satellite map: the object's own entry in the table (key: level, object, cell x, cell y) keeps the mark. */
    for(int extra=0;extra<2;extra++) for(int n=0;n<=30;n+=15) for(int own=-1;own<n;own+=8) for(int mark=0;mark<2;mark++) for(int part=0;part<4;part++)
     for(int on=0;on<2;on++) for(int e=ENGINE_INTERP;e<=ENGINE_RECOMP;e++) {
        now_id="D134"; now_on=on; fixes_enable("all",0); fixes_enable("D34",1); fixes_enable("D134",on);
        prepare(&vgame,e);
        m.cpu.ip=0xE6BE; recomp_override_step(&m);                                  /* the extension empty */
        static const uint8_t key[4]={2,7,33,44};
        for(int i=0;i<n;i++) for(int k=0;k<5;k++) put8((uint16_t)(0xB79E +5*i+k),k==4?1:(uint8_t)(key[k]+(i!=own&&k==part)));
        put(0x9932,(uint16_t)n);
        int listed=own>=0;
        if(extra&&n==30) {                                                          /* record 31 is the extension's */
            for(int k=0;k<4;k++) put8((uint16_t)(OBJECT+0x0E +k),key[k]);
            bp(4,OBJECT); m.cpu.ip=0x0F97; CHECK(recomp_override_step(&m)>0); listed=1;
        }
        put(0xE328,key[0]); bp(-0x0A,key[1]); bp(-0x0C,key[2]); bp(-0x0E,key[3]);
        m.cpu.r[R_BX]=OBJECT+0x40; put8(OBJECT+0x46,(uint8_t)(0x27|(mark?0x80:0)));
        CHECK(reach(0x12A7,0x13F1,0x13F1,-2)==0x13F1);
        CHECK(get((uint16_t)(m.cpu.r[R_SP]+2))==(mark&&(!on||listed)?0xA7:0x27));
        same();
    }
}

/* D137: ten records of 50h bytes; only the flying pilot's three words change. */
static void roster(void)
{
    enum { LIVE=0x1272 }; const uint16_t seg=0x7000;
    for(int pilot=0;pilot<12;pilot++) for(int round=0;round<4;round++) {
        const uint32_t was=seed;
        BOTH("D137",start) {
            seed=was;
            for(int i=0;i<10*0x50;i++) put8((uint16_t)(0xD892+i),(uint8_t)rnd());
            for(int i=0;i<0x50;i++) mem_write8(&m.cpu,phys(seg,(uint16_t)(LIVE+i)),(uint8_t)rnd());
            seg_write16(&m.cpu,seg,LIVE,(uint16_t)pilot); put(0xCACA,LIVE); put(0xCACC,seg);
            uint8_t before[10*0x50]; for(int i=0;i<10*0x50;i++) before[i]=get8((uint16_t)(0xD892+i));
            CHECK(reach(0x5DFB,0x7272,0x7272,-2)==0x7272);
            for(int i=0;i<10*0x50;i++) {
                const int choice=on&&i/0x50==pilot&&i%0x50>=0x38&&i%0x50<0x3E;
                CHECK(get8((uint16_t)(0xD892+i))==(choice?mem_read8(&m.cpu,phys(seg,(uint16_t)(LIVE+i%0x50))):before[i]));
            }
            same();
        }
    }
}

static void scoring(void)
{
    enum { PILOT=0x3000 };
    /* A cold war (level 0) is the only way to the unauthorised target's count; its points are changed too. */
    for(int points=-5;points<=5;points+=5) BOTH("D140",end_) {
        CHECK((int16_t)get(0x0DE0)==-5); put(0x0DE0,(uint16_t)points);
        put(0x55DE,PILOT); put(0x55E0,ds); put(PILOT+0x3A,0); m.cpu.r[R_CX]=0; bp(-0x0C,1000); bp(-0x0A,0); put8(0x6D88,3); put8(0x6984,8);
        CHECK(reach(0x320F,0x34EA,0x34EA,0)==0x34EA);
        CHECK((int16_t)bpv(-0x0C)==1000+points&&get8(0x6984)==8&&get8(0x6D88)==3+(on?points!=0:!points));
        same();
    }
    /* The whole log, from the routine's entry: hits on a target nobody asked for. */
    for(int level=0;level<3;level++) for(int hits=0;hits<4;hits++) BOTH("D140",end_) {
        enum { LOG=0x5E38, UNIT=0x56F2+16*5 };
        const uint16_t all=0x100;
        put(0x55DE,PILOT); put(0x55E0,ds); for(int i=0;i<0x50;i+=2) put((uint16_t)(PILOT+i),0);
        put(PILOT+0x3A,(uint16_t)level); for(int i=0;i<16;i+=2) put((uint16_t)(UNIT+i),0); put8(0x6902,0);
        for(int i=0;i<=hits;i++) { put((uint16_t)(LOG+6*i),(uint16_t)(16*i)); put((uint16_t)(LOG+6*i+2),0x4040); put((uint16_t)(LOG+6*i+4),i<hits?0x0501:0); }
        CHECK(near_call(0x3021,1,&all)==0xFF00);
        CHECK(get8(0x6D88)==(level||!on?0:hits)&&get8(0x6984)==(level?hits:0));
        same();
    }
    /* D198: each theatre's number, then the next table's (the kind of mission), on totals of either sign. */
    for(int theatre=0;theatre<9;theatre++) for(int kind=0;kind<4;kind++) for(int32_t total=-90;total<40000;total+=total<90?45:9977) BOTH("D198",end_) {
        static const int WAS[9]={8,10,12,13,8,8,9,8,9},PAY[9]={8,10,12,13,11,11,11,10,12},KIND[4]={8,9,8,9};
        put(0x55DE,PILOT); put(0x55E0,ds); put(PILOT+0x38,(uint16_t)theatre); put(PILOT+0x3C,(uint16_t)kind);
        bp(-0x0C,(uint16_t)total); bp(-0x0A,(uint16_t)(total>>16));
        CHECK(reach(0x3531,0x3556,0x3556,0)==0x3556);
        const int32_t paid=total*(on?PAY:WAS)[theatre]/8;
        CHECK((int32_t)(m.cpu.r[R_AX]|(uint32_t)m.cpu.r[R_DX]<<16)==paid);
        CHECK(reach(0x3556,0x3581,0x3581,0)==0x3581);
        CHECK((int32_t)(m.cpu.r[R_AX]|(uint32_t)m.cpu.r[R_DX]<<16)==paid*KIND[kind]/8);
        same();
    }
    /* The same from the routine's entry, as the game calls it: a log of hits worth 400 points each, a cold war against
     * the weakest opponents with the easiest landings (8, 8 and 5 eighths after the theatre's number). */
    for(int theatre=0;theatre<9;theatre++) for(int hits=0;hits<4;hits++) BOTH("D198",end_) {
        enum { LOG=0x5E38, UNIT=0x56F2+16*5 }; const uint16_t all=0x100;
        static const int WAS[9]={8,10,12,13,8,8,9,8,9},PAY[9]={8,10,12,13,11,11,11,10,12};
        put(0x0DE0,400); put(0x55DE,PILOT); put(0x55E0,ds); for(int i=0;i<0x50;i+=2) put((uint16_t)(PILOT+i),0);
        put(PILOT+0x38,(uint16_t)theatre); for(int i=0;i<16;i+=2) put((uint16_t)(UNIT+i),0); put8(0x6902,0);
        for(int i=0;i<=hits;i++) { put((uint16_t)(LOG+6*i),(uint16_t)(16*i)); put((uint16_t)(LOG+6*i+2),0x4040); put((uint16_t)(LOG+6*i+4),i<hits?0x0501:0); }
        CHECK(near_call(0x3021,1,&all)==0xFF00);
        CHECK(m.cpu.r[R_AX]==400*hits*(on?PAY:WAS)[theatre]/8*5/8);
        same();
    }
    for(int32_t v=-32768;v<32768;v+=v>-60&&v<60?1:257) for(int report=0;report<2;report++) BOTH("D147",end_) {
        m.cpu.r[R_AX]=(uint16_t)v;
        CHECK(reach(report?0x2BFC:0x0428,report?0x2BFD:0x0429,0,1)==(report?0x2BFD:0x0429));
        CHECK(m.cpu.r[R_AX]==(uint16_t)(on&&v<0?0:v));
        same();
    }
}

/* D148 and D157: which awards the page routine 0x2703 finds, call by call. */
static void awards(void)
{
    static const uint16_t A[4]={0x643A,0x55DD,0x55E2,0x55DA};
    for(int heart=0;heart<2;heart++) for(int medal=0;medal<7;medal++) for(int mix=0;mix<8;mix++) BOTH("D148",end_) {
        if(medal==1) continue;                                                      /* the points give 2 to 6 */
        put8(0x643A,(uint8_t)heart); put(0x55DE,0x3000); put(0x55E0,ds);
        CHECK(reach(0x2583,0x2587,0,0)==0x2587);
        if(medal) put8(0x643A,(uint8_t)medal);
        uint8_t last[4]={get8(0x643A),(uint8_t)(mix&1),(uint8_t)(mix&2?3:0),(uint8_t)(mix&4?5:0)};
        for(int i=1;i<4;i++) put8(A[i],last[i]);
        CHECK(reach(0x22DD,0x2703,0,-1)==0x2703);
        if(on&&heart&&medal) {
            CHECK(get8(A[0])==1&&!get8(A[1])&&!get8(A[2])&&!get8(A[3])&&get(m.cpu.r[R_SP])==0x22DD);
            m.cpu.r[R_SP]+=2;                                                       /* its RET */
            CHECK(reach(0x22DD,0x2703,0,-1)==0x2703);
        }
        for(int i=0;i<4;i++) CHECK(get8(A[i])==last[i]);
        CHECK(get(m.cpu.r[R_SP])==0x22E0);
        same();
    }
    for(int award=0;award<7;award++) for(int promoted=0;promoted<2;promoted++) BOTH("D157",end_) {
        put8(0x643A,(uint8_t)award); put8(0x55E6,(uint8_t)promoted);
        CHECK(reach(0x2AE3,0x2AF6,0,0)==0x2AF6);
        CHECK(get8(0x643A)==(award==1&&promoted&&!on?0:award));
        same();
    }
}

static void screens(void)
{
    BOTH("D150",end_) {
        const uint16_t page=0x7000; put(0x55D2,page);
        for(uint32_t i=0;i<0x10000;i++) mem_write8(&m.cpu,phys(page,(uint16_t)i),(uint8_t)(i*7+i/251));
        CHECK(reach(0x2193,0x3E61,0,-2)==0x3E61);
        m.cpu.r[R_SP]+=2;                                                           /* its RET, a No after the copy of the screen */
        for(uint32_t i=0;i<64000;i++) mem_write8(&m.cpu,phys(page,(uint16_t)i),0x55);
        CHECK(reach(0x219A,0x219B,0,1)==0x219B);
        unsigned wrong=0; for(uint32_t i=0;i<0x10000;i++) wrong+=mem_read8(&m.cpu,phys(page,(uint16_t)i))!=(uint8_t)(i*7+i/251);
        CHECK(on?!wrong:wrong>60000);
        same();
    }
    for(int n=0;n<50;n++) for(int i=0;i<=n+1;i++) BOTH("D151",start) {
        put8(0x6D21,(uint8_t)n); bp(-4,(uint16_t)i);
        CHECK(reach(0x0FF7,0x1001,0x1064,0)==(i<n+on?0x1001:0x1064));
        same();
    }
    /* D156: the 18 names of the quiz for every pair left out, the original loop between its drawing calls. */
    for(int a=0;a<20;a++) for(int b=0;b<20;b++) if(a!=b) {
        int missing[2]={0,0};
        BOTH("D156",start) {
            uint32_t names=0; unsigned count=0;
            bp(-0x12,(uint16_t)a); bp(-0x14,(uint16_t)b); bp(-0x1A,0); bp(-0x1E,0);
            for(int row=0;row<18;row++) {
                CHECK(reach(0x068E,0x06AA,0,0)==0x06AA);
                const unsigned name=bpv(-0x1E); CHECK(name<20); names|=1u<<name; count++;
                bp(-0x1A,(uint16_t)(row+1)); bp(-0x1E,(uint16_t)(name+1));          /* 0x0688, 0x068B */
            }
            CHECK(reach(0x068E,0x06E3,0,0)==0x06E3&&count==18);
            if(on) CHECK(names==(0xFFFFFu&~(1u<<a)&~(1u<<b)));
            missing[on]|=bits_set(names&~(1u<<a)&~(1u<<b))!=18;
            same();
        }
        CHECK(!missing[1]&&missing[0]==(abs(a-b)==1&&a!=19&&b!=19));               /* with the last name left out nothing is lost */
    }
}

/* D135 and D165: the clock now, the tick waited for, and whether the wait is over. */
static void clocks(void)
{
    enum { DAY=0x1800B0, TABLE=0x100, SEG=0x7000 };
    static const uint32_t around[]={0,3,0x7FF0,0x7FFF,0x8000,0x9000,0xFFFA,0x10000,0x17FFE,0x18000,0x9FFFF,0x178000,0x17FFFF,0x1800A0,0x1800AF};
    for(unsigned k=0;k<sizeof around/sizeof around[0];k++) for(int plus=0;plus<8;plus+=7) for(int time=1;time<=40;time+=time<3?1:time<4?7:30) for(int left=-2;left<=time;left+=left<2||left>=time-1?1:left+4<time?3:1) BOTH("D135",logo) {
        const uint32_t now=around[k]+(uint32_t)plus, started=now>=8?now-8:0;
        if(now>=DAY) continue;
        const int32_t due=(int16_t)started+(int32_t)(now-started)+left;             /* the original's sum: the first reading's low half, sign extended, and the pictures' times */
        clock_is(now); m.cpu.seg[S_CS]=0x1006;
        bp(-4,TABLE); bp(-2,SEG); bp(-0x30E,2); seg_write16(&m.cpu,SEG,TABLE+0x14+0x1C+4,(uint16_t)time);
        bp(-0x30C,(uint16_t)due); bp(-0x30A,(uint16_t)((uint32_t)due>>16));
        const uint16_t at=reach(0x026B,0x0280,0x026B,0);
        if(on) CHECK(at==(left>0?0x026B:0x0280)&&bpv(-0x30C)==(uint16_t)due);
        else if((started&0xFFFF)>0x8000||((now&0xFFFF)<0x8000&&(started>>15)==(now>>15))) CHECK(at==(left>0?0x026B:0x0280));
        else if((now&0xFFFF)>=0x8000) CHECK(at==0x026B);                            /* the hang: even a wait that is over */
        same();
    }
    for(int over=0;over<12;over++) for(int time=2;time<=40;time+=4) BOTH("D135",logo) {
        clock_is((uint32_t)over); m.cpu.seg[S_CS]=0x1006;                           /* past midnight, the wait begun before it */
        bp(-4,TABLE); bp(-2,SEG); bp(-0x30E,1); seg_write16(&m.cpu,SEG,TABLE+0x14+0x0E +4,(uint16_t)time);
        bp(-0x30C,(uint16_t)(0xAF+time)); bp(-0x30A,0);
        CHECK(reach(0x026B,0x0280,0x026B,0)==(on?0x0280:0x026B)&&bpv(-0x30C)==(on?over:0xAF+time));
        same();
    }
    for(uint32_t now=0x1000;now<DAY;now+=0x1000) for(int time=2;time<=40;time+=19) for(int left=-1;left<=time;left+=left<1||left>=time-1?1:time-1-left) BOTH("D135",logo) {
        clock_is(now); m.cpu.seg[S_CS]=0x1006;                                      /* a tick between the two low bytes: read as 256 ticks ago */
        const uint32_t due=(uint32_t)(int32_t)(int16_t)(now-1)+1+(uint32_t)left; const uint16_t torn=(uint16_t)(now-0x100);
        bp(-4,TABLE); bp(-2,SEG); bp(-0x30E,1); seg_write16(&m.cpu,SEG,TABLE+0x14+0x0E +4,(uint16_t)time);
        bp(-0x30C,(uint16_t)due); bp(-0x30A,(uint16_t)(due>>16));
        m.cpu.r[R_AX]=torn; m.cpu.r[R_DX]=(uint16_t)(torn&0x8000?0xFFFF:0);
        const uint16_t at=reach(0x0270,0x026B,0x0280,0);
        if(on) CHECK(at==(left>0?0x026B:0x0280)&&bpv(-0x30C)==(uint16_t)due);       /* not taken for midnight */
        else CHECK(at==0x026B);                                                    /* the original waits for the next reading */
        same();
    }
    for(int prog=0;prog<2;prog++) for(uint32_t from=0;from<DAY;from+=from<0x10||from>DAY-0x10||(from&0xFFFF)>0xFFF8||(from&0xFFFF)<4?1:from>DAY-0x200?8:(0xFFFA-(from&0xFFFF))) for(uint32_t t=0;t<7;t++) BOTH("D165",*(prog?&end_:&start)) {
        const uint32_t due=from+4, now=(from+t)%DAY; const int through=from+t>=DAY;
        clock_is(now); bp(-4,(uint16_t)due); bp(-2,(uint16_t)(due>>16));
        const uint16_t wait=prog?0x1744:0x31E9, done=prog?0x1751:0x31F6;
        CHECK(reach(prog?0x1729:0x31CE,wait,done,0)==(through?on?done:wait:t<4?wait:done));
        same();
    }
}

static void stick(void)
{
    for(int other=0;other<2;other++) for(int code=0;code<256;code++) for(int held=0;held<9;held++) BOTH("D136",vgame) {
        m.cpu.seg[S_CS]=0x1000+0x1132; m.cpu.seg[S_ES]=0x40; m.cpu.r[R_AX]=(uint16_t)(other<<8|code);
        put8(0x2CD8,(uint8_t)held); put8(0x2CD6,0x26); put8(0x2CD7,0xDA);
        const uint8_t key=(code&0x7F)>=0x29&&(code&0x7F)<=0x51?get8((uint16_t)(0x2CDE +(code&0x7F)-0x29)):0;
        CHECK(reach(0x00BD,0x0149,0,0)==0x0149);
        if(code&0x80) {
            const int let_go=(!other||on)&&key&&key==held;
            CHECK(get8(0x2CD8)==(let_go?0:held));
            if(!let_go) CHECK(get8(0x2CD6)==0x26&&get8(0x2CD7)==0xDA);
        } else if(other) CHECK(get8(0x2CD8)==held&&get8(0x2CD6)==0x26&&get8(0x2CD7)==0xDA);   /* a press: ignored as before */
        same();
    }
    /* D138: both axis routines over a calibrated stick, and the reading of one that does not answer. */
    static const struct { program *p; uint16_t entry,raw,mid,min,max,low,high,out; } S[2]={
        {&start,0x84B1,0x69AA,0x6992,0x6982,0x698A,0x699A,0x69A2,0x69B2},{&end_,0x441D,0x23EC,0x23D4,0x23C4,0x23CC,0x23DC,0x23E4,0x23F4}};
    for(int prog=0;prog<2;prog++) for(int axis=0;axis<2;axis++) for(uint32_t raw=0;raw<=0x10000;raw+=raw>=0x1000?0xEFFF:37) BOTH("D138",*S[prog].p) {
        if(raw==0x10000) continue;
        const uint16_t two=(uint16_t)(2*axis);
        put((uint16_t)(S[prog].raw+two),(uint16_t)raw); put((uint16_t)(S[prog].mid+two),500); put((uint16_t)(S[prog].min+two),20); put((uint16_t)(S[prog].max+two),1100);
        put((uint16_t)(S[prog].low+two),480); put((uint16_t)(S[prog].high+two),600);
        m.cpu.r[R_SI]=(uint16_t)axis;
        if(raw==0xFFFF&&!on) { runs++; continue; }                                  /* the division that ends the program */
        CHECK(near_call(S[prog].entry,0,NULL)==0xFF00);
        const uint8_t want=raw==500?0x7F:raw<500?raw<=20?0:(uint8_t)((uint16_t)~(uint16_t)(((500-raw)<<16)/480)>>9):raw>=1100?0xFF:(uint8_t)(0x80+((((raw-500)<<16)/600)>>9));
        CHECK(get8((uint16_t)(S[prog].out+axis))==want);
        if(raw==0xFFFF) CHECK(get((uint16_t)(S[prog].max+two))==1100&&get((uint16_t)(S[prog].high+two))==600);
        same();
    }
}

/* SA-14. One second of the frame routine: the enemy troops' own routine runs, keeps to every 16th second, a marked square, an
 * daylight and a free slot, and launches from the jet's square, further off the easier the game. */
static void troops(void)
{
    static const uint16_t WHEN[]={0,1,15,16,32,47,48,64,80,96,112,128,144,3600}, X[]={3*2048+1000,3*2048+10}, Y[]={5*2048+1000,5*2048+2040};
    unsigned fired=0,tried=0;
    for(unsigned t=0;t<sizeof WHEN/sizeof WHEN[0];t++) for(int marked=0;marked<2;marked++) for(int busy=0;busy<3;busy++ /* 1 it is dark, 2 no slot is free */) for(uint16_t level=0;level<4;level++) for(int at=0;at<2;at++) for(uint32_t seed=1;seed<4;seed++) BOTH("SA14",vgame) {
        enum { SLOT=0x3C3A };
        const uint16_t slot=(uint16_t)(SLOT+28*(WHEN[t]>>4&7));
        put(0xC0D0,X[at]); put(0xC0DE,Y[at]); mem_write8(&m.cpu,phys(ds,0xB1A0+16*5+3),(uint8_t)(marked?0x1F:0x0F));
        put(0x9912,WHEN[t]); put(0x98A4,busy==1); put(0x3686,level); put(0x3688,1); put(0x368E,15); put(0xB2B2,3750); put(0x3D90,0);
        put(0xE56C,0); for(int i=0;i<12;i++) put((uint16_t)(SLOT+28*i+14),(uint16_t)(busy==2?77:0));
        put(0x929E,(uint16_t)(seed*12345)); put(0x92A0,(uint16_t)(seed*777)); bp(-0x0E,0x1234);
        CHECK(reach(0x4382,0x4387,0x4387,0)==0x4387); CHECK(bpv(-0x0E)==0);
        const int may=on&&marked&&!busy&&!(WHEN[t]&15);
        const int life=get((uint16_t)(slot+14)),out=busy==2?life!=77:life!=0;
        CHECK(!out||may);
        if(may&&m.engine==ENGINE_INTERP) { tried++; fired+=out; }
        if(out) {
            const int x=get(slot),y=get((uint16_t)(slot+2)); const double d=hypot(x-X[at],y-Y[at]);
            CHECK(x>>11==3&&y>>11==5&&life>0); CHECK(d>(4-level)*256*0.93);                 /* the game's quick distance is a few per cent off */
            CHECK(get((uint16_t)(slot+4))==0&&get((uint16_t)(slot+16))==0x21&&get((uint16_t)(slot+22))==1&&get((uint16_t)(slot+10))==0x2000);
            CHECK(get(0x3D90)==3750&&get(0xB2CC)==X[at]&&get(0xB786)==Y[at]);               /* the troops report the jet */
        } else CHECK(get(0x3D90)==0);
        for(int i=0;i<12;i++) if(SLOT+28*i!=slot) CHECK(get((uint16_t)(SLOT+28*i+14))==(busy==2?77:0));
        same();
    }
    printf("troops: %u launches in %u chances\n",fired,tried);
    CHECK(fired>tried/3);
}

/* D180 to D187, from the second read of the code. */
static void second_read(void)
{
    for(int kind=-1;kind<6;kind++) for(uint16_t frame=0;frame<4;frame++) BOTH("D180",vgame) {
        const uint16_t want=!(frame&2)&&(kind>0||(kind<0&&!on))?0x6A88:0x6A8D;            /* 6A88 switches the RAD lamp on */
        bp(-0x24,(uint16_t)kind); put(0x3D8E,frame);
        CHECK(reach(0x6A77,want,want,want==0x6A88?-2:0)==want);
        CHECK(want==0x6A8D||get(m.cpu.r[R_SP])==0);
        same();
    }
    for(uint32_t b=0;b<0x10000;b+=0x0FFF) for(uint16_t target=0;target<2;target++) BOTH("D181",vgame) {
        bp(-8,(uint16_t)b); bp(-6,target);
        CHECK(reach(0x6AAD,0x6ABF,0x6BDE,0)==(target&&(on||b)?0x6ABF:0x6BDE));
        same();
    }
    for(int g=-160;g<=160;g++) BOTH("D182",vgame) {
        char text[16]={0},want[16]; const int size=abs(g);
        put(0x990C,(uint16_t)g);
        CHECK(reach(0x25CA,0x2620,0x2620,0)==0x2620);
        for(int i=0;i<12;i++) text[i]=(char)get8((uint16_t)(0x9900+i));
        snprintf(want,sizeof want,"%s%d.%dG",g<=-16||(on&&g<-1)?"-":"",size/16,on?(size&15)*10/16:(size&15)/2);
        CHECK(!strcmp(text,want));
        CHECK(get(0x990C)==(uint16_t)g);
        same();
    }
    static const uint16_t ring[]={0x2A,0x29,0x11,0x0A};
    for(int k=0;k<4;k++) {
        BOTH("D183",vgame) {
            put(0x98A2,ring[k]); CHECK(reach(0xB017,0xB01E,0xB01E,-1)==0xB01E);
            CHECK(get(0x98A2)==(on?ring[k]:10)&&get(m.cpu.r[R_SP])==10);
            same();
        }
        for(int own=0;own<2;own++) BOTH("D183",vgame) {                                    /* the beacon's label, and a detection's */
            const uint16_t given=own?ring[k]:10;
            put(0x98A2,ring[k]); put(0x4A10,160); put(0x4A18,40); bp(4,0x42D8); bp(6,given); bp(8,3);
            CHECK(reach(0xB554,0xB572,0xB572,-4)==0xB572);
            CHECK(get((uint16_t)(m.cpu.r[R_SP]+6))==(on?given:ring[k])&&get((uint16_t)(m.cpu.r[R_SP]+4))==45);
            same();
        }
    }
    /* The landing picture's sky: takeoff at 100, some events, the landing last; both codes are 8. */
    static const uint16_t after[]={0,1,7,60,599,900,1534,1799,1800,1801,6000};
    for(int k=0;k<11;k++) for(int evening=0;evening<2;evening++) for(int events=0;events<254;events+=126) BOTH("D184",end_) {
        enum { LOG=0x5E38, PILOT=0x3000 };
        const uint16_t to=evening?0x13F6:0x1336; const int span=after[k]>1800?1800:after[k];
        uint8_t was[96],want[96]; for(int i=0;i<96;i++) { was[i]=get8((uint16_t)(0x1396+i)); want[i]=(uint8_t)(was[i]+(get8((uint16_t)(to+i))-was[i])*span/1800); }
        for(int i=0;i<events+2;i++) { put((uint16_t)(LOG+6*i),(uint16_t)(i==events+1?100+after[k]:100)); put((uint16_t)(LOG+6*i+4),i&&i<=events?0x0009:8); }
        put(0x7222,PILOT); put(0x7224,ds); put8(PILOT+0x33,(uint8_t)evening);
        put((uint16_t)(m.cpu.r[R_SP]-2),0); bp(-0x0A,0);
        CHECK(reach(0x3768,0x3881,0x3881,0)==0x3881);
        for(int i=0;i<96;i++) CHECK(get8((uint16_t)(0x2165+i))==(on?want[i]:was[i]));
        same();
    }
    /* A radar under repair: switched off (one in three) or not, then the handover. */
    for(int marks=0;marks<8;marks++) {
        BOTH("D185",start) {
            put(0xD33C,5); bp(-0x1A,0xCBDE +32); bp(-0x16,2); put(0xCBE4+32,7); put8(0xCBE6+32,(uint8_t)(0x40|(marks&1)*8)); m.cpu.r[R_AX]=0;
            CHECK(reach(0x421A,0x4224,0x4224,0)==0x4224);
            CHECK(get(0xCBE4+32)==(on?7:0)&&get8(0xCBE6+32)==(0xC0|(marks&1)*8));
            same();
        }
        BOTH("D185",start) {
            put(0xD33C,3); for(int i=0;i<5;i++) { put((uint16_t)(0xCBE4+16*i),(uint16_t)(i+1)); put8((uint16_t)(0xCBE6+16*i),(uint8_t)(i==4?0xC0:i==3?(marks&4?0xC0:0x40):i==1?(marks&1?0xC8:0x80):marks&2?0x40:0)); }
            CHECK(reach(0x5625,0x5636,0x5636,0)==0x5636);
            for(int i=0;i<5;i++) CHECK(get((uint16_t)(0xCBE4+16*i))==(on&&((i==3&&marks&4)||(i==1&&marks&1))?0:i+1));
            same();
        }
    }
    for(uint16_t feet=0;feet<23000;feet=(uint16_t)(feet<1200?feet+100:feet*2)) for(uint16_t knots=0;knots<700;knots+=70) for(int set=0;set<3;set++) for(int more=0;more<8;more++) BOTH("D186",vgame) {
        const int rough=set?(500-feet)*knots>>13:0; int sum=on&&rough<0?0:rough;
        const int gear=((int16_t)(knots-200))>>4,hurt=3*4;
        put(0x9924,0x3000); put(0x9926,ds); put(0x3040,(uint16_t)set); put(0x2DF4,feet); put(0xB194,knots);
        put8(0x9B34,(uint8_t)((more&1?0:1)|(more&2))); put8(0x3664,(uint8_t)(more&4)); put(0xC5F4,3);
        if(more&1) sum+=gear<0?0:gear>32?32:gear;
        if(more&2) sum>>=1;
        if(more&4) sum+=hurt;
        CHECK(reach(0x22BB,0x2323,0x2323,0)==0x2323);
        CHECK((int16_t)bpv(-0x24)==sum);
        same();
    }
    /* A ground target is gone: the alarm on every level, at the jet's place or at the decoy's. */
    for(int level=0;level<4;level++) for(int decoy=0;decoy<2;decoy++) BOTH("D187",vgame) {
        const int alarm=on||level<2;
        put(0x3686,(uint16_t)level); put(0x3688,1); put(0x3D90,7); put(0xB2B2,3750); put(0xE56C,0); put(0xB2D4,0);
        put(0x39E0,(uint16_t)(decoy*90)); put(0x39D8,0x1111); put(0x39DA,0x2222); put(0xC0D0,0x3333); put(0xC0DE,0x4444); put(0xB2CC,1); put(0xB786,2);
        put(0x2DF4,600);
        CHECK(reach(0x7586,0x7590,0x7590,0)==0x7590);
        CHECK(get(0x3D90)==(alarm?3750:7));
        CHECK(get(0xB2CC)==(alarm?decoy?0x1111:0x3333:1)&&get(0xB786)==(alarm?decoy?0x2222:0x4444:2));
        same();
    }
}

/* D188: the line about to be drawn, with a mistake at every place in it, and lines without one. */
static void spelling(void)
{
    static const char *const word[][2]={
        {"decription","description"},{"photograhped","photographed"},{"replinishmet","replenishment"},{"sabatoged","sabotaged"},{"surveilance","surveillance"},{"weaponand","weapon and"},
        {"achievment","achievement"},{"lieuteneant","lieutenant"},{"ehough","enough"},{"Schwarzkoff","Schwarzkopf"},{"that analyst can","that analysts can"},{" a a surprise"," a surprise"},
        {"of the the report","of the report"},{"against against","against"},{"nothing wrong here","nothing wrong here"},{"the","the"}};
    enum { LINE=0xF100-0x110 };
    for(int w=0;w<16;w++) for(int before=0;before<40;before+=13) for(int after=0;after<30;after+=29) for(int end=0;end<2;end++) {
        char is[200],should[200];
        snprintf(is,sizeof is,"%.*s%s%.*s",before,"In the first week of the war the enemy was",word[w][0],after," and more of it to the margin");
        snprintf(should,sizeof should,"%.*s%s%.*s",before,"In the first week of the war the enemy was",word[w][1],after," and more of it to the margin");
        program *prog=end?&end_:&start;
        BOTH("D188",*prog) {
            m.cpu.r[R_SP]=0xE000; for(size_t i=0;i<sizeof is;i++) put8((uint16_t)(LINE+i),0x7E); for(size_t i=0;is[i];i++) put8((uint16_t)(LINE+i),(uint8_t)is[i]); bp(-0x10,(uint16_t)strlen(is));
            CHECK(reach(end?0x1B27:0x3828,end?0x1B32:0x3833,0,3)==(end?0x1B32:0x3833));
            char got[200]; for(int i=0;i<199;i++) got[i]=(char)get8((uint16_t)(LINE+i)); got[199]=0;
            CHECK(!strcmp(got,on?should:is)&&bpv(-0x10)==strlen(on?should:is));
            same();
        }
    }
    BOTH("D196",end_) {
        uint16_t before[0x80];
        for(int k=0;k<0x80;k++) before[k]=get((uint16_t)(0x1200+2*k));
        CHECK(get(0x1240)==0x2030);
        if(on) before[(0x1240-0x1200)/2]=0x2044;
        CHECK(reach(0x0010,0x3BF4,0x3BF4,-2)==0x3BF4);
        for(int k=0;k<0x80;k++) CHECK(get((uint16_t)(0x1200+2*k))==before[k]);
        same();
    }
}

/* D188: a corrected line that is too wide gives its last word back; every other line stays as it is. */
static void spelling_width(void)
{
    static const struct { const char *text; int length,moves; const char *line; } T[]={
        {"achievment, 2nd Lt. -TIGER- SERGE was",33,1,"achievement, 2nd Lt. -TIGER-"},{"skill and daring achievment",27,1,"skill and daring"},
        {"this new weaponand you",22,1,"this new weapon and"},{"daring achievment-award",18,1,"daring"},{"achievment",10,0,""},{"in the war of nerves",20,0,""},{" surveilance",12,0,""}};
    enum { LINE=0xF100-0x110,TEXT=0xD000 };
    for(int t=0;t<7;t++) for(int wide=-1;wide<2;wide++) for(int last=0;last<2;last++) for(int end=0;end<2;end++) {
        program *prog=end?&end_:&start; const int off=end?0x1B3D-0x383E:0;
        BOTH("D188",*prog) {
            m.cpu.r[R_SP]=0xE000; for(int i=0;i<200;i++) { put8((uint16_t)(LINE+i),0x7E); put8((uint16_t)(TEXT+i),0); }
            for(int i=0;T[t].text[i];i++) put8((uint16_t)(TEXT+i),(uint8_t)T[t].text[i]);
            for(int i=0;i<T[t].length;i++) put8((uint16_t)(LINE+i),(uint8_t)T[t].text[i]);
            const int hyphen=T[t].text[T[t].length-1]=='-';
            bp(-0x10,(uint16_t)T[t].length); bp(-4,TEXT); bp(-0x0A,(uint16_t)(TEXT+T[t].length-hyphen)); bp(-0x0C,(uint16_t)last); bp(0x0C,0x9E);
            m.cpu.r[R_AX]=(uint16_t)(0x9E +wide); m.cpu.r[R_SP]=0xDFFC;
            const int moved=on&&wide>0&&T[t].moves; char got[200];
            CHECK(reach((uint16_t)(0x383E + off),(uint16_t)(0x383B + off),(uint16_t)(0x3840+off),moved?0:2)==(moved?0x383B:0x3840)+off);
            for(int i=0;i<199;i++) got[i]=(char)get8((uint16_t)(LINE+i)); got[199]=0;
            if(moved) {
                const int n=(int)strlen(T[t].line); int cut=T[t].length-1; while(T[t].text[cut]!=' ') cut--;
                CHECK(!strcmp(got,T[t].line)&&bpv(-0x10)==n&&bpv(-0x0A)==TEXT+cut&&(uint8_t)bpv(-0x0C)==0&&m.cpu.r[R_SP]==0xDFFC);
            } else CHECK(!strncmp(got,T[t].text,(size_t)T[t].length)&&got[T[t].length]==0x7E&&bpv(-0x0A)==TEXT+T[t].length-hyphen&&(uint8_t)bpv(-0x0C)==last&&m.cpu.r[R_SP]==0xE000);
            same();
        }
    }
}

/* D192: the whole scene walk (04E6) over one level of the map, every cell the same tile: an object struck in one cell or in none. What the walk
 * places goes on the deferred list. Only what stood on the wreck, in that cell, may be missing. */
static void wrecks(void)
{
    enum { COUNT=0x49F4, LIST=0x4E6C, TILE=0xD100, MAIN=0x32, TOP=0x49, WRECK=0x4A, CELL=10 };
    static const struct { int dx,dy,z,stands; } TOPS[]={{-24,0,72,1},{24,0,72,1},{-50,88,64,1},{50,-60,32,1},{100,100,1,1},{101,0,72,0},{0,-101,72,0},{0,0,100,1},{0,0,101,0},{0,0,128,0},{-24,0,0,0},{0,0,-5,0},{300,0,72,0}};
    enum { NONE, STRUCK, ITSELF, OTHER_CELL, OTHER_LEVEL, OTHER_OBJECT, HOW };
    for(int level=1;level<=3;level++) for(unsigned t=0;t<sizeof TOPS/sizeof TOPS[0];t++) for(int how=0;how<HOW;how++) for(int late=0;late<3;late++) for(int first=0;first<2;first++)
     for(int on=0;on<2;on++) for(int e=ENGINE_INTERP;e<=ENGINE_RECOMP;e++) {
        now_id="D192"; now_on=on; fixes_enable("all",0); fixes_enable("D34",1); fixes_enable("D192",on);
        prepare(&vgame,e);
        m.cpu.ip=0xE6BE; recomp_override_step(&m); if(late<2) fixes_enable("D34",0);                    /* the extension empty */
        /* the tile: the lower object, what stands above it (before or after it in the list), and one far off on the ground */
        const int lower=first,top=1-first,n=3; const int16_t mx=200,my=-1000;
        const int16_t rec[3][3]={{(int16_t)(mx+(first?TOPS[t].dx:0)),(int16_t)(my+(first?TOPS[t].dy:0)),(int16_t)(first?TOPS[t].z:0)},
                                 {(int16_t)(mx+(first?0:TOPS[t].dx)),(int16_t)(my+(first?0:TOPS[t].dy)),(int16_t)(first?0:TOPS[t].z)},{-700,600,0}};
        for(int i=0;i<n;i++) { for(int k=0;k<3;k++) put((uint16_t)(TILE+7*i+2*k),(uint16_t)rec[i][k]); put8((uint16_t)(TILE+7*i+6),i==lower?MAIN:i==top?TOP:0x21); }
        for(int i=0;i<256;i++) { put8((uint16_t)(0x9F98+i),1); } for(int i=0;i<64;i++) put8((uint16_t)(0xB03C+i),1);
        for(int i=0;i<0x200;i++) { put8((uint16_t)(0x9D40+i),1); put8((uint16_t)(0x9B38+i),1); put8((uint16_t)(0x9934+i),1); }
        for(int l=0;l<5;l++) { put((uint16_t)(0x0506+2*l),(uint16_t)(l==4?8:1024>>2*l)); put((uint16_t)(0x04FA+2*l),l==level); }
        const int slot=32*level+1; put((uint16_t)(0xE330+2*slot),TILE); put((uint16_t)(0x061E +2*slot),(uint16_t)n);
        const int struck=how==NONE?-1:how==OTHER_OBJECT?2:lower;
        if(struck>=0) {
            put8((uint16_t)(TILE+7*struck+6),(uint8_t)(get8((uint16_t)(TILE+7*struck+6))|0x80));
            const uint8_t key[5]={(uint8_t)(level+(how==OTHER_LEVEL)),(uint8_t)struck,(uint8_t)(CELL+(how==OTHER_CELL?90:0)),CELL,(uint8_t)(how==ITSELF?MAIN:WRECK)};
            const int before=late?late>1?30:29:0;
            for(int i=0;i<before;i++) for(int k=0;k<5;k++) put8((uint16_t)(0xB79E +5*i+k),0x7F);
            put(0x9932,(uint16_t)before);
            enum { OBJECT=0xD000 }; for(int k=0;k<5;k++) put8((uint16_t)(OBJECT+0x0E +k),key[k]);
            if(late>1) { bp(4,OBJECT); m.cpu.ip=0x0F97; CHECK(recomp_override_step(&m)>0); m.cpu.icount=1000; }
            else { for(int k=0;k<5;k++) put8((uint16_t)(0xB79E +5*before+k),key[k]); put(0x9932,(uint16_t)(before+1)); }
        }
        put(0x990E,2); put(COUNT,0); put(0x438E,0); put8(0x294B,1); put(0x49C2,1);                                     /* the camera sees everything */
        for(int i=0;i<8;i++) { put((uint16_t)(0x48E6+2*i),0x7FFF); put((uint16_t)(0x48F6+2*i),0x8000); put((uint16_t)(0xE000+2*i),0x100); } put(0xE56A,0xE000); put(0xE570,0xE000);
        for(int i=0;i<0x80;i++) { put((uint16_t)(0x0510+2*i),(uint16_t)i); put8((uint16_t)(0x0760+i),0x80); }                 /* every model goes on the list */
        for(int i=0;i<16;i++) put((uint16_t)(0x0A60+2*i),0x0760);
        const uint32_t at=(uint32_t)(CELL*4096+2048)<<2*(level-1);
        const uint16_t a[8]={0,0,(uint16_t)at,(uint16_t)(at>>16),(uint16_t)at,(uint16_t)(at>>16),100,0};
        m.cpu.r[R_SP]=0xEF00;
        CHECK(near_call(0x04E6,8,a)==0xFF00);
        const int placed=get(COUNT); int tops=0,mains=0,wreck=0,ground=0;
        for(int i=0;i<placed;i++) {
            const uint16_t r=get((uint16_t)(LIST+2*i)); const int model=get((uint16_t)(r+8))&0x7F;
            tops+=model==TOP; mains+=model==MAIN; wreck+=model==WRECK; ground+=model==0x21;
        }
        const int all=9; const int hit=how==STRUCK;
        CHECK(mains==all-hit&&wreck==hit+(how==OTHER_OBJECT)&&ground==all-(how==OTHER_OBJECT));
        CHECK(tops==all-(on&&hit&&TOPS[t].stands)&&placed==tops+mains+wreck+ground);
        same();
    }
}

/* D197: each map's real names, indexed by the game's own loop, then the next routine START calls. Every name is found
 * at its own number, only the fourteen towns differ, and the game's loop makes the same table of the corrected names. */
static const char *folder_;
static void towns(void)
{
    static const char *const T[14][3]={ {"CE","Stupsk","Slupsk"},{"CE","Grossenhaim","Grossenhain"},{"CE","Konmarno","Komarno"},{"CE","Neuberg","Neuburg"},{"CE","Poznam","Poznan"},
        {"CE","Kaiserlautern","Kaiserslautern"},{"CE","Bruno","Brno"},{"CU","Cunapua","Cunagua"},{"NC","Kildenstroy","Kildinstroy"},{"NC","Sodanklya","Sodankyla"},{"NC","Alakurtii","Alakurtti"},
        {"PG","Bandar Khomenyi","Bandar Khomeini"},{"PG","Oaysumah","Qaysumah"},{"VN","Pnom Penh","Phnom Penh"} };
    static const char *const maps[]={"CE","CU","KO","KU","LB","ME","NC","PG","VN","full"};
    enum { TEXT=0xDD70,INDEX=0xDC70,SIZE=0x2EE }; int found=0;
    for(int k=0;k<10;k++) {
        static uint8_t f[8192]; char names[SIZE]={0}; const int full=k==9;
        if(full) for(int i=0;i<SIZE;i++) names[i]="Pnom Penh"[i%10];                     /* no room at all: 75 names of ten bytes */
        else {
            char path[600]; snprintf(path,sizeof path,"%s/%s.WLD",folder_,maps[k]);
            FILE *in=fopen(path,"rb"); CHECK(in); if(!in) continue;
            const size_t n=fread(f,1,sizeof f,in); fclose(in);
            size_t at=8+16*(f[2]|f[3]<<8); at+=2+36*(f[at]|f[at+1]<<8)+0x180+0x100;       /* as 0x54BB reads it */
            CHECK(at<n&&n-at<=SIZE); if(at>=n||n-at>SIZE) continue;
            memcpy(names,f+at,n-at);
        }
        BOTH("D197",start) {
            for(int i=0;i<SIZE;i++) put8((uint16_t)(TEXT+i),(uint8_t)names[i]);
            for(int i=0;i<0x26;i++) put8((uint16_t)(TEXT+SIZE+i),(uint8_t)(0x90+i));
            CHECK(reach(0x55E4,0x5620,0x5620,1)==0x5620);                                /* the game's own loop */
            char was[128][40]; for(int i=0;i<128;i++) for(int j=0;j<40;j++) was[i][j]=(char)get8((uint16_t)(get((uint16_t)(INDEX+2*i))+j));
            m.cpu.r[R_BP]=FRAME; m.cpu.r[R_SP]=STACK;
            CHECK(reach(0x7D71,0x7D7E,0x7D7E,-6)==0x7D7E);
            for(int i=0;i<128;i++) {
                char is[40]; for(int j=0;j<40;j++) is[j]=(char)get8((uint16_t)(get((uint16_t)(INDEX+2*i))+j));
                const char *want=was[i];
                if(!full) { was[i][39]=is[39]=0; for(int t=0;t<14;t++) if(on&&!strcmp(T[t][0],maps[k])&&!strcmp(T[t][1],was[i])) { want=T[t][2]; found++; } CHECK(!strcmp(is,want)); }
                else if(i<68) CHECK(!strcmp(is,on?"Phnom Penh":"Pnom Penh"));
            }
            for(int i=0;i<0x26;i++) CHECK(get8((uint16_t)(TEXT+SIZE+i))==0x90+i);        /* nothing after the names */
            uint16_t table[128]; for(int i=0;i<128;i++) table[i]=get((uint16_t)(INDEX+2*i));
            m.cpu.r[R_BP]=FRAME; m.cpu.r[R_SP]=STACK;
            CHECK(reach(0x55E4,0x5620,0x5620,1)==0x5620);
            for(int i=0;i<128;i++) CHECK(table[i]==get((uint16_t)(INDEX+2*i)));
            same();
        }
    }
    now_on=1; CHECK(found==28);                                                          /* fourteen, in both engines */
}

/* D200 to D204, from a player's report (30 December 2026). */
static int apart(uint16_t a,uint16_t b) { return abs((int16_t)(a-b)); }
static int held(int v,int low,int high) { return v<low?low:v>high?high:v; }
static int odd(int v,int low,int high) { return v>high?high:v>=low?v:v<=-0x4000?high:low; }       /* VGAME C67A */
static void directions(void)
{
    static const uint16_t bank[]={0x0040,0x4000,0xC000,0x2A00,0x9000,0xE000};
    unsigned wrong=0;
    for(int h=0;h<0x10000;h+=0x400) for(int p=-0x3800;p<=0x3800;p+=0x3800) for(int k=0;k<6;k++) {
        const double T=6.283185307179586/65536; const uint16_t b=(uint16_t)(bank[k]+(k==0?h:0));
        const double cp=cos(p*T)*32767; const int s=(int)lrint(cp*sin(h*T)),c=(int)lrint(cp*cos(h*T)),bs=(int)lrint(cp*sin(b*T)),bc=(int)lrint(cp*cos(b*T));
        BOTH("D200",vgame) {
            put(0x2D98,(uint16_t)s); put(0x2DA4,(uint16_t)c); put(0x2D9A,(uint16_t)bs); put(0x2D9C,(uint16_t)bc); put(0x2D9E,(uint16_t)-(int)lrint(32767*sin(p*T)));
            CHECK(near_call(0x2CB9,0,NULL)==0xFF00);
            const int west=!on&&!c&&s<0,left=!on&&!bc&&bs<0; wrong+=west+left;
            CHECK(apart(get(0x2DEE),(uint16_t)(west?-h:h))<0x200); CHECK(apart(get(0x2DF2),(uint16_t)(left?-b:b))<0x200);       /* the game's own arcs are up to 2.4 degrees off at this pitch */ CHECK(apart(get(0x2DF0),(uint16_t)p)<0x100);
            same();
        }
    }
    CHECK(wrong>=20);
    BOTH("D201",vgame) {
        uint8_t *was=malloc(MEM_SIZE); memcpy(was,m.mem,MEM_SIZE); m.cpu.ip=0x0030; recomp_override_step(&m);
        CHECK(get(0x7DD4)==(on?0xFF04:0xFF02)); memcpy(was+phys(ds,0x7DD4),m.mem+phys(ds,0x7DD4),2); CHECK(!memcmp(was,m.mem,MEM_SIZE)); free(was); runs++;
    }
    /* 5D35 to 5DCC: the heading error held, twice that the bank wanted, held to the type's limit, and the change of bank, held to a sixteenth of it. */
    static const int errs[]={-0x8000,-0x7000,-0x5555,-0x4001,-0x4000,-0x3FFF,-0x3000,-0x2001,-0x2000,-0x1FFF,-0x1000,-0x400,-1,0,1,0x7FF,0x1800,0x2000,0x2001,0x3FFF,0x4000,0x6000,0x7FFF},
                     rolls[]={-0x8000,-0x7123,-0x5000,-0x4001,-0x4000,-0x3000,-0x1234,-0x200,0,0x100,0x2468,0x3000,0x3FFF,0x4001,0x45E6,0x5000,0x6789,0x7FFF};
    for(int id=0;id<2;id++) for(unsigned i=0;i<sizeof errs/sizeof *errs;i++) for(unsigned j=0;j<sizeof rolls/sizeof *rolls;j++) for(int limit=3;limit<8;limit+=2)
        BOTH(id?"D203":"D202",vgame) {
            const int err=errs[i],roll=rolls[j];
            const uint16_t plane=3*0x24; const int turn=on&&id,back=on&&!id;
            put((uint16_t)(plane-0x3E86),0x1234); put((uint16_t)(plane-0x3E82),(uint16_t)roll); put(0x9520,2); put((uint16_t)(0x300A+2*32),(uint16_t)limit);
            bp(-0x0C,(uint16_t)(0x1234+err)); bp(-0x22,3); bp(-0x1C,3);
            CHECK(reach(0x5D35,0x5DCC,0x5DCC,0)==0x5DCC);
            const int e=turn?held(err,-0x2000,0x2000):odd(err,-0x2000,0x2000), top=(int16_t)(limit<<12);
            const int want=turn?held(2*e,-top,top):odd(2*e,-top,top), step=limit<<8;
            const int change=(want<0?turn:back)?held(want-roll,-step,step):odd((int16_t)(want-roll),-step,step);
            CHECK((int16_t)bpv(-0x34)==want); CHECK((int16_t)m.cpu.r[R_AX]==change);
            same();
        }
    for(int rate=3;rate<=60;rate++) for(int from=0;from<3;from++) BOTH("D204",vgame) {
        const uint16_t caller=from==0?0x04AB:from==1?0x11F9:0xC26C; const int view=from==0;
        put(0x4ED0,6); put(0x368E,(uint16_t)rate); bp(2,caller);
        for(int k=0;k<rate;k++) { put(0x3D8E,(uint16_t)(1000*rate+k)); CHECK(reach(0xD888,0xD8A2,0xD8A2,0)==0xD8A2); }
        CHECK(get(0xC07A)==(uint16_t)(on?view*8*0x1800:rate*0x1800)); CHECK(get(0xC078)==(uint16_t)(on?view*8*0x1B00:rate*0x1B00));
        same();
    }
}

/* D219, D221, D222: what the moving map leaves out. A bank of made-up models (the layout of the theatres' .3DG files): one form
 * with the given corners and single-coloured triangles, lines, and height. */
enum { BANK=0x7000 };
static uint16_t bank_at;
static void bank16(uint16_t v) { seg_write16(&m.cpu,BANK,bank_at,v); bank_at+=2; }
static void bank8(uint8_t v) { mem_write8(&m.cpu,phys(BANK,bank_at),v); bank_at++; }
static uint16_t form(int corners,int polygons,int water,int lines,int height,int shared)
{
    if(bank_at&1) bank_at++;
    const uint16_t at=bank_at; const int faces=polygons+lines;
    bank16(0); bank16(1); bank16((uint16_t)corners); bank16((uint16_t)faces);
    for(int k=0;k<faces;k++) { if(shared&&k==1) { bank16(0x8012); bank16(0x8100); bank16(0x1234); } bank16(0); bank16(0x7FFF); bank16(0); bank16(0); bank16(0); }
    for(int k=0;k<faces;k++) { bank8((uint8_t)(shared?2:0)); if(shared) { bank8(0); bank8(1); } }
    for(int k=0;k<corners;k++) { if(shared&&k==1) bank16(0x8003); bank16((uint16_t)(k*100)); bank16((uint16_t)(k==corners-1?height:0)); bank16((uint16_t)(k&1?300:0)); }
    bank16(3); for(int k=0;k<3;k++) { bank8((uint8_t)k); bank8((uint8_t)((k+1)%3)); }
    const uint16_t table=bank_at; bank_at=(uint16_t)(bank_at+2*faces);
    for(int k=0;k<faces;k++) {
        seg_write16(&m.cpu,BANK,(uint16_t)(table+2*k),bank_at);
        if(shared) { bank8(0x81); bank8(7); }                          /* an operation the scan passes over */
        if(k<polygons) { bank8(3); bank8(0); bank8(1); bank8(2); bank8((uint8_t)(k<water?0x39:0xEC)); } else { bank8(0x41); bank8(0xFA); bank8(0); }
        bank8(0xFF);
    }
    return at;
}
static void models(int type,int n,const uint16_t (*list)[2])            /* its list of forms: range, form */
{
    if(bank_at&1) bank_at++;
    seg_write16(&m.cpu,BANK,(uint16_t)(2+2*type),bank_at);
    for(int k=0;k<n;k++) { bank16(list[k][0]); bank16(list[k][1]); }
}
static uint16_t river(int colour,int corners,int faces)                 /* one line, as in the theatres' files */
{
    if(bank_at&1) bank_at++;
    const uint16_t at=bank_at;
    bank16(0); bank16(1); bank16((uint16_t)corners); bank16((uint16_t)faces);
    if(faces) { for(int k=0;k<5;k++) bank16(0); bank8(0); }
    for(int k=0;k<corners;k++) { bank16((uint16_t)(k*1024-512)); bank16(0); bank16((uint16_t)(k&1?512:-512)); }
    bank16(1); bank8(0); bank8(1);
    if(faces) bank16((uint16_t)(bank_at+2));
    bank8(0x41); bank8((uint8_t)colour); bank8(0); bank8(0xFF);
    return at;
}
/* D227: a river's straight stand-in on the map. Level, size of its squares, what the piece is, whether the finer river shows, and the place: two of Cuba's and
 * Korea's that have no finer river (372, 180 and 44, 76 km) and others. D219 and D221 are off here: no finer river at zooms 4 and 5, nor one with an empty close form. */
static void river_map(void)
{
    static const int place[][3]={{108,52,1},{372,180,0},{44,76,0},{376,180,1},{44,72,1},{508,508,1},{4,4,1}};
    for(int level=2;level<=4;level++) for(int size=16;size<=512;size*=2) for(int kind=0;kind<6;kind++) for(int finer=0;finer<2;finer++) for(unsigned p=0;p<sizeof place/sizeof place[0];p++) BOTH("D227",vgame) {
        enum { PIECE=0xD000 };
        put(0xB78C,BANK); bank_at=0x200;
        const uint16_t a[2][2]={{(uint16_t)(kind==3?0x100:0x8001),river(kind==1?0xEE:0xFA,kind==2?3:2,kind==4)},{0x8001,river(0xFA,2,0)}}; models(41,kind==3?2:1,a);
        const uint16_t b[2][2]={{(uint16_t)(finer?0x8001:0x100),finer?river(0xFA,2,0):form(0,0,0,0,0,0)},{0x8001,river(0xFA,2,0)}}; models(65,finer?1:2,b);
        const int x=place[p][0]*128,y=place[p][1]*128;
        put(0xE328,(uint16_t)level); put(0x950E,(uint16_t)size); m.cpu.r[R_BX]=PIECE; put(PIECE,(uint16_t)(x%4096-2048)); put(PIECE+2,(uint16_t)(y%4096-2048)); put(PIECE+4,0); put8(PIECE+6,41);
        bp(-0x0C,(uint16_t)(x/4096)); bp(-0x0E,(uint16_t)(y/4096));
        const int gone=on&&level==3&&size>64&&(kind==0||kind>=4)&&finer&&place[p][2];
        CHECK(reach(0x128C,0x128F,0x12B3,0)==(gone?0x12B3:0x128F));
        same();
    }
}
static void land_map(void)
{
    /* D219: nothing close by, then a line, a patch, a single point, or nothing at all */
    for(int kind=0;kind<6;kind++) for(int type=0;type<0x80;type+=37) BOTH("D219",vgame) {
        static const uint16_t near_[6]={0x0100,0x0200,0x0800,0x0100,0x0400,0x0200};
        put(0xB78C,BANK); seg_write16(&m.cpu,BANK,0,0x80); bank_at=0x200;
        uint16_t l[3][2]={{near_[kind],form(kind==4?4:0,kind==4,0,0,0,0)},{0x1000,0},{0x8001,0}}; int n=2; l[1][0]=0x8001;
        if(kind==0) l[1][1]=form(2,0,0,1,0,0); else if(kind==1) l[1][1]=form(4,1,0,0,0,1); else if(kind==2) l[1][1]=form(1,0,0,1,0,0);
        else if(kind==5) { l[1][0]=0x1000; l[1][1]=form(0,0,0,0,0,0); l[2][0]=0x8001; l[2][1]=form(2,0,0,1,0,0); n=3; } else l[1][1]=form(kind==4?2:0,0,0,kind==4,0,0);
        models(type,n,(const uint16_t(*)[2])l); bp(4,(uint16_t)(0x4500|type)); put(0x7B32,0xC001);      /* the map's matrix, as read from the game */
        CHECK(reach(0x1439,0x143B,0x143B,-1)==0x143B);
        const int32_t product=(int32_t)(int16_t)get(m.cpu.r[R_SP])*(int16_t)0xC001; int depth=abs((int16_t)((uint32_t)product>>16)),taken=0;      /* as 1452:0330 and 120A:0127 */
        while(depth>l[taken][0]) taken++;
        CHECK(taken==(!on?0:kind==0||kind==1?1:kind==5?2:0)); CHECK(taken||!get(m.cpu.r[R_SP]));
        same();
    }
    /* D221: which level is drawn at all, and what of it */
    for(int pass=0;pass<5;pass++) for(int size=1;size<=0x1000;size*=2) BOTH("D221",vgame) {
        put(0x9518,(uint16_t)pass); m.cpu.r[R_AX]=(uint16_t)size;
        const int drawn=size>16||(on&&(pass==2||pass==3)&&(size==8||size==16));
        CHECK(reach(0x1248,0x1250,0x1344,0)==(drawn?0x1250:0x1344));
        same();
    }
    for(int size=8;size<=32;size*=2) for(int polygons=0;polygons<5;polygons++) for(int water=0;water<=polygons;water++) for(int lines=0;lines<2;lines++) for(int high=0;high<2;high++) for(int shared=0;shared<2;shared++)
      BOTH("D221",vgame) {
        enum { PIECE=0xD000 };
        put(0xB78C,BANK); bank_at=0x200; const uint16_t l[1][2]={{0x8001,form(4,polygons,water,lines,high*24,shared)}}; models(9,1,l);
        put(0x950E,(uint16_t)size); put(0xE476,PIECE); put(PIECE+4,0); put(PIECE+6,0x4509);
        const int drawn=size>16||!on||(!high&&polygons&&2*water>=polygons);
        CHECK(reach(0x127F,0x1289,0x12B3,0)==(drawn?0x1289:0x12B3));
        same();
      }
    /* D222: what stands a little above the ground */
    for(int height=-300;height<1100;height+=height<-3||height>140?50:1) BOTH("D222",vgame) {
        enum { PIECE=0xD000 };
        m.cpu.r[R_BX]=PIECE; put(PIECE+4,(uint16_t)height);
        CHECK(reach(0x1283,0x1289,0x12B3,0)==(!height||(on&&height>0&&height<128)?0x1289:0x12B3));
        same();
    }
}
static void map_border(void)
{
    /* D224: one square further on each side, and of those only what reaches into the window. What reaches is worked out here in pixels. */
    for(int side=4;side<=64;side*=4) for(int low=0;low<3;low++) for(int high=low;high<side;high+=1+side/5) BOTH("D224",vgame) {
        put(0x9510,(uint16_t)side); bp(-6,(uint16_t)low); bp(-8,(uint16_t)(high/2)); bp(-0x12,(uint16_t)high); bp(-2,(uint16_t)(side-1));
        CHECK(reach(0x1273,0x1276,0x1276,4)==0x1276);
        CHECK(get(FRAME-6)==(on&&low?low-1:low)); CHECK(get(FRAME-8)==(on&&high/2?high/2-1:high/2)); CHECK(get(FRAME-0x12)==(on&&high<side-1?high+1:high)); CHECK(get(FRAME-2)==side-1);
        same();
    }
    for(int shift=1;shift<=8;shift++) for(int where=0;where<9;where++) for(int px=(3*shift+where)%5;px<40;px+=5) for(int empty=0;empty<2;empty++) BOTH("D224",vgame) {
        enum { PIECES=0xD000, ROW=32*3+5, W=76, H=60 }; const int place=(px/5+empty)&1;
        const int size=0x1000>>shift, x=7,y=4, left=where%3==0?-size-px%7*size/8:where%3==1?W/2-size/2:W+px%5*size/8, top=where/3==0?-size-px%6*size/8:where/3==1?(H*4/3)/2-size/2:H*4/3+px%4*size/8;
        /* the square's corner on the screen (the height before the squeeze to three quarters) */
        put(0x0D1E,38); put(0x0D20,30); put(0x2293,W); put(0x2295,H); put(0x950E,(uint16_t)size); put(0xE328,3); put(0xDEF8,(uint16_t)shift);
        put(0x9512,(uint16_t)(x*size+38-left)); put(0x9514,(uint16_t)(y*size+40-top)); bp(-0x0C,(uint16_t)x); bp(-0x0E,(uint16_t)y);
        bp(-0x14,(uint16_t)(left+size/2-38)); bp(-4,(uint16_t)(top+size/2-40));
        const int ox=(px*997)%4700-2350, oy=(px*1733+where*311)%4700-2350;
        put(0xB78C,BANK); bank_at=0x200; uint16_t l[2][2]={{0x8001,form(4,1,0,0,0,0)},{0x8001,0}}; if(empty) { l[0][0]=0x100; l[1][1]=l[0][1]; l[0][1]=form(0,0,0,0,0,0); } models(9,1+empty,(const uint16_t(*)[2])l);
        put(PIECES,(uint16_t)ox); put(PIECES+2,(uint16_t)oy); put(PIECES+4,0); put8(PIECES+6,9); put((uint16_t)(2*ROW+0x061E),1); put((uint16_t)(2*ROW-0x1CD0),PIECES);
        const double u=1<<shift, a=left+size/2+ox/u, b=a+300/u, d=(top+size/2+oy/u)*0.75, t=d-300/u*0.75;      /* the form reaches 300 east and 300 north */
        const int beside=left>W||left+size<=0||top>H*4/3||top+size<=0, in=b>=0&&a<=W&&d>=0&&t<=H, out=b<-2||a>W+3||d<-2||t>H+3;
        if(beside&&!in&&!out) { same(); continue; }                     /* a hair outside: may be drawn, shows nothing */
        if(place) { m.cpu.r[R_BX]=PIECES; CHECK(reach(0x1289,0x128C,0x12B3,0)==(on&&beside&&!in?0x12B3:0x128C)); }
        else { m.cpu.r[R_AX]=5; CHECK(reach(0x130E,0x1311,0x1311,3)==0x1311); CHECK(m.cpu.r[R_AX]==(on&&beside&&!in?0xFFFF:5)); }
        same();
    }
}

int main(int argc,char **argv)
{
    if(argc!=2&&argc!=3) { fprintf(stderr,"usage: check_wave3 DIR_WITH_THE_GAME [one group]\n"); return 2; }
    m.mem=calloc(1,MEM_SIZE); saved=malloc(MEM_SIZE);
    if(!m.mem||!saved) return 2;
    folder_=argv[1]; program *all[]={&vgame,&start,&end_,&logo};
    for(int i=0;i<4;i++) { char path[600]; snprintf(path,sizeof path,"%s/%s",argv[1],all[i]->name); if(!load(all[i],path)) { fprintf(stderr,"%s?\n",path); return 2; } }
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    struct { const char *name; void (*test)(void); } T[]={{"copies",copies},{"roster",roster},{"scoring",scoring},{"awards",awards},{"screens",screens},{"clocks",clocks},{"stick",stick},{"troops",troops},{"second_read",second_read},{"spelling",spelling},{"spelling_width",spelling_width},{"towns",towns},{"wrecks",wrecks},{"directions",directions},{"map",land_map},{"map_border",map_border},{"river_map",river_map}};
    for(unsigned i=0;i<sizeof T/sizeof T[0];i++) { if(argc==3&&strcmp(argv[2],T[i].name)) continue; const int f=failures; const unsigned r=runs; T[i].test(); printf("%s: %u runs, %d failures\n",T[i].name,runs-r,failures-f); fflush(stdout); }
    recomp_shutdown(&m);
    printf("wave 3: %u staged runs, both engines; %d failures\n",runs,failures);
    return failures?1:0;
}
