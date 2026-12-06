/* Speculative execution must write only the copy and reject host DOS calls,
 * including a call chained through the native callback stub. */
#include "rerun.h"
#include "observe.h"
#include "timing386.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static machine_t m, before;
static uint8_t memory[MEM_SIZE], saved[MEM_SIZE];
static rerun_snap snap;
static rerun_list list;
static int sounds;
static void speaker(void *u, uint64_t clock) { (void)u; (void)clock; sounds++; }
static const machine_t *g_coll_real;
static int g_coll_begin, g_coll_end, g_coll_exec, g_coll_wrong;
#ifdef _WIN32
static int copy_thread_started;
static void observe_copy_thread_start(void) { copy_thread_started = 1; }
#endif
static int terrain_seen, terrain_bad, terrain_orig, terrain_extra;
static const uint16_t terrain_args[8]={0x2345,0x6789,0x1111,0x000E,0x2222,0x000C,24,0};
static int terrain_exec(void *u,machine_t *copy,unsigned k)
{
    (void)u;
    if(k==1) {
        const unsigned base=(unsigned)copy->cpu.seg[S_SS]<<4;
        for(int i=0;i<8;i++) {
            const uint16_t at=(uint16_t)(copy->cpu.r[R_SP]+2+2*i);
            const uint16_t got=copy->mem[base+at] | (uint16_t)copy->mem[base+(uint16_t)(at+1)]<<8;
            if(i==1) {                            /* the pitch: the game's own call keeps it, the extra walks force it level */
                if(got==terrain_args[1])terrain_orig++; else if(got==0)terrain_extra++; else terrain_bad++;
            } else if(got!=terrain_args[i])terrain_bad++;
        }
        terrain_seen++;
    }
    return 0;
}
static void coll_begin(void *u) { (void)u; g_coll_begin++; }
static void coll_end(void *u) { (void)u; g_coll_end++; }
static int coll_exec(void *u, machine_t *cm, unsigned k)
{
    (void)u; (void)k;
    g_coll_exec++;
    if (cm == g_coll_real || cm->cpu.user == g_coll_real) g_coll_wrong++;       /* the real machine must never be handed over */
    return 0;
}

static void hud_word(uint16_t at, uint16_t value)
{
    memory[(((unsigned)m.cpu.seg[S_SS] << 4) + at) & 0xFFFFF] = (uint8_t)value;
    memory[(((unsigned)m.cpu.seg[S_SS] << 4) + (uint16_t)(at + 1)) & 0xFFFFF] = (uint8_t)(value >> 8);
}
static void hud_ds_word(uint16_t at, uint16_t value)
{
    const unsigned base = (unsigned)m.cpu.seg[S_DS] << 4;
    memory[(base + at) & 0xFFFFF] = (uint8_t)value;
    memory[(base + (uint16_t)(at + 1)) & 0xFFFFF] = (uint8_t)(value >> 8);
}

