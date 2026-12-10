/* main.c — DarkSun app entry. M3: region viewport with arrow-key scrolling.
 *
 * Usage: dsun [-p null|sdl3|sdl3gpu] [-d DATADIR] [-r REGION_HEX] [-P PAL_ID]
 *             [--scene NAME] [--debug] [--fight] [-x CHUNK[,ENTRY]]
 *             [--ppm OUT] [--replay FILE] [--transcript FILE]
 *             [--frames N] [--inventory] [--party]
 * Defaults: -p sdl3, DATADIR=~/Games/DOS/DarkSun/SL/data, region 2, CPAL 300.
 *
 * F1 or the backquote key toggles the SDL3 debug console; --debug opens it
 * at startup and --debug --transcript writes its snapshot as DEBUG lines.
 *
 * With -x the app enters a dialogue context and runs that GPL chunk (entry
 * defaults to 1, the usual body offset); text/menu/input panels come from the
 * gpl_ui bridge, requests reach the world arms and their screens, and the
 * context is stepped on the script's result. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/* copyright (c) 2026 Lorenzo Giuliani */
#include "context.h"
#include "debug_console.h"
#include "hud.h"
#include "inventory.h"
#include "party.h"
#include "ui_canvas.h"
#include "ui_shell.h"
#include "vmui.h"
#include "engine/combat.h"
#include "engine/debug.h"
#include "engine/engine.h"
#include "engine/fade.h"
#include "engine/field.h"
#include "engine/fieldmap.h"
#include "engine/fonts.h"
#include "engine/items.h"
#include "engine/uiart.h"
#include "engine/uiwidget.h"
#include "engine/gpl.h"
#include "engine/gplui.h"
#include "engine/gplvm.h"
#include "engine/map.h"
#include "engine/platform.h"
#include "engine/res.h"
#include "engine/save.h"
#include "engine/ui.h"
#include "engine/uicmd.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_ARENA_BYTES (256u * 1024u * 1024u)
#define SCRATCH_ARENA_BYTES (8u * 1024u * 1024u)
#define REGION_ARENA_BYTES (128u * 1024u * 1024u)
#define FRAME_W DSUN_GAME_W
#define FRAME_H DSUN_GAME_H
/* Widescreen shell: a 16:9 UI canvas with the 320x200 game viewport
 * centered; the side margins are UI chrome (see ui_canvas.h). */
#define UI_W DSUN_UI_W
#define UI_H DSUN_UI_H
/* visible world rect (chrome margins hug it) */
#define VIEW_X DSUN_VIEW_X
#define VIEW_Y DSUN_VIEW_Y
#define VIEW_W DSUN_VIEW_W
#define VIEW_H DSUN_VIEW_H
/* game display rect (DOS 4:3, cropped by the canvas) */
#define WORLD_X DSUN_WORLD_X
#define WORLD_Y DSUN_WORLD_Y
#define WORLD_W DSUN_WORLD_W
#define WORLD_H DSUN_WORLD_H
/* VM overlays stay 1:1 in the visible world */
#define VM_X DSUN_VM_X
#define VM_Y DSUN_VM_Y
#define SCROLL_STEP 2 /* tiles per key press */
#define TICK_MS 100   /* fixed world step: 10 ticks per second */

/* Scripted scenes: the region and the party's entry tile. "arena" is the
 * Shattered Lands opening (RGN2A), entered through its south door at
 * (31,21); the tile in front of that door is open on the GMAP. The beast
 * handles are the arena's show fighters, the objects chunk 3's fight
 * mobilization makes hostile ("request 18, -87" / "request 18, -229"),
 * and chunk 74's fight wrapper runs against them. */
static const struct {
    const char *name;
    int region;
    int entry_x, entry_y;
    int32_t beast[2];
} SCENES[] = {
    {"arena", 0x2A, 31, 20, {-87, -229}},
};

/* RGN2A map cells of the arena's dark central platform (region render):
 * the staged opening bout plays there. The original request-14 handler
 * stages its actors relative to the active member; the MVP entry tile is
 * nine rows north of the platform, so anchor the layout on the platform
 * instead of the entry. */
#define ARENA_FIGHT_X 31
#define ARENA_FIGHT_Y 29

/* Request screens: the app's request callback shows the routed screen and
 * then runs the native arm. The bridge is a single instance per process. */
static gpl_ui *APP_UI;
static gpl_world *APP_WORLD;
static ds1_items *APP_ITEMS; /* party inventory model (NULL without a save) */
static dsun_region_view *APP_VIEW; /* current view, for effect anchors */
static gpl_vm *APP_VM;
static int APP_NEW_GAME;
static int APP_BOUT_PENDING;
static int APP_BOUT_AUTO;
static int APP_BOUT_PHASE;
static uint32_t APP_BOUT_SINCE;
static uint32_t APP_BOUT_LAST_TURN;
/* actors staged for the scripted bout; hidden when it ends */
static int32_t APP_BOUT_ACTORS[4];
static int APP_BOUT_NACTORS;
static int32_t APP_CAMERA_FOCUS;
static int APP_REGION;

enum {
    APP_BOUT_NONE = 0,
    APP_BOUT_PAN_IN,
    APP_BOUT_FIGHT,
    APP_BOUT_RESULT,
    APP_BOUT_PAN_OUT
};

typedef struct app_camera_pan {
    int active;
    float x0, y0, x1, y1;
    uint32_t start_ms, duration_ms;
} app_camera_pan;

static app_camera_pan APP_CAM_PAN;
static float APP_CAM_X, APP_CAM_Y;
static int APP_CAM_READY;
static uint32_t APP_NOW_MS;

typedef struct app_color_cycle {
    int first, count;
    int reload, counter;
} app_color_cycle;

static app_color_cycle APP_CYCLES[4] = {
    {1, 5, 2, 2},
    {6, 5, 2, 2},
    {11, 5, 2, 2},
    {240, 9, 2, 2}
};
static engine_palette APP_CYCLE_PAL;
static int APP_CYCLE_READY;
static uint32_t APP_CYCLE_LAST_MS;
static uint32_t APP_CYCLE_ACC_MS;

/* DAC palette fade (fn_233fc): the original re-runs its palette records
 * every 8th frame ([0x1194] -> 0x22f8:0x047c), so a new screen's palette
 * is reached over ENGINE_FADE_DEFAULT_TICKS 8-frame ticks rather than in
 * one upload.  Frames are counted from the poll loop. */
#define APP_FADE_FRAMES 8
static engine_fade APP_FADE;
static int APP_FADE_STARTED;  /* a palette went through apply once */
static int APP_FADE_FRAME;    /* frames since the last fade tick */
static int APP_LIVE_IDX;      /* DAC index behind the cycle rotation */

static void palette_cycle_reset(const engine_palette *pal);
static void palette_apply(engine_platform *plat, const engine_palette *pal);
static void palette_frame_tick(engine_platform *plat);
static void party_strip_reset(void);
static void action_bar_reset(void);
static void app_events_start(gpl_combat *c, uint32_t now);
static engine_arena *APP_GAME; /* for arena-owned combat objects */
static gpl_font APP_BODY;  /* Bitty: body text */
static gpl_font APP_TITLE; /* Anvil: headings and large labels */
static uiart APP_ART;      /* RESOURCE.GFF BMP/ICON art */
static uint8_t APP_SHELL_FRAME[UI_W * UI_H]; /* composed widescreen UI */
static ui_nine_slice APP_SHELL_BG; /* 13001 stone chrome around the viewport */
static int APP_SHELL_BG_OK;
static ui_chrome APP_CHROME; /* recorded dialogue chrome, when resolved */
static int APP_UI_ZOOM = 2;  /* DSUN_UI_ZOOM: maximum layout zoom */
static int APP_UI_ZOOM_EFF;  /* effective zoom last logged */

/* The dialogue band, from the records and verified against
 * capture/dsun_007.png: WIND 3007's client rect is 318x58 at (1,0); its BMP
 * 3007 background is 320 wide, so one frame column overlaps on each side
 * (window_x = -1). Inside it the EBOX face (BMP 4002) sits at (58,6), the
 * text inks at (58,8), the portrait plaque at (8,6) with its PORT face at
 * (16,13), and the pager buttons at (305,4)/(305,18). The BMP/ICON offsets
 * are panel-relative (panel origin 1,0); the plaque is screen-placed by the
 * picture panel. */
#define BAND_X 1
#define BAND_Y 0
#define BAND_W 318
#define BAND_H 58
#define BAND_WINDOW_X (-1)
#define BAND_WINDOW_Y 0
#define BAND_BOX_X 57
#define BAND_BOX_Y 6
#define BAND_TEXT_X 57
#define BAND_TEXT_Y 6 /* the game FONT's cell origin (its glyphs ink 2 rows down) */
#define BAND_TEXT_Y_BITTY 8 /* Bitty inks from the cell top: same ink line */
#define BAND_PLAQUE_X 8
#define BAND_PLAQUE_Y 6
#define BAND_FACE_X 8
#define BAND_FACE_Y 7
#define BAND_PAGER_X 304
#define BAND_PAGER_UP_Y 4
#define BAND_PAGER_DOWN_Y 18
static long (*APP_ORIG_REQUEST)(void *ud, int code, int32_t object, long a2,
                               long a3);
static long (*APP_ORIG_SERVICE)(void *ud, unsigned opcode,
                                const long *params, int nparams);

static long app_request(void *ud, int code, int32_t object, long a2, long a3)
{
    if (APP_UI) {
        int game = (APP_WORLD && APP_WORLD->game == 2) ? GPL_UI_GAME_DS2
                                                       : GPL_UI_GAME_DS1;
        gpl_ui_request_show_code(APP_UI, game, code, object, a2, a3);
    }
    if (APP_NEW_GAME && APP_WORLD && APP_WORLD->game == 1 && code == 14 &&
        APP_VM) {
        APP_BOUT_PENDING = 1;
        gpl_vm_request_suspend(APP_VM);
        return 0;
    }
    if (APP_NEW_GAME && APP_WORLD && APP_WORLD->game == 1 &&
        object == -2059) {
        if (code == 5)
            fprintf(stderr, "dsun: arena gate open requested\n");
        else if (code == 11 && a2 == 30 && a3 == 21)
            fprintf(stderr, "dsun: arena gate collision cleared\n");
    }
    return APP_ORIG_REQUEST ? APP_ORIG_REQUEST(ud, code, object, a2, a3) : 0;
}

/* Engine service opcodes are recorded in the signal log, then handled by the
 * world's service table; nothing a script asks for is silent. */
static long app_service(void *ud, unsigned opcode, const long *params,
                        int nparams)
{
    if (APP_UI && APP_UI->u)
        ui_signal_add(APP_UI->u, UI_SIGNAL_EFFECT, (int)opcode, nparams, 0, 0,
                      0,
                      gpl_opcode_name(opcode) ? gpl_opcode_name(opcode)
                                              : "service");
    return APP_ORIG_SERVICE ? APP_ORIG_SERVICE(ud, opcode, params, nparams)
                            : 0;
}

/* Field reads are counted so the resolver's use is observable in a run. */
static long field_reads;
static gpl_combat *APP_BATTLE; /* the script-fight callback's combat */

/* Character-record chain (field 0x47 -> char_index, then the second field
 * of `obj[X].47:NN`). Verified live in the mid-combat checkpoint: the
 * combat record's +0x04 indexes the 71-byte character-record array exactly
 * (charrec[i] max HP/psp match combat[i] current HP/psp for all four
 * members), so `obj[X].47:15` is "read field 0x15 of X's character
 * record" — the party roster entry, not the RDFF template.
 *
 * The modern engine has no 71-byte character records, so one is built from
 * the member: xp u32 at +0, high xp at +4, max HP at +8, max psp at +12
 * and stats at +0x18..+0x1d, which covers the fields the corpus reads
 * (0x2b -> +8 max HP, 0x2a -> +4 high xp, 0x15 -> +0x19, 0x11 -> +0x12). */
#define APP_CHARREC_LEN 71u
static int app_char_record(const gpl_party_member *m, uint8_t *rec)
{
    int i;
    if (!m || !rec)
        return 0;
    memset(rec, 0, APP_CHARREC_LEN);
    rec[0] = (uint8_t)(m->xp & 0xff);
    rec[1] = (uint8_t)((m->xp >> 8) & 0xff);
    rec[2] = (uint8_t)((m->xp >> 16) & 0xff);
    rec[3] = (uint8_t)((m->xp >> 24) & 0xff);
    memcpy(rec + 4, rec, 4);              /* high xp mirrors current xp */
    rec[8] = (uint8_t)(m->hp & 0xff);
    rec[9] = (uint8_t)((m->hp >> 8) & 0xff);
    rec[10] = rec[8];
    rec[11] = rec[9];
    rec[12] = m->combat[2];               /* max psp from the combat record */
    rec[13] = m->combat[3];
    for (i = 0; i < 6; i++)
        rec[0x18 + i] = m->stats[i];
    return 1;
}

/* Field 0x48 reads the record's object id (+0x06), which is the column the
 * original's entity scan matches when resolving an object id to a slot
 * (wiki/exe/gpl-field-resolver.md). The arena script compares it across two
 * party-bound slots and against a beast id; in the shipped data those
 * records carry the party's own ids, so the comparison reads like an
 * authoring mistake (a field that does not do what the script intends).
 * The fixture sets the ids when it needs the script's arming tail to run. */

/* Numeric fields. Party-bound objects read the verified type-2 field map
 * off their 58-byte combat record (0x44 psp, 0x49 status, 0x4d/0x4e/0x4f
 * item handles, ...; wiki/exe/gpl-field-resolver.md); field 0x48 is the
 * stand-in described above; everything else keeps the RDFF resolver. */
static long app_field(void *ud, unsigned object, const uint8_t *fields,
                      int depth, long pc)
{
    gpl_party_member *m;
    long v;
    field_reads++;
    m = depth >= 1 ? gpl_world_party_for_object(APP_WORLD, object)
                   : NULL;
    if (m) {
        if (depth >= 2 && fields[0] == 0x47) {
            long idx = dsun_field_read(m->combat, GPL_COMBAT_RECORD_LEN,
                                       DSUN_FIELD_TYPE_COMBAT, 0x47);
            gpl_party_member *pm = NULL;
            uint8_t rec[APP_CHARREC_LEN];
            if (idx >= 0 && idx < APP_WORLD->nparty)
                pm = &APP_WORLD->party[idx];
            v = (pm && app_char_record(pm, rec))
                    ? dsun_field_read(rec, APP_CHARREC_LEN,
                                      DSUN_FIELD_TYPE_CHAR, fields[1])
                    : 0;
        } else if (fields[0] == 0x13) {
            /* the name is a string field (app_strfield); a numeric
             * evaluation of it has no value */
            v = 0;
        } else {
            v = dsun_field_read(m->combat, GPL_COMBAT_RECORD_LEN,
                                DSUN_FIELD_TYPE_COMBAT, fields[0]);
        }
        if (getenv("DSUN_FIELD_DEBUG"))
            fprintf(stderr, "dsun: field obj %u .%02x -> %ld (party)\n",
                     object, fields[0], v);
        return v;
    }
    v = dsun_field_resolve(ud, object, fields, depth, pc);
    if (getenv("DSUN_FIELD_DEBUG"))
        fprintf(stderr, "dsun: field obj %u .%02x -> %ld\n", object,
                fields[0], v);
    return v;
}

/* String fields. Field 0x13 is the object's name. The arena's combatant
 * objects are RDFF templates 37.. ("Templar", "Click-tunk!", ...) that the
 * party binds to at the intro — the original game prints the bound party
 * member there (verified live: obj 0x8025 in the arena intro prints the main
 * character's name, not the template's). Anything unbound falls back to the
 * template name in the record. */
static const char *app_strfield(void *ud, unsigned object,
                                const uint8_t *fields, int depth, long pc)
{
    gpl_party_member *m =
        depth == 1 ? gpl_world_party_for_object(APP_WORLD, object) : NULL;
    if (m && fields[0] == 0x13 && m->name[0])
        return m->name;
    return dsun_field_resolve_str(ud, object, fields, depth, pc);
}

/* Start a triggered script in a dialogue context; the main loop runs it.
 * Object triggers run in the owner's context: the world's current-object
 * register (the one hunt/flee/go act on) follows the trigger's NAME, which
 * is what the mobilization handler relies on ("hunt -87" hunts from the
 * attacker's side). */
static void app_trigger_context(gpl_vm *vm, int32_t object)
{
    gpl_party_member *mainp;
    gpl_object *actor;
    if (!vm || !APP_WORLD)
        return;
    mainp = gpl_world_main(APP_WORLD);
    gpl_vm_set(vm, "GNAM", 32, APP_WORLD->interaction_mode);
    gpl_vm_set(vm, "GNAM", 36, APP_REGION);
    gpl_vm_set(vm, "GNAM", 37,
               mainp ? mainp->object : DS1_PARTY_HANDLE_BASE);
    gpl_vm_set(vm, "GNAM", 38, object);
    gpl_vm_set(vm, "GNAM", 39, object);
    gpl_vm_set(vm, "GNAM", 40, object);
    gpl_vm_set(vm, "GNAM", 42, APP_WORLD->money);
    actor = gpl_world_find_object(APP_WORLD, object);
    if (actor) {
        gpl_vm_set(vm, "GNAM", 33, actor->x);
        gpl_vm_set(vm, "GNAM", 34, actor->y);
        gpl_vm_set(vm, "GNAM", 35, 0);
    }
}

static void trigger_start(dsun_context_stack *ctx, long chunk, size_t entry,
                          const char *what)
{
    if (dsun_context_enter(ctx, DSUN_CTX_DIALOGUE, chunk, entry) == 0)
        fprintf(stderr, "dsun: context stack full, %s dropped\n", what);
    else
        fprintf(stderr, "dsun: %s -> chunk %ld entry %zu\n", what, chunk,
                entry);
}

static void trigger_start_object(dsun_context_stack *ctx, gpl_world *w,
                                 const gpl_trigger *t, const char *what)
{
    if (w && t && t->object != -1)
        w->self = t->object;
    if (t)
        app_trigger_context(APP_VM, t->object);
    trigger_start(ctx, t->chunk, t->entry, what);
}

/* Area triggers on the tile the main character just entered: move
 * (0x68/0x6A) and door (0x69/0x6B) variants. */
static void dispatch_area(dsun_context_stack *ctx, gpl_vm *vm, int x, int y)
{
    static const unsigned kinds[] = {0x68, 0x69, 0x6A, 0x6B};
    size_t i;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        const gpl_trigger *t = gpl_vm_find_area_trigger(vm, kinds[i], x, y);
        if (t) {
            trigger_start(ctx, t->chunk, t->entry, "area trigger");
            return;
        }
    }
}

/* Entity triggers on the object under the main character, tried in the order
 * talk, use, pickup, look. */
static int dispatch_entity(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           const gpl_object *mainobj)
{
    static const unsigned kinds[] = {0x6E, 0x6D, 0x6C, 0x70, 0x66};
    static const char *const names[] = {"talk", "use", "pickup", "usewith",
                                        "look"};
    int32_t target;
    size_t i;
    if (!mainobj || !vm || !w)
        return 0;
    target = gpl_world_object_at(w, mainobj->x, mainobj->y, mainobj->id);
    if (target == 0)
        return 0;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        const gpl_trigger *t = gpl_vm_find_object_trigger(vm, kinds[i], target);
        if (t) {
            trigger_start(ctx, t->chunk, t->entry, names[i]);
            return 1;
        }
    }
    return 0;
}

/* Idle (0x6F) triggers fire when their object has no orders. At scene start
 * every object is idle; the arena's opening announcement is registered this
 * way. Exploration later re-dispatches them as their state becomes ready. */
static int dispatch_idle_ready(dsun_context_stack *ctx, gpl_vm *vm,
                               gpl_world *w)
{
    int i, n;
    if (!ctx || !vm || !w)
        return 0;
    n = gpl_vm_trigger_count(vm);
    for (i = 0; i < n; i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(vm, i);
        gpl_object *o;
        if (!t || t->kind != 0x6F || t->object == -1)
            continue;
        o = gpl_world_find_object(w, t->object);
        if (!o || o->order != GPL_ORDER_NONE)
            continue;
        w->self = t->object;
        app_trigger_context(vm, t->object);
        trigger_start(ctx, t->chunk, t->entry, "idle trigger");
        return 1;
    }
    return 0;
}

static void dispatch_idle(dsun_context_stack *ctx, gpl_vm *vm)
{
    int i, n;
    if (!ctx || !vm)
        return;
    n = gpl_vm_trigger_count(vm);
    for (i = 0; i < n; i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(vm, i);
        if (t && t->kind == 0x6F) {
            if (APP_WORLD && t->object != -1)
                APP_WORLD->self = t->object;
            app_trigger_context(vm, t->object);
            trigger_start(ctx, t->chunk, t->entry, "idle trigger");
        }
    }
}

/* In-LOS / not-in-LOS triggers (0x1B/0x1C) fire once when the party closes
 * to `aux` tiles of their object (the fight flow arms them on mobilization:
 * "inlostrigger 89, 74, -87, 5" starts the arena fight). Tile distance is
 * Chebyshev; the original ray-casts, which the world's get_los covers for
 * the direct queries a script makes itself. */
static void dispatch_los(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w)
{
    int i, n;
    if (!ctx || !vm || !w)
        return;
    n = gpl_vm_trigger_count(vm);
    for (i = 0; i < n; i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(vm, i);
        gpl_object *o, *p;
        int k, inside = 0;
        if (!t || t->fired || (t->kind != 0x1B && t->kind != 0x1C))
            continue;
        o = gpl_world_find_object(w, t->object);
        if (!o)
            continue;
        for (k = 0; k < w->nparty && !inside; k++) {
            p = gpl_world_find_object(w, w->party[k].object);
            if (!p)
                continue;
            inside = abs(p->x - o->x) <= t->aux && abs(p->y - o->y) <= t->aux;
        }
        if ((t->kind == 0x1B) != (inside != 0))
            continue; /* 0x1B wants inside, 0x1C wants outside */
        gpl_vm_trigger_fire(vm, i);
        w->self = t->object;
        fprintf(stderr, "dsun: los trigger %s chunk %ld entry %zu\n",
                t->kind == 0x1B ? "inlos" : "notinlos", (long)t->chunk,
                t->entry);
        trigger_start(ctx, t->chunk, t->entry,
                      t->kind == 0x1B ? "inlos trigger" : "notinlos trigger");
        return; /* one firing per pass: a re-armed fight starts once */
    }
}

/* --- arena fight ------------------------------------------------------- */

