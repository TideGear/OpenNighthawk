/* settings.c - the in-game settings menu (see settings.h). */
#include "settings.h"

#include "config.h"
#include "font8x16.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const C_PRESENTATION[] = { "original", "remastered", NULL };
static const char *const C_FIXES[] = { "original", "recommended", "custom", NULL };
/* R115 (owner, 18 Dec 2026): the PC of the era sets the pace while no fix holds it (D1REAL off): a clock of this machine tuned to 86Box's
 * processor on the parked jet (docs/speed-sweep.md, "Era PC clocks"); Modern leaves the Advanced machine clock in charge. */
static const char *const C_ERA[] = { "386DX-25", "386DX-33", "386DX-40", "486SX-25", "486DX-33", "Modern", NULL };
static const char *const C_SCALE[] = { "1", "2", "3", "4", "5", "6", NULL };
static const char *const C_REFRESH[] = { "off", "auto", "on", NULL };
static const char *const C_YESNO[] = { "no", "yes", NULL };
static const char *const C_LOOK[] = { "hold", "latch", NULL };
static const char *const C_SPEAKER[] = { "realsound", "pwm", NULL };
static const char *const C_TIMING[] = { "dosbox", "386", NULL };
static const char *const C_SOUND[] = { "ask", "adlib", "roland", "speaker", NULL };
static const char *const C_SOURCE[] = { "default", "mac", "dos", NULL };      /* the hybrid sound policy: the Mac recordings where there are any, or only the DOS drivers */
#ifdef _WIN32
static const char *const C_ROLAND[] = { "munt", "windows", "off", NULL };
#define ROLAND_OFF_AT 2
#define ROLAND_HELP "Munt plays MT-32 music using your ROMs. Windows sends MIDI to a device. Off disables Roland output."
#else
static const char *const C_ROLAND[] = { "munt", "off", NULL };      /* no MIDI output on other systems */
#define ROLAND_OFF_AT 1
#define ROLAND_HELP "Munt plays MT-32 music using your ROMs. Off disables Roland output."
#endif
static const char *const C_HZ[] = { "8", "15", NULL };
static const char *const C_OPL[] = { "dbopl", "nuked", NULL };
static const char *const C_SPEECH[] = { "dac", "dac-levels", "opl", NULL };
static const char *const C_WIDTH[] = { "auto", "1", "2", "3", "4", NULL };
static const char *const C_AGE[] = { "interp", "extrapolate", NULL };
static const char *const C_DEAD[] = { "0", "5", "10", "15", "20", "25", "30", NULL };
static const char *const C_BUTTON[] = { "0", "1", "2", "3", "4", "5", "6", "7", NULL };   /* SDL gamepad order: 0 south, 1 east, 2 west, 3 north */
static const char *const C_ENGINE[] = { "recomp", "interp", NULL };
static const char *const C_PSCALE[] = { "auto", "1", "2", "3", "4", "5", "6", "9", NULL };
static const char *const C_IPS[] = { "9000000", "20000000", "40000000", "60000000", "90000000", NULL };
static const char *const C_DRAW[] = { "original", "near", "far", "maximum", NULL };
static const char *const C_DOTS[] = { "original", "near", "far", "maximum", NULL };
static const char *const C_PICKORD[] = { "exact", "fast", NULL };
static const char *const C_VIEW[] = { "wide", "4:3", NULL };
static const char *const C_DETAIL[] = { "full", "original", NULL };
static const char *const C_FAR_LIGHT[] = { "original", "perspective", NULL };
static const char *const C_MARK_SIZE[] = { "50", "75", "100", "125", "150", "200", "250", "300", NULL };
static const char *const C_MARKER[] = { "triangle", "original", NULL };
static const char *const C_MARK_OUTLINE[] = { "0", "0.25", "0.5", "0.75", "1", "1.5", "2", NULL };
static const char *const C_MARK_OUTLINE_RGB[] = { "000000", "FFFFFF", "FF0000", "FFFF00", "00FF00", "00FFFF", "0000FF", "FF00FF", NULL };   /* black, white, red, yellow, green, cyan, blue, magenta */
static const char *const C_MARK_ANGLE[] = { "20", "25", "30", "35", "40", "45", "50", "55", "60", "70", NULL };
static const char *const C_COLOURBLIND[] = { "off", "protanopia", "deuteranopia", "tritanopia", NULL };
static const char *const C_CRT_STR[] = { "0", "25", "50", "75", "100", NULL };
static const char *const C_CRT_LINES[] = { "200", "240", "400", "480", NULL };
static const char *const C_CRT_BEAM[] = { "sharp", "soft", "bloom", NULL };
static const char *const C_CRT_MASK_TYPE[] = { "aperture", "slot", "shadow", NULL };
static const char *const C_CRT_BRIGHT[] = { "100", "115", "130", "145", NULL };
static const char *const C_CRT_CURVE[] = { "off", "subtle", "medium", NULL };
static const char *const C_SUB_SIZE[] = { "auto", "normal", NULL };
static const char *const C_SUB_POS[] = { "bottom", "top", NULL };
static const char *const C_TERRAIN[] = { "original", "realistic", NULL };
static const char *const C_JOYSTICK[] = { "auto", "yes", "no", NULL };   /* SETUP's joystick question: auto is yes with a controller connected */

/* The folders the Folders screen edits, typed or pasted, and the manual's file. */
static const struct { const char *key, *label; } TEXTS[SETTINGS_TEXTS] = {
    { "data", "Game folder" }, { "mt32-roms", "MT-32 ROM folder" }, { "mac-sounds", "Mac recordings" },
    { "save", "Save folder" }, { "screenshots", "Screenshots folder" }, { "manual", "Manual (a PDF file)" },
    { "mac-graphics-files", "Mac graphics files" },
};
const char *settings_text_label(int i) { return i >= 0 && i < SETTINGS_TEXTS ? TEXTS[i].label : ""; }
const char *settings_text_key(int i) { return i >= 0 && i < SETTINGS_TEXTS ? TEXTS[i].key : ""; }

/* Fullscreen is live (Alt+Enter does the same); the rest are read when the game starts. */
static const char *const C_VOLUME[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "10", "11", "12", "13", "14", "15", "16", "17", "18", "19",
    "20", "21", "22", "23", "24", "25", "26", "27", "28", "29",
    "30", "31", "32", "33", "34", "35", "36", "37", "38", "39",
    "40", "41", "42", "43", "44", "45", "46", "47", "48", "49",
    "50", "51", "52", "53", "54", "55", "56", "57", "58", "59",
    "60", "61", "62", "63", "64", "65", "66", "67", "68", "69",
    "70", "71", "72", "73", "74", "75", "76", "77", "78", "79",
    "80", "81", "82", "83", "84", "85", "86", "87", "88", "89",
    "90", "91", "92", "93", "94", "95", "96", "97", "98", "99",
    "100", NULL
};

/* The volume of one source: 100 is the balanced level, up to twice that. */
static const char *const C_SOURCE_VOLUME[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "10", "11", "12", "13", "14", "15", "16", "17", "18", "19",
    "20", "21", "22", "23", "24", "25", "26", "27", "28", "29",
    "30", "31", "32", "33", "34", "35", "36", "37", "38", "39",
    "40", "41", "42", "43", "44", "45", "46", "47", "48", "49",
    "50", "51", "52", "53", "54", "55", "56", "57", "58", "59",
    "60", "61", "62", "63", "64", "65", "66", "67", "68", "69",
    "70", "71", "72", "73", "74", "75", "76", "77", "78", "79",
    "80", "81", "82", "83", "84", "85", "86", "87", "88", "89",
    "90", "91", "92", "93", "94", "95", "96", "97", "98", "99",
    "100", "101", "102", "103", "104", "105", "106", "107", "108", "109",
    "110", "111", "112", "113", "114", "115", "116", "117", "118", "119",
    "120", "121", "122", "123", "124", "125", "126", "127", "128", "129",
    "130", "131", "132", "133", "134", "135", "136", "137", "138", "139",
    "140", "141", "142", "143", "144", "145", "146", "147", "148", "149",
    "150", "151", "152", "153", "154", "155", "156", "157", "158", "159",
    "160", "161", "162", "163", "164", "165", "166", "167", "168", "169",
    "170", "171", "172", "173", "174", "175", "176", "177", "178", "179",
    "180", "181", "182", "183", "184", "185", "186", "187", "188", "189",
    "190", "191", "192", "193", "194", "195", "196", "197", "198", "199",
    "200", NULL
};

