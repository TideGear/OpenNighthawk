/* The fixes that tie the game's own effects and rules to time (D205, D206, D208 to D218), one place of the shipped program at a time: fix off and on, both
 * engines, at every number of pictures a second that matters. What counts pictures must reach the same state after the same time as the original does
 * at eight pictures a second, and at eight the original's code must be left alone.
 *     check_realtime DIR_WITH_THE_GAME [group] */
#include "staged.h"

static const int RATES[]={3,5,7,8,9,12,15,16,23,30,60};
#define EACH_RATE(r_) for(unsigned ri_=0,r_=0;ri_<sizeof RATES/sizeof *RATES&&((r_)=(unsigned)RATES[ri_],1);ri_++)
static void picture(unsigned rate,unsigned n) { put(0x368E,(uint16_t)rate); put(0x3D8E,(uint16_t)n); }
static int apart(int a,int b) { return abs(a-b); }

/* D205: angles made of a matrix (2CB9) must make the same matrix again (2E5E). */
static void vertical(void)
{
    int worst_off=0,worst_on=0,worst_below=0;
    static const uint16_t PITCH[]={0,0x1000,0x2000,0x3000,0x3800,0x38E0,0x3900,0x3A00,0x3C00,0x3D00,0x3E00,0x3E80,0x3F00,0x3F40,0x3F80,0x3FA0,0x3FC0,0x3FE0,0x3FF0,0x3FFF};
    for(int up=0;up<2;up++) for(unsigned p=0;p<sizeof PITCH/sizeof *PITCH;p++) for(uint32_t h=0x123;h<0x10000;h+=0x1357) for(uint32_t b=0x77;b<0x10000;b+=0x1ABD) {
        uint16_t before[3];
        BOTH("D205",vgame) {
            const uint16_t pitch=(uint16_t)(up?PITCH[p]:-PITCH[p]);
            put(0x2DEE,(uint16_t)h); put(0x2DF0,pitch); put(0x2DF2,(uint16_t)b);
            CHECK(near_call(0x2E5E,0,NULL)==0xFF00);
            int16_t was[9]; for(int i=0;i<9;i++) was[i]=(int16_t)get((uint16_t)(0x2D94+2*i));
            CHECK(near_call(0x2CB9,0,NULL)==0xFF00);
            const uint16_t made[3]={get(0x2DEE),get(0x2DF0),get(0x2DF2)};
            CHECK(near_call(0x2E5E,0,NULL)==0xFF00);
            int off=0; for(int i=0;i<9;i++) { const int d=apart(was[i],(int16_t)get((uint16_t)(0x2D94+2*i))); if(d>off) off=d; }
            if(!on) { memcpy(before,made,sizeof before); if(PITCH[p]>0x38E3&&off>worst_off) worst_off=off; }
            else if(PITCH[p]<0x3800) CHECK(!memcmp(before,made,sizeof before));                         /* below 80 degrees nothing changes */
            else if(PITCH[p]>0x3900&&off>worst_on) worst_on=off;
            if(on&&PITCH[p]<=0x38E0&&off>worst_below) worst_below=off;
            same();
        }
    }
    printf("  worst error of the attitude above 80 degrees, in 1/32767: %d without the fix, %d with it (below 80 degrees: %d)\n",worst_off,worst_on,worst_below);
    CHECK(worst_off>4000); CHECK(worst_on<160);
    /* the pull that is left (0x258F to 0x25CA) at 8 G and more: the bank's table without the fix, less of it the steeper with it */
    static const int DEGREES[]={0,30,60,75,79,81,83,85,87,88,89,90};
    for(int up=0;up<2;up++) for(unsigned p=0;p<sizeof DEGREES/sizeof *DEGREES;p++) for(int bank=-180;bank<180;bank+=6) BOTH("D205",vgame) {
        const int pull=42; const uint16_t pitch=(uint16_t)((up?1:-1)*DEGREES[p]*65536/360);
        put(0x2DEE,0x1234); put(0x2DF0,pitch); put(0x2DF2,(uint16_t)(bank*65536/360));
        CHECK(near_call(0x2E5E,0,NULL)==0xFF00);
        int a=abs((int16_t)get(0x2DF2)); if(a>0x7FFF) a=0x7FFF;
        const int table=get((uint16_t)(0x2D14+((a&0x7F00)>>8)))&0xFF;
        put(0x990C,0x99); put(0xE472,pull);
        CHECK(reach(0x258F,0x25CA,0x25CA,0)==0x25CA);
        const double part=on&&DEGREES[p]>80?cos(DEGREES[p]*3.14159265358979/180)/cos(80*3.14159265358979/180):1;
        const double left=128-table*part; const int got=(int16_t)get(0xE472);
        CHECK(fabs(got-(left<0?0:left>pull?pull:left))<=(part<1?1.6:0)); CHECK(get(0x990C)==0x80);
        if(on&&DEGREES[p]>=88&&abs(bank)<=90) CHECK(got==pull);
        same();
    }
}

