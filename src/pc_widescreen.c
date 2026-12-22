/* Porsche Challenge: widescreen view (pc.enhancement.widescreen).
 *
 * Widescreen is mod-owned in PSXRecomp: the package's "aspect" option ("4_3", "16_9" or "fit") selects the display
 * aspect at activation, and the framework's native-wide renderer shows the extra width. Fit to window starts at 16:9
 * and follows the window from 4:3 up to 21:9. PC_WIDESCREEN ("16:9", "21:9", "4:3" or "fit") overrides the option
 * for a test run; any aspect is capped at 21:9. 4:3 keeps the original view.
 * Races are wide; menus, loading screens and movies stay 4:3: game.toml [widescreen] gameplay_state_addr is the
 * loaded-overlay word 0x8005E988 (1 MENU.BIN, 2 GAME.BIN; scratchpad "overlays check", local).
 * Two-player races (u8 0x800D4977 = 2) are wide too when the 8 MB RAM mode is on (the default, Full car detail),
 * with the split line drawn across the margins (below); without it they stay 4:3. Two-player stays at 30 fps.
 * O 2026-12-17 (present_shot, Stuttgart two-player save, 16:9, driving): both views wide, rows 119-120 black at the
 * left margin, centre and right margin in every shot.
 *
 * Sky. The race sky (0x800359E0) is a flat colour-gradient quad, 512 x 100, drawn from prebuilt packets at
 * 0x800B277C + view * 0x24 + buffer * 0x48 (AddPrim at 0x80035BE0 for one player, 0x80035C6C for two), then the hills and far scenery go
 * through the GTE (0x80035940 -> 0x8003526C) and widen by themselves. The gradient only covered the 4:3 width (x 0 and
 * 512; y follows the camera roll, rewritten every frame), so the revealed top corners stayed black. Right before the
 * quad is queued, its top and bottom edges are extended along their own slope by the revealed margin. The packet
 * itself is changed (only GPU output, never read back by the game), so Smooth Motion's in-between frames, which
 * replay the frame's packets, get the wide sky too; a host-side background tag would reach only the real frames.
 * If the game has not rewritten the quad since the last widening, the stored original is used, so it never grows.
 *
 * Hill line. The quad's bottom follows the hills: the hills routine (0x8003526C, when its sixth argument is set)
 * takes the hill quad crossing x = 0 and the one crossing x = 512 (the topmost when several do), interpolates the
 * hill-top height y there, and writes the sky's top corners at min(y - 100, 0) and its bottom corners at y + 50
 * (0x800358D8..0x80035908, both offset by the sky's y origin). A straight extension of that edge can cut above a
 * dipping hill in the revealed band and leave a gap under the sky. So at the routine's exit (0x8003590C) the same
 * search runs at x = -m and x = 512 + m over the same hill packets, and the widened corners use the hill height
 * found there. Where no hill quad reaches that far, the straight extension stays.
 *
 * Sky flicker. The routine skips hills out of view and leaves their old packets in place, one set per display buffer.
 * The search at the wide edges read those too, found two different heights, and the whole gradient moved up and down by
 * 3 to 7 rows from one drawn frame to the next (USA and Stuttgart, recording 2026-12-19 19-23: sky colours changing by
 * about 10 levels in a 4-frame cycle). Only hill packets linked into this frame's ordering table count now. A corner
 * moved by the search also gets the colour the game's own gradient has at its place, so the colours of the 4:3 part
 * stay the game's; its original colours are kept in the 8 MB RAM, next to the packet's copy. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "gpu.h"
#include "gpu_render.h"
#include "mod_memory.h"
#include "mod_plugins.h"

#define ID "pc.widescreen"

/* The bars beside 4:3 screens (movies, menus) in the wide view: black as on the PS1, or a dimmed mirror / edge
 * stretch / repeat of the picture. PC_SIDE_FILL ("black", "mirror", "stretch", "repeat") overrides the option. */