static const setting_def DEFS[] = {
    { "presentation", "Presentation",     C_PRESENTATION, 0, 0 },
    { "fixes",        "Fixes",            C_FIXES,        1, 0 },
    { "terrain-masking", "Terrain masking", C_TERRAIN,    1, 0 },     /* asked by the setup wizard, or once on the first start (docs/terrain-masking.md) */
    { "era-pc",       "PC of the era",    C_ERA,          4, 0 },     /* R115: 486DX-33 unless chosen */
    { "scale",        "Window size",      C_SCALE,        2, 0 },
    { "fullscreen",   "Fullscreen",       C_YESNO,        0, 1 },
    { "speaker",      "Speaker speech",   C_SPEAKER,      0, 0 },
    { "timing",       "Machine speed",    C_TIMING,       0, 0 },
    { "ips",          "Machine clock /s", C_IPS,          3, 0 },     /* instructions a second: the game runs at 60 million, GOG's DOSBox at 9 */
    { "crt",          "CRT scanlines",    C_YESNO,        0, 1 },
    { "crt-scanlines","Scanline strength",C_CRT_STR,      2, 1 },
    { "crt-lines",    "CRT line count",   C_CRT_LINES,    0, 1 },
    { "crt-beam",     "CRT beam shape",   C_CRT_BEAM,     1, 1 },
    { "crt-mask",     "CRT phosphor mask",C_YESNO,        0, 1 },
    { "crt-mask-type","CRT mask style",   C_CRT_MASK_TYPE,0, 1 },
    { "crt-brightness","CRT brightness %",C_CRT_BRIGHT,   1, 1 },
    { "crt-glow",     "CRT glow",         C_YESNO,        0, 1 },
    { "crt-curve",    "CRT curvature",    C_CRT_CURVE,    0, 1 },
    { "colourblind",  "Colour-blind aid", C_COLOURBLIND,  0, 0 },
    { "subtitles",    "Radio subtitles",  C_YESNO,        0, 0 },
    { "subtitle-size", "Subtitle size",   C_SUB_SIZE,     0, 1 },     /* auto: large when it fits, else wrapped smaller; normal: always the small size; applied at once */
    { "subtitle-position", "Subtitle position", C_SUB_POS, 0, 1 },
    { "screenshot-note", "Screenshot message", C_YESNO,   1, 1 },     /* the "Saved ..." note after a screenshot; on unless the file says no */
    { "sound",        "Sound driver",     C_SOUND,        0, 0 },
    { "music-source", "Music from",       C_SOURCE,       0, 0 },
    { "sound-source", "Effects from",     C_SOURCE,       0, 0 },
    { "roland",       "Roland output",    C_ROLAND,       ROLAND_OFF_AT, 0 },
    { "adlib-effects", "AdLib effects",   C_YESNO,        1, 0 },     /* on unless the file says no: the default with Roland */
    { "sim-hz",       "Game steps a sec", C_HZ,           1, 0 },
    { "opl",          "AdLib emulation",  C_OPL,          0, 0 },
    { "adlib-speech", "AdLib speech",     C_SPEECH,       0, 0 },     /* R103: dac (the default) plays the speech as a Sound Blaster would */
    { "master-volume", "Master volume %", C_VOLUME, 50, 1 },
    { "music-volume", "Music volume %", C_VOLUME, 100, 1 },
    { "effects-volume", "Effects volume %", C_VOLUME, 100, 1 },
    { "speech-volume", "Speech volume %", C_VOLUME, 100, 1 },
    { "mac-volume", "Mac recordings %", C_SOURCE_VOLUME, 100, 1 },
    { "mac-only-sounds", "Mac-only sounds", C_YESNO,      0, 1 },     /* owner 16 Dec 2026: the Mac's recordings where DOS is silent; off by default (that evening) */
    { "mac-engine",   "Mac engine",       C_YESNO,        0, 1 },     /* owner 16 Dec 2026: the Mac's engine in place of the DOS one; off by default */
    { "roland-volume", "Roland %", C_SOURCE_VOLUME, 100, 1 },
    { "adlib-volume", "AdLib %", C_SOURCE_VOLUME, 100, 1 },
    { "speaker-volume", "PC speaker %", C_SOURCE_VOLUME, 100, 1 },
    { "no-aspect",    "Ignore 4:3 shape", C_YESNO,        0, 0 },
    { "draw-distance", "Draw distance",   C_DRAW,         0, 1 },     /* Remastered: how far scenery is drawn; applied at once */
    { "dot-distance", "Terrain dots",     C_DOTS,         1, 1 },
    { "model-detail", "Model detail",     C_DETAIL,       0, 1 },     /* Remastered: full (every model at its finest version) or original (by distance); applied at once */
    { "far-light-size", "Far light size", C_FAR_LIGHT,    1, 1 },     /* Remastered: original or perspective (R35: lights and lines beyond the game's reach shrink with distance); applied at once */
    { "map-marker", "Map marker",             C_MARKER,      0, 1 },     /* Remastered: the aircraft on the moving map as a triangle or the original's arrow; applied at once */
    { "map-marker-size", "Map marker size %", C_MARK_SIZE, 2, 1 },     /* Remastered: the aircraft on the moving map; applied at once */
    { "map-marker-angle", "Map marker angle", C_MARK_ANGLE, 4, 1 },
    { "map-marker-outline", "Map marker outline", C_MARK_OUTLINE, 0, 1 },     /* Remastered (R104): the triangle's dark outline in game pixels; applied at once */
    { "map-marker-outline-colour", "Map outline colour", C_MARK_OUTLINE_RGB, 0, 1 },     /* Remastered (R104): RRGGBB, any hex from the file or command line; black by default; applied at once */
    { "remaster-view", "Remastered view", C_VIEW,         0, 1 },     /* Remastered: wide (fills a wide window) or 4:3 (the original's framing); applied at once */
    { "extended-cockpit", "Extended cockpit", C_YESNO,     1, 1 },     /* Remastered: the side views' artwork continued to a wide window's edges (cockpit_ext.h); on by default; applied at once */
    { "mac-palette", "Mac night colours", C_YESNO,       1, 1 },     /* the Macintosh version's darker flight colours at night, dusk and dawn (mac_palette.h); on by default; applied at once */
    { "mac-graphics", "Mac graphics",   C_YESNO,       0, 1 },     /* the Macintosh version's flight graphics, drawn by the player's own copy of it (maclook.h); off by default (owner, 29 Dec 2026); applied at once */
    { "pick-order", "Far object order", C_PICKORD,    0, 1 },     /* Remastered: exact (the game's own order) or fast (cheaper by about 0.65 ms a frame); applied at once */     /* Remastered: how far the small dark ground dots are drawn; applied at once */
    { "present-scale", "Picture detail",  C_PSCALE,       0, 0 },     /* fine pixels per original pixel; auto fits the display */
    { "present-line-width", "Line width",  C_WIDTH,        0, 0 },
    { "present-age",  "Picture delay",    C_AGE,          0, 0 },
    { "joystick",     "Joystick",         C_JOYSTICK,     0, 0 },     /* the answer to SETUP's joystick question */
    { "key-stick",    "Arrow keys fly",   C_YESNO,        1, 0 },     /* with the joystick on, the arrow keys also move the stick */
    { "look",         "Look",             C_LOOK,         0, 0 },     /* a control on a look (the right stick): hold, F1 on release; or latch, like the keys (R117) */
    { "pad-deadzone", "Stick dead zone %", C_DEAD,        0, 0 },
    { "pad-fire1",    "Fire 1 button",    C_BUTTON,       0, 0 },     /* the cannon (the game port's first button) */
    { "pad-fire2",    "Fire 2 button",    C_BUTTON,       1, 0 },     /* the weapon */
    { "pad-invert-x", "Invert stick X",   C_YESNO,        0, 0 },
    { "pad-invert-y", "Invert stick Y",   C_YESNO,        0, 0 },
    { "engine",       "CPU engine",       C_ENGINE,       0, 0 },
    { "vsync",        "VSync",            C_YESNO,        1, 0 },     /* synchronises presentation with display refresh (on by default) */
    { "high-refresh", "High-refresh mode", C_REFRESH, 0, 0 },
    { "low-latency",  "Low-latency copy", C_YESNO,        0, 1 },     /* overlaps next render copy with GPU worker for shorter plan age (opt-in); applied at once */
    { "screen-shake", "Screen shake",     C_YESNO,        1, 1 },     /* Remastered damage jolt matching original CRTC shake (on by default); applied at once */
};
#define NDEFS ((int)(sizeof DEFS / sizeof DEFS[0]))
#define SETTINGS_VISIBLE 10                           /* leave room for the selected setting's description */
#define HELP_LINES 5                                  /* the description under the list: 5 lines of 46 columns (tests/test_settings.c checks every text fits) */

static int changed(const settings_state *s,int i)
{return (s->fixes_edited && !strcmp(DEFS[i].key,"fixes")) || s->value[i]!=s->saved[i] || strcmp(s->custom[i],s->saved_custom[i]);}