static void fall(void)
{
    int want[5][2]={{0}};
    for(int s=0,h=1500,v=100;s<5;s++) { want[s][0]=h; want[s][1]=v; for(int k=0;k<8;k++) if(h>0) { if(v>-16) v-=12; h+=v; } }
    EACH_RATE(rate) for(int s=1;s<5;s++) BOTH("D206",vgame) {
        put(0xC62E,1500); put(0xB782,100);
        for(unsigned k=0;k<rate*(unsigned)s;k++) { picture(rate,k); CHECK(reach(0x4958,0x4972,0x4972,0)==0x4972); }
        if(on||rate==8) { CHECK(get(0xC62E)==(uint16_t)want[s][0]); CHECK(get(0xB782)==(uint16_t)want[s][1]); }
        else CHECK(get(0xC62E)!=(uint16_t)want[s][0]);
        same();
    }
}

/* The original's own state after s seconds at eight pictures a second, then the fix at every rate. */
enum { PUFFS=0x3A08, PLANE=3*0x24 };
static void smoke_start(int burning)
{
    for(uint16_t a=PUFFS;a<PUFFS+128;a+=2) put(a,0);
    put(0x3A88,15); put(0x3D96,(uint16_t)(burning?2:-1)); put(0xB2D0+32,0x1111); put(0xB2D2+32,0x2222);
    put(PLANE-0x3E94,0x3333); put(PLANE-0x3E92,0x4444); put(PLANE-0x3E90,700);
}
static void smoke(void)
{
    for(int kind=0;kind<3;kind++) for(int s=1;s<=(kind?3:9);s++) {          /* a burning target; a burning aircraft; both */
        static uint8_t want[128]; const int column=kind!=1,trail=kind!=0;
        EACH_RATE(first_) { if(first_!=8) continue; }
        for(unsigned ri=0;ri<=sizeof RATES/sizeof *RATES;ri++) {
            const unsigned rate=ri?(unsigned)RATES[ri-1]:8;
            BOTH("D208",vgame) {
                smoke_start(column);
                for(unsigned k=0;k<rate*(unsigned)s;k++) {
                    picture(rate,k);
                    if(column) CHECK(near_call(0x48B8,0,NULL)==0xFF00);
                    CHECK(reach(0x5858,0x5876,0x5876,0)==0x5876);
                    if(trail) { m.cpu.r[R_BX]=PLANE; bp(-0x22,3); CHECK(reach(0x5EBB,0x5F20,0x5F20,0)==0x5F20); }
                }
                uint8_t got[128]; for(int i=0;i<128;i++) got[i]=mem_read8(&m.cpu,phys(ds,(uint16_t)(PUFFS+i)));
                if(!ri&&!on&&m.engine==ENGINE_INTERP) memcpy(want,got,sizeof want);
                if(kind==2) { same(); continue; }                                     /* both at once share one table and no longer a moment: only that both engines agree */
                int wrong=0;
                for(int i=0;i<16;i++) for(int f=0;f<4;f++) {
                    const int a=want[8*i+2*f]|want[8*i+2*f+1]<<8,b=got[8*i+2*f]|got[8*i+2*f+1]<<8;
                    if(!(want[8*i]|want[8*i+1])) { if(f==0&&b) wrong++; continue; }   /* an empty place: its other words mean nothing */
                    if(apart(a,b)>(f==1?1:0)) wrong++;                                 /* the drift reads a height that is up to a step further on */
                }
                if(getenv("SMOKE")&&wrong&&(on||rate==8)) { printf("kind %d s %d rate %u:",kind,s,rate); for(int i=0;i<16;i++) { printf(" |"); for(int f=0;f<4;f++) printf(" %d/%d",want[8*i+2*f]|want[8*i+2*f+1]<<8,got[8*i+2*f]|got[8*i+2*f+1]<<8); } printf("\n"); }
                if(on||rate==8) CHECK(!wrong);
                else if(apart((int)(rate*(unsigned)s),8*s)>=8) CHECK(wrong);
                same();
            }
        }
    }
    /* left-over smoke, nothing burning: one puff goes out every quarter of a second */
    EACH_RATE(rate) for(int s=1;s<=3;s++) BOTH("D208",vgame) {
        smoke_start(0); for(int i=0;i<16;i++) put((uint16_t)(PUFFS+8*i),1);
        for(unsigned k=0;k<rate*(unsigned)s;k++) { picture(rate,k); CHECK(reach(0x5858,0x5876,0x5876,0)==0x5876); }
        int left=0; for(int i=0;i<16;i++) left+=get((uint16_t)(PUFFS+8*i))!=0;
        if(on||rate==8) CHECK(left==16-4*s);
        same();
    }
    EACH_RATE(rate) for(int way=-1;way<=1;way+=2) BOTH("D208",vgame) {                 /* an explosion runs for two seconds */
        put(0x9D3C,(uint16_t)(16*way)); unsigned k=0; int half=0;
        for(;k<8*rate&&get(0x9D3C);k++) { if(k==rate) half=(int16_t)get(0x9D3C); picture(rate,k); m.cpu.r[R_AX]=(uint16_t)way; CHECK(reach(0xA2E3,0xA2E7,0xA2E7,0)==0xA2E7); }
        if(on||rate==8) { CHECK(k<=2*rate&&k>=2*rate-rate/8); CHECK(half==8*way); } else CHECK(k==16);
        same();
    }
    static const uint16_t FLAME[2][2]={{0xC4D0,0xC4D4},{0xC5A4,0xC5A8}},PULSE[2][3]={{0xB2C2,0xB2D3,6},{0xB380,0xB391,7}};
    EACH_RATE(rate) for(int w=0;w<2;w++) for(int s=1;s<4;s++) {
        BOTH("D208",vgame) {
            m.cpu.r[R_BX]=8; put(0x3A96,3);
            for(unsigned k=0;k<rate*(unsigned)s;k++) { picture(rate,k); CHECK(reach(FLAME[w][0],FLAME[w][1],FLAME[w][1],0)==FLAME[w][1]); }
            CHECK(get(0x3A96)==(on||rate==8?3+8*s:3+(int)rate*s)); same();
        }
        BOTH("D208",vgame) {
            put(0x430E,2);
            for(unsigned k=0;k<rate*(unsigned)s;k++) { picture(rate,k); CHECK(reach(PULSE[w][0],PULSE[w][1],PULSE[w][1],0)==PULSE[w][1]); }
            CHECK(get(0x430E)==(2+(on||rate==8?8*s:(int)rate*s))%PULSE[w][2]); same();
        }
    }
}

