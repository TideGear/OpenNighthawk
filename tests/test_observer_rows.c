/* ROM-free integration tests for the registered library-line/span hooks.
 * Capture their real records without loading proprietary game bytes. */
#include "observe.h"
#include "observe_pose.h"
#include "recomp_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static recomp_override hooks[192];
static int nhooks, failures, collecting = 1, nrecords;
static machine_t m, saved_machine;
static uint8_t memory[MEM_SIZE], saved_memory[MEM_SIZE], before_pixels[64000];
static struct { char kind; int n; int32_t v[8004]; } records[4];
typedef struct { int calls; void *user; machine_t *machine; uint64_t clock; uint16_t model, bank; int16_t position[3]; } pose_record;
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"line %d: %s\n",__LINE__,#c); failures++; } } while (0)

/* This target compiles observe.c itself; registration hands its hooks to
 * this fixture, rather than a DOS-loaded module and the real dispatcher. */
int recomp_override_add(const recomp_override *o)
{
    if (nhooks >= (int)(sizeof hooks / sizeof hooks[0])) abort();
    hooks[nhooks] = *o;
    return nhooks++;
}

static recomp_override_fn hook_at(uint16_t seg, uint16_t ip)
{
    for (int k = 0; k < nhooks; k++)
        if (hooks[k].seg == seg && hooks[k].ip == ip) return hooks[k].fn;
    abort();
}
static recomp_override_fn hook(uint16_t ip) { return hook_at(0x1E42, ip); }

static void capture(void *u, uint64_t clock, char kind, const int32_t *v, int n)
{
    (void)u;
    if (!collecting) return;
    CHECK(clock == m.cpu.icount);
    CHECK(nrecords < 4 && n <= 8004);
    if (nrecords >= 4 || n > 8004) return;
    records[nrecords].kind = kind; records[nrecords].n = n;
    memcpy(records[nrecords++].v, v, (size_t)n * sizeof *v);
}

static void word(uint16_t seg, uint16_t off, uint16_t v)
{
    memory[phys(seg,off)] = (uint8_t)v;
    memory[phys(seg,(uint16_t)(off+1))] = (uint8_t)(v>>8);
}

static void setup(uint16_t page, uint16_t origin, int profile)
{
    static const f117_observer obs = { .prim = capture };
    memset(&m,0,sizeof m);
    for (unsigned i=0;i<MEM_SIZE;i++) memory[i]=(uint8_t)((i*37)^(i>>8));
    m.mem=m.cpu.mem=memory; m.cpu.seg[S_CS]=0x2000; m.cpu.seg[S_SS]=0x6000;
    m.cpu.icount=123456; m.cpu.stop_at=123500; m.cpu.charged=17;
    m.cpu.io_cross=23; m.cpu.t386=profile; m.cpu.t386_vga_lo=0xA0000;
    m.cpu.t386_vga_size=0x20000; m.cpu.t386_vga_byte=32;
    word(0x2000,0x01B8,0x5000); word(0x2000,0x01D6,0x5000);
    word(0x5000,0x0194,page); word(0x5000,0x0196,origin);
    for (unsigned y=0;y<220;y++) {
        if (y<200) word(0x5000,(uint16_t)(4+2*y),(uint16_t)(320*y));
        word(0x6000,(uint16_t)(0x200+2*y),10);
        word(0x6000,(uint16_t)(0x3B8+2*y),110);
    }
    observe_pending_clear(); observe_set(&obs); nrecords=0;
}

static void pose_capture(void *user, uint64_t clock, machine_t *machine, uint16_t model, uint16_t bank,
                         const int16_t position[3])
{
    pose_record *r = (pose_record *)user;
    r->calls++;
    r->user = user;
    r->machine = machine;
    r->clock = clock;
    r->model = model;
    r->bank = bank;
    memcpy(r->position, position, sizeof r->position);
}

static void exercise_pose_pending_isolation(void)
{
    setup(0xA000,0,0);
    pose_record r = {0};
    m.cpu.seg[S_DS] = 0x7000;
    m.cpu.r[R_SP] = 0x0300;
    m.cpu.icount = 123456;
    word(0x7000,0x8590,0x8123);
    word(0x6000,0x0304,0x1234);
    word(0x6000,0x0306,(uint16_t)-5);
    word(0x6000,0x0308,18);
    word(0x6000,0x030A,(uint16_t)-27);
    observe_pose_set(pose_capture,&r);
    observe_scene_model(&m);

    const size_t bytes = observe_pending_size();
    void *saved = malloc(bytes);
    CHECK(saved);
    if (!saved) { observe_pose_set(NULL,NULL); return; }
    observe_pending_save(saved);

    machine_t copy = m;
    copy.cpu.icount += 17;
    word(0x6000,0x0304,0x4567);
    word(0x6000,0x0306,90);
    word(0x6000,0x0308,91);
    word(0x6000,0x030A,92);
    observe_pending_clear();
    observe_scene_model(&copy);
    observe_vertex(&copy,0,0);
    CHECK(r.calls == 0);                                /* the copied run has no pose consumer */

    word(0x6000,0x0304,0x1234);
    word(0x6000,0x0306,(uint16_t)-5);
    word(0x6000,0x0308,18);
    word(0x6000,0x030A,(uint16_t)-27);
    observe_pending_restore(saved);
    observe_vertex(&m,0,0);
    CHECK(r.calls == 1 && r.user == &r && r.machine == &m && r.clock == m.cpu.icount);
    CHECK(r.model == 0x1234 && r.bank == 0x8123);
    CHECK(r.position[0] == -5 && r.position[1] == 18 && r.position[2] == -27);
    free(saved);
    observe_pose_set(NULL,NULL);
}