const char *settings_description(const char *key)
{
    static const struct { const char *key, *text; } help[] = {
        { "presentation", "Original is the DOS picture. Remastered rebuilds the 3D view at your screen's resolution, with smooth motion." },
        { "fixes", "Original disables repairs. Recommended enables them. Custom uses your choices in Choose fixes." },
        { "terrain-masking", "Realistic: mountains and hills block the view, for both sides. Hide behind them from radars, pilots and missiles; you cannot lock or photograph through them either. Original: everyone sees through them, as in 1991." },
        { "scale", "Sets the starting window size. Picture detail controls how finely the world is drawn." },
        { "fullscreen", "Fills the display with the game. Alt+Enter also switches this immediately." },
        { "vsync", "Synchronises pictures with display refresh. Off can help with VRR displays. Restart to apply." },
        { "high-refresh", "Experimental Remastered GPU mode for 120+ Hz displays. Auto uses it above 65 Hz or with VSync off. Restart to apply." },
        { "low-latency", "Starts the next render copy earlier for shorter plan age, using more CPU headroom." },
        { "screen-shake", "Jolts the Remastered picture on aircraft damage, matching the original hardware shake." },
        { "speaker", "RealSound reconstructs digitized speech. PWM reproduces the original speaker pulses." },
        { "era-pc", "Without fixes the game's pace depends on the PC it runs on. Pick a PC of 1991: the 486DX-33 was the best of its day. Modern runs far faster than any PC of the time and changes combat." },
        { "timing", "Override: the CPU timing model. Anything but dosbox replaces PC of the era and can make the game run too fast or misbehave." },
        { "ips", "Override: instructions a second. A clock other than 60000000 replaces PC of the era; any clock can make the game run too fast or misbehave." },
        { "crt", "Adds CRT scanlines to the displayed picture. Applied live on the GPU without frame delay." },
        { "crt-scanlines", "Sets scanline gap depth (0 to 100%). Applied live on the GPU." },
        { "crt-lines", "Sets virtual CRT scanline count: 200 matches DOS pixels; 240/400/480 give finer lines for Remastered mode." },
        { "crt-beam", "Controls electron beam falloff: sharp keeps crisp lines, soft and bloom widen bright pixels like an aperture tube." },
        { "crt-mask", "Adds an RGB phosphor mask at display pixel resolution." },
        { "crt-mask-type", "Chooses the phosphor mask geometry: aperture grille stripes, slot mask, or delta shadow mask." },
        { "crt-brightness", "Compensates for darker scanlines on OLED displays by boosting linear brightness (100 to 145%)." },
        { "crt-glow", "Adds soft phosphor halation around bright highlights on the displayed picture." },
        { "crt-curve", "Adds subtle or medium CRT glass curvature and bezel edges." },
        { "colourblind", "Changes HUD colors for the selected color-vision aid. Off keeps the original colors." },
        { "subtitles", "Shows radio calls as text so they can be read as well as heard." },
        { "subtitle-size", "Auto shows subtitles large when they fit and wraps longer ones smaller. Normal always uses the smaller size." },
        { "subtitle-position", "Puts subtitles at the bottom or the top of the picture. Messages such as screenshot notes use the other edge." },
        { "screenshot-note", "Shows a short message on screen when a screenshot is saved. Off keeps the picture clear." },
        { "sound", "Chooses the original DOS sound driver. Ask shows the original SETUP questions at startup." },
        { "music-source", "Default prefers the Mac recordings when the setup wizard imported them. Mac uses those recordings; DOS uses the selected DOS driver." },
        { "sound-source", "Selects the source of effects and speech. Mac recordings need the Mac sounds imported by the setup wizard from your own Mac copy." },
        { "mac-only-sounds", "Adds Mac sounds where DOS is silent: the hangar door as a flight opens, countermeasures empty, the pause opening and closing, and the transfer's approval stamp. Only when effects come from the Mac." },
        { "mac-engine", "Plays the Mac's recorded engine (start, running, stop) instead of the DOS engine. Its pitch does not follow the airspeed as the DOS engine does. Only when effects come from the Mac." },
        { "roland", ROLAND_HELP },
        { "adlib-effects", "Plays AdLib effects beside Roland music, using a separate copy of the original AdLib driver." },
        { "sim-hz", "Override: simulation updates per second with real-time fixes on. Changes the game's update cadence, not the monitor refresh rate." },
        { "master-volume", "Adjust overall game volume from 0 (mute) to 100 (original DOSBox level). Changes take effect immediately." },
        { "music-volume", "Adjust music from 0 (mute) to 100 (original level). Changes take effect immediately." },
        { "effects-volume", "Adjust effects from 0 (mute) to 100 (original level). Changes take effect immediately." },
        { "speech-volume", "Adjust speech from 0 (mute) to 100 (original level). Changes take effect immediately." },
        { "mac-volume", "Everything the Mac recordings play. 100 is balanced with the other sources; up to 200 is louder. Immediate." },
        { "roland-volume", "Everything the Roland plays. 100 is balanced with the other sources; above it, loud music can distort. Immediate." },
        { "adlib-volume", "Everything the AdLib plays. 100 is balanced with the other sources; above it, loud sounds can distort. Immediate." },
        { "speaker-volume", "Everything the PC speaker plays, with Roland the radio calls. 100 is balanced; up to 200 is louder. Immediate." },
        { "adlib-speech", "DAC plays the digitized speech cleanly at Sound Blaster loudness. DAC-LEVELS plays it as loud with the AdLib driver's coarse levels, which hiss. OPL keeps the original AdLib method, which is much quieter." },
        { "opl", "Chooses the AdLib synthesizer. DBOPL is faster; Nuked favors chip emulation accuracy." },
        { "no-aspect", "Stretches the original pixels without correcting their intended 4:3 display shape." },
        { "draw-distance", "Remastered only: how far scenery is drawn. Each step draws far objects one scale coarser, four times farther, so buildings stop popping in: Near (default, almost free), Far, Maximum (whole map). Original keeps the game's reach." },
        { "pick-order", "Remastered only: the order far objects are drawn in. Exact keeps the game's own order. Fast sorts more cheaply (about 0.65 ms a frame at Maximum distance); objects at the same distance may swap, changing a few edge pixels." },
        { "model-detail", "Remastered only: Full draws every building and object in its most detailed version at any distance, so lights stop appearing suddenly as you close in (about 1 ms a frame at 4K). Original picks by distance, as the game does." },
        { "far-light-size", "Remastered only: how big far lights, lines and gun rounds look. Original keeps them one game pixel wide, so far lights become blocks; Perspective shrinks them with distance, and gives every gun round, yours or the enemy's, one real size. At Draw distance Original only gun rounds change." },
        { "map-marker", "Remastered only: your aircraft on the cockpit map. Triangle draws a smooth triangle along your heading; Original keeps the game's small arrow. The size, angle and outline settings apply to the triangle." },
        { "map-marker-size", "Remastered only: the size of your aircraft's triangle on the cockpit map. 100 is as long as the original's marker." },
        { "map-marker-outline", "Remastered only: a dark outline round your aircraft's triangle on the cockpit map, so it stays visible on the white route line when zoomed in. In game pixels; 0 (the default) is none." },
        { "map-marker-outline-colour", "Remastered only: the outline's colour as RRGGBB hex, black (000000) by default. Any hex works in the settings file; the nearest of the game's colours is drawn." },
        { "map-marker-angle", "Remastered only: the angle at the nose of your aircraft's triangle on the cockpit map, in degrees. Smaller is thinner; 40 is closest to the original's marker." },
        { "remaster-view", "Remastered only: Wide fills a wide window with a wider view of the world; 4:3 keeps the original's framing, with black bars at the sides. Both redraw the picture without the original's road and coastline jitter." },
        { "extended-cockpit", "Remastered only: in a wide window the cockpit's left, right and rear views reach the edges of the picture. No keeps their original 4:3 artwork in the middle." },
        { "mac-palette", "Yes flies with the Macintosh version's colours: night, dusk and dawn are darker, full daylight is the same. No keeps the DOS game's brighter nights. No Macintosh files are needed." },
        { "mac-graphics", "Yes flies with the Macintosh version's cockpit, instruments and head-up display. Needs files that setup takes from your own Macintosh copy. The other screens stay the DOS game's." },
        { "dot-distance", "Remastered only: how far the small dark dots that add detail to plain ground are drawn. Original keeps the game's reach; each step reaches one scale coarser, up to Maximum. Far lights and buildings follow Draw distance." },
        { "present-scale", "How many times finer than the original 320 x 200. Its pixels are 1.2 times as tall as wide, so 9 draws 1800 lines that fill 2160 (the p number shown). Wide view adds the sides. Auto fits the display height." },
        { "present-line-width", "Changes fine-line thickness. Auto scales the width with resolution." },
        { "present-age", "Interpolate gives smooth motion with some delay. Extrapolate predicts ahead and can overshoot sudden changes." },
        { "joystick", "Tells the game a joystick is there. Auto says yes when a controller is connected at startup." },
        { "key-stick", "With a joystick on, the game ignores the arrow keys. Yes lets them move the stick as well." },
        { "look", "HOLD looks ahead, back, left or right while a control (the right stick) is held, then back to the cockpit. LATCH stays, like the keys." },
        { "pad-deadzone", "Ignores small stick movements near the center to prevent unwanted drift." },
        { "pad-fire1", "Chooses the controller button used for the game's first trigger, normally the cannon." },
        { "pad-fire2", "Chooses the controller button used for the game's second trigger, normally the selected weapon." },
        { "pad-invert-x", "Reverses the controller stick's left and right directions." },
        { "pad-invert-y", "Reverses the controller stick's forward and backward directions." },
        { "engine", "Override: recomp runs the game faster. Interp is a slower alternative for diagnosing compatibility problems." },
        { "data", "Folder containing your original DOS game files. Clear to use the normal game-folder search." },
        { "mt32-roms", "Folder containing your MT-32 ROM files for Munt's Roland music output." },
        { "mac-sounds", "Folder of Mac recordings: the setup wizard imports them from your own Macintosh copy of the game." },
        { "save", "Folder for your pilots, settings history and recorded flights. Clear to use the default under your user profile." },
        { "screenshots", "Folder where Tab saves pictures, as PNG files named OpenNighthawk and the date and time. Clear for the Pictures folder, in OpenNighthawk." },
        { "manual", "The PDF file the Manual tab shows. Clear for the game's own manual: Manual.pdf in the game folder or in the library." },
        { "mac-graphics-files", "Folder of the three files Mac graphics is drawn with. Setup takes them from your own Macintosh copy of the game." },
    };
    for (unsigned i = 0; i < sizeof help / sizeof help[0]; ++i)
        if (!strcmp(help[i].key, key)) return help[i].text;
    return "";
}

