/* Keep the original bitmap, its transparent cells and coarse replay while
 * moving its top-left on the fine grid. Heading changes at the logic frame. */
#include "drawlist.h"
#include "hud_overlay.h"
#include "hud_state.h"
#include "interp.h"
#include "map_marks.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static drawlist d;
static int failed;
#define CHECK(x) do { if (!(x)) { if(failed<10)fprintf(stderr,"line %d: %s\n",__LINE__,#x);failed++; } } while(0)
static void state(int32_t m[HUD_MAP_N],int heading,int dx)
{
    memset(m,0,HUD_MAP_N*sizeof *m);
    m[0]=HUD_MAP_VERSION;m[1]=40+dx;m[2]=80;
    m[3]=(40+dx)*32+8;m[5]=((32768-80)*32-8)&0xFFFF;m[6]=((32768-80)*32-8)>>16;
    m[9]=6;m[10]=8192*heading;m[11]=112+((40+dx)>>4);m[12]=142;
    m[13]=256+4*heading;
    /* Every heading has different art; zero cells must remain transparent. */
    for(int k=0;k<16;k++)m[14+k]=k%3 ? 1+heading*16+k : 0;
}
static void sprite(const int32_t *m,int32_t s[30])
{
    memset(s,0,30*sizeof *s);s[0]=73;s[1]=0x1000;
    s[2]=0x2000;s[3]=m[13];s[4]=4;s[5]=1;
    s[6]=m[11]-1;s[7]=m[12]-1;s[8]=s[9]=4;
    for(int k=0;k<16;k++)s[14+k]=m[14+k];
}
static void picture(int N,const int32_t *m,int nm,const int32_t *s,const uint8_t art[16],double x,double y)
{
    static uint8_t blank[65536];memset(blank,200,sizeof blank);
    drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
    drawlist_record(&d,'m',m,nm);drawlist_record(&d,'S',s,30);
    drawlist_page *p=drawlist_page_of(&d,0x1000);
    const int X=(int)floor(x*N+0.5),Y=(int)floor(y*N+0.5),W=320*N;
    for(int yy=Y-1;yy<Y+4*N+1;yy++)for(int xx=X-1;xx<X+4*N+1;xx++) {
        const int rx=xx-X,ry=yy-Y;
        const int a=rx>=0&&ry>=0&&rx<4*N&&ry<4*N ? art[(ry/N)*4+rx/N] : 0;
        CHECK(p->hi[yy*W+xx]==(a ? a : 200));
    }
    /* Coarse bytes still describe the original blit, even for a held sprite. */
    for(int k=0;k<16;k++)CHECK(p->b[(s[7]+k/4)*320+s[6]+k%4]==(s[14+k] ? s[14+k] : 200));
    drawlist_free(&d);
}
/* Remastered: a solid triangle in the art's colour, its nose along the heading (65536 a turn, clockwise from north),
 * the middle of its length on the aircraft, as long as the sprite, so its balance point lies a sixth of that behind. */