static void side_fill_activate(void) {
    static const struct { const char* name; int mode; } modes[] = {
        { "black", PSX_MOD_SIDE_FILL_BLACK }, { "mirror", PSX_MOD_SIDE_FILL_MIRROR },
        { "stretch", PSX_MOD_SIDE_FILL_STRETCH }, { "repeat", PSX_MOD_SIDE_FILL_REPEAT },
    };
    char choice[16];
    const char* fill = getenv("PC_SIDE_FILL");
    if (!fill || !*fill) {
        if (!psx_mod_current_option_value("side_fill", choice, sizeof choice)) return;
        fill = choice;
    }
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; i++)
        if (strcmp(fill, modes[i].name) == 0) { (void)psx_mod_set_side_fill(modes[i].mode); return; }
}

#define PC_SKY_PACKETS 0x800B277Cu
#define PC_MIRROR 0x8005D2C0u /* nonzero: mirror mode, screen x flipped as 0x1FF - x after projection */
#define REG_A0 4
#define REG_A1 5
#define REG_S2 18
#define REG_S3 19
#define REG_S4 20
#define REG_S5 21
#define REG_S6 22
#define REG_S7 23
#define REG_FP 30
#define PC_SKY_W 512
#define PC_PLAYERS 0x800D4977u
#define PC_OVERLAY 0x8005E988u /* the loaded code file: 2 GAME.BIN */
#define PC_PHASE 0x800CC2E8u   /* s8: 1 countdown, 0 racing, -1 over */
#define PC_TICK 0x8009BABCu
#define PC_LOAD_ROWS 480       /* both display buffers (y 0 and 240) */

static int two_players(void) {
    return ((psx_mod_read_word(PC_PLAYERS & ~3u) >> ((PC_PLAYERS & 3u) * 8)) & 0xFFu) == 2u;
}
/* Track loading. The loading screen is a 4:3 picture drawn while GAME.BIN is already resident (loading(): word 2, race
 * phase 0, race tick 0; 382 of 382 load frames), so it counted as a race: it was shown wide, and both margins kept the
 * last race's or demo's picture, a different one per display buffer, flickering (recording 2026-12-19 19-23 at 3 s).
 * It is shown 4:3 like the menus, and the margins are cleared meanwhile, since the last loading picture stays on
 * screen for a few frames after the race has gone wide. */
/* From the menus only: "restart race" has the same words for 2 s, but keeps GAME.BIN and holds the race's last picture,
 * which stays wide. Asked at every present (native_scene), so the menu file is always seen first.
 * The phase is not always 0 while the next track loads: after a finished championship race it stays -1 (race over)
 * from that race through the results (MENU.BIN) and the next track's loading screen, until the countdown sets 1. The
 * load counted as a race then: wide, both margins kept the last race's two pictures, swapping every frame (playtest
 * recording 2026-12-22, "usa : race 2 / 12"). So the load ends at the countdown (phase 1) or the first race tick.
 * That load draws no list through DrawOTag, so split_line never cleared the margins during it, and the loading
 * picture stayed on screen for 4 frames after the countdown began, wide, with the old race in the margins. The view
 * now stays 4:3 until the race draws its first frame (its sky, sky_quad / sky_quad_2p: race_drawn), which clears both
 * buffers' margins first. Fallback: the race tick reaching PC_LOAD_END_TICK ends it anyway. */
#define PC_LOAD_END_TICK 30u
static int s_load_end; /* the load is over, the race has not drawn yet */
static uint64_t s_load_clears;
static int loading(void) {
    static int from_menu;
    if (psx_mod_read_word(PC_OVERLAY) != 2u) {
        from_menu = 1;
        s_load_end = 0;
        return 0;
    }
    const uint32_t phase = psx_mod_read_word(PC_PHASE) & 0xFFu, tick = psx_mod_read_word(PC_TICK);
    if (from_menu && ((phase && phase != 0xFFu) || tick)) {
        from_menu = 0;
        s_load_end = 1;
    }
    if (s_load_end && tick >= PC_LOAD_END_TICK) s_load_end = 0;
    return from_menu || s_load_end;
}
/* The race's first sky after a load (emulation thread, before the frame is drawn). */
static void race_drawn(void) {
    if (!s_load_end) return;
    gr_wide_clear_margins(0, 0, PC_LOAD_ROWS, 0, 3);
    s_load_clears++;
    s_load_end = 0;
}