static void invoke(uint16_t ip)
{
    m.cpu.ip=ip;
    saved_machine=m; memcpy(saved_memory,memory,MEM_SIZE);
    CHECK(hook(ip)(&m)==0);
    CHECK(!memcmp(&m,&saved_machine,sizeof m));
    CHECK(!memcmp(memory,saved_memory,MEM_SIZE));
}

static void exercise(uint16_t page, uint16_t origin, int profile, int span_rows, int all)
{
    setup(page,origin,profile);
    const int spans=span_rows!=0, x0=spans?0:3, y0=spans?0:2;
    const int w=spans?320:99, h=spans?(span_rows>200?200:span_rows):3;
    m.cpu.r[R_AX]=(uint16_t)(spans?0:x0);
    m.cpu.r[R_BX]=(uint16_t)(spans?0x200:y0);
    m.cpu.r[R_CX]=(uint16_t)(spans?span_rows-1:x0+w-1);
    m.cpu.r[R_DX]=(uint16_t)(spans?2:y0+h-1);
    for (int y=0;y<h;y++) for (int x=0;x<w;x++)
        before_pixels[y*w+x]=memory[phys(page,(uint16_t)(origin+320*(y+y0)+x+x0))];
    invoke(spans?0x01D3:0x01B5);
    CHECK(nrecords==1 && records[0].kind==(spans?'Q':'N'));
    if (spans) {
        CHECK(records[0].n==6+2*span_rows && records[0].v[3]==span_rows);
        CHECK(records[0].v[4+2*span_rows]==page && records[0].v[5+2*span_rows]==origin);
    }
    for (int y=0;y<h;y++) for (int x=0;x<w;x++)
        if (all>=0 && (all || x==0 || x==31 || x==63 || x==64 || x==w-1))
            memory[phys(page,(uint16_t)(origin+320*(y+y0)+x+x0))]^=0xFF;
    m.cpu.r[R_AX]=0x7F00;
    invoke(0x01BA);
    CHECK(nrecords==3 && records[1].kind=='n' && records[2].kind=='K');
    CHECK(records[2].n==1 && records[2].v[0]==0x7F);
    CHECK(records[1].v[0]==page && records[1].v[1]==0);
    int count=0;
    for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
        const uint16_t at=(uint16_t)(origin+320*(y+y0)+x+x0);
        const uint8_t now=memory[phys(page,at)], old=before_pixels[y*w+x];
        if (now==old || count>=2000) continue;
        const int k=3+4*count++;
        CHECK(records[1].v[k]==at);
        CHECK(records[1].v[k+1]==((x+x0)|((y+y0)<<16)));
        CHECK(records[1].v[k+2]==now && records[1].v[k+3]==old);
    }
    CHECK(records[1].v[2]==count && records[1].n==3+4*count);
}

/* no_pixels: the line and the span fill are told as before, and nothing follows them. */
static void exercise_no_pixels(void)
{
    static const f117_observer obs = { .prim = capture, .no_pixels = 1 };
    for (int spans=0;spans<2;spans++) {
        setup(0xA000,0,0);
        observe_set(&obs);
        m.cpu.r[R_AX]=3; m.cpu.r[R_BX]=spans?0x200:2; m.cpu.r[R_CX]=101; m.cpu.r[R_DX]=4;
        invoke(spans?0x01D3:0x01B5);
        CHECK(nrecords==1 && records[0].kind==(spans?'Q':'N'));
        for (unsigned i=0;i<64000;i++) memory[0xA0000+i]^=0xFF;
        m.cpu.r[R_AX]=0x7F00;
        invoke(0x01BA);
        CHECK(nrecords==2 && records[1].kind=='K');
    }
}