static int hud_sources(void)
{
    /* Original ABI fixtures: direct lock markers, nested detection labels,
     * and frameless diamonds. Include a wrapped stack and unrelated lines. */
    static const unsigned cases[][4] = {
        {0xB1D6,0xA481,0,0xA335}, {0xB1D6,0xA9F4,0,0xA9DD},
        {0xB228,0xAB7A,0,0xAADF}, {0xB228,0xAE22,0,0xADDF},
        {0xB239,0xB535,0xA510,0xA4ED}, {0xB249,0xB535,0xAD47,0xAD26},
        {0xB277,0xB535,0xB024,0xB00B}, {0xB0E4,0xA4CB,0,0xA4BE},
        {0xB100,0xAF7A,0,0xAE8D}, {0xB138,0xAFF6,0,0xAFE9},
        {0xB1D6,0x9F23,0,0}, /* weapon-in-flight box: separate switch */
        {0xAE40,0,0,0},       /* bottom-edge impact fallback */
        {0xAF45,0,0,0}        /* fixed steering bracket */
    };
    for (int wrap = 0; wrap < 2; wrap++) for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        memset(&m, 0, sizeof m); memset(memory, 0, sizeof memory);
        m.mem = memory; m.cpu.seg[S_SS] = 0x2000;
        m.cpu.r[R_SP] = wrap ? 0xFFF0 : 0x100;
        m.exec_hook_n = 1; m.exec_hook[0].cs = 0x3000; m.exec_hook[0].ip = 0x1450;
        const uint16_t at = (uint16_t)(m.cpu.r[R_SP] + 12);
        hud_word(at, 0x8868); hud_word((uint16_t)(at + 2), 0x3000);
        hud_word((uint16_t)(at + 18), 90); hud_word((uint16_t)(at + 20), 0);
        hud_word((uint16_t)(at + 22), wrap ? 99 : 48);
        hud_word((uint16_t)(at + 24), wrap ? 220 : 271);
        hud_word((uint16_t)(at + 26), wrap ? 30 : 15);
        hud_word((uint16_t)(at + 28), 0x300); hud_word((uint16_t)(at + 30), (uint16_t)cases[k][0]);
        hud_word(0x302, (uint16_t)cases[k][1]); hud_word(0x300, 0x400); hud_word(0x402, (uint16_t)cases[k][2]);
        hud_word((uint16_t)(at + 40), (uint16_t)cases[k][1]);
        for (unsigned j = 0; j < 4; j++) hud_word((uint16_t)(at + 32 + 2 * j), (uint16_t)(122 - j));
        before = m; memcpy(saved, memory, MEM_SIZE);
        int raw[4]; unsigned ret;
        CHECK(rerun_hud_line_source(&m, raw, &ret) == cases[k][3]);
        CHECK(ret == cases[k][0]);
        for (unsigned j = 0; j < 4; j++) CHECK(raw[j] == (int)(122 - j));
        CHECK(!memcmp(&m, &before, sizeof m) && !memcmp(memory, saved, MEM_SIZE));
        if (cases[k][3]) {
            /* Capture the point at B5DC, then read its geometry later. A
             * simple camera gives the known fractional centre (160.5,52.5). */
            m.cpu.seg[S_DS] = 0x1000;
            hud_word(m.cpu.r[R_SP], (uint16_t)cases[k][3]);
            hud_word((uint16_t)(m.cpu.r[R_SP]+2),10);
            hud_word((uint16_t)(m.cpu.r[R_SP]+4),0);
            hud_word((uint16_t)(m.cpu.r[R_SP]+6),0);
            hud_ds_word(0xC058,0x10); hud_ds_word(0x7B2C,8192);
            hud_ds_word(0x4A10,122); hud_ds_word(0x4A18,79);
            hud_ds_word(0x3D94,2);
            hud_ds_word(0xC0AA,4);
            m.cpu.r[R_BP] = 0x500;
            hud_word(0x4DA,6); /* frame's beacon target, distinct from selected target */
            unsigned target_key = 0;
            switch (cases[k][3]) {
            case 0xA335: case 0xA4BE: case 0xA9DD: case 0xAE8D: case 0xAFE9: target_key = 3; break;
            case 0xA4ED: target_key = 5; break;
            case 0xB00B: target_key = 7; break;
            }
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_view(&m);
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
            /* Models and the target-camera display can replace 7B28 after
             * the forward scene. That later matrix must not move its HUD. */
            hud_ds_word(0x7B28,12000);
            hud_ds_word(0x4070,0x7777);
            hud_word((uint16_t)(m.cpu.r[R_SP]+2),0x7777);
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_view(&m); /* the MFD's own later sky pass */
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
            hud_word((uint16_t)(m.cpu.r[R_SP]+2),10);
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_project(&m);
            const int32_t line[7]={74,63,75,64,0,0xA000,4848}; int32_t record[INTERP_MARKER_WORDS];
            CHECK(rerun_hud_marker_record(&m,line,record));
            CHECK(!memcmp(record,line,sizeof line) && record[7] == (int32_t)cases[k][3]);
            CHECK(record[8] == 160*65536+32768 && record[9] == 52*65536+32768);
            CHECK(record[10] == 122 && record[11] == 79 && record[16] == (int32_t)(target_key << 2 | 2));
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
            /* The compact scene camera already halves the perspective
             * displacement (here by doubling depth). Do not halve it again. */
            hud_ds_word(0x7B28,4096); hud_ds_word(0x7B2C,16384);
            memory[0x10000+0x294B]=1;
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_view(&m);
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
            hud_ds_word(0x7B28,12000); /* subsequent MFD setup */
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_project(&m);
            CHECK(rerun_hud_marker_record(&m,line,record));
            CHECK(record[8] == 224*65536+32768 && record[9] == 60*65536+32768 && record[16] == (int32_t)(target_key << 2 | 3));
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
            if (cases[k][3] == 0xAADF || cases[k][3] == 0xAD26) {
                hud_ds_word(0xDEFC,1);
                hud_ds_word(0x3D92,0);
                hud_ds_word(0xC0AA,0xFFFF);
                hud_ds_word(0xC172,10*32);
                hud_ds_word(0xC176,20); /* fractional motion within coarse y=0 */
                hud_ds_word(0x7B28,4096);
                hud_ds_word(0x7B34,4096);
                rerun_hud_marker_view(&m);
                before=m; memcpy(saved,memory,MEM_SIZE);
                rerun_hud_marker_project(&m);
                CHECK(rerun_hud_marker_record(&m,line,record));
                CHECK(record[8] == 228*65536+32768 && record[16] == (1 << 2 | 3));
                CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
                hud_ds_word(0xC176,32); /* stale motion doesn't match the call */
                rerun_hud_marker_project(&m);
                CHECK(rerun_hud_marker_record(&m,line,record));
                CHECK(record[8] == 224*65536+32768);
            }
            /* Unsupported views retain their original fine mirror rather
             * than suppressing it using a stale forward camera. */
            hud_ds_word(0xC0A6,0x87);
            before=m; memcpy(saved,memory,MEM_SIZE);
            rerun_hud_marker_view(&m); rerun_hud_marker_project(&m);
            CHECK(!rerun_hud_marker_record(&m,line,record));
            CHECK(!memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
        }
        hud_word((uint16_t)(at + 22), 47); /* a coincidental return pair is insufficient */
        CHECK(!rerun_hud_line_source(&m, raw, &ret));
        hud_word((uint16_t)(at + 22), wrap ? 99 : 48);
        hud_word((uint16_t)(at + 2), 0x3001); /* same return, wrong program */
        CHECK(!rerun_hud_line_source(&m, raw, &ret));
    }
    return 0;
}