static int app_region_travel(engine_arena **region_arena,
                             dsun_region_view **view, gpl_world **world,
                             gpl_vm *vm, gpl_host *host,
                             dsun_context_stack *ctx, gpl_ui *gui, ui *u,
                             engine_platform *plat, const char *datadir,
                             int *region, int *have_region,
                             engine_palette *pal, int keep_triggers,
                             int gate_auto, int32_t destination, int32_t x,
                             int32_t y)
{
    gpl_campaign_state campaign;
    gff_file *res, *gpl, *obj;
    engine_arena *next_arena;
    dsun_region_view *next_view;
    gpl_world *next_world;
    gpl_party_member *mainp;
    gpl_object *mainobj;
    char path[512];
    int old_region = *region;
    int rc;

    if (!*view || !*world || destination <= 0 || destination >= 255)
        return 0;
    gpl_world_campaign_save(*world, &campaign);
    res = (*view)->res;
    gpl = (*view)->gpl;
    obj = (*view)->obj;
    next_arena = engine_arena_create(REGION_ARENA_BYTES);
    if (!next_arena)
        return 0;
    next_view = (dsun_region_view *)engine_arena_alloc(
        next_arena, sizeof(*next_view), 8);
    snprintf(path, sizeof(path), "%s/RGN%02X.GFF", datadir,
             (unsigned)destination);
    if (!next_view ||
        region_view_init_shared(next_view, next_arena, path, res, gpl, obj) != 0) {
        engine_arena_destroy(next_arena);
        return 0;
    }
    next_world = gpl_world_create(next_arena, MAP_W, MAP_H);
    if (!next_world || region_view_world_fill(next_view, next_world) < 0) {
        engine_arena_destroy(next_arena);
        return 0;
    }
    gpl_world_campaign_restore(next_world, &campaign);
    mainp = gpl_world_main(next_world);
    if (!mainp) {
        engine_arena_destroy(next_arena);
        return 0;
    }
    mainobj = gpl_world_add_object(next_world, mainp->object, x, y, mainp->type);
    if (!mainobj) {
        engine_arena_destroy(next_arena);
        return 0;
    }
    /* the followers arrive with the leader, grouped at the entry tile */
    gpl_world_party_gather(next_world);

    party_strip_reset(); /* the old party figures belong to the old region */
    action_bar_reset();
    gpl_ui_detach(gui);
    engine_arena_destroy(*region_arena);
    *region_arena = next_arena;
    *view = next_view;
    *world = next_world;
    *region = (int)destination;
    APP_REGION = (int)destination;
    APP_WORLD = next_world;
    gpl_world_host_init(host, next_world);
    next_world->game = 1;
    APP_ORIG_REQUEST = host->request;
    host->request = app_request;
    APP_ORIG_SERVICE = host->service;
    host->service = app_service;
    gpl_vm_trigger_reset(vm, keep_triggers);

    u->depth = 0;
    u->menu = NULL;
    u->input = NULL;
    u->wait = NULL;
    u->combat = NULL;
    u->picture = NULL;
    u->transition = NULL;
    u->request = NULL;
    if (APP_CHROME.box)
        ui_push(u, UI_PANEL_CONSOLE, BAND_X, BAND_Y, BAND_W, BAND_H, NULL);
    else
        ui_push(u, UI_PANEL_CONSOLE, 0, FRAME_H - FRAME_H / 3, FRAME_W,
                FRAME_H / 3, NULL);
    if (ui_top(u))
        ui_top(u)->hidden = 1; /* opens with the first speech */
    gpl_ui_attach(gui, u, vm);
    gpl_ui_set_gate_auto(gui, gate_auto);
    APP_UI = gui;
    dsun_context_init(ctx);
    dsun_context_enter(ctx, DSUN_CTX_EXPLORATION, -1, 0);

    *have_region = region_view_palette(next_view, 300, pal) == 0;
    if (*have_region) {
        palette_cycle_reset(pal);
        palette_apply(plat, pal);
    }
    rc = gpl_vm_run_master(vm, (int32_t)destination);
    fprintf(stderr, "dsun: travel %d -> %d at (%d,%d): master rc=%d steps=%ld "
                    "triggers=%d\n",
            old_region, (int)destination, (int)x, (int)y, rc,
            gpl_vm_steps(vm), gpl_vm_trigger_count(vm));
    fprintf(stderr, "dsun: campaign: %d members (main: %s)\n",
            next_world->nparty, mainp->name);
    if (rc != 0)
        return -1;
    dispatch_area(ctx, vm, (int)x, (int)y);
    return 1;
}

static int place_party_around(gpl_world *world, int32_t *party);

static gpl_object *stage_actor(gpl_world *world, int32_t handle, int sprite,
                               int x, int y)
{
    gpl_object *o = gpl_world_find_object(world, handle);
    int sx = x, sy = y;
    if (!gpl_world_walkable(world, sx, sy) &&
        !gpl_world_find_open(world, x, y, &sx, &sy))
        return NULL;
    if (!o)
        o = gpl_world_add_object(world, handle, sx, sy, 0);
    if (!o)
        return NULL;
    o->x = sx;
    o->y = sy;
    o->sprite = sprite;
    return o;
}

/* Put a new screen's palette up.  The first one (video init) is uploaded
 * as-is; after that the screen fades from what is shown toward it, the
 * original's DAC record step (fn_233fc -> fn_980:0x2a61). */
static void palette_apply(engine_platform *plat, const engine_palette *pal)
{
    if (!pal)
        return;
    if (!APP_FADE_STARTED) {
        if (plat->palette_upload)
            plat->palette_upload(plat, pal);
        engine_fade_start(&APP_FADE, pal, pal, ENGINE_FADE_DEFAULT_TICKS);
        APP_FADE_STARTED = 1;
    } else {
        engine_fade_start(&APP_FADE, engine_fade_current(&APP_FADE), pal,
                          ENGINE_FADE_DEFAULT_TICKS);
        engine_fade_step(&APP_FADE);
        if (plat->palette_upload)
            plat->palette_upload(plat, engine_fade_current(&APP_FADE));
    }
    APP_FADE_FRAME = 0;
}

/* One poll of the app loop: every 8th frame advance the fade and re-push
 * the interpolated palette (the original's [0x1194] cadence).  The colour
 * rotation is folded in so a re-upload never loses it to a fade step. */
static void palette_frame_tick(engine_platform *plat)
{
    if (++APP_FADE_FRAME < APP_FADE_FRAMES)
        return;
    APP_FADE_FRAME = 0;
    if (!APP_FADE.active)
        return;
    engine_fade_step(&APP_FADE);
    if (APP_CYCLE_READY) {
        APP_CYCLE_PAL = *engine_fade_current(&APP_FADE);
        APP_CYCLE_PAL.r[APP_LIVE_IDX] = APP_CYCLE_PAL.r[255];
        APP_CYCLE_PAL.g[APP_LIVE_IDX] = APP_CYCLE_PAL.g[255];
        APP_CYCLE_PAL.b[APP_LIVE_IDX] = APP_CYCLE_PAL.b[255];
    }
    if (plat->palette_upload)
        plat->palette_upload(plat, engine_fade_current(&APP_FADE));
}

static void palette_cycle_reset(const engine_palette *pal)
{
    int i;
    if (!pal)
        return;
    APP_CYCLE_PAL = *pal;
    APP_LIVE_IDX = 255;
    APP_CYCLE_READY = 1;
    APP_CYCLE_LAST_MS = APP_NOW_MS;
    APP_CYCLE_ACC_MS = 0;
    for (i = 0; i < 4; i++)
        APP_CYCLES[i].counter = APP_CYCLES[i].reload;
}

static void palette_cycle_rotate(engine_palette *pal, int first, int count)
{
    int last = first + count - 1;
    int i;
    uint8_t r, g, b;
    if (!pal || count <= 0 || first < 0 || last > 255 || first == APP_LIVE_IDX)
        return;
    r = pal->r[last];
    g = pal->g[last];
    b = pal->b[last];
    for (i = last; i > first; i--) {
        pal->r[i] = pal->r[i - 1];
        pal->g[i] = pal->g[i - 1];
        pal->b[i] = pal->b[i - 1];
    }
    pal->r[first] = r;
    pal->g[first] = g;
    pal->b[first] = b;
}

/* Copy the rotating colour into the live entry (255) and drop the
 * scratch copy, then push the palette. */
static void palette_cycle_publish(engine_platform *plat)
{
    if (APP_LIVE_IDX >= 0 && APP_LIVE_IDX < 255) {
        APP_CYCLE_PAL.r[APP_LIVE_IDX] = APP_CYCLE_PAL.r[255];
        APP_CYCLE_PAL.g[APP_LIVE_IDX] = APP_CYCLE_PAL.g[255];
        APP_CYCLE_PAL.b[APP_LIVE_IDX] = APP_CYCLE_PAL.b[255];
    }
    if (plat->palette_upload)
        plat->palette_upload(plat, &APP_CYCLE_PAL);
}

static void palette_cycle_advance(engine_platform *plat, uint32_t now)
{
    uint32_t dt;
    int changed = 0, i;
    if (!APP_CYCLE_READY)
        return;
    dt = now - APP_CYCLE_LAST_MS;
    APP_CYCLE_LAST_MS = now;
    if (dt > 250)
        dt = 250;
    APP_CYCLE_ACC_MS += dt;
    while (APP_CYCLE_ACC_MS >= 83) {
        APP_CYCLE_ACC_MS -= 83;
        for (i = 0; i < 4; i++) {
            app_color_cycle *c = &APP_CYCLES[i];
            if (--c->counter > 0)
                continue;
            c->counter = c->reload;
            APP_LIVE_IDX = c->first;
            palette_cycle_rotate(&APP_CYCLE_PAL, c->first, c->count);
            changed = 1;
            if (getenv("DSUN_PALETTE_DEBUG"))
                fprintf(stderr, "dsun: palette cycle range %d+%d at %ums\n",
                        c->first, c->count, now);
        }
    }
    if (changed)
        palette_cycle_publish(plat);
}

static float ease_in_out_quad(float t)
{
    if (t < 0.0f)
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    if (t < 0.5f)
        return 2.0f * t * t;
    t = 1.0f - t;
    return 1.0f - 2.0f * t * t;
}

static void camera_object_target(const gpl_object *o, float *x, float *y)
{
    float max_x = (float)(MAP_W * TILE - FRAME_W);
    float max_y = (float)(MAP_H * TILE - FRAME_H);
    *x = o ? (float)o->x * TILE + TILE / 2.0f - FRAME_W / 2.0f
           : APP_CAM_X;
    *y = o ? (float)o->y * TILE + TILE - FRAME_H / 2.0f : APP_CAM_Y;
    if (*x < 0.0f)
        *x = 0.0f;
    if (*y < 0.0f)
        *y = 0.0f;
    if (*x > max_x)
        *x = max_x;
    if (*y > max_y)
        *y = max_y;
}

static void camera_pan_start(float x, float y, uint32_t duration_ms)
{
    APP_CAM_PAN.active = 1;
    APP_CAM_PAN.x0 = APP_CAM_X;
    APP_CAM_PAN.y0 = APP_CAM_Y;
    APP_CAM_PAN.x1 = x;
    APP_CAM_PAN.y1 = y;
    APP_CAM_PAN.start_ms = APP_NOW_MS;
    APP_CAM_PAN.duration_ms = duration_ms ? duration_ms : 1;
    fprintf(stderr,
            "dsun: camera pan (%.0f,%.0f) -> (%.0f,%.0f) over %ums\n",
            APP_CAM_PAN.x0, APP_CAM_PAN.y0, x, y, APP_CAM_PAN.duration_ms);
}

static int camera_pan_update(uint32_t now)
{
    float t, e;
    if (!APP_CAM_PAN.active)
        return 0;
    t = (float)(now - APP_CAM_PAN.start_ms) /
        (float)APP_CAM_PAN.duration_ms;
    e = ease_in_out_quad(t);
    APP_CAM_X = APP_CAM_PAN.x0 + (APP_CAM_PAN.x1 - APP_CAM_PAN.x0) * e;
    APP_CAM_Y = APP_CAM_PAN.y0 + (APP_CAM_PAN.y1 - APP_CAM_PAN.y0) * e;
    APP_CAM_READY = 1;
    if (t >= 1.0f) {
        APP_CAM_PAN.active = 0;
        fprintf(stderr, "dsun: camera pan complete at (%.0f,%.0f)\n",
                APP_CAM_X, APP_CAM_Y);
        return 0;
    }
    return 1;
}

static gpl_combat *start_arena_bout(engine_arena *game, gpl_world *world,
                                    dsun_context_stack *ctx)
{
    int32_t party[GPL_WORLD_MAX_PARTY], foes[3];
    int nparty = 0, nfoes = 0, saved_nparty;
    gpl_party_member *ally;
    gpl_object *mage;
    gpl_combat *c;

    if (!game || !world || !ctx)
        return NULL;
    gpl_world_combat_place(world);
    /* the original layout relative to the active member: Celgor x-3,
     * rampager x+3, sligs x+3 at y-2/y+2; the base is the platform centre */
    mage = stage_actor(world, -296, 296, ARENA_FIGHT_X - 3, ARENA_FIGHT_Y);
    APP_BOUT_NACTORS = 0;
    if (mage)
        APP_BOUT_ACTORS[APP_BOUT_NACTORS++] = mage->id;
    {
        gpl_object *r =
            stage_actor(world, -171, 171, ARENA_FIGHT_X + 3, ARENA_FIGHT_Y);
        gpl_object *s1 = stage_actor(world, -40001, 269, ARENA_FIGHT_X + 3,
                                     ARENA_FIGHT_Y - 2);
        gpl_object *s2 = stage_actor(world, -40002, 269, ARENA_FIGHT_X + 3,
                                     ARENA_FIGHT_Y + 2);
        if (r) {
            foes[nfoes++] = r->id;
            APP_BOUT_ACTORS[APP_BOUT_NACTORS++] = r->id;
        }
        if (s1) {
            foes[nfoes++] = s1->id;
            APP_BOUT_ACTORS[APP_BOUT_NACTORS++] = s1->id;
        }
        if (s2) {
            foes[nfoes++] = s2->id;
            APP_BOUT_ACTORS[APP_BOUT_NACTORS++] = s2->id;
        }
    }
    if (!mage || nfoes == 0)
        return NULL;
    fprintf(stderr,
            "dsun: arena bout stage: Celgor (%d,%d), rampager (%d,%d), "
            "sligs (%d,%d)/(%d,%d)\n",
            ARENA_FIGHT_X - 3, ARENA_FIGHT_Y, ARENA_FIGHT_X + 3,
            ARENA_FIGHT_Y, ARENA_FIGHT_X + 3, ARENA_FIGHT_Y - 2,
            ARENA_FIGHT_X + 3, ARENA_FIGHT_Y + 2);
    /* The real party fights the bout (request 14 sets its allegiance to 4,
     * so it joins); Celgor the defiler fights alongside as an extra ally.
     * The party members carry their character-record stats, class, level and
     * spells, which gpl_combat_begin turns into combatants. */
    nparty = place_party_around(world, party);
    saved_nparty = world->nparty;
    ally = gpl_world_add_party(world, mage->id, 0, 0, 180);
    if (ally) {
        snprintf(ally->name, sizeof(ally->name), "Celgor");
        ally->ac = 2;
        ally->stats[0] = 20;
        ally->stats[1] = 18;
        ally->stats[2] = 18;
        ally->stats[3] = 18;
        ally->stats[4] = 18;
        ally->stats[5] = 18;
        /* The arena intro is a very powerful defiler: level 9 with
         * fireball/lightning/magic missile, so the auto bout is
         * spell-driven as well as melee. */
        ally->level = 9;
        ally->group = 3; /* wizard (casting class); defiler melee is minor */
        ally->spells[0] = 28; /* FIREBALL */
        ally->spells[1] = 33; /* LIGHTNING BOLT */
        ally->spells[2] = 9;  /* MAGIC MISSILE */
        ally->nspells = 3;
        party[nparty++] = ally->object;
    }
    c = gpl_combat_create(game, world);
    if (c)
        gpl_combat_set_items(c, APP_ITEMS);
    if (!c || gpl_combat_begin(c, party, nparty, foes, nfoes) != 1) {
        world->nparty = saved_nparty;
        return NULL;
    }
    world->nparty = saved_nparty;
    APP_CAMERA_FOCUS = mage ? mage->id : 0;
    APP_BOUT_AUTO = 1;
    APP_BOUT_PHASE = APP_BOUT_PAN_IN;
    APP_BOUT_SINCE = APP_NOW_MS;
    APP_BOUT_LAST_TURN = APP_NOW_MS;
    if (mage) {
        float tx, ty;
        camera_object_target(mage, &tx, &ty);
        camera_pan_start(tx, ty, 1200);
    }
    dsun_context_enter(ctx, DSUN_CTX_COMBAT, -1, 0);
    fprintf(stderr, "dsun: arena bout: %d party vs %d foes, focus=%d\n",
            nparty, nfoes, (int)APP_CAMERA_FOCUS);
    return c;
}

/* --- modern party strip -------------------------------------------------
 * The left band: portrait slots with quick HP info, shown only
 * while exploration has no other chrome (no dialogue band, picture, menu,
 * request or combat card). Clicking a slot makes that member the leader;
 * the follow trail is reset so the party re-ranks around the choice. */
/* Left band (shared with hud.h). */
#define PARTY_STRIP_X HUD_PARTY_X
#define PARTY_STRIP_Y HUD_PARTY_Y
#define PARTY_SLOT_W HUD_PARTY_W
#define PARTY_SLOT_H HUD_PARTY_STEP
#define PARTY_SLOT_MAX 4

/* Retained party-UI state: the strip is driven by what the world (and thus
 * the GPL VM) pushed into the party, never by the VM's current script
 * context. A noorders script can run without making the portraits blink. */
typedef struct app_party_slot {
    int32_t object;
    int figure; /* base-figure index 0..13 (race/gender appearance) */
    int hp;
    int max_hp;
    int main;
    char name[GPL_WORLD_NAME_LEN];
} app_party_slot;

static app_party_slot APP_PARTY[PARTY_SLOT_MAX];
static int APP_PARTY_N;
static dsun_hud APP_HUD;
static party_ui APP_PARTY_VIEW;
static int APP_SHELL_READY;

static void party_strip_reset(void)
{
    APP_PARTY_N = 0;
}

/* Copy the shared party state into the retained strip model. Safe without a
 * VM and independent of the active context. */
static void party_ui_sync(gpl_world *w)
{
    int i;
    APP_PARTY_N = 0;
    if (!w)
        return;
    for (i = 0; i < w->nparty && i < PARTY_SLOT_MAX; i++) {
        gpl_party_member *m = &w->party[i];
        APP_PARTY[i].object = m->object;
        APP_PARTY[i].figure = m->figure;
        APP_PARTY[i].hp = m->hp;
        APP_PARTY[i].max_hp = m->max_hp > 0 ? m->max_hp : m->hp;
        APP_PARTY[i].main = m->main;
        snprintf(APP_PARTY[i].name, sizeof(APP_PARTY[i].name), "%s",
                 m->name);
        APP_PARTY_N++;
    }
}

/* The original character screen shows the race/gender base figure, not a
 * dialogue PORT face: RESOURCE BMP 20000+figure is that standing portrait
 * (48x95-ish). The strip crops its top-centre into the 32x32 slot, so a
 * character looks like the figure it walks around as. */
static const res_bitmap *party_figure(int figure)
{
    const uiart_sprite *sp;
    if (figure < 0 || figure > 13)
        return NULL;
    sp = uiart_get(&APP_ART, UIART_BMP, 20000 + figure);
    return sp && sp->ok ? &sp->bm : NULL;
}

/* Any dialogue/menu/request overlay that should stop a queued walk when it
 * opens (a walk that triggers a speech is exactly the case the player needs
 * to react to). */
static int app_ui_modal(const gpl_ui *gui)
{
    if (!gui)
        return 0;
    if (gui->console && !gui->console->hidden)
        return 1;
    return gui->picture.open || gui->menu_pending || gui->input_pending ||
           gui->yn_pending || gui->request.open || gui->transition.open;
}

static int party_strip_active(gpl_world *w, gpl_ui *gui,
                              gpl_combat *battle)
{
    if (!w || APP_PARTY_N <= 0)
        return 0;
    if (APP_BOUT_PHASE != APP_BOUT_NONE || battle)
        return 0;
    /* only visible chrome hides the strip; a script running in a dialogue
     * context with no text up must not make it flicker */
    if (!gui)
        return 1;
    if (gui->console && !gui->console->hidden)
        return 0; /* the dialogue band is open */
    if (gui->picture.open || gui->menu_pending || gui->input_pending ||
        gui->yn_pending || gui->request.open || gui->transition.open)
        return 0;
    return 1;
}

static int party_strip_click(gpl_world *w, int mx, int my)
{
    int i;
    if (!w)
        return 0;
    for (i = 0; i < APP_PARTY_N; i++) {
        int x = PARTY_STRIP_X, y = PARTY_STRIP_Y + i * PARTY_SLOT_H;
        if (mx < x || mx >= x + PARTY_SLOT_W || my < y ||
            my >= y + HUD_PARTY_H)
            continue;
        if (APP_PARTY[i].main || APP_PARTY[i].hp <= 0)
            return 1;
        if (!gpl_world_set_main(w, APP_PARTY[i].object))
            return 0;
        gpl_world_party_trail_reset(w);
        {
            int k;
            for (k = 0; k < APP_PARTY_N; k++)
                APP_PARTY[k].main = k == i;
        }
        fprintf(stderr, "dsun: leader -> %s\n",
                gpl_world_main(w) ? gpl_world_main(w)->name : "?");
        return 1;
    }
    return 0;
}

/* --- modern action bar --------------------------------------------------
 * Vertical icon column in the right band: the pointer commands (walk/look/
 * attack, the original's 16x16 button plates), the turn control and the
 * selected character's known powers. Buttons are sized by the art (icons
 * are 16x16, so an 18x18 slot with a 1 px frame); the action name is a
 * hover tooltip to the left of the band instead of a printed label, so
 * text never changes the geometry. Casting effects are documented in
 * OpenDS docs/spell-catalogue-ds1.md and spell-effects.md. */
typedef enum {
    APP_ACT_ACTION = 0, /* turn control (end turn) */
    APP_ACT_CMD,        /* one-shot pointer command (attack/move/look) */
    APP_ACT_PSI,
    APP_ACT_SPELL
} app_action_kind;

typedef struct app_action {
    char label[16];
    char name[48];
    app_action_kind kind;
    int id;
    int icon; /* UIART_ICON id, 0 = no art (the label stands in) */
} app_action;

#define APP_ACTION_MAX 64
/* The action column lives in the right band (hud.h owns the geometry). */
#define APP_ACTION_VISIBLE HUD_ACTION_VISIBLE

/* ICON art: the game-menu command plates (16x16, three states) and the
 * hourglass that replaces the pointer while the game processes a command.
 * Power icons are computed the way DSUN.EXE does it (resident routine at
 * 0x5585b/0x558e6: the stored power id minus one, compared against 138):
 * spells 1..138 use ICON 21000+id-1, psionics 139..172 use ICON
 * 3000+id-139. Both families are 16x16. */
#define APP_ICON_CMD_ATTACK 10112 /* crossed swords */
#define APP_ICON_CMD_MOVE 10110   /* arrow */
#define APP_ICON_CMD_LOOK 10111   /* eye */
#define APP_ICON_END 6010         /* hourglass */
#define APP_ICON_MORE 2094        /* down arrow */
#define APP_ICON_SPELL_BASE 21000 /* + spell id - 1 */
#define APP_ICON_PSI_BASE 3000    /* + psionic id - 139 */

/* One-shot pointer commands: a bar click arms one, the next world click
 * performs it, and the pointer returns to its contextual behaviour. */
enum {
    APP_CMD_NONE = 0,
    APP_CMD_ATTACK = 1,
    APP_CMD_MOVE = 2,
    APP_CMD_LOOK = 3
};

/* The pointer is contextual (no walk/attack/look mode): it is the arrow on
 * open ground, the eye over an interactable object, and the sword over an
 * enemy (with the red-slash overlay when that enemy cannot be attacked). */
static app_action APP_ACTIONS[APP_ACTION_MAX];
static int APP_ACTION_N;
static int APP_ACTION_PAGE;
static int32_t APP_ACTION_LEADER;
static int APP_ACTION_READY;
static int APP_ACTION_IN_BATTLE;
static int APP_CURSOR_X = -1, APP_CURSOR_Y = -1;
static int APP_CURSOR_ATTACK_OK; /* hover feedback: sword vs red sign */
static int APP_CURSOR_LAST_OK = -1;
static int APP_ACTION_PICK;      /* set by action_bar_click, consumed by app */
static int APP_ACTION_PICK_KIND;
static int APP_ACTION_PICK_ID;
static int APP_CMD;              /* armed one-shot command, APP_CMD_* */
static int APP_BAR_HOVER = -2;   /* last hovered slot, -1 = none */
static char APP_LOOK_MSG[80];    /* combat look result, shown in the card */
static uint32_t APP_LOOK_UNTIL;
/* End-of-move stance menu: the original opens this popup when a click
 * produces neither a move nor an attack. */
static ui_menu APP_COMBAT_MENU;

/* A click on a tile queues a short walk (and, for an object, the interaction
 * that follows it). The budget keeps the engine from pathfinding across the
 * whole region on one click: longer paths are refused outright. */
#define APP_PATH_LIMIT 8
typedef struct app_queue {
    int active;
    int32_t actor;
    int tx, ty;       /* goal tile (an adjacent tile for an interaction) */
    int32_t target;   /* interaction object, 0 = plain move */
    unsigned kind;    /* trigger kind to run on arrival */
    int budget;       /* remaining walk steps */
    uint32_t next_ms;
} app_queue;
static app_queue APP_QUEUE;
static int APP_UI_WAS_OPEN;

static void action_bar_reset(void)
{
    APP_ACTION_N = 0;
    APP_ACTION_PAGE = 0;
    APP_ACTION_LEADER = 0;
    APP_ACTION_READY = 0;
}

