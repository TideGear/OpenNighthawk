/* manual.c - the Manual tab's logic and text (see manual.h). */
#include "manual.h"

#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const double ZOOMS[] = { 1.0, 1.25, 1.5, 2.0, 2.5, 3.0, 4.0 };
enum { NZOOMS = sizeof ZOOMS / sizeof ZOOMS[0], LIST_X = 40, LIST_Y = MANUAL_TOP + 2, LIST_W = 560, LIST_TOP = LIST_Y + 28, LIST_H = 28 + MANUAL_CONTENTS_LINES * 16 + 14 };
#define STEP 0.15                       /* one press of an arrow, or a notch of the wheel: this much of the view */

static double limit(double v, double page, double view)        /* the page's edges stay at the view's */
{
    const double most = page > view ? 1.0 - view / page : 0.0;
    return v > most ? most : v < 0.0 ? 0.0 : v;
}

static void settle(manual_state *s) { s->x = limit(s->x, s->page_w, s->view_w); s->y = limit(s->y, s->page_h, s->view_h); }

static void show(manual_state *s, int page, int end)           /* end: at its foot, coming back from the next page */
{
    if (page < 0 || page >= s->pages) return;
    s->page = s->origin = page;
    s->y = end ? 1.0 : 0.0;
    s->reveal = 0;
    s->note = 0;
    settle(s);
}

/* ---- the search ---- */

static void show_hit(manual_state *s, int hit)
{
    s->hit = hit;
    show(s, manualtext_page_of(s->text, s->hits[hit].from), 0);
    s->reveal = 1;
}

/* The query has changed: the first place from the page where the search began. */
static void look_for(manual_state *s)
{
    const int from = s->origin;
    free(s->hits);
    s->hits = NULL;
    s->hit = 0;
    s->nhits = s->text && s->query[0] ? manualtext_find(s->text, s->query, &s->hits) : 0;
    if (!s->nhits) return;
    int i = 0;
    while (i < s->nhits && manualtext_page_of(s->text, s->hits[i].from) < from) i++;
    show_hit(s, i < s->nhits ? i : 0);
    s->origin = from;
}

/* The next place, or the one before; round the ends. Where the reader has turned to another page, from there. */
static void step_hit(manual_state *s, int by)
{
    if (!s->nhits) return;
    int i = s->hit + by;
    if (manualtext_page_of(s->text, s->hits[s->hit].from) != s->page) {
        for (i = 0; i < s->nhits && manualtext_page_of(s->text, s->hits[i].from) < s->page + (by < 0); ) i++;
        if (by < 0) i--;
    }
    show_hit(s, i < 0 ? s->nhits - 1 : i >= s->nhits ? 0 : i);
}

static void search_open(manual_state *s)
{
    if (!s->pages) return;
    s->contents = 0;
    s->note = 0;
    s->typed = -1;
    s->searching = s->text ? 1 : -1;
    s->query[0] = 0;
    s->origin = s->page;
    look_for(s);
}

