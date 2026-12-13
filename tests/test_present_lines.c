/* The optional fine HUD keeps the original replay exact, draws real fine
 * strokes, and carries them through the library's colour and copy rules. */
#include "drawlist.h"
#include "hires.h"
#include "interp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static const uint16_t SEG = 0x1000;

static void start(drawlist *d, int scale, int width)
{
    static uint8_t background[65536];
    memset(background, 0x10, sizeof background);
    drawlist_reset(d);
    drawlist_set_scale(d, scale);
    drawlist_set_line_width(d, width);
    drawlist_seed(d, 'Z', SEG, 0, background, sizeof background);
    const int32_t colour[] = { 0x1F };
    drawlist_record(d, 'K', colour, 1);
}

static void line(drawlist *d, int x0, int y0, int x1, int y1, int origin)
{
    const int32_t values[] = { x0, y0, x1, y1, 0, SEG, origin };
    drawlist_record(d, 'N', values, 7);
}

static size_t coloured(const drawlist_page *p, int col)
{
    size_t count = 0, bytes = (size_t)320 * p->n * 200 * p->n;
    for (size_t i = 0; i < bytes; i++) count += p->hi[i] == col;
    return count;
}

int main(void)
{
    static drawlist original, one, fine, reverse, copy;
    drawlist_init(&original); drawlist_init(&one); drawlist_init(&fine);
    drawlist_init(&reverse); drawlist_init(&copy);
    /* Precise marker metadata removes only the fine mirror. The exact page
     * and N=1 replay remain faithful, and the next ordinary HUD line draws. */
    const int marker_scales[] = { 1, 4, 9 };
    for (unsigned i = 0; i < sizeof marker_scales / sizeof marker_scales[0]; i++) {
        const int scale = marker_scales[i];
        start(&original, 0, 0); start(&fine, scale, 0);
        const int32_t tagged[] = { 10,10,30,15,0,SEG,0,0xA4ED,0,0,20,12,10,10,30,15,0 };
        line(&original,10,10,30,15,0);
        drawlist_record(&fine,'N',tagged,17);
        const drawlist_page *a = drawlist_get(&original,SEG), *f = drawlist_get(&fine,SEG);
        CHECK(!memcmp(a->b,f->b,65536));
        CHECK(!f->suppress);
        if (scale == 1) CHECK(!memcmp(f->hi,a->b,64000));
        else CHECK(coloured(f,0x1F) == 0);
        line(&fine,40,10,50,15,0);
        CHECK(coloured(f,0x1F) > 0);
    }
    /* The HUD clip applies to the entire fractional stroke, even when its
     * original unclipped endpoints extend left of the HUD. */
    start(&fine,9,0); start(&original,0,0);
    const int32_t clipped_marker[] = {48,50,70,50,0,SEG,0,0xA4ED,
        55*65536+8192,50*65536+16384,55,50,40,50,70,50,2};
    line(&original,48,50,70,50,0);
    drawlist_record(&fine,'N',clipped_marker,17);
    const drawlist_page *clipped = drawlist_get(&fine,SEG);
    CHECK(!memcmp(clipped->b,drawlist_get(&original,SEG)->b,65536));
    CHECK(coloured(clipped,0x1F) > 0);
    for (int y=0;y<1800;y++) for (int x=0;x<48*9;x++) CHECK(clipped->hi[y*2880+x] != 0x1F);
    /* Sub-pixel motion survives even when both original endpoints stayed
     * on the same game pixels. Discrete shape and coarse coordinates stay. */
    int32_t marker_a[17]={114,60,126,60,0,SEG,0,0xA4ED,
        120*65536+8192,60*65536,120,60,114,60,126,60,2};
    int32_t marker_b[17]; memcpy(marker_b,marker_a,sizeof marker_a);
    marker_b[8]=120*65536+57344;
    const int32_t pen[]={0x1F};
    const interp_rec ar[]={{'K',0,pen,1},{'N',0,marker_a,17}};
    const interp_rec br[]={{'K',100,pen,1},{'N',100,marker_b,17}};
    interp_frame *af=interp_parse(ar,2),*bf=interp_parse(br,2);
    CHECK(af && bf);
    interp_pairing *pair=interp_pair(af,bf); CHECK(pair);
    interp_list moved={0}; int skeleton;
    CHECK(interp_inbetween(af,bf,pair,0.5,&moved,&skeleton,NULL)>0);
    int found_marker=0;
    for(int k=0;k<moved.n;k++) if(moved.rec[k].kind=='N') {
        CHECK(moved.rec[k].n==17 && moved.rec[k].v[8]==120*65536+32768);
        CHECK(moved.rec[k].v[0]==114 && moved.rec[k].v[12]==114);
        found_marker++;
    }
    CHECK(found_marker==1);
    interp_list_free(&moved); interp_pairing_free(pair); interp_frame_free(af); interp_frame_free(bf);

    /* A lock on a different air unit keeps the selected frame's centre. */
    marker_a[7] = marker_b[7] = 0xAADF;
    marker_a[16] = 2 | (1 << 2);
    marker_b[16] = 2 | (2 << 2);
    af = interp_parse(ar,2); bf = interp_parse(br,2);
    CHECK(af && bf);
    pair = interp_pair(af,bf); CHECK(pair);
    CHECK(interp_inbetween(af,bf,pair,0.5,&moved,&skeleton,NULL)>0);
    found_marker = 0;
    for (int k = 0; k < moved.n; k++) if (moved.rec[k].kind == 'N') {
        CHECK(moved.rec[k].v[8] == marker_b[8] && moved.rec[k].v[16] == marker_b[16]);
        found_marker++;
    }
    CHECK(found_marker == 1);
    interp_list_free(&moved); interp_pairing_free(pair); interp_frame_free(af); interp_frame_free(bf);

    /* A stationary marker draws through the scene camera for this
     * picture without changing the published step's record. */
    int32_t stationary[INTERP_MARKER_WORDS] = {
        114,60,126,60,0,SEG,0,0xA335, 120*65536,60*65536,120,60,
        114,60,126,60,2, 1010,0x100000-2000+256,105
    };
    const interp_rec still[] = {{'N',0,stationary,INTERP_MARKER_WORDS}};
    af = interp_parse(still,1);
    CHECK(af);
    CHECK(interp_inbetween(af,af,NULL,0,&moved,&skeleton,NULL) == 1);
    const interp_marker_view camera = {
        .matrix = {{1,0,0},{0,1,0},{0,0,1}},
        .eye = {1000,2000}, .height = 124, .valid = 1
    };
    interp_project_markers(&moved, &camera);
    CHECK(moved.n == 1 && moved.rec[0].v[8] == 170*65536 && moved.rec[0].v[9] == 57*65536);
    /* The segment is centred on the projected point, even at odd scale.
     * A second pixel-centre offset here would shift it by 4.5 at N=9. */
    for (int scale = 4; scale <= 9; scale += 5) {
        start(&fine, scale, 0);
        drawlist_stroke_sink sink = { .page = drawlist_get(&fine, SEG) };
        drawlist_set_stroke_sink(&sink);
        drawlist_record(&fine, 'N', moved.rec[0].v, moved.rec[0].n);
        drawlist_set_stroke_sink(NULL);
        CHECK(sink.n == 1 && !sink.dropped);
        CHECK(sink.s[0].ax == 164*scale && sink.s[0].bx == 176*scale);
        CHECK(sink.s[0].ay == 57*scale && sink.s[0].by == 57*scale);
        free(sink.s);
    }
    CHECK(stationary[8] == 120*65536 && stationary[9] == 60*65536);
    CHECK(!memcmp(moved.rec[0].v, stationary, 8*sizeof(int32_t)));
    interp_list_free(&moved);

    /* An interpolated list already owns its marker payload. Rotate
     * 90 degrees around depth and verify that projection updates it
     * in place, without growing the shared record pool. */
    pair = interp_pair(af, af);
    CHECK(pair && interp_inbetween(af, af, pair, 0.25, &moved, &skeleton, NULL) == 1);
    CHECK(moved.off[0] >= 0);
    const int words = moved.pool_n;
    const interp_marker_view rolled = {
        .matrix = {{0,-1,0},{1,0,0},{0,0,1}},
        .eye = {1000,2000}, .height = 124, .valid = 1
    };
    interp_project_markers(&moved, &rolled);
    CHECK(moved.pool_n == words && moved.rec[0].v[8] == 155*65536 && moved.rec[0].v[9] == 62*65536);
    interp_list_free(&moved); interp_pairing_free(pair); interp_frame_free(af);

    /* Source-view reprojection adds camera translation after transforming the
     * world point; it cannot be folded into the source's eye coordinates. */
    const interp_marker_view shifted = {
        .matrix = {{1,0,0},{0,1,0},{0,0,1}}, .shift = {1, -1, 0},
        .eye = {1000,2000}, .height = 124, .valid = 1
    };
    af = interp_parse(still,1); CHECK(af);
    CHECK(interp_inbetween(af,af,NULL,0,&moved,&skeleton,NULL) == 1);
    interp_project_markers(&moved, &shifted);
    CHECK(moved.rec[0].v[8] == 171*65536 && moved.rec[0].v[9] == 56*65536);
    interp_list_free(&moved); interp_frame_free(af);

    /* The steering diamond uses its own world point through the same
     * camera as the ground marker, even when both occupy one HUD group. */
    stationary[7] = 0xAE8D;
    af = interp_parse(still,1); CHECK(af);
    CHECK(interp_inbetween(af,af,NULL,0,&moved,&skeleton,NULL) == 1);
    interp_project_markers(&moved, &camera);
    CHECK(moved.rec[0].v[8] == 170*65536 && moved.rec[0].v[9] == 57*65536);
    interp_list_free(&moved); interp_frame_free(af);

    /* Compact mode ([294B] != 0) carries doubled z-scale in the scene camera
     * and B5DC origin (160, 60), halving projected offsets cleanly. Height
     * 124 puts the point 5 above the [2DF4] altitude (eye 124 - 18h). */
    int32_t compact_rec[INTERP_MARKER_WORDS];
    memcpy(compact_rec, stationary, sizeof compact_rec);
    compact_rec[7] = 0xA335; compact_rec[16] = 3;
    const interp_rec comp_arr[] = {{'N',0,compact_rec,INTERP_MARKER_WORDS}};
    const interp_marker_view compact_cam = {
        .matrix = {{1,0,0},{0,1,0},{0,0,2}},
        .eye = {1000,2000}, .height = 124, .compact = 1, .valid = 1
    };
    af = interp_parse(comp_arr,1); CHECK(af);
    CHECK(interp_inbetween(af,af,NULL,0,&moved,&skeleton,NULL) == 1);
    interp_project_markers(&moved, &camera); /* mismatched mode leaves record unchanged */
    CHECK(moved.rec[0].v[8] == 120*65536 && moved.rec[0].v[9] == 60*65536);
    interp_project_markers(&moved, &compact_cam);
    CHECK(moved.rec[0].v[8] == 165*65536 && moved.rec[0].v[9] == 62*65536 + 32768);
    interp_list_free(&moved); interp_frame_free(af);

    /* Moving air markers interpolate their world point between steps before
     * projecting through the scene camera; a target-ID switch blocks lerp. */
    int32_t air_a[INTERP_MARKER_WORDS], air_b[INTERP_MARKER_WORDS];
    memcpy(air_a, stationary, sizeof air_a); memcpy(air_b, stationary, sizeof air_b);
    air_a[7] = air_b[7] = 0xAADF; air_a[16] = air_b[16] = 2 | (1 << 2);
    air_a[17] = 1010; air_b[17] = 1030; air_a[19] = 105; air_b[19] = 115;
    const interp_rec air_aa[] = {{'N',0,air_a,INTERP_MARKER_WORDS}};
    const interp_rec air_bb[] = {{'N',0,air_b,INTERP_MARKER_WORDS}};
    af = interp_parse(air_aa,1); bf = interp_parse(air_bb,1); CHECK(af && bf);
    pair = interp_pair(af, bf); CHECK(pair);
    CHECK(interp_inbetween(af,bf,pair,0.5,&moved,&skeleton,NULL) == 1);
    CHECK(moved.rec[0].v[17] == 1020 && moved.rec[0].v[19] == 110);
    interp_project_markers(&moved, &camera);
    CHECK(moved.rec[0].v[8] == 180*65536 && moved.rec[0].v[9] == 62*65536);
    interp_list_free(&moved); interp_pairing_free(pair); interp_frame_free(bf);
    air_b[16] = 2 | (2 << 2);
    bf = interp_parse(air_bb,1); CHECK(bf);
    pair = interp_pair(af, bf); CHECK(pair);
    CHECK(interp_inbetween(af,bf,pair,0.25,&moved,&skeleton,NULL) == 1);
    CHECK(moved.rec[0].v[17] == 1010 && moved.rec[0].v[19] == 105);
    interp_list_free(&moved); interp_pairing_free(pair); interp_frame_free(af); interp_frame_free(bf);
    const int ends[][4] = {
        {10,10,30,15}, {10,10,15,30}, {30,10,10,15}, {15,10,10,30},
        {30,30,10,25}, {30,30,25,10}, {10,30,30,25}, {10,30,15,10},
        {10,10,30,10}, {10,10,10,30}, {10,10,10,10}, {0,0,319,199}
    };
    for (unsigned i = 0; i < sizeof ends / sizeof ends[0]; i++) {
        start(&original, 0, 0); start(&one, 1, 20);
        start(&fine, 4, 0); start(&reverse, 4, 0);
        const int *e = ends[i];
        line(&original, e[0],e[1],e[2],e[3],0);
        line(&one, e[0],e[1],e[2],e[3],0);
        line(&fine, e[0],e[1],e[2],e[3],0);
        line(&reverse, e[2],e[3],e[0],e[1],0);
        const drawlist_page *a = drawlist_get(&original,SEG), *b = drawlist_get(&one,SEG);
        const drawlist_page *f = drawlist_get(&fine,SEG), *r = drawlist_get(&reverse,SEG);
        CHECK(!memcmp(a->b,b->b,65536) && !memcmp(b->b,b->hi,64000));
        CHECK(!memcmp(a->b,f->b,65536));
        CHECK(!memcmp(f->hi,r->hi,1280 * 800));
    }
    /* A clipped warning arc must not leave fine cap fragments in the row
     * below its endpoint cells when the next frame restores the map. */
    for (int scale=4;scale<=9;scale+=5) for (int shift=0;shift<2;shift++)
        for (int k=0;k<8;k++) {
            const int *e=ends[k], ox=shift*30, oy=shift*20;
            const int left=((e[0]<e[2]?e[0]:e[2])+ox)*scale;
            const int right=((e[0]>e[2]?e[0]:e[2])+ox+1)*scale;
            const int top=((e[1]<e[3]?e[1]:e[3])+oy)*scale;
            const int bottom=((e[1]>e[3]?e[1]:e[3])+oy+1)*scale;
            start(&fine,scale,0);line(&fine,e[0],e[1],e[2],e[3],oy*320+ox);
            const drawlist_page *bounded=drawlist_get(&fine,SEG);
            for (int y=top-scale;y<bottom+scale;y++)
                for (int x=left-scale;x<right+scale;x++)
                    if (x<left || x>=right || y<top || y>=bottom)
                        CHECK(bounded->hi[y*320*scale+x]==0x10);
            CHECK(coloured(bounded,0x1F)>0);
        }
    start(&fine,4,0); line(&fine,10,10,20,10,0);
    const drawlist_page *f = drawlist_get(&fine,SEG);
    CHECK(coloured(f,0x1F) == 44 * 4);              /* cells 10..20 of row 10: exactly the original's footprint */
    CHECK(f->hi[40 * 1280 + 40] == 0x1F && f->hi[43 * 1280 + 83] == 0x1F);
    CHECK(f->hi[40 * 1280 + 39] == 0x10 && f->hi[40 * 1280 + 84] == 0x10);
    CHECK(f->hi[39 * 1280 + 40] == 0x10 && f->hi[44 * 1280 + 40] == 0x10);
    start(&fine,4,1); line(&fine,10,10,20,10,0);
    f = drawlist_get(&fine,SEG);
    CHECK(coloured(f,0x1F) == 41);
    start(&fine,4,0); line(&fine,10,10,10,10,0);
    CHECK(coloured(drawlist_get(&fine,SEG),0x1F) == 16);
    start(&fine,2,20); line(&fine,10,10,20,10,0);
    f = drawlist_get(&fine,SEG);
    CHECK(coloured(f,0x1F) == 40 * 20);              /* whole end caps: half a nib beyond each end centre */
    uint64_t flat_wide = 0, agree_wide = 0;
    f->hi[100 * 640 + 100] = 7;                    /* unrelated flat corruption still repaired */
    CHECK(hires_guard_masked(f->b,f->hi,2,f->strokes,&flat_wide,&agree_wide) == 1);
    CHECK(coloured(f,0x1F) == 40 * 20 && f->hi[100 * 640 + 100] == 0x10);
    start(&fine,4,1); line(&fine,0,0,10,5,0x8A29);
    f = drawlist_get(&fine,SEG);
    CHECK(f->hi[442 * 1280 + 678] == 0x1F);         /* page origin: (169,110), the cell's centre */
    CHECK(f->hi[462 * 1280 + 718] == 0x1F);

    /* two strokes sharing an end meet without a notch: the V's tip is solid on its outer side */
    start(&fine,4,8); line(&fine,10,10,20,20,0); line(&fine,20,20,30,10,0);
    f = drawlist_get(&fine,SEG);
    CHECK(f->hi[85 * 1280 + 82] == 0x1F && f->hi[82 * 1280 + 85] == 0x1F && f->hi[82 * 1280 + 79] == 0x1F);
    start(&fine,4,1); line(&fine,10,10,20,15,0);
    f = drawlist_get(&fine,SEG);
    size_t mixed = 0;
    for (int y = 0; y < 200; y++) for (int x = 0; x < 320; x++) {
        int on = 0;
        for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++)
            on += f->hi[(y * 4 + j) * 1280 + x * 4 + k] == 0x1F;
        mixed += on > 0 && on < 16;
    }
    CHECK(mixed > 10);                             /* finer than scaled original pixels */
    uint64_t flat = 0, agree = 0;
    CHECK(hires_guard(f->b, (uint8_t *)f->hi, 4, &flat, &agree) == 0);

    const size_t bytes = 1280 * 800;
    uint8_t *before = (uint8_t *)malloc(bytes);
    CHECK(before != NULL);
    memcpy(before,f->hi,bytes);
    const int32_t recolour[] = {SEG,0,0,319,199,0x1F,7,0,320};
    drawlist_record(&fine,'M',recolour,9);
    f = drawlist_get(&fine,SEG);
    for (size_t i = 0; i < bytes; i++) CHECK(f->hi[i] == (before[i] == 0x1F ? 7 : before[i]));
    memcpy(before,f->hi,bytes);
    int32_t spans[406] = {0,0,1,200};               /* OR 8 over the entire page */
    for (int y = 0; y < 200; y++) { spans[4 + 2*y] = 0; spans[5 + 2*y] = 319; }
    spans[404] = SEG; spans[405] = 0;
    const int32_t colour[] = {8};
    drawlist_record(&fine,'K',colour,1);
    drawlist_record(&fine,'Q',spans,406);
    f = drawlist_get(&fine,SEG);
    for (size_t i = 0; i < bytes; i++) CHECK(f->hi[i] == (uint8_t)(before[i] | 8));
    memcpy(before,f->hi,bytes);
    spans[2] = 2;                                 /* AND on existing fine colours */
    drawlist_record(&fine,'Q',spans,406);
    for (size_t i = 0; i < bytes; i++) CHECK(f->hi[i] == (uint8_t)(before[i] & 8));
    memcpy(before,f->hi,bytes);
    spans[2] = 3;                                 /* the driver's shade transform */
    drawlist_record(&fine,'Q',spans,406);
    for (size_t i = 0; i < bytes; i++) CHECK(f->hi[i] == (uint8_t)(((before[i] & 14) >> 1) | 0x98));
    drawlist_copy(&copy,&fine);
    CHECK(copy.line_width == 1 && !memcmp(drawlist_get(&copy,SEG)->hi,f->hi,bytes));
    memcpy(before,f->hi,bytes);
    const int32_t self_present[] = {44,64000,SEG,SEG};
    drawlist_record(&fine,'D',self_present,4);
    CHECK(!memcmp(before,f->hi,bytes));
    int32_t *logged_self = (int32_t *)calloc(64005,sizeof *logged_self);
    CHECK(logged_self != NULL);
    memcpy(logged_self,self_present,sizeof self_present);
    for (int i = 0; i < 64000; i++) logged_self[5+i] = f->b[i];
    fine.prefer_logged = 1;
    drawlist_record(&fine,'D',logged_self,64005);
    CHECK(!memcmp(before,f->hi,bytes));
    fine.prefer_logged = 0;
    free(logged_self);
    static uint8_t blank[64000];
    drawlist_seed(&fine,'Y',0xA000,0,blank,sizeof blank);
    const int32_t present[] = {44,64000,SEG,0xA000};
    drawlist_record(&fine,'D',present,4);
    CHECK(!memcmp(drawlist_get(&fine,0xA000)->hi,f->hi,bytes));
    /* Duplicate copy deltas preserve fine detail. A genuine byte change
     * in a raw frame still takes the ordinary coarse fallback. */
    start(&fine,4,1);line(&fine,10,10,20,15,0);
    drawlist_seed(&fine,'Y',0xA000,0,blank,sizeof blank);
    drawlist_record(&fine,'D',present,4);
    const drawlist_page *delta_display=drawlist_get(&fine,0xA000);
    memcpy(before,delta_display->hi,bytes);
    const int entries[3]={42,44,46};
    for(int k=0;k<3;k++) {
        int32_t delta[6]={entries[k],0xA000,1,10*320+10,delta_display->b[10*320+10],0};
        drawlist_record(&fine,'x',delta,6);
        CHECK(!memcmp(before,delta_display->hi,bytes));
    }
    const int32_t changed_delta[6]={44,0xA000,1,10*320+10,0x77,0};
    drawlist_record(&fine,'x',changed_delta,6);
    CHECK(delta_display->b[10*320+10]==0x77);
    for(int y=40;y<44;y++)for(int x=40;x<44;x++)CHECK(delta_display->hi[y*1280+x]==0x77);
    start(&fine,4,1); line(&fine,10,10,20,15,0);
    f = drawlist_get(&fine,SEG);
    drawlist_seed(&fine,'Y',0xA000,0,blank,sizeof blank);
    const int32_t rectangle[] = {42,0,0,0,100,80,32,24,SEG,0xA000};
    drawlist_record(&fine,'C',rectangle,10);
    const drawlist_page *display = drawlist_get(&fine,0xA000);
    for (int y = 0; y < 24 * 4; y++)
        CHECK(!memcmp(display->hi+(320+y)*1280+400,f->hi+y*1280,32*4));
    memcpy(before,f->hi,bytes);
    const int32_t overlap[] = {42,0,0,0,2,1,32,24,SEG,SEG};
    drawlist_record(&fine,'C',overlap,10);
    for (int y = 0; y < 24 * 4; y++)
        CHECK(!memcmp(f->hi+(4+y)*1280+8,before+y*1280,32*4));

    /* Sprites and text retain N x N pixels, including after fine HUD work. */
    start(&fine,4,1);
    int32_t sprite[23] = {73,SEG};
    sprite[6] = 50; sprite[7] = 50; sprite[8] = 3; sprite[9] = 3;
    for (int i = 0; i < 9; i++) sprite[14+i] = i + 1;
    drawlist_record(&fine,'S',sprite,23);
    int32_t text[28] = {4,SEG};
    text[4] = 5; text[6] = 60; text[7] = 60; text[13] = 2; text[14] = 65;
    text[16] = 1; text[17] = text[18] = 65; text[19] = 1; text[20] = 1;
    text[21] = 1; text[24] = 1; text[25] = 2; text[26] = 0x80;
    drawlist_record(&fine,'T',text,28);
    f = drawlist_get(&fine,SEG);
    for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) {
        CHECK(f->hi[(200+j)*1280+200+k] == 1);
        CHECK(f->hi[(204+j)*1280+204+k] == 5);
        CHECK(f->hi[(240+j)*1280+240+k] == 5);
    }
    start(&fine,4,1);
    const int32_t tick[] = {1,14,0,0,0x1F,10,13,13,SEG};
    drawlist_record(&fine,'H',tick,9);
    CHECK(coloured(drawlist_get(&fine,SEG),0x1F) == 9);
    drawlist_reset(&fine);
    CHECK(fine.line_width == 1 && fine.n == 4);
    free(before);
    drawlist_free(&original); drawlist_free(&one); drawlist_free(&fine);
    drawlist_free(&reverse); drawlist_free(&copy);
    puts("fine HUD strokes, original replay, artwork, colour operations and page copies pass");
    return 0;
}
