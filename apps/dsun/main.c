/* main.c — DarkSun app entry. M3: region viewport with arrow-key scrolling.
 *
 * Usage: dsun [-p null|sdl3] [-d DATADIR] [-r REGION_HEX] [-P PAL_ID]
 *             [--scene NAME] [--debug] [--fight] [-x CHUNK[,ENTRY]]
 *             [--ppm OUT] [--replay FILE] [--transcript FILE]
 * Defaults: -p sdl3, DATADIR=~/Games/DOS/DarkSun/SL/data, region 2, CPAL 300.
 *
 * F1 or the backquote key toggles the SDL3 debug console; --debug opens it
 * at startup and --debug --transcript writes its snapshot as DEBUG lines.
 *
 * With -x the app enters a dialogue context and runs that GPL chunk (entry
 * defaults to 1, the usual body offset); text/menu/input panels come from the
 * gpl_ui bridge, requests reach the world arms and their screens, and the
 * context is stepped on the script's result. */
#include "context.h"
#include "engine/combat.h"
#include "engine/debug.h"
#include "engine/engine.h"
#include "engine/field.h"
#include "engine/fieldmap.h"
#include "engine/fonts.h"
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_ARENA_BYTES (256u * 1024u * 1024u)
#define SCRATCH_ARENA_BYTES (8u * 1024u * 1024u)
#define FRAME_W 320
#define FRAME_H 200
#define SCROLL_STEP 2 /* tiles per key press */
#define TICK_MS 100   /* fixed world step: 10 ticks per second */

/* Scripted scenes: the region and the party's entry tile. "arena" is the
 * Shattered Lands opening (RGN2A), entered through its south door at
 * (31,21); the tile in front of that door is open on the GMAP. */
static const struct {
    const char *name;
    int region;
    int entry_x, entry_y;
} SCENES[] = {
    {"arena", 0x2A, 31, 20},
};

/* Request screens: the app's request callback shows the routed screen and
 * then runs the native arm. The bridge is a single instance per process. */
static gpl_ui *APP_UI;
static gpl_world *APP_WORLD;
static gpl_font APP_BODY;  /* Bitty: body text */
static gpl_font APP_TITLE; /* Anvil: headings and large labels */
static uiart APP_ART;      /* RESOURCE.GFF BMP/ICON art */
static ui_chrome APP_CHROME; /* recorded dialogue chrome, when resolved */

/* The dialogue band, as the game lays it out: the portrait box at the left of
 * the top band and the text box beside it (WIND 3007 -> EBOX 4500 -> BMP
 * 4002, portrait frame BMP 12000). */
#define BAND_X 4
#define BAND_Y 4
#define PORTRAIT_W 48
#define PORTRAIT_H 47
#define BAND_GAP 3
#define BAND_TEXT_X (BAND_X + PORTRAIT_W + BAND_GAP)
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

/* Numeric fields. Party-bound objects read the decoded type-2 field map off
 * their 58-byte combat record (wiki/exe/gpl-field-resolver.md); everything
 * else keeps the RDFF candidate resolver. */