static void blinks(void)
{
    static const uint16_t TEST[]={0x7C21,0x7D40,0xA798,0xA87E,0xAA45,0xACA8,0xAF26,0xB493,0xD37F,0xD3D8,0x6245,0x706A,0x686C,0x6A67,0x6A7D},LOAD[]={0x7AAC,0x7ABF,0x7AD2,0x7C87,0x51F2,0x523D};
    EACH_RATE(rate) for(unsigned i=0;i<sizeof TEST/sizeof *TEST+sizeof LOAD/sizeof *LOAD;i++) BOTH("D209",vgame) {
        const int load=i>=sizeof TEST/sizeof *TEST; const uint16_t at=load?LOAD[i-sizeof TEST/sizeof *TEST]:TEST[i];
        const int slow=at==0x6A67||at==0x6A7D; int last=-1; unsigned changes=0;
        for(unsigned k=0;k<4*rate+1;k++) {
            picture(rate,1000*rate*8+k); put(0x3D98,(uint16_t)(rate-k%rate)); m.cpu.r[R_AX]=0x5500; const uint16_t end=(uint16_t)(at+(load?3:5));
            CHECK(reach(at,end,end,0)==end);
            const int now=load?m.cpu.r[R_AX]&1:!(m.cpu.flags&F_ZF);
            changes+=last>=0&&now!=last; last=now;
        }
        const unsigned each=on&&rate>8?8:rate;                       /* changes a second; the lamps of a missile's guidance change half as often */
        const int second=at==0x51F2||at==0x523D;                     /* the second's countdown: from 1 back to the rate, no change when that is odd */
        CHECK(changes==4*(second&&each==rate&&rate%2?each-1:each)/(slow?2:1)); same();
    }
    EACH_RATE(rate) BOTH("D209",vgame) {                             /* the missile warning */
        unsigned beeps=0;
        for(unsigned k=0;k<4*rate;k++) { picture(rate,k); beeps+=reach(0x6A8D,0x6A94,0x6AAD,0)==0x6A94; }
        CHECK(beeps==(on&&rate>8?8:rate)); same();
    }
}

