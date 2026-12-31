/* Staged checks of terrain masking (docs/terrain-masking.md): check_terrain DIR_WITH_THE_GAME [one group [one theatre, 0 to 8]] (generated build).
 * The maps of all nine theatres are put in the game's memory as its own loader puts them. Then every place that asks for a line
 * of sight runs with a mountain in between and without one, switched off and on, in both engines; many of the lines go one foot
 * under and one foot over a ridge. Off, each place must do what the original does. */
#include "staged.h"
#include "sight.h"

static uint32_t seed=1;
static uint32_t rnd(void) { seed^=seed<<13; seed^=seed>>17; seed^=seed<<5; return seed; }
static int within(int lo,int hi) { return lo+(int)(rnd()%(uint32_t)(hi-lo+1)); }
static void put8(uint16_t at,uint8_t v) { mem_write8(&m.cpu,phys(ds,at),v); }
static uint8_t get8(uint16_t at) { return mem_read8(&m.cpu,phys(ds,at)); }

static const char *const THEATRES[]={"CE","CU","KO","KU","LB","ME","NC","PG","VN"};
typedef struct { uint8_t *data; size_t n; } blob;
static blob maps[9],lists[9],models[9];
static blob slurp(const char *dir,const char *stem,const char *ext)
{
    char path[600]; snprintf(path,sizeof path,"%s/%s.%s",dir,stem,ext);
    blob b={NULL,0}; FILE *f=fopen(path,"rb"); if(!f) { fprintf(stderr,"%s?\n",path); exit(2); }
    fseek(f,0,SEEK_END); b.n=(size_t)ftell(f); rewind(f); b.data=malloc(b.n); if(!b.data||fread(b.data,1,b.n,f)!=b.n) exit(2);
    fclose(f); return b;
}
static uint16_t word(const uint8_t *p) { return (uint16_t)(p[0]|p[1]<<8); }

/* The theatre in memory: the level 4 map with its border at B03C, level 3 at 9F98, the tables behind them, the object lists
 * (here from 5000h, a stretch none of these routines uses) and the models in segment 5000h as library 1. */
static int now_map=-1;
static uint8_t *ready[9]; static uint16_t ready_end[9];
static void theatre(int t)
{
    const uint32_t base=phys(ds,0);
    if(ready[t]) {                     /* the same bytes as below, prepared once: this runs some hundred thousand times */
        static const uint16_t part[][2]={{0xB03C,64},{0x9F98,256},{0x9D40,512},{0x9B38,512},{0x061E,2*160},{0xE330,2*160},{0xB78C,2},{0x0510,256},{0x0960,128}};
        for(unsigned i=0;i<sizeof part/sizeof part[0];i++) memcpy(m.mem+base+part[i][0],ready[t]+part[i][0],part[i][1]);
        memcpy(m.mem+base+0x5000,ready[t]+0x5000,ready_end[t]-0x5000u); memcpy(m.mem+0x50000,models[t].data,models[t].n); now_map=t; return;
    }
    const uint8_t *g=maps[t].data+2,*l=lists[t].data;
    for(int i=0;i<64;i++) put8((uint16_t)(0xB03C+i),0);
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) put8((uint16_t)(0xB03C+(x+2)+8*(y+2)),g[x+4*y]);
    for(int i=0;i<256;i++) put8((uint16_t)(0x9F98+i),g[16+i]);
    for(int i=0;i<512;i++) { put8((uint16_t)(0x9D40+i),g[272+i]); put8((uint16_t)(0x9B38+i),g[784+i]); }
    size_t at=12; const uint8_t *points=l+12; for(int r=0;r<5;r++) points+=2*word(l+2+2*r);
    uint16_t to=0x5000;
    for(int r=0;r<5;r++) for(int i=0;i<word(l+2+2*r);i++,at+=2) {
        const int n=word(l+at); put((uint16_t)(0x061E +2*(32*r+i)),(uint16_t)n); put((uint16_t)(0xE330+2*(32*r+i)),to);
        for(int k=0;k<n;k++,points+=8) for(int b=0;b<7;b++) put8(to++,points[b]);
    }
    CHECK(to<0x9000&&(size_t)(points-l)==lists[t].n);
    const uint8_t *b=models[t].data; const int n=word(b);
    memcpy(m.mem+0x50000,b,models[t].n);
    put(0xB78C,0x5000);
    for(int i=0;i<n;i++) { put((uint16_t)(0x0510+2*i),(uint16_t)(0x100|i)); put8((uint16_t)(0x0960+i),b[2+2*(n+1)+i]); }
    now_map=t; ready[t]=malloc(65536); ready_end[t]=to; if(!ready[t]) exit(2);
    memcpy(ready[t],m.mem+base,65536);
}

