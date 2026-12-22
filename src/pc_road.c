/* Porsche Challenge: no gaps in the road next to the car (pc.fix.road).
 *
 * The near track renderers (0x800235B4 and 0x800242E4, for the segments at the camera) hand a textured quad with a
 * corner off screen or behind the camera to the splitter 0x800226B8. When none of its corners is on screen they first
 * decide whether it can be seen at all, from an outcode (left, right, below) of each corner. A corner behind the
 * camera has no usable projection and adds no bit, so a road quad under the car with its visible corners on one side
 * and the others behind the camera counts as "all on one side" and is dropped, although it covers a large part of the
 * lower screen. The race never clears its frame buffer, so the gap keeps the pixels of older frames: streaks and
 * frozen road markings, from the bumper camera with the car at an angle to the road. The gap is the original game's:
 * it is there at the original view distance too (observed 2026-12-19).
 *
 * Fix: where the game is about to drop such a quad, test its true position against the view (clipped in homogeneous
 * coordinates, so corners behind the camera count correctly) and keep it when it can be seen. The game's own splitter
 * then draws it, and splits a piece that still crosses the camera plane once more than it used to.
 *
 * Tyre marks (0x80036E5C, records at 0x800BC20C) have the same fault: a piece of a mark is dropped whole when one of
 * its ends is too close to the camera, so behind a fast car the marks blinked. A piece is now cut there instead.
 *
 * Splitter packets. The splitter takes its packets from two pools, 700 quads (0x8009F064) and 160 triangles
 * (0x8009C864) per frame for both views, and drops every piece once they are full. With two players side by side the
 * first view can use up the quads: the second one then shows sky in place of the ground around its car (seen in the
 * original 4:3 picture too; a wide view needs more pieces). With 8 MB of RAM the pools move there, with more room.
 *
 * Pieces out of view. The splitter drops a piece beside the view but not one above or below it, and none of its
 * triangles, and splits a piece behind the camera again and again: in the two-player start 4 pieces in 10 were built
 * and drawn for nothing, twice with in-between frames. They are dropped now (off_view). An in-between frame still
 * needs a piece that has just left the view or is about to enter it, so a piece goes only when it is beyond the same
 * side of the view in this frame and in the last one: an in-between position lies on the line between the two. */
#include "cpu_state.h"
#include "mod_plugins.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID "pc.road"
#define REG_V0 2
#define REG_A0 4
#define REG_A1 5
#define REG_A2 6
#define REG_S0 16
#define REG_S3 19
#define REG_S4 20
#define REG_S5 21
#define REG_S7 23
#define REG_SP 29
#define REG_S8 30

static int s_keep = 1, s_face = 1, s_split = 1; /* test switches PC_ROAD_KEEP=0, PC_ROAD_FACE=0, PC_ROAD_SPLIT=0 */

/* A corner (SVECTOR) as RTPS sees it: homogeneous screen position (x * z, y * z) and view depth, before the GTE's
 * clamps. */
typedef struct { double x, y, z; } Corner;
static Corner project(const uint32_t* c, int64_t x, int64_t y, int64_t z) { /* c: the GTE's control registers */
    double p[3];
    for (int i = 0; i < 3; i++) {
        const int k = i * 3; /* R elements are packed two per word, row by row */
        int64_t r[3];
        for (int j = 0; j < 3; j++) r[j] = (int16_t)(c[(k + j) >> 1] >> (((k + j) & 1) * 16));
        p[i] = (double)((((int64_t)(int32_t)c[5 + i] << 12) + r[0] * x + r[1] * y + r[2] * z) >> 12);
    }
    const double ofx = (int32_t)c[24] / 65536.0, ofy = (int32_t)c[25] / 65536.0, h = (uint16_t)c[26];
    return (Corner){ofx * p[2] + h * p[0], ofy * p[2] + h * p[1], p[2]};
}
static Corner corner(const struct CPUState* cpu, uint32_t v) {
    return project(cpu->gte_ctrl, (int16_t)psx_mod_read_half(v), (int16_t)psx_mod_read_half(v + 2u),
                   (int16_t)psx_mod_read_half(v + 4u));
}