/* Two-player split line. The two views are a top/bottom split of one ordering table (the race frame end, 0x80025F28
 * on): the bottom view's draw environment sits in entry 2n-1, where DrawOTag starts, and the top view's in entry
 * n-1, so entries 2n-2..n draw clipped to the bottom view (rows 120-239, offset y 120) and n-2..0 to the top view
 * (rows 0-119). n = s16 0x800D4704, the buffer s16 0x800D4706, the table 0x800CC694 + buffer * 0x4070.
 * The black line between the views (rows 119 and 120) is not a drawn bar: the near road polygons stop there, so in
 * a wide view the side margins showed the scene through it. At the race's DrawOTag a black 512x1 flat quad goes into
 * entry 0 (top view, row 119) and one into entry n (bottom view, its row 0 = screen row 120), each tagged as a
 * reveal-edge quad so the framework continues it across both side margins. Inside the 4:3 area those rows are
 * already black. The packets live above 6 MB in the 8 MB RAM mode (unused by the game); without it two-player
 * stays 4:3. */
#define PC_OT_LEN 0x800D4704u
#define PC_OT_BUF 0x800D4706u
#define PC_OT_BASE 0x800CC694u
#define PC_OT_STRIDE 0x4070u
#define PC_SPLIT_PKT 0x807FFF00u /* 2 buffers x 2 packets x 0x20 */
int psx_ram_8mb_active(void); /* runtime (psx_memory.h) */
static int s_wide_2p;         /* two-player races may go wide (PC_WS_2P=0 keeps them 4:3) */
static uint64_t s_split_lines;
static uint32_t ot_add(uint32_t entry, uint32_t pkt, int y) {
    psx_mod_write_word(pkt + 4u, 0x28000000u); /* flat quad, black, opaque */
    psx_mod_write_word(pkt + 8u, (uint32_t)y << 16);
    psx_mod_write_word(pkt + 12u, ((uint32_t)y << 16) | 512u);
    psx_mod_write_word(pkt + 16u, (uint32_t)(y + 1) << 16);
    psx_mod_write_word(pkt + 20u, ((uint32_t)(y + 1) << 16) | 512u);
    const uint32_t e = psx_mod_read_word(entry);
    psx_mod_write_word(pkt, (5u << 24) | (e & 0x00FFFFFFu));
    psx_mod_write_word(entry, (e & 0xFF000000u) | (pkt & 0x00FFFFFFu));
    return pkt;
}
/* 0x80049664 DrawOTag's entry (addu s0,a0,zr), a0 = the list head: before the queue call at 0x800496AC, where
 * pc_scene walks the list for Smooth Motion, so the in-between frames get the split line too (hooked at the queue
 * call, the walk ran first and missed it: the margins showed the views through the line between real frames). */
static void split_line(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (loading()) {
        gr_wide_clear_margins(0, 0, PC_LOAD_ROWS, 0, 3);
        s_load_clears++;
    }
    if (!s_wide_2p || !two_players() || !psx_ram_8mb_active()) return;
    const uint32_t n = psx_mod_read_half(PC_OT_LEN), buf = psx_mod_read_half(PC_OT_BUF) & 1u;
    const uint32_t ot = PC_OT_BASE + buf * PC_OT_STRIDE;
    if (!n || cpu->gpr[REG_A0] != ot + (2u * n - 1u) * 4u) return; /* only the race's two-view list */
    const uint32_t pkt = PC_SPLIT_PKT + buf * 0x40u;
    psx_mod_tag_reveal_edge_quad(ot_add(ot, pkt, 119), PSX_MOD_REVEAL_EDGE_LEFT | PSX_MOD_REVEAL_EDGE_RIGHT);
    psx_mod_tag_reveal_edge_quad(ot_add(ot + n * 4u, pkt + 0x20u, 0),
                                 PSX_MOD_REVEAL_EDGE_LEFT | PSX_MOD_REVEAL_EDGE_RIGHT);
    s_split_lines++;
}
/* Present 4:3 (native) while a track loads, and while a two-player race runs, unless it can go wide. The 8 MB mode is
 * checked here, per frame: its package activates after this one. */
