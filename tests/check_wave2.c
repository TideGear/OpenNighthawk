/* Staged checks of the fix plan's second wave: check_wave2 path/to/VGAME.EXE [one group] (generated build).
 * As check_wave1: the state just before one faulty instruction, the original code run to the next decision in both
 * engines with the fix off and on. Off must show the original's fault, on the corrected result. What needs the world
 * in memory (D125, D159, D162's drawing, D167) was checked in flight; docs/bugs.md has the results. */
#include "staged.h"

static uint32_t seed=1;
static uint32_t rnd(void) { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed; }
static int16_t clamp16(int32_t v,int lo,int hi) { return (int16_t)(v<lo?lo:v>hi?hi:v); }

static void keys(void)
{
    for(int home=0;home<2;home++) for(uint16_t at=0;at<9000;at+=500) BOTH("D119",vgame) {
        put(0x9912,at);
        CHECK(reach(home?0xD2D4:0xD2CC,home?0xD2D9:0xD2D1,0,0)==(home?0xD2D9:0xD2D1));
        CHECK(get(0x9912)==(uint16_t)(at+(on?0:home?-60:60)));
        same();
    }
}

/* D120: the three ways past the calculation, and the way on. */
static void autopilot(void)
{
    static const uint16_t views[]={0,1,3,0x84,0x8B};
    const double turn=8*atan(1);
    for(int v=0;v<5;v++) for(int cockpit=0;cockpit<2;cockpit++) for(int small=0;small<2;small++) for(int broken=0;broken<2;broken++)
     for(int deg=0;deg<360;deg+=15) for(int near_=0;near_<2;near_++) BOTH("D120",vgame) {
        const double a=deg*turn/360; const int far_=near_?0x180:0x700;
        put(0xC0A6,views[v]); put(0x368C,(uint16_t)cockpit); mem_write8(&m.cpu,phys(ds,0x294B),(uint8_t)small); put(0x3664,broken?8:0);
        put(0xC0D0,12000); put(0xC0DE,14000); put(0x2EAE,1); put(0xC0A4,0x1234); put(0x368E,15);
        put(0x2EA2,(uint16_t)(int)(12000+far_*sin(a))); put(0x2EA4,(uint16_t)(int)(14000-far_*cos(a)));
        put(0x2EA6,(uint16_t)12000); put(0x2EA8,(uint16_t)20000);                     /* the one after it: due south */
        const uint16_t from=!cockpit?0x79E8:v?0x7A90:0x7C6A;
        const uint16_t to=!cockpit||v||broken?(small&&cockpit&&!v?0x80F1:0x8140):small?0x80A3:0x7FEF;
        if(!small&&cockpit&&!v) { m.cpu.ip=0x7F6B; CHECK(reach(0x7F6B,to,to,0)==to); }
        else CHECK(reach(from,to,to,0)==to);
        const int main_hud=cockpit&&!v&&!small, runs_=!broken&&(main_hud||on), stepped=runs_&&near_;
        const int own_bearing=!broken&&cockpit&&!v&&small&&!on;                       /* the small HUD's own sum: no step */
        CHECK(get(0x2EAE)==(stepped?2:1));
        const double want=(near_&&stepped)?0:deg;                                       /* after a step the bearing still is the old waypoint's */
        (void)want;
        if(runs_||own_bearing) CHECK(abs((int16_t)(get(0xC0A4)-(uint16_t)(int)(deg*65536.0/360)))<0x120);
        else CHECK(get(0xC0A4)==0x1234);
        if(to==0x80A3) CHECK(m.cpu.r[R_AX]==get(0xC0A4));
        same();
    }
}