static void triangle(const int32_t *m,int nm,const int32_t *s,double cx,double cy,double hdg)
{
    enum { N=9 };
    static uint8_t blank[65536];memset(blank,200,sizeof blank);
    drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
    drawlist_record(&d,'m',m,nm);drawlist_record(&d,'S',s,30);
    drawlist_page *p=drawlist_page_of(&d,0x1000);
    const int W=320*N;int area=0;double mx=0,my=0;
    for(int y=0;y<200*N;y++)for(int x=0;x<W;x++) {
        if(p->hi[y*W+x]==200)continue;
        area++;mx+=(x+0.5)/N-cx;my+=((y+0.5)/N-cy)*1.2;
    }
    const double want=3.6*3.6*tan(20*3.141592653589793/180)/1.2*N*N;
    CHECK(area&&fabs(area-want)<0.05*want);
    CHECK(fabs(hypot(mx,my)/area-0.6)<0.05);
    double turn=atan2(-mx,my)*65536/6.283185307179586-hdg;
    turn=fmod(turn+5*65536.0+32768,65536)-32768;
    CHECK(fabs(turn)<1000);
    for(int k=0;k<16;k++)CHECK(p->b[(s[7]+k/4)*320+s[6]+k%4]==(s[14+k] ? s[14+k] : 200));
    drawlist_free(&d);
}
static void triangles(void)
{
    int32_t a[HUD_MAP_N],b[HUD_MAP_N],sa[30],sb[30];
    hud_overlay_map_triangle(1);
    for(int heading=0;heading<8;heading++) {
        state(a,heading,0);sprite(a,sa);state(b,(heading+1)%8,16);sprite(b,sb);
        triangle(a,HUD_MAP_N,sa,114.515625,142.76171875,8192*heading);
        interp_rec ar[2]={{'m',0,a,HUD_MAP_N},{'S',0,sa,30}},br[2]={{'m',1,b,HUD_MAP_N},{'S',1,sb,30}};
        interp_frame *A=interp_parse(ar,2),*B=interp_parse(br,2);interp_pairing *P=interp_pair(A,B);
        interp_list out={0};int skeleton;
        for(int k=1;k<4;k++) {                  /* it turns between the game's steps, by the shorter way */
            interp_inbetween_ex(A,B,P,k*0.25,INTERP_HUD|INTERP_HUD_HOLD|INTERP_BANDS,&out,&skeleton,NULL);
            triangle(out.rec[0].v,out.rec[0].n,out.rec[1].v,114.515625+k*0.25,142.76171875,8192*(heading+k*0.25));
        }
        interp_list_free(&out);interp_pairing_free(P);interp_frame_free(A);interp_frame_free(B);
    }
    hud_overlay_map_triangle(0);
}
/* The copied warning and live warning grow independently. The fine picture keeps the native chords
 * and gaps, while the player's triangle and contact continue to move. */