static void spin_name(const dsun_region_view *view, int id, char *out,
                      size_t cap)
{
    const gff_chunk *c;
    const uint8_t *b;
    size_t i, n = 0;
    if (!out || cap == 0)
        return;
    out[0] = '\0';
    c = view && view->res ? gff_find(view->res, "SPIN", id) : NULL;
    if (!c) {
        snprintf(out, cap, "POWER %d", id);
        return;
    }
    b = gff_file_bytes(view->res) + c->location;
    for (i = 0; i < c->length && n + 1 < cap; i++) {
        unsigned char ch = b[i];
        if (ch == ':' || ch == '\r' || ch == '\n')
            break;
        if (ch >= 32 && ch < 127)
            out[n++] = (char)ch;
    }
    while (n > 0 && out[n - 1] == ' ')
        n--;
    out[n] = '\0';
    if (!n)
        snprintf(out, cap, "POWER %d", id);
}

/* 6-character button label: the first word, or its head when too long. */
static void action_label(const char *name, char *out, size_t cap)
{
    size_t n = 0;
    if (!out || cap == 0)
        return;
    while (*name == ' ')
        name++;
    while (*name && *name != ' ' && n + 1 < cap)
        out[n++] = *name++;
    out[n] = '\0';
}

static void action_push(const char *name, app_action_kind kind, int id,
                        int icon)
{
    app_action *a;
    if (APP_ACTION_N >= APP_ACTION_MAX)
        return;
    a = &APP_ACTIONS[APP_ACTION_N++];
    memset(a, 0, sizeof(*a));
    snprintf(a->name, sizeof(a->name), "%s", name);
    action_label(name, a->label, sizeof(a->label));
    a->kind = kind;
    a->id = id;
    a->icon = icon;
}

/* The three pointer commands are always offered: in a fight they select the
 * combat action instead of the contextual pointer; outside it they force the
 * attack/look trigger on the clicked object, and MOVE walks there instead of
 * interacting. */
static void action_push_commands(void)
{
    action_push("ATTACK", APP_ACT_CMD, APP_CMD_ATTACK, APP_ICON_CMD_ATTACK);
    action_push("MOVE", APP_ACT_CMD, APP_CMD_MOVE, APP_ICON_CMD_MOVE);
    action_push("LOOK", APP_ACT_CMD, APP_CMD_LOOK, APP_ICON_CMD_LOOK);
}

static gpl_party_member *party_member_of(gpl_world *w, int32_t object)
{
    int i;
    if (!w)
        return NULL;
    for (i = 0; i < w->nparty; i++)
        if (w->party[i].object == object)
            return &w->party[i];
    return NULL;
}

/* The action bar follows the character whose turn it is: the active party
 * combatant during a fight, otherwise the leader. */
static void action_bar_sync(const dsun_region_view *view, gpl_world *w,
                            gpl_combat *battle)
{
    gpl_party_member *leader = NULL;
    int32_t actor = 0;
    int in_battle = 0, i;
    if (!w)
        return;
    if (battle && gpl_combat_active(battle)) {
        combatant *cur = gpl_combat_current(battle);
        if (cur && cur->side == 0)
            actor = cur->object;
        in_battle = 1;
    }
    if (actor)
        leader = party_member_of(w, actor);
    if (!leader)
        leader = gpl_world_main(w);
    if (!leader)
        return;
    if (APP_ACTION_READY && APP_ACTION_LEADER == leader->object &&
        APP_ACTION_IN_BATTLE == in_battle)
        return;
    APP_ACTION_LEADER = leader->object;
    APP_ACTION_READY = 1;
    APP_ACTION_IN_BATTLE = in_battle;
    APP_ACTION_PAGE = 0;
    APP_ACTION_N = 0;
    action_push_commands();
    if (in_battle) {
        /* WAIT and END were the same engine action (end the turn and run
         * the enemies), so the bar offers the one hourglass button */
        action_push("END TURN", APP_ACT_ACTION, 3, APP_ICON_END);
        /* the active character's known powers, with the catalogue icons;
         * the engine only resolves the four offensive spells it models, so
         * an unsupported pick reports that instead of casting */
        for (i = 0; i < GPL_PSI_SLOTS; i++) {
            char name[48];
            if (!leader->psi_known[i])
                continue;
            spin_name(view, 139 + i, name, sizeof(name));
            action_push(name, APP_ACT_PSI, 139 + i, APP_ICON_PSI_BASE + i);
        }
        for (i = 0; i < GPL_SPELL_SLOTS; i++) {
            char name[48];
            int id = 1 + i;
            if (!leader->spell_known[i])
                continue;
            spin_name(view, id, name, sizeof(name));
            action_push(name, APP_ACT_SPELL, id,
                        id >= 1 && id <= 138 ? APP_ICON_SPELL_BASE + id - 1
                                             : 0);
        }
        return;
    }
    for (i = 0; i < GPL_PSI_SLOTS; i++) {
        char name[48];
        if (!leader->psi_known[i])
            continue;
        spin_name(view, 139 + i, name, sizeof(name));
        action_push(name, APP_ACT_PSI, 139 + i, APP_ICON_PSI_BASE + i);
    }
    for (i = 0; i < GPL_SPELL_SLOTS; i++) {
        char name[48];
        int id = 1 + i;
        if (!leader->spell_known[i])
            continue;
        spin_name(view, id, name, sizeof(name));
        action_push(name, APP_ACT_SPELL, id,
                    id >= 1 && id <= 138 ? APP_ICON_SPELL_BASE + id - 1 : 0);
    }
}

/* Vertical action column geometry shared by the hover test and the click
 * router: slot i is at (HUD_ACTION_X, HUD_ACTION_Y + i*HUD_ACTION_STEP). */
static int action_slot_at(int mx, int my)
{
    int i;
    if (mx < HUD_ACTION_X || mx >= HUD_ACTION_X + HUD_ACTION_H)
        return -1;
    for (i = 0; i < APP_ACTION_VISIBLE; i++) {
        int y = HUD_ACTION_Y + i * HUD_ACTION_STEP;
        if (my >= y && my < y + HUD_ACTION_H)
            return i;
    }
    return -1;
}

static int party_slot_at(int mx, int my)
{
    int i;
    for (i = 0; i < APP_PARTY_N; i++) {
        int x = PARTY_STRIP_X, y = PARTY_STRIP_Y + i * PARTY_SLOT_H;
        if (mx >= x && mx < x + PARTY_SLOT_W && my >= y &&
            my < y + HUD_PARTY_H)
            return i;
    }
    return -1;
}

/* Fill the Clay HUD snapshot from the retained party/action models. This is
 * the one place the live game state meets the widget layer: portraits and
 * leader/hover/dead states from gpl_world's party, button icons, labels and
 * the armed state from the current actor's items and powers. */
static void hud_fill(dsun_hud *h, int strip_on, int bar_on, int mx, int my)
{
    int i, shown, hot, strip_hot;
    const char *tip = NULL;

    hud_clear(h);
    h->party_on = strip_on;
    h->bar_on = bar_on;
    strip_hot = party_slot_at(mx, my);
    if (strip_on) {
        for (i = 0; i < APP_PARTY_N; i++) {
            const app_party_slot *p = &APP_PARTY[i];
            dsun_hud_slot *s = hud_add_party(h);
            if (!s)
                break;
            s->name = p->name;
            s->hp = p->hp;
            s->max_hp = p->max_hp;
            s->main = p->main;
            s->dead = p->hp <= 0;
            s->clickable = !p->main && !s->dead;
            s->hover = strip_hot == i && s->clickable;
            s->selected = 0;
            s->figure = party_figure(p->figure);
            snprintf(s->hp_text, sizeof(s->hp_text), "%d", p->hp);
            snprintf(s->info, sizeof(s->info), "%s HP %d/%d", p->name,
                     p->hp, p->max_hp);
        }
    }
    if (!bar_on || APP_ACTION_N <= 0)
        return;
    shown = APP_ACTION_N > APP_ACTION_VISIBLE ? APP_ACTION_VISIBLE - 1
                                              : APP_ACTION_N;
    for (i = 0; i < APP_ACTION_VISIBLE; i++) {
        const app_action *src = NULL;
        dsun_hud_action *a;
        const uiart_sprite *sp;
        int more = 0;
        if (i < shown)
            src = &APP_ACTIONS[APP_ACTION_PAGE + i];
        else if (APP_ACTION_N > APP_ACTION_VISIBLE && i == shown)
            more = 1;
        else
            break;
        a = hud_add_action(h);
        if (!a)
            break;
        if (more) {
            a->name = "More";
            a->more = 1;
            sp = uiart_get(&APP_ART, UIART_ICON, APP_ICON_MORE);
        } else {
            a->name = src->name;
            a->label = src->label;
            a->armed = src->kind == APP_ACT_CMD && APP_CMD == src->id;
            sp = uiart_get(&APP_ART, UIART_ICON, src->icon);
        }
        a->icon = sp && sp->ok ? &sp->bm : NULL;
    }
    hot = action_slot_at(mx, my);
    h->hover = hot >= 0 && hot < h->nslots ? hot : -1;
    if (h->hover >= 0)
        tip = h->slots[h->hover].name;
    if (getenv("DSUN_UI_DEBUG") && h->hover != APP_BAR_HOVER) {
        APP_BAR_HOVER = h->hover;
        fprintf(stderr, "dsun: bar hover %s\n", tip ? tip : "-");
    }
}

static int action_bar_click(int mx, int my)
{
    int i, shown;
    if (APP_ACTION_N <= 0)
        return 0;
    i = action_slot_at(mx, my);
    if (i < 0)
        return 0;
    shown = APP_ACTION_N > APP_ACTION_VISIBLE ? APP_ACTION_VISIBLE - 1
                                              : APP_ACTION_N;
    if (APP_ACTION_N > APP_ACTION_VISIBLE && i == shown) {
        APP_ACTION_PAGE += shown;
        if (APP_ACTION_PAGE >= APP_ACTION_N)
            APP_ACTION_PAGE = 0;
        return 1;
    }
    if (i < shown) {
        const app_action *a = &APP_ACTIONS[APP_ACTION_PAGE + i];
        if (a->kind == APP_ACT_CMD) {
            /* one-shot: the next world click performs it */
            APP_CMD = a->id;
            fprintf(stderr, "dsun: action %s (armed)\n", a->name);
            return 1;
        }
        APP_ACTION_PICK = 1;
        APP_ACTION_PICK_KIND = a->kind;
        APP_ACTION_PICK_ID = a->id;
        fprintf(stderr, "dsun: action %s\n", a->name);
        return 1;
    }
    return 0;
}

/* --- mouse interaction (queued walks and interactions) ------------------ */

static int mouse_world(int mx, int my, int *wx, int *wy)
{
    if (APP_CAM_X <= 0 && APP_CAM_Y <= 0)
        return 0;
    *wx = (int)APP_CAM_X + mx;
    *wy = (int)APP_CAM_Y + my;
    return 1;
}

static combatant *combatant_of(gpl_combat *c, int32_t object)
{
    int i;
    if (!c)
        return NULL;
    for (i = 0; i < c->nactors; i++)
        if (c->actors[i].object == object)
            return &c->actors[i];
    return NULL;
}

static int combat_objects_adjacent(gpl_combat *c, combatant *a, combatant *b)
{
    gpl_object *oa, *ob;
    int dx, dy;
    if (!c || !a || !b)
        return 0;
    oa = gpl_world_find_object(c->world, a->object);
    ob = gpl_world_find_object(c->world, b->object);
    if (!oa || !ob)
        return 0;
    dx = oa->x - ob->x;
    dy = oa->y - ob->y;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx <= 1 && dy <= 1 && (dx || dy);
}

/* Path distance in tiles from the actor to the target's tile, or -1 when
 * the target cannot be reached. Adjacent needs 0 movement; a distance of d
 * needs d-1 walk steps. */
static int combat_reach_dist(gpl_combat *c, combatant *a, combatant *b)
{
    gpl_object *oa, *ob;
    int nx, ny, dist = 0;
    if (!c || !a || !b)
        return -1;
    oa = gpl_world_find_object(c->world, a->object);
    ob = gpl_world_find_object(c->world, b->object);
    if (!oa || !ob)
        return -1;
    if (!gpl_world_path_step(c->world, oa->x, oa->y, ob->x, ob->y, &nx, &ny,
                             &dist))
        return -1;
    return dist;
}

static int combat_attack_ready(gpl_combat *c, combatant *target)
{
    combatant *a;
    int dist;
    if (!c || !target || !gpl_combat_active(c))
        return 0;
    a = gpl_combat_current(c);
    if (!a || !a->alive || target->side == a->side || !target->alive ||
        a->attacked)
        return 0;
    if (combat_objects_adjacent(c, a, target))
        return 1;
    if (a->moved >= COMBAT_MOVE_ALLOWANCE)
        return 0;
    dist = combat_reach_dist(c, a, target);
    if (dist < 0)
        return 0;
    return dist - 1 <= COMBAT_MOVE_ALLOWANCE - a->moved;
}

static combatant *combatant_at_mouse(dsun_region_view *view, gpl_world *w,
                                     gpl_combat *c, int mx, int my)
{
    int wx, wy, i;
    combatant *party_hit = NULL;
    if (!view || !w || !c || !mouse_world(mx, my, &wx, &wy))
        return NULL;
    for (i = 0; i < c->nactors; i++) {
        combatant *b = &c->actors[i];
        gpl_object *o;
        dsun_sprite sp;
        int sx, sy;
        if (!b->alive)
            continue;
        o = gpl_world_find_object(w, b->object);
        if (!o || !o->sprite)
            continue;
        if (region_view_sprite_frame(view, o->sprite, o->frame, &sp) != 0)
            continue;
        region_view_object_anchor(o, &sp);
        sx = o->x * TILE + o->x_off - sp.xoff;
        sy = o->y * TILE + o->y_off - o->zpos - sp.yoff;
        if (wx >= sx && wx < sx + sp.bm.w && wy >= sy && wy < sy + sp.bm.h) {
            /* Several sprites can overlap the pointer (party and foes stand
             * close). Prefer an opponent; a party member is only the target
             * when nothing hostile is under the cursor (e.g. LOOK). */
            if (b->side != 0)
                return b;
            if (!party_hit)
                party_hit = b;
        }
    }
    return party_hit;
}

/* Walk toward a combat target with the remaining movement, then attack if
 * the path brought the actor adjacent. Returns 1 when anything happened. */
static int combat_engage(gpl_combat *c, int32_t target)
{
    combatant *a, *b;
    gpl_object *oa, *ob;
    int moved = 0;
    if (!c || !gpl_combat_active(c))
        return 0;
    a = gpl_combat_current(c);
    b = combatant_of(c, target);
    if (!a || !b || a->side != 0 || !combat_attack_ready(c, b))
        return 0;
    oa = gpl_world_find_object(c->world, a->object);
    ob = gpl_world_find_object(c->world, b->object);
    if (!oa || !ob)
        return 0;
    gpl_combat_events_clear(c);
    while (!combat_objects_adjacent(c, a, b) &&
           a->moved < COMBAT_MOVE_ALLOWANCE) {
        int nx, ny, dx, dy;
        if (!gpl_world_path_step(c->world, oa->x, oa->y, ob->x, ob->y, &nx,
                                 &ny, NULL))
            break;
        dx = (nx > oa->x) - (nx < oa->x);
        dy = (ny > oa->y) - (ny < oa->y);
        if (!dx && !dy)
            break;
        if (!gpl_combat_move_step(c, dx, dy))
            break;
        moved = 1;
    }
    if (combat_objects_adjacent(c, a, b))
        moved |= gpl_combat_attack(c, target);
    if (moved)
        app_events_start(c, APP_NOW_MS);
    return moved;
}

static int combat_walk_to(gpl_combat *c, int tx, int ty)
{
    combatant *a;
    gpl_object *oa;
    int moved = 0;
    if (!c || !gpl_combat_active(c))
        return 0;
    a = gpl_combat_current(c);
    if (!a || a->side != 0 || a->moved >= COMBAT_MOVE_ALLOWANCE)
        return 0;
    oa = gpl_world_find_object(c->world, a->object);
    if (!oa)
        return 0;
    gpl_combat_events_clear(c);
    while (a->moved < COMBAT_MOVE_ALLOWANCE && (oa->x != tx || oa->y != ty)) {
        int nx, ny, dx, dy;
        if (!gpl_world_path_step(c->world, oa->x, oa->y, tx, ty, &nx, &ny,
                                 NULL))
            break;
        dx = (nx > oa->x) - (nx < oa->x);
        dy = (ny > oa->y) - (ny < oa->y);
        if (!dx && !dy)
            break;
        if (!gpl_combat_move_step(c, dx, dy))
            break;
        moved = 1;
    }
    if (moved)
        app_events_start(c, APP_NOW_MS);
    return moved;
}

/* One exploration step toward a clicked tile (the world tick/follow code
 * then drags the party behind the leader as usual). */
static int explore_walk_to(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           int tx, int ty)
{
    gpl_party_member *mainp;
    gpl_object *o;
    int nx, ny, dx, dy;
    if (!ctx || !w)
        return 0;
    mainp = gpl_world_main(w);
    o = mainp ? gpl_world_find_object(w, mainp->object) : NULL;
    if (!o || !gpl_world_walkable(w, tx, ty))
        return 0;
    if (gpl_world_object_at(w, tx, ty, o->id) != 0)
        return 0;
    if (!gpl_world_path_step(w, o->x, o->y, tx, ty, &nx, &ny, NULL))
        return 0;
    dx = (nx > o->x) - (nx < o->x);
    dy = (ny > o->y) - (ny < o->y);
    if (!dx && !dy)
        return 0;
    if (!gpl_world_move_party(w, o->id, dx, dy))
        return 0;
    if (vm)
        dispatch_area(ctx, vm, o->x, o->y);
    return 1;
}

/* Attack/look act on the object whose tile is under the pointer. The
 * original picks the object under the cursor and runs the matching trigger
 * (attack 0x65, look 0x66, pickup 0x6C, use 0x6D). */
static int32_t object_at_mouse(gpl_world *w, int mx, int my)
{
    int wx, wy;
    if (!w || !mouse_world(mx, my, &wx, &wy))
        return 0;
    if (wx < 0 || wy < 0 || wx >= w->width * TILE || wy >= w->height * TILE)
        return 0;
    return gpl_world_object_at(w, wx / TILE, wy / TILE, 0);
}

static int explore_trigger_at(dsun_context_stack *ctx, gpl_vm *vm,
                              gpl_world *w, int mx, int my,
                              const unsigned *kinds, int nkinds)
{
    int32_t target;
    int i;
    if (!ctx || !vm || !w)
        return 0;
    target = object_at_mouse(w, mx, my);
    if (!target)
        return 0;
    for (i = 0; i < nkinds; i++) {
        const gpl_trigger *t = gpl_vm_find_object_trigger(vm, kinds[i], target);
        if (t) {
            w->self = target;
            app_trigger_context(vm, target);
            trigger_start(ctx, t->chunk, t->entry, "mouse");
            return 1;
        }
    }
    return 0;
}

/* Interaction kinds a click can queue, in priority order: talk, use,
 * pickup, usewith, look, attack. */
static unsigned queue_trigger_kind(gpl_vm *vm, int32_t target)
{
    static const unsigned kinds[] = {0x6E, 0x6D, 0x6C, 0x70, 0x66, 0x65};
    size_t i;
    if (!vm || !target)
        return 0;
    for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
        if (gpl_vm_find_object_trigger(vm, kinds[i], target))
            return kinds[i];
    return 0;
}

static void app_queue_cancel(const char *why)
{
    if (!APP_QUEUE.active)
        return;
    if (why)
        fprintf(stderr, "dsun: queue cancel (%s)\n", why);
    memset(&APP_QUEUE, 0, sizeof(APP_QUEUE));
}

/* Goal tile for a queued click: the clicked tile itself, or a free tile
 * adjacent to the interaction target. Returns the path length, or -1. */
static int queue_goal(gpl_world *w, const gpl_object *o, int32_t target,
                      int tx, int ty, int *gx, int *gy)
{
    int best = -1, bx = 0, by = 0, dx, dy;
    if (!target) {
        int nx, ny, dist = 0;
        if (!gpl_world_walkable(w, tx, ty))
            return -1;
        if (gpl_world_object_at(w, tx, ty, o->id) != 0)
            return -1;
        if (!gpl_world_path_step(w, o->x, o->y, tx, ty, &nx, &ny, &dist))
            return -1;
        *gx = tx;
        *gy = ty;
        return dist;
    }
    {
        gpl_object *t = gpl_world_find_object(w, target);
        if (!t)
            return -1;
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                int nx, ny, dist = 0;
                int ax = t->x + dx, ay = t->y + dy;
                if (!dx && !dy)
                    continue;
                if (!gpl_world_walkable(w, ax, ay))
                    continue;
                if (gpl_world_object_at(w, ax, ay, o->id) != 0)
                    continue;
                if (!gpl_world_path_step(w, o->x, o->y, ax, ay, &nx, &ny,
                                         &dist))
                    continue;
                if (best < 0 || dist < best) {
                    best = dist;
                    bx = ax;
                    by = ay;
                }
            }
    }
    if (best >= 0) {
        *gx = bx;
        *gy = by;
    }
    return best;
}

/* Start a queued walk/interaction. Short paths only: this is a click-to-move
 * convenience, not a cross-region travel planner. */
static int app_queue_start(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           int tx, int ty, int32_t target, unsigned kind)
{
    gpl_party_member *mainp;
    gpl_object *o;
    int gx = tx, gy = ty, dist;
    if (!w)
        return 0;
    mainp = gpl_world_main(w);
    o = mainp ? gpl_world_find_object(w, mainp->object) : NULL;
    if (!o)
        return 0;
    if (target) {
        gpl_object *t = gpl_world_find_object(w, target);
        int dx, dy;
        if (!t)
            return 0;
        dx = o->x - t->x;
        dy = o->y - t->y;
        if (dx < 0)
            dx = -dx;
        if (dy < 0)
            dy = -dy;
        if (dx <= 1 && dy <= 1 && (dx || dy)) {
            const gpl_trigger *tr =
                kind ? gpl_vm_find_object_trigger(vm, kind, target) : NULL;
            app_queue_cancel("new click");
            if (tr) {
                w->self = target;
                app_trigger_context(vm, target);
                trigger_start(ctx, tr->chunk, tr->entry, "click");
                return 1;
            }
            return 0;
        }
    }
    dist = queue_goal(w, o, target, tx, ty, &gx, &gy);
    if (dist < 0) {
        fprintf(stderr, "dsun: path refused (blocked)\n");
        return 0;
    }
    if (dist > APP_PATH_LIMIT) {
        fprintf(stderr, "dsun: path refused (%d > %d tiles)\n", dist,
                APP_PATH_LIMIT);
        return 0;
    }
    app_queue_cancel("new click");
    APP_QUEUE.active = 1;
    APP_QUEUE.actor = o->id;
    APP_QUEUE.tx = gx;
    APP_QUEUE.ty = gy;
    APP_QUEUE.target = target;
    APP_QUEUE.kind = kind;
    APP_QUEUE.budget = dist;
    APP_QUEUE.next_ms = APP_NOW_MS;
    fprintf(stderr, "dsun: queue path to %d,%d (%d step%s)%s%s\n", gx, gy,
            dist, dist == 1 ? "" : "s", target ? " for " : "",
            target ? "interaction" : "");
    return 1;
}