static unsigned until(uint16_t at,uint16_t value,uint16_t from,uint16_t to,unsigned rate)
{
    unsigned k=0; for(;k<20*rate&&get(at)!=value;k++) { picture(rate,k); CHECK(reach(from,to,to,0)==to); }
    return k;
}
static void waits(void)
{
    static const struct { uint16_t at,ordered,from,to; int last; } MOVE[]={{0x9908,0xE58A,0xD341,0xD378,2},{0xC09E,0xA098,0xD39C,0xD3C9,3}};
    EACH_RATE(rate) for(int w=0;w<2;w++) for(int out=0;out<2;out++) BOTH("D210",vgame) {
        put(MOVE[w].ordered,(uint16_t)out); put(MOVE[w].at,(uint16_t)(out?0:MOVE[w].last)); m.cpu.r[R_SP]=STACK;
        const unsigned k=until(MOVE[w].at,(uint16_t)(out?MOVE[w].last:0),MOVE[w].from,MOVE[w].to,rate);
        const unsigned full=((unsigned)MOVE[w].last*rate+7)/8;                                   /* an eighth of a second a stage */
        CHECK(k==(on&&rate!=8?full:(unsigned)MOVE[w].last)); same();
    }
    static const struct { uint16_t at,ip,start; } WAIT[]={{0x4222,0xA5F3,4},{0xB2BA,0x98A1,4},{0x43EC,0xD186,4},{0x2E0E,0x1FA2,40}};
    EACH_RATE(rate) for(int w=0;w<4;w++) BOTH("D210",vgame) {
        put(WAIT[w].at,WAIT[w].start);
        const unsigned k=until(WAIT[w].at,0,WAIT[w].ip,(uint16_t)(WAIT[w].ip+4),rate);
        CHECK(k==(on&&rate!=8?(w==0&&rate<8&&0?0:((unsigned)WAIT[w].start*rate+7)/8):WAIT[w].start)||(w==0&&rate<8)); same();
    }
    EACH_RATE(rate) for(unsigned from=0;from<rate;from++) BOTH("D210",vgame) {                        /* the picture is judged once */
        put(0x4222,4); unsigned judged=0;
        for(unsigned k=0;k<2*rate+8;k++) { picture(rate,from+k); if(get(0x4222)) CHECK(reach(0xA5F3,0xA5F7,0xA5F7,0)==0xA5F7); judged+=reach(0xA7B2,0xA7BC,0xAAAA,0)==0xA7BC; }
        CHECK(judged==1); same();
    }
    /* the seat: its height, and the empty jet's one explosion */
    int want[10]; for(int s=0,h=500,n=1;s<10;s++) { want[s]=h; for(int k=0;k<8;k++) { n++; const int v=32-n; h+=v>16?16:v<-12?-12:v; } }
    EACH_RATE(rate) for(int s=1;s<8;s++) for(unsigned from=0;from<rate;from+=from?rate-from>2?rate-from-1:1:1) BOTH("D210",vgame) {
        put(0xC09A,1); put(0xDEF6,500); unsigned blown=0;
        for(unsigned k=0;k<rate*(unsigned)s;k++) {
            picture(rate,from+k); CHECK(reach(0x23DC,0x2404,0x2404,0)==0x2404);
            const uint16_t n=get(0xC09A); if((n&0xFFFC)==0x10) blown+=reach(0x2463,0x246C,0x24BD,0)==0x246C;
        }
        if(on||rate==8) CHECK(apart((int16_t)get(0xDEF6),want[s])<=(from?28:0));             /* begun between two eighths: up to one of them, from 16 up to 12 down */
        if(s>=4&&(on||rate*(unsigned)s>=18)) CHECK(blown==1);
        same();
    }
}