/* A filled polygon's rows: their bytes before and after the fill, or the rows' places alone. */
static void exercise_fill_rows(void)
{
    static const f117_observer obs = { .prim = capture, .no_pixels = 1 };
    for (int alone=0;alone<2;alone++) {
        setup(0xA000,0,0);
        if (alone) observe_set(&obs);
        const uint16_t ds=m.cpu.seg[S_DS];
        m.cpu.seg[S_ES]=0xA000; m.cpu.r[R_AX]=7;
        word(ds,0x9160,10);                                 /* one row, 20 to 29, then the end */
        word(ds,0x89DC + 20,20); word(ds,0x8D9E + 20,29);
        word(ds,0x89DC + 22,0x7FFF); word(ds,0x8D9E + 22,0x8001);
        word(ds,0x85FA,0); word(ds,0x85FE,319); word(ds,0x861C + 20,3200);
        uint8_t old[10]; memcpy(old,memory+0xA0000+3220,10);
        CHECK(hook_at(0x1377,0x005E)(&m)==0);
        CHECK(nrecords==2 && records[0].kind=='R' && records[1].kind=='b');
        CHECK(records[1].n==(alone?5:15) && records[1].v[0]==10 && records[1].v[1]==20 && records[1].v[2]==10 && records[1].v[3]==0xA000 && records[1].v[4]==3220);
        for (int i=0;i<10 && !alone;i++) CHECK(records[1].v[5+i]==old[i]);
        for (int i=0;i<10;i++) memory[0xA0000+3220+i]^=0xFF;
        m.cpu.r[R_AX]=0x7F00;
        invoke(0x01BA);
        CHECK(nrecords==(alone?3:4) && records[nrecords-1].kind=='K');
        if (!alone) { CHECK(records[2].kind=='a' && records[2].n==15); for (int i=0;i<10;i++) CHECK(records[2].v[5+i]==(old[i]^0xFF)); }
    }
}

/* A line's capture kept aside and put back while another waits: its own pixels come out. */
static void exercise_pending_capture(void)
{
    void *saved=malloc(observe_pending_size()), *none=malloc(observe_pending_size());
    if (!saved || !none) abort();
    setup(0xA000,0,0);
    observe_pending_save(none);
    m.cpu.r[R_AX]=3; m.cpu.r[R_BX]=2; m.cpu.r[R_CX]=101; m.cpu.r[R_DX]=4;
    for (int y=0;y<3;y++) for (int x=0;x<99;x++) before_pixels[y*99+x]=memory[0xA0000+320*(y+2)+x+3];
    invoke(0x01B5);
    observe_pending_save(saved);
    observe_pending_restore(none);                         /* nothing waits: nothing is told */
    m.cpu.r[R_AX]=0x7F00;
    invoke(0x01BA);
    CHECK(nrecords==2 && records[1].kind=='K');
    for (unsigned i=0;i<64000;i++) memory[0xA0000+i]^=0xFF;
    m.cpu.r[R_AX]=0; m.cpu.r[R_BX]=90; m.cpu.r[R_CX]=319; m.cpu.r[R_DX]=99;
    nrecords=0;
    invoke(0x01B5);                                        /* another line waits ... */
    observe_pending_restore(saved);                        /* ... and the first takes its place */
    m.cpu.r[R_AX]=0x7F00;
    invoke(0x01BA);
    CHECK(nrecords==3 && records[1].kind=='n' && records[1].v[2]==3*99);
    for (int k=0;k<3*99;k++) CHECK(records[1].v[3+4*k+3]==before_pixels[k] && records[1].v[3+4*k+2]==(before_pixels[k]^0xFF));
    free(saved); free(none);
}

int main(int argc,char **argv)
{
    observe_register();
    if (argc==2 && !strcmp(argv[1],"--bench")) {
        collecting=0; setup(0xA000,0,1); collecting=0;
        m.cpu.r[R_AX]=0; m.cpu.r[R_BX]=0x200; m.cpu.r[R_CX]=199;
        const clock_t began=clock();
        for (int k=0;k<1000;k++) { m.cpu.ip=0x01D3; hook(0x01D3)(&m); hook(0x01BA)(&m); }
        printf("span snapshot/unchanged flush: 1000 pairs, %.6f seconds\n",(double)(clock()-began)/CLOCKS_PER_SEC);
        return 0;
    }
    for (int profile=0;profile<2;profile++) {
        exercise(0xA000,0,profile,0,0);
        exercise(0x4000,0xFFF8,profile,0,0);
        exercise(0xFFFF,8,profile,200,0);
        exercise(0xFFFF,0xFFF8,profile,200,1);
        exercise(0xA000,0,profile,200,-1);
        exercise(0xA000,0,profile,220,0);
    }
    exercise_pose_pending_isolation();
    exercise_no_pixels();
    exercise_pending_capture();
    exercise_fill_rows();
    if (failures) return 1;
    puts("observer rows: ordered deltas, truncation, segment/physical wrap and both timing profiles pass");
    return 0;
}