/* Never discard the tail of a description. A long word is split only when
 * it cannot fit on an otherwise empty line. */
static int wrap_piece(const char *text, int columns)
{
    int n = 0;
    while (text[n] && n < columns) ++n;
    if (text[n]) {
        int word = n;
        while (word > 0 && text[word] != ' ') --word;
        if (word) n = word;
    }
    return n;
}

#define FIX_COLUMNS 33                                /* a fix's explanation, right of the longest name (D1ACCEL) */
static int fix_height(const settings_state *s, int index)
{
    const char *text = s->pick_what[index];
    int lines = 0;
    do {
        text += wrap_piece(text, FIX_COLUMNS);
        while (*text == ' ') ++text;
        ++lines;
    } while (*text);
    return lines * 16 + 8;
}

int settings_group(const char *key)
{
    static const char *const audio[] = { "sound", "music-source", "sound-source", "mac-only-sounds", "mac-engine", "roland", "adlib-effects", "speaker", "adlib-speech", "opl", "master-volume", "music-volume", "effects-volume", "speech-volume", "mac-volume", "roland-volume", "adlib-volume", "speaker-volume", NULL };
    static const char *const video[] = { "presentation", "scale", "fullscreen", "no-aspect", "remaster-view", "extended-cockpit", "mac-palette", "mac-graphics", "present-scale", "present-line-width", "present-age", "vsync", "low-latency", "screen-shake", "high-refresh", NULL };
    static const char *const filters[] = { "crt", "crt-scanlines", "crt-lines", "crt-beam", "crt-mask", "crt-mask-type", "crt-brightness", "crt-glow", "crt-curve", "colourblind", NULL };
    static const char *const world[] = { "draw-distance", "dot-distance", "model-detail", "far-light-size", "pick-order", "map-marker", "map-marker-size", "map-marker-angle", "map-marker-outline", "map-marker-outline-colour", NULL };
    static const char *const text[] = { "subtitles", "subtitle-size", "subtitle-position", "screenshot-note", NULL };
    for (int i = 0; video[i]; ++i) if (!strcmp(key, video[i])) return SETTINGS_VIDEO;
    for (int i = 0; filters[i]; ++i) if (!strcmp(key, filters[i])) return SETTINGS_FILTERS;
    for (int i = 0; world[i]; ++i) if (!strcmp(key, world[i])) return SETTINGS_WORLD;
    for (int i = 0; text[i]; ++i) if (!strcmp(key, text[i])) return SETTINGS_TEXT;
    static const char *const advanced[] = { "timing", "ips", "sim-hz", "engine", NULL };
    static const char *const controls[] = { "joystick", "key-stick", "look", "pad-deadzone", "pad-fire1", "pad-fire2", "pad-invert-x", "pad-invert-y", NULL };
    for (int i = 0; controls[i]; ++i) if (!strcmp(key, controls[i])) return SETTINGS_CONTROLS;
    for (int i = 0; audio[i]; ++i) if (!strcmp(key, audio[i])) return SETTINGS_AUDIO;
    for (int i = 0; advanced[i]; ++i) if (!strcmp(key, advanced[i])) return SETTINGS_ADVANCED;
    return SETTINGS_MAIN;
}

/* A setting that does nothing while the switch it belongs to is off is not listed (CRT scanline rows without CRT scanlines,
 * the mask style without the mask). */
static int value_is(const settings_state *s, const char *key, const char *value)
{
    for (int i = 0; i < NDEFS; ++i) if (!strcmp(DEFS[i].key, key)) return !strcmp(settings_value(s, i), value);
    return 0;
}
static int row_hidden(const settings_state *s, int i)
{
    const char *k = DEFS[i].key;
    if (!strcmp(k, "crt-scanlines") || !strcmp(k, "crt-lines") || !strcmp(k, "crt-beam")) return value_is(s, "crt", "no");
    if (!strcmp(k, "crt-mask-type")) return value_is(s, "crt-mask", "no");
    return 0;
}

/* R115: PC of the era is greyed out while the fixes hold the pace (D1REAL on: Recommended, or Custom with D1REAL picked). */
static int era_locked(const settings_state *s)
{
    if (value_is(s, "fixes", "recommended")) return 1;
    if (!value_is(s, "fixes", "custom")) return 0;
    for (int i = 0; i < s->pick_count; ++i) if (!strcmp(s->pick_id[i], "D1REAL")) return s->pick_on[i];
    return 0;
}
static const char ERA_LOCKED_HELP[] = "Not used now: the fixes keep the game at real time on any PC. It applies with Fixes set to Original, or Custom without D1REAL.";
static const char MAC_FILES_HELP[] = "Shows nothing new yet: the Macintosh files are missing. To add them from your own Macintosh copy, run library.cmd -MacSource PATH in the game's folder (or setup again), then restart the game.";
void settings_set_mac_files(settings_state *s, int loaded) { s->mac_files_missing = !loaded; }
const char *settings_row_help(const settings_state *s, int i)
{
    if (!strcmp(DEFS[i].key, "era-pc") && era_locked(s)) return ERA_LOCKED_HELP;
    if (!strcmp(DEFS[i].key, "mac-graphics") && s->mac_files_missing) return MAC_FILES_HELP;
    return settings_description(DEFS[i].key);
}

int settings_menu_rows(const settings_state *s, int *rows, int capacity)
{
    int count = 0;
#define ROW(value_) do { if (rows && count < capacity) rows[count] = (value_); ++count; } while (0)
    if (s->page == SETTINGS_MAIN) {
        /* the pages, then Save and Close (reachable without scrolling), then the rest */
        ROW(NDEFS + 14); ROW(NDEFS + SETTINGS_FILTERS_ROW); ROW(NDEFS + SETTINGS_WORLD_ROW); ROW(NDEFS + SETTINGS_TEXT_ROW);
        ROW(NDEFS + 11); ROW(NDEFS + 15); ROW(NDEFS + 10); ROW(NDEFS + SETTINGS_MANUAL_ROW);
        ROW(NDEFS + 0); ROW(NDEFS + 9); ROW(NDEFS + SETTINGS_RESTART_ROW);
        for (int i = 0; i < NDEFS; ++i) if (settings_group(DEFS[i].key) == SETTINGS_MAIN) ROW(i);    /* Fixes */
        ROW(NDEFS + 4); ROW(NDEFS + 6); ROW(NDEFS + 1); ROW(NDEFS + 5);   /* Choose fixes, Folders, Watch last flight, Watch a flight */
        ROW(NDEFS + 12); ROW(NDEFS + SETTINGS_QUIT_ROW);
    } else {
        for (int i = 0; i < NDEFS; ++i)
            if (settings_group(DEFS[i].key) == s->page && !row_hidden(s, i)) ROW(i);
        if (s->page == SETTINGS_CONTROLS)
            for (int i = 0; i < SETTINGS_BINDS; ++i) ROW(NDEFS + SETTINGS_BIND_ROW + i);
        if (s->page == SETTINGS_FILTERS) ROW(NDEFS + SETTINGS_SHADER_ROW);
        ROW(NDEFS + 13);
    }
#undef ROW
    return count;
}

int settings_steps_to_row(const settings_state *s, int row)
{
    int rows[48], current = 0, target = -1;
    const int count = settings_menu_rows(s, rows, 48);
    for (int i = 0; i < count; ++i) {
        if (rows[i] == s->cursor) current = i;
        if (rows[i] == row) target = i;
    }
    return target < 0 ? -1 : (target + count - current) % count;
}

void settings_reset_defaults(settings_state *s)
{
    for (int i = 0; i < NDEFS; ++i) {
        if (DEFS[i].live && s->value[i] != DEFS[i].def) s->changed_live = 1;
        s->value[i] = DEFS[i].def;
        s->custom[i][0]=0;
    }
    s->reset_all = 1;
    for (int i = 0; i < s->pick_count; ++i) s->pick_on[i] = s->pick_default[i];
    snprintf(s->note, sizeof s->note, "Defaults selected. Save to keep them.");
}


void settings_set_bind_text(settings_state *s, int code, const char *text)
{
    if (code >= 0 && code < SETTINGS_BINDS) snprintf(s->bind_text[code], sizeof s->bind_text[code], "%s", text ? text : "");
}

void settings_mark_folder_saved(settings_state *s,const char *key,const char *value)
{
    for(int i=0;i<SETTINGS_TEXTS;i++)if(!strcmp(key,TEXTS[i].key)) {
        snprintf(s->text_val[i],SETTINGS_TEXT_MAX,"%s",value);
        snprintf(s->text_saved[i],SETTINGS_TEXT_MAX,"%s",value);
    }
}