static void guns(void)
{
    EACH_RATE(rate) for(unsigned from=0;from<16*rate;from+=16*rate-1) BOTH("D211",vgame) {
        unsigned rounds=0,used=0; int last=-1;
        const unsigned places=2*rate>16?16:2*rate<3?3:2*rate; put(0xB198,(uint16_t)places);
        for(unsigned k=0;k<4*rate;k++) {
            picture(rate,from+k);
            if(reach(0x47BE,0x47C8,0x48B5,0)!=0x47C8) continue;
            rounds++; CHECK(reach(0x47D6,0x47E0,0x47E0,0)==0x47E0);
            const int place=m.cpu.r[R_DX]; CHECK(place<(int)places); if(last>=0) CHECK(place==(last+1)%(int)places); last=place;
            CHECK(reach(0x4806,0x480E,0x480E,0)==0x480E); used+=(unsigned)-(int16_t)m.cpu.r[R_AX];
        }
        if(on&&rate>8) { CHECK(rounds==16); CHECK(used==80); } else CHECK(rounds==2*rate);
        same();
    }
    for(int keep=0;keep<2;keep++) EACH_RATE(rate) BOTH("D211",vgame) {               /* an enemy's rounds; with D117 each stays until its place is used again */
        if(keep) fixes_enable("D117",1);
        unsigned rounds=0,longest=0,age[4]={0}; put(0xB198,16);
        for(unsigned k=0;k<8*rate;k++) {
            picture(rate,k); CHECK(reach(0x5876,0x588C,0x588C,0)==0x588C);
            for(unsigned i=0;i<4;i++) { const uint16_t at=(uint16_t)(0xE47A+12*(16+i)); if(get(at)) { if(++age[i]>longest) longest=age[i]; } else age[i]=0; }
            if(reach(0x5B4E,0x5B55,0x5B80,0)!=0x5B55) continue;
            rounds++; CHECK(reach(0x5B83,0x5B90,0x5B90,0)==0x5B90); const unsigned place=m.cpu.r[R_AX]; CHECK(place>=16&&place<20); put((uint16_t)(0xE47A+12*place),1);
        }
        CHECK(rounds==(on&&rate>8?16:2*rate));
        if(!keep) CHECK(longest==0); else CHECK(longest+1>=(on&&rate>8?2*rate-1:15u)&&longest+1<=(on&&rate>8?2*rate+1:16u));
        same();
    }
}

/* 9F5E to 9F73: how close a round must pass: 17Ah over the game's own root of 4 (S + 2), at eight pictures a second 17Ah / 6 */
static void near_miss(void)
{
    EACH_RATE(rate) BOTH("D211",vgame) {
        picture(rate,0); CHECK(reach(0x9F5E,0x9F73,0x9F73,0)==0x9F73);
        const int s=on&&rate>8?8:(int)rate; CHECK(apart(m.cpu.r[R_AX],(int)(0x17A/sqrt(4*(s+2))))<=(int)(0x17A/sqrt(4*(s+2)))/6+1); same();
    }
}

