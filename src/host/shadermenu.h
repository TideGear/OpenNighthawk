/* shadermenu.h - the RetroArch shader screen of the settings menu (rashader.h): choose a preset from a folder
 * browser, turn it off, choose which pictures it is used on and how many lines it sees, and move the preset's own
 * parameters with live sliders. Pure logic, no SDL: the host fills the directory listing and the parameters and acts
 * on the requests. */
#ifndef F117_SHADERMENU_H
#define F117_SHADERMENU_H
#include <stddef.h>
#include <stdint.h>

#define SM_PATH 260
#define SM_MAX_ENTRIES 1024             /* folders and presets listed in one folder (RetroArch's own crt folder holds a few dozen) */
#define SM_NAME 64
#define SM_FIRST_PARAM 4                /* main list: preset, Turn off, Use on, Lines, then the parameters */

typedef enum { SMK_UP, SMK_DOWN, SMK_LEFT, SMK_RIGHT, SMK_ENTER, SMK_ESC, SMK_BACKSPACE, SMK_PAGEUP, SMK_PAGEDOWN } shadermenu_key;

/* One of the preset's parameters: every one it declares, however many (big presets declare hundreds). */
typedef struct sm_param {
    char *name;                         /* whole: the key its saved value is set by */
    char desc[64];                      /* shortened if longer: only shown */
    float init, min, max, step, val;
} sm_param;

typedef struct shadermenu {
    int open, browsing;
    int prep;                           /* just opened by the menu: the host fills preset, options, parameters and dir, then clears this */
    int cursor, top;
    char preset[SM_PATH];               /* the preset in use ("" = none) */
    char status[160];                   /* what the host last learned: "12 passes" or why it would not load */
    int use_all;                        /* 1: every picture (Original, Enhanced, Remastered); 0: the Original picture only */
    int lines;                          /* a taller picture is box-filtered down to this many lines first; 0 = the full picture */
    int nparams, pcap;
    sm_param *p;
    /* the browser */
    char dir[SM_PATH];                  /* forward slashes, no trailing slash except a drive root ("D:/") */
    int nentries, bcursor, btop;
    char ename[SM_MAX_ENTRIES][SM_NAME];
    unsigned char eisdir[SM_MAX_ENTRIES];
    int list_want;                      /* the host should list dir into the entries (shadermenu_set_entry) */
    /* requests, cleared by the host */
    int load_req;  char load_path[SM_PATH];
    int off_req;
    int option_req;                     /* use_all or lines changed */
    int param_req;                      /* index + 1 of a parameter that changed */
    int closed;                         /* the screen was left: the host saves the choice */
} shadermenu;

/* The line counts the Lines row steps through (0 = the full picture). */
extern const int shadermenu_line_choices[4];

void shadermenu_open(shadermenu *m, const char *preset, const char *start_dir);
void shadermenu_clear_params(shadermenu *m);
void shadermenu_free(shadermenu *m);       /* the parameter list's memory */
int shadermenu_add_param(shadermenu *m, const char *name, const char *desc, float initial, float min, float max, float step, float value);
void shadermenu_clear_entries(shadermenu *m);
void shadermenu_add_entry(shadermenu *m, const char *name, int is_dir);   /* the host lists dir: folders first, then .slangp, sorted */
void shadermenu_set_status(shadermenu *m, const char *text);
int shadermenu_key_event(shadermenu *m, shadermenu_key k);                /* 1 when used */
void shadermenu_render(const shadermenu *m, uint32_t *px, int w, int h, int x0, int y0, int pw, int ph);
/* "name=value;name=value" for the parameters that differ from the preset's own values (what --shader-params and the ini
 * hold). Returns 0 if they did not all fit in n. */
int shadermenu_format_params(const shadermenu *m, char *out, size_t n);
/* The folder above dir (in place); a drive root stays. */
void shadermenu_parent(char *dir);

#endif