static long app_field(void *ud, unsigned object, const uint8_t *fields,
                      int depth, long pc)
{
    gpl_party_member *m;
    field_reads++;
    m = depth == 1 ? gpl_world_party_for_object(APP_WORLD, object)
                    : NULL;
    if (m)
        return dsun_field_read(m->combat, GPL_COMBAT_RECORD_LEN,
                               DSUN_FIELD_TYPE_COMBAT, fields[0]);
    return dsun_field_resolve(ud, object, fields, depth, pc);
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

/* Start a triggered script in a dialogue context; the main loop runs it. */
static void trigger_start(dsun_context_stack *ctx, long chunk, size_t entry,
                          const char *what)
{
    if (dsun_context_enter(ctx, DSUN_CTX_DIALOGUE, chunk, entry) == 0)
        fprintf(stderr, "dsun: context stack full, %s dropped\n", what);
    else
        fprintf(stderr, "dsun: %s -> chunk %ld entry %zu\n", what, chunk,
                entry);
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
 * way, so dispatch it once after the MAS triggers are armed. */
static void dispatch_idle(dsun_context_stack *ctx, gpl_vm *vm)
{
    int i, n;
    if (!ctx || !vm)
        return;
    n = gpl_vm_trigger_count(vm);
    for (i = 0; i < n; i++) {
        const gpl_trigger *t = gpl_vm_trigger_at(vm, i);
        if (t && t->kind == 0x6F)
            trigger_start(ctx, t->chunk, t->entry, "idle trigger");
    }
}

/* --- arena fight ------------------------------------------------------- */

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

static void combat_log_to_console(gpl_ui *g, gpl_combat *c, int *seen)
{
    int i, n;
    if (!g || !c || !seen)
        return;
    n = gpl_combat_log_count(c);
    for (i = *seen; i < n; i++) {
        gpl_ui_write(g, gpl_combat_log_line(c, i));
        gpl_ui_newline(g);
    }
    *seen = n;
    if (g->console) {
        int rows = ui_console_visible_rows(g->console);
        g->console->page =
            g->console->nlines > rows ? g->console->nlines - rows : 0;
    }
}

static void combat_panel_update(ui_combat *p, gpl_combat *c)
{
    char l1[80], l2[80], l3[80];
    combatant *a;
    if (!p || !c)
        return;
    if (!gpl_combat_active(c)) {
        snprintf(l1, sizeof(l1), "%s",
                 gpl_combat_result_of(c) == COMBAT_VICTORY ? "VICTORY"
                                                           : "DEFEAT");
        snprintf(l2, sizeof(l2), "%d rounds", gpl_combat_round(c));
        snprintf(l3, sizeof(l3), "Press Enter to continue");
        ui_combat_set(p, l1, l2, l3);
        return;
    }
    a = gpl_combat_current(c);
    if (!a) {
        ui_combat_set(p, "COMBAT", "", "");
        return;
    }
    snprintf(l1, sizeof(l1), "Round %d - %s (%s)", gpl_combat_round(c),
             a->name, a->side ? "FOE" : "PARTY");
    snprintf(l2, sizeof(l2), "HP %d/%d  AC %d", a->hp, a->max_hp, a->ac);
    snprintf(l3, sizeof(l3), "Arrows move | Enter attack | Esc end turn");
    ui_combat_set(p, l1, l2, l3);
}

static void combat_input(dsun_context_stack *ctx, gpl_combat **battlep,
                         ui *u, ui_combat *panel, gpl_ui *gui,
                         const engine_input *in, int *seen)
{
    gpl_combat *c = battlep ? *battlep : NULL;
    int dx = 0, dy = 0;
    if (!c || !panel || !panel->open || !in)
        return;
    if (!gpl_combat_active(c)) {
        combat_log_to_console(gui, c, seen);
        combat_panel_update(panel, c);
        if (in->buttons & (ENGINE_BTN_CONFIRM | ENGINE_BTN_CANCEL)) {
            ui_combat_close(u, panel);
            dsun_context_leave(ctx);
            *battlep = NULL;
        }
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
    if ((dx || dy) && gpl_combat_is_party_turn(c))
        gpl_combat_move_step(c, dx, dy);
    if ((in->buttons & ENGINE_BTN_CONFIRM) && gpl_combat_is_party_turn(c)) {
        if (!gpl_combat_attack_nearest(c)) {
            gpl_ui_write(gui, "No adjacent enemy.");
            gpl_ui_newline(gui);
        }
    }
    if ((in->buttons & ENGINE_BTN_CANCEL) && gpl_combat_is_party_turn(c)) {
        gpl_combat_end_turn(c);
        gpl_combat_run_enemies(c);
    }
    combat_log_to_console(gui, c, seen);
    combat_panel_update(panel, c);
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
    for (i = 0; i < world->nparty; i++) {
        gpl_object *o = gpl_world_find_object(world, world->party[i].object);
        if (!o)
            o = gpl_world_add_object(world, world->party[i].object, px, py, 0);
        if (!o)
            continue;
        if (!world->party[i].main && o != mainobj) {
            static const int dx[] = {-1, 1, 0, 0, -1, 1};
            static const int dy[] = {0, 0, -1, -1, -1, -1};
            int k;
            for (k = 0; k < 6; k++) {
                int nx = px + dx[k], ny = py + dy[k];
                if (gpl_world_walkable(world, nx, ny) &&
                    gpl_world_object_at(world, nx, ny, o->id) == 0) {
                    o->x = nx;
                    o->y = ny;
                    break;
                }
            }
        }
        party[nparty++] = o->id;
    }
    for (i = 0; i < 2; i++) {
        int32_t id = -30001 - i;
        int ex = px + (i ? 2 : -2);
        int ey = py > 8 ? py - 4 : py + 4;
        gpl_object *o;
        if (!gpl_world_walkable(world, ex, ey)) {
            ex = px;
            ey = py > 6 ? py - 2 : py + 2;
        }
        o = gpl_world_find_object(world, id);
        if (!o)
            o = gpl_world_add_object(world, id, ex, ey, 0);
        if (!o)
            continue;
        o->x = ex;
        o->y = ey;
        o->sprite = i == 0 ? 2039 : 1269;
        foes[nfoes++] = o->id;
    }
    if (nparty == 0 || nfoes == 0)
        return NULL;
    c = gpl_combat_create(game, world);
    if (!c || gpl_combat_begin(c, party, nparty, foes, nfoes) != 1)
        return NULL;
    dsun_context_enter(ctx, DSUN_CTX_COMBAT, -1, 0);
    fprintf(stderr, "dsun: combat: %d party vs %d foes at (%d,%d)\n",
            nparty, nfoes, px, py);
    return c;
}

extern engine_platform *engine_platform_null(void);
#ifdef WITH_SDL3
extern engine_platform *engine_platform_sdl3(void);
#endif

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
           gpl_ui_yn_pending(v->gui), gpl_ui_wait_pending(v->gui),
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
    engine_arena *game, *scratch;
    dsun_region_view *view = NULL;
    gpl_world *world = NULL;
    dsun_context_stack ctx;
    gpl_host host;
    gpl_vm *vm = NULL;
    gpl_ui gui;
    ui ui_ctx;
    dsun_fields field_ctx;
    int have_vm = 0;
    long active_script = -1;
    size_t active_entry = 0;
    int script_suspended = 0;
    int script_chunk = -1, script_entry = 1;
    int fight = 0, arena_intro_done = 0, combat_log_seen = 0;
    gpl_combat *battle = NULL;
    ui_combat combat_panel;
    engine_debug dbg;
    int debug_open = 0;
    unsigned frame_no = 0;
    engine_palette pal;
    uint8_t *frame;
    char datadir[512];
    const char *backend = "sdl3";
    const char *datadir_in = "~/Games/DOS/DarkSun/SL/data";
    const char *scene = NULL;
    const char *transcript_path = NULL;
    int scene_x = -1, scene_y = -1;
    int region = 2, pal_id = 300, i, have_region = 0;
    int vx = 0, vy = 0;
    uint32_t last_ticks = 0, now, last_tick_ms = 0, tick_acc = 0;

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
        }
        else if (strcmp(argv[i], "--ppm") == 0 && i + 1 < argc)
            setenv("ENGINE_NULL_OUT", argv[++i], 1);
        else if (strcmp(argv[i], "--replay") == 0 && i + 1 < argc)
            setenv("ENGINE_NULL_INPUT", argv[++i], 1);
        else if (strcmp(argv[i], "--transcript") == 0 && i + 1 < argc)
            transcript_path = argv[++i];
        else if (strcmp(argv[i], "--fight") == 0)
            fight = 1;
        else if (strcmp(argv[i], "--debug") == 0)
            debug_open = 1;
        else if (strcmp(argv[i], "-x") == 0 && i + 1 < argc) {
            char *spec = argv[++i];
            char *comma = strchr(spec, ',');
            script_chunk = (int)strtol(spec, NULL, 0);
            if (comma)
                script_entry = (int)strtol(comma + 1, NULL, 0);
        }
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
#endif
    if (!plat) {
        fprintf(stderr, "unknown platform '%s'\n", backend);
        return 2;
    }

    game = engine_arena_create(GAME_ARENA_BYTES);
    scratch = engine_arena_create(SCRATCH_ARENA_BYTES);
    if (!game || !scratch) {
        fprintf(stderr, "arena creation failed\n");
        return 2;
    }

    /* region */
    {
        char rgnp[512], resp[512], gplp[512], objp[512];
        view = (dsun_region_view *)engine_arena_alloc(game, sizeof(*view), 8);
        snprintf(rgnp, sizeof(rgnp), "%s/RGN%02X.GFF", datadir,
                 (unsigned)region);
        snprintf(resp, sizeof(resp), "%s/RESOURCE.GFF", datadir);
        snprintf(gplp, sizeof(gplp), "%s/GPLDATA.GFF", datadir);
        snprintf(objp, sizeof(objp), "%s/SEGOBJEX.GFF", datadir);
        if (!view || region_view_init(view, game, rgnp, resp, gplp, objp) != 0) {
            fprintf(stderr, "region load failed; showing test pattern\n");
            view = NULL;
        }
    }

    /* world: region -> gpl_world (GMAP grid, ETAB objects, party) */
    if (view) {
        int nobjects;
        world = gpl_world_create(game, MAP_W, MAP_H); /* 128x98 map */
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

    /* active party from the save (DARKRUN.GFF); the shipped pre-save file is
     * a placeholder with no SAVE/5 block, so fall back to a fixed party */
    if (world) {
        char savep[512];
        gff_file *save;
        int nparty = 0;
        snprintf(savep, sizeof(savep), "%s/DARKRUN.GFF", datadir);
        save = gff_open(game, savep);
        if (save && gff_index_chunks(save) >= 0) {
            nparty = ds1_party_load(save, world);
            if (nparty < 0)
                nparty = 0;
        }
        if (nparty == 0) {
            nparty = ds1_party_fixture(world);
            fprintf(stderr, "dsun: no saved party; fixture: %d members\n",
                    nparty);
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

    if (plat->video_init(plat, FRAME_W, FRAME_H, have_region ? &pal : NULL) != 0) {
        fprintf(stderr, "video init failed\n");
        return 2;
    }
    if (have_region)
        plat->palette_upload(plat, &pal);
    plat->debug = &dbg; /* app-filled snapshot; SDL3 draws it when open */

    frame = (uint8_t *)engine_arena_alloc(scratch, (size_t)FRAME_W * FRAME_H, 16);
    if (!frame)
        return 2;
    memset(frame, 0, (size_t)FRAME_W * FRAME_H);

    /* UI + VM: the bridge owns the VM callbacks, the app drives the panels */
    ui_init(&ui_ctx, frame, FRAME_W, FRAME_H, FRAME_W);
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
    /* the interface typefaces: Bitty for body text (small letterforms in an
     * 8x8 cell, about the density of the original dialogue text), Anvil for
     * headings and large labels. Both are baked into the engine; the 3x5
     * placeholder stays as the fallback if binding ever fails. */
    if (gpl_font_bind(&APP_BODY, dsun_font_bitty, dsun_font_bitty_len) == 0) {
        ui_set_font(&ui_ctx, &APP_BODY);
        /* the game's dialogue text is drawn with a dark outline under the ink */
        ui_set_text_outline(&ui_ctx, have_region ? 17 : 0, 8);
        if (gpl_font_bind(&APP_TITLE, dsun_font_anvil,
                          dsun_font_anvil_len) == 0)
            ui_set_title_font(&ui_ctx, &APP_TITLE);
        fprintf(stderr, "dsun: fonts: body %d px, heading %d px\n",
                APP_BODY.height, APP_TITLE.height);
    }
    /* the recorded dialogue chrome: window -> text box -> art */
    if (view && uiart_load(&APP_ART, game, view->res) > 0) {
        uiwidget wind, ebox;
        memset(&APP_CHROME, 0, sizeof(APP_CHROME));
        if (uiwidget_wind(view->res, 3007, &wind) == 0 && wind.box &&
            uiwidget_ebox(view->res, wind.box, &ebox) == 0 && ebox.art) {
            const uiart_sprite *s = uiart_get(&APP_ART, UIART_BMP, ebox.art);
            if (s)
                APP_CHROME.box = &s->bm;
        }
        {
            const uiart_sprite *p = uiart_get(&APP_ART, UIART_BMP, 12000);
            if (p)
                APP_CHROME.portrait = &p->bm;
        }
        APP_CHROME.text_x = 3;
        APP_CHROME.text_y = 2;
        ui_set_chrome(&ui_ctx, &APP_CHROME);
        fprintf(stderr, "dsun: chrome: box %dx%d, portrait %dx%d\n",
                APP_CHROME.box ? APP_CHROME.box->w : 0,
                APP_CHROME.box ? APP_CHROME.box->h : 0,
                APP_CHROME.portrait ? APP_CHROME.portrait->w : 0,
                APP_CHROME.portrait ? APP_CHROME.portrait->h : 0);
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
        if (vm) {
            int ntrig;
            gpl_vm_set_host(vm, &host);
            /* a runaway script must not hang the frame loop */
            gpl_vm_set_step_limit(vm, 200000);
            field_ctx.obj = view->obj;
            gpl_vm_set_fields(vm, &field_ctx, app_field);
            gpl_vm_set_strfields(vm, &field_ctx, app_strfield);
            ntrig = region_view_triggers(view, vm);
            fprintf(stderr, "dsun: triggers: %d\n",
                    ntrig < 0 ? 0 : ntrig);
            /* the game's dialogue band: the text box beside the portrait, in
             * the top band. No title: engine events go to the debug console's
             * signal log, so this box carries the game's text only. */
            if (APP_CHROME.box)
                ui_push(&ui_ctx, UI_PANEL_CONSOLE, BAND_TEXT_X, BAND_Y,
                        APP_CHROME.box->w, APP_CHROME.box->h, NULL);
            else
                ui_push(&ui_ctx, UI_PANEL_CONSOLE, 0, FRAME_H - FRAME_H / 3,
                        FRAME_W, FRAME_H / 3, NULL);
            gpl_ui_attach(&gui, &ui_ctx, vm);
            APP_UI = &gui; /* request/service logging is live from here */
            have_vm = 1;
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
            print_combat_log(battle, &combat_log_seen);
            fprintf(stderr, "dsun: combat result: %s after %d rounds\n",
                    gpl_combat_result_of(battle) == COMBAT_VICTORY
                        ? "victory" : "defeat",
                    gpl_combat_round(battle));
            dsun_context_leave(&ctx);
            battle = NULL;
        }
    }

    while (1) {
        engine_input input;
        plat->input_poll(plat, &input);
        if (input.buttons & ENGINE_BTN_QUIT)
            break;
        if ((input.buttons & ENGINE_BTN_DEBUG) &&
            !(input.buttons_prev & ENGINE_BTN_DEBUG))
            debug_open = !debug_open;
        /* combat owns the frame while it runs: player input drives the
         * current party member; the console shows the combat log */
        if (battle) {
            combat_input(&ctx, &battle, &ui_ctx, &combat_panel, &gui, &input,
                         &combat_log_seen);
            if (!battle)
                arena_intro_done = 0;
            goto render;
        }
        /* the context stack owns input routing and world ticking */
        {
            int key = 0, consumed = 0;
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
                consumed = dsun_context_input(&ctx, have_vm ? &gui : NULL, key);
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
                        if (gpl_world_move_step(world, mainobj->id, dx, dy)) {
                            if (have_vm)
                                dispatch_area(&ctx, vm, mainobj->x,
                                              mainobj->y);
                            /* stepping into the arena after the opening
                             * starts the encounter */
                            if (scene && strcmp(scene, "arena") == 0 &&
                                arena_intro_done && !battle &&
                                mainobj->y <= 12) {
                                battle =
                                    start_arena_combat(game, world, &ctx);
                                combat_log_seen = 0;
                                if (battle) {
                                    gpl_ui_clear(&gui);
                                    ui_combat_open(&ui_ctx, &combat_panel,
                                                   "COMBAT");
                                    gpl_ui_write(&gui, "--- COMBAT ---");
                                    gpl_ui_newline(&gui);
                                    combat_log_to_console(&gui, battle,
                                                          &combat_log_seen);
                                    combat_panel_update(&combat_panel,
                                                        battle);
                                }
                            }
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
                fprintf(stderr, "dsun: script resumed and finished\n");
                script_suspended = 0;
                active_script = -1;
                active_entry = 0;
                dsun_context_leave(&ctx);
            }
            if (gpl_ui_wait_pending(&gui))
                gpl_ui_wait_tick(&gui);
            if (gpl_ui_transition_pending(&gui))
                gpl_ui_transition_tick(&gui);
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
            }
        }
    render:
        /* camera follow: centre the view on the main character */
        if (world) {
            gpl_party_member *mainp = gpl_world_main(world);
            gpl_object *mainobj =
                mainp ? gpl_world_find_object(world, mainp->object) : NULL;
            if (mainobj) {
                vx = mainobj->x - (FRAME_W / TILE) / 2;
                vy = mainobj->y - (FRAME_H / TILE) / 2;
            }
        }
        if (vx > MAP_W - FRAME_W / TILE)
            vx = MAP_W - FRAME_W / TILE;
        if (vy > MAP_H - FRAME_H / TILE)
            vy = MAP_H - FRAME_H / TILE;
        if (vx < 0)
            vx = 0;
        if (vy < 0)
            vy = 0;

        if (have_region) {
            region_view_render(view, frame, FRAME_W, FRAME_H, vx, vy);
            if (world) /* actors and NPCs over the region */
                region_view_render_objects(view, world, frame, FRAME_W,
                                           FRAME_H, vx, vy);
        } else
            frame_pattern(frame, FRAME_W);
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
        if (have_vm) /* panels overlay the region */
            ui_render(&ui_ctx);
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
        plat->video_present(plat, frame, FRAME_W);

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
    engine_arena_destroy(game);
    return 0;
}