/* One queued step per fixed world tick; interactions run on arrival. */
static void app_queue_tick(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           uint32_t now)
{
    gpl_party_member *mainp;
    gpl_object *o;
    int nx, ny, dx, dy;
    if (!APP_QUEUE.active)
        return;
    if (now < APP_QUEUE.next_ms)
        return;
    if (!ctx || dsun_context_kind_of(ctx) != DSUN_CTX_EXPLORATION || !w) {
        app_queue_cancel("context");
        return;
    }
    mainp = gpl_world_main(w);
    o = mainp ? gpl_world_find_object(w, mainp->object) : NULL;
    if (!o || o->id != APP_QUEUE.actor) {
        app_queue_cancel("actor");
        return;
    }
    if (APP_QUEUE.target) {
        gpl_object *t = gpl_world_find_object(w, APP_QUEUE.target);
        int ddx, ddy;
        if (!t) {
            app_queue_cancel("target gone");
            return;
        }
        ddx = o->x - t->x;
        ddy = o->y - t->y;
        if (ddx < 0)
            ddx = -ddx;
        if (ddy < 0)
            ddy = -ddy;
        if (ddx <= 1 && ddy <= 1 && (ddx || ddy)) {
            const gpl_trigger *tr = APP_QUEUE.kind
                                        ? gpl_vm_find_object_trigger(
                                              vm, APP_QUEUE.kind, t->id)
                                        : NULL;
            if (tr) {
                w->self = t->id;
                app_trigger_context(vm, t->id);
                trigger_start(ctx, tr->chunk, tr->entry, "queued");
            }
            app_queue_cancel(NULL);
            return;
        }
    } else if (o->x == APP_QUEUE.tx && o->y == APP_QUEUE.ty) {
        app_queue_cancel("arrived");
        return;
    }
    if (!gpl_world_path_step(w, o->x, o->y, APP_QUEUE.tx, APP_QUEUE.ty, &nx,
                             &ny, NULL)) {
        app_queue_cancel("blocked");
        return;
    }
    dx = (nx > o->x) - (nx < o->x);
    dy = (ny > o->y) - (ny < o->y);
    if ((!dx && !dy) || !gpl_world_move_party(w, o->id, dx, dy)) {
        /* same parity as the keyboard: bumping into an object on the
         * blocked destination runs its attacktrigger */
        if ((dx || dy) && vm) {
            int32_t hit = gpl_world_object_at(w, o->x + dx, o->y + dy,
                                              o->id);
            const gpl_trigger *t =
                hit ? gpl_vm_find_object_trigger(vm, 0x65, hit) : NULL;
            if (t) {
                w->self = hit;
                app_trigger_context(vm, hit);
                trigger_start(ctx, t->chunk, t->entry, "bump");
            }
        }
        app_queue_cancel("blocked");
        return;
    }
    if (vm)
        dispatch_area(ctx, vm, o->x, o->y);
    /* an area trigger may have opened a dialogue/script: do not stack the
     * queued interaction (or the next step) on top of it */
    if (dsun_context_kind_of(ctx) != DSUN_CTX_EXPLORATION) {
        app_queue_cancel("area trigger");
        return;
    }
    APP_QUEUE.budget--;
    APP_QUEUE.next_ms = now + 100;
    if (APP_QUEUE.target) {
        gpl_object *t = gpl_world_find_object(w, APP_QUEUE.target);
        int ddx = t ? o->x - t->x : 9, ddy = t ? o->y - t->y : 9;
        if (ddx < 0)
            ddx = -ddx;
        if (ddy < 0)
            ddy = -ddy;
        if (t && ddx <= 1 && ddy <= 1 && (ddx || ddy)) {
            const gpl_trigger *tr = APP_QUEUE.kind
                                        ? gpl_vm_find_object_trigger(
                                              vm, APP_QUEUE.kind, t->id)
                                        : NULL;
            if (tr) {
                w->self = t->id;
                app_trigger_context(vm, t->id);
                trigger_start(ctx, tr->chunk, tr->entry, "queued");
            }
            app_queue_cancel(NULL);
        }
    } else if (o->x == APP_QUEUE.tx && o->y == APP_QUEUE.ty) {
        app_queue_cancel("arrived");
    } else if (APP_QUEUE.budget <= 0) {
        app_queue_cancel("limit");
    } else {
        fprintf(stderr, "dsun: queue step %d,%d\n", o->x, o->y);
    }
}

/* Can the pointer attack what is under it? Combat uses the turn rule
 * (adjacent, or reachable with the remaining moves, attack unused);
 * exploration asks for the object's 0x65 attacktrigger. */
static int app_attack_target(dsun_region_view *view, gpl_world *w,
                             gpl_combat *battle, gpl_vm *vm, int mx, int my)
{
    if (battle && w) {
        combatant *cur = gpl_combat_current(battle);
        combatant *t = combatant_at_mouse(view, w, battle, mx, my);
        return t && cur && t->side != cur->side && combat_attack_ready(battle, t);
    }
    if (vm && w) {
        int32_t target = object_at_mouse(w, mx, my);
        return target && gpl_vm_find_object_trigger(vm, 0x65, target) != NULL;
    }
    return 0;
}

/* The look command: a combatant in a fight, an object with a 0x66 trigger
 * outside it. */
static int app_look_target(dsun_region_view *view, gpl_world *w,
                           gpl_combat *battle, gpl_vm *vm, int mx, int my)
{
    if (battle && w)
        return combatant_at_mouse(view, w, battle, mx, my) != NULL;
    if (vm && w) {
        int32_t target = object_at_mouse(w, mx, my);
        return target && gpl_vm_find_object_trigger(vm, 0x66, target) != NULL;
    }
    return 0;
}

/* The move command is valid on a free walkable tile. */
static int app_move_target(gpl_world *w, int mx, int my)
{
    gpl_party_member *mainp;
    gpl_object *o;
    int wx, wy;
    if (!w || !mouse_world(mx, my, &wx, &wy))
        return 0;
    if (!gpl_world_walkable(w, wx / TILE, wy / TILE))
        return 0;
    mainp = gpl_world_main(w);
    o = mainp ? gpl_world_find_object(w, mainp->object) : NULL;
    return gpl_world_object_at(w, wx / TILE, wy / TILE, o ? o->id : 0) == 0;
}

/* The pointer is contextual: sword over an enemy (red-slash when the attack
 * is not possible this turn), eyes over an interactable object, otherwise
 * the walk arrow. An armed one-shot command overrides the context until the
 * next world click. */
static const res_bitmap *APP_CURSOR_BASE, *APP_CURSOR_BAD;
static int APP_CURSOR_MX, APP_CURSOR_MY;

/* The VM overlays are drawn as 1:1 game cells inset at (VM_X, VM_Y); their
 * hit tests (engine menus, prompts) take the same cells, not the world's
 * 4:3/cropped pointer mapping. */
static void app_vm_mouse(const engine_input *in, int *x, int *y)
{
    *x = in->mouse_ui_x - VM_X;
    *y = in->mouse_ui_y - VM_Y;
}

/* Pick the pointer art. The Clay UI draws it in the same list as the panels
 * (otherwise the layer would cover it); the no-Clay fallback blits it into
 * the frame with app_cursor_draw(). */
static void app_cursor_pick(const engine_input *in, dsun_region_view *view,
                            gpl_world *w, gpl_combat *battle, gpl_vm *vm)
{
    const uiart_sprite *icon, *no;
    int id = 6001, overlay = 0, ok = 1, mx, my;
    if (!in)
        return;
    mx = in->mouse_x;
    my = in->mouse_y;
    /* over the window chrome or the window HUD the pointer is a plain walk
     * arrow: the clamped game cell must not turn it into an attack/look
     * cursor */
    if (in->mouse_ui_x < VIEW_X || in->mouse_ui_x >= VIEW_X + VIEW_W ||
        in->mouse_ui_y < VIEW_Y || in->mouse_ui_y >= VIEW_Y + VIEW_H) {
        icon = uiart_get(&APP_ART, UIART_ICON, 6001);
        APP_CURSOR_X = mx;
        APP_CURSOR_Y = my;
        APP_CURSOR_BASE = icon && icon->ok ? &icon->bm : NULL;
        APP_CURSOR_BAD = NULL;
        APP_CURSOR_ATTACK_OK = 1;
        return;
    }
    APP_CURSOR_X = mx;
    APP_CURSOR_Y = my;
    APP_CURSOR_ATTACK_OK = 1;
    APP_CURSOR_BASE = APP_CURSOR_BAD = NULL;
    APP_CURSOR_MX = mx;
    APP_CURSOR_MY = my;
    /* the pointer stays visible over the HUD: the button highlight and the
     * tooltip are additional feedback, not a replacement for the cursor */
    if (APP_CMD == APP_CMD_ATTACK) {
        id = 6003;
        overlay = 6004;
        ok = app_attack_target(view, w, battle, vm, mx, my);
    } else if (APP_CMD == APP_CMD_MOVE) {
        id = 6001;
        overlay = 6002;
        ok = app_move_target(w, mx, my);
    } else if (APP_CMD == APP_CMD_LOOK) {
        id = 6007; /* the eye sprite; 10103 is the ranged-attack darts */
        overlay = 6008;
        ok = app_look_target(view, w, battle, vm, mx, my);
    } else if (battle && w) {
        combatant *cur = gpl_combat_current(battle);
        combatant *t = combatant_at_mouse(view, w, battle, mx, my);
        if (t && cur && t->side != cur->side) {
            id = 6003;
            overlay = 6004;
            ok = combat_attack_ready(battle, t);
        }
    } else if (vm && w) {
        int32_t target = object_at_mouse(w, mx, my);
        if (target && queue_trigger_kind(vm, target))
            id = 6007;
    }
    APP_CURSOR_ATTACK_OK = ok;
    if (id == 6003 && ok != APP_CURSOR_LAST_OK) {
        APP_CURSOR_LAST_OK = ok;
        if (getenv("DSUN_CURSOR_DEBUG"))
            fprintf(stderr, "dsun: attack cursor %s\n", ok ? "ok" : "blocked");
    }
    icon = uiart_get(&APP_ART, UIART_ICON, id);
    if (icon && icon->ok)
        APP_CURSOR_BASE = &icon->bm;
    if (!ok && overlay) {
        no = uiart_get(&APP_ART, UIART_ICON, overlay);
        if (no && no->ok)
            APP_CURSOR_BAD = &no->bm;
    }
}

/* Compose the 320x200 game frame into the window canvas at the DOS 4:3
 * pixel aspect: 1:1 horizontally, 1.2x vertically, centered and cropped by
 * the canvas height. The margins stay index 0; the UI chrome covers them. */
static void app_compose_world(const uint8_t *frame)
{
    int x, y;
    memset(APP_SHELL_FRAME, 0, sizeof(APP_SHELL_FRAME));
    for (y = 0; y < UI_H; y++) {
        int sy = (y - WORLD_Y) * FRAME_H / WORLD_H;
        if (sy < 0 || sy >= FRAME_H)
            continue;
        for (x = 0; x < WORLD_W; x++)
            APP_SHELL_FRAME[y * UI_W + WORLD_X + x] =
                frame[sy * FRAME_W + x];
    }
}

static void app_cursor_draw(ui *u)
{
    if (!u)
        return;
    if (APP_CURSOR_BASE)
        uiart_blit(u, APP_CURSOR_BASE, APP_CURSOR_MX, APP_CURSOR_MY, 0);
    if (APP_CURSOR_BAD)
        uiart_blit(u, APP_CURSOR_BAD, APP_CURSOR_MX, APP_CURSOR_MY, 0);
}

/* Apply an action-bar pick: the combat buttons end the turn or cast a
 * supported spell; movement and attacks come from the mouse itself. */
static void app_action_apply(dsun_context_stack *ctx, gpl_world *w,
                             gpl_combat **battlep, ui_combat *panel,
                             gpl_vm *vm)
{
    gpl_combat *c = battlep ? *battlep : NULL;
    int kind, id;
    if (!APP_ACTION_PICK)
        return;
    APP_ACTION_PICK = 0;
    kind = APP_ACTION_PICK_KIND;
    id = APP_ACTION_PICK_ID;
    if (kind == APP_ACT_CMD)
        return; /* armed by the bar click itself */
    if (kind == APP_ACT_ACTION) {
        if (id == 3 && c && gpl_combat_active(c) &&
            gpl_combat_is_party_turn(c)) {
            gpl_combat_events_clear(c);
            gpl_combat_end_turn(c);
            gpl_combat_run_enemies(c);
            app_events_start(c, APP_NOW_MS);
        }
        return;
    }
    if ((kind == APP_ACT_SPELL || kind == APP_ACT_PSI) && c &&
        gpl_combat_active(c) && gpl_combat_is_party_turn(c)) {
        combatant *target = combatant_at_mouse(APP_VIEW, w, c, APP_CURSOR_X,
                                               APP_CURSOR_Y);
        int i;
        if (!target) {
            for (i = 0; i < c->nactors; i++) {
                combatant *b = &c->actors[i];
                combatant *a = gpl_combat_current(c);
                if (b->alive && a && b->side != a->side) {
                    target = b;
                    break;
                }
            }
        }
        if (target) {
            gpl_combat_events_clear(c);
            if (gpl_combat_cast(c, id, target->object))
                app_events_start(c, APP_NOW_MS);
            else if (panel) {
                char msg[64];
                snprintf(msg, sizeof(msg), "This power cannot be cast here.");
                ui_combat_set_message(panel, msg);
            }
        }
    }
    (void)ctx;
    (void)vm;
}

static const char *const APP_COMBAT_MENU_ITEMS[3] = {
    "GUARD", "WAIT", "END TURN"
};

static int app_combat_menu_open(void)
{
    ui *u = APP_UI ? APP_UI->u : NULL;
    if (!u || APP_COMBAT_MENU.open)
        return 0;
    if (!ui_menu_open(u, &APP_COMBAT_MENU, "END MOVE?",
                      APP_COMBAT_MENU_ITEMS, 3))
        return 0;
    APP_LOOK_MSG[0] = '\0';
    return 1;
}

static void app_combat_menu_apply(gpl_combat *c, int choice)
{
    ui *u = APP_UI ? APP_UI->u : NULL;
    if (u)
        ui_menu_close(u, &APP_COMBAT_MENU);
    APP_COMBAT_MENU.result = -1;
    if (!c || !gpl_combat_active(c) || !gpl_combat_is_party_turn(c))
        return;
    gpl_combat_events_clear(c);
    switch (choice) {
    case 0:
        gpl_combat_guard(c);
        break;
    case 1:
        gpl_combat_wait(c);
        break;
    case 2:
        gpl_combat_end_turn(c);
        break;
    default:
        return; /* cancelled */
    }
    gpl_combat_run_enemies(c);
    app_events_start(c, APP_NOW_MS);
}

/* Left click in the world. The contextual action is one user action: on an
 * enemy it walks up and attacks, on ground it queues a short walk, on an
 * object it queues the walk plus its first interaction. An armed bar command
 * replaces the context for this single click: ATTACK forces the 0x65 / melee
 * action, LOOK inspects (the 0x66 trigger; the combat card in a fight) and
 * MOVE walks even when the tile holds an interactable object. */
static int app_world_click(dsun_context_stack *ctx, gpl_vm *vm, gpl_world *w,
                           gpl_combat *battle, int mx, int my, int vmx,
                           int vmy)
{
    int wx, wy, cmd = APP_CMD;
    if (cmd && getenv("DSUN_CURSOR_DEBUG"))
        fprintf(stderr, "dsun: world click %d,%d command=%d\n", mx, my, cmd);
    if (!w || !mouse_world(mx, my, &wx, &wy))
        return 0;
    APP_CMD = APP_CMD_NONE;
    app_queue_cancel("new click");
    if (battle) {
        ui *bui = APP_UI ? APP_UI->u : NULL;
        combatant *cur = gpl_combat_current(battle);
        combatant *t = combatant_at_mouse(APP_VIEW, w, battle, mx, my);
        /* a click belongs to the stance popup while it is up */
        if (APP_COMBAT_MENU.open) {
            if (bui && ui_menu_click(bui, &APP_COMBAT_MENU, vmx, vmy))
                app_combat_menu_apply(battle, APP_COMBAT_MENU.result);
            return 1;
        }
        if (cmd == APP_CMD_LOOK) {
            if (!t)
                return 0;
            snprintf(APP_LOOK_MSG, sizeof(APP_LOOK_MSG),
                     "%s: HP %d/%d AC %d", t->name, t->hp, t->max_hp, t->ac);
            APP_LOOK_UNTIL = APP_NOW_MS + 2500;
            fprintf(stderr, "dsun: look %s\n", APP_LOOK_MSG);
            return 1;
        }
        if (cmd == APP_CMD_MOVE)
            return combat_walk_to(battle, wx / TILE, wy / TILE);
        if (t && cur && t->side != cur->side) {
            if (getenv("DSUN_CURSOR_DEBUG"))
                fprintf(stderr, "dsun: world click %d,%d -> %s\n", mx, my,
                        t->name);
            return combat_engage(battle, t->object);
        }
        if (cmd == APP_CMD_ATTACK)
            return 0; /* the forced melee target must be a foe */
        /* A plain click that neither moves nor attacks ends the move. The
         * original answers it with the GUARD/WAIT/END TURN popup; an armed
         * command keeps its own meaning and never opens it. */
        if (!combat_walk_to(battle, wx / TILE, wy / TILE) &&
            cmd == APP_CMD_NONE && gpl_combat_is_party_turn(battle))
            app_combat_menu_open();
        return 1;
    }
    {
        int32_t target = object_at_mouse(w, mx, my);
        unsigned kind;
        if (cmd == APP_CMD_ATTACK)
            return target ? app_queue_start(ctx, vm, w, wx / TILE, wy / TILE,
                                            target, 0x65)
                          : 0;
        if (cmd == APP_CMD_LOOK)
            return target ? app_queue_start(ctx, vm, w, wx / TILE, wy / TILE,
                                            target, 0x66)
                          : 0;
        if (cmd == APP_CMD_MOVE)
            return app_queue_start(ctx, vm, w, wx / TILE, wy / TILE, 0, 0);
        kind = target ? queue_trigger_kind(vm, target) : 0;
        if (target && kind)
            return app_queue_start(ctx, vm, w, wx / TILE, wy / TILE, target,
                                   kind);
        if (target)
            return 0;
    }
    return app_queue_start(ctx, vm, w, wx / TILE, wy / TILE, 0, 0);
}

/* DSUN_PARTY_DEBUG: dump positions and the leader's follow trail after
 * each follow tick (10 Hz), so duplicate tiles and band distances can be
 * checked from a headless replay. */
static void app_party_debug(gpl_world *w)
{
    int i, k;
    if (!w || !getenv("DSUN_PARTY_DEBUG"))
        return;
    for (i = 0; i < w->nparty; i++) {
        gpl_party_member *m = &w->party[i];
        gpl_object *o = gpl_world_find_object(w, m->object);
        fprintf(stderr, "dsun: party %s at (%d,%d)%s\n", m->name,
                o ? o->x : -1, o ? o->y : -1, m->main ? " (leader)" : "");
    }
    fprintf(stderr, "dsun: follow trail %d:", w->trail_n);
    for (k = 0; k < w->trail_n; k++) {
        int idx = (w->trail_head - k + GPL_WORLD_TRAIL_MAX * 2) %
                  GPL_WORLD_TRAIL_MAX;
        fprintf(stderr, " (%d,%d)", w->trail_x[idx], w->trail_y[idx]);
    }
    fprintf(stderr, "\n");
}

static void print_combat_log(gpl_combat *c, int *seen)
{
    int i, n;
    if (!c || !seen)
        return;
    n = gpl_combat_log_count(c);
    for (i = *seen; i < n; i++)
        fprintf(stderr, "dsun: combat: %s\n", gpl_combat_log_line(c, i));
    *seen = n;
}

/* --- combat effects and the action timeline -----------------------------
 * The engine applies a whole action at once (a fireball hits every target in
 * the same call). The app replays the combat_events it recorded, one action
 * beat at a time, so a casting mage is visible instead of the fight ending
 * between two frames. Each beat has a wall-clock duration; hits spawn the
 * original damage icon (RESOURCE.GFF BMP 5014, five separate icons: light
 * and heavy physical blood, acid, cold/lightning, and the gold star burst
 * for spells) over the target plus a floating damage number, and attacks
 * flash the struck sprite. The icon is chosen by damage type, not
 * animated. */
#define APP_SPLAT_BMP 5014
#define APP_SPLAT_MAX 8
#define APP_FX_MAX 16

enum {
    APP_FX_HIT = 1,
    APP_FX_NUMBER,
    APP_FX_FLASH
};

typedef struct app_fx {
    int active;
    int kind;
    int32_t target;
    int amount;
    int icon;   /* APP_SPLAT index for a hit icon */
    int px, py; /* world pixels: effect centre, captured when spawned */
    uint32_t start, duration;
} app_fx;

static app_fx APP_FX[APP_FX_MAX];
static res_bitmap APP_SPLAT[APP_SPLAT_MAX];
static int APP_SPLAT_N;
static int APP_SPLAT_TRIED;

/* Timeline state for gpl_combat's presentation events. */
static const gpl_combat *APP_EV_BATTLE;
static int APP_EV_INDEX;
static uint32_t APP_EV_NEXT;
/* the message of the event currently being shown (the engine's own log has
 * already run past the whole action, sometimes to the verdict) */
static char APP_EV_MESSAGE[COMBAT_LOG_LEN];

static void app_splat_load(void)
{
    const gff_chunk *c;
    int n, i;
    if (APP_SPLAT_TRIED)
        return;
    APP_SPLAT_TRIED = 1;
    if (!APP_ART.res)
        return;
    c = gff_find(APP_ART.res, "BMP ", APP_SPLAT_BMP);
    if (!c)
        return;
    n = res_bitmap_frame_count(APP_ART.res, c);
    if (n > APP_SPLAT_MAX)
        n = APP_SPLAT_MAX;
    for (i = 0; i < n; i++)
        if (res_bitmap_decode_frame(APP_ART.res, c, i, &APP_SPLAT[i], 0) != 0)
            break;
    APP_SPLAT_N = i;
    fprintf(stderr, "dsun: fx: hit art BMP %d, %d damage icon(s)\n",
            APP_SPLAT_BMP, APP_SPLAT_N);
}

/* The effect sits on the target's body, not its feet: sprite anchors put the
 * bitmap's bottom-centre on the tile's bottom edge, so the bbox centre is the
 * visual centre (and the tile centre when the sprite is gone). */
static void app_fx_anchor(int32_t target, int *px, int *py)
{
    gpl_object *o =
        APP_WORLD ? gpl_world_find_object(APP_WORLD, target) : NULL;
    dsun_sprite sp;
    *px = o ? o->x * TILE + TILE / 2 : 0;
    *py = o ? o->y * TILE + TILE / 2 : 0;
    if (o && o->sprite && APP_VIEW &&
        region_view_sprite_frame(APP_VIEW, o->sprite, o->frame, &sp) == 0) {
        region_view_object_anchor(o, &sp);
        *px = o->x * TILE + TILE / 2 - sp.xoff + sp.bm.w / 2;
        *py = o->y * TILE + TILE - sp.yoff - o->zpos + sp.bm.h / 2;
    }
}

static void app_fx_spawn(int kind, int32_t target, int amount, int icon,
                         uint32_t now, uint32_t duration)
{
    int i, slot = -1;
    if (kind == APP_FX_HIT)
        app_splat_load();
    for (i = 0; i < APP_FX_MAX; i++) {
        if (!APP_FX[i].active) {
            slot = i;
            break;
        }
        /* no free slot: recycle the oldest effect */
        if (slot < 0 || APP_FX[i].start < APP_FX[slot].start)
            slot = i;
    }
    APP_FX[slot].active = 1;
    APP_FX[slot].kind = kind;
    APP_FX[slot].target = target;
    APP_FX[slot].amount = amount;
    APP_FX[slot].icon = icon;
    APP_FX[slot].start = now;
    APP_FX[slot].duration = duration ? duration : 1;
    app_fx_anchor(target, &APP_FX[slot].px, &APP_FX[slot].py);
}

static void app_fx_reset(void)
{
    memset(APP_FX, 0, sizeof(APP_FX));
    APP_EV_BATTLE = NULL;
    APP_EV_INDEX = 0;
    APP_EV_NEXT = 0;
    APP_EV_MESSAGE[0] = '\0';
}

static void app_fx_blit(uint8_t *dst, int fw, int fh, const res_bitmap *bm,
                        int x, int y)
{
    int r, c;
    if (!dst || !bm || !bm->px)
        return;
    for (r = 0; r < bm->h; r++) {
        int dy = y + r;
        if (dy < 0 || dy >= fh)
            continue;
        for (c = 0; c < bm->w; c++) {
            int dx = x + c;
            uint8_t p = bm->px[(size_t)r * bm->w + c];
            if (p == 0 || dx < 0 || dx >= fw)
                continue;
            dst[(size_t)dy * fw + dx] = p;
        }
    }
}

/* White silhouette of the target's sprite: the visible "hit" flash. */
static void app_fx_flash(uint8_t *dst, int fw, int fh, int vx, int vy,
                         int32_t target)
{
    gpl_object *o =
        APP_WORLD ? gpl_world_find_object(APP_WORLD, target) : NULL;
    dsun_sprite sp;
    int sx, sy, r, c;
    if (!o || !o->sprite || !APP_VIEW ||
        region_view_sprite_frame(APP_VIEW, o->sprite, o->frame, &sp) != 0)
        return;
    region_view_object_anchor(o, &sp);
    sx = o->x * TILE + TILE / 2 - sp.xoff - vx * TILE;
    sy = o->y * TILE + TILE - sp.yoff - o->zpos - vy * TILE;
    for (r = 0; r < sp.bm.h; r++) {
        int dy = sy + r;
        if (dy < 0 || dy >= fh)
            continue;
        for (c = 0; c < sp.bm.w; c++) {
            int dx = sx + c;
            if (sp.bm.px[(size_t)r * sp.bm.w + c] == 0 || dx < 0 || dx >= fw)
                continue;
            dst[(size_t)dy * fw + dx] = 46; /* PAL 41 white */
        }
    }
}