/* A line for a case: from a place on the ground or in the air to the jet, blocked or free. Words east and south, feet. */
typedef struct { int map; uint16_t x,y; int16_t z; uint16_t jx,jy; int16_t jz; int hidden; } line;
static sight_point fine(uint16_t x,uint16_t y,int16_t z) { const sight_point p={(int32_t)x*32,(0x8000-(int32_t)y)*32,z+24}; return p; }
static int blocked(const line *l) { const sight_point a=fine(l->x,l->y,l->z),b=fine(l->jx,l->jy,l->jz); return sight_blocked(&m,ds,&a,&b); }
enum { LINES=48 };
static line L[9][LINES]; static int nl[9];
/* For each map: hidden and free ones, a third at the exact height where a ridge starts to hide, up to `km` long. */
static void make_lines(void)
{
    now_id="setup"; now_on=0;
    unsigned edge=0;
    for(int t=0;t<9;t++) {
        prepare(&vgame,ENGINE_INTERP); theatre(t);
        CHECK(sight_mountains(&m,ds)>30);
        for(int tries=0;nl[t]<LINES&&tries<4000000;tries++) {
            const int want=nl[t]%3, km=nl[t]%2?7:nl[t]%4?60:300;           /* want 0 hidden, 1 free, 2 at a ridge */
            line l={t,(uint16_t)within(64,0x7FFF-64),(uint16_t)within(64,0x7FFF-64),(int16_t)(rnd()%3?0:within(200,9000)),0,0,(int16_t)within(150,want==2?1500:3000),0};
            const int dx=within(-64*km,64*km),dy=within(-64*km,64*km);
            if(l.x+dx<64||l.x+dx>0x7FBF||l.y+dy<64||l.y+dy>0x7FBF||abs(dx)+abs(dy)<64) continue;
            l.jx=(uint16_t)(l.x+dx); l.jy=(uint16_t)(l.y+dy); l.hidden=blocked(&l);
            if(l.hidden!=(want!=1)) continue;
            if(want==2) {
                int low=l.jz,high=30000; line h=l; h.jz=(int16_t)high; if(blocked(&h)) continue;
                while(high-low>1) { h.jz=(int16_t)((low+high)/2); if(blocked(&h)) low=h.jz; else high=h.jz; }
                l.jz=(int16_t)low; if(high>22000) continue;
                if(nl[t]+1<LINES) { L[t][nl[t]++]=l; }
                l.jz=(int16_t)high; l.hidden=0; edge++;
            }
            L[t][nl[t]++]=l;
        }
        CHECK(nl[t]==LINES);
    }
    printf("%u ridges, one foot under and over\n",edge);
}
static void jet_at(uint16_t x,uint16_t y,int16_t z)
{
    const uint32_t fx=(uint32_t)x*32,fy=(uint32_t)(0x8000-y)*32;
    put(0xC0D0,x); put(0xC0DE,y); put(0x2DF4,(uint16_t)z); put(0xBA3C,(uint16_t)fx); put(0xBA3E,(uint16_t)(fx>>16)); put(0xC056,(uint16_t)fy); put(0xC058,(uint16_t)(fy>>16));
}
static int one_theatre=-1;                    /* one theatre, so that the slow groups can run side by side */
#define EACH(l_) for(int t_=0;t_<9;t_++) if(one_theatre<0||one_theatre==t_) for(int i_=0;i_<nl[t_];i_++) for(const line *l_=&L[t_][i_];l_;l_=NULL)
#define CASE(l_) BOTH("TERRAIN",vgame) for(int once_=(theatre((l_)->map),1);once_;once_=0)
static int distance(int x1,int y1,int x2,int y2) { const int x=abs((int16_t)(x1-x2)),y=abs((int16_t)(y1-y2)); return x>y?x+y/2:y+x/2; }
static void swap_ends(line *b,const line *l) { *b=*l; b->x=l->jx; b->y=l->jy; b->z=l->jz; b->jx=l->x; b->jy=l->y; b->jz=l->z; }