/* Signed distance to one side of the view: near plane, left, right, top, bottom. */
static double side(const Corner* c, int k, double left, double right, double bottom) {
    switch (k) {
    case 0: return c->z - 1.0;
    case 1: return c->x - left * c->z;
    case 2: return right * c->z - c->x;
    case 3: return c->y;
    default: return bottom * c->z - c->y;
    }
}
/* Does the triangle cross the view? Clipped against its sides in homogeneous coordinates, so corners behind the
 * camera count correctly. */
static int tri_visible(const Corner* a, const Corner* b, const Corner* c, double left, double right, double bottom) {
    Corner in[10] = {*a, *b, *c}, out[10];
    int n = 3;
    for (int k = 0; k < 5 && n; k++) {
        int m = 0;
        for (int i = 0; i < n; i++) {
            const Corner *p = &in[i], *q = &in[(i + 1) % n];
            const double dp = side(p, k, left, right, bottom), dq = side(q, k, left, right, bottom);
            if (dp >= 0) out[m++] = *p;
            if ((dp >= 0) != (dq >= 0)) {
                const double t = dp / (dp - dq);
                out[m++] = (Corner){p->x + (q->x - p->x) * t, p->y + (q->y - p->y) * t, p->z + (q->z - p->z) * t};
            }
        }
        memcpy(in, out, sizeof in);
        n = m;
    }
    return n > 0;
}
static int quad_visible(const struct CPUState* cpu, uint32_t src, double bottom) {
    Corner c[4];
    for (uint32_t i = 0; i < 4; i++) c[i] = corner(cpu, src + i * 8u);
    const int m = (int)psx_mod_widescreen_x_margin();
    return tri_visible(&c[0], &c[1], &c[2], -m, 512.0 + m, bottom) ||
           tri_visible(&c[1], &c[3], &c[2], -m, 512.0 + m, bottom);
}

static uint64_t s_tested, s_kept, s_splits;
static void cull_begin(const struct CPUState* cpu, uint32_t src, uint32_t ot);
static int piece_off(const struct CPUState* cpu);
static int s_cull = 1; /* PC_ROAD_CULL=0 */
static uint32_t s_cull_next; /* the quad whose last transform cull_whole has already looked up */
static uint64_t s_culled[4]; /* triangles, pieces, pieces to split again, whole quads */
/* 0x80024218 (0x800235B4: source quad s4, view height s5) and 0x80024EE4 (0x800242E4: s5, s3), beq a1,zr: a1 = 0
 * drops the quad. Reached only when no corner is on screen. */
static void keep_quad(struct CPUState* cpu, uint32_t a) {
    if (!s_keep || cpu->gpr[REG_A1]) return;
    const uint32_t src = cpu->gpr[a == 0x80024218u ? REG_S4 : REG_S5];
    s_tested++;
    if (!quad_visible(cpu, src, (double)(int32_t)cpu->gpr[a == 0x80024218u ? REG_S5 : REG_S3])) return;
    cpu->gpr[REG_A1] = 1;
    s_kept++;
}
/* 0x80023E58 blez v0 (0x800235B4 only; source quad s4): v0 = NCLIP of corners 0..2, for a quad with a clamped corner.
 * The clamped positions can turn the facing around and drop a road quad that faces the camera: take it from the true
 * positions then. */
static uint64_t s_refaced;
static void face_quad(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_face || (int32_t)cpu->gpr[REG_V0] > 0) return;
    const uint32_t src = cpu->gpr[REG_S4];
    const Corner p = corner(cpu, src), q = corner(cpu, src + 8u), r = corner(cpu, src + 16u);
    const double det = p.x * (q.y * r.z - r.y * q.z) - p.y * (q.x * r.z - r.x * q.z) + p.z * (q.x * r.y - r.x * q.y);
    if (det <= 0 || !quad_visible(cpu, src, (double)(int32_t)cpu->gpr[REG_S5])) return;
    cpu->gpr[REG_V0] = 1;
    s_refaced++;
}