static int marks_of(int32_t *w,int radius,int x)
{
    memset(w,0,MAP_MARKS_WORDS*sizeof *w);
    w[MW_SEG]=0x1000;w[MW_OX]=1000;w[MW_OY]=1000;w[MW_ZOOM]=6;w[MW_COLOUR]=15;
    w[MW_X]=1000<<8;w[MW_Y]=(1000-300)<<8;                    /* on the ring at radius 300 */
    int32_t *q=w+MW_HEAD;
    for(int k=1;k<=16;k++,q+=MM_N) {
        const double a=(k-1)*6.283185307179586/16,b=k*6.283185307179586/16;
        q[MM_KIND]=MAP_ARC;q[MM_KEY]=0x87BD000|k;q[MM_COLOUR]=14;
        q[MM_CX]=q[MM_CY]=1000<<8;q[MM_R]=radius<<8;
        q[MM_X0]=(int32_t)floor(112+radius/16.0*sin(a));
        q[MM_Y0]=(int32_t)floor(139-0.75*radius/16.0*cos(a));
        q[MM_X1]=(int32_t)floor(112+radius/16.0*sin(b));
        q[MM_Y1]=(int32_t)floor(139-0.75*radius/16.0*cos(b));
    }
    q[MM_KIND]=MAP_DOT;q[MM_KEY]=0x6272001;q[MM_COLOUR]=0x29;q[MM_X0]=x<<8;q[MM_Y0]=1000<<8;q[MM_X1]=2;
    w[MW_COUNT]=17;
    return MW_HEAD+17*MM_N;
}
static void marks(void)
{
    enum { N=9 };
    static int32_t a[MAP_MARKS_WORDS],b[MAP_MARKS_WORDS];
    static int32_t live_a[MAP_MARKS_WORDS],live_b[MAP_MARKS_WORDS];
    const int na=marks_of(a,200,1000),nb=marks_of(b,400,1016);
    marks_of(live_a,264,1000);marks_of(live_b,464,1016);
    live_a[MW_COLOUR]=live_b[MW_COLOUR]=0;
    live_a[MW_COUNT]=live_b[MW_COUNT]=15;    /* segment 16 is absent in Original */
    const int nl=MW_HEAD+15*MM_N;
    interp_rec ar[2]={{MAP_MARKS_RECORD,0,a,na},{MAP_ARCS_RECORD,0,live_a,nl}};
    interp_rec br[2]={{MAP_MARKS_RECORD,1,b,nb},{MAP_ARCS_RECORD,1,live_b,nl}};
    interp_frame *A=interp_parse(ar,2),*B=interp_parse(br,2);interp_pairing *P=interp_pair(A,B);
    interp_list out={0};int skeleton;
    hud_overlay_map_triangle(1);
    for(int k=0;k<=4;k++) {
        interp_inbetween_ex(A,B,P,k*0.25,INTERP_HUD|INTERP_HUD_HOLD|INTERP_BANDS,&out,&skeleton,NULL);
        static uint8_t blank[65536];memset(blank,200,sizeof blank);
        drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
        const int32_t pen=14,line[8]={100,130,120,130,0,0x1000,0,MAP_MARK_LINE_MAGIC};
        drawlist_record(&d,'K',&pen,1);drawlist_record(&d,'N',line,8);
        drawlist_page *p=drawlist_page_of(&d,0x1000);
        CHECK(p->b[130*320+110]==14&&p->hi[(130*N+4)*320*N+110*N+4]==200);
        drawlist_record(&d,MAP_MARKS_RECORD,out.rec[0].v,out.rec[0].n);
        drawlist_record(&d,MAP_ARCS_RECORD,out.rec[1].v,out.rec[1].n);
        const double r=(200+200*0.25*k)/16;
        for(int layer=0;layer<2;layer++) {
            const double radius=r+4*layer;
            for(int s=0;s<16;s++) {
                const double aa=s*6.283185307179586/16,bb=(s+1)*6.283185307179586/16;
                const int x=(int)((112+radius*(sin(aa)+sin(bb))/2)*N);
                const int y=(int)((139-0.75*radius*(cos(aa)+cos(bb))/2)*N);
                int warning=0;
                for(int dy=-N/2;dy<=N/2;dy++)for(int dx=-N/2;dx<=N/2;dx++) {
                    const uint8_t colour=p->hi[(y+dy)*320*N+x+dx];
                    warning|=colour==14||(k==2&&colour==15);
                }
                CHECK(warning==!(layer&&s==15));
            }
        }
        CHECK(k!=2||p->hi[(int)((139-0.75*r)*N)*320*N+112*N]==15);
        const double x=112+0.25*k-0.5;          /* the contact: two cells a side, a quarter of a cell further each time */
        const uint8_t *row=p->hi+139*N*320*N;int left=(int)(x*N)-3;
        while(row[left]!=0x29&&left<113*N)left++;
        CHECK(fabs(left-x*N)<=1);
        drawlist_free(&d);
    }
    hud_overlay_map_triangle(0);
    interp_list_free(&out);interp_pairing_free(P);interp_frame_free(A);interp_frame_free(B);
}
static void smooth_arc_and_dot_pulses(void)
{
    enum { N=9 };
    const int32_t ends[][4]={{80,114,86,117},{90,117,84,114},{94,117,100,114},
                            {105,115,108,121},{111,121,108,115},{114,121,114,116},
                            {120,116,120,116},{134,114,127,120}};
    const int count=sizeof ends/sizeof ends[0];
    int32_t mark[MAP_MARKS_WORDS]={0};
    mark[MW_SEG]=0x1000;mark[MW_COUNT]=count;
    static uint8_t blank[65536];
    memset(blank,200,sizeof blank);
    drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
    hud_overlay_map_triangle(1);
    const int32_t pen=14;
    drawlist_record(&d,'K',&pen,1);
    for(int k=0;k<count;k++) {
        int32_t line[8]={0,0,0,0,0,0x1000,0,MAP_MARK_LINE_MAGIC};
        int32_t *q=mark+MW_HEAD+k*MM_N;
        q[MM_KIND]=MAP_ARC;q[MM_KEY]=0x87BD000|k;q[MM_COLOUR]=pen;
        for(int j=0;j<4;j++) line[j]=q[MM_X0+j]=ends[k][j];
        drawlist_record(&d,'N',line,8);
    }
    drawlist_record(&d,MAP_ARCS_RECORD,mark,MW_HEAD+count*MM_N);
    const drawlist_page *p=drawlist_page_of(&d,0x1000);

    static drawlist ref;
    drawlist_init(&ref);drawlist_set_scale(&ref,N);drawlist_seed(&ref,'Z',0x1000,0,blank,sizeof blank);
    drawlist_page *rp=drawlist_page_of(&ref,0x1000);
    const int cl=MAP_LEFT*N,ct=MAP_TOP*N,cr=MAP_RIGHT*N,cb=MAP_BOTTOM*N;
    for(int k=0;k<count;k++)
        drawlist_stroke(rp,(ends[k][0]+0.5)*N,(ends[k][1]+0.5)*N,(ends[k][2]+0.5)*N,(ends[k][3]+0.5)*N,N,pen,cl,ct,cr,cb);
    int coarse_diffs=0;
    for(int y=110*N;y<124*N;y++)for(int x=74*N;x<151*N;x++) {
        CHECK(p->hi[y*320*N+x]==rp->hi[y*320*N+x]);
        if(p->hi[y*320*N+x]!=p->b[y/N*320+x/N]) coarse_diffs++;
    }
    CHECK(coarse_diffs>0);
    for(int k=0;k<count;k++) {
        int32_t line[8]={0,0,0,0,0,0x1000,0,MAP_MARK_LINE_MAGIC};
        for(int j=0;j<4;j++) line[j]=ends[k][j];
        drawlist_record_plain(&ref,'K',&pen,1);
        drawlist_record_plain(&ref,'N',line,8);
    }
    for(int y=110;y<124;y++)for(int x=74;x<151;x++) CHECK(p->b[y*320+x]==rp->b[y*320+x]);
    drawlist_free(&ref);
    drawlist_free(&d);

    /* Unjoined pulse dots (caller 0x8746) must stay separate dots and never join into a line. */
    memset(mark,0,sizeof mark);
    mark[MW_SEG]=0x1000;mark[MW_COUNT]=2;
    const int dots[2][2]={{90,120},{96,120}};
    for(int k=0;k<2;k++) {
        int32_t *q=mark+MW_HEAD+k*MM_N;
        q[MM_KIND]=MAP_ARC;q[MM_KEY]=0x8746000|k;q[MM_COLOUR]=15;
        q[MM_X0]=q[MM_X1]=dots[k][0];q[MM_Y0]=q[MM_Y1]=dots[k][1];
    }
    drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
    drawlist_record(&d,MAP_ARCS_RECORD,mark,MW_HEAD+2*MM_N);
    p=drawlist_page_of(&d,0x1000);
    CHECK(p->hi[(120*N+N/2)*320*N+(90*N+N/2)]==15);
    CHECK(p->hi[(120*N+N/2)*320*N+(96*N+N/2)]==15);
    for(int x=91*N;x<96*N;x++) CHECK(p->hi[(120*N+N/2)*320*N+x]==200);
    drawlist_free(&d);

    /* MAP_ARC_BLEND moves both a joined diagonal stroke and an unjoined dot smoothly. */
    memset(mark,0,sizeof mark);
    mark[MW_SEG]=0x1000;mark[MW_COUNT]=2;
    {
        int32_t *q=mark+MW_HEAD;
        q[MM_KIND]=MAP_ARC_BLEND;q[MM_KEY]=0x87BD001;q[MM_COLOUR]=14;
        q[MM_X0]=80;q[MM_Y0]=114;q[MM_X1]=86;q[MM_Y1]=118;
        q[MM_CX]=82|(114<<9);q[MM_CY]=88|(118<<9);q[MM_R]=32768;
        q+=MM_N;
        q[MM_KIND]=MAP_ARC_BLEND;q[MM_KEY]=0x8746001;q[MM_COLOUR]=15;
        q[MM_X0]=q[MM_X1]=100;q[MM_Y0]=q[MM_Y1]=120;
        q[MM_CX]=102|(120<<9);q[MM_CY]=102|(120<<9);q[MM_R]=32768;
    }
    drawlist_init(&d);drawlist_set_scale(&d,N);drawlist_seed(&d,'Z',0x1000,0,blank,sizeof blank);
    drawlist_record(&d,MAP_ARCS_RECORD,mark,MW_HEAD+2*MM_N);
    p=drawlist_page_of(&d,0x1000);
    /* Joined diagonal at w=0.5 runs from (81.5,114.5) to (87.5,118.5); its midpoint is (84.5, 116.5). */
    CHECK(p->hi[(116*N+N/2)*320*N+(84*N+N/2)]==14);
    /* Dot at w=0.5 sits at cell 101 (spanning [101*N, 102*N)) rather than jumping 100->102. */
    CHECK(p->hi[(120*N+N/2)*320*N+(101*N+N/2)]==15);
    CHECK(p->hi[(120*N+N/2)*320*N+(100*N+1)]==200);
    hud_overlay_map_triangle(0);
    drawlist_free(&d);
}
int main(void)
{
    int32_t a[HUD_MAP_N],b[HUD_MAP_N],sa[30],sb[30];
    for(int heading=0;heading<8;heading++) {
        state(a,heading,0);sprite(a,sa);
        uint8_t art[16];for(int k=0;k<16;k++)art[k]=(uint8_t)a[14+k];
        picture(1,a,HUD_MAP_N,sa,art,113,141);
        picture(4,a,HUD_MAP_N,sa,art,113.515625,141.76171875);
        picture(9,a,HUD_MAP_N,sa,art,113.515625,141.76171875);
        a[7]=65500;a[11]=116;sprite(a,sa);
        picture(9,a,HUD_MAP_N,sa,art,115.765625,141.76171875);
        state(a,heading,0);sprite(a,sa);
        state(b,(heading+1)%8,16);sprite(b,sb);
        interp_rec ar[2]={{'m',0,a,HUD_MAP_N},{'S',0,sa,30}};
        interp_rec br[2]={{'m',1,b,HUD_MAP_N},{'S',1,sb,30}};
        interp_frame *A=interp_parse(ar,2),*B=interp_parse(br,2);interp_pairing *P=interp_pair(A,B);
        interp_list out={0};int skeleton;
        const double t[3]={0.25,0.5,0.75};
        for(int k=0;k<3;k++) {
            interp_inbetween_ex(A,B,P,t[k],INTERP_HUD|INTERP_HUD_HOLD|INTERP_BANDS,&out,&skeleton,NULL);
            CHECK(out.n==2);
            picture(9,out.rec[0].v,out.rec[0].n,out.rec[1].v,art,113.515625+t[k],141.76171875);
        }
        interp_inbetween_ex(A,B,P,1,INTERP_HUD|INTERP_HUD_HOLD,&out,&skeleton,NULL);
        for(int k=0;k<16;k++)art[k]=(uint8_t)b[14+k];
        picture(9,out.rec[0].v,out.rec[0].n,out.rec[1].v,art,114.515625,141.76171875);
        interp_list_free(&out);interp_pairing_free(P);interp_frame_free(A);interp_frame_free(B);
    }
    triangles();
    marks();
    smooth_arc_and_dot_pulses();
    if(!failed)puts("map marker: eight original bitmaps, transparency, exact coarse replay, fine movement and held heading pass");
    return failed!=0;
}