/* D124 and D159's stack work: rounds that land on open ground, with an explosion on the screen and without. */
static void rounds(void)
{
    static const char *ids[]={"D124","D159","D117"};
    for(int combo=0;combo<8;combo++) for(int timer=-1;timer<=16;timer+=timer<1?1:5) for(int designated=-1;designated<3;designated++)
     for(int slot=0;slot<8;slot+=5) for(int e=ENGINE_INTERP;e<=ENGINE_RECOMP;e++) {
        now_id="D124+D159"; now_on=combo; fixes_enable("all",0);
        for(int i=0;i<3;i++) if(combo>>i&1) fixes_enable(ids[i],1);
        prepare(&vgame,e);
        const uint16_t r=(uint16_t)(0xE47A+12*slot), sp=FRAME-0x4A;
        m.cpu.r[R_SP]=sp; bp(-0x24,(uint16_t)slot); m.cpu.r[R_BX]=(uint16_t)(12*slot);
        put(r,9000); put((uint16_t)(r+2),9100); put((uint16_t)(r+4),0xFFF0); put(0xB198,4);
        put(0xC0CC,20000); put(0xC0D6,21000); put(0xC0DC,7); put(0x9D3C,(uint16_t)timer);
        put(0x3D94,(uint16_t)designated); put(0xB2D0,11111); put(0xB2D2,12222); put(0xB2DC,0x133); put(0x3D96,5); put(0x9D3E,1);
        CHECK(reach(0xA101,0xA1DF,0xA1DF,0)==0xA1DF);
        CHECK(m.cpu.r[R_SP]==sp&&m.cpu.r[R_AX]==4&&bpv(-0x24)==slot+1&&!get(r));
        CHECK(get(0xB2D0)==11111&&get(0xB2D2)==12222&&get(0xB2DC)==0x133&&get(0x3D96)==5&&get(0x9D3E)==1);
        if(timer>0) CHECK(get(0xC0CC)==20000&&get(0xC0D6)==21000&&get(0xC0DC)==7&&get(0x9D3C)==timer);
        else CHECK(get(0xC0CC)==9000&&get(0xC0D6)==9100&&get(0xC0DC)==0xFFF0&&get(0x9D3C)==0xFFFF);
        same();
    }
}