/* The splitter cuts a quad into 2x2 pieces, recursively, and stops at depth 2: a piece of the 4x4 grid that still
 * crosses the camera plane is dropped, which can leave part of the same gap. Such a piece is split once more.
 * 0x80022F04 / 0x80023048 bne a0,t0 (a0 = depth): the tests know depths 1 and 2 only, depth 3 takes those of 2. */
static void depth_test(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if ((int32_t)cpu->gpr[REG_A0] > 2) cpu->gpr[REG_A0] = 2;
}
/* The race draws with its stack in the scratchpad (0x80045E38 sets it to 0x1F8003FC), and the matrix stack grows from
 * the scratchpad's start: two levels of the splitter fit in between, a third would overwrite a live matrix. So the
 * third runs on the normal stack, which is idle meanwhile: below the pointer the switch was called with. */
#define PC_SPLIT_DEPTH 0x8005D2F0u /* s32: splitter depth, raised by each call after its entry */
#define PC_SP_ROOM 0x40u
#define PC_SP_SAVE 0x20u /* where the third level's caller keeps its scratchpad pointer: guest memory, so savestates carry it */
static uint32_t s_main_sp;
static int in_spad(uint32_t sp) { return (sp & 0xFFFFFC00u) == 0x1F800000u; }
static void stack_switch(struct CPUState* cpu, uint32_t a) { /* 0x80045E38 addu v0,sp,zero */
    (void)a;
    if (in_spad(cpu->gpr[REG_A0]) && !in_spad(cpu->gpr[REG_SP])) s_main_sp = cpu->gpr[REG_SP];
}
static void split_entry(struct CPUState* cpu, uint32_t a) { /* 0x800226B8 addiu sp,sp,-0xF8 */
    (void)a;
    const uint32_t depth = psx_mod_read_word(PC_SPLIT_DEPTH);
    if (!depth) {
        if (s_cull_next != cpu->gpr[REG_A2]) cull_begin(cpu, cpu->gpr[REG_A2], cpu->gpr[REG_A0]);
        s_cull_next = 0;
    }
    if (depth != 2 || !in_spad(cpu->gpr[REG_SP])) return;
    const uint32_t sp = (s_main_sp & ~7u) - PC_SP_ROOM;
    psx_mod_write_word(sp + PC_SP_SAVE, cpu->gpr[REG_SP]);
    cpu->gpr[REG_SP] = sp;
}
static void split_return(struct CPUState* cpu, uint32_t a) { /* 0x800234B8 lui v1,0x800D, after the recursive call */
    (void)a;
    if (in_spad(cpu->gpr[REG_SP])) return;
    const uint32_t sp = psx_mod_read_word(cpu->gpr[REG_SP] + PC_SP_SAVE);
    if (in_spad(sp)) cpu->gpr[REG_SP] = sp;
}
/* 0x800232C4 slti v0,v0,2 (v0 = depth): split this piece again when below 2. Its corners: *(sp+0xA0), s8, s7,
 * *(sp+0xA8). A piece wholly behind the camera stays dropped. */
static void split_again(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const uint32_t sp = cpu->gpr[REG_SP];
    if (cpu->gpr[REG_V0] <= 2 && piece_off(cpu)) {
        cpu->gpr[REG_V0] = 3;
        s_culled[2]++;
        return;
    }
    if (!s_split || cpu->gpr[REG_V0] != 2 || (in_spad(sp) && !s_main_sp)) return;
    if (corner(cpu, psx_mod_read_word(sp + 0xA0u)).z <= 0 && corner(cpu, cpu->gpr[REG_S8]).z <= 0 &&
        corner(cpu, cpu->gpr[REG_S7]).z <= 0 && corner(cpu, psx_mod_read_word(sp + 0xA8u)).z <= 0) return;
    cpu->gpr[REG_V0] = 1;
    s_splits++;
}