int main(void)
{
    CHECK(!hud_sources());
    const uint8_t vectors[] = { 0x21, 0xE3, 0x20 };
    f117_observer obs = {0};
    for (int profile = 0; profile < 2; profile++) for (int k = 0; k < 3; k++) {
        memset(&m, 0, sizeof m);
        memset(memory, 0, sizeof memory);
        cpu_init(&m.cpu, memory);
        m.mem = memory; m.ips = profile ? MACHINE_386_IPS : MACHINE_DEFAULT_IPS;
        m.cpu.user = &m;
        if (profile) t386_enable(&m.cpu, T386_MEM_CACHED, 0xA0000, 0x20000, 32);
        m.cpu.io_write = pc_io_write; m.cpu.io_read = pc_io_read; m.cpu.int_hook = dos_int_hook;
        pc_reset(&m);
        m.cpu.seg[S_CS] = 0x1000; m.cpu.ip = 0; m.cpu.icount = 100;
        m.hooks.speaker = speaker;
        /* mov byte [0200],55; mov al,3; out 61,al; mov ah,40; int vec */
        const uint8_t code[] = {0xC6,0x06,0x00,0x02,0x55,0xB0,3,0xE6,0x61,0xB4,0x40,0xCD,vectors[k]};
        memcpy(memory + 0x10000, code, sizeof code);
        observe_set(&obs);
        rerun_snap_take(&snap, &m);
        before = m; memcpy(saved, memory, MEM_SIZE);
        const uint64_t checks = list.checks, blocked = list.blocked;
        CHECK(!rerun_draw(&snap, NULL, 0, &list, 1));
        CHECK(list.insn > 0 && list.checks == checks + 1 && list.blocked == blocked + 1 && !list.changed);
        CHECK(!memcmp(&m, &before, sizeof m) && !memcmp(memory, saved, MEM_SIZE));
        CHECK(!sounds && g_f117_observer == &obs);
    }
    {   /* a collector sees the copy's machine, is begun and ended once, and the real machine stays byte for byte as it was */
        memset(&m, 0, sizeof m);
        memset(memory, 0, sizeof memory);
        cpu_init(&m.cpu, memory);
        m.mem = memory; m.ips = MACHINE_DEFAULT_IPS;
        m.cpu.user = &m;
        m.cpu.io_write = pc_io_write; m.cpu.io_read = pc_io_read; m.cpu.int_hook = dos_int_hook;
        pc_reset(&m);
        m.cpu.seg[S_CS] = 0x1000; m.cpu.ip = 0; m.cpu.icount = 100;
        const uint8_t code[] = {0xC6,0x06,0x00,0x02,0x55,0xB0,3,0xE6,0x61,0xB4,0x40,0xCD,0x21};
        memcpy(memory + 0x10000, code, sizeof code);
        m.exec_hook_n = 1; m.exec_hook[0].cs = 0x1000; m.exec_hook[0].ip = 5;      /* at the `mov al, 3` */
        observe_set(&obs);
        rerun_snap_take(&snap, &m);
        before = m; memcpy(saved, memory, MEM_SIZE);
        g_coll_real = &m; g_coll_begin = g_coll_end = g_coll_exec = g_coll_wrong = 0;
        const rerun_collector coll = { coll_begin, coll_exec, coll_end, NULL };
        rerun_set_collector(&coll);
        rerun_draw(&snap, NULL, 0, &list, 1);
        CHECK(g_coll_begin == 1 && g_coll_end == 1 && g_coll_exec == 1 && !g_coll_wrong);
        CHECK(!list.changed && !memcmp(&m, &before, sizeof m) && !memcmp(memory, saved, MEM_SIZE));
#ifdef _WIN32
        /* With precise HUD markers enabled, the copy's exec-hook wrapper
         * must still reach the collector when the job moves to its worker. */
        CHECK(rerun_hud_markers_precise());
        CHECK(_putenv_s("F117_COPY_THREAD", "1") == 0);
        rerun_set_thread_init(observe_copy_thread_start);
        g_coll_begin = g_coll_end = g_coll_exec = g_coll_wrong = 0;
        CHECK(rerun_begin(&snap, NULL, 0, &list, 1));
        CHECK(rerun_step_scene(~0ull));
        CHECK(copy_thread_started);
        CHECK(g_coll_begin == 1 && g_coll_end == 1 && g_coll_exec == 1 && !g_coll_wrong);
        CHECK(!list.changed && !memcmp(&m, &before, sizeof m) && !memcmp(memory, saved, MEM_SIZE));
#endif
        rerun_set_collector(NULL);
        g_coll_exec = 0;                                       /* with no collector the copy's hook reaches nobody */
        rerun_draw(&snap, NULL, 0, &list, 1);
        CHECK(!g_coll_exec && !list.changed);
    }
    /* The extra terrain call must forward the camera longs as well as the
     * angles. A tiny guest callee exposes both the added and original call,
     * including a stack that wraps at 64 KiB. The real machine stays intact. */
#ifdef _WIN32
    _putenv_s("F117_WIDE_VIEW","180");_putenv_s("F117_WIDE_SCENERY","3");_putenv_s("F117_FAR_WALKER","1");   /* this test drives the extra terrain walks (the legacy path); the native far scenery is checked against the game by F117_NATIVE_CHECK */
#else
    setenv("F117_WIDE_VIEW","180",1);setenv("F117_WIDE_SCENERY","3",1);setenv("F117_FAR_WALKER","1",1);
#endif
    rerun_set_wide(180);
    for(int variant=0;variant<4;variant++) {
        const int wrap=variant&1, populated_off=variant>>1;
        memset(&m,0,sizeof m);memset(memory,0,sizeof memory);
        cpu_init(&m.cpu,memory);m.mem=memory;m.ips=MACHINE_DEFAULT_IPS;m.cpu.user=&m;
        m.cpu.io_write=pc_io_write;m.cpu.io_read=pc_io_read;m.cpu.int_hook=dos_int_hook;pc_reset(&m);
        m.cpu.seg[S_CS]=0x1000;m.cpu.seg[S_DS]=0x2000;m.cpu.seg[S_SS]=0x3000;
        m.cpu.ip=0x1450;m.cpu.r[R_SP]=wrap ? 8 : 0xF000;m.cpu.icount=100;
        CHECK(EXEC_HOOKS_MAX >= EXEC_HOOKS_LIVE_MAX + 2);
        m.exec_hook_n=EXEC_HOOKS_LIVE_MAX;
        for(unsigned k=2;k<m.exec_hook_n;k++){m.exec_hook[k].cs=0x2000;m.exec_hook[k].ip=(uint16_t)(0x100+k);}
        m.exec_hook[0].cs=m.exec_hook[1].cs=0x1000;
        m.exec_hook[0].ip=0x1450;m.exec_hook[1].ip=0x04E7;
        unsigned at=0x11450;
        for(int i=7;i>=0;i--) {memory[at++]=0x68;memory[at++]=(uint8_t)terrain_args[i];memory[at++]=(uint8_t)(terrain_args[i]>>8);}
        memory[at++]=0xE8;const uint16_t rel=(uint16_t)(0x104E6-(at+2));memory[at++]=(uint8_t)rel;memory[at++]=(uint8_t)(rel>>8);
        const uint8_t end[]={0x83,0xC4,0x10,0xB4,0x40,0xCD,0x21};memcpy(memory+at,end,sizeof end);
        memory[0x104E6]=0x90;memory[0x104E7]=0xC3;
        for(int ring=1;ring<=4;ring++){memory[0x20000+0x04FA+2*ring]=1;memory[0x20000+0x04FA+2*ring+1]=0;}   /* every ring enabled, as in a flight */
        {   /* a populated terrain map: map sizes, every cell tile 1 on every ring, and one object in tile 1 of each ring */
            static const uint16_t size[5]={256,256,64,16,8};
            for(int level=1;level<=4;level++){memory[0x20000+0x506+2*level]=(uint8_t)size[level];memory[0x20000+0x506+2*level+1]=(uint8_t)(size[level]>>8);}
            memset(memory+0x20000+0xB03C,1,64);memset(memory+0x20000+0x9F98,1,256);        /* levels 4 and 3 */
            memset(memory+0x20000+0x9D40,1,32);memset(memory+0x20000+0x9B38,1,32);memset(memory+0x20000+0x9934,1,32);   /* the blocks of parent 0 and 1 */
            for(int ring=1;ring<=4;ring++)memory[0x20000+0x061E + 2*(ring*32+1)]=1;
            if(populated_off)for(int ring=1;ring<=4;ring++)memory[0x20000+0x061E + 2*(ring*32+1)]=0;
        }
        rerun_snap_take(&snap,&m);before=m;memcpy(saved,memory,MEM_SIZE);
        terrain_seen=terrain_bad=terrain_orig=terrain_extra=0;
        rerun_set_distance(1<<22);
        const rerun_collector terrain={NULL,terrain_exec,NULL,NULL};rerun_set_collector(&terrain);
        CHECK(!rerun_draw(&snap,NULL,0,&list,1));rerun_set_collector(NULL);
        /* the game's own walk once, then every ring out to the 16-bit limit: 224 cells (15 x 15 less the viewer's own) in passes of nine, 25 a ring */
        CHECK(terrain_orig==1 && !terrain_bad);
        if(populated_off) CHECK(terrain_extra==0);          /* a map with no objects: nothing for an extra walk to draw (and no ghost tile 0 outside it) */
        else CHECK(terrain_extra>=4 && terrain_extra<1000);  /* every ring walks the cells it has objects in, in passes of nine; the coarse-scale pass adds its own */
        CHECK(!list.changed && !memcmp(&m,&before,sizeof m) && !memcmp(memory,saved,MEM_SIZE));
    }
    observe_set(NULL); rerun_snap_free(&snap); rerun_list_free(&list);
    puts("rerun: private memory/devices, silent hooks, blocked DOS, restored observer and the collector's copy-only hooks pass");
    return 0;
}