static void flight(void)
{
    static const uint16_t heights[]={0,0x7F,0x80,0x81,0x100,3000,40000};
    for(int deck=0;deck<2;deck++) for(int i=0;i<7;i++) for(int throttle=90;throttle<=100;throttle+=10) BOTH("D126",vgame) {
        put(0xC0CE,deck?0x80:0); put(0x2DF4,heights[i]); put(0x2E0A,(uint16_t)throttle);
        const int fires=deck&&throttle==100&&(!on||heights[i]==0x80);
        CHECK(reach(0x2025,0x2033,0x2060,0)==(fires?0x2033:0x2060));
        same();
    }
    /* D127: the drop in a second must not depend on S; 8 steps a second keep the original's. */
    static const uint16_t rates[]={4,5,8,9,11,15,30};
    for(int i=0;i<7;i++) for(uint16_t below=1;below<4000;below+=37) for(uint16_t shift=1;shift<4;shift++) BOTH("D127",vgame) {
        put(0x368E,rates[i]); put(0xB03A,5000); put(0xB07E,(uint16_t)(5000-below)); m.cpu.r[R_CX]=shift; put(0x2DF0,500);
        CHECK(reach(0x2977,0x2984,0x2984,0)==0x2984);
        const int drop=(int16_t)(500-get(0x2DF0)), original=below>>shift;
        if(!on||rates[i]==8) CHECK(drop==original);
        else CHECK(abs(drop*rates[i]-original*8)<=(rates[i]+1)/2);
        same();
    }
    for(uint32_t h=0;h<0x10000;h+=h<0x400?1:119) for(int land=0;land<2;land++) BOTH("D128",vgame) {
        put(0x2DF4,(uint16_t)h); m.cpu.r[R_AX]=2;
        CHECK(reach(land?0x980D:0x97F6,0x9816,0x9816,0)==0x9816);
        const int above=(int)h-(land?0:0x80), want=land?(int)(h>>7):above<0?(on?-1:(above&0xFFFF)>>7):above>>7;
        CHECK((int16_t)m.cpu.r[R_CX]==want-2);
        same();
    }
    /* D129: the counter goes up on every 16th step; the message comes with count 1. */
    for(uint16_t s=5;s<=30;s++) BOTH("D129",vgame) {
        int ticks=0; uint64_t clock=0; put(0x368E,s);
        for(uint16_t count=2;count<40;count++) {                               /* the message's own step has made it 2 */
            put(0x3DC8,count); const uint64_t t=m.cpu.icount;
            const uint16_t at=reach(0x4258,0x4266,0x4274,0); clock+=m.cpu.icount-t;
            if(at==0x4266) break;
            CHECK(at==0x4274); ticks++;
        }
        const double seconds=ticks*16.0/s;
        if(on) CHECK(seconds>=1.0&&seconds<=3.3&&(s<7||(seconds>1.4&&seconds<2.7)));
        else CHECK(ticks==(16/s>1?16/s-1:0));
        same();
    }
    for(int i=0;i<4000;i++) { const uint16_t want=(uint16_t)(rnd()%23000),have=(uint16_t)(rnd()%23000),climb=(uint16_t)(rnd()%3000-1500); BOTH("D130",vgame) {
        put(0x3684,want); put(0x2DF4,have); put(0x98F6,climb);
        CHECK(reach(0x2288,0x22A3,0x22A3,0)==0x22A3);
        const int32_t sum=(want-have)*16-(int16_t)climb;
        CHECK((int16_t)m.cpu.r[R_AX]==clamp16(on?sum:(int16_t)sum,-0x1400,0x0C00));
        same();
    } }
    for(uint16_t throttle=0;throttle<3;throttle++) for(int hole=0;hole<2;hole++) for(uint16_t leak=0;leak<20;leak+=7) BOTH("D142",vgame) {
        put(0x2E0A,(uint16_t)(throttle*50)); put(0x3664,hole?0x20:0); put(0xC5F4,leak); put(0x3666,3000); m.cpu.r[R_DX]=0;
        CHECK(reach(0x252A,0x2555,0x2555,0)==0x2555);
        const int engine=throttle?throttle*50*throttle*50/1000+2:0, lost=engine+(hole&&(throttle||on)?leak:0);
        CHECK(get(0x3666)==3000-lost);
        same();
    }
    /* D173, from the deck decision to the ground's own check: lifted from below, or the ship is solid there. */
    static const struct { int dx,dy,hull,edge; } at[]={{0,0,1,1},{4,-26,1,1},{-4,26,1,1},{5,0,0,1},{0,28,0,1},{-7,-29,0,1},{8,0,0,0},{0,31,0,0},{-11,37,0,0},{40,0,0,0}};
    static const uint16_t heights_now[]={0,10,0x6F,0x70,0x7F,0x80,0xC0};
    for(int k=0;k<10;k++) for(int before=0x40;before<0x100;before+=0x40) for(int h=0;h<7;h++) for(int real=0;real<2;real++) for(int out=0;out<2;out++) for(int spared=0;spared<(k?1:3);spared++) BOTH("D173",vgame) {
        const uint16_t now=heights_now[h]; const uint32_t fx=(uint32_t)(20000+at[k].dx)*32,fy=(uint32_t)(32768-15000-at[k].dy)*32;
        for(int q=0;q<16;q++) put((uint16_t)(0xB09C+16*q),q==6?(uint16_t)before:0x55);
        put(0x3D8E,0x127); put(0x2DF4,now); put(0xC0CE,0); put(0xE00C,3); put(0xB2D0+48,20000); put(0xB2D2+48,15000); mem_write8(&m.cpu,phys(ds,0xB2D7+48),2);
        put(0xC0D0,(uint16_t)(20000+at[k].dx)); put(0xC0DE,(uint16_t)(15000+at[k].dy)); put(0xB194,300); put(0x9930,0xA0); put(0x9B36,0x800);
        put(0xBA3C,(uint16_t)fx); put(0xBA3E,(uint16_t)(fx>>16)); put(0xC056,(uint16_t)fy); put(0xC058,(uint16_t)(fy>>16));
        put(0x9924,0); put(0x9926,0x0050); mem_write16(&m.cpu,0x540,(uint16_t)real); put(0xC0A6,out?0x84:0); put(0x9F96,out?0x80:0);
        put(0x2E0C,spared==1); put(0xC09A,spared==2);                             /* the start's grace; the pilot has ejected */
        CHECK(reach(0x4109,0x4274,0x4274,0)==0x4274);
        const int inside=abs(at[k].dx)<=(real?12:8)&&abs(at[k].dy)<=(real?38:30), low=on&&!spared&&now<0x80&&before<0x80;
        const int hit=low&&inside&&(now<0x70?at[k].hull:at[k].edge);
        CHECK(get(0xC0CE)==(inside&&!low?0x80:0)); CHECK(get(0x3DA2)==(inside&&!low)); CHECK(get(0x9930)==(real?0x180:0x100)&&get(0x9B36)==(real?0x4C0:0x3C0));
        CHECK((get(0x9F96)&0xFF)==(out?0x80:0)+hit);
        CHECK(reach(0x42DE,0x42EC,0x4326,0)==(hit?0x42EC:0x4326));
        CHECK((get(0x9F96)&0xFF)==(out?0x80:0));
        same();
    }
}