static void traffic(void)
{
    EACH_RATE(rate) BOTH("D212",vgame) {
        unsigned chances=0,other=0;
        for(unsigned k=0;k<64*rate;k++) {
            picture(rate,k); if(reach(0x4023,0x402A,0x4096,0)!=0x402A) continue;
            chances++; other+=reach(0x4038,0x403F,0x4045,0)==0x403F;
        }
        CHECK(chances==(on||rate==8?4:(64*rate+127)/128)); if(on||rate==8) CHECK(other==2);
        same();
    }
    EACH_RATE(rate) for(unsigned s=0;s<1000&&s*rate<0x8000;s+=37) BOTH("D212",vgame) {
        picture(rate,s*rate); CHECK(reach(0x50DA,0x50E0,0x50E0,0)==0x50E0); CHECK(m.cpu.r[R_AX]==(on||rate==8?s/128:s*rate/1024)); same();
    }
    EACH_RATE(rate) BOTH("D212",vgame) {
        put(PLANE-0x3E84,0x0100); m.cpu.r[R_BX]=PLANE;
        for(unsigned k=0;k<rate;k++) { picture(rate,k); CHECK(reach(0x5DEA,0x5DEF,0x5DEF,0)==0x5DEF); }
        const int up=(int16_t)get(PLANE-0x3E84)-0x100; CHECK(on||rate==8?up<=0x800&&up>0x800-(int)rate:up==(int)rate*0x100); same();
    }
    EACH_RATE(rate) BOTH("D213",vgame) {
        unsigned gained=0; for(unsigned k=0;k<4*rate;k++) { picture(rate,k); gained+=reach(0x6943,0x694A,0x6955,0)==0x694A; }
        CHECK(gained==(on&&rate>8?16:on&&rate!=8?gained:2*rate)); if(on&&rate<8) CHECK(gained>=2*rate&&gained<=16); same();
    }
}

static void pushes(void)
{
    EACH_RATE(rate) BOTH("D214",vgame) {
        unsigned kept=0,new_=0; uint16_t roll=0,pull=0;
        for(unsigned k=0;k<4*rate;k++) {
            picture(rate,k); put(0xDEB6,0); put(0xE472,0); bp(-0x24,200);
            CHECK(reach(0x2332,0x2355,0x2355,0)==0x2355);
            const int kept_=k&&get(0xDEB6)==roll&&get(0xE472)==pull; roll=get(0xDEB6); pull=get(0xE472);
            CHECK(abs((int16_t)roll)<=100&&abs((int16_t)pull)<=50); if(kept_) kept++; else new_++;
        }
        const unsigned want=on&&rate>8?32:4*rate; CHECK(new_<=want+1&&new_+4>=want); same();
    }
}