/* Tyre marks. A piece is a flat quad: corners 0 and 1 at one end (record + 16, + 24), 2 and 3 at the other (+ 32,
 * + 40). The GTE flags a corner nearer than H / 2 and the game then skips the piece. Just before the RTPT (corners
 * 0..2) and the RTPS (3), a corner that near moves along its side of the piece to the nearest depth the GTE takes,
 * which is below the bottom of the screen. Both corners of a side that near: dropped, as before. */
static int s_marks = 1; /* PC_MARKS=0 */
static uint64_t s_mark_cuts;
static void mark_corner(struct CPUState* cpu, uint32_t rec, int k, int slot) {
    static const int other[4] = {2, 3, 0, 1};
    const uint32_t v = rec + 16u + (uint32_t)k * 8u, w = rec + 16u + (uint32_t)other[k] * 8u;
    const double zmin = (uint16_t)cpu->gte_ctrl[26] / 2 + 4;
    const double z = corner(cpu, v).z, zo = corner(cpu, w).z;
    if (z >= zmin || zo < zmin + 1) return;
    const double t = (zmin - z) / (zo - z);
    int c[3];
    for (uint32_t i = 0; i < 3; i++) {
        const int p = (int16_t)psx_mod_read_half(v + i * 2u), q = (int16_t)psx_mod_read_half(w + i * 2u);
        c[i] = (int)(p + (q - p) * t);
    }
    cpu->gte_data[slot * 2] = (uint32_t)(uint16_t)c[0] | (uint32_t)(uint16_t)c[1] << 16;
    cpu->gte_data[slot * 2 + 1] = (uint32_t)(int32_t)(int16_t)c[2];
    s_mark_cuts++;
}
static void mark_rtpt(struct CPUState* cpu, uint32_t a) { /* 0x80036F40, a2 = the record */
    (void)a;
    if (s_marks) for (int k = 0; k < 3; k++) mark_corner(cpu, cpu->gpr[REG_A2], k, k);
}
static void mark_rtps(struct CPUState* cpu, uint32_t a) { /* 0x80036FE8 */
    (void)a;
    if (s_marks) mark_corner(cpu, cpu->gpr[REG_A2], 3, 0);
}

/* Splitter pools. A packet's address is base + (buffer * size + count) * packet size, worked out at the splitter's entry
 * (s0: quads, s5: triangles) and for s0 again after a recursive call. The game sets the length and the command byte of
 * every packet once, at load; here each packet gets them when it is taken. */
#define PC_POOL_BUF 0x800D4706u   /* s16: the buffer being built */
#define PC_POOL_TRIS 0x8005D2E0u  /* s32: triangles taken this frame */
#define PC_POOL_QUADS 0x8005D2E4u /* s32: quads taken this frame */
#define PC_POOL_BASE 0x80780000u  /* above the car copies (from 0x80200000 up), below the split line (0x807FFF00) */
#define PC_MAX_QUADS 2800u
#define PC_MAX_TRIS 2048u
#define PC_POOL_TRI_BASE (PC_POOL_BASE + 2u * PC_MAX_QUADS * 40u)
int psx_ram_8mb_active(void); /* runtime (psx_memory.h) */
static int s_pool = 1; /* PC_POOL=0 */
static uint32_t s_top_quads, s_top_tris;
static uint32_t pool_packet(int tri) {
    const uint32_t buf = psx_mod_read_half(PC_POOL_BUF) & 1u;
    return tri ? PC_POOL_TRI_BASE + (buf * PC_MAX_TRIS + psx_mod_read_word(PC_POOL_TRIS)) * 32u
               : PC_POOL_BASE + (buf * PC_MAX_QUADS + psx_mod_read_word(PC_POOL_QUADS)) * 40u;
}
static int pool_on(void) { return s_pool && psx_ram_8mb_active(); }
/* 0x800228A4 lui a1,0x800A and 0x80023504 lw t1,0xB8(sp): s0 is set. 0x800228F8 lbu v1,0x25(s4): s5 is set. */
static void pool_quad(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (pool_on()) cpu->gpr[REG_S0] = pool_packet(0);
}
static void pool_tri(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (pool_on()) cpu->gpr[REG_S5] = pool_packet(1);
}
/* 0x800231C4 slti v0,v0,699 (packet s0) and 0x80022ADC slti v0,v0,159 (packet s5): v0 = the count. A packet from the
 * game's own pool (a frame begun before the switch) keeps the game's limit. */