char **settings_restart_args(const settings_state *s, char **original, const char *path)
{
    int count=0, n=0, roland_changed=0, sound=-1;
    while (original[count]) ++count;
    char **out=calloc((size_t)count+9,sizeof *out);
    if (!out) return NULL;
    out[n++]=original[0];
    for (int k=0;k<NDEFS;k++) {
        if (!strcmp(DEFS[k].key,"roland")) roland_changed=s->reset_all || changed(s,k);
        if (!strcmp(DEFS[k].key,"sound")) sound=k;
    }
    for (int i=1;i<count;) {
        const char *a=original[i];
        const int arity=config_option_arity(a), available=arity==2 && i+1<count ? 2 : 1;
        int remove=!strcmp(a,"--config") || !strcmp(a,"--no-config") ||
            !strcmp(a,"--remap") || !strcmp(a,"--pad-keys") || !strncmp(a,"--joy-",6);
        for (int k=0;k<NDEFS;k++) if (s->reset_all || changed(s,k) ||
                                             (s->preserve_sound && k==sound)) {
            if (!strncmp(a,"--",2) && !strcmp(a+2,DEFS[k].key)) remove=1;
            if (!strcmp(DEFS[k].key,"adlib-effects") && !strcmp(a,"--no-adlib-effects")) remove=1;
            if (!strcmp(DEFS[k].key,"presentation") && !strcmp(a,"--present")) remove=1;
            if (!strcmp(DEFS[k].key,"fixes") && !strcmp(a,"--fix")) remove=1;
        }
        for (int k=0;k<SETTINGS_TEXTS;k++)
            if (strcmp(s->text_val[k],s->text_saved[k]) && !strncmp(a,"--",2) && !strcmp(a+2,TEXTS[k].key)) remove=1;
        if (roland_changed && (!strcmp(a,"--midi") || !strcmp(a,"--mt32-control") || !strcmp(a,"--mt32-pcm") || !strcmp(a,"--mt32-seed"))) remove=1;
        if (!remove) for (int j=0;j<available;j++) out[n++]=original[i+j];
        i+=available;
    }
    out[n++]="--config";out[n++]=(char *)path;
    /* A retained ROM-folder launch option also selects Roland output. Put
     * the saved output choice last so that folder cannot undo Off/Windows. */
    if (roland_changed) for (int k=0;k<NDEFS;k++) if (!strcmp(DEFS[k].key,"roland")) {
        out[n++]="--roland";out[n++]=(char *)settings_value(s,k);
    }
    if (s->preserve_sound && sound>=0) {out[n++]="--sound";out[n++]=(char *)settings_value(s,sound);}
    return out;
}

const setting_def *settings_defs(int *count)
{
    if (count) *count = NDEFS;
    return DEFS;
}

static int index_of(const setting_def *d, const char *text)
{
    for (int i = 0; d->choices[i]; i++)
        if (!strcmp(d->choices[i], text) || (i == 0 && d->choices == C_WIDTH && !strcmp(text, "0"))) return i;
    return -1;
}

static int count_of(const setting_def *d)
{
    int n = 0;
    while (d->choices[n]) n++;
    return n;
}

void settings_load(settings_state *s, const char *ini_text)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < NDEFS; i++) {
        char v[64]="";
        int at = -1;
        if (config_get(ini_text, DEFS[i].key, v, sizeof v)) {
            for (char *p = v; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p - 'A' + 'a');
            if (DEFS[i].choices == C_YESNO && (!strcmp(v, "true") || !strcmp(v, "on") || !strcmp(v, "1"))) snprintf(v, sizeof v, "yes");
            if (DEFS[i].choices == C_YESNO && (!strcmp(v, "false") || !strcmp(v, "off") || !strcmp(v, "0"))) snprintf(v, sizeof v, "no");
            if (DEFS[i].choices == C_PRESENTATION && !strcmp(v, "enhanced")) snprintf(v, sizeof v, "remastered");      /* retired on 31 Dec 2026 (R175) */
            at = index_of(&DEFS[i], v);
        }
        s->value[i] = s->saved[i] = at >= 0 ? at : DEFS[i].def;
        if(at<0 && v[0]) {snprintf(s->custom[i],64,"%s",v);snprintf(s->saved_custom[i],64,"%s",v);}
    }
    s->text_edit = -1;
    for (int i = 0; i < SETTINGS_TEXTS; i++) {
        char v[SETTINGS_TEXT_MAX] = "";
        if (!ini_text || !config_get(ini_text, TEXTS[i].key, v, sizeof v)) v[0] = 0;
        memcpy(s->text_val[i], v, sizeof v);
        memcpy(s->text_saved[i], v, sizeof v);
    }
}

void settings_open(settings_state *s)
{
    s->open = 1;
    s->cursor = NDEFS + 14;
    s->top = 0;
    s->page = SETTINGS_MAIN;
    s->want_restart = 0;
    s->saved_now = 0;
    s->watch_now = 0;
    s->quit_now = 0;
    s->restart_armed = s->restart_now = 0;
    s->manual_now = 0;
    memcpy(s->at_open, s->value, sizeof s->at_open);
}

void settings_set_fix(settings_state *s, int index, const char *id, const char *what, int on)
{
    if (index < 0 || index >= SETTINGS_MAX_FIXES) return;
    snprintf(s->pick_id[index], sizeof s->pick_id[index], "%s", id);
    snprintf(s->pick_what[index], sizeof s->pick_what[index], "%s", what);
    s->pick_on[index] = on ? 1 : 0;
    s->pick_default[index] = s->pick_on[index];
    if (index + 1 > s->pick_count) s->pick_count = index + 1;
}

void settings_set_flight(settings_state *s, int index, const char *name, const char *what)
{
    if (index < 0 || index >= 16) return;
    snprintf(s->flight_name[index], sizeof s->flight_name[index], "%s", name);
    snprintf(s->flight_what[index], sizeof s->flight_what[index], "%s", what);
    if (index + 1 > s->flight_count) s->flight_count = index + 1;
}

void settings_mark_saved(settings_state *s, const char *key, const char *value)
{
    for (int i = 0; i < NDEFS; i++)
        if (!strcmp(DEFS[i].key, key)) {
            const int at = index_of(&DEFS[i], value);
            if (at >= 0) {s->value[i] = s->saved[i] = at;s->custom[i][0]=s->saved_custom[i][0]=0;}
            else {snprintf(s->custom[i],64,"%s",value);snprintf(s->saved_custom[i],64,"%s",value);}
        }
}

void settings_set_live(settings_state *s, const char *key, int choice)
{
    for (int i = 0; i < NDEFS; i++)
        if (DEFS[i].live && !strcmp(DEFS[i].key, key)) s->value[i] = s->at_open[i] = choice;
}

/* Close without saving: restart-only settings go back to the file's, live ones to how they were
 * when the menu opened; the host is told if a live one has to be put back. */
static void revert(settings_state *s)
{
    for (int i = 0; i < NDEFS; i++) {
        const int back = DEFS[i].live ? s->at_open[i] : s->saved[i];
        if (DEFS[i].live && s->value[i] != back) s->changed_live = 1;
        s->value[i] = back;
        memcpy(s->custom[i],s->saved_custom[i],sizeof s->custom[i]);
    }
    for (int i = 0; i < SETTINGS_TEXTS; i++) memcpy(s->text_val[i], s->text_saved[i], SETTINGS_TEXT_MAX);
    s->text_picker = 0;
    s->text_edit = -1;
    s->open = 0;
    s->reset_all = 0;
}

int settings_needs_restart(const settings_state *s)
{
    if (s->reset_all) return 1;
    for (int i = 0; i < NDEFS; i++)
        if (!DEFS[i].live && changed(s,i)) return 1;
    for (int i = 0; i < SETTINGS_TEXTS; i++)
        if (strcmp(s->text_val[i], s->text_saved[i])) return 1;
    return 0;
}

const char *settings_value(const settings_state *s, int i)
{
    return s->custom[i][0] ? s->custom[i] : DEFS[i].choices[s->value[i]];
}

void settings_text_input(settings_state *s, const char *utf8)
{
    if (!s->open || !s->text_picker || s->text_edit < 0 || !utf8) return;
    char *v = s->text_val[s->text_edit];
    size_t n = strlen(v);
    for (; *utf8 && n + 1 < SETTINGS_TEXT_MAX; utf8++)
        if ((unsigned char)*utf8 >= 32 && (unsigned char)*utf8 < 127) v[n++] = *utf8;
    v[n] = 0;
}