/* The signal routine from its entry: a pulse radar of 900 km's reach over ground of strength 12, as it scores the original. */
static void radars(void)
{
    unsigned lost=0,kept=0;
    EACH(l) for(int emv=0;emv<=130;emv+=130) {
        int16_t plain=0;
        CASE(l) {
            put(0x3686,1); jet_at(l->jx,l->jy,l->jz); put(0x2DEE,0x4000); put(0x9924,0x100); put(0x9926,0x8000); put(0x3D8A,(uint16_t)emv); put(0x2EBA+14*22,900);
            for(int k=0;k<256;k++) put8((uint16_t)(0xB1A0+k),12);
            const uint16_t a[6]={l->x,l->y,(uint16_t)l->z,22,0xD600,0xD602};
            CHECK(near_call(0x5582,6,a)==0xFF00);
            const int16_t signal=(int16_t)m.cpu.r[R_AX];
            if(!on) plain=signal;
            const int lose=on&&l->hidden&&(plain>0||emv>100);
            CHECK(lose?signal==-0x8000:signal==plain);
            CHECK(signal+emv<=100||!(on&&l->hidden));
            CHECK(get(0xD602)==(uint16_t)(distance(l->x,l->y,l->jx,l->jy)>>6)); same();
            if(on&&m.engine==ENGINE_INTERP) { if(lose) lost++; else if(plain>0) kept++; }
        }
    }
    printf("radars: %u hidden, %u seen\n",lost,kept); CHECK(one_theatre>=0?lost>5&&kept>5:lost>100&&kept>100);
}
/* A radar site's whole turn (0x528D): hidden, the site stays as it was: no alarm, no track, and what it had counts down. */
static void eyes(void)
{
    for(int d170=0;d170<2;d170++) EACH(l) for(int emv=90;emv<=130;emv+=40) for(int radar=0;radar<3;radar++) BOTH("TERRAIN",vgame) for(int once_=(theatre(l->map),1);once_;once_=0) {
        static const uint16_t radars_[]={0,0xFFFF,5}; const uint16_t slot=(uint16_t)(1+i_%11);
        fixes_enable("D170",d170);
        jet_at(l->jx,l->jy,l->jz); put(0x3D8A,(uint16_t)emv); put(0x368A,0); bp(4,slot); bp(-0x14,radars_[radar]); bp(-0x1C,radar==2?20:0); bp(-0x10,0x7FFF);
        put((uint16_t)(0xC16C+36*slot),l->x); put((uint16_t)(0xC16E +36*slot),l->y); put((uint16_t)(0xC170+36*slot),(uint16_t)l->z);
        const int near_=distance(l->x,l->y,l->jx,l->jy)>>6<8, sum=emv+(radar==2?20:0)>100;
        const int plain=sum&&(radar==2||!d170||near_), sees=plain&&!(on&&radar<2&&l->hidden);
        CHECK(reach(0x6504,0x6513,0x66CD,0)==(sees?0x6513:0x66CD)); same();
    }
}
/* The troops' own routine from its entry; where it puts the missile decides. */
static void troops(void)
{
    unsigned fired[2]={0},stopped=0;
    EACH(l) for(uint16_t level=0;level<4;level+=3) for(uint32_t dice=1;dice<9;dice++) {
        int was=0;
        CASE(l) {
            enum { SLOT=0x3C3A+28*2 };
            jet_at(l->jx,l->jy,l->jz); put(0x9912,32); put(0x98A4,0); put(SLOT+14,0); put(0x3D90,0); put(0x3686,level);   /* by day, a free slot */
             put(0x368E,15); put(0xB2B2,3750); put(0x929E,(uint16_t)(dice*12345)); put(0x92A0,(uint16_t)(dice*777));
            put8((uint16_t)(0xB1A0+16*(l->jy>>11)+(l->jx>>11)),0x1F); put(0x3688,1); put(0xE56C,0);
            CHECK(near_call(0x5737,0,NULL)==0xFF00);
            const int out=get(SLOT+14)!=0; line from={l->map,get(SLOT),get(SLOT+2),0,l->jx,l->jy,l->jz,0};
            if(!on) was=out;
            const int hides=was&&blocked(&from);
            CHECK(out==(was&&!(on&&hides))); CHECK((get(0x3D90)==3750)==out); same();
            if(m.engine==ENGINE_INTERP) { fired[on]+=out; stopped+=on&&hides; }
        }
    }
    printf("troops: %u launches, %u of them stopped by a mountain\n",fired[0],stopped); CHECK(fired[0]==fired[1]+stopped&&fired[0]>50&&(one_theatre>=0||stopped>20));
}
/* What a missile's own seeker sees, for every enemy type; 0x7139 with no flare or chaff out. */
static void seekers(void)
{
    unsigned lost=0;
    EACH(l) for(uint16_t type=1;type<40;type++) for(int decoy=0;decoy<2;decoy++) for(int sees=0;sees<2;sees++) {
        if((type>=22&&type<=30)||(i_+type)%4) continue;
        CASE(l) {
            const uint16_t slot=(uint16_t)(i_%8), kind=get((uint16_t)(0x33A0+18*type)), range=(uint16_t)distance(l->x,l->y,l->jx,l->jy), at=(uint16_t)(28*slot);
            jet_at(l->jx,l->jy,l->jz); put(0x39E0,(uint16_t)(decoy?40:0));
            put((uint16_t)(0x3C3A+at),l->x); put((uint16_t)(0x3C3C+at),l->y); put((uint16_t)(0x3C3E +at),(uint16_t)l->z); put((uint16_t)(0x3C42+at),0x5678);
            bp(-0x12,type); bp(-0x1E,slot); bp(-0x10,range); bp(-6,(uint16_t)sees); bp(-8,0x1234); bp(-0x24,kind);
            CHECK(reach(0x7139,0x71C8,0x71C8,0)==0x71C8);
            const int own=(int16_t)kind<=0||type==21||range<=0x200, lose=on&&l->hidden&&sees&&!decoy&&own;
            CHECK(bpv(-6)==(sees&&!lose)&&bpv(-8)==(lose?0x5678:0x1234)); same();
            if(m.engine==ENGINE_INTERP) lost+=lose;
        }
    }
    printf("seekers: %u lost behind a mountain\n",lost); CHECK(lost>(one_theatre>=0?5u:100u));
}
/* The player's side: missiles at aircraft, the laser bomb's way down, the three locks and the photograph. */
static void own_side(void)
{
    EACH(l) for(int sees=0;sees<2;sees++) CASE(l) {
        const uint16_t slot=9,air=(uint16_t)(1+i_%11);
        put(0x3C3A+28*slot,l->x); put(0x3C3C+28*slot,l->y); put(0x3C3E +28*slot,(uint16_t)l->z);
        put((uint16_t)(0xC16C+36*air),l->jx); put((uint16_t)(0xC16E +36*air),l->jy); put((uint16_t)(0xC170+36*air),(uint16_t)l->jz);
        bp(-0x1E,slot); bp(-0x22,air); bp(-4,(uint16_t)sees); bp(-0x10,900); put(0x9524,100);
        const int keeps=sees&&!(on&&l->hidden);
        CHECK(reach(0x68F7,keeps?0x68FD:0x6923,0,0)==(keeps?0x68FD:0x6923)); same();
    }
    /* Ground targets are on the ground: turn the line round, the jet at its higher end. */
    EACH(l) {
        line b; swap_ends(&b,l); if(l->z) continue;                                                  /* from the jet (l->jx) to a site at l->x, height 0 */
        for(uint16_t type=0x18;type<=0x1E;type++) CASE(l) {
            const uint16_t site=(uint16_t)(3+i_%40);
            jet_at(l->jx,l->jy,l->jz); put(0x3D94,site); put((uint16_t)(0xB2D0+16*site),l->x); put((uint16_t)(0xB2D2+16*site),l->y);
            bp(-0x12,type); bp(-0x1E,9); bp(-0x24,5);
            put(0x3C3A+28*9,(uint16_t)(l->x+40)); put(0x3C3C+28*9,l->y); put(0x3C42+28*9,0xC000); bp(-6,0);     /* the bomb close by, on its way there */
            CHECK(reach(0x69E5,0x6A32,0x6A32,0)==0x6A32); CHECK(bpv(-6)==(type==0x1C&&!(on&&l->hidden))); same();
        }
        CASE(l) {
            const uint16_t site=(uint16_t)(3+i_%40);
            jet_at(l->jx,l->jy,l->jz); put(0x3D94,site); put((uint16_t)(0xB2D0+16*site),l->x); put((uint16_t)(0xB2D2+16*site),l->y);
            bp(-8,0); bp(-0x0C,0); bp(-4,0x77); bp(-0x20,0x1B); bp(-0x36,1); put(0xDEBE,0xFF00); m.cpu.r[R_AX]=100;
            const int locks=!(on&&l->hidden);
            CHECK(reach(0xA3F1,0xA457,0xA457,0)==0xA457); CHECK(get(0xE588)==locks&&bpv(-8)==locks&&bpv(-0x0C)==locks); same();
        }
        CASE(l) {
            const uint16_t site=(uint16_t)(3+i_%40);
            jet_at(l->jx,l->jy,l->jz); put(0x3D94,site); put((uint16_t)(0xB2D0+16*site),l->x); put((uint16_t)(0xB2D2+16*site),l->y);
            bp(-8,0); bp(-0x0C,0); bp(-4,0x77); bp(-0x20,0x1B); put(0xDEBE,0xFF00);
            const int locks=!(on&&l->hidden);
            CHECK(reach(0xA42A,0xA457,0xA457,0)==0xA457); CHECK(get(0xE588)==locks&&bpv(-8)==locks&&(locks||bpv(-4)==0x77)); same();
        }
        CASE(l) {
            const uint16_t site=(uint16_t)(3+i_%40);
            jet_at(l->jx,l->jy,l->jz); bp(-0x34,site); put((uint16_t)(0xB2D0+16*site),l->x); put((uint16_t)(0xB2D2+16*site),l->y); bp(-0x24,1); put(0xB2B8,0);
            CHECK(reach(0xA6B3,0xA6BE,0xA6BE,0)==0xA6BE); CHECK(get(0xB2B8)==(on&&l->hidden?0:2)&&bpv(-0x24)==2); same();
        }
    }
    EACH(l) CASE(l) {
        const uint16_t air=(uint16_t)(1+i_%11);
        jet_at(l->x,l->y,l->z); put(0x3D92,(uint16_t)(air|(i_%2?0x80:0)));
        put((uint16_t)(0xC16C+36*air),l->jx); put((uint16_t)(0xC16E +36*air),l->jy); put((uint16_t)(0xC170+36*air),(uint16_t)l->jz);
        bp(-8,0); bp(-0x0C,0); bp(-0x20,0x17); m.cpu.r[R_CX]=5; m.cpu.r[R_BX]=0x17*18;
        const int locks=!(on&&l->hidden);
        CHECK(reach(0xAB4D,0xAB67,0xAB67,0)==0xAB67); CHECK(get(0xE588)==locks&&bpv(-8)==locks); same();
    }
}
/* The camera's picture. Hidden, the display's own background and two words take its place. Everything else the picture's routine
 * leaves behind has to be what it leaves without the option: the direction in [DF00] turns the camera, and with it the search for
 * the next target; the zoom keys use [4390]. A free line goes on to the original's drawing. */