/* Draw blood/flash effects into the same buffer as the region and its
 * objects, so the fractional pan offset applies to them too. */
static void app_fx_render_world(uint8_t *frame, int fw, int fh, int vx, int vy,
                                uint32_t now)
{
    int i;
    for (i = 0; i < APP_FX_MAX; i++) {
        app_fx *f = &APP_FX[i];
        uint32_t t;
        if (!f->active)
            continue;
        t = now - f->start;
        if (t >= f->duration) {
            f->active = 0;
            continue;
        }
        if (f->kind == APP_FX_HIT && APP_SPLAT_N > 0) {
            int idx = f->icon;
            const res_bitmap *bm;
            if (idx < 0 || idx >= APP_SPLAT_N)
                idx = 0;
            bm = &APP_SPLAT[idx];
            app_fx_blit(frame, fw, fh, bm, f->px - vx * TILE - bm->w / 2,
                        f->py - vy * TILE - bm->h / 2);
        } else if (f->kind == APP_FX_FLASH) {
            app_fx_flash(frame, fw, fh, vx, vy, f->target);
        }
    }
}

/* Floating damage labels draw in screen space after the camera shift; they
 * rise and vanish over the effect's lifetime. */
static void app_fx_render_numbers(ui *u, uint32_t now)
{
    int i;
    if (!u)
        return;
    for (i = 0; i < APP_FX_MAX; i++) {
        app_fx *f = &APP_FX[i];
        uint32_t t;
        char txt[16];
        int sx, sy, w;
        if (!f->active || f->kind != APP_FX_NUMBER)
            continue;
        t = now - f->start;
        if (t >= f->duration) {
            f->active = 0;
            continue;
        }
        sx = f->px - (int)APP_CAM_X;
        sy = f->py - (int)APP_CAM_Y - 18 - (int)(t * 10 / f->duration);
        snprintf(txt, sizeof(txt), "%d", f->amount);
        w = ui_text_measure(u, txt);
        ui_text(u, sx - w / 2, sy, txt, 47); /* PAL 41 yellow */
    }
}

static uint32_t app_event_duration(int type)
{
    switch (type) {
    case COMBAT_EV_ROUND:
        return 450;
    case COMBAT_EV_TURN:
        return 300;
    case COMBAT_EV_MOVE:
        return 150;
    case COMBAT_EV_ATTACK:
        return 180;
    case COMBAT_EV_RANGED:
        return 250;
    case COMBAT_EV_CAST:
        return 500;
    case COMBAT_EV_HIT:
    case COMBAT_EV_HEAL:
        return 650;
    case COMBAT_EV_MISS:
        return 350;
    case COMBAT_EV_FALL:
        return 250;
    case COMBAT_EV_END:
        return 400;
    default:
        return 120;
    }
}

/* BMP 5014 stores five separate damage icons, not an animation: 0 light
 * physical blood, 1 heavy physical, 2 acid/poison, 3 cold/lightning cloud,
 * 4 the gold star burst for spells. Our three spells map to the star
 * (fire/magic) and the cloud (lightning). */
static int app_hit_icon(int spell, int amount)
{
    switch (spell) {
    case 0:
        return amount >= 15 ? 1 : 0;
    case 33: /* LIGHTNING BOLT */
        return 3;
    case 9:  /* MAGIC MISSILE */
    case 28: /* FIREBALL */
    default:
        return 4;
    }
}

static const char *combat_name(const gpl_combat *c, int32_t object)
{
    int i;
    if (c)
        for (i = 0; i < c->nactors; i++)
            if (c->actors[i].object == object)
                return c->actors[i].name;
    return "?";
}

static void app_event_apply(gpl_combat *c, const combat_event *e, uint32_t now)
{
    if (!e)
        return;
    switch (e->type) {
    case COMBAT_EV_ATTACK:
        if (APP_VIEW && APP_WORLD)
            region_view_play_action(
                APP_VIEW, APP_WORLD, e->actor, GPL_ACTION_ATTACK,
                region_view_facing_to(APP_WORLD, e->actor, e->target), now);
        break;
    case COMBAT_EV_RANGED:
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE), "%s shoots %s.",
                 combat_name(c, e->actor), combat_name(c, e->target));
        if (APP_VIEW && APP_WORLD)
            region_view_play_action(
                APP_VIEW, APP_WORLD, e->actor, GPL_ACTION_MISSILE,
                region_view_facing_to(APP_WORLD, e->actor, e->target), now);
        fprintf(stderr, "dsun: fx ranged %ld -> %ld at %ums\n",
                (long)e->actor, (long)e->target, now);
        break;
    case COMBAT_EV_CAST: {
        char spell[40];
        spin_name(APP_VIEW, e->spell, spell, sizeof(spell));
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE), "%s casts %s!",
                 combat_name(c, e->actor), spell);
        if (APP_VIEW && APP_WORLD)
            region_view_play_action(
                APP_VIEW, APP_WORLD, e->actor, GPL_ACTION_MISSILE,
                e->target ? region_view_facing_to(APP_WORLD, e->actor, e->target)
                          : -1,
                now);
        app_fx_spawn(APP_FX_FLASH, e->actor, 0, 0, now, 200);
        fprintf(stderr, "dsun: fx cast %ld spell %d at %ums\n",
                (long)e->actor, e->spell, now);
        break;
    }
    case COMBAT_EV_HIT: {
        int icon;
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE),
                 "%s takes %d damage.", combat_name(c, e->target), e->amount);
        icon = app_hit_icon(e->spell, e->amount);
        app_fx_spawn(APP_FX_FLASH, e->target, 0, 0, now, 200);
        app_fx_spawn(APP_FX_HIT, e->target, 0, icon, now, 600);
        app_fx_spawn(APP_FX_NUMBER, e->target, e->amount, 0, now, 1100);
        fprintf(stderr, "dsun: fx hit %ld for %d icon %d at %ums\n",
                (long)e->target, e->amount, icon, now);
        break;
    }
    case COMBAT_EV_HEAL:
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE), "%s heals %d.",
                 combat_name(c, e->target), e->amount);
        app_fx_spawn(APP_FX_FLASH, e->target, 0, 0, now, 200);
        app_fx_spawn(APP_FX_NUMBER, e->target, e->amount, 0, now, 1100);
        fprintf(stderr, "dsun: fx heal %ld for %d at %ums\n",
                (long)e->target, e->amount, now);
        break;
    case COMBAT_EV_MISS:
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE), "%s misses %s.",
                 combat_name(c, e->actor), combat_name(c, e->target));
        break;
    case COMBAT_EV_FALL: {
        gpl_object *o =
            APP_WORLD ? gpl_world_find_object(APP_WORLD, e->target) : NULL;
        snprintf(APP_EV_MESSAGE, sizeof(APP_EV_MESSAGE), "%s falls.",
                 combat_name(c, e->target));
        if (o)
            o->sprite = 0;
        fprintf(stderr, "dsun: fx fall %ld\n", (long)e->target);
        break;
    }
    case COMBAT_EV_END:
        APP_EV_MESSAGE[0] = '\0';
        gpl_combat_reap(c);
        fprintf(stderr, "dsun: fx end %d\n", e->amount);
        break;
    default:
        break;
    }
}

/* Start playing the events of a freshly executed action. */
static void app_events_start(gpl_combat *c, uint32_t now)
{
    APP_EV_BATTLE = c;
    APP_EV_INDEX = 0;
    APP_EV_NEXT = now;
    APP_EV_MESSAGE[0] = '\0';
}

/* Advance the timeline; one beat is shown per duration, so a multi-target
 * spell lands target by target. */
static void app_events_pump(gpl_combat *c, uint32_t now)
{
    int n;
    if (!c)
        return;
    if (c != APP_EV_BATTLE) {
        APP_EV_BATTLE = c;
        APP_EV_INDEX = 0;
        APP_EV_NEXT = now;
    }
    n = gpl_combat_event_count(c);
    while (APP_EV_INDEX < n && now >= APP_EV_NEXT) {
        const combat_event *e = gpl_combat_event_at(c, APP_EV_INDEX);
        app_event_apply(c, e, now);
        APP_EV_INDEX++;
        if (e)
            APP_EV_NEXT = now + app_event_duration(e->type);
    }
}

static int app_events_busy(const gpl_combat *c)
{
    int n;
    if (!c)
        return 0;
    n = gpl_combat_event_count(c);
    if (c != APP_EV_BATTLE)
        return n > 0;
    return APP_EV_INDEX < n ||
           (APP_EV_INDEX > 0 && APP_NOW_MS < APP_EV_NEXT);
}

static void combat_panel_update(ui_combat *p, gpl_combat *c)
{
    char l1[80], l2[80], l3[80];
    combatant *a;
    int n;
    if (!p || !c)
        return;
    /* the card is the only combat window: show the latest log line too */
    n = gpl_combat_log_count(c);
    if (app_events_busy(c) && APP_EV_MESSAGE[0]) {
        /* the event currently being played, not the engine's finished log */
        ui_combat_set_message(p, APP_EV_MESSAGE);
    } else if (!gpl_combat_active(c) && app_events_busy(c)) {
        /* the engine already decided the fight, but the last blows are
         * still playing: show the blow, not the verdict */
        int k = n - 1;
        while (k > 0) {
            const char *s = gpl_combat_log_line(c, k);
            if (!strstr(s, "Victory!") &&
                !strstr(s, "The party is defeated."))
                break;
            k--;
        }
        ui_combat_set_message(p,
                              k >= 0 ? gpl_combat_log_line(c, k) : NULL);
    } else
        ui_combat_set_message(p,
                              n > 0 ? gpl_combat_log_line(c, n - 1) : NULL);
    if (!gpl_combat_active(c) && !app_events_busy(c)) {
        p->figure = NULL;
        p->move_left = p->move_max = p->attack_left = 0;
        snprintf(l1, sizeof(l1), "%s",
                 gpl_combat_result_of(c) == COMBAT_VICTORY ? "VICTORY"
                                                           : "DEFEAT");
        snprintf(l2, sizeof(l2), "%d round%s", gpl_combat_round(c),
                 gpl_combat_round(c) == 1 ? "" : "s");
        snprintf(l3, sizeof(l3), "Press Enter to continue");
        ui_combat_set(p, l1, l2, l3);
        return;
    }
    a = gpl_combat_current(c);
    if (!a) {
        /* the rules are done but the action timeline is still playing the
         * last blows: keep the fight card instead of announcing the result */
        snprintf(l1, sizeof(l1), "Round %d", gpl_combat_round(c));
        snprintf(l2, sizeof(l2), "%s", "");
        snprintf(l3, sizeof(l3), "%s", "");
        ui_combat_set(p, l1, l2, l3);
        return;
    }
    {
        gpl_party_member *m = party_member_of(c->world, a->object);
        p->figure = (a->side == 0 && m) ? party_figure(m->figure) : NULL;
        p->move_max = COMBAT_MOVE_ALLOWANCE;
        p->move_left = p->move_max - a->moved;
        if (p->move_left < 0)
            p->move_left = 0;
        p->attack_left = !a->attacked;
    }
    snprintf(l1, sizeof(l1), "Round %d - %s (%s)", gpl_combat_round(c),
             a->name, a->side ? "FOE" : "PARTY");
    snprintf(l2, sizeof(l2), "HP %d/%d  AC %d  Move %d/%d  Attack %s", a->hp,
             a->max_hp, a->ac, p->move_left, p->move_max,
             p->attack_left ? "ready" : "used");
    snprintf(l3, sizeof(l3),
             "Click an enemy to attack | Esc ends the turn");
    ui_combat_set(p, l1, l2, l3);
}

/* The LOOK command's inspection line survives until its timeout, even
 * though the card normally shows the latest combat log line. */
static void app_look_message(ui_combat *panel)
{
    if (!panel || !APP_LOOK_MSG[0])
        return;
    if (APP_NOW_MS < APP_LOOK_UNTIL)
        ui_combat_set_message(panel, APP_LOOK_MSG);
    else
        APP_LOOK_MSG[0] = '\0';
}

static void combat_input(dsun_context_stack *ctx, gpl_combat **battlep,
                         ui *u, ui_combat *panel, const engine_input *in,
                         int *seen)
{
    gpl_combat *c = battlep ? *battlep : NULL;
    int dx = 0, dy = 0, direction_option;
    const char *notice = NULL;
    if (!c || !panel || !panel->open || !in)
        return;
    app_events_pump(c, APP_NOW_MS);
    /* never leave the stance popup up once the fight is over */
    if (!gpl_combat_active(c) && APP_COMBAT_MENU.open) {
        ui_menu_close(u, &APP_COMBAT_MENU);
        APP_COMBAT_MENU.result = -1;
    }
    /* the stance popup owns the pad while it is up */
    if (APP_COMBAT_MENU.open) {
        int key = UI_KEY_NONE;
        if (in->buttons & ENGINE_BTN_UP)
            key = UI_KEY_UP;
        else if (in->buttons & ENGINE_BTN_DOWN)
            key = UI_KEY_DOWN;
        else if (in->buttons & ENGINE_BTN_CONFIRM)
            key = UI_KEY_ENTER;
        else if (in->buttons & ENGINE_BTN_CANCEL)
            key = UI_KEY_ESC;
        if (key != UI_KEY_NONE &&
            ui_menu_key(&APP_COMBAT_MENU, key))
            app_combat_menu_apply(c, APP_COMBAT_MENU.result);
        print_combat_log(c, seen);
        combat_panel_update(panel, c);
        return;
    }
    if (!gpl_combat_active(c)) {
        /* play the last blow out before accepting the continue key */
        if (app_events_busy(c)) {
            print_combat_log(c, seen);
            combat_panel_update(panel, c);
            return;
        }
        print_combat_log(c, seen);
        combat_panel_update(panel, c);
        if (in->buttons & (ENGINE_BTN_CONFIRM | ENGINE_BTN_CANCEL)) {
            gpl_combat_reap(c);
            ui_combat_close(u, panel);
            dsun_context_leave(ctx);
            *battlep = NULL;
            /* the party regroups around the leader after the fight */
            gpl_world_party_gather(c->world);
            app_fx_reset();
        }
        return;
    }
    /* one visible action at a time: the timeline owns the current turn */
    if (app_events_busy(c)) {
        print_combat_log(c, seen);
        combat_panel_update(panel, c);
        return;
    }
    if (in->buttons & ENGINE_BTN_UP)
        dy--;
    if (in->buttons & ENGINE_BTN_DOWN)
        dy++;
    if (in->buttons & ENGINE_BTN_LEFT)
        dx--;
    if (in->buttons & ENGINE_BTN_RIGHT)
        dx++;
    /* UX shortcut: the arrow keys stand in for the original's icon grid
     * (which is mouse-driven; see gpl_combat_option in engine/combat.h).
     * A single direction maps to the matching compass action; a diagonal
     * has no action and falls back to a raw step. */
    direction_option = 0;
    if (dx && !dy)
        direction_option = dx < 0 ? 7 : 3;
    else if (dy && !dx)
        direction_option = dy < 0 ? 1 : 5;
    if ((dx || dy) && gpl_combat_is_party_turn(c)) {
        gpl_combat_events_clear(c);
        if (direction_option) {
            if (gpl_combat_option(c, direction_option))
                app_events_start(c, APP_NOW_MS);
        } else if (gpl_combat_move_step(c, dx, dy)) {
            app_events_start(c, APP_NOW_MS);
        }
    } else if ((in->buttons & ENGINE_BTN_CONFIRM) &&
               gpl_combat_is_party_turn(c)) {
        gpl_combat_events_clear(c);
        if (gpl_combat_attack_nearest(c))
            app_events_start(c, APP_NOW_MS);
        else {
            /* nothing to hit: offer guard / wait / end turn */
            notice = "No adjacent enemy.";
            fprintf(stderr, "dsun: combat: %s\n", notice);
            app_combat_menu_open();
        }
    } else if ((in->buttons & ENGINE_BTN_CANCEL) &&
               gpl_combat_is_party_turn(c)) {
        gpl_combat_events_clear(c);
        gpl_combat_end_turn(c);
        gpl_combat_run_enemies(c);
        app_events_start(c, APP_NOW_MS);
    }
    print_combat_log(c, seen);
    combat_panel_update(panel, c);
    if (notice)
        ui_combat_set_message(panel, notice);
}

/* Hand every party member to combat and log the split; the engine's
 * gpl_world_combat_place forms the members around the leader (the original
 * keeps them as separate map icons and fights with those positions). */
static int place_party_around(gpl_world *world, int32_t *party)
{
    int nparty = 0, i;
    if (!world)
        return 0;
    if (gpl_world_combat_place(world) > 0)
        gpl_world_party_gather(world);
    for (i = 0; i < world->nparty; i++) {
        gpl_party_member *m = &world->party[i];
        gpl_object *o = gpl_world_find_object(world, m->object);
        if (!o)
            continue;
        if (party)
            party[nparty] = o->id;
        nparty++;
        fprintf(stderr, "dsun: combat stage: party %s at (%d,%d) sprite %d\n",
                m->name[0] ? m->name : "?", o->x, o->y, o->sprite);
    }
    return nparty;
}

/* A foe staged for a native encounter: the original's creatures enter on
 * the arena floor around the party, so pick a free walkable tile in front
 * (south) rather than a fixed offset that can land behind the UI window. */
static gpl_object *stage_foe(gpl_world *world, int32_t handle, int sprite,
                             int px, int py)
{
    static const int dx[] = {0, -2, 2, -1, 1, -3, 3, 0, -2, 2};
    static const int dy[] = {3, 3, 3, 2, 2, 4, 4, 4, 5, 5};
    gpl_object *o = gpl_world_find_object(world, handle);
    int k, x = px, y = py, found = 0;
    for (k = 0; k < (int)(sizeof(dx) / sizeof(dx[0])); k++) {
        int cx = px + dx[k], cy = py + dy[k];
        if (!gpl_world_walkable(world, cx, cy))
            continue;
        if (gpl_world_object_at(world, cx, cy, o ? o->id : 0) != 0)
            continue;
        x = cx;
        y = cy;
        found = 1;
        break;
    }
    if (!found && !gpl_world_find_open(world, px, py, &x, &y))
        return NULL;
    if (!o)
        o = gpl_world_add_object(world, handle, x, y, 0);
    if (!o)
        return NULL;
    o->x = x;
    o->y = y;
    o->sprite = sprite;
    fprintf(stderr, "dsun: combat stage: foe %ld at (%d,%d) sprite %d\n",
            (long)o->id, o->x, o->y, o->sprite);
    return o;
}

/* Start the arena encounter: place every party member, spawn two beasts, roll
 * initiative and push a COMBAT context. Returns the fight or NULL. */
static gpl_combat *start_arena_combat(engine_arena *game, gpl_world *world,
                                      dsun_context_stack *ctx)
{
    int32_t party[GPL_WORLD_MAX_PARTY], foes[2];
    int nparty = 0, nfoes = 0, i;
    gpl_party_member *mainp;
    gpl_object *mainobj;
    int px = 31, py = 20;
    gpl_combat *c;

    if (!game || !world || !ctx)
        return NULL;
    gpl_world_combat_place(world);
    mainp = gpl_world_main(world);
    mainobj = mainp ? gpl_world_find_object(world, mainp->object) : NULL;
    if (mainobj) {
        px = mainobj->x;
        py = mainobj->y;
    }
    nparty = place_party_around(world, party);
    for (i = 0; i < 2; i++) {
        int32_t id = -30001 - i;
        gpl_object *o =
            stage_foe(world, id, i == 0 ? 171 : 269, px, py);
        if (o)
            foes[nfoes++] = o->id;
    }
    if (nparty == 0 || nfoes == 0)
        return NULL;
    c = gpl_combat_create(game, world);
    if (c)
        gpl_combat_set_items(c, APP_ITEMS);
    if (!c || gpl_combat_begin(c, party, nparty, foes, nfoes) != 1)
        return NULL;
    dsun_context_enter(ctx, DSUN_CTX_COMBAT, -1, 0);
    fprintf(stderr, "dsun: combat: %d party vs %d foes at (%d,%d)\n",
            nparty, nfoes, px, py);
    return c;
}

/* The arena encounter starts when the leader steps onto the arena floor
 * after the opening. Shared by keyboard movement and the click queue.
 *
 * The floor is the dark central platform at (ARENA_FIGHT_X, ARENA_FIGHT_Y)
 * = (31,29); the party enters at (31,20), nine rows north of it, and the
 * exit corridor (the box trigger at (28..32,11) that tports to the next
 * region) lies further north again. The old MVP gate fired on y <= 12,
 * i.e. in that exit corridor - so reaching the exit door started a fight
 * with foes staged in front of the party (the "gargoyles" shooting). Gate
 * on the platform instead: the party must be on the south floor near the
 * platform centre, not up at the exit. */
static gpl_combat *app_arena_battle(engine_arena *game, gpl_world *world,
                                    dsun_context_stack *ctx, const char *scene,
                                    int intro_done, gpl_combat *battle,
                                    gpl_ui *gui, ui *u, ui_combat *panel,
                                    int *seen)
{
    gpl_party_member *mainp;
    gpl_object *o;
    if (!game || !world || !ctx || battle || !intro_done || !scene ||
        strcmp(scene, "arena") != 0)
        return battle;
    mainp = gpl_world_main(world);
    o = mainp ? gpl_world_find_object(world, mainp->object) : NULL;
    /* on the platform floor: at or south of a few rows above its centre,
     * and within the platform's width. */
    if (!o || o->y < ARENA_FIGHT_Y - 5 ||
        o->x < ARENA_FIGHT_X - 6 || o->x > ARENA_FIGHT_X + 6)
        return battle;
    battle = start_arena_combat(game, world, ctx);
    if (!battle)
        return NULL;
    if (gui)
        gpl_ui_clear(gui);
    if (u && panel)
        ui_combat_open(u, panel, "COMBAT");
    print_combat_log(battle, seen);
    if (panel)
        combat_panel_update(panel, battle);
    return battle;
}

extern engine_platform *engine_platform_null(void);
#ifdef WITH_SDL3
extern engine_platform *engine_platform_sdl3(void);
extern engine_platform *engine_platform_sdl3gpu(void);
#endif

/* --- script-driven fight (the gladiator sequence) ---
 *
 * The fight the scripts run, not the native sim: chunk 3 @374 is the
 * attacktrigger mobilization (it reads the combatant fields — the psp gate
 * `obj[32807].49 > 2`, the engagement targets `obj[..].48` — makes the
 * beasts hostile and hunts them, then arms `inlostrigger 89, 74, -87, 5`);
 * chunk 74 @89 is the fight wrapper (`clear los`, `fight`, `wait`);
 * chunk 74 @135/171 are the award entries, which print party names through
 * field 0x13 of the bound combatant slots. The driver reproduces the
 * player-side causes in order: the gladiators step onto the floor, two of
 * them strike the beasts (their handlers run), the party closes in (the
 * inlos trigger fires) and the wrapper resolves the fight. */
typedef struct scriptfight_state {
    int stage;      /* 0 intro, 1 strike, 2 close, 3 award, 4 done */
    int32_t beast[2];
    int strikes;    /* attacktrigger handlers queued */
    int awards;     /* award entries queued */
    int fought;
    unsigned frames;
} scriptfight_state;

static scriptfight_state SF;

/* The fight statement's app side: the current hostile set against the
 * party, resolved by the native combat sim synchronously — the chunk
 * resumes right after the opcode, exactly where the original's engine
 * returns from its combat overlay. */
static void app_script_fight(void *ud, long pc)
{
    scriptfight_state *sf = ud;
    gpl_world *w = APP_WORLD;
    int32_t party[GPL_WORLD_MAX_PARTY], foes[2];
    int nparty = 0, nfoes = 0, i, seen = 0;
    gpl_combat *c;

    (void)pc;
    if (!w || !APP_GAME)
        return;
    for (i = 0; i < w->nparty; i++)
        if (gpl_world_find_object(w, w->party[i].object))
            party[nparty++] = w->party[i].object;
    for (i = 0; i < 2; i++)
        if (gpl_world_find_object(w, sf->beast[i]))
            foes[nfoes++] = sf->beast[i];
    if (nparty == 0 || nfoes == 0) {
        fprintf(stderr, "dsun: scriptfight: fight opcode: no combatants\n");
        return;
    }
    c = gpl_combat_create(APP_GAME, w);
    if (c)
        gpl_combat_set_items(c, APP_ITEMS);
    if (!c || gpl_combat_begin(c, party, nparty, foes, nfoes) != 1) {
        fprintf(stderr, "dsun: scriptfight: fight opcode: could not begin\n");
        return;
    }
    fprintf(stderr,
            "dsun: scriptfight: fight opcode: %d party vs %d foes\n",
            nparty, nfoes);
    sf->fought = 1;
    while (gpl_combat_active(c))
        gpl_combat_auto_turn(c);
    print_combat_log(c, &seen);
    fprintf(stderr, "dsun: scriptfight: combat result: %s after %d rounds\n",
            gpl_combat_result_of(c) == COMBAT_VICTORY ? "victory" : "defeat",
            gpl_combat_round(c));
}

