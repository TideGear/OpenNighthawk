/* shadermenu.h - the RetroArch shader screen of the settings menu (rashader.h): choose a preset from a folder
 * browser, turn it off, and move the preset's own parameters with live sliders.
 * Pure logic, no SDL: the host fills the directory listing and the parameters and acts on the requests. */
#ifndef F117_SHADERMENU_H
#define F117_SHADERMENU_H
#include <stddef.h>
#include <stdint.h>

#define SM_PATH 260
#define SM_MAX_PARAMS 128
#define SM_MAX_ENTRIES 160
#define SM_NAME 64

typedef enum { SMK_UP, SMK_DOWN, SMK_LEFT, SMK_RIGHT, SMK_ENTER, SMK_ESC, SMK_BACKSPACE, SMK_PAGEUP, SMK_PAGEDOWN } shadermenu_key;

typedef struct shadermenu {
    int open, browsing;
    int prep;                           /* just opened by the menu: the host fills preset, parameters and dir, then clears this */
    int cursor, top;                    /* main list: row 0 the preset, row 1 Turn off, then the parameters */
    char preset[SM_PATH];               /* the preset in use ("" = none) */
    char status[160];                   /* what the host last learned: "12 passes" or why it would not load */
    int nparams;
    char pname[SM_MAX_PARAMS][48], pdesc[SM_MAX_PARAMS][64];
    float pval[SM_MAX_PARAMS], pmin[SM_MAX_PARAMS], pmax[SM_MAX_PARAMS], pstep[SM_MAX_PARAMS], pinit[SM_MAX_PARAMS];
    /* the browser */
    char dir[SM_PATH];                  /* forward slashes, no trailing slash except a drive root ("D:/") */
    int nentries, bcursor, btop;
    char ename[SM_MAX_ENTRIES][SM_NAME];
    unsigned char eisdir[SM_MAX_ENTRIES];
    int list_want;                      /* the host should list dir into the entries (shadermenu_set_entry) */
    /* requests, cleared by the host */
    int load_req;  char load_path[SM_PATH];
    int off_req;
    int param_req;                      /* index + 1 of a parameter that changed */
    int closed;                         /* the screen was left: the host saves the choice */
} shadermenu;

void shadermenu_open(shadermenu *m, const char *preset, const char *start_dir);
void shadermenu_clear_params(shadermenu *m);
int shadermenu_add_param(shadermenu *m, const char *name, const char *desc, float initial, float min, float max, float step, float value);
void shadermenu_clear_entries(shadermenu *m);
void shadermenu_add_entry(shadermenu *m, const char *name, int is_dir);   /* the host lists dir: folders first, then .slangp, sorted */
void shadermenu_set_status(shadermenu *m, const char *text);
int shadermenu_key_event(shadermenu *m, shadermenu_key k);                /* 1 when used */
void shadermenu_render(const shadermenu *m, uint32_t *px, int w, int h, int x0, int y0, int pw, int ph);
/* "name=value;name=value" for the parameters that differ from the preset's own values (what --shader-params and the ini hold) */
void shadermenu_format_params(const shadermenu *m, char *out, size_t n);
/* The folder above dir (in place); a drive root stays. */
void shadermenu_parent(char *dir);

#endif