static int native_scene(void) {
    return loading() || (two_players() && !(s_wide_2p && psx_ram_8mb_active()));
}

/* Race start wipe (0x8002C884; $s2 = the buffer, $s4 = the other one). The race appears in a window that grows from the
 * left edge: black rectangles above and below it (the full width, which the renderer carries across the margins) and
 * one to its right, from x = the window's width (16 more per frame) to 512. In a wide view the scene showed in the
 * right margin beside that last one (recording 2026-12-19 19-23 at 8.3 s). Once the game has set its
 * packet for the frame, it is made to reach the wide edge, with the window's width stretched to the wide view, so the
 * window arrives at the edge when the original does.
 * The game computes each frame's rectangle from the other buffer's packet, so it gets its own values back there
 * (wipe_x, wipe_w). */
#define PC_WIPE_RECT 0x800AD02Cu /* + buffer * 0x10: tag, colour, y|x, h|w */
static struct { uint32_t xy, wh, our_xy, our_wh; } s_wipe[2];
static uint64_t s_wipes;
static void wipe_end(struct CPUState* cpu, uint32_t a) { /* 0x8002C9A8 lw ra,0x24(sp): queued, and this frame's size set */
    (void)a;
    const uint32_t buf = cpu->gpr[18], p = PC_WIPE_RECT + buf * 0x10u;
    const int m = (int)psx_mod_widescreen_x_margin();
    if (m <= 0 || buf > 1u) return;
    const uint32_t v = psx_mod_read_word(p + 8u), wh = psx_mod_read_word(p + 12u);
    const int x = (int16_t)(v & 0xFFFFu), w = (int)(wh & 0xFFFFu);
    if (x < 16 || x >= PC_SKY_W || x + w != PC_SKY_W) return;
    const int wx = 16 + (x - 16) * (PC_SKY_W + m - 16) / (PC_SKY_W - 16);
    s_wipe[buf].xy = v;
    s_wipe[buf].wh = wh;
    s_wipe[buf].our_xy = (v & 0xFFFF0000u) | (uint32_t)wx;
    s_wipe[buf].our_wh = (wh & 0xFFFF0000u) | (uint32_t)(PC_SKY_W + m - wx);
    psx_mod_write_word(p + 8u, s_wipe[buf].our_xy);
    psx_mod_write_word(p + 12u, s_wipe[buf].our_wh);
    s_wipes++;
}
static int wipe_ours(uint32_t buf) {
    const uint32_t p = PC_WIPE_RECT + buf * 0x10u;
    return buf <= 1u && s_wipe[buf].our_wh && psx_mod_read_word(p + 8u) == s_wipe[buf].our_xy &&
           psx_mod_read_word(p + 12u) == s_wipe[buf].our_wh;
}
static void wipe_x(struct CPUState* cpu, uint32_t a) { /* 0x8002C978 addiu v0,v0,16: v0 = the other rectangle's x */
    (void)a;
    if (wipe_ours(cpu->gpr[20])) cpu->gpr[2] = s_wipe[cpu->gpr[20]].xy & 0xFFFFu;
}
static void wipe_w(struct CPUState* cpu, uint32_t a) { /* 0x8002C998 addiu v0,v0,-16: v0 = its width */
    (void)a;
    if (wipe_ours(cpu->gpr[20])) cpu->gpr[2] = s_wipe[cpu->gpr[20]].wh & 0xFFFFu;
}
static uint64_t s_sky_tags;
typedef struct { uint32_t orig[4], ours[4]; int valid; } SkyEnt; /* xy words of one sky packet */
static SkyEnt s_sky[4];                                              /* view x buffer */
/* The hill height at the widened edges, from the hills routine's exit, for the sky packet it wrote. */
typedef struct { int valid, found[2], top[2], bottom[2]; } HillEdge;
static HillEdge s_hill[4];
static uint64_t s_hill_found[2], s_hill_missed[2];

