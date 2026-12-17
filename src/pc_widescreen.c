/* Porsche Challenge: widescreen view (pc.enhancement.widescreen).
 *
 * Widescreen is mod-owned in PSXRecomp: the package's "aspect" option ("4_3", "16_9" or "fit") selects the display
 * aspect at activation, and the framework's native-wide renderer shows the extra width. Fit to window starts at 16:9
 * and follows the window from 4:3 up to 21:9. PC_WIDESCREEN ("16:9", "21:9", "4:3" or "fit") overrides the option
 * for a test run; any aspect is capped at 21:9. 4:3 keeps the original view.
 * Races are wide; menus, loading screens and movies stay 4:3: game.toml [widescreen] gameplay_state_addr is the
 * loaded-overlay word 0x8005E988 (1 MENU.BIN, 2 GAME.BIN; scratchpad "overlays check", local).
 * Two-player races stay 4:3 for now (u8 0x800D4977 = 2): with the wider view their hills showed gaps at the left
 * edge (2026-12-16), and the split screen is its own later feature, like its 60 fps.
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
 * found there. Where no hill quad reaches that far, the straight extension stays. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "gpu.h"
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
#define REG_A1 5
#define REG_S3 19
#define REG_S4 20
#define REG_S5 21
#define REG_S6 22
#define REG_S7 23
#define REG_FP 30
#define PC_SKY_W 512
#define PC_PLAYERS 0x800D4977u

/* Present 4:3 (native) while a two-player race runs. */
static int two_player_native(void) {
    return ((psx_mod_read_word(PC_PLAYERS & ~3u) >> ((PC_PLAYERS & 3u) * 8)) & 0xFFu) == 2u;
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

static void widen_sky(uint32_t q) {
    const int m = (int)psx_mod_widescreen_x_margin();
    if (m <= 0 || q < PC_SKY_PACKETS || q >= PC_SKY_PACKETS + 4u * 0x24u || (q - PC_SKY_PACKETS) % 0x24u) return;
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
    HillEdge* h = &s_hill[(q - PC_SKY_PACKETS) / 0x24u];
    for (int k = 0; k < 4; k += 2) { /* edge k (left) -> k + 1 (right); k 0 is the top edge, 2 the bottom */
        const int y0 = sy(w[k]), y1 = sy(w[k + 1]);
        int yl = y0 - (y1 - y0) * m / PC_SKY_W, yr = y1 + (y1 - y0) * m / PC_SKY_W;
        if (h->valid && h->found[0]) yl = k ? h->bottom[0] : h->top[0];
        if (h->valid && h->found[1]) yr = k ? h->bottom[1] : h->top[1];
        o[k] = xy(left - m, yl);
        o[k + 1] = xy(left + PC_SKY_W + m, yr);
    }
    h->valid = 0;
    for (int k = 0; k < 4; k++) psx_mod_write_word(q + 8u + 8u * (uint32_t)k, o[k]);
    memcpy(e->ours, o, sizeof o);
    e->valid = 1;
    s_sky_tags++;
}

/* 0x80035BBC addu $a0,$s0,$zr (one-player sky): $s6 = view, $s4 = buffer; the quad is queued at 0x80035BE0. */
static void sky_quad(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (cpu->gpr[REG_S6] > 1u || cpu->gpr[REG_S4] > 1u) return;
    widen_sky(PC_SKY_PACKETS + cpu->gpr[REG_S6] * 0x24u + cpu->gpr[REG_S4] * 0x48u);
}
/* 0x80035C6C jal AddPrim: $a1 = the packet. Two players queue the sky quad here after writing its corners
 * (0x80035C4C..0x80035C68); one player queues its draw environment here, which widen_sky leaves alone. */
static void sky_quad_2p(struct CPUState* cpu, uint32_t a) {
    (void)a;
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
    for (int e = 0; e < 2; e++) {
        const int X = e ? PC_SKY_W + m : -m;
        int best = 0, by = 0, found = 0;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t pa = base + i * 0x28u, w1 = psx_mod_read_word(pa + 0x10u), w3 = psx_mod_read_word(pa + 0x20u);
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
    (void)args;
    return snprintf(reply, (size_t)cap,
                    "{\"margin\":%d,\"sky_widened\":%llu,\"hill_found\":[%llu,%llu],\"hill_missed\":[%llu,%llu]}",
                    (int)psx_mod_widescreen_x_margin(), (unsigned long long)s_sky_tags,
                    (unsigned long long)s_hill_found[0], (unsigned long long)s_hill_found[1],
                    (unsigned long long)s_hill_missed[0], (unsigned long long)s_hill_missed[1]);
}

static void widescreen_activate(void) {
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
    gpu_ws_set_native_scene_predicate(two_player_native);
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
}