void manual_type(manual_state *s, int c)
{
    if (c <= ' ' ? s->searching <= 0 || c != ' ' : c > '~') return;
    if (s->searching <= 0) {
        if (c != '/' && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z')) return;
        search_open(s);
        if (c == '/' || s->searching <= 0) return;
    }
    const size_t n = strlen(s->query);
    if (n + 1 >= sizeof s->query) return;
    s->query[n] = (char)c;
    s->query[n + 1] = 0;
    look_for(s);
}

int manual_marks(const manual_state *s, int *first)
{
    int n = 0;
    *first = 0;
    if (s->searching <= 0) return 0;
    for (int i = 0; i < s->nhits; i++) {
        const int page = manualtext_page_of(s->text, s->hits[i].from);
        if (page > s->page) break;
        if (page == s->page && !n++) *first = i;
    }
    return n;
}

/* A key while the search line is up; 0 for one that does what it does without it. */
static int search_press(manual_state *s, int key)
{
    const size_t n = strlen(s->query);
    if (key >= MANUAL_DIGIT0 && key < MANUAL_DIGIT0 + 10) { manual_type(s, '0' + key - MANUAL_DIGIT0); return 1; }
    switch (key) {
    case MANUAL_ESC: s->searching = 0; return 1;
    case MANUAL_FIND: search_open(s); return 1;
    case MANUAL_ENTER: case MANUAL_DOWN: case MANUAL_NEXT: step_hit(s, 1); return 1;
    case MANUAL_UP: case MANUAL_PREVIOUS: step_hit(s, -1); return 1;
    case MANUAL_BACKSPACE:
        if (!n) s->searching = 0;
        else { s->query[n - 1] = 0; look_for(s); }
        return 1;
    default: return 0;
    }
}

void manual_opened(manual_state *s)
{
    s->pages = 0;
    s->entries = NULL;
    s->count = 0;
    s->contents = 0;
    s->note = 0;
    s->typed = -1;
    s->wheel = 0;
    s->text = NULL;
    s->searching = s->reveal = 0;
    s->query[0] = 0;
    look_for(s);
}

const char *manual_note(const manual_state *s)
{
    static const struct { int pdf; const char *note; } NOTES[] = {
        {   5, "Surface-to-air missiles starts on printed page 79 (PDF 81), not 76." },
        {   6, "The Korea theatre is set in 1997, not 1996." },
        {  17, "In the game, Libya Strike Training starts on the runway at Suda Bay, Crete, not on the USS America." },
        {  19, "Cam Left and Cam Right are swapped here: M aims the tracking camera left and < (comma) aims it right, as in the appendix on PDF 176." },
        {  20, "Libya Strike Training takes off from the runway at Suda Bay, Crete (no carrier catapult). High speed never tears off the landing gear; it only adds drag and flashes the gear lamp above 250 knots." },
        {  21, "Libya Strike Training flies from Suda Bay, Crete to Tripoli and Sigonella; the route fits internal fuel, so no extra fuel tank is loaded." },
        {  22, "No extra fuel tank is carried on the default training mission. Opening the weapon bay or lowering the gear does not cancel accelerated time; Shift+X, enemy detection or releasing a weapon does." },
        {  23, "When the secondary objective is to photograph the missile boat, bay 2 carries a camera rather than a weapon. The armoury gives 1,000 feet (or a toss from 500 feet) as the minimum drop height for laser-guided bombs." },
        {  24, "Landing gear is key 6, not 8 (8 opens the weapon bay)." },
        {  25, "Maps is F3, not F2 (F2 changes the HUD mode). Libya Strike Training launches from Suda Bay, Crete rather than a carrier deck." },
        {  26, "Altitude raises your EMV only in the MicroProse version, and the landing gear only in the Lockheed version. A pink bar has no effect: you are detected when it turns yellow (ground) or white (aircraft)." },
        {  27, "Running the IR jammer does not reduce your airspeed. Details on the IR jammer are on printed page 82 (PDF 84). Leaving the 45-degree view works against most missiles, but not against the SA-10, SA-12, SA-N-6 and the radar AA-10." },
        {  31, "With the Lockheed F-117A selected, about one mission in ten is generated in daylight rather than night only." },
        {  32, "Libya Strike Training starts at Suda Bay, Crete, not on the USS America. The original does not pay more for all dangerous areas: Vietnam pays like easy Libya, and the Middle East, Desert Storm, Cuba and Korea get numbers meant for something else (corrected by fix D198)." },
        {  36, "The original armoury and debriefing misprint AGM-65D Maverick as AGM-650 (corrected by fix D196)." },
        {  37, "Individual weapon descriptions are on printed pages 146-155 (PDF 148-157); printed pages 137-139 hold the summary tables." },
        {  38, "View Left and View Right are swapped here: Shift < looks out the left window and Shift M looks out the right, as on PDF 21 and 176. Wide Angle widens the view from about 64 to about 103 degrees." },
        {  40, "Opening the bay or lowering the gear does not end accelerated time. Alt+Q asks for Y/N confirmation before leaving the flight." },
        {  42, "In all DOS releases, missions start with a white HUD at night and a green HUD by day -- the opposite of this page. F4 switches between them." },
        {  43, "The illustration copies AGM-650 from START's armoury typo (AGM-65D) and shows climbing VVI ticks alongside -70 to -90 degree dive bars. Flights start with GUN 650 (Alt+R in training sets 1000)." },
        {  44, "Each tick on the vertical velocity scale is about 1,900 feet per minute, not 100; follow the coloured landing arrow for a safe descent rate." },
        {  45, "Cam Left is M and Cam Right is < (comma). In AIR mode the target box size is constant and does not grow with weapon effectiveness. The gunsight looks back about 1 second, not 6." },
        {  46, "The drawing shows GUN 1000, but a flight starts with 650 rounds; only Alt+R in training gives 1000." },
        {  47, "Tracking camera range is 100 km by day and 50 km at night for ground targets, and 75 km by day and 37.5 km at night for aircraft." },
        {  48, "Cam Left is M and Cam Right is < (comma), as in the appendix on PDF 176." },
        {  50, "Your own EMV bar grows from the right and enemy signals from the left (as on PDF 26). High speed never rips off gear or flaps, and bailout survival depends on low speed and level attitude, not altitude. Altitude counts only in the MicroProse version, the gear only in the Lockheed version, and the IR jammer never." },
        {  51, "Enemy radar signals grow from the left of the EMV gauge and your own visibility bar from the right. A pink bar has no effect in the game: you are detected when it turns yellow or white." },
        {  52, "The IR jammer does not reduce airspeed. Flares and chaff last 9, 7, 5 or 3 seconds from Green to Elite." },
        {  53, "Systems never fail at random; only weapon hits or own-bomb blast cause damage. In the original game a fuel leak lights FIRE instead of FUEL (corrected by fix D195), and fire-control damage is not implemented." },
        {  54, "Fire Cannon is Backspace or joystick button 1 (button 2 fires the selected weapon, as on PDF 175)." },
        {  55, "The sample screen's printed leg times differ by 26:45 rather than 28:00, and the game draws one white fuel band (for the active leg), not two." },
        {  56, "ILS guides you to the nearest friendly or neutral airbase within 40 km north or south, as stated on PDF 67." },
        {  58, "The Overseas Long Tour ribbon is awarded at 10 missions, not 15. Combat Readiness is a ribbon awarded for completing a training mission." },
        {  63, "Speed never tears off the flaps or landing gear; extending them only reduces airspeed." },
        {  68, "ILS bars appear within 40 km, and at 500-1,000 feet the glide slope is met 5-9 km out. Step 4 is skipped in the numbering, and four VVI ticks are about 7,700 ft/min -- follow the approach arrow instead." },
        {  70, "The gunsight looks back about 1 second (not 6), and cannon shells fly for 4 seconds, about 7 km. Missiles do not fall 300-400 feet: they leave about 15 feet below you and fly at once." },
        {  71, "Weapon release is refused above 67.5 degrees of bank, but after release the game does not limit your pitch or roll while a laser bomb falls." },
        {  72, "ISC BB-1 is a misprint for ISCB-1, as on PDF 36. The danger zone around your own bomb depends on the enemy's skill: none on Green, about 3,000 feet on Elite. Only the ranging bar flashes when you are too low, and you need not keep the underside towards the target." },
        {  73, "The danger zone around your own bomb depends on the enemy's skill: none on Green, about 3,000 feet on Elite." },
        {  75, "A supply drop needs no low altitude: there is no lowest height and no loss of accuracy. It counts within 4 km of the beacon, in time." },
        {  77, "Print slip near the foot of the page: \"he plane is 'visible'\" means \"the plane is 'invisible'\"." },
        {  79, "In the original DOS game mountains do not block radar lines of sight (only 32 km grid radar-strength values apply). OpenNighthawk's Terrain masking setting adds line-of-sight ridge masking. Launching a weapon adds nothing to your EMV; the open bay does. Altitude counts only in the MicroProse version." },
        {  80, "In the original DOS game mountains do not block radar lines of sight. OpenNighthawk's Terrain masking setting adds line-of-sight ridge masking. With flaps out, 30% throttle does not keep the aircraft up: it stalls at about 110 knots. 50% holds about 195 knots with an EMV just as low." },
        {  82, "A decoy lasts 72, 56, 40 or 24 seconds from Green to Elite, not 20 to 60. Chaff lasts 9, 7, 5 or 3 seconds. The SA-10, SA-12 and SA-N-6 are not limited to a 45-degree view. Altitude raises your EMV only in the MicroProse version." },
        {  83, "Drop Chaff is key 2, not 1 (pressing 1 drops a flare, as on PDF 27, 52 and 175). The SA-10, SA-12, SA-N-6 and the radar AA-10 are not limited to a 45-degree view." },
        {  84, "The IR jammer costs no airspeed. Decoys last 72, 56, 40 or 24 seconds from Green to Elite." },
        {  85, "Flares burn for 9, 7, 5 or 3 seconds from Green to Elite. No missile homes on the IR jammer: second-generation ones only ignore it at close range." },
        {  86, "The 45-degree view does not hold for the SA-10, SA-12, SA-N-6 and the radar AA-10: they see you whichever way you turn." },
        {  88, "In the game a Sidewinder or AMRAAM that reaches an aircraft always destroys it, from any side." },
        {  89, "Missiles do not fall 300-400 feet before they fly, and never tumble after a launch in a turn or upside down. The Mainstay has no better protection than other aircraft." },
        {  90, "The gunsight looks back about 1 second, not 6 seconds. Firing the cannon does not raise your EMV." },
        {  92, "The AA-8's range in the game and on PDF 142 and 147 is 12 km, not 8 km." },
        {  95, "Enemy fighters need not be behind you: they fire their cannon whenever their nose is within about 6 degrees of you and you are within 8 km, also head-on, and at every skill level." },
        {  98, "The first paragraph under Conventional War (\"specified targets only\") belongs to Limited War on the previous page. The Falklands conflict was in 1982, not 1984." },
        { 100, "Being above or very near a SAM battery is not safe in the game: its radar sees straight up, and the SA-2, SA-5, SA-10 and SA-12 have no minimum range. A missile fired from very near often misses because it cannot turn in time." },
        { 102, "Bandar Khomenyi should read Bandar Khomeini. The original game misspells it too (corrected by fix D197)." },
        { 103, "Bandar Khomenyi should read Bandar Khomeini. The original game misspells it too (corrected by fix D197)." },
        { 105, "\"Khafi in the UAE\" refers to Dubai (shown on the map on PDF 102 and in PG.WLD). The heading Level of Conflict stands one paragraph too early." },
        { 106, "Sodanklya should read Sodankyla. The original game misspells it too (corrected by fix D197)." },
        { 108, "In NC.WLD Polyarnyy lies 32 km west of Pechenga (real geography places Polyarny east of Pechenga). Kildenstroy should read Kildinstroy; the original game misspells it too (corrected by fix D197)." },
        { 109, "The game's map has Gallivare as a friendly base, not a neutral one." },
        { 111, "Fixed SAM sites in Libya use only SA-2, SA-5 or SA-12 (never SA-10)." },
        { 112, "The heading Neutral Bases stands one paragraph too early. Al Badya should read Al Bayda, as in the game." },
        { 114, "Misspelled on this map: Stupsk is Slupsk, Poznam is Poznan, Grossenhaim is Grossenhain, Konmarno is Komarno and Neuberg is Neuburg. The original game misspells them too (corrected by fix D197)." },
        { 116, "The game has no SA-N-10. The real one is a small short-range missile, so SA-N-6 is probably meant. Stupsk is Slupsk, Grossenhaim is Grossenhain and Konmarno is Komarno; the original game misspells them too (corrected by fix D197)." },
        { 117, "Hanover is a town in CE.WLD, not an airbase you can fly from. Neuberg should read Neuburg; the original game misspells it too (corrected by fix D197)." },
        { 119, "Print slip: \"during the war with Iraq\" means the war with Iran." },
        { 120, "Middle East missions spawn MiG-23, MiG-29, MiG-31 and F-5 fighters (no MiG-21 or MiG-25). Mosul is called Iraq's second-largest city here, and Basra on PDF 125." },
        { 121, "Jordan's bases are enemy sites in ME.WLD and carry SA-2 and SA-5 (sometimes SA-12), not Hawk. Habbabiyah should read Habbaniyah, as in the game." },
        { 122, "Desert Storm's carrier in KU.WLD is CVN Theodore Roosevelt, not CV Constellation." },
        { 124, "The SA-6 is not in the game's missile table; fixed sites in Desert Storm carry SA-2, SA-5 or SA-12." },
        { 125, "Desert Storm's carrier is CVN Theodore Roosevelt, not CV Constellation. The second Samarra entry (chemical weapons plant) describes Baiji." },
        { 126, "Pnom Penh should read Phnom Penh, as on PDF 128. The original game misspells it too (corrected by fix D197)." },
        { 127, "Vietnam fixed SAM sites carry SA-2, SA-5 or SA-12 (not SA-10/11), and patrols fly MiG-23 and Yak-38; a MiG-29 can be the target of an interception." },
        { 128, "Constellation and Kitty Hawk are conventional carriers (CV), not nuclear (CVN)." },
        { 131, "Cuba's sites in CU.WLD still field SA-2 and SA-5 (sometimes SA-12, never SA-10), and Santiago has no SAM site. Ciego de Avilla should read Ciego de Avila, as in the game." },
        { 132, "The game's map has Guantanamo as a neutral base; you can still land there." },
        { 134, "North Korean sites carry SA-2, SA-5 and SA-8, sometimes the newer SA-12 or SA-13 (only Soviet Far East sites have SA-10/12), and Korea spawns MiG-17, 21, 23, 29 and Su-27." },
        { 135, "Sinuiji should read Sinuiju and Ch'ongin should read Ch'ongjin, as on the map on PDF 133 and in the game." },
        { 136, "Poltavka has no OTH radar in KO.WLD (only airfield and SA-10), and Korea spawns MiG-17, 21, 23, 29 and Su-27." },
        { 137, "Poltavka has no OTH radar in KO.WLD, and Korea's carriers are CVN Nimitz and CV America (not Constellation). Nachodka should read Nakhodka; the game and the map on PDF 133 have Nahodka." },
        { 139, "ISC B-1 should read ISCB-1. In the game's weapon table Maverick speed is 800 knots (not 700) and HARM speed is 1,200 knots (not 1,400). The camera's range is 8, 6, 4 or 2 km from Green to Elite, not 10." },
        { 141, "Game ratings: Penguin vs ships 6, Harpoon vs ships 8, HARM vs radars 8, Durandal vs runways 8; CBU-72 FAE also scores 6 vs depots/oil and 2 vs SAMs/radars; M61A1 cannon scores 1-3 across targets. ISC 5-1 is a misprint for ISCB-1." },
        { 142, "AMRAAM speed is 2,400 knots (about Mach 3.6 at sea level, as on PDF 139). The AA-6, the radar AA-7, the AA-9 and the AA-10 each turn one step better than printed." },
        { 143, "Where detail pages disagree with this table, the game follows this page for SA-11 (pulse), Hawk (Doppler) and SA-13 search range (125 km), and follows PDF 164 for SA-N-5 turning (very good). The SA-N-6 radar searches out to 320 km, as here." },
        { 145, "AMRAAM speed is 2,400 knots (about Mach 3.6 at sea level, as on PDF 139)." },
        { 147, "In the game the AA-6 turns one step better than printed (fair)." },
        { 148, "In the game the AA-10 (very good) and the AA-6 (fair) each turn one step better than printed." },
        { 149, "In the game the AA-7 radar missile turns one step better than printed (fair)." },
        { 150, "The game sets no highest altitude for launching a weapon." },
        { 151, "Print slip: the AGM-84A Harpoon is an anti-ship missile, not an \"anti-missile\". The game sets no highest altitude for launching a weapon." },
        { 152, "For laser-guided bombs the game's armoury gives 1,000 feet as the lowest height for level bombing, not 2,000." },
        { 154, "ISC B-1 should read ISCB-1, as on PDF 36." },
        { 157, "The camera's range is not nil: a photograph counts from within 8, 6, 4 or 2 km from Green to Elite." },
        { 158, "Visually guided missiles can be fooled: chaff and the ECM jammer work against the Tigercat and Seacat. Missiles have no altitude ceiling in the game (and player weapons have no maximum launch altitude); the Max Alt figures on PDF 143 and 159-164 are background text only." },
        { 159, "Missiles have no altitude ceiling in the game; the Max Altitude figures are background only." },
        { 160, "Missiles have no altitude ceiling in the game; the Max Altitude figures are background only." },
        { 161, "In the game's data SA-11 uses a pulse radar and MIM-23B Hawk uses a Doppler radar, matching PDF 143. Missiles have no altitude ceiling." },
        { 162, "Missiles have no altitude ceiling in the game; the Max Altitude figures are background only. The SA-N-6 radar searches out to 320 km, as on PDF 143." },
        { 163, "Missiles have no altitude ceiling in the game; the Max Altitude figures are background only." },
        { 164, "In the game's data SA-13 search range is 125 km (matching PDF 143) and SA-N-5 turning is very good (matching this page). Missiles have no altitude ceiling. Chaff and the ECM jammer fool the Tigercat and Seacat too." },
        { 169, "Total B-1B thrust is 120,000+ lb (four 30,000+ lb engines), not 120 lb." },
        { 172, "The MiG-31 is a two-seat aircraft, not single-seat." },
        { 177, "Training teleport keys are Alt+I, K, J and L (not Alt+cursor keys). Alt+N locks daylight or night, while the mission clock continues to run. Pressing Alt+T again switches training's effects off." },
        { 178, "Visually guided enemy missiles draw a yellow line (like radar missiles, as on PDF 47); white lines mark your own missiles. Your objective flashes on the satellite map, not on the tactical display, and your own aircraft is a small steady white arrow." },
        { 181, "Lights on the ground go on and off with the darkness only. Territory and alarm switch the navigation lights of other aircraft instead." },
    };
    if (!s || !s->text || s->pages != 184) return NULL;
    const int pdf = s->page + 1;
    for (unsigned i = 0; i < sizeof NOTES / sizeof NOTES[0]; i++)
        if (NOTES[i].pdf == pdf) return NOTES[i].note;
    return NULL;
}

void manual_loaded(manual_state *s, int pages, const pdfoutline_entry *entries, int count, const manualtext *text)
{
    s->text = text;
    s->pages = pages;
    s->entries = entries;
    s->count = count;
    if (s->page >= pages) { s->page = 0; s->zoom = 0; s->x = s->y = 0; }
}

int manual_section(const manual_state *s)
{
    int at = -1;
    for (int i = 0; i < s->count; i++) if (s->entries[i].page <= s->page && (at < 0 || s->entries[i].page >= s->entries[at].page)) at = i;
    if (at < 0) return -1;
    while (at > 0 && s->entries[at].page == s->page && s->entries[at - 1].page == s->page) at--;   /* the first of several that begin on this page */
    return at;
}

static void list_show(manual_state *s)
{
    if (s->cursor < 0) s->cursor = 0;
    if (s->cursor >= s->count) s->cursor = s->count - 1;
    if (s->cursor < s->top) s->top = s->cursor;
    if (s->cursor >= s->top + MANUAL_CONTENTS_LINES) s->top = s->cursor - MANUAL_CONTENTS_LINES + 1;
}

static void list_choose(manual_state *s)
{
    show(s, s->entries[s->cursor].page, 0);
    s->contents = 0;
}

static void zoom_by(manual_state *s, int step)
{
    const int to = s->zoom + step;
    if (to < 0 || to >= (int)NZOOMS || s->page_w <= 0 || s->page_h <= 0) return;
    const double k = ZOOMS[to] / ZOOMS[s->zoom];
    /* what is in the middle of the view stays there */
    const double cx = s->page_w > s->view_w ? s->x + s->view_w / s->page_w / 2 : 0.5, cy = s->page_h > s->view_h ? s->y + s->view_h / s->page_h / 2 : 0.5;
    s->zoom = to;
    s->page_w *= k; s->page_h *= k;
    s->x = cx - s->view_w / s->page_w / 2;
    s->y = cy - s->view_h / s->page_h / 2;
    settle(s);
}

/* Scroll by a part of the view; 1 when the page moved. */
static int scroll(manual_state *s, double right, double down)
{
    const double x = s->x, y = s->y;
    if (s->page_w <= 0 || s->page_h <= 0) return 0;
    s->x += right * s->view_w / s->page_w;
    s->y += down * s->view_h / s->page_h;
    settle(s);
    const double dx = s->x - x, dy = s->y - y;
    const int moved = dx > 1e-9 || dx < -1e-9 || dy > 1e-9 || dy < -1e-9;
    if (moved) s->reveal = 0;
    return moved;
}

static void turn(manual_state *s, int by) { show(s, s->page + by, 0); }

int manual_press(manual_state *s, int key, int repeat)
{
    if (key == MANUAL_NOTE) {
        if (!repeat && manual_note(s)) {
            s->note = !s->note;
            if (s->note) { s->contents = 0; s->typed = -1; s->searching = 0; }
        }
        return 0;
    }
    if (s->searching > 0) { if (search_press(s, key)) return 0; }
    else if (s->searching < 0) { s->searching = 0; if (key == MANUAL_ESC) return 0; }
    if (key == MANUAL_FIND) { search_open(s); return 0; }
    if (key == MANUAL_NEXT || key == MANUAL_PREVIOUS) {                         /* without the line: what was looked for last, or a new search */
        if (!s->pages) return 0;
        if (!s->nhits) { search_open(s); return 0; }
        s->contents = 0;
        s->note = 0;
        s->typed = -1;
        s->searching = 1;
        step_hit(s, key == MANUAL_NEXT ? 1 : -1);
        return 0;
    }
    if (s->contents) {
        switch (key) {
        case MANUAL_UP: s->cursor = s->cursor > 0 ? s->cursor - 1 : repeat ? 0 : s->count - 1; break;
        case MANUAL_DOWN: s->cursor = s->cursor + 1 < s->count ? s->cursor + 1 : repeat ? s->cursor : 0; break;
        case MANUAL_LEFT: do s->cursor--; while (s->cursor > 0 && s->entries[s->cursor].level); break;                    /* the chapter before */
        case MANUAL_RIGHT: { int i = s->cursor + 1; while (i < s->count && s->entries[i].level) i++; if (i < s->count) s->cursor = i; break; }
        case MANUAL_PAGEUP: s->cursor -= MANUAL_CONTENTS_LINES - 1; break;
        case MANUAL_PAGEDOWN: s->cursor += MANUAL_CONTENTS_LINES - 1; break;
        case MANUAL_HOME: s->cursor = 0; break;
        case MANUAL_END: s->cursor = s->count - 1; break;
        case MANUAL_ENTER: if (!repeat) list_choose(s); return 0;
        case MANUAL_ESC: case MANUAL_BACKSPACE: s->contents = 0; return 0;
        default: return 0;
        }
        list_show(s);
        return 0;
    }
    if (s->note && (key == MANUAL_ESC || key == MANUAL_BACKSPACE)) { s->note = 0; return 0; }
    if (key == MANUAL_ESC) {
        if (s->typed < 0) return 1;
        s->typed = -1;
        return 0;
    }
    if (!s->pages) return 0;
    if (key >= MANUAL_DIGIT0 && key < MANUAL_DIGIT0 + 10) {
        const int digit = key - MANUAL_DIGIT0;
        if (s->typed < 0) s->typed = digit;
        else if (s->typed < 1000) s->typed = s->typed * 10 + digit;
        return 0;
    }
    if (s->typed >= 0 && (key == MANUAL_ENTER || key == MANUAL_BACKSPACE)) {
        if (key == MANUAL_BACKSPACE) { s->typed = s->typed >= 10 ? s->typed / 10 : -1; return 0; }
        show(s, s->typed < 1 ? 0 : s->typed > s->pages ? s->pages - 1 : s->typed - 1, 0);
        s->typed = -1;
        return 0;
    }
    s->typed = -1;
    const int whole = s->page_h <= s->view_h + 0.5, next_ok = !repeat || !s->zoom;
    switch (key) {
    case MANUAL_UP: if (!scroll(s, 0, -STEP) && next_ok) show(s, s->page - 1, !whole); break;
    case MANUAL_DOWN: if (!scroll(s, 0, STEP) && next_ok) turn(s, 1); break;
    case MANUAL_LEFT: if (!scroll(s, -STEP, 0) && next_ok) turn(s, -1); break;
    case MANUAL_RIGHT: if (!scroll(s, STEP, 0) && next_ok) turn(s, 1); break;
    case MANUAL_PAGEUP: turn(s, -1); break;
    case MANUAL_PAGEDOWN: turn(s, 1); break;
    case MANUAL_HOME: show(s, 0, 0); break;
    case MANUAL_END: show(s, s->pages - 1, 0); break;
    case MANUAL_ZOOM_IN: zoom_by(s, 1); break;
    case MANUAL_ZOOM_OUT: zoom_by(s, -1); break;
    case MANUAL_ENTER:
        if (s->count && !repeat) {
            const int at = manual_section(s);
            s->note = 0;
            s->contents = 1;
            s->cursor = at < 0 ? 0 : at;
            s->top = s->cursor - MANUAL_CONTENTS_LINES / 2;
            if (s->top > s->count - MANUAL_CONTENTS_LINES) s->top = s->count - MANUAL_CONTENTS_LINES;
            if (s->top < 0) s->top = 0;
        }
        break;
    default: break;
    }
    return 0;
}

/* Whole notches: a touchpad sends many small parts of one. */
static int whole_notches(manual_state *s, double notches)
{
    if ((s->wheel > 0 && notches < 0) || (s->wheel < 0 && notches > 0)) s->wheel = 0;
    s->wheel += notches;
    const int n = (int)s->wheel;
    s->wheel -= n;
    return n;
}

void manual_wheel(manual_state *s, double notches, int zoom)
{
    int n;
    if (s->contents) {
        if (!(n = whole_notches(s, notches))) return;
        s->top -= 3 * n;
        if (s->top > s->count - MANUAL_CONTENTS_LINES) s->top = s->count - MANUAL_CONTENTS_LINES;
        if (s->top < 0) s->top = 0;
        if (s->cursor < s->top) s->cursor = s->top;
        if (s->cursor >= s->top + MANUAL_CONTENTS_LINES) s->cursor = s->top + MANUAL_CONTENTS_LINES - 1;
        return;
    }
    if (!s->pages || notches == 0) return;
    if (!zoom && scroll(s, 0, -notches * STEP)) { s->wheel = 0; return; }
    if (!(n = whole_notches(s, notches))) return;
    if (zoom) zoom_by(s, n > 0 ? 1 : -1);
    else show(s, s->page + (n > 0 ? -1 : 1), n > 0 && s->page_h > s->view_h + 0.5);
}

void manual_drag(manual_state *s, double dx, double dy)
{
    if (s->contents || s->page_w <= 0 || s->page_h <= 0) return;
    if (dx || dy) s->reveal = 0;
    s->x -= dx / s->page_w;
    s->y -= dy / s->page_h;
    settle(s);
}

static const char NOTE_CUE[] = "F1: note";
static const char NOTE_TAIL_TOC[] = "  Type: search  Enter: contents  +/-";
static const char NOTE_TAIL_PLAIN[] = "  Type to search  +/-: size  Esc: close";

static int note_cue_x(const manual_state *s)
{
    if (!manual_note(s) || s->contents || s->note || s->searching != 0 || s->typed >= 0) return -1;
    const char *tail = s->count ? NOTE_TAIL_TOC : NOTE_TAIL_PLAIN;
    return MANUAL_W - 12 - 8 * ((int)strlen(NOTE_CUE) + (int)strlen(tail));
}

int manual_point(manual_state *s, int x, int y, int click)
{
    if (s->note) {
        if (click) s->note = 0;
        return 1;
    }
    const int cx = note_cue_x(s);
    if (cx >= 0 && y >= MANUAL_BOTTOM + 2 && y < MANUAL_H - 2 && x >= cx && x < cx + 8 * (int)strlen(NOTE_CUE)) {
        if (click) s->note = 1;
        return 1;
    }
    if (!s->contents || x < LIST_X || x >= LIST_X + LIST_W || y < LIST_TOP) return 0;
    const int line = (y - LIST_TOP) / 16;
    if (line >= MANUAL_CONTENTS_LINES || s->top + line >= s->count) return 0;
    s->cursor = s->top + line;
    if (click) list_choose(s);
    return 1;
}

void manual_place(manual_state *s, double vw, double vh, double w, double h, double *x, double *y, double *pw, double *ph)
{
    const double fit = vw / w < vh / h ? vw / w : vh / h;
    s->view_w = vw; s->view_h = vh;
    s->page_w = w * fit * ZOOMS[s->zoom];
    s->page_h = h * fit * ZOOMS[s->zoom];
    manualtext_box b;
    if (s->reveal && s->searching > 0 && s->nhits && manualtext_boxes(s->text, s->hits[s->hit], &b, 1)) {
        s->x = (b.x0 + b.x1) / 2 / w - vw / s->page_w / 2;
        s->y = (b.y0 + b.y1) / 2 / h - vh / s->page_h / 2;
    }
    settle(s);
    *pw = s->page_w; *ph = s->page_h;
    *x = s->page_w > vw ? -s->x * s->page_w : (vw - s->page_w) / 2;
    *y = s->page_h > vh ? -s->y * s->page_h : (vh - s->page_h) / 2;
}

static void box(uint32_t *px, int x0, int y0, int w, int h, uint32_t fill, uint32_t edge)
{
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            px[y * MANUAL_W + x] = x < x0 + 2 || x >= x0 + w - 2 || y < y0 + 2 || y >= y0 + h - 2 ? edge : fill;
}

static void text(uint32_t *px, int x, int y, const char *t, uint32_t colour) { settings_text_at(px, MANUAL_W, MANUAL_H, x, y, t, colour); }

/* The footer while searching: what was typed, which of how many places this is and its page, the keys. The keys give way to a long query. */
static void search_line(const manual_state *s, uint32_t *px, int y)
{
    static const char *const KEYS[] = { "Enter: next  Up: back  Esc: close", "Esc: close" };
    char where[48] = "", line[MANUAL_QUERY + 16];
    int found = 0;
    for (const char *c = s->query; *c; c++) found |= *c != ' ';
    if (s->nhits) snprintf(where, sizeof where, "%d of %d, page %d", s->hit + 1, s->nhits, manualtext_page_of(s->text, s->hits[s->hit].from) + 1);
    else if (found) snprintf(where, sizeof where, "not found");
    else snprintf(where, sizeof where, "type a word");
    const int n = (int)strlen(s->query), all = 6 + n + 1 + 2 + (int)strlen(where) + 2;                  /* "Find: ", the query, its cursor */
    const char *keys = KEYS[all + (int)strlen(KEYS[0]) > 77];
    const int room = 77 - (int)strlen(keys) - (all - n), shown = n < room ? n : room;
    snprintf(line, sizeof line, "Find: %s_", s->query + n - shown);
    text(px, 12, y, line, 0xFFFFE060u);
    text(px, 12 + 8 * ((int)strlen(line) + 2), y, where, s->nhits ? 0xFFD0D0D0u : found ? 0xFFFF9060u : 0xFF909090u);
    text(px, MANUAL_W - 12 - 8 * (int)strlen(keys), y, keys, 0xFF909090u);
}

void manual_render(const manual_state *s, const char *message, uint32_t *px)
{
    char line[96];
    if (message) {
        box(px, 100, 140, 440, 104, 0xFF101820u, 0xFFA0A0A0u);
        settings_wrapped_at(px, MANUAL_W, MANUAL_H, 116, 154, message, 51, 5, 0xFFD0D0D0u);
    }
    if (s->contents) {
        box(px, LIST_X, LIST_Y, LIST_W, LIST_H, 0xFF101820u, 0xFFA0A0A0u);
        text(px, LIST_X + 16, LIST_Y + 8, "CONTENTS", 0xFFFFFFFFu);
        if (s->top > 0) text(px, LIST_X + LIST_W - 40, LIST_Y + 8, "^", 0xFF909090u);
        if (s->top + MANUAL_CONTENTS_LINES < s->count) text(px, LIST_X + LIST_W - 24, LIST_Y + 8, "v", 0xFF909090u);
        for (int i = s->top; i < s->top + MANUAL_CONTENTS_LINES && i < s->count; i++) {
            const pdfoutline_entry *e = &s->entries[i];
            const int y = LIST_TOP + (i - s->top) * 16, on = i == s->cursor, indent = 2 * (e->level < 6 ? e->level : 6);
            const uint32_t colour = on ? 0xFFFFE060u : e->level ? 0xFFD0D0D0u : 0xFF60C8D8u;
            if (on) box(px, LIST_X + 6, y, LIST_W - 12, 16, 0xFF283848u, 0xFF283848u);
            const int room = 59 - indent;
            snprintf(line, sizeof line, (int)strlen(e->title) > room ? "%.*s..." : "%.*s", (int)strlen(e->title) > room ? room - 3 : room, e->title);
            text(px, LIST_X + 24 + 8 * indent, y, line, colour);
            snprintf(line, sizeof line, "%4d", e->page + 1);
            text(px, LIST_X + LIST_W - 52, y, line, colour);
            if (on) text(px, LIST_X + 10, y, ">", colour);
        }
    }
    const char *note_msg = manual_note(s);
    if (s->note && note_msg) {
        enum { NX = 52, NW = 536, NCOLS = 63 };
        int nlines = settings_text_lines(note_msg, NCOLS);
        if (nlines > 12) nlines = 12;
        const int nh = 42 + nlines * 16, ny = MANUAL_TOP + (MANUAL_BOTTOM - MANUAL_TOP - nh) / 2;
        box(px, NX, ny, NW, nh, 0xFF101820u, 0xFFA0A0A0u);
        text(px, NX + 16, ny + 10, "NOTE FOR THIS PAGE", 0xFFFFE060u);
        settings_wrapped_at(px, MANUAL_W, MANUAL_H, NX + 16, ny + 30, note_msg, NCOLS, nlines, 0xFFD0D0D0u);
    }
    /* the footer: where the reader is on the left, the keys on the right */
    for (int y = MANUAL_BOTTOM + 2; y < MANUAL_H - 2; y++) for (int x = 0; x < MANUAL_W; x++) px[y * MANUAL_W + x] = 0xFF101820u;
    const int fy = MANUAL_BOTTOM + 5;
    if (s->searching > 0) { search_line(s, px, fy); return; }
    const int cx = note_cue_x(s);
    const char *keys = s->contents ? "Left/Right: chapter  Enter: open  Esc: back" :
                       s->note && note_msg ? "F1/Esc: back  Left/Right: page" :
                       s->typed >= 0 ? "Enter: go there  Esc: cancel" :
                       s->searching < 0 ? "Esc: back" : !s->pages ? "Esc: close" :
                       cx >= 0 ? (s->count ? NOTE_TAIL_TOC : NOTE_TAIL_PLAIN) :
                       s->text && s->count ? "Type to search  Enter: contents  +/-: size" : s->count ? "Enter: contents  +/-: size  Esc: close" : "Number: page  +/-: size  Esc: close";
    if (cx >= 0) text(px, cx, fy, NOTE_CUE, 0xFFFFE060u);
    text(px, MANUAL_W - 12 - 8 * (int)strlen(keys), fy, keys, 0xFF909090u);
    if (!s->pages) return;
    if (s->searching < 0) { text(px, 12, fy, "Only the game's own manual can be searched, not this file.", 0xFFFFE060u); return; }
    if (s->typed >= 0) { snprintf(line, sizeof line, "Go to page %d_ of %d", s->typed, s->pages); text(px, 12, fy, line, 0xFFFFE060u); return; }
    const int klen = (int)strlen(keys) + (cx >= 0 ? (int)strlen(NOTE_CUE) : 0);
    const int at = manual_section(s), used = snprintf(line, sizeof line, "Page %d of %d", s->page + 1, s->pages), room = 76 - klen - used - 2;
    text(px, 12, fy, line, 0xFFD0D0D0u);
    if (at >= 0 && room >= 8) {
        const char *t = s->entries[at].title;
        snprintf(line, sizeof line, (int)strlen(t) > room ? "%.*s..." : "%.*s", (int)strlen(t) > room ? room - 3 : room, t);
        text(px, 12 + 8 * (used + 2), fy, line, 0xFF60C8D8u);
    }
}