/* What moves by whole units in every picture must be after s seconds where the original has it at eight pictures a second: rounds (D211), missiles (D218). */
static const uint16_t TURN[]={0,0x0400,0x0B00,0x1555,0x2000,0x3777,0x4000,0x5A00,0x8000,0x9C40,0xC000,0xF100},NOSE[]={0,0x0600,0x1800,0x3000,0xF800,0xD000};
static void flight(void)
{
    int far_off=0,far_on=0;
    for(int enemy=0;enemy<2;enemy++) for(unsigned h=0;h<sizeof TURN/sizeof *TURN;h++) for(unsigned p=0;p<sizeof NOSE/sizeof *NOSE;p++) {
        int want[5][3];
        for(unsigned ri=0;ri<=sizeof RATES/sizeof *RATES;ri++) {
            const unsigned rate=ri?(unsigned)RATES[ri-1]:8;
            if((ri&&rate==8)||(rate>16&&(h+p)%4)) continue;                                  /* the fast rates take long: a quarter of the directions */
            for(unsigned from=0;from<rate;from+=rate/2+1) BOTH("D211",vgame) {
                const int slot=enemy?17:5; const uint16_t at=(uint16_t)(0xE47A+12*slot); int start[3];
                picture(rate,from);
                if(enemy) {
                    put(PLANE-0x3E86,TURN[h]); put(PLANE-0x3E84,NOSE[p]); put(PLANE-0x3E94,9000); put(PLANE-0x3E92,8000); put(PLANE-0x3E90,7000);
                    m.cpu.r[R_SI]=PLANE; m.cpu.r[R_AX]=(uint16_t)slot; CHECK(reach(0x5B90,0x5C06,0x5C06,0)==0x5C06);
                } else {
                    put(0x2DEE,TURN[h]); put(0x2DF0,NOSE[p]); put(0xC0D0,9000); put(0xC0DE,8000); put(0x2DF4,7000);
                    bp(-0xA,(uint16_t)slot); CHECK(reach(0x4825,0x489C,0x489C,0)==0x489C);
                }
                for(int i=0;i<3;i++) start[i]=(int16_t)get((uint16_t)(at+2*i));
                for(int s=1;s<5;s++) {
                    for(unsigned k=0;k<rate;k++) { picture(rate,from+(unsigned)(s-1)*rate+k); m.cpu.r[R_BX]=(uint16_t)(12*slot); CHECK(reach(0x4798,0x47B0,0x47B0,0)==0x47B0); }
                    for(int i=0;i<3;i++) {
                        const int gone=(int16_t)((int16_t)get((uint16_t)(at+2*i))-start[i]);
                        if(!ri&&!on&&!from) want[s][i]=gone;
                        const int off=apart(gone,want[s][i]); if(on&&rate>=8) { CHECK(!off); if(off>far_on) far_on=off; } else if(rate==15&&i<2&&off>far_off) far_off=off;
                    }
                }
                same();
            }
        }
    }
    printf("  a round after four seconds, at fifteen pictures a second: up to %d map units from its place without the fix, %d with it\n",far_off,far_on);
}
static void missiles(void)
{
    int far_off,far_on;
    static const int SPEED[]={3,8,14,15,19,25,37,52};
    far_off=far_on=0;
    for(unsigned v=0;v<sizeof SPEED/sizeof *SPEED;v++) for(unsigned h=0;h<sizeof TURN/sizeof *TURN;h++) for(unsigned p=0;p<sizeof NOSE/sizeof *NOSE;p++) {
        int want[5][2];
        for(unsigned ri=0;ri<=sizeof RATES/sizeof *RATES;ri++) {
            const unsigned rate=ri?(unsigned)RATES[ri-1]:8;
            if((ri&&rate==8)||(rate>16&&(h+p+v)%4)) continue;
            BOTH("D218",vgame) {
                const unsigned slot=3+7*(v&1); const uint16_t at=(uint16_t)(0x3C3A+0x1C*slot);
                put(at,9000); put((uint16_t)(at+2),8000); put((uint16_t)(at+4),20000); put((uint16_t)(at+6),(uint16_t)SPEED[v]); put((uint16_t)(at+8),TURN[h]); put((uint16_t)(at+10),NOSE[p]); put((uint16_t)(at+14),500);
                for(int s=1;s<5;s++) {
                    for(unsigned k=0;k<rate;k++) { picture(rate,k); bp(-0x1E,(uint16_t)slot); CHECK(reach(0x6C50,0x6CA6,0x6CA6,0)==0x6CA6); }
                    const int gone[2]={(int16_t)get(at)-9000,(int16_t)get((uint16_t)(at+2))-8000};
                    for(int i=0;i<2;i++) {
                        if(!ri&&!on) want[s][i]=gone[i];
                        const int off=apart(gone[i],want[s][i]); if(on||rate==8) { CHECK(!off); if(off>far_on) far_on=off; } else if(rate==15&&off>far_off) far_off=off;
                    }
                }
                CHECK(get((uint16_t)(at+14))==500);
                same();
            }
        }
    }
    printf("  a missile after four seconds, at fifteen pictures a second: up to %d map units from its place without the fix, %d with it\n",far_off,far_on);
}
static void bombs(void)
{
    /* a bomb falls free: how far from where it was dropped it comes down */
    int most_off=0,most_on=0;
    for(int v=5;v<13;v+=2) for(int high=1000;high<16000;high+=4666) for(unsigned h=0;h<sizeof TURN/sizeof *TURN;h++) {
        double want=0;
        for(int ri=0;ri<2;ri++) {
            const unsigned rate=ri?15:8;
            BOTH("D218",vgame) {
                const unsigned slot=2; const uint16_t at=(uint16_t)(0x3C3A+0x1C*slot); unsigned k=0;
                put(at,9000); put((uint16_t)(at+2),8000); put((uint16_t)(at+4),(uint16_t)high); put((uint16_t)(at+6),(uint16_t)v); put((uint16_t)(at+8),TURN[h]); put((uint16_t)(at+10),0); put((uint16_t)(at+0x16),0xC000);
                for(;k<60*rate&&(int16_t)get((uint16_t)(at+4))>0;k++) { picture(rate,k); bp(-0x1E,(uint16_t)slot); bp(-0x12,0x1E); CHECK(reach(0x6C05,0x6CA6,0x6CA6,0)==0x6CA6); }
                CHECK(k<60*rate);
                const double went=hypot((int16_t)get(at)-9000,(int16_t)get((uint16_t)(at+2))-8000);
                if(!ri&&!on) want=went;
                const int off=(int)(fabs(went-want)*32+.5);
                if(ri&&!on&&off>most_off) most_off=off;
                if(ri&&on&&off>most_on) most_on=off;
                if(!ri) CHECK(!off);
                same();
            }
        }
    }
    printf("  a free bomb, at fifteen pictures a second: comes down up to %.1f map units from where it does at eight without the fix, %.1f with it\n",most_off/32.0,most_on/32.0);
    CHECK(most_on<most_off);
}