static int16_t sx(uint32_t w) { return (int16_t)(w & 0xFFFFu); }
static int16_t sy(uint32_t w) { return (int16_t)(w >> 16); }
static uint32_t xy(int x, int y) { return ((uint32_t)(uint16_t)y << 16) | (uint16_t)x; }

/* A corner moved off the game's own edge takes the colour the game's gradient has there, so the gradient on screen
 * stays the game's: without it, every change of hill at a wide edge shifted the whole sky's colours. The game writes
 * the colours once, at the track load, so the originals are kept in guest memory beside the split-line packets (a
 * savestate then holds both): magic, the game's 4 colour words, and ours as a check. */
#define PC_SKY_KEEP 0x807FFF80u /* 4 packets x 0x20: magic, top colour, bottom colour, our 4 colours */
#define PC_SKY_MAGIC 0x53435950u
static void sky_colours(uint32_t q, uint32_t index, uint32_t c[4]) { /* the game's own colours of this packet */
    const uint32_t k = PC_SKY_KEEP + index * 0x20u;
    for (uint32_t i = 0; i < 4; i++) c[i] = psx_mod_read_word(q + 4u + 8u * i);
    if (!psx_ram_8mb_active() || psx_mod_read_word(k) != PC_SKY_MAGIC) return;
    for (uint32_t i = 0; i < 4; i++)
        if (c[i] != psx_mod_read_word(k + 12u + 4u * i)) return; /* the game wrote new ones */
    const uint32_t top = psx_mod_read_word(k + 4u), bottom = psx_mod_read_word(k + 8u);
    c[0] = top;
    c[1] = (c[1] & 0xFF000000u) | (top & 0xFFFFFFu);
    c[2] = (c[2] & 0xFF000000u) | (bottom & 0xFFFFFFu);
    c[3] = (c[3] & 0xFF000000u) | (bottom & 0xFFFFFFu);
}
/* The colour at row y of the gradient running from top (row y0) to bottom (row y1). */
static uint32_t sky_colour(uint32_t top, uint32_t bottom, int y0, int y1, int y) {
    uint32_t out = 0;
    if (y1 == y0) return top & 0xFFFFFFu;
    for (int s = 0; s < 24; s += 8) {
        const int a = (int)(top >> s & 0xFFu), b = (int)(bottom >> s & 0xFFu);
        const int v = (int)((float)a + (float)(b - a) * (float)(y - y0) / (float)(y1 - y0) + 0.5f);
        out |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << s;
    }
    return out;
}