/* Stage 1: the gladiators step onto the floor and all three strike the
 * same beast, in line order. Each strike runs the chunk 3 attacktrigger
 * handler with the attacker as the world's current object; the handler's
 * gate needs the party psionic's psp (field 0x49 > 2) and the two
 * front-liners engaged on one target (field 0x48 equal), and its branch
 * keys on the mage's engagement (field 0x48 of the psionic's slot): the
 * third strike passes everything, prints the credit line (a field 0x13
 * name read) and mobilizes — the beasts turn hostile, the hunts go out
 * and the inlos fight triggers arm. */
static void scriptfight_strike(dsun_context_stack *ctx, gpl_vm *vm,
                               gpl_world *w)
{
    gpl_party_member *mainp = gpl_world_main(w);
    int32_t attackers[3];
    int psp_off = dsun_field_offset(DSUN_FIELD_TYPE_COMBAT, 0x49);
    int i, nparty;

    /* the show fighters enter staged: they are not ETAB placements (the
     * region's table carries no -87/-229; the original stages them off
     * grid and walks them in, e.g. chunk 74's `tport GNAM[38], 255, 99`),
     * so the driver materialises them on the arena floor near the camera
     * pan tiles before the strikes */
    for (i = 0; i < 2; i++) {
        gpl_object *o = gpl_world_find_object(w, SF.beast[i]);
        int bx = 53, by = 21, sx, sy;
        if (o) {
            if (o->x >= 0 && o->x < w->width)
                bx = o->x, by = o->y;
        } else if (gpl_world_find_open(w, bx, by, &sx, &sy)) {
            o = gpl_world_add_object(w, SF.beast[i], sx, sy, 0);
            if (o)
                /* sprites 171/269: the rampager and slig art the
                 * arena bout uses (the raw template ids 87/229 have no
                 * OJFF record in this region's heap) */
                o->sprite = i == 0 ? 171 : 269;
        }
        fprintf(stderr,
                "dsun: scriptfight: beast %d (%ld) at %ld,%ld\n", i,
                (long)SF.beast[i], o ? (long)o->x : -1L,
                o ? (long)o->y : -1L);
    }

    gpl_world_combat_place(w);
    nparty = place_party_around(w, NULL);
    fprintf(stderr, "dsun: scriptfight: gladiators forward: %d on the floor\n",
            nparty);
    /* the handler gates on field 0x49 (status in the verified table); the
     * no-save fixture carries 0 there, so the third member stands in with
     * a mid value — writer and reader use the same field id, so the scene
     * drives the script either way */
    if (w->nparty > 2 && psp_off >= 0)
        w->party[2].combat[psp_off] = 18; /* the gate field: > 2 */
    attackers[0] = mainp ? mainp->object : 0;
    attackers[1] = w->nparty > 1 ? w->party[1].object : attackers[0];
    attackers[2] = w->nparty > 2 ? w->party[2].object : attackers[0];
    /* field 0x48 is the record's object id (+0x06). The handler compares
     * the ids of two party-bound slots and against the beast id; the
     * shipped records carry the party's own ids, so the comparison cannot
     * hold (an authoring mistake — the "missing data" the scripts assume).
     * Bind the three fighters' records to the beast the way the gate
     * expects so the arming tail runs, and give each its roster index so
     * the obj[X].47:NN chain reads its own character record. */
    for (i = 0; i < 3; i++) {
        gpl_party_member *pm = gpl_world_party_for_object(w, attackers[i]);
        if (!pm)
            continue;
        if (w->nparty > 0 && pm >= w->party && pm < w->party + w->nparty) {
            int pi = (int)(pm - w->party);
            pm->combat[4] = (uint8_t)pi;
            pm->combat[5] = 0;
        }
        pm->combat[6] = (uint8_t)((int32_t)SF.beast[0] & 0xff);
        pm->combat[7] = (uint8_t)(((int32_t)SF.beast[0] >> 8) & 0xff);
    }
    for (i = 0; i < 3; i++) {
        const gpl_trigger *t =
            gpl_vm_find_object_trigger(vm, 0x65, SF.beast[0]);
        gpl_object *a = gpl_world_find_object(w, attackers[i]);
        if (!t || !a)
            continue;
        /* the attacker commits: hunt is the engagement the handler reads
         * back through field 0x48; all three take the same beast */
        gpl_world_order_hunt(w, attackers[i], SF.beast[0]);
        w->self = attackers[i];
        if (APP_VIEW)
            region_view_play_action(
                APP_VIEW, w, attackers[i], GPL_ACTION_ATTACK,
                region_view_facing_to(w, attackers[i], SF.beast[0]),
                APP_NOW_MS);
        trigger_start(ctx, t->chunk, t->entry, "scriptfight: strike");
        SF.strikes++;
    }
}

/* The award entries in chunk 74 (@0x87 all-party, @0xab single) are shared
 * subroutines: every caller sets GNUM[16] to the authored amount and then
 * does `global sub 135|171, 74` (chunk 5 @0x193 -> 750, chunk 8 @0x9b9 ->
 * 10, chunk 10 @0x20b -> 2000, ...). Nothing in the arena flow sets the
 * slot - neither chunk 3, chunk 74 nor the object dispatcher chunk 2 - and
 * the beast-fight wrapper (@0x59) never calls an award, so the original
 * grants no scripted xp for winning the bout. The scene still exercises the
 * award path, with the slot primed the way a caller primes it. */
static void scriptfight_award(dsun_context_stack *ctx, gpl_vm *vm,
                              int single)
{
    /* prime the slot right before each entry runs: the award clears it */
    gpl_vm_set(vm, "GNUM", 16, 750);
    if (single)
        trigger_start(ctx, 74, 171, "scriptfight: award one");
    else
        trigger_start(ctx, 74, 135, "scriptfight: award all");
    SF.awards++;
}

/* One frame of the fight flow; returns 1 when the sequence is complete. */
static int scriptfight_step(dsun_context_stack *ctx, gpl_vm *vm,
                            gpl_world *w, gpl_ui *gui, ui *u,
                            int intro_done)
{
    if (!ctx || !vm || !w)
        return 0;
    /* the handlers' placeholder request screens are dismissed the way a
     * key press would; they would otherwise starve the panel stack the
     * wait countdown needs */
    gpl_ui_request_dismiss_all(gui);
    /* the driver never waits on the reader: a dialogue gate held by a
     * script advances on its own */
    if (vm && gpl_vm_page_pending(vm))
        gpl_vm_supply_page(vm);
    if (SF.frames < 4000000u)
        SF.frames++;
    if (SF.stage == 0) {
        /* wait for the intro announcement, then charge */
        if (intro_done && dsun_context_depth(ctx) == 1) {
            SF.stage = 1;
            scriptfight_strike(ctx, vm, w);
        }
    } else if (SF.stage == 1) {
        if (dsun_context_depth(ctx) == 1) {
            SF.stage = 2;
            fprintf(stderr, "dsun: scriptfight: closing in\n");
        }
    } else if (SF.stage == 2) {
        if (!SF.fought)
            dispatch_los(ctx, vm, w);
        if (SF.fought && dsun_context_depth(ctx) == 1) {
            SF.stage = 3;
            scriptfight_award(ctx, vm, 0);
        }
    } else if (SF.stage == 3) {
        if (dsun_context_depth(ctx) == 1) {
            SF.stage = 4;
            scriptfight_award(ctx, vm, 1);
        }
    } else if (SF.stage == 4) {
        if (dsun_context_depth(ctx) == 1) {
            SF.stage = 5;
            fprintf(stderr,
                    "dsun: scriptfight: done: %d strikes, fight %s, "
                    "%d award entries, %ld field reads\n",
                    SF.strikes, SF.fought ? "resolved" : "missing",
                    SF.awards, field_reads);
            return 1;
        }
    }
    if (SF.stage < 5 && SF.frames > 5000u) {
        fprintf(stderr, "dsun: scriptfight: stalled at stage %d frame %u\n",
                SF.stage, SF.frames);
        {
            gpl_party_member *mainp = gpl_world_main(w);
            gpl_object *mo = mainp ? gpl_world_find_object(w, mainp->object)
                                   : NULL;
            int b;
            for (b = 0; b < 2; b++) {
                gpl_object *bo = gpl_world_find_object(w, SF.beast[b]);
                fprintf(stderr,
                        "dsun: scriptfight: main %ld,%ld beast %d at %ld,%ld\n",
                        mo ? (long)mo->x : -1L, mo ? (long)mo->y : -1L, b,
                        bo ? (long)bo->x : -1L, bo ? (long)bo->y : -1L);
            }
        }
        SF.stage = 5;
        return 1;
    }
    return SF.stage == 5;
}

static void frame_pattern(uint8_t *frame, int pitch)
{
    int x, y;
    for (y = 0; y < FRAME_H; y++)
        for (x = 0; x < FRAME_W; x++)
            frame[y * pitch + x] = (uint8_t)((x / 8 + y / 8) & 0xFF);
}

static void write_transcript(const char *path, ui *u, int have_ui,
                             const engine_debug *dbg)
{
    FILE *f;
    int i, n;
    if (!path)
        return;
    f = fopen(path, "w");
    if (!f)
        return;
    if (have_ui && u) {
        ui_panel *con = NULL;
        for (i = 0; i < ui_depth(u); i++)
            if (u->panels[i].kind == UI_PANEL_CONSOLE) {
                con = &u->panels[i];
                break;
            }
        if (con) {
            n = ui_console_lines(con);
            for (i = 0; i < n; i++)
                fprintf(f, "TEXT\t%s\n", ui_console_line(con, i));
        }
        n = ui_signal_count(u);
        for (i = 0; i < n; i++) {
            const ui_signal *s = ui_signal_at(u, i);
            if (s)
                fprintf(f, "SIGNAL\t%d\t%d\t%s\n", s->kind, s->code, s->text);
        }
    }
    if (dbg && dbg->open) {
        for (i = 0; i < dbg->nlines; i++)
            fprintf(f, "DEBUG\t%s\n", dbg->lines[i]);
    }
    fclose(f);
}

/* --- debug console snapshot ------------------------------------------- */

typedef struct debug_view {
    const char *scene;
    const dsun_region_view *view;
    gpl_world *world;
    gpl_vm *vm;
    gpl_ui *gui;
    ui *ui_ctx;
    dsun_context_stack *ctx;
    gpl_combat *battle;
    long active_script;
    size_t active_entry;
    int script_suspended;
    int entry_x, entry_y;
    int vx, vy;
    unsigned frame;
} debug_view;

static const char *panel_kind_name(ui_panel_kind k)
{
    switch (k) {
    case UI_PANEL_CONSOLE:
        return "CONSOLE";
    case UI_PANEL_MENU:
        return "MENU";
    case UI_PANEL_INPUT:
        return "INPUT";
    case UI_PANEL_PICTURE:
        return "PICTURE";
    case UI_PANEL_STATUS:
        return "STATUS";
    case UI_PANEL_SIGNAL:
        return "SIGNAL";
    case UI_PANEL_REQUEST:
        return "REQUEST";
    }
    return "?";
}

static const char *signal_kind_name(int k)
{
    switch (k) {
    case UI_SIGNAL_REQUEST:
        return "REQUEST";
    case UI_SIGNAL_QUERY:
        return "QUERY";
    case UI_SIGNAL_TEXT:
        return "TEXT";
    case UI_SIGNAL_MENU:
        return "MENU";
    case UI_SIGNAL_INPUT:
        return "INPUT";
    case UI_SIGNAL_EFFECT:
        return "EFFECT";
    case UI_SIGNAL_MEDIA:
        return "MEDIA";
    case UI_SIGNAL_PICTURE:
        return "PICTURE";
    case UI_SIGNAL_TRACE:
        return "TRACE";
    case UI_SIGNAL_UNKNOWN:
        return "UNKNOWN";
    }
    return "?";
}

static void debug_clean(char *s)
{
    size_t i;
    if (!s)
        return;
    for (i = 0; s[i]; i++)
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126)
            s[i] = ' ';
}

/* Fill the portable snapshot shown by the platform's debug overlay. */
static void debug_fill(engine_debug *d, const debug_view *v)
{
    int n = 0, i;
    const dsun_context_frame *top;
    ui_panel *panel;
    if (!d)
        return;
    snprintf(d->title, sizeof(d->title), "DarkSun debug (F1)");
    d->nlines = 0;
    if (!v)
        return;
#define DL(...)                                                        \
    do {                                                               \
        if (n < ENGINE_DEBUG_MAX_LINES) {                              \
            snprintf(d->lines[n], ENGINE_DEBUG_LINE_LEN, __VA_ARGS__); \
            debug_clean(d->lines[n]);                                  \
            n++;                                                       \
        }                                                              \
    } while (0)
    DL("scene: %s region=0x%X entry=(%d,%d)",
       v->scene ? v->scene : "-", v->view ? v->view->region_number : -1,
       v->entry_x, v->entry_y);
    DL("view: camera=(%d,%d) frame=%u", v->vx, v->vy, v->frame);
    top = v->ctx ? dsun_context_top_const(v->ctx) : NULL;
    if (top)
        DL("context: %s depth=%d ticks=%d", dsun_context_name(top->kind),
           dsun_context_depth(v->ctx), top->ticks);
    else
        DL("context: -");
    if (v->active_script >= 0)
        DL("script: chunk=%ld entry=%zu pc=0x%lx steps=%ld%s",
           v->active_script, v->active_entry,
           v->vm ? gpl_vm_pc(v->vm) : 0,
           v->vm ? gpl_vm_steps(v->vm) : 0,
           v->script_suspended ? " SUSPENDED" : "");
    else if (top && top->script >= 0)
        DL("script: queued chunk=%ld entry=%zu", top->script, top->entry);
    else
        DL("script: none");
    if (v->vm)
        DL("vm: accum=%ld clock=%lu", (long)gpl_vm_accum(v->vm),
           (unsigned long)gpl_vm_clock(v->vm));
    panel = v->ui_ctx ? ui_top(v->ui_ctx) : NULL;
    DL("ui: top=%s \"%s\"", panel ? panel_kind_name(panel->kind) : "-",
       panel ? panel->title : "");
    if (v->gui)
        DL("panels: menu=%d input=%d yn=%d wait=%d req=%d pic=%d",
           gpl_ui_menu_pending(v->gui), gpl_ui_input_pending(v->gui),
           gpl_ui_yn_pending(v->gui),
           v->vm ? gpl_vm_wait_pending(v->vm) : 0,
           gpl_ui_request_pending(v->gui),
           gpl_ui_picture_pending(v->gui));
    if (v->world) {
        DL("world: objects=%d party=%d money=%ld combat=%d",
           v->world->nobjects, v->world->nparty, v->world->money,
           v->world->in_combat);
        {
            char party[ENGINE_DEBUG_LINE_LEN];
            int used = 0;
            party[0] = '\0';
            for (i = 0; i < v->world->nparty && i < 4; i++) {
                int r = snprintf(party + used, sizeof(party) - (size_t)used,
                                 "%s%d ", v->world->party[i].name,
                                 v->world->party[i].hp);
                if (r < 0 || (size_t)(used + r) >= sizeof(party))
                    break;
                used += r;
            }
            DL("party HP: %s", party[0] ? party : "(none)");
        }
    }
    if (v->battle && gpl_combat_active(v->battle)) {
        combatant *a = gpl_combat_current(v->battle);
        DL("combat: round=%d %s hp=%d/%d", gpl_combat_round(v->battle),
           a ? a->name : "-", a ? a->hp : 0, a ? a->max_hp : 0);
    } else if (v->battle) {
        DL("combat: %s after %d rounds",
           gpl_combat_result_of(v->battle) == COMBAT_VICTORY ? "VICTORY"
                                                             : "DEFEAT",
           gpl_combat_round(v->battle));
    } else {
        DL("combat: none");
    }
    if (v->ui_ctx) {
        int ns = ui_signal_count(v->ui_ctx);
        int start = ns > 6 ? ns - 6 : 0;
        DL("signals: %d (last)", ns);
        for (i = start; i < ns && n < ENGINE_DEBUG_MAX_LINES; i++) {
            const ui_signal *sig = ui_signal_at(v->ui_ctx, i);
            if (sig)
                DL("%-7s %s", signal_kind_name(sig->kind), sig->text);
        }
    }
#undef DL
    d->nlines = n;
}

int main(int argc, char **argv)
{
    engine_platform *plat = NULL;
    engine_arena *game, *scratch, *region_mem;
    dsun_region_view *view = NULL;
    gpl_world *world = NULL;
    dsun_context_stack ctx;
    gpl_host host;
    gpl_vm *vm = NULL;
    gpl_ui gui;
    ui ui_ctx;
    ui shell_ui;
    dsun_fields field_ctx;
    int have_vm = 0;
    int game_font = 0;
    long active_script = -1;
    size_t active_entry = 0;
    int script_suspended = 0;
    int script_chunk = -1, script_entry = 1;
    int fight = 0, arena_intro_done = 0, combat_log_seen = 0;
    int scriptfight = 0;
    int start_inventory = 0;
    int start_party = 0;
    int new_game = 0;
    int campaign_triggers = 0;
    int replayed = 0;
    gpl_combat *battle = NULL;
    ui_combat combat_panel;
    engine_debug dbg;
    int debug_open = 0;
    inventory_ui inv;
    unsigned frames_limit = 0, frames_done = 0;
    unsigned frame_no = 0;
    engine_palette pal;
    uint8_t *frame, *pan_frame;
    char datadir[512];
    const char *backend = "sdl3";
    const char *datadir_in = "~/Games/DOS/DarkSun/SL/data";
    const char *scene = NULL;
    const char *transcript_path = NULL;
    int scene_x = -1, scene_y = -1;
    int region = 2, pal_id = 300, i, have_region = 0;
    int vx = 0, vy = 0;
    uint32_t last_ticks = 0, now, last_tick_ms = 0, tick_acc = 0;
    unsigned idle_wait = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            backend = argv[++i];
        else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc)
            datadir_in = argv[++i];
        else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
            region = (int)strtol(argv[++i], NULL, 16);
        }
        else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc)
            pal_id = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--scene") == 0 && i + 1 < argc) {
            const char *want = argv[++i];
            size_t k, n = sizeof(SCENES) / sizeof(SCENES[0]);
            for (k = 0; k < n; k++)
                if (strcmp(want, SCENES[k].name) == 0)
                    break;
            if (k == n) {
                fprintf(stderr, "unknown scene '%s'\n", want);
                return 2;
            }
            scene = SCENES[k].name;
            region = SCENES[k].region;
            scene_x = SCENES[k].entry_x;
            scene_y = SCENES[k].entry_y;
            SF.beast[0] = SCENES[k].beast[0];
            SF.beast[1] = SCENES[k].beast[1];
        }
        else if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc)
            setenv("ENGINE_NULL_OUT", argv[++i], 1);
        else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc) {
            setenv("ENGINE_NULL_INPUT", argv[++i], 1);
            replayed = 1;
        }
        else if (strcmp(argv[i], "--transcript") == 0 && i + 1 < argc)
            transcript_path = argv[++i];
        else if (strcmp(argv[i], "--fight") == 0)
            fight = 1;
        else if (strcmp(argv[i], "--scriptfight") == 0)
            scriptfight = 1;
        else if (strcmp(argv[i], "--new-game") == 0)
            new_game = 1;
        else if (strcmp(argv[i], "--debug") == 0)
            debug_open = 1;
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)
            frames_limit = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--inventory") == 0)
            start_inventory = 1;
        else if (strcmp(argv[i], "--party") == 0)
            start_party = 1;
        else if (strcmp(argv[i], "-x") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *comma = strchr(spec, ',');
            script_chunk = (int)strtol(spec, NULL, 0);
            if (comma)
                script_entry = (int)strtol(comma + 1, NULL, 0);
        }
    }

    if (!frames_limit) {
        const char *env = getenv("ENGINE_FRAMES");
        if (env)
            frames_limit = (unsigned)strtoul(env, NULL, 0);
    }

    APP_NEW_GAME = new_game;
    if (new_game && !scene) {
        scene = SCENES[0].name;
        region = SCENES[0].region;
        scene_x = SCENES[0].entry_x;
        scene_y = SCENES[0].entry_y;
        SF.beast[0] = SCENES[0].beast[0];
        SF.beast[1] = SCENES[0].beast[1];
    }

    if (datadir_in[0] == '~') {
        const char *home = getenv("HOME");
        snprintf(datadir, sizeof(datadir), "%s%s", home ? home : "",
                 datadir_in + 1);
    } else {
        snprintf(datadir, sizeof(datadir), "%s", datadir_in);
    }

    if (strcmp(backend, "null") == 0)
        plat = engine_platform_null();
#ifdef WITH_SDL3
    else if (strcmp(backend, "sdl3") == 0)
        plat = engine_platform_sdl3();
    else if (strcmp(backend, "sdl3gpu") == 0)
        plat = engine_platform_sdl3gpu();