static void camera(void)
{
    static const struct { uint16_t from,to; int air,mode; } P[]={{0xA756,0xA77E,0,3},{0xA89B,0xA8C0,0,1},{0xABB3,0xABE6,1,1}};
    static const uint16_t KEEP[]={0xDF00,0x953A,0x953C,0x953E,0x9538,0xC5A2,0x4390,0xB792,0xB794,0xB796,0xB798,0xB834,0xB836,0xE580,0x436A};
    enum { NKEEP=sizeof KEEP/sizeof *KEEP };
    unsigned hid=0,seen=0,turned=0;
    EACH(l) for(int p=0;p<3;p++) {
        if((!P[p].air&&l->z)||(i_+p)%3) continue;
        uint16_t keep[NKEEP]={0};
        for(int on=0;on<2;on++) {
            for(int e=ENGINE_INTERP;e<=ENGINE_RECOMP;e++) {
                now_id="TERRAIN"; now_on=on; fixes_enable("all",0); fixes_enable("TERRAIN",on); prepare(&vgame,e); theatre(l->map);
                jet_at(P[p].air?l->x:l->jx,P[p].air?l->y:l->jy,P[p].air?l->z:l->jz); bp(-0x34,5);
                put(0xB2D0+16*5,l->x); put(0xB2D2+16*5,l->y); put(0xC16C+36*5,l->jx); put(0xC16E +36*5,l->jy); put(0xC170+36*5,(uint16_t)l->jz);
                for(uint16_t at=0x010B;at<0x0260;at+=5) put8(at,0xCB);        /* the graphics driver's entries: each returns at once */
                put(0x43E0,(uint16_t)(i_%2)); put8(0x294B,3); put(0xDF00,0x1234); put(0x3D94,5); m.cpu.r[R_AX]=5;
                if(!on||!l->hidden) {                                                   /* to where the drawing starts, 46 words deeper */
                    CHECK(reach(P[p].from,0xC0A5,0xC0A5,-46)==0xC0A5); CHECK(get(0x9D38)==1&&get8(0x294B)==0);
                    if(on) { CHECK(recomp_override_step(&m)<=0&&m.cpu.ip==0xC0A5&&get(0x9D38)==1); seen++; }
                    for(int k=0;k<NKEEP;k++) { if(on||e==ENGINE_RECOMP) CHECK(get(KEEP[k])==keep[k]); else keep[k]=get(KEEP[k]); }
                    if(!on&&e==ENGINE_INTERP&&P[p].mode==1&&((keep[0]-0x1234)&0xC000)) turned++;
                    continue;
                }
                CHECK(reach(P[p].from,P[p].to,P[p].to,0)==P[p].to); hid++;
                CHECK(get(0x9D38)==1&&get(0xE580)==P[p].mode&&m.cpu.r[R_BP]==FRAME&&m.cpu.r[R_DI]==0x4321);
                for(int k=0;k<NKEEP;k++) CHECK(get(KEEP[k])==keep[k]);
                CHECK(get(0x7D80)==0x7D90&&!get(0x438E)&&!get8(0x4368)&&get8(0x294B)==3);              /* as the drawing's end leaves them */
                if(P[p].air) CHECK(m.cpu.r[R_SI]==36*5);
                for(int k=0;k<14;k++) CHECK(get8((uint16_t)(0x98A6+k))==(uint8_t)"TARGET HIDDEN"[k]);  /* the text routine makes capitals of it */
                same();
            }
        }
    }
    printf("camera: %u hidden, %u seen, %u with another direction than before\n",hid,seen,turned); CHECK(one_theatre>=0||(hid>100&&seen>100&&turned>100));
}
/* The maps' edges, and lines that begin or end inside a mountain, never fail and never blind the one who stands there. */
static void edges(void)
{
    now_id="edges";
    for(int t=0;t<9;t++) {
        prepare(&vgame,ENGINE_INTERP); theatre(t);
        unsigned n=0;
        for(int i=0;i<4000;i++) {
            const sight_point a={within(-0x40000,0x140000),within(-0x40000,0x140000),within(-24,30000)},b={within(-0x40000,0x140000),within(-0x40000,0x140000),within(-24,30000)};
            const int r=sight_blocked(&m,ds,&a,&b); n+=r; CHECK(r==sight_blocked(&m,ds,&b,&a));
            CHECK(!sight_blocked(&m,ds,&a,&a));
            const sight_point up={a.x,a.y,60000}; CHECK(!sight_blocked(&m,ds,&up,&b)||b.z<13000);
        }
        CHECK(n>0); runs+=4000;
    }
    /* another theatre in the same memory is noticed */
    prepare(&vgame,ENGINE_INTERP); theatre(0); const int first=sight_mountains(&m,ds); theatre(4); const int second=sight_mountains(&m,ds);
    CHECK(first!=second); theatre(0); CHECK(sight_mountains(&m,ds)==first);
}