static void widen_sky(uint32_t q) {
    const int m = (int)psx_mod_widescreen_x_margin();
    if (q < PC_SKY_PACKETS || q >= PC_SKY_PACKETS + 4u * 0x24u || (q - PC_SKY_PACKETS) % 0x24u) return;
    if (m <= 0) { /* back to 4:3: the game's own colours again */
        const uint32_t index = (q - PC_SKY_PACKETS) / 0x24u, keep = PC_SKY_KEEP + index * 0x20u;
        uint32_t c[4];
        if (!psx_ram_8mb_active() || psx_mod_read_word(keep) != PC_SKY_MAGIC) return;
        sky_colours(q, index, c);
        for (uint32_t k = 0; k < 4; k++) psx_mod_write_word(q + 4u + 8u * k, c[k]);
        psx_mod_write_word(keep, 0);
        return;
    }
    const uint32_t view = (q - PC_SKY_PACKETS) / 0x24u % 2u, buf = (q - PC_SKY_PACKETS) / 0x48u;
    uint32_t w[4];
    for (int k = 0; k < 4; k++) w[k] = psx_mod_read_word(q + 8u + 8u * (uint32_t)k); /* xy0..xy3 */
    SkyEnt* e = &s_sky[view * 2u + buf];
    if (e->valid && !memcmp(w, e->ours, sizeof w)) memcpy(w, e->orig, sizeof w); /* not rewritten: start over */
    /* Only the game's own form: both edges 512 wide from the same left x (0 in one player, the sky offset in two). */
    const int left = sx(w[0]);
    if (sx(w[2]) != left || sx(w[1]) != left + PC_SKY_W || sx(w[3]) != left + PC_SKY_W) return;
    memcpy(e->orig, w, sizeof w);
    uint32_t o[4];
    const uint32_t index = (q - PC_SKY_PACKETS) / 0x24u;
    HillEdge* h = &s_hill[index];
    int ext[4]; /* the game's edges carried straight out to the wide edges */
    for (int k = 0; k < 4; k += 2) { /* edge k (left) -> k + 1 (right); k 0 is the top edge, 2 the bottom */
        const int y0 = sy(w[k]), y1 = sy(w[k + 1]);
        int yl = y0 - (y1 - y0) * m / PC_SKY_W, yr = y1 + (y1 - y0) * m / PC_SKY_W;
        ext[k] = yl;
        ext[k + 1] = yr;
        /* The hill height at a wide edge only ever extends the sky: the bottom edge never rises above the game's own
         * line carried out to that edge, the top never drops below it. A straight edge between two such ends then
         * covers at least what the game's quad covered across the 4:3 part. Raised by a hill high at one wide edge,
         * the bottom edge left a band above the horizon that nothing drew; the game never clears its frame, so each
         * buffer showed its own old pixels there (the "time up / game over" banner, a far hillside) and the band
         * flickered at 30 Hz on the retry-race screen (Stuttgart, user recording 2026-12-16 15-52; reproduced
         * 2026-12-17). */
        if (h->valid && h->found[0]) yl = k ? (h->bottom[0] > yl ? h->bottom[0] : yl) : (h->top[0] < yl ? h->top[0] : yl);
        if (h->valid && h->found[1]) yr = k ? (h->bottom[1] > yr ? h->bottom[1] : yr) : (h->top[1] < yr ? h->top[1] : yr);
        o[k] = xy(left - m, yl);
        o[k + 1] = xy(left + PC_SKY_W + m, yr);
    }
    h->valid = 0;
    if (psx_ram_8mb_active()) {
        uint32_t c[4];
        const uint32_t keep = PC_SKY_KEEP + index * 0x20u;
        sky_colours(q, index, c);
        if (!((c[0] ^ c[1]) & 0xFFFFFFu) && !((c[2] ^ c[3]) & 0xFFFFFFu)) { /* the same left and right, as the game has it */
            psx_mod_write_word(keep, PC_SKY_MAGIC);
            psx_mod_write_word(keep + 4u, c[0]);
            psx_mod_write_word(keep + 8u, c[2]);
            for (int k = 0; k < 4; k++) {
                const uint32_t v = (c[k] & 0xFF000000u) | sky_colour(c[0], c[2], ext[k & 1], ext[2 + (k & 1)], sy(o[k]));
                psx_mod_write_word(q + 4u + 8u * (uint32_t)k, v);
                psx_mod_write_word(keep + 12u + 4u * (uint32_t)k, v);
            }
        }
    }
    for (int k = 0; k < 4; k++) psx_mod_write_word(q + 8u + 8u * (uint32_t)k, o[k]);
    memcpy(e->ours, o, sizeof o);
    e->valid = 1;
    s_sky_tags++;
}

/* 0x80035BBC addu $a0,$s0,$zr (one-player sky): $s6 = view, $s4 = buffer; the quad is queued at 0x80035BE0. */
static void sky_quad(struct CPUState* cpu, uint32_t a) {
    (void)a;
    race_drawn();
    if (cpu->gpr[REG_S6] > 1u || cpu->gpr[REG_S4] > 1u) return;
    widen_sky(PC_SKY_PACKETS + cpu->gpr[REG_S6] * 0x24u + cpu->gpr[REG_S4] * 0x48u);
}
/* 0x80035C6C jal AddPrim: $a1 = the packet. Two players queue the sky quad here after writing its corners
 * (0x80035C4C..0x80035C68); one player queues its draw environment here, which widen_sky leaves alone. */
static void sky_quad_2p(struct CPUState* cpu, uint32_t a) {
    (void)a;
    race_drawn();
    widen_sky(cpu->gpr[REG_A1]);
}