#endif
    if (!plat) {
        fprintf(stderr, "unknown platform '%s'\n", backend);
        return 2;
    }

    game = engine_arena_create(GAME_ARENA_BYTES);
    scratch = engine_arena_create(SCRATCH_ARENA_BYTES);
    region_mem = engine_arena_create(REGION_ARENA_BYTES);
    if (!game || !scratch || !region_mem) {
        fprintf(stderr, "arena creation failed\n");
        return 2;
    }
    APP_GAME = game;

    /* region */
    {
        char rgnp[512], resp[512], gplp[512], objp[512];
        gff_file *res, *gpl, *obj;
        view = (dsun_region_view *)engine_arena_alloc(region_mem, sizeof(*view),
                                                      8);
        snprintf(rgnp, sizeof(rgnp), "%s/RGN%02X.GFF", datadir,
                 (unsigned)region);
        snprintf(resp, sizeof(resp), "%s/RESOURCE.GFF", datadir);
        snprintf(gplp, sizeof(gplp), "%s/GPLDATA.GFF", datadir);
        snprintf(objp, sizeof(objp), "%s/SEGOBJEX.GFF", datadir);
        res = gff_open(game, resp);
        gpl = gff_open(game, gplp);
        obj = gff_open(game, objp);
        if (!view || !res || !gpl || !obj ||
            region_view_init_shared(view, region_mem, rgnp, res, gpl, obj) != 0) {
            fprintf(stderr, "region load failed; showing test pattern\n");
            view = NULL;
        }
    }

    if (view)
        APP_REGION = view->region_number;

    /* world: region -> gpl_world (GMAP grid, ETAB objects, party) */
    if (view) {
        int nobjects;
        world = gpl_world_create(region_mem, MAP_W, MAP_H); /* 128x98 map */
        nobjects = world ? region_view_world_fill(view, world) : -1;
        if (nobjects < 0) {
            fprintf(stderr, "world fill failed\n");
            world = NULL;
        } else {
            fprintf(stderr, "dsun: region %d: %d objects\n",
                    view->region_number, nobjects);
            fprintf(stderr, "dsun: assets: %d tiles, %d walls, %d sprites\n",
                    view->ntile, view->nwall, view->nsprites);
        }
    }

    if (world) {
        char savep[512];
        gff_file *save;
        int nparty = 0;
        snprintf(savep, sizeof(savep), "%s/%s", datadir,
                 new_game ? "CHARSAVE.GFF" : "DARKRUN.GFF");
        save = gff_open(game, savep);
        if (save && gff_index_chunks(save) >= 0) {
            nparty = new_game ? ds1_charsave_load(save, world, 4)
                              : ds1_party_load(save, world);
            if (nparty < 0)
                nparty = 0;
        }
        if (new_game && nparty != 4) {
            fprintf(stderr, "dsun: cannot load the default party from %s\n",
                    savep);
            return 2;
        }
        if (!new_game && nparty == 0) {
            nparty = ds1_party_fixture(world);
            fprintf(stderr, "dsun: no saved party; fixture: %d members\n",
                    nparty);
        }
        if (new_game)
            fprintf(stderr, "dsun: new game: %d CHARSAVE templates\n", nparty);
        /* Items: SAVE/3 handle table + SAVE/7 instances, plus IT1R/NAME from
         * GPLDATA.GFF. Only saves carry the item blocks; a new game starts
         * with the CHARSAVE templates, which have no live instances yet. */
        if (!new_game) {
            char gplp[512];
            gff_file *gpl;
            snprintf(gplp, sizeof(gplp), "%s/GPLDATA.GFF", datadir);
            gpl = gff_open(game, gplp);
            APP_ITEMS = engine_arena_alloc(game, sizeof(*APP_ITEMS), 8);
            if (APP_ITEMS) {
                int layers = ds1_items_load(save, gpl, APP_ITEMS);
                if (layers > 0)
                    fprintf(stderr,
                            "dsun: items: %d records, %d handles, "
                            "%d IT1R rows, %d names\n",
                            APP_ITEMS->nitems, APP_ITEMS->nhandles,
                            APP_ITEMS->nit1r, APP_ITEMS->nnames);
                else
                    APP_ITEMS = NULL;
            }
        }
        {
            gpl_party_member *mainp = gpl_world_main(world);
            fprintf(stderr, "dsun: party: %d members (main: %s)\n",
                    world->nparty, mainp ? mainp->name : "none");
        }
    }

    /* The save does not (yet) record the party's map position: use the
     * scene's entry tile when it has one, else a walkable tile near the map
     * centre instead of the corner. */
    if (view && world) {
        gpl_party_member *mp = gpl_world_main(world);
        gpl_object *mo = mp ? gpl_world_find_object(world, mp->object) : NULL;
        int sx, sy;
        if (mo && scene_x >= 0 && scene_y >= 0 &&
            gpl_world_walkable(world, scene_x, scene_y)) {
            mo->x = scene_x;
            mo->y = scene_y;
            fprintf(stderr, "dsun: scene %s entry: (%d,%d)\n", scene, scene_x,
                    scene_y);
        } else if (mo && region_view_find_spawn(view, world, &sx, &sy)) {
            mo->x = sx;
            mo->y = sy;
            fprintf(stderr, "dsun: party spawn: (%d,%d)\n", sx, sy);
        }
        /* the party walks as separate icons: gather the followers around
         * the leader before any script runs */
        if (mo)
            gpl_world_party_gather(world);
    }

    /* the app starts in exploration until a script pushes another context */
    dsun_context_init(&ctx);
    dsun_context_enter(&ctx, DSUN_CTX_EXPLORATION, -1, 0);

    /* palette: region PAL, GPLDATA PAL/<region>, then CPAL[pal_id] */
    if (view && region_view_palette(view, pal_id, &pal) == 0) {
        const char *src = "CPAL";
        if (gff_find(view->rgn, "PAL", 0))
            src = "region PAL";
        else if (view->gpl && gff_find(view->gpl, "PAL", view->region_number))
            src = "GPLDATA PAL/<region>";
        have_region = 1;
        fprintf(stderr, "dsun: palette: %s\n", src);
    }

    plat->canvas_w = UI_W;
    plat->canvas_h = UI_H;
    /* the world is shown at the DOS 4:3 aspect and cropped by the canvas */
    plat->view_x = WORLD_X;
    plat->view_y = WORLD_Y;
    plat->view_w = WORLD_W;
    plat->view_h = WORLD_H;
    if (plat->video_init(plat, FRAME_W, FRAME_H, have_region ? &pal : NULL) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }
    if (have_region) {
        palette_cycle_reset(&pal);
        palette_apply(plat, &pal);
    }

    frame = (uint8_t *)engine_arena_alloc(scratch, (size_t)FRAME_W * FRAME_H, 16);
    if (!frame)
        return 2;
    memset(frame, 0, (size_t)FRAME_W * FRAME_H);
    pan_frame = (uint8_t *)engine_arena_alloc(
        scratch, (size_t)(FRAME_W + TILE) * (FRAME_H + TILE), 16);
    if (!pan_frame)
        return 2;

    /* UI + VM: the bridge owns the VM callbacks, the app drives the panels */
    ui_init(&ui_ctx, frame, FRAME_W, FRAME_H, FRAME_W);
    /* The shell lays out on a 2x grid (half game pixels, then quarter at
     * 4x): art/bitmap text stay game-pixel based and are scaled into it.
     * Parity tests force 1, where the renderer's 1x replay is exact. */
    {
        const char *uz = getenv("DSUN_UI_ZOOM");
        int zoom = uz && uz[0] ? atoi(uz) : 2;
        if (zoom < 1)
            zoom = 1;
        if (zoom > 4)
            zoom = 4;
        ui_ctx.ui_zoom = zoom;
        APP_UI_ZOOM = zoom;
    }
    /* The interface colours are palette entries, measured off captured screens
     * against the region palette (GPLDATA PAL 41 for the arena): dialogue ink
     * 45 (255,166,0), its shade/outline 17 (32,32,56), text panel face 26
     * (125,125,150) and panel shadow 25 (113,113,138). Only meaningful when a
     * region palette is loaded, so it is guarded. */
    if (have_region) {
        ui_ctx.fg = 45;
        ui_ctx.bg = 26;
        ui_ctx.border = 25;
        ui_ctx.title_fg = 45;
    }
    /* body text is the game's own RESOURCE.GFF FONT when the install has it:
     * its glyphs carry the 0xFE ink / 0x14 shade pair and abut (advance =
     * width), so the band text reproduces the capture. The baked Bitty face
     * is the fallback (it has no shade pixels, so it is outlined instead);
     * Anvil stays the heading face and the 3x5 placeholder remains below
     * that. */
    {
        /* DSUN_FONT=bitty forces the baked fallback (layout checks) */
        const char *font_mode = getenv("DSUN_FONT");
        int want_game =
            !(font_mode && strcmp(font_mode, "bitty") == 0);
        if (want_game && view && view->res &&
            gpl_font_load(&APP_BODY, view->res) == 0) {
            game_font = 1;
        ui_set_font(&ui_ctx, &APP_BODY);
            ui_set_text_outline(&ui_ctx, UI_TEXT_NO_OUTLINE,
                                have_region ? 17 : 0);
        } else if (gpl_font_bind(&APP_BODY, dsun_font_bitty,
                                 dsun_font_bitty_len) == 0) {
            ui_set_font(&ui_ctx, &APP_BODY);
            /* Bitty has no shade pixels: the dark outline stands in for it */
            ui_set_text_outline(&ui_ctx, have_region ? 17 : 0, 8);
        }
    }
    if (gpl_font_bind(&APP_TITLE, dsun_font_anvil, dsun_font_anvil_len) == 0)
        ui_set_title_font(&ui_ctx, &APP_TITLE);
    fprintf(stderr, "dsun: fonts: %s body %d px, heading %d px\n",
            game_font ? "game" : "fallback", APP_BODY.height,
            APP_TITLE.height);
    /* the recorded dialogue chrome: window -> text box -> art */
    if (view && uiart_load(&APP_ART, game, view->res) > 0) {
        uiwidget wind, ebox;
        memset(&APP_CHROME, 0, sizeof(APP_CHROME));
        /* WIND 3007's own background: the stone window and its beveled
         * rounded outline (the art is 320 wide, the client rect 318) */
        {
            const uiart_sprite *w = uiart_get(&APP_ART, UIART_BMP, 3007);
            if (w)
                APP_CHROME.window = &w->bm;
        }
        if (uiwidget_wind(view->res, 3007, &wind) == 0 && wind.box &&
            uiwidget_ebox(view->res, wind.box, &ebox) == 0 && ebox.art) {
            const uiart_sprite *s = uiart_get(&APP_ART, UIART_BMP, ebox.art);
            if (s)
                APP_CHROME.box = &s->bm;
        }
        /* the plaque: BUTN 2090's ICON 2090 and BMP 12000 are byte-identical */
        {
            const uiart_sprite *p = uiart_get(&APP_ART, UIART_BMP, 12000);
            if (p)
                APP_CHROME.portrait = &p->bm;
        }
        /* the WIND's pager buttons at the band's right edge: BUTN 2093 is
         * the 14x10 up arrow (ICON 2093); BUTN 2094 is 14x35 and its art
         * field points at ICON 12100, the vertical MORE indicator. ICON
         * 2094 (the 14x14 down arrow) is BUTN 10315's art in other windows;
         * it stays the fallback if 12100 is missing. */
        {
            const uiart_sprite *up = uiart_get(&APP_ART, UIART_ICON, 2093);
            const uiart_sprite *more = uiart_get(&APP_ART, UIART_ICON, 12100);
            const uiart_sprite *down = uiart_get(&APP_ART, UIART_ICON, 2094);
            if (up) {
                APP_CHROME.page_up = &up->bm;
                APP_CHROME.response_up = &up->bm;
            }
            if (down)
                APP_CHROME.response_down = &down->bm;
            if (more)
                APP_CHROME.page_down = &more->bm;
            else if (down)
                APP_CHROME.page_down = &down->bm;
        }
        APP_CHROME.window_x = BAND_WINDOW_X;
        APP_CHROME.window_y = BAND_WINDOW_Y;
        APP_CHROME.box_x = BAND_BOX_X;
        APP_CHROME.box_y = BAND_BOX_Y;
        APP_CHROME.text_x = BAND_TEXT_X;
        APP_CHROME.text_y = game_font ? BAND_TEXT_Y : BAND_TEXT_Y_BITTY;
        APP_CHROME.portrait_x = BAND_PLAQUE_X;
        APP_CHROME.portrait_y = BAND_PLAQUE_Y;
        APP_CHROME.face_x = BAND_FACE_X;
        APP_CHROME.face_y = BAND_FACE_Y;
        APP_CHROME.page_up_x = BAND_PAGER_X;
        APP_CHROME.page_up_y = BAND_PAGER_UP_Y;
        APP_CHROME.page_down_x = BAND_PAGER_X;
        APP_CHROME.page_down_y = BAND_PAGER_DOWN_Y;
        ui_set_chrome(&ui_ctx, &APP_CHROME);
        fprintf(stderr,
                "dsun: chrome: window %dx%d, box %dx%d, portrait %dx%d, "
                "pager %dx%d/%dx%d\n",
                APP_CHROME.window ? APP_CHROME.window->w : 0,
                APP_CHROME.window ? APP_CHROME.window->h : 0,
                APP_CHROME.box ? APP_CHROME.box->w : 0,
                APP_CHROME.box ? APP_CHROME.box->h : 0,
                APP_CHROME.portrait ? APP_CHROME.portrait->w : 0,
                APP_CHROME.portrait ? APP_CHROME.portrait->h : 0,
                APP_CHROME.page_up ? APP_CHROME.page_up->w : 0,
                APP_CHROME.page_up ? APP_CHROME.page_up->h : 0,
                APP_CHROME.page_down ? APP_CHROME.page_down->w : 0,
                APP_CHROME.page_down ? APP_CHROME.page_down->h : 0);
    }
    /* one Clay pass for the shell; the debug console is its first consumer.
     * The shell draws on the 384x216 widescreen canvas; the 320x200 game
     * frame is centered inside it. */
    shell_ui = ui_ctx;
    shell_ui.frame = APP_SHELL_FRAME;
    shell_ui.w = UI_W;
    shell_ui.h = UI_H;
    shell_ui.pitch = UI_W;
    shell_ui.view_x = VM_X;
    shell_ui.view_y = VM_Y;
    shell_ui.world_x = VIEW_X;
    shell_ui.world_y = VIEW_Y;
    shell_ui.world_w = VIEW_W;
    shell_ui.world_h = VIEW_H;
    memset(APP_SHELL_FRAME, 0, sizeof(APP_SHELL_FRAME));
    if (dsun_shell_init(&shell_ui) != 0) {
        fprintf(stderr, "dsun: Clay shell unavailable\n");
    } else {
        APP_SHELL_READY = 1;
    }
    inventory_init(&inv, APP_CHROME.window, &APP_ART);
    party_ui_init(&APP_PARTY_VIEW, APP_CHROME.window, &APP_ART);
    /* The world screen plates its margins with the original stone backdrop,
     * cut around the centered viewport by vmui_build. */
    {
        const uiart_sprite *bg = uiart_get(&APP_ART, UIART_BMP, 13001);
        if (bg && bg->ok && bg->bm.px) {
            APP_SHELL_BG = (ui_nine_slice){&bg->bm, 0, 0, 0, 0, 0,
                                           0, 0, 0, 0, 1};
            APP_SHELL_BG_OK = 1;
        }
    }
    if (view && world) {
        gpl_world_host_init(&host, world);
        world->game = 1; /* DS1 request numbering for the SL data */
        APP_ORIG_REQUEST = host.request;
        host.request = app_request;
        APP_ORIG_SERVICE = host.service;
        host.service = app_service;
        APP_WORLD = world;
        vm = gpl_vm_create(game, view->gpl);
        APP_VM = vm;
        if (vm) {
            int ntrig = 0;
            gpl_vm_set_host(vm, &host);
            /* a runaway script must not hang the frame loop */
            gpl_vm_set_step_limit(vm, 200000);
            field_ctx.obj = view->obj;
            gpl_vm_set_fields(vm, &field_ctx, app_field);
            gpl_vm_set_strfields(vm, &field_ctx, app_strfield);
            gpl_vm_set_fight(vm, &SF, app_script_fight);
            if (getenv("DSUN_TRACE")) /* per-instruction VM trace */
                gpl_vm_set_trace(vm, 1);
            /* the game's dialogue band: WIND 3007, one stone window across
             * the top with the text set at its recorded inset. No title:
             * engine events go to the debug console's signal log, so this
             * panel carries the game's text only. */
            if (APP_CHROME.box)
                ui_push(&ui_ctx, UI_PANEL_CONSOLE, BAND_X, BAND_Y, BAND_W,
                        BAND_H, NULL);
            else
                ui_push(&ui_ctx, UI_PANEL_CONSOLE, 0, FRAME_H - FRAME_H / 3,
                        FRAME_W, FRAME_H / 3, NULL);
            if (ui_top(&ui_ctx))
                ui_top(&ui_ctx)->hidden = 1; /* opens with the first speech */
            gpl_ui_attach(&gui, &ui_ctx, vm);
            /* headless runs without scripted input have no reader: the
             * dialogue gate streams the script through untouched */
            gpl_ui_set_gate_auto(&gui, strcmp(backend, "null") == 0 &&
                                           !replayed);
            APP_UI = &gui; /* request/service logging is live from here */
            have_vm = 1;
            if (new_game) {
                int rc = gpl_vm_run_master(vm, 99);
                fprintf(stderr, "dsun: master 99: rc=%d steps=%ld\n", rc,
                        gpl_vm_steps(vm));
                if (rc == 0) {
                    campaign_triggers = gpl_vm_trigger_count(vm);
                    rc = gpl_vm_run_master(vm, view->region_number);
                }
                fprintf(stderr, "dsun: master %d: rc=%d steps=%ld\n",
                        view->region_number, rc, gpl_vm_steps(vm));
                if (rc != 0)
                    return 2;
                ntrig = gpl_vm_trigger_count(vm);
            } else {
                ntrig = region_view_triggers(view, vm);
            }
            fprintf(stderr, "dsun: triggers: %d\n", ntrig < 0 ? 0 : ntrig);
            /* the opening beat is registered as an idle trigger: fire it once
             * after the MAS triggers are armed (unless -x selected a script) */
            if (script_chunk < 0 && !fight)
                dispatch_idle(&ctx, vm);
        }
    }
    if (have_vm && script_chunk >= 0) {
        dsun_context_enter(&ctx, DSUN_CTX_DIALOGUE, script_chunk,
                           (size_t)script_entry);
        fprintf(stderr, "dsun: script %d entry %d queued\n", script_chunk,
                script_entry);
    }

    /* headless/verification entry: resolve the arena fight now */
    if (fight && have_vm) {
        battle = start_arena_combat(game, world, &ctx);
        if (battle) {
            while (gpl_combat_active(battle))
                gpl_combat_auto_turn(battle);
            gpl_combat_reap(battle);
            print_combat_log(battle, &combat_log_seen);
            fprintf(stderr, "dsun: combat result: %s after %d rounds\n",
                    gpl_combat_result_of(battle) == COMBAT_VICTORY
                        ? "victory" : "defeat",
                    gpl_combat_round(battle));
            dsun_context_leave(&ctx);
            battle = NULL;
        }
    }

    if (start_inventory && world && APP_ITEMS) {
        inventory_open(&inv, world, APP_ITEMS, view);
        fprintf(stderr, "dsun: inventory open (%d items, %s)\n", inv.count,
                inv.member);
    }
    if (start_party && world)
        party_ui_open(&APP_PARTY_VIEW, world);

    while (1) {
        engine_input input;
        int vm_mx, vm_my;
        plat->input_poll(plat, &input);
        app_vm_mouse(&input, &vm_mx, &vm_my);
        APP_NOW_MS = plat->ticks_ms(plat);
        APP_VIEW = view;
        /* the retained party strip model feeds the band hit tests in this
         * same poll (the page branches run before the render section) */
        party_ui_sync(world);
        palette_cycle_advance(plat, APP_NOW_MS);
        palette_frame_tick(plat);
        /* the scripted fight holds the headless loop until it completes
         * (the null backend quits after a few frames otherwise) */
        if ((input.buttons & ENGINE_BTN_QUIT) && !scriptfight)
            break;
        /* the scripted fight owns the flow while it runs */
        if (scriptfight && have_vm) {
            if (scriptfight_step(&ctx, vm, world, have_vm ? &gui : NULL,
                                 &ui_ctx, arena_intro_done)) {
                scriptfight = 0;
                break;
            }
        }
        if ((input.buttons & ENGINE_BTN_DEBUG) &&
            !(input.buttons_prev & ENGINE_BTN_DEBUG))
            debug_open = !debug_open;
        /* software cursor: track the pointer; the right button cancels a
         * queued walk and any armed one-shot command */
        APP_CURSOR_X = input.mouse_x;
        APP_CURSOR_Y = input.mouse_y;
        if (input.mouse_right_clicked) {
            app_queue_cancel("right click");
            APP_CMD = APP_CMD_NONE;
        }
        if ((input.buttons & ENGINE_BTN_INVENTORY) &&
            !(input.buttons_prev & ENGINE_BTN_INVENTORY)) {
            if (inv.open)
                inventory_close(&inv);
            else if (world && APP_ITEMS &&
                     (dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION ||
                      dsun_context_kind_of(&ctx) == DSUN_CTX_DIALOGUE)) {
                party_ui_close(&APP_PARTY_VIEW);
                inventory_open(&inv, world, APP_ITEMS, view);
                fprintf(stderr, "dsun: inventory open (%d items, %s)\n",
                        inv.count, inv.member);
            }
        }
        if ((input.buttons & ENGINE_BTN_PARTY) &&
            !(input.buttons_prev & ENGINE_BTN_PARTY)) {
            if (APP_PARTY_VIEW.open) {
                party_ui_close(&APP_PARTY_VIEW);
                fprintf(stderr, "dsun: party view close\n");
            } else if (world &&
                       (dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION ||
                        dsun_context_kind_of(&ctx) == DSUN_CTX_DIALOGUE)) {
                inventory_close(&inv);
                party_ui_open(&APP_PARTY_VIEW, world);
            }
        }
        if (inv.open) {
            uint32_t pressed = input.buttons & ~input.buttons_prev;
            if (inventory_input(&inv, pressed)) {
                inventory_close(&inv);
                fprintf(stderr, "dsun: inventory close\n");
            }
            if (inv.open && input.mouse_clicked) {
                int btn = hud_button_at(input.mouse_ui_x, input.mouse_ui_y);
                int slot = party_slot_at(input.mouse_ui_x, input.mouse_ui_y);
                if (btn == HUD_BUTTON_INVENTORY) {
                    inventory_close(&inv);
                    fprintf(stderr, "dsun: inventory close\n");
                } else if (btn == HUD_BUTTON_PARTY) {
                    if (world) {
                        int sel = inv.member_index;
                        inventory_close(&inv);
                        party_ui_open(&APP_PARTY_VIEW, world);
                        party_ui_select(&APP_PARTY_VIEW, sel);
                    }
                } else if (slot >= 0) {
                    if (world && APP_ITEMS)
                        inventory_open_member(&inv, world, APP_ITEMS, view,
                                              slot);
                } else {
                    inventory_click(&inv, input.mouse_ui_x, input.mouse_ui_y);
                }
            }
            if (inv.open && (pressed & ENGINE_BTN_DROP)) {
                if (inventory_drop(&inv, world, APP_ITEMS, view))
                    fprintf(stderr, "dsun: inventory drop (%d left)\n",
                            inv.count);
            }
            goto render;
        }
        if (APP_PARTY_VIEW.open) {
            uint32_t pressed = input.buttons & ~input.buttons_prev;
            if (party_ui_input(&APP_PARTY_VIEW, pressed, input.wheel)) {
                party_ui_close(&APP_PARTY_VIEW);
                fprintf(stderr, "dsun: party view close\n");
            }
            if (APP_PARTY_VIEW.open && input.mouse_clicked) {
                int btn = hud_button_at(input.mouse_ui_x, input.mouse_ui_y);
                int slot = party_slot_at(input.mouse_ui_x, input.mouse_ui_y);
                if (btn == HUD_BUTTON_PARTY) {
                    party_ui_close(&APP_PARTY_VIEW);
                    fprintf(stderr, "dsun: party view close\n");
                } else if (btn == HUD_BUTTON_INVENTORY) {
                    if (world && APP_ITEMS) {
                        int sel = APP_PARTY_VIEW.selected;
                        party_ui_close(&APP_PARTY_VIEW);
                        inventory_open_member(&inv, world, APP_ITEMS, view,
                                              sel);
                        fprintf(stderr,
                                "dsun: inventory open (%d items, %s)\n",
                                inv.count, inv.member);
                    }
                } else if (slot >= 0) {
                    party_ui_select(&APP_PARTY_VIEW, slot);
                } else {
                    party_ui_click(&APP_PARTY_VIEW, input.mouse_ui_x,
                                   input.mouse_ui_y);
                }
            }
            goto render;
        }
        /* UI chrome clicks are routed before world clicks in every mode */
        {
            int strip_on = party_strip_active(world, have_vm ? &gui : NULL,
                                              battle);
            int bar_on = strip_on ||
                         (battle && APP_BOUT_PHASE == APP_BOUT_NONE);
            if (input.mouse_clicked && bar_on) {
                int ui_consumed = 0;
                int btn = strip_on
                              ? hud_button_at(input.mouse_ui_x,
                                              input.mouse_ui_y)
                              : HUD_BUTTON_NONE;
                if (btn == HUD_BUTTON_PARTY) {
                    if (world) {
                        inventory_close(&inv);
                        party_ui_open(&APP_PARTY_VIEW, world);
                    }
                    ui_consumed = 1;
                } else if (btn == HUD_BUTTON_INVENTORY) {
                    if (world && APP_ITEMS) {
                        party_ui_close(&APP_PARTY_VIEW);
                        inventory_open(&inv, world, APP_ITEMS, view);
                        fprintf(stderr,
                                "dsun: inventory open (%d items, %s)\n",
                                inv.count, inv.member);
                    }
                    ui_consumed = 1;
                } else if (strip_on &&
                           party_strip_click(world, input.mouse_ui_x,
                                             input.mouse_ui_y))
                    ui_consumed = 1;
                else if (action_bar_click(input.mouse_ui_x,
                                           input.mouse_ui_y))
                    ui_consumed = 1;
                if (APP_ACTION_PICK)
                    app_action_apply(&ctx, world, &battle, &combat_panel,
                                     have_vm ? vm : NULL);
                if (ui_consumed)
                    input.mouse_clicked = 0;
            }
        }
        /* the game view is the world's pointer domain: a click on the window
         * chrome or the HUD margins must not reach the world or the
         * viewport-anchored VM panels at the clamped edge */
        if (input.mouse_clicked &&
            !(input.mouse_ui_x >= VIEW_X &&
              input.mouse_ui_x < VIEW_X + VIEW_W &&
              input.mouse_ui_y >= VIEW_Y &&
              input.mouse_ui_y < VIEW_Y + VIEW_H))
            input.mouse_clicked = 0;
        /* combat owns the frame while it runs: player input drives the
         * current party member; the console shows the combat log */
        if (battle && APP_BOUT_AUTO) {
            if (APP_BOUT_PHASE == APP_BOUT_PAN_IN) {
                if (!APP_CAM_PAN.active) {
                    APP_BOUT_PHASE = APP_BOUT_FIGHT;
                    APP_BOUT_LAST_TURN = APP_NOW_MS - 400;
                    /* begin() already queued the opening round/turn beat */
                    app_events_start(battle, APP_NOW_MS);
                }
            } else if (APP_BOUT_PHASE == APP_BOUT_FIGHT) {
                app_events_pump(battle, APP_NOW_MS);
                if (gpl_combat_active(battle)) {
                    if (!app_events_busy(battle) &&
                        APP_NOW_MS - APP_BOUT_LAST_TURN >= 350) {
                        /* one engine action per timeline, so the fight is
                         * played back beat by beat */
                        gpl_combat_events_clear(battle);
                        gpl_combat_auto_turn(battle);
                        app_events_start(battle, APP_NOW_MS);
                        APP_BOUT_LAST_TURN = APP_NOW_MS;
                    }
                } else if (!app_events_busy(battle)) {
                    APP_BOUT_PHASE = APP_BOUT_RESULT;
                    APP_BOUT_SINCE = APP_NOW_MS;
                }
            } else if (APP_BOUT_PHASE == APP_BOUT_RESULT) {
                if (APP_NOW_MS - APP_BOUT_SINCE >= 1400) {
                    gpl_party_member *mainp = gpl_world_main(world);
                    gpl_object *mainobj =
                        mainp ? gpl_world_find_object(world, mainp->object)
                              : NULL;
                    float tx, ty;
                    ui_combat_close(&ui_ctx, &combat_panel);
                    dsun_context_leave(&ctx);
                    APP_CAMERA_FOCUS = 0;
                    camera_object_target(mainobj, &tx, &ty);
                    camera_pan_start(tx, ty, 1000);
                    APP_BOUT_PHASE = APP_BOUT_PAN_OUT;
                }
            } else if (APP_BOUT_PHASE == APP_BOUT_PAN_OUT) {
                if (!APP_CAM_PAN.active) {
                    int bi;
                    battle = NULL;
                    /* the staged clones leave with the bout; the mage must
                     * not stay on his last combat tile */
                    for (bi = 0; bi < APP_BOUT_NACTORS; bi++) {
                        gpl_object *bo = gpl_world_find_object(
                            world, APP_BOUT_ACTORS[bi]);
                        if (bo)
                            bo->sprite = 0;
                    }
                    fprintf(stderr,
                            "dsun: arena bout cleanup: %d actors removed\n",
                            APP_BOUT_NACTORS);
                    APP_BOUT_NACTORS = 0;
                    gpl_world_party_gather(world);
                    app_fx_reset();
                    APP_BOUT_PHASE = APP_BOUT_NONE;
                    APP_BOUT_AUTO = 0;
                    arena_intro_done = 0;
                    if (vm && gpl_vm_host_suspend_pending(vm))
                        gpl_vm_supply_host(vm, 1);
                }
            }
            print_combat_log(battle, &combat_log_seen);
            if (battle)
                combat_panel_update(&combat_panel, battle);
            app_look_message(&combat_panel);
            goto render;
        }
        if (battle) {
            if (input.mouse_clicked && !app_events_busy(battle) &&
                gpl_combat_is_party_turn(battle) &&
                app_world_click(&ctx, have_vm ? vm : NULL, world, battle,
                                input.mouse_x, input.mouse_y, vm_mx, vm_my))
                input.mouse_clicked = 0;
            combat_input(&ctx, &battle, &ui_ctx, &combat_panel, &input,
                         &combat_log_seen);
            app_look_message(&combat_panel);
            if (!battle) {
                arena_intro_done = 0;
                APP_CAMERA_FOCUS = 0;
                if (vm && gpl_vm_host_suspend_pending(vm))
                    gpl_vm_supply_host(vm, 1);
            }
            goto render;
        }
        /* the context stack owns input routing and world ticking */
        {
            int key = 0, consumed = 0;
            if (input.mouse_clicked && !consumed)
                consumed = dsun_context_click(&ctx, have_vm ? &gui : NULL,
                                              vm_mx, vm_my);
            if (input.mouse_clicked && !consumed &&
                dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION) {
                app_world_click(&ctx, have_vm ? vm : NULL, world, NULL,
                                input.mouse_x, input.mouse_y, vm_mx, vm_my);
                consumed = 1;
            }
            if (!consumed) {
                if (input.buttons & ENGINE_BTN_UP)
                    key = UI_KEY_UP;
                else if (input.buttons & ENGINE_BTN_DOWN)
                    key = UI_KEY_DOWN;
                else if (input.buttons & ENGINE_BTN_RIGHT)
                    key = UI_KEY_YES;
                else if (input.buttons & ENGINE_BTN_LEFT)
                    key = UI_KEY_NO;
                else if (input.buttons & ENGINE_BTN_CONFIRM)
                    key = UI_KEY_ENTER;
                else if (input.buttons & ENGINE_BTN_CANCEL)
                    key = UI_KEY_ESC;
                if (key)
                    consumed = dsun_context_input(&ctx, have_vm ? &gui : NULL,
                                                  key);
            }
            if (!consumed && (input.buttons &
                              (ENGINE_BTN_UP | ENGINE_BTN_DOWN |
                               ENGINE_BTN_LEFT | ENGINE_BTN_RIGHT |
                               ENGINE_BTN_CONFIRM | ENGINE_BTN_CANCEL))) {
                app_queue_cancel("input");
                APP_CMD = APP_CMD_NONE;
            }
            if (!consumed) {
                /* the camera follows the main character; arrows scroll only
                 * while there is nobody to follow */
                gpl_party_member *mainp = world ? gpl_world_main(world) : NULL;
                gpl_object *mainobj =
                    mainp ? gpl_world_find_object(world, mainp->object)
                          : NULL;
                if (mainobj) {
                    /* 8-way movement: any combination of the arrows */
                    int dx = 0, dy = 0;
                    if (input.buttons & ENGINE_BTN_RIGHT)
                        dx++;
                    if (input.buttons & ENGINE_BTN_LEFT)
                        dx--;
                    if (input.buttons & ENGINE_BTN_DOWN)
                        dy++;
                    if (input.buttons & ENGINE_BTN_UP)
                        dy--;
                    if ((dx || dy) &&
                        dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION) {
                        if (gpl_world_move_party(world, mainobj->id, dx, dy)) {
                            if (have_vm)
                                dispatch_area(&ctx, vm, mainobj->x,
                                              mainobj->y);
                            battle = app_arena_battle(
                                game, world, &ctx, scene, arena_intro_done,
                                battle, &gui, &ui_ctx, &combat_panel,
                                &combat_log_seen);
                        } else if (have_vm) {
                            /* bumping into an occupied tile is an attack */
                            int32_t hit = gpl_world_object_at(
                                world, mainobj->x + dx, mainobj->y + dy,
                                mainobj->id);
                            const gpl_trigger *t =
                                hit ? gpl_vm_find_object_trigger(vm, 0x65, hit)
                                    : NULL;
                            if (t)
                                trigger_start(&ctx, t->chunk, t->entry,
                                              "attack");
                        }
                    }
                } else {
                    if (input.buttons & ENGINE_BTN_LEFT)
                        vx = vx > SCROLL_STEP ? vx - SCROLL_STEP : 0;
                    if (input.buttons & ENGINE_BTN_UP)
                        vy = vy > SCROLL_STEP ? vy - SCROLL_STEP : 0;
                    if (input.buttons & ENGINE_BTN_RIGHT)
                        vx += SCROLL_STEP;
                    if (input.buttons & ENGINE_BTN_DOWN)
                        vy += SCROLL_STEP;
                }
                if ((input.buttons & ENGINE_BTN_CONFIRM) &&
                    dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION &&
                    have_vm)
                    dispatch_entity(&ctx, vm, world, mainobj);
            }
        }

        /* run the top context's script; step the context on its result */
        if (have_vm) {
            long script = dsun_context_script(&ctx);
            const dsun_context_frame *top = dsun_context_top_const(&ctx);
            size_t entry = top ? top->entry : 0;
            if (script >= 0 && !script_suspended &&
                (script != active_script || entry != active_entry)) {
                int rc;
                long steps;
                active_script = script;
                active_entry = entry;
                rc = gpl_vm_run(vm, (int32_t)script, entry);
                steps = gpl_vm_steps(vm);
                if (rc == 1) {
                    script_suspended = 1;
                    fprintf(stderr, "dsun: script %ld suspended on input\n",
                            script);
                } else {
                    /* a yielding script leaves complete lines: the box must
                     * not keep a half-written line from the wrap */
                    gpl_ui_flush(&gui);
                    fprintf(stderr,
                            "dsun: script %ld %s after %ld steps, "
                            "%d signals logged\n",
                            script,
                            rc == 0 ? "exited"
                                    : (steps >= 200000 ? "hit the step guard"
                                                       : "failed"),
                            steps, ui_signal_count(&ui_ctx));
                    if (scene && strcmp(scene, "arena") == 0 &&
                        (script == 2 || script == 4))
                        arena_intro_done = 1;
                    active_script = -1;
                    active_entry = 0;
                    dsun_context_leave(&ctx);
                }
            } else if (script_suspended && !gpl_vm_suspended(vm)) {
                /* the answer resumed and finished the run */
                gpl_ui_flush(&gui);
                fprintf(stderr, "dsun: script resumed and finished\n");
                /* a gated script still counts as finished: the arena intro
                 * arms the step-forward encounter here too */
                if (scene && strcmp(scene, "arena") == 0 &&
                    (active_script == 2 || active_script == 4))
                    arena_intro_done = 1;
                script_suspended = 0;
                active_script = -1;
                active_entry = 0;
                dsun_context_leave(&ctx);
            }
            if (gpl_ui_transition_pending(&gui))
                gpl_ui_transition_tick(&gui);
        }
        if (APP_BOUT_PENDING && have_vm && !battle) {
            APP_BOUT_PENDING = 0;
            battle = start_arena_bout(game, world, &ctx);
            if (battle) {
                gpl_ui_clear(&gui);
                ui_combat_open(&ui_ctx, &combat_panel, "ARENA BOUT");
                combat_log_seen = 0;
                print_combat_log(battle, &combat_log_seen);
                combat_panel_update(&combat_panel, battle);
            } else if (gpl_vm_host_suspend_pending(vm)) {
                gpl_vm_supply_host(vm, 0);
            }
        }
        if (new_game && have_vm && !script_suspended &&
            dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION &&
            gui.travel_pending) {
            int32_t destination, tx, ty;
            int travel_rc;
            gpl_ui_take_travel(&gui, &destination, &tx, &ty);
            active_script = -1;
            active_entry = 0;
            battle = NULL;
            scene = NULL;
            scene_x = (int)tx;
            scene_y = (int)ty;
            arena_intro_done = 0;
            combat_log_seen = 0;
            travel_rc = app_region_travel(
                &region_mem, &view, &world, vm, &host, &ctx, &gui, &ui_ctx,
                plat, datadir, &region, &have_region, &pal, campaign_triggers,
                strcmp(backend, "null") == 0 && !replayed, destination, tx, ty);
            if (travel_rc <= 0) {
                fprintf(stderr, "dsun: travel to region %d failed\n",
                        (int)destination);
                return 2;
            }
        }
        {
            /* fixed-step world tick: the backend supplies elapsed ms; a stall
             * is clamped so a slow frame cannot fast-forward the world */
            uint32_t t = plat->ticks_ms(plat);
            uint32_t dt = t - last_tick_ms;
            last_tick_ms = t;
            if (dt > TICK_MS * 4)
                dt = TICK_MS * 4;
            tick_acc += dt;
            while (tick_acc >= TICK_MS) {
                dsun_context_tick(&ctx, world);
                tick_acc -= TICK_MS;
                /* a dialogue opening under a queued walk stops it: the player
                 * usually has to react. Only a *transition* cancels, so a
                 * click issued while the band is already up still walks. */
                {
                    int ui_open = dsun_context_kind_of(&ctx) !=
                                          DSUN_CTX_EXPLORATION ||
                                  app_ui_modal(have_vm ? &gui : NULL);
                    if (APP_QUEUE.active && ui_open && !APP_UI_WAS_OPEN)
                        app_queue_cancel("dialogue");
                    APP_UI_WAS_OPEN = ui_open;
                }
                /* the party is dragged behind the leader on the tick, not
                 * on the input frame: each follower may advance one tile */
                if (world &&
                    dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION) {
                    app_queue_tick(&ctx, have_vm ? vm : NULL, world,
                                   APP_NOW_MS);
                    gpl_world_party_step(world);
                    /* the actors advance on the world's own frame counter
                     * (fn_20290 fn2 on [0x11d6]) at the same 60 Hz the
                     * scene draw uses (region_view_animate); one tick per
                     * counter frame, so the render half is a no-op */
                    gpl_world_tick_anim(world, view, APP_NOW_MS);
                    battle = app_arena_battle(
                        game, world, &ctx, scene, arena_intro_done, battle,
                        &gui, &ui_ctx, &combat_panel, &combat_log_seen);
                    app_party_debug(world);
                }
                /* wait (0x62): the script's tick countdown runs at the
                 * engine's fixed world rate, like the original's pass
                 * scheduler; completion resumes the script. */
                if (have_vm && gpl_vm_wait_pending(vm))
                    gpl_vm_tick_wait(vm);
                if (new_game && have_vm && !battle && !script_suspended &&
                    dsun_context_depth(&ctx) == 1 &&
                    dsun_context_kind_of(&ctx) == DSUN_CTX_EXPLORATION) {
                    if (++idle_wait >= 10) {
                        idle_wait = 0;
                        dispatch_idle_ready(&ctx, vm, world);
                    }
                }
            }
        }
        render:
        /* camera: eased pixel pans, otherwise follow the actor */
        if (world) {
            gpl_object *focus = APP_CAMERA_FOCUS
                                    ? gpl_world_find_object(world, APP_CAMERA_FOCUS)
                                    : NULL;
            /* player-controlled combat: center on the character whose turn
             * it is (the original centers the view on the active icon) */
            if (!focus && battle && !APP_BOUT_AUTO &&
                gpl_combat_active(battle)) {
                combatant *cur = gpl_combat_current(battle);
                if (cur)
                    focus = gpl_world_find_object(world, cur->object);
            }
            gpl_party_member *mainp = gpl_world_main(world);
            gpl_object *mainobj =
                mainp ? gpl_world_find_object(world, mainp->object) : NULL;
            gpl_object *follow = focus ? focus : mainobj;
            float tx, ty;
            camera_object_target(follow, &tx, &ty);
            if (!APP_CAM_READY) {
                APP_CAM_X = tx;
                APP_CAM_Y = ty;
                APP_CAM_READY = 1;
            } else if (!camera_pan_update(APP_NOW_MS) &&
                       APP_BOUT_PHASE != APP_BOUT_PAN_OUT) {
                APP_CAM_X = tx;
                APP_CAM_Y = ty;
            }
            vx = (int)(APP_CAM_X / TILE);
            vy = (int)(APP_CAM_Y / TILE);
        }
        if (vx > MAP_W - FRAME_W / TILE)
            vx = MAP_W - FRAME_W / TILE;
        if (vy > MAP_H - FRAME_H / TILE)
            vy = MAP_H - FRAME_H / TILE;
        if (vx < 0)
            vx = 0;
        if (vy < 0)
            vy = 0;

        /* advance the SCMD stand/walk/attack frames before drawing */
        if (have_region && view && world)
            region_view_animate(view, world, APP_NOW_MS);
        if (have_region) {
            int ox = (int)APP_CAM_X - vx * TILE;
            int oy = (int)APP_CAM_Y - vy * TILE;
            if (ox || oy) {
                int px, py;
                int pw = FRAME_W + TILE, ph = FRAME_H + TILE;
                memset(pan_frame, 0, (size_t)pw * ph);
                region_view_render_scene(view, world, pan_frame, pw, ph, vx,
                                         vy);
                app_fx_render_world(pan_frame, pw, ph, vx, vy, APP_NOW_MS);
                for (py = 0; py < FRAME_H; py++)
                    memcpy(frame + py * FRAME_W,
                           pan_frame + (py + oy) * pw + ox, FRAME_W);
            } else {
                region_view_render_scene(view, world, frame, FRAME_W, FRAME_H,
                                         vx, vy);
                app_fx_render_world(frame, FRAME_W, FRAME_H, vx, vy,
                                    APP_NOW_MS);
            }
        } else
            frame_pattern(frame, FRAME_W);
        /* hit and cast effects have already drawn into the frame with the
         * region; the floating damage labels are screen-space text */
        app_fx_render_numbers(&ui_ctx, APP_NOW_MS);
        /* the speaker's portrait: a script's `showpic <id>` names GPLDATA
         * PORT <id> — 32x32, stored top-down. Decode it once per id and hand
         * it to the picture panel, which draws it inside the frame. */
        if (have_vm && view && gui.picture.open) {
            static res_bitmap portrait;
            static int portrait_id = -1;
            if (gui.picture.id != portrait_id) {
                portrait_id = gui.picture.id;
                gui.picture.art =
                    res_portrait_load(view->gpl, gui.picture.id, &portrait) == 0
                        ? &portrait
                        : NULL;
            }
        }
        if (have_vm && !APP_SHELL_READY) /* panels overlay the region */
            ui_render(&ui_ctx);
        {
            static int strip_last = -1;
            int bar_on;
            int strip_on = view && party_strip_active(
                                        world, have_vm ? &gui : NULL,
                                        battle);
            if (getenv("DSUN_UI_DEBUG") && strip_on != strip_last) {
                fprintf(stderr, "dsun: party strip %s (ctx=%s depth=%d)\n",
                        strip_on ? "on" : "off",
                        dsun_context_name(dsun_context_kind_of(&ctx)),
                        dsun_context_depth(&ctx));
                strip_last = strip_on;
            }
            /* the action bar stays up in a fight even though the strip is
             * hidden behind the combat card */
            bar_on = strip_on || (battle && APP_BOUT_PHASE == APP_BOUT_NONE);
            if (bar_on)
                action_bar_sync(view, world, battle);
            hud_fill(&APP_HUD, strip_on, bar_on, input.mouse_ui_x,
                     input.mouse_ui_y);
            app_cursor_pick(&input, view, world, battle,
                            have_vm ? vm : NULL);
            if (!APP_SHELL_READY)
                app_cursor_draw(&ui_ctx);
        }
        {
            debug_view dv;
            memset(&dv, 0, sizeof(dv));
            dv.scene = scene;
            dv.view = view;
            dv.world = world;
            dv.vm = have_vm ? vm : NULL;
            dv.gui = have_vm ? &gui : NULL;
            dv.ui_ctx = &ui_ctx;
            dv.ctx = &ctx;
            dv.battle = battle;
            dv.active_script = active_script;
            dv.active_entry = active_entry;
            dv.script_suspended = script_suspended;
            dv.entry_x = scene_x;
            dv.entry_y = scene_y;
            dv.vx = vx;
            dv.vy = vy;
            dv.frame = frame_no;
            debug_fill(&dbg, &dv);
            dbg.open = debug_open;
            frame_no++;
        }
        {
            const ui_cmd_list *shell = NULL;
            {
                const engine_palette *shell_pal =
                    APP_CYCLE_READY ? &APP_CYCLE_PAL : &pal;
                int gs = plat->video_game_scale
                             ? plat->video_game_scale(plat)
                             : 0;
                int z = gs > 0 ? dsun_shell_fit_zoom(APP_UI_ZOOM, gs)
                               : shell_ui.ui_zoom;
                if (gs > 0 && z != APP_UI_ZOOM_EFF) {
                    APP_UI_ZOOM_EFF = z;
                    fprintf(stderr, "dsun: ui zoom %d (game scale %d)\n", z,
                            gs);
                }
                dsun_shell_set_zoom(&shell_ui, z);
                ui_ctx.ui_zoom = z;
                dsun_shell_begin();
                if (debug_open)
                    debug_console_build(&dbg, shell_ui.ui_zoom);
                else if (inv.open) {
                    /* overlay page: the world, the side chrome and the HUD
                     * bands stay visible around the window */
                    int k, hover = party_slot_at(input.mouse_ui_x,
                                                 input.mouse_ui_y);
                    vmui_chrome_build(&shell_ui, shell_pal,
                                      APP_SHELL_BG_OK ? &APP_SHELL_BG : NULL);
                    hud_fill(&APP_HUD, 1, 0, input.mouse_ui_x,
                             input.mouse_ui_y);
                    for (k = 0; k < APP_HUD.nparty; k++) {
                        APP_HUD.party[k].hover = k == hover;
                        APP_HUD.party[k].selected = k == inv.member_index;
                    }
                    hud_build(&APP_HUD, shell_pal, &shell_ui,
                              input.mouse_ui_x, input.mouse_ui_y);
                    inventory_build(&inv, shell_pal, input.mouse_ui_x,
                                    input.mouse_ui_y, shell_ui.ui_zoom);
                }
                else if (APP_PARTY_VIEW.open) {
                    /* overlay page: the world stays visible, the side chrome
                     * and the HUD bands stay around the window */
                    int k, hover = party_slot_at(input.mouse_ui_x,
                                                 input.mouse_ui_y);
                    vmui_chrome_build(&shell_ui, shell_pal,
                                      APP_SHELL_BG_OK ? &APP_SHELL_BG : NULL);
                    hud_fill(&APP_HUD, 1, 0, input.mouse_ui_x,
                             input.mouse_ui_y);
                    for (k = 0; k < APP_HUD.nparty; k++) {
                        APP_HUD.party[k].hover = k == hover;
                        APP_HUD.party[k].selected =
                            k == APP_PARTY_VIEW.selected;
                    }
                    hud_build(&APP_HUD, shell_pal, &shell_ui,
                              input.mouse_ui_x, input.mouse_ui_y);
                    party_ui_refresh(&APP_PARTY_VIEW, world);
                    party_ui_build(&APP_PARTY_VIEW, shell_pal,
                                   input.mouse_ui_x, input.mouse_ui_y,
                                   shell_ui.ui_zoom);
                } else {
                    vmui_build(&shell_ui, shell_pal,
                               APP_SHELL_BG_OK ? &APP_SHELL_BG : NULL);
                    hud_build(&APP_HUD, shell_pal, &shell_ui,
                              input.mouse_ui_x, input.mouse_ui_y);
                    /* the pointer is a window-space layer above both */
                    vmui_cursor_build(&shell_ui, APP_CURSOR_BASE,
                                      APP_CURSOR_BAD, input.mouse_ui_x,
                                      input.mouse_ui_y);
                }
                shell = dsun_shell_end(shell_pal);
            }
            /* the world goes into the canvas at the DOS 4:3 aspect; the
             * shell is either a native layer (GPU) or a software replay */
            app_compose_world(frame);
            if (plat->video_present_ex) {
                engine_ui_layer layer;
                int have_layer =
                    shell && shell_ui.font &&
                    shell_ui.scale_n == shell_ui.scale_d;
                memset(&layer, 0, sizeof(layer));
                if (have_layer) {
                    layer.cmds = shell;
                    layer.body_font = shell_ui.font;
                    layer.title_font = shell_ui.title_font;
                    layer.text_scale_n = shell_ui.scale_n;
                    layer.text_scale_d = shell_ui.scale_d;
                    layer.canvas_w = UI_W * shell_ui.ui_zoom;
                    layer.canvas_h = UI_H * shell_ui.ui_zoom;
                    layer.zoom = shell_ui.ui_zoom;
                    layer.line_height = shell_ui.lh;
                    layer.text_shade = shell_ui.text_shade;
                    layer.text_outline = shell_ui.text_outline;
                }
                plat->video_present_ex(plat, APP_SHELL_FRAME, UI_W,
                                       have_layer ? &layer : NULL);
            } else if (plat->video_present_wide) {
                if (shell)
                    ui_cmd_render(shell, &shell_ui);
                plat->video_present_wide(plat, APP_SHELL_FRAME, UI_W, UI_W,
                                         UI_H);
            } else {
                plat->video_present(plat, frame, FRAME_W);
            }
        }
        frames_done++;
        if (frames_limit && frames_done >= frames_limit)
            break;

        /* frame pacing (no sleep hook yet; platforms with real ticks spin) */
        do {
            now = plat->ticks_ms(plat);
        } while (now != last_ticks && now - last_ticks < 16);
        last_ticks = now;
    }

    write_transcript(transcript_path, &ui_ctx, have_vm, &dbg);
    plat->shutdown(plat);
    if (have_vm)
        fprintf(stderr, "dsun: field reads: %ld\n", field_reads);
    printf("game arena highwater: %zu bytes\n", engine_arena_highwater(game));
    engine_arena_destroy(scratch);
    engine_arena_destroy(region_mem);
    engine_arena_destroy(game);
    return 0;
}