static void pool_take(struct CPUState* cpu, uint32_t a) {
    const int tri = a == 0x80022ADCu;
    const uint32_t n = cpu->gpr[REG_V0], p = cpu->gpr[tri ? REG_S5 : REG_S0];
    if (!pool_on() || p < PC_POOL_BASE) return;
    uint32_t* top = tri ? &s_top_tris : &s_top_quads;
    if (n + 1u > *top) *top = n + 1u;
    if (n + 1u >= (tri ? PC_MAX_TRIS : PC_MAX_QUADS)) return; /* full: the game's test fails as well */
    psx_mod_write_byte(p + 3u, tri ? 7u : 9u);
    psx_mod_write_byte(p + 7u, tri ? 0x24u : 0x2Cu);
    cpu->gpr[REG_V0] = 0;
}

/* Pieces out of view. For every quad handed to the splitter (a2) the camera transform of the last frame is kept, per
 * view, so a piece's corners can be placed in that frame too. The same quad drawn twice in one view (a track piece
 * used twice) has no single last place: its pieces are kept. */
#define PC_PLAYERS 0x800D4977u   /* u8 */
#define PC_LOW_VIEW 0x800D470Cu  /* s16: not 0: views of 240 / 120 rows, else 256 / 128 (as 0x800235CC..0x80023634) */
#define CULL_QUADS 4096u
#define CULL_MATS 256u
typedef struct { uint32_t src, frame[2]; int16_t mat[2]; uint8_t view; } CullQuad; /* [0] newest, [1] the one before; mat -1: no single place */
static CullQuad s_cull_quad[CULL_QUADS];
static uint32_t s_cull_mat[CULL_MATS][27]; /* GTE control registers 0..26 */
static uint32_t s_cull_nmat, s_cull_frame = 2, s_cull_ot, s_cull_buf = 2, s_cull_view;
static const uint32_t* s_cull_old; /* the last frame's transform of the quad at hand, or NULL */
static void cull_begin(const struct CPUState* cpu, uint32_t src, uint32_t ot) {
    const uint32_t buf = psx_mod_read_half(PC_POOL_BUF) & 1u;
    s_cull_old = NULL;
    if (!s_cull) return;
    if (buf != s_cull_buf) {
        s_cull_buf = buf;
        s_cull_frame++;
        s_cull_view = 0;
        s_cull_ot = ot;
    } else if (ot != s_cull_ot) { /* each view has its own ordering table */
        s_cull_ot = ot;
        s_cull_view++;
    }
    uint32_t* m = s_cull_mat[s_cull_nmat % CULL_MATS];
    if (memcmp(m, cpu->gte_ctrl, sizeof *s_cull_mat)) memcpy(m = s_cull_mat[++s_cull_nmat % CULL_MATS], cpu->gte_ctrl, sizeof *s_cull_mat);
    CullQuad* q = &s_cull_quad[(((src >> 3) + s_cull_view * 0x10000u) * 2654435761u) >> 20];
    if (q->src != src || q->view != s_cull_view) *q = (CullQuad){src, {0, 0}, {-1, -1}, (uint8_t)s_cull_view};
    if (q->frame[0] == s_cull_frame) {
        q->mat[0] = -1;
        return;
    }
    q->frame[1] = q->frame[0];
    q->mat[1] = q->mat[0];
    q->frame[0] = s_cull_frame;
    q->mat[0] = (int16_t)(s_cull_nmat % CULL_MATS);
    if (q->frame[1] + 1u == s_cull_frame && q->mat[1] >= 0) s_cull_old = s_cull_mat[q->mat[1]];
}
/* Are all corners (local coordinates) beyond one side of the view, by PC_OFF_PX, in this frame and in the last? Tested
 * in homogeneous coordinates, where an in-between position is a straight mix of both frames' and a corner behind the
 * camera counts correctly. */