int settings_key_event(settings_state *s, settings_key k)
{
    if (!s->open) return 0;
    const int armed = s->restart_armed;            /* any key but a second Enter takes the question back */
    s->restart_armed = 0;
    if (s->bind_target) {                          /* waiting for a control (the host takes it); Esc cancels */
        if (k == SKEY_ESC) { s->bind_target = 0; s->bind_stage = 0; s->note[0] = 0; }
        return 1;
    }
    if (s->sm.open) {                              /* the RetroArch shader screen has the keys */
        static const shadermenu_key map[] = { [SKEY_UP] = SMK_UP, [SKEY_DOWN] = SMK_DOWN, [SKEY_LEFT] = SMK_LEFT, [SKEY_RIGHT] = SMK_RIGHT,
            [SKEY_ENTER] = SMK_ENTER, [SKEY_ESC] = SMK_ESC, [SKEY_BACKSPACE] = SMK_BACKSPACE, [SKEY_PAGEUP] = SMK_PAGEUP, [SKEY_PAGEDOWN] = SMK_PAGEDOWN,
            [SKEY_HOME] = SMK_PAGEUP, [SKEY_END] = SMK_PAGEDOWN };
        shadermenu_key_event(&s->sm, map[k]);
        return 1;
    }
    if (s->text_picker) {                          /* the Folders screen has the keys */
        if (s->text_edit >= 0) {                   /* typing: Enter keeps it, Esc puts the old text back */
            char *v = s->text_val[s->text_edit];
            if (k == SKEY_BACKSPACE) { size_t n = strlen(v); if (n) v[n - 1] = 0; }
            else if (k == SKEY_ENTER) s->text_edit = -1;
            else if (k == SKEY_ESC) { memcpy(v, s->text_old, SETTINGS_TEXT_MAX); s->text_edit = -1; }
            return 1;
        }
        if (k == SKEY_UP) s->pick_cursor = (s->pick_cursor + SETTINGS_TEXTS - 1) % SETTINGS_TEXTS;
        else if (k == SKEY_DOWN) s->pick_cursor = (s->pick_cursor + 1) % SETTINGS_TEXTS;
        else if (k == SKEY_ENTER || k == SKEY_RIGHT) { s->text_edit = s->pick_cursor; memcpy(s->text_old, s->text_val[s->text_edit], SETTINGS_TEXT_MAX); }
        else if (k == SKEY_BACKSPACE) s->text_val[s->pick_cursor][0] = 0;       /* clears the folder: the game's default again */
        else if (k == SKEY_ESC) s->text_picker = 0;
        return 1;
    }
    if (s->flight_picker) {                        /* the flight list has the keys */
        const int n = s->flight_count;
        if (k == SKEY_UP) s->pick_cursor = (s->pick_cursor + n - 1) % n;
        else if (k == SKEY_DOWN) s->pick_cursor = (s->pick_cursor + 1) % n;
        else if (k == SKEY_ENTER || k == SKEY_RIGHT) {      /* watch this one: edits are dropped, as at Close */
            snprintf(s->watch_name, sizeof s->watch_name, "%s", s->flight_name[s->pick_cursor]);
            s->flight_picker = 0;
            revert(s);
            s->watch_now = 1;
        } else if (k == SKEY_ESC) s->flight_picker = 0;
        if (s->pick_cursor < s->pick_top) s->pick_top = s->pick_cursor;
        if (s->pick_cursor >= s->pick_top + SETTINGS_VISIBLE - 2) s->pick_top = s->pick_cursor - SETTINGS_VISIBLE + 3;
        return 1;
    }
    if (s->picker) {                               /* the fix picker has the keys */
        const int n = s->pick_count;
        if (k == SKEY_UP) s->pick_cursor = (s->pick_cursor + n - 1) % n;
        else if (k == SKEY_DOWN) s->pick_cursor = (s->pick_cursor + 1) % n;
        else if (k == SKEY_LEFT || k == SKEY_RIGHT || k == SKEY_ENTER) { s->pick_on[s->pick_cursor] ^= 1; s->picks_changed = 1; }
        else if (k == SKEY_ESC) s->picker = 0;
        if (s->pick_cursor < s->pick_top) s->pick_top = s->pick_cursor;
        for (;;) {
            int height = 0;
            for (int i = s->pick_top; i <= s->pick_cursor; ++i) height += fix_height(s, i);
            if (height <= SETTINGS_VISIBLE * 20 - 8 || s->pick_top == s->pick_cursor) break;
            ++s->pick_top;
        }
        return 1;
    }
    int rows[48], at = 0;
    const int count = settings_menu_rows(s, rows, 48);
    for (int i = 0; i < count; ++i) if (rows[i] == s->cursor) at = i;
    switch (k) {
    case SKEY_UP: at = (at + count - 1) % count; s->cursor = rows[at]; break;
    case SKEY_DOWN: at = (at + 1) % count; s->cursor = rows[at]; break;
    case SKEY_LEFT: case SKEY_RIGHT:
        if (s->cursor < NDEFS && !strcmp(DEFS[s->cursor].key, "era-pc") && era_locked(s)) break;   /* greyed: the help says why */
        if (s->cursor < NDEFS) {
            const int n = count_of(&DEFS[s->cursor]);
            if(s->custom[s->cursor][0]) {s->custom[s->cursor][0]=0;s->value[s->cursor]=k==SKEY_RIGHT ? 0 : n-1;}
            else if (DEFS[s->cursor].choices == C_VOLUME || DEFS[s->cursor].choices == C_SOURCE_VOLUME) {
                int percent = s->value[s->cursor] + (k == SKEY_RIGHT ? 1 : -1);
                if (percent < 0 || percent >= n) break;
                s->value[s->cursor] = percent;
            }
            else s->value[s->cursor] = (s->value[s->cursor] + (k == SKEY_RIGHT ? 1 : n - 1)) % n;
            if (DEFS[s->cursor].live) s->changed_live = 1;
        }
        break;
    case SKEY_ENTER:
        if (s->cursor < NDEFS) {                   /* Enter steps forward, as Right */
            return settings_key_event(s, SKEY_RIGHT);
        } else if (s->cursor == NDEFS) {           /* Save */
            s->saved_now = 1;
            s->want_restart = settings_needs_restart(s);
            s->open = 0;
        } else if (s->cursor == NDEFS + 1) {       /* Watch last flight: edits are dropped, as at Close */
            revert(s);
            s->watch_now = 1;
        } else if (s->cursor == NDEFS + 4) {       /* Choose fixes: the picker, if the host listed the fixes */
            if (s->pick_count) { s->picker = 1; s->pick_cursor = 0; s->pick_top = 0; s->picks_changed = 0; }
        } else if (s->cursor == NDEFS + 5) {       /* Watch a flight: the list of recordings, if there are any */
            if (s->flight_count) { s->flight_picker = 1; s->pick_cursor = 0; s->pick_top = 0; }
        } else if (s->cursor == NDEFS + SETTINGS_SHADER_ROW) {   /* RetroArch shader: the host fills the screen (prep) */
            s->sm.open = 1; s->sm.prep = 1; s->sm.browsing = 0; s->sm.cursor = 0; s->sm.top = 0; s->sm.closed = 0;
        } else if (s->cursor == NDEFS + 6) {       /* Folders: the typed entries */
            s->text_picker = 1; s->text_edit = -1; s->pick_cursor = 0;
        } else if (s->cursor >= NDEFS + SETTINGS_BIND_ROW && s->cursor < NDEFS + SETTINGS_BIND_ROW + SETTINGS_BINDS) {
            const int code = s->cursor - NDEFS - SETTINGS_BIND_ROW;   /* press-to-bind: the host waits for the control */
            if (code == SBIND_CLEAR) s->clear_joy = 1;
            else { s->bind_target = code + 1; s->bind_stage = 1; s->note[0] = 0; }
        } else if (s->cursor == NDEFS + 10 || s->cursor == NDEFS + 11 || s->cursor == NDEFS + 14 || s->cursor == NDEFS + 15 ||
                   s->cursor == NDEFS + SETTINGS_FILTERS_ROW || s->cursor == NDEFS + SETTINGS_WORLD_ROW || s->cursor == NDEFS + SETTINGS_TEXT_ROW) {
            s->parent_cursor = s->cursor; s->parent_top = s->top;
            s->page = s->cursor == NDEFS + 10 ? SETTINGS_ADVANCED : s->cursor == NDEFS + 11 ? SETTINGS_AUDIO :
                      s->cursor == NDEFS + 15 ? SETTINGS_CONTROLS : s->cursor == NDEFS + SETTINGS_FILTERS_ROW ? SETTINGS_FILTERS :
                      s->cursor == NDEFS + SETTINGS_WORLD_ROW ? SETTINGS_WORLD : s->cursor == NDEFS + SETTINGS_TEXT_ROW ? SETTINGS_TEXT : SETTINGS_VIDEO;
            settings_menu_rows(s, rows, 48); s->cursor = rows[0]; s->top = 0;
            return 1;
        } else if (s->cursor == NDEFS + 12) settings_reset_defaults(s);
        else if (s->cursor == NDEFS + SETTINGS_QUIT_ROW) {   /* Quit: edits are dropped, as at Close */
            revert(s);
            s->quit_now = 1;
        }
        else if (s->cursor == NDEFS + SETTINGS_RESTART_ROW) {
            if (!armed) s->restart_armed = 1;
            else { revert(s); s->restart_now = 1; }          /* edits are dropped, as at Close */
        }
        else if (s->cursor == NDEFS + SETTINGS_MANUAL_ROW) s->manual_now = 1;
        else if (s->cursor == NDEFS + 13) {
            s->page = SETTINGS_MAIN; s->cursor = s->parent_cursor; s->top = s->parent_top;
            return 1;
        } else revert(s);                          /* Close, without saving */
        break;
    case SKEY_ESC:
        if (s->page != SETTINGS_MAIN) {
            s->page = SETTINGS_MAIN; s->cursor = s->parent_cursor; s->top = s->parent_top;
            return 1;
        }
        revert(s);
        break;
    case SKEY_BACKSPACE:
    case SKEY_PAGEUP: case SKEY_PAGEDOWN: case SKEY_HOME: case SKEY_END:
        break;
    }
    if (at < s->top) s->top = at;
    if (at >= s->top + SETTINGS_VISIBLE) s->top = at - SETTINGS_VISIBLE + 1;
    return 1;
}

