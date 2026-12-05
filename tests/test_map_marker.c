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
/* The map's moving marks: an arc growing between two steps is one whole ring at every moment, the player's triangle
 * over it, a contact moves by parts of a cell, and a mark's own line draws nothing in the fine picture. */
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
        q[MM_X0]=(int32_t)floor(1000+radius*sin(a)+0.5)<<8;q[MM_Y0]=(int32_t)floor(1000-radius*cos(a)+0.5)<<8;
        q[MM_X1]=(int32_t)floor(1000+radius*sin(b)+0.5)<<8;q[MM_Y1]=(int32_t)floor(1000-radius*cos(b)+0.5)<<8;
    }
    q[MM_KIND]=MAP_DOT;q[MM_KEY]=0x6272001;q[MM_COLOUR]=0x29;q[MM_X0]=x<<8;q[MM_Y0]=1000<<8;q[MM_X1]=2;
    w[MW_COUNT]=17;
    return MW_HEAD+17*MM_N;
}
static void marks(void)
{
    enum { N=9 };
    static int32_t a[MAP_MARKS_WORDS],b[MAP_MARKS_WORDS];
    const int na=marks_of(a,200,1000),nb=marks_of(b,400,1016);
    interp_rec ar={MAP_MARKS_RECORD,0,a,na},br={MAP_MARKS_RECORD,1,b,nb};
    interp_frame *A=interp_parse(&ar,1),*B=interp_parse(&br,1);interp_pairing *P=interp_pair(A,B);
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
        const double r=(200+200*0.25*k)/16;
        for(int s=0;s<720;s++) {                /* the ring has no gap (the player's triangle may cover it) */
            const double t=s*6.283185307179586/720;
            const int at=p->hi[(int)((139-0.75*r*cos(t))*N)*320*N+(int)((112+r*sin(t))*N)];
            CHECK(at==14||(k==2&&at==15));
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
    if(!failed)puts("map marker: eight original bitmaps, transparency, exact coarse replay, fine movement and held heading pass");
    return failed!=0;
}