/* 0x8003590C lw $ra,0x3C($sp), the hills routine's exit: $s3 = its fifth argument (the hill record), $s7 = the sixth
 * (set: this call shapes the sky), $s4 / $fp = the third / fourth (sky packet 0x800B277C + fourth * 0x48 + third *
 * 0x24; the third also picks the buffer of the hill packets), $s5 = the sky's y origin. The hill packets are the
 * record's count (+0x24) quads of 0x28 bytes from its packet base (+0x2C), buffer-major. The routine reads corners 1
 * (+0x10) and 3 (+0x20) as the left and right ends of the hill top, and only in that order (a quad with corner 1 right
 * of corner 3 never counts); mirror mode swaps the two. */
static void hills_end(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const int m = (int)psx_mod_widescreen_x_margin();
    const uint32_t rec = cpu->gpr[REG_S3], third = cpu->gpr[REG_S4], fourth = cpu->gpr[REG_FP];
    if (m <= 0 || !cpu->gpr[REG_S7] || third > 1u || fourth > 1u) return;
    const uint32_t q = PC_SKY_PACKETS + fourth * 0x48u + third * 0x24u;
    HillEdge* h = &s_hill[(q - PC_SKY_PACKETS) / 0x24u];
    h->valid = 0;
    const uint32_t count = psx_mod_read_word(rec + 0x24u);
    const uint32_t base = psx_mod_read_word(rec + 0x2Cu) + count * third * 0x28u;
    if (count == 0u || count > 512u || (base & 0x1F000003u) || (base & 0x00FFFFFFu) + count * 0x28u > 0x800000u) return;
    const int y0 = (int)cpu->gpr[REG_S5], mirror = psx_mod_read_word(PC_MIRROR) != 0u;
    /* Only the hills queued in this frame: from the ordering-table entry ($s2) down the links, the record's triangles
     * (+0x0C of 0x18 bytes from +0x14) first, then its quads. */
    static uint32_t drawn[512];
    uint32_t drawn_n = 0;
    const uint32_t tris = psx_mod_read_word(rec + 0x0Cu), tri0 = (psx_mod_read_word(rec + 0x14u) + tris * third * 0x18u) & 0x00FFFFFFu;
    uint32_t link = psx_mod_read_word(cpu->gpr[REG_S2]) & 0x00FFFFFFu;
    for (uint32_t steps = 0; steps < count + tris; steps++) {
        if (link - (base & 0x00FFFFFFu) < count * 0x28u) drawn[drawn_n++] = link | 0x80000000u;
        else if (link - tri0 >= tris * 0x18u) break;
        if (drawn_n == 512u) break;
        link = psx_mod_read_word(link | 0x80000000u) & 0x00FFFFFFu;
    }
    for (int e = 0; e < 2; e++) {
        const int X = e ? PC_SKY_W + m : -m;
        int best = 0, by = 0, found = 0;
        for (uint32_t i = 0; i < drawn_n; i++) {
            const uint32_t pa = drawn[i], w1 = psx_mod_read_word(pa + 0x10u), w3 = psx_mod_read_word(pa + 0x20u);
            /* corner 1 then 3; mirror mode reads them the other way round, as the game does */
            const int xa = mirror ? sx(w3) : sx(w1), ya = mirror ? sy(w3) : sy(w1);
            const int xb = mirror ? sx(w1) : sx(w3), yb = mirror ? sy(w1) : sy(w3);
            if (xa > X || xb < X || xb == xa) continue;
            if (found && ya >= best) continue; /* the topmost crossing quad, as the game picks */
            best = ya;
            by = ya + (int)(((int64_t)(yb - ya) * (((int64_t)(X - xa) << 12) / (xb - xa))) >> 12);
            found = 1;
        }
        h->found[e] = found;
        if (found) {
            h->top[e] = y0 + (by - 100 < 0 ? by - 100 : 0);
            h->bottom[e] = y0 + by + 50;
            s_hill_found[e]++;
        } else {
            s_hill_missed[e]++;
        }
    }
    h->valid = 1;
}