#define PC_OFF_PX 8.0
static uint32_t beyond(const uint32_t* ctrl, int16_t v[][3], int n, uint32_t sides) {
    const double m = (double)psx_mod_widescreen_x_margin() + PC_OFF_PX;
    const int low = psx_mod_read_half(PC_LOW_VIEW) != 0;
    const double bottom = (psx_mod_read_byte(PC_PLAYERS) == 1 ? (low ? 240 : 256) : (low ? 120 : 128)) + PC_OFF_PX;
    for (int i = 0; i < n && sides; i++) {
        const Corner c = project(ctrl, v[i][0], v[i][1], v[i][2]);
        sides &= (uint32_t)(c.x < -m * c.z) | (uint32_t)(c.x > (512.0 + m) * c.z) << 1 |
                 (uint32_t)(c.y < -PC_OFF_PX * c.z) << 2 | (uint32_t)(c.y > bottom * c.z) << 3 | (uint32_t)(c.z < 1.0) << 4;
    }
    return sides;
}
static int off_view(const struct CPUState* cpu, int16_t v[][3], int n) {
    if (!s_cull_old) return 0;
    const uint32_t sides = beyond(cpu->gte_ctrl, v, n, 31);
    return sides && beyond(s_cull_old, v, n, sides);
}
static void read_corner(int16_t v[3], uint32_t at) {
    for (uint32_t j = 0; j < 3; j++) v[j] = (int16_t)psx_mod_read_half(at + 2u * j);
}
/* The piece at hand in the splitter: its corners are at *(sp+0xA0), s8, s7, *(sp+0xA8). */
static int piece_off(const struct CPUState* cpu) {
    const uint32_t sp = cpu->gpr[REG_SP];
    int16_t v[4][3];
    if (!s_cull_old) return 0;
    read_corner(v[0], psx_mod_read_word(sp + 0xA0u));
    read_corner(v[1], cpu->gpr[REG_S8]);
    read_corner(v[2], cpu->gpr[REG_S7]);
    read_corner(v[3], psx_mod_read_word(sp + 0xA8u));
    return off_view(cpu, v, 4);
}
/* 0x80024AC8 bne v0,zr (0x800242E4: source quad s5, table s8): the quad goes to the splitter unless v0 is set. */
static void cull_whole(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const uint32_t src = cpu->gpr[REG_S5];
    int16_t v[4][3];
    if (!s_cull || cpu->gpr[REG_V0]) return;
    cull_begin(cpu, src, cpu->gpr[REG_S8]);
    s_cull_next = src;
    for (uint32_t i = 0; i < 4; i++) read_corner(v[i], src + i * 8u);
    if (!off_view(cpu, v, 4)) return;
    cpu->gpr[REG_V0] = 1;
    s_culled[3]++;
}
/* 0x80022ABC bne v0,zr: a triangle along an edge of the quad, just projected; v0 not 0 drops it. */
static void cull_tri(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_cull_old || cpu->gpr[REG_V0]) return;
    int16_t v[3][3];
    for (int i = 0; i < 3; i++) {
        const uint32_t xy = cpu->gte_data[i * 2];
        v[i][0] = (int16_t)xy;
        v[i][1] = (int16_t)(xy >> 16);
        v[i][2] = (int16_t)cpu->gte_data[i * 2 + 1];
    }
    if (!off_view(cpu, v, 3)) return;
    cpu->gpr[REG_V0] = 1;
    s_culled[0]++;
}
/* 0x8002312C beq a0,zr: one of the four pieces (piece_off); a0 = 0 drops it. */
static void cull_quad(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_cull_old || !cpu->gpr[REG_A0]) return;
    if (!piece_off(cpu)) return;
    cpu->gpr[REG_A0] = 0;
    s_culled[1]++;
}

