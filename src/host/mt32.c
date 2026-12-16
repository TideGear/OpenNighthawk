#include "mt32.h"
#include "midistream.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*mt32_note_to)(const char *text);

#ifdef F117R_HAS_MT32EMU
#define MT32EMU_API_TYPE 1
#include <mt32emu/mt32emu.h>
struct mt32 { mt32emu_context context; midistream input; int failed; };

static mt32emu_report_handler_version MT32EMU_C_CALL report_version(mt32emu_report_handler_i i) { (void)i; return MT32EMU_REPORT_HANDLER_VERSION_0; }
static void MT32EMU_C_CALL report_lcd(void *instance, const char *message)
{
    char text[128];
    (void)instance;
    snprintf(text, sizeof text, "WRITE-LCD: %s\n", message);      /* Munt's own words */
    if (mt32_note_to) mt32_note_to(text); else fputs(text, stdout);
}

mt32_t *mt32_create(const char *control, const char *pcm, unsigned rate,
                    char *error, size_t error_size)
{
    mt32_t *s = (mt32_t *)calloc(1, sizeof *s);
    static mt32emu_report_handler_i_v0 handler;                    /* the callbacks left out keep Munt's own behaviour */
    handler.getVersionID = report_version; handler.showLCDMessage = report_lcd;
    mt32emu_report_handler_i report;
    report.v0 = &handler;
    int code = MT32EMU_RC_FAILED;
    if (!s) goto failed;
    s->context = mt32emu_create_context(report, NULL);
    if (!s->context) goto failed;
    if (!control || !pcm || !rate) { code = MT32EMU_RC_MISSING_ROMS; goto failed; }
    code = mt32emu_add_rom_file(s->context, control);
    if (code != MT32EMU_RC_ADDED_CONTROL_ROM) goto failed;
    code = mt32emu_add_rom_file(s->context, pcm);
    if (code != MT32EMU_RC_ADDED_PCM_ROM) goto failed;
    mt32emu_set_stereo_output_samplerate(s->context, rate);
    code = mt32emu_open_synth(s->context);
    if (code != MT32EMU_RC_OK) goto failed;
    midistream_init(&s->input);
    if (error && error_size) error[0] = 0;
    return s;
failed:
    if (error && error_size) snprintf(error, error_size, "Munt could not load the control/PCM ROM pair (code %d)", code);
    mt32_destroy(s);
    return NULL;
}

void mt32_destroy(mt32_t *s)
{
    if (s) { if (s->context) mt32emu_free_context(s->context); free(s); }
}

static void send(void *user, const uint8_t *message, size_t length)
{
    mt32_t *s = (mt32_t *)user;
    mt32emu_return_code code;
    if (message[0] == 0xf0)
        code = mt32emu_play_sysex(s->context, message, (mt32emu_bit32u)length);
    else {
        uint32_t word = message[0];
        for (size_t i = 1; i < length && i < 3; ++i) word |= (uint32_t)message[i] << (8 * i);
        code = mt32emu_play_msg(s->context, word);
    }
    if (code != MT32EMU_RC_OK) {
        s->failed = 1;
        fprintf(stderr, "Munt rejected a MIDI message (code %d)\n", code);
    }
}

int mt32_message(mt32_t *s, const uint8_t *msg, size_t len)
{
    send(s, msg, len);
    return !s->failed;
}

int mt32_byte(mt32_t *s, uint8_t byte)
{
    unsigned long dropped = s->input.dropped;
    midistream_byte(&s->input, byte, send, s);
    if (s->input.dropped != dropped) {
        s->failed = 1;
        fprintf(stderr, "Munt MIDI SysEx exceeds the input buffer\n");
    }
    return !s->failed;
}
void mt32_render(mt32_t *s, int16_t *stereo, unsigned frames)
{ mt32emu_render_bit16s(s->context, stereo, frames); }

int mt32_find_roms(const char *const *files, int n, const char **control, const char **pcm,
                   char *description, size_t description_size)
{
    static const char *const CONTROLS[][2] = {
        { "ctrl_mt32_1_07", "pcm_mt32" }, { "ctrl_mt32_1_06", "pcm_mt32" }, { "ctrl_mt32_1_05", "pcm_mt32" },
        { "ctrl_mt32_1_04", "pcm_mt32" }, { "ctrl_mt32_bluer", "pcm_mt32" }, { "ctrl_mt32_2_07", "pcm_mt32" },
        { "ctrl_mt32_2_06", "pcm_mt32" }, { "ctrl_mt32_2_04", "pcm_mt32" }, { "ctrl_mt32_2_03", "pcm_mt32" },
        { "ctrl_cm32l_1_02", "pcm_cm32l" }, { "ctrl_cm32l_1_00", "pcm_cm32l" }, { "ctrl_cm32ln_1_00", "pcm_cm32l" } };
    const int kinds = (int)(sizeof CONTROLS / sizeof CONTROLS[0]);
    const char *ctrl_at[sizeof CONTROLS / sizeof CONTROLS[0]] = { NULL }, *ctrl_desc[sizeof CONTROLS / sizeof CONTROLS[0]] = { NULL };
    const char *pcm_mt32 = NULL, *pcm_cm32l = NULL;
    for (int i = 0; i < n; i++) {
        mt32emu_rom_info info;
        memset(&info, 0, sizeof info);
        if (mt32emu_identify_rom_file(&info, files[i], NULL) != MT32EMU_RC_OK) continue;
        if (info.control_rom_id)
            for (int k = 0; k < kinds; k++)
                if (!strcmp(info.control_rom_id, CONTROLS[k][0]) && !ctrl_at[k]) {
                    ctrl_at[k] = files[i]; ctrl_desc[k] = info.control_rom_description;
                }
        if (info.pcm_rom_id && !strcmp(info.pcm_rom_id, "pcm_mt32") && !pcm_mt32) pcm_mt32 = files[i];
        if (info.pcm_rom_id && !strcmp(info.pcm_rom_id, "pcm_cm32l") && !pcm_cm32l) pcm_cm32l = files[i];
    }
    for (int k = 0; k < kinds; k++) {
        const char *p = !strcmp(CONTROLS[k][1], "pcm_mt32") ? pcm_mt32 : pcm_cm32l;
        if (ctrl_at[k] && p) {
            *control = ctrl_at[k];
            *pcm = p;
            if (description && description_size) snprintf(description, description_size, "%s", ctrl_desc[k] ? ctrl_desc[k] : CONTROLS[k][0]);
            return 1;
        }
    }
    return 0;
}
#else
struct mt32 { int unused; };
int mt32_message(mt32_t *s, const uint8_t *msg, size_t len)
{ (void)s; (void)msg; (void)len; return 1; }
mt32_t *mt32_create(const char *control, const char *pcm, unsigned rate,
                    char *error, size_t error_size)
{
    (void)control; (void)pcm; (void)rate;
    if (error && error_size) snprintf(error, error_size, "This build has no Munt support; enable F117R_WITH_MT32EMU");
    return NULL;
}
void mt32_destroy(mt32_t *s) { (void)s; }
int mt32_byte(mt32_t *s, uint8_t byte) { (void)s; (void)byte; return 1; }
void mt32_render(mt32_t *s, int16_t *stereo, unsigned frames)
{ (void)s; memset(stereo, 0, frames * 2 * sizeof *stereo); }
int mt32_find_roms(const char *const *files, int n, const char **control, const char **pcm,
                   char *description, size_t description_size)
{
    (void)files; (void)n; (void)control; (void)pcm; (void)description; (void)description_size;
    return 0;
}
#endif