static int command(const char* args, char* reply, int cap) {
    return snprintf(reply, (size_t)cap,
                    "{\"margin\":%d,\"wide_2p\":%d,\"split_lines\":%llu,\"load_clears\":%llu,\"wipes\":%llu,\"sky_widened\":%llu,"
                    "\"hill_found\":[%llu,%llu],\"hill_missed\":[%llu,%llu]}",
                    (int)psx_mod_widescreen_x_margin(), s_wide_2p && psx_ram_8mb_active(), (unsigned long long)s_split_lines,
                    (unsigned long long)s_load_clears, (unsigned long long)s_wipes,
                    (unsigned long long)s_sky_tags,
                    (unsigned long long)s_hill_found[0], (unsigned long long)s_hill_found[1],
                    (unsigned long long)s_hill_missed[0], (unsigned long long)s_hill_missed[1]);
}

static void widescreen_activate(void) {
    s_wide_2p = 0;
    const char* aspect = getenv("PC_WIDESCREEN");
    unsigned num = 0, den = 0;
    int adaptive = 0;
    if (aspect && strcmp(aspect, "fit") == 0) {
        adaptive = 1;
        num = 16u;
        den = 9u;
    } else if (aspect && *aspect) {
        if (sscanf(aspect, "%u:%u", &num, &den) != 2) return;
    } else {
        char choice[16];
        if (!psx_mod_current_option_value("aspect", choice, sizeof choice)) return;
        adaptive = strcmp(choice, "fit") == 0;
        if (adaptive) {
            num = 16u;
            den = 9u;
        } else if (sscanf(choice, "%u_%u", &num, &den) != 2) {
            return;
        }
    }
    if (!num || !den) return;
    if ((uint64_t)num * 3u == (uint64_t)den * 4u) return; /* 4:3 is the original view */
    if ((uint64_t)num * 9u > (uint64_t)den * 21u) { num = 21u; den = 9u; }
    if (!psx_mod_set_fixed_display_aspect(num, den)) return;
    {
        /* Two-player races go wide too when the split line can be drawn (8 MB RAM mode); PC_WS_2P=0 keeps them 4:3. */
        const char* w2 = getenv("PC_WS_2P");
        s_wide_2p = !(w2 && strcmp(w2, "0") == 0);
        gpu_ws_set_native_scene_predicate(native_scene);
    }
    /* The PS1 clamps projected screen x to -1024..1023, so close scenery past a wide edge can fold onto the clamp and
     * draw thin streaks; recover the true x from the PGXP transport (host triangles only; PC_WS_PROJ=0 turns it off). */
    {
        const char* proj = getenv("PC_WS_PROJ");
        (void)psx_mod_set_native_wide_projection_correction(!(proj && strcmp(proj, "0") == 0));
    }
    if (adaptive) (void)psx_mod_set_adaptive_display_aspect(21u, 9u);
    side_fill_activate();
    fprintf(stdout, "pc: widescreen %u:%u%s\n", num, den, adaptive ? " (fit to window, up to 21:9)" : "");
    fflush(stdout);
}

PSX_MOD_CONSTRUCTOR(pc_register_widescreen) {
    (void)psx_mod_register_activation_plugin(ID, widescreen_activate);
    (void)psx_mod_register_command("pc_widescreen", command);
    (void)psx_mod_register_instruction_plugin(ID, 0x80035BBCu, 0x02002021u, sky_quad);    /* addu a0,s0,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80035C6Cu, 0x0C012139u, sky_quad_2p); /* jal AddPrim */
    (void)psx_mod_register_instruction_plugin(ID, 0x8003590Cu, 0x8FBF003Cu, hills_end);   /* lw ra,0x3C(sp) */
    (void)psx_mod_register_instruction_plugin(ID, 0x80049664u, 0x00808021u, split_line);  /* DrawOTag: addu s0,a0,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002C9A8u, 0x8FBF0024u, wipe_end);    /* lw ra,0x24(sp) */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002C978u, 0x24420010u, wipe_x);      /* addiu v0,v0,16 */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002C998u, 0x2442FFF0u, wipe_w);      /* addiu v0,v0,-16 */
}