char *settings_apply(const settings_state *s, const char *ini_text)
{
    char *text = (char *)malloc(strlen(ini_text ? ini_text : "") + 1);
    if (!text) return NULL;
    memcpy(text, ini_text ? ini_text : "", strlen(ini_text ? ini_text : "") + 1);
    if (s->reset_all) {
        const char *keys[] = { "fix", "remap", "pad-keys", "joy-stick-x", "joy-stick-y", "joy-throttle", "joy-fire1", "joy-fire2",
                               "joy-keys", "joy-keys-version", "joy-switches", NULL };
        for (int i = 0; keys[i]; ++i) {
            char *next = config_set(text, keys[i], NULL);
            free(text); if (!next) return NULL; text = next;
        }
    }
    for (int i = 0; i < NDEFS; i++) {
        if (!s->reset_all && !changed(s,i) && !(s->preserve_sound && !strcmp(DEFS[i].key,"sound"))) continue;
        char *next = config_set(text, DEFS[i].key, settings_value(s,i));
        free(text);
        if (!next) return NULL;
        text = next;
    }
    for (int i = 0; i < SETTINGS_TEXTS; i++) {
        if (!strcmp(s->text_val[i], s->text_saved[i])) continue;
        char *next = config_set(text, TEXTS[i].key, s->text_val[i][0] ? s->text_val[i] : NULL);
        free(text);
        if (!next) return NULL;
        text = next;
    }
    return text;
}

/* ---- drawing ---- */

static void put_char(uint32_t *px, int w, int h, int x, int y, unsigned char ch, uint32_t color)
{
    for (int r = 0; r < 16; r++) {
        const unsigned char bits = FONT8X16[ch][r];
        for (int c = 0; c < 8; c++)
            if ((bits & (0x80 >> c)) && x + c >= 0 && x + c < w && y + r >= 0 && y + r < h)
                px[(size_t)(y + r) * (size_t)w + (size_t)(x + c)] = color;
    }
}

static void put_text(uint32_t *px, int w, int h, int x, int y, const char *t, uint32_t color)
{
    for (; *t; t++, x += 8) put_char(px, w, h, x, y, (unsigned char)*t, color);
}

static void put_wrapped(uint32_t *px, int w, int h, int x, int y, const char *text, int columns, int lines, uint32_t color)
{
    for (int line = 0; line < lines && *text; ++line) {
        char buf[64];
        const int n = wrap_piece(text, columns);
        memcpy(buf, text, (size_t)n); buf[n] = 0;
        put_text(px, w, h, x, y + line * 16, buf, color);
        text += n;
        while (*text == ' ') ++text;
    }
}

static const char *action_help(int action)
{
    static const char *const help[] = {
        "Writes your selected settings. A restart is offered when needed; fullscreen changes immediately.",
        "Restarts into the newest recorded flight using a private copy of its starting saves.",
        "",                                        /* rows 2 and 3 (Remap a key, Clear key remaps) are gone: the Keys tab remaps */
        "",
        "Shows the switchable game repairs. Read each description before choosing a custom set.",
        "Lists recorded flights so you can choose one to watch from its start.",
        "Sets the locations of your original game files, MT-32 ROMs and Macintosh recordings.",
        "",                                        /* rows 7 and 8 (controller buttons as keys) are gone: the Controls page binds them */
        "",
        "Closes the menu and discards pending option changes.",
        "CPU timing and simulation controls. Changes here can affect game behavior and compatibility.",
        "Groups the DOS driver, music and effects sources, Roland output and sound emulation options.",
        "Restores defaults and key mappings; Sound becomes Ask. Game and sound folders stay. Save applies; Close cancels.",
        "Returns to the main settings list, keeping your pending selections.",
        "Presentation (Original, Remastered), window size, fullscreen, picture detail and the Remastered view.",
        "Joysticks, throttles, pedals and gamepads: the stick, fire buttons, throttle lever and switches.",
        "Move the stick to the right. Any axis of any connected device can be the stick's left and right.",
        "Pull the stick back toward you. Any axis of any connected device can be the stick's forward and back.",
        "Push the throttle lever forward from idle. The game's throttle keys then follow the lever.",
        "Press the button that fires the cannon (the game's first fire button).",
        "Press the button that fires the selected weapon (the game's second fire button).",
        "Flip a switch or hold a button: on means gear down. The gear key is pressed until the game agrees.",
        "Flip a switch or hold a button: on means flaps out. The flaps key is pressed until the game agrees.",
        "Press a toe brake, a switch or a button: held means brakes on, released means off.",
        "Press any button, hat or axis, then the keyboard key it should act as in the game.",
        "Forgets every joystick binding above. Gamepad settings and controller keys are kept.",
        "Quits the game now, as Ctrl+Alt+F12 does. Unsaved setting changes are dropped; a flight in progress is not saved.",   /* SETTINGS_QUIT_ROW */
        "Draw the picture through a RetroArch shader preset (CRT-Royale, crt-geom, your own): choose it from a folder and move its settings live. Needs the GPU renderer; replaces the built-in CRT effect while on.",   /* SETTINGS_SHADER_ROW */
        "The built-in CRT effect (scanlines, phosphor mask, glow, curvature), a RetroArch shader preset, and the colour-blind aid.",   /* SETTINGS_FILTERS_ROW */
        "Remastered scenery: draw distance, terrain dots, model detail, far lights, far object order and the map marker.",   /* SETTINGS_WORLD_ROW */
        "Radio subtitles (size and position) and the message shown after a screenshot.",   /* SETTINGS_TEXT_ROW */
        "Reads the game's own manual here, with its table of contents and a search: type a word. The game waits, and your changes in this menu stay.",   /* SETTINGS_MANUAL_ROW */
        "Closes the game and starts it again from the beginning, with the intro. Press twice. Unsaved setting changes are dropped; a flight in progress is not saved.",   /* SETTINGS_RESTART_ROW */
    };
    return action >= 0 && action < (int)(sizeof help / sizeof help[0]) ? help[action] : "";
}

static const char *bind_label(int code)
{
    static const char *const label[SETTINGS_BINDS] = { "Stick left/right", "Stick fwd/back", "Throttle lever", "Fire 1 (cannon)",
        "Fire 2 (weapon)", "Gear switch", "Flaps switch", "Brakes / toe brake", "Control as a key...", "Clear joystick bindings" };
    return code >= 0 && code < SETTINGS_BINDS ? label[code] : "";
}

static int s_auto_scale;     /* what Picture detail "auto" resolves to on this display, for the menu's label (0: unknown) */
void settings_set_auto_scale(int n) { s_auto_scale = n; }
void settings_text_at(uint32_t *px, int w, int h, int x, int y, const char *t, uint32_t color) { put_text(px, w, h, x, y, t, color); }
int settings_text_lines(const char *text, int columns)
{
    int lines = 0;
    while (text && *text) {
        const int n = wrap_piece(text, columns);
        if (n <= 0) return 99;
        text += n;
        while (*text == ' ') ++text;
        ++lines;
    }
    return lines;
}
const char *settings_action_help(int action) { return action_help(action); }
void settings_wrapped_at(uint32_t *px, int w, int h, int x, int y, const char *t, int columns, int lines, uint32_t color) { put_wrapped(px, w, h, x, y, t, columns, lines, color); }