static void displays(void)
{
    /* D132: a leg's estimate against what the engine burns in the same time. */
    static const uint16_t speeds[]={1000,2001,5000,13000}; static const uint16_t legs[]={50,700,6000,30000};
    for(uint16_t t=0;t<=100;t+=5) for(int hole=0;hole<2;hole++) for(int s=0;s<4;s++) for(int l=0;l<4;l++) for(int also=0;also<2;also++) BOTH("D132",vgame) {
        if(on&&also) fixes_enable("D142",1);
        put(0x2E0A,t); put(0x3664,hole?0x20:0); put(0xC5F4,6); put(0xB07E,speeds[s]); bp(-4,legs[l]); bp(-0x12,1); bp(-0xC,0x5555);
        CHECK(reach(0x90A1,0x90EC,0x90EC,0)==0x90EC);
        const uint32_t steps=legs[l]/((speeds[s]>2000?speeds[s]:10800)>>6); const int leak=hole?6:0;
        CHECK(bpv(-0x1A)==steps);
        uint32_t want=4*steps*(uint32_t)(t?t*t/1000+2+leak:also?leak:0); if(want>32767) want=32767;
        if(!on) want=(uint16_t)((uint16_t)((t*t/1000+leak)*steps)*5);
        CHECK(bpv(-0xC)==want);
        same();
    }
    for(int32_t left=0;left<=10000;left+=2000) for(uint32_t burn=0;burn<0x10000;burn+=977) BOTH("D143",vgame) {
        bp(-6,(uint16_t)left); bp(-0x12,2); bp(-0xE +4,(uint16_t)burn);
        CHECK(reach(0x91E5,0x91F0,0x91F0,0)==0x91F0);
        CHECK(bpv(-6)==(on?(uint32_t)left>burn?(uint16_t)(left-burn):0:(uint16_t)(left-burn)));
        same();
    }
    /* D133: the bomb's own limit, 1000h, at every bearing, seen or not; the range as the straight-ahead one. */
    for(int seen=0;seen<2;seen++) for(int deg=0;deg<360;deg+=5) for(int cells=40;cells<1100;cells+=95) for(int height=4000;height<=20000;height+=8000) BOTH("D133",vgame) {
        const double a=deg*atan(1)/45; const int heading=0x6000;
        if(seen&&deg>25&&deg<335) continue;
        const int dx=(int)(cells*sin(a+heading*atan(1)/8192)),dy=-(int)(cells*cos(a+heading*atan(1)/8192));
        put(0xC0D0,15000); put(0xC0DE,15000); put(0x2DEE,heading); put(0x2DF4,(uint16_t)height); put(0x3D94,7);
        put(0xB2D0+112,(uint16_t)(15000+dx)); put(0xB2D2+112,(uint16_t)(15000+dy));
        put(0x4A10,seen?0x90:0xFFFF); put(0xDEBE,(uint16_t)(seen?-(int)(cells*cos(a)/8):-20)); bp(-0x20,0x1C); bp(-8,0); bp(-4,0);
        const uint16_t end=reach(0xA3B2,0xA457,0xA457,0); CHECK(end==0xA457);
        const int angle=deg>180?360-deg:deg, game_range=abs(dx)>abs(dy)?abs(dx)+abs(dy)/2:abs(dy)+abs(dx)/2;
        const int near_=(on&&!seen?game_range:seen?(int)(cells*cos(a)):160)/56<10, reachable=(height>>5)*5>game_range;
        if(!on) CHECK(bpv(-8)==(near_&&reachable));
        else if(angle!=20&&angle!=25) CHECK(bpv(-8)==(near_&&reachable&&angle<=22));
        CHECK(get(0xE588)==bpv(-8));
        same();
    }
    for(uint16_t slot=0;slot<20;slot++) for(int own=0;own<2;own++) for(int nearest=0;nearest<2;nearest++) BOTH("D141",vgame) {
        const uint16_t r=(uint16_t)(36*slot); m.cpu.r[R_BX]=r; put((uint16_t)(0xC16A+r),9); put(0xE00C,4); put((uint16_t)(0xC184+r),0);
        mem_write8(&m.cpu,phys(ds,0xB2D7+16*9),own?2:0); mem_write8(&m.cpu,phys(ds,0xB2D7+16*4),nearest?2:0);
        CHECK(reach(0x6152,0x616E,0x616E,0)==0x616E);
        CHECK(get((uint16_t)(0xC170+r))==((on?own:nearest)?0x8C:0x0C));
        same();
    }
    for(int with=-1;with<4;with++) for(uint16_t other=0;other<20;other+=3) for(uint16_t count=0;count<3;count++) for(uint16_t left=0;left<2;left++) BOTH("D146",vgame) {
        for(int s=0;s<4;s++) { put((uint16_t)(0x3670+4*s),s==with?18:other); put((uint16_t)(0x3672+4*s),s==with?left:count); }
        const int first=with==0?left:count, any=(with>=0&&left)||(other==18&&count);
        CHECK(reach(0xB083,0xB08A,0xB091,0)==((on?any:first)?0xB08A:0xB091));
        same();
    }
    for(uint16_t slot=0;slot<12;slot++) for(int which=0;which<2;which++) BOTH("D155",vgame) {
        put(0xB07C,slot); const uint16_t yes=which?0xB450:0xA822,no=which?0xB470:0xA89B;
        CHECK(reach(which?0xB449:0xA81B,yes,no,0)==(slot>8||(slot==8&&on)?yes:no));
        same();
    }
    /* D158: both routines from their entries, day and night take-off, to the 16-bit end of the clock. */
    for(int night=0;night<2;night++) for(uint32_t t=0;t<65000;t+=t%1800==1790?10:t%1800?1790:10) for(int which=0;which<2;which++) BOTH("D158",vgame) {
        put(0x368A,(uint16_t)night); put(0x98A0,100); const uint16_t a[1]={(uint16_t)t};
        const int hour=(int)((t+100)/1800)+(night?18:6), minute=(int)((t+100)%1800/30); char want[8],have[8];
        if(t+100>65535) continue;
        CHECK(near_call(which?0x9335:0x92CD,1,a)==0xFF00);
        for(int k=0;k<6;k++) have[k]=(char)mem_read8(&m.cpu,phys(ds,(uint16_t)(0x98A6+k))); have[5]=0;
        if(on||hour<24) { snprintf(want,sizeof want,"%02d:%02d",hour%24,minute); CHECK(!strcmp(want,have)); }
        else CHECK(have[0]>'2'||(have[0]=='2'&&have[1]>='4'));
        same();
    }
    /* D162: which offsets are drawn. The arguments of 0xBB0D but the model are on the stack at 0x9E41. */
    for(int outside=0;outside<2;outside++) for(int small=0;small<2;small++) for(uint16_t scale=5;scale<7;scale++) for(int cells=-900;cells<=900;cells+=30) for(int axis=0;axis<2;axis++) BOTH("D162",vgame) {
        const uint32_t ex=12000*32,ey=(32768-15000)*32, tx=(uint32_t)(12000+(axis?0:cells))*32,ty=(uint32_t)(15000+(axis?cells:0))*32;
        put(0xC0A6,outside?0x84:0); mem_write8(&m.cpu,phys(ds,0x294B),(uint8_t)small);
        const uint16_t X=outside?0xB2B4:0xBA3C,Y=outside?0xB77E:0xC056;
        put(X,(uint16_t)ex); put((uint16_t)(X+2),(uint16_t)(ex>>16)); put(Y,(uint16_t)ey); put((uint16_t)(Y+2),(uint16_t)(ey>>16));
        const uint16_t a[9]={(uint16_t)tx,(uint16_t)(tx>>16),(uint16_t)ty,(uint16_t)(ty>>16),500,0,0,0,scale};
        for(int i=8;i>=0;i--) { m.cpu.r[R_SP]-=2; put(m.cpu.r[R_SP],a[i]); }
        const uint16_t sp=m.cpu.r[R_SP]; m.cpu.ip=0x9E41;
        const int moved=recomp_override_step(&m)>0, drawn=(abs(cells)*32<<(scale-(small?2:3)))<0x7FFF;
        CHECK(moved==(on&&!drawn));
        if(moved) CHECK(m.cpu.ip==0x9E49&&m.cpu.r[R_SP]==sp+18); else CHECK(m.cpu.ip==0x9E41&&m.cpu.r[R_SP]==sp);
        same();
    }
}

int main(int argc,char **argv)
{
    if(argc!=2&&argc!=3) { fprintf(stderr,"usage: check_wave2 path/to/VGAME.EXE [one group]\n"); return 2; }
    m.mem=calloc(1,MEM_SIZE); saved=malloc(MEM_SIZE);
    if(!m.mem||!saved||!load(&vgame,argv[1])) return 2;
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    struct { const char *name; void (*test)(void); } T[]={{"keys",keys},{"autopilot",autopilot},{"rounds",rounds},{"flight",flight},{"displays",displays}};
    for(unsigned i=0;i<sizeof T/sizeof T[0];i++) { if(argc==3&&strcmp(argv[2],T[i].name)) continue; const int f=failures; const unsigned r=runs; T[i].test(); printf("%s: %u runs, %d failures\n",T[i].name,runs-r,failures-f); fflush(stdout); }
    recomp_shutdown(&m);
    printf("wave 2: %u staged runs, both engines; %d failures\n",runs,failures);
    return failures?1:0;
}