/* `check_terrain DIR lines` prints random lines and their answers, for a comparison with another implementation: map, both ends, blocked. */
static int print_lines(void)
{
    for(int t=0;t<9;t++) {
        prepare(&vgame,ENGINE_INTERP); theatre(t); printf("# %s %d\n",THEATRES[t],sight_mountains(&m,ds));
        for(int i=0;i<20000;i++) {
            const int near_=i%2; sight_point a={within(0,0xFFFFF),within(0,0xFFFFF),within(0,3)?24:within(0,9000)},b={0,0,within(0,2)?within(20,2500):within(20,14000)};
            b.x=near_?a.x+within(-60000,60000):within(0,0xFFFFF); b.y=near_?a.y+within(-60000,60000):within(0,0xFFFFF);
            printf("%d %d %d %d %d %d %d %d\n",t,a.x,a.y,a.z,b.x,b.y,b.z,sight_blocked(&m,ds,&a,&b));
        }
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc<2||argc>4) { fprintf(stderr,"usage: check_terrain DIR_WITH_THE_GAME [one group [one theatre, 0 to 8]]\n"); return 2; }
    if(argc==4) one_theatre=atoi(argv[3]);
    m.mem=calloc(1,MEM_SIZE); saved=malloc(MEM_SIZE);
    if(!m.mem||!saved) return 2;
    char path[600]; snprintf(path,sizeof path,"%s/VGAME.EXE",argv[1]); if(!load(&vgame,path)) { fprintf(stderr,"%s?\n",path); return 2; }
    for(int t=0;t<9;t++) { maps[t]=slurp(argv[1],THEATRES[t],"3DG"); lists[t]=slurp(argv[1],THEATRES[t],"3DT"); models[t]=slurp(argv[1],THEATRES[t],"3DX"); }
    cpu_init(&m.cpu,m.mem); recomp_init(&m); matched_runner=run;
    if(argc==3&&!strcmp(argv[2],"lines")) return print_lines();
    make_lines();
    struct { const char *name; void (*test)(void); } T[]={{"radars",radars},{"eyes",eyes},{"troops",troops},{"seekers",seekers},{"own",own_side},{"camera",camera},{"edges",edges}};
    for(unsigned i=0;i<sizeof T/sizeof T[0];i++) { if(argc>=3&&strcmp(argv[2],T[i].name)) continue; const int f=failures; const unsigned r=runs; T[i].test(); printf("%s: %u runs, %d failures\n",T[i].name,runs-r,failures-f); fflush(stdout); }
    recomp_shutdown(&m);
    printf("terrain masking: %u staged runs; %d failures\n",runs,failures);
    return failures?1:0;
}