void settings_render(const settings_state *s, uint32_t *px, int w, int h)
{
    int rows[48];
    const int total = settings_menu_rows(s, rows, 48), shown = total < SETTINGS_VISIBLE ? total : SETTINGS_VISIBLE;
    const int pw = 400, ph = 24 + shown * 20 + 104 + 2 * 16;     /* room for HELP_LINES of help over the two footer lines */
    const int x0 = (w - pw) / 2, y0 = (h - ph) / 2 < 32 ? 32 : (h - ph) / 2;   /* below the Settings/Keys tab bar (y 6..30) */
    for (int y = y0; y < y0 + ph; y++)
        for (int x = x0; x < x0 + pw; x++) {
            const int edge = x < x0 + 2 || x >= x0 + pw - 2 || y < y0 + 2 || y >= y0 + ph - 2;
            px[(size_t)y * (size_t)w + (size_t)x] = edge ? 0xFFA0A0A0u : 0xFF101820u;
        }
    if (s->sm.open) { shadermenu_render(&s->sm, px, w, h, x0, y0, pw, ph); return; }
    if (s->text_picker) {                          /* the Folders screen */
        put_text(px, w, h, x0 + 16, y0 + 10, "FOLDERS", 0xFFFFFFFFu);
        for (int i = 0; i < SETTINGS_TEXTS; i++) {
            const int y = y0 + 29 + i * 30, on = i == s->pick_cursor, editing = s->text_edit == i;
            const uint32_t color = on ? 0xFFFFE060u : 0xFFD0D0D0u;
            if (on) put_text(px, w, h, x0 + 12, y, ">", color);
            put_text(px, w, h, x0 + 30, y, TEXTS[i].label, color);
            if (strcmp(s->text_val[i], s->text_saved[i])) put_text(px, w, h, x0 + 370, y, "*", 0xFF60E060u);
            char line[48];
            const char *v = s->text_val[i];
            const size_t n = strlen(v);
            if (n > 40) snprintf(line, sizeof line, "...%s%s", v + n - 37, editing ? "_" : "");
            else snprintf(line, sizeof line, "%s%s", v[0] ? v : "(the game's default)", editing ? "_" : "");
            put_text(px, w, h, x0 + 46, y + 15, line, editing ? 0xFFFFFFFFu : s->text_val[i][0] ? 0xFF60B0FFu : 0xFFA0A0A0u);
        }
        put_wrapped(px, w, h, x0 + 16, y0 + ph - 40 - HELP_LINES * 16, settings_description(TEXTS[s->pick_cursor].key), 46, HELP_LINES, 0xFFB0B0B0u);
        put_text(px, w, h, x0 + 16, y0 + ph - 38, s->text_edit >= 0 ? "Type or paste (Ctrl+V). Enter: keep  Esc: undo" : "Enter: edit   Backspace: clear   Esc: back", 0xFF909090u);
        put_text(px, w, h, x0 + 16, y0 + ph - 22, "(applies after restart)", 0xFF909090u);
        return;
    }
    if (s->flight_picker) {                        /* the flight list: newest first */
        const int per = SETTINGS_VISIBLE - 2;
        put_text(px, w, h, x0 + 16, y0 + 10, "WATCH A FLIGHT", 0xFFFFFFFFu);
        for (int i = s->pick_top; i < s->pick_top + per && i < s->flight_count; i++) {
            const int y = y0 + 34 + (i - s->pick_top) * 20, on = i == s->pick_cursor;
            if (on) put_text(px, w, h, x0 + 12, y, ">", 0xFFFFE060u);
            put_text(px, w, h, x0 + 30, y, s->flight_what[i], on ? 0xFFFFE060u : 0xFFD0D0D0u);
        }
        put_text(px, w, h, x0 + 16, y0 + ph - 38, "The game restarts to replay it from its start;", 0xFF909090u);
        put_text(px, w, h, x0 + 16, y0 + ph - 22, "Enter: watch   Esc: back", 0xFF909090u);
        return;
    }
    if (s->picker) {                               /* the fix picker: a scrolling checklist */
        put_text(px, w, h, x0 + 16, y0 + 10, "CHOOSE FIXES (custom set)", 0xFFFFFFFFu);
        int y = y0 + 34;
        for (int i = s->pick_top; i < s->pick_count; i++) {
            const int height = fix_height(s, i), on = i == s->pick_cursor;
            if (y + height > y0 + ph - 38) break;
            char line[24];
            snprintf(line, sizeof line, "[%c] %s", s->pick_on[i] ? 'x' : ' ', s->pick_id[i]);
            if (on) put_text(px, w, h, x0 + 12, y, ">", 0xFFFFE060u);
            put_text(px, w, h, x0 + 30, y, line, on ? 0xFFFFE060u : 0xFFD0D0D0u);
            put_wrapped(px, w, h, x0 + 126, y, s->pick_what[i], FIX_COLUMNS, height / 16, on ? 0xFFFFE060u : 0xFFD0D0D0u);
            y += height;
        }
        put_text(px, w, h, x0 + 16, y0 + ph - 22, "Enter: toggle   Esc: back (restart needed)", 0xFF909090u);
        return;
    }
    put_text(px, w, h, x0 + 16, y0 + 10, s->page == SETTINGS_VIDEO ? "DISPLAY" : s->page == SETTINGS_FILTERS ? "PICTURE FILTERS" : s->page == SETTINGS_WORLD ? "WORLD DETAIL" : s->page == SETTINGS_TEXT ? "TEXT AND MESSAGES" : s->page == SETTINGS_AUDIO ? "AUDIO SETTINGS" : s->page == SETTINGS_ADVANCED ? "ADVANCED: OVERRIDES, MAY BREAK THINGS" : s->page == SETTINGS_CONTROLS ? "CONTROLS" : "SETTINGS", 0xFFFFFFFFu);
    for (int row = s->top; row < s->top + shown && row < total; row++) {
        const int i = rows[row];
        const int y = y0 + 34 + (row - s->top) * 20, on = i == s->cursor;
        const int grey = i < NDEFS && !strcmp(DEFS[i].key, "era-pc") && era_locked(s);
        const uint32_t color = grey ? (on ? 0xFFA09060u : 0xFF707070u) : on ? 0xFFFFE060u : 0xFFD0D0D0u;
        if (on) put_text(px, w, h, x0 + 12, y, ">", color);
        if (i < NDEFS) {
            char v[64];
            const char *val = settings_value(s, i);
            if (!strcmp(DEFS[i].key, "present-scale")) {
                /* Picture detail is a multiplier on the original's 320 x 200. Show the screen lines it fills once its pixels have their 4:3
                 * shape (240 per step): 320n x 200n left out both that and the wide view's sides, and read as the wrong resolution. */
                const int is_auto = !strcmp(val, "auto");
                const int n = is_auto ? s_auto_scale : atoi(val);
                if (n < 1 || n > 16) snprintf(v, sizeof v, "< %s >", val);
                else if (is_auto) snprintf(v, sizeof v, "< auto: %dx, %dp >", n, 240 * n);
                else snprintf(v, sizeof v, "< %dx, %dp >", n, 240 * n);
            } else snprintf(v, sizeof v, "< %s >", val);
            put_text(px, w, h, x0 + 30, y, DEFS[i].label, color);
            put_text(px, w, h, x0 + 200, y, v, !grey && (s->custom[i][0] || s->value[i] != DEFS[i].def) ? 0xFF60B0FFu : color);
            if (!DEFS[i].live && changed(s,i)) put_text(px, w, h, x0 + 370, y, "*", 0xFF60E060u);
        } else put_text(px, w, h, x0 + 30, y, i == NDEFS ? "Save" : i == NDEFS + 1 ? "Watch last flight" :
                  i == NDEFS + 4 ? "Choose fixes..." : i == NDEFS + 5 ? "Watch a flight..." : i == NDEFS + 6 ? "Folders..." : i == NDEFS + 10 ? "Advanced..." : i == NDEFS + 11 ? "Audio..." :
                  i == NDEFS + SETTINGS_SHADER_ROW ? "RetroArch shader..." : i == NDEFS + SETTINGS_FILTERS_ROW ? "Picture filters..." : i == NDEFS + SETTINGS_WORLD_ROW ? "World detail..." :
                  i == NDEFS + SETTINGS_TEXT_ROW ? "Text and messages..." : i == NDEFS + SETTINGS_MANUAL_ROW ? "Game manual..." :
                  i == NDEFS + SETTINGS_RESTART_ROW ? (s->restart_armed ? "Restart the game? Press again" : "Restart the game") : i == NDEFS + 14 ? "Display..." : i == NDEFS + 15 ? "Controls..." : i == NDEFS + 12 ? "Reset all settings to default" : i == NDEFS + 13 ? "Back" : i == NDEFS + SETTINGS_QUIT_ROW ? "Quit OpenNighthawk" :
                  i >= NDEFS + SETTINGS_BIND_ROW && i < NDEFS + SETTINGS_BIND_ROW + SETTINGS_BINDS ? bind_label(i - NDEFS - SETTINGS_BIND_ROW) : "Close without saving", color);
        if (i >= NDEFS + SETTINGS_BIND_ROW && i < NDEFS + SETTINGS_BIND_ROW + SETTINGS_BINDS - 1) {
            const char *t = s->bind_text[i - NDEFS - SETTINGS_BIND_ROW];
            char v[24];
            snprintf(v, sizeof v, "%s", t[0] ? t : "-");
            if (strlen(t) > 21) memcpy(v + 18, "...", 4);
            put_text(px, w, h, x0 + 200, y, v, t[0] && t[0] != '(' ? 0xFF60B0FFu : color);   /* blue: bound; a bracketed text is the default */
        }
    }
    if (s->top > 0) put_text(px, w, h, x0 + pw - 40, y0 + 10, "^", 0xFF909090u);
    if (s->top + shown < total) put_text(px, w, h, x0 + pw - 24, y0 + 10, "v", 0xFF909090u);
    put_wrapped(px, w, h, x0 + 16, y0 + ph - 40 - HELP_LINES * 16, s->cursor < NDEFS ? settings_row_help(s, s->cursor) : action_help(s->cursor - NDEFS), 46, HELP_LINES, 0xFFB0B0B0u);
    const int fy = y0 + ph - 38;
    if (s->bind_target) {
        static const char *const ask[SETTINGS_BINDS] = { "Move the stick right", "Pull the stick back", "Push the throttle forward",
            "Press the cannon button", "Press the weapon button", "Flip the gear switch", "Flip the flaps switch",
            "Press the brake", "Press a button, hat or axis", "" };
        char line[64];
        if (s->bind_target - 1 == SBIND_KEY && s->bind_stage == 2) snprintf(line, sizeof line, "Press the key it should act as");
        else snprintf(line, sizeof line, "%s (Esc: cancel)", ask[(s->bind_target - 1) % SETTINGS_BINDS]);
        put_text(px, w, h, x0 + 16, fy, line, 0xFFFFE060u);
        put_text(px, w, h, x0 + 16, fy + 16, s->note, 0xFF909090u);
        return;
    }
    put_text(px, w, h, x0 + 16, fy, "Up/Down choose, Left/Right change,", 0xFF909090u);
    put_text(px, w, h, x0 + 16, fy + 16, s->note[0] ? s->note : s->page==SETTINGS_MAIN ? "* applies after restart." : "* applies after restart. Esc: back.", 0xFF909090u);
}