static int command(const char* args, char* reply, int cap) {
    if (args && !strcmp(args, "reset")) s_tested = s_kept = s_refaced = s_splits = s_mark_cuts = s_top_quads = s_top_tris = s_culled[0] = s_culled[1] = s_culled[2] = s_culled[3] = 0;
    return snprintf(reply, (size_t)cap, "{\"keep\":%d,\"tested\":%llu,\"kept\":%llu,\"refaced\":%llu,\"splits\":%llu,\"marks\":%llu,\"top_quads\":%u,\"top_tris\":%u,\"culled\":[%llu,%llu,%llu,%llu],\"view\":%u}", s_keep,
                    (unsigned long long)s_tested, (unsigned long long)s_kept, (unsigned long long)s_refaced, (unsigned long long)s_splits,
                    (unsigned long long)s_mark_cuts, s_top_quads, s_top_tris,
                    (unsigned long long)s_culled[0], (unsigned long long)s_culled[1], (unsigned long long)s_culled[2], (unsigned long long)s_culled[3], s_cull_view);
}

PSX_MOD_CONSTRUCTOR(pc_register_road) {
    const char *k = getenv("PC_ROAD_KEEP"), *p = getenv("PC_ROAD_SPLIT"), *f = getenv("PC_ROAD_FACE");
    if (k) s_keep = k[0] != '0';
    const char* m = getenv("PC_MARKS");
    if (m) s_marks = m[0] != '0';
    const char* o = getenv("PC_POOL");
    if (o) s_pool = o[0] != '0';
    const char* u = getenv("PC_ROAD_CULL");
    if (u) s_cull = u[0] != '0';
    if (p) s_split = p[0] != '0';
    if (f) s_face = f[0] != '0';
    (void)psx_mod_register_command("pc_road", command);
    (void)psx_mod_register_instruction_plugin(ID, 0x80024218u, 0x10A00006u, keep_quad); /* beq a1,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80024EE4u, 0x10A0000Au, keep_quad); /* beq a1,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80023E58u, 0x184000F6u, face_quad);   /* blez v0 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80022F04u, 0x14880006u, depth_test);  /* bne a0,t0 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80023048u, 0x14880006u, depth_test);  /* bne a0,t0 */
    (void)psx_mod_register_instruction_plugin(ID, 0x800232C4u, 0x28420002u, split_again); /* slti v0,v0,2 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80045E38u, 0x03A01021u, stack_switch); /* addu v0,sp,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x800226B8u, 0x27BDFF08u, split_entry); /* addiu sp,-0xF8 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80036F40u, 0x4A280030u, mark_rtpt); /* RTPT */
    (void)psx_mod_register_instruction_plugin(ID, 0x80036FE8u, 0x4A180001u, mark_rtps); /* RTPS */
    (void)psx_mod_register_instruction_plugin(ID, 0x800234B8u, 0x3C03800Du, split_return); /* lui v1,0x800D */
    (void)psx_mod_register_instruction_plugin(ID, 0x800228A4u, 0x3C05800Au, pool_quad); /* lui a1,0x800A */
    (void)psx_mod_register_instruction_plugin(ID, 0x80023504u, 0x8FA900B8u, pool_quad); /* lw t1,0xB8(sp) */
    (void)psx_mod_register_instruction_plugin(ID, 0x800228F8u, 0x92830025u, pool_tri);  /* lbu v1,0x25(s4) */
    (void)psx_mod_register_instruction_plugin(ID, 0x800231C4u, 0x284202BBu, pool_take); /* slti v0,v0,699 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80022ADCu, 0x2842009Fu, pool_take); /* slti v0,v0,159 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80022ABCu, 0x1440006Bu, cull_tri);  /* bne v0,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80024AC8u, 0x14400010u, cull_whole); /* bne v0,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002312Cu, 0x10800060u, cull_quad); /* beq a0,zr */
}