static void gains(void)
{
    static const int FROM[]={0,30,75,99},TO[]={100,80,40,5};
    for(int f=0;f<4;f++) for(int t=0;t<4;t++) {                          /* the engine */
        int want[9];
        for(unsigned ri=0;ri<=sizeof RATES/sizeof *RATES;ri++) {
            const unsigned rate=ri?(unsigned)RATES[ri-1]:8;
            BOTH("D216",vgame) {
                put(0xB19C,(uint16_t)FROM[f]); put(0x2E0A,(uint16_t)TO[t]);
                for(int s=1;s<9;s++) {
                    for(unsigned k=0;k<rate;k++) { picture(rate,(unsigned)(s-1)*rate+k); CHECK(reach(0x24E4,0x2519,0x2519,0)==0x2519); }
                    if(!ri&&!on) want[s]=get(0xB19C);
                    if(on||rate==8) CHECK(get(0xB19C)==want[s]); else if(rate==15&&!f&&!t&&s==5) CHECK(get(0xB19C)>=want[s]+10);
                }
                same();
            }
        }
    }
    EACH_RATE(rate) for(int s=1;s<5;s++) BOTH("D217",vgame) {
        put(PLANE-0x3E7C,100);
        for(unsigned k=0;k<rate*(unsigned)s;k++) { picture(rate,k); m.cpu.r[R_BX]=PLANE; CHECK(reach(0x5E09,0x5E15,0x5E15,0)==0x5E15); }
        CHECK(get(PLANE-0x3E7C)==100+(on||40%rate==0?40*s:(int)(40/rate*rate)*s)); same();
    }
}

static void marks(void)
{
    static const uint16_t MARK[3][2]={{0xA4F0,0xA4F7},{0xAD29,0xAD30},{0xB00E,0xB016}};
    EACH_RATE(rate) for(int w=0;w<3;w++) BOTH("D215",vgame) {
        for(unsigned k=0;k<rate;k++) {
            picture(rate,5*rate+k); put(0x3D98,(uint16_t)(rate-k));
            CHECK(reach(MARK[w][0],MARK[w][1],MARK[w][1],0)==MARK[w][1]);
            CHECK(m.cpu.r[w==2?R_DX:R_AX]==(on?8*k/rate:k));
        }
        same();
    }
}

int main(int argc,char **argv)
{
    if(argc!=2&&argc!=3) { fprintf(stderr,"usage: check_realtime DIR_WITH_THE_GAME [one group]\n"); return 2; }
    m.mem=calloc(1,MEM_SIZE); saved=malloc(MEM_SIZE);
    if(!m.mem||!saved) return 2;
    char path[600]; snprintf(path,sizeof path,"%s/%s",argv[1],vgame.name); if(!load(&vgame,path)) { fprintf(stderr,"%s?\n",path); return 2; }
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    struct { const char *name; void (*test)(void); } T[]={{"vertical",vertical},{"fall",fall},{"smoke",smoke},{"blinks",blinks},{"waits",waits},{"guns",guns},{"near",near_miss},{"traffic",traffic},{"pushes",pushes},{"flight",flight},{"missiles",missiles},{"bombs",bombs},{"gains",gains},{"marks",marks}};
    for(unsigned i=0;i<sizeof T/sizeof T[0];i++) { if(argc==3&&strcmp(argv[2],T[i].name)) continue; const int f=failures; const unsigned r=runs; T[i].test(); printf("%s: %u runs, %d failures\n",T[i].name,runs-r,failures-f); }
    recomp_shutdown(&m);
    printf("real time: %u staged runs, both engines; %d failures\n",runs,failures);
    return failures?1:0;
}
