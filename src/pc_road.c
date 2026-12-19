/* Porsche Challenge: no gaps in the road next to the car.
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
 * then draws it, and splits a piece that still crosses the camera plane once more than it used to. */
#include "cpu_state.h"
#include "mod_plugins.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ID "pc.detail"
#define REG_V0 2
#define REG_A0 4
#define REG_A1 5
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
static Corner corner(const struct CPUState* cpu, uint32_t v) {
    const uint32_t* c = cpu->gte_ctrl;
    const int64_t x = (int16_t)psx_mod_read_half(v), y = (int16_t)psx_mod_read_half(v + 2u),
                  z = (int16_t)psx_mod_read_half(v + 4u);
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
    if (psx_mod_read_word(PC_SPLIT_DEPTH) != 2 || !in_spad(cpu->gpr[REG_SP])) return;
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
    if (!s_split || cpu->gpr[REG_V0] != 2 || (in_spad(sp) && !s_main_sp)) return;
    if (corner(cpu, psx_mod_read_word(sp + 0xA0u)).z <= 0 && corner(cpu, cpu->gpr[REG_S8]).z <= 0 &&
        corner(cpu, cpu->gpr[REG_S7]).z <= 0 && corner(cpu, psx_mod_read_word(sp + 0xA8u)).z <= 0) return;
    cpu->gpr[REG_V0] = 1;
    s_splits++;
}

static int command(const char* args, char* reply, int cap) {
    if (args && !strcmp(args, "reset")) s_tested = s_kept = s_refaced = s_splits = 0;
    return snprintf(reply, (size_t)cap, "{\"keep\":%d,\"tested\":%llu,\"kept\":%llu,\"refaced\":%llu,\"splits\":%llu}", s_keep,
                    (unsigned long long)s_tested, (unsigned long long)s_kept, (unsigned long long)s_refaced, (unsigned long long)s_splits);
}

PSX_MOD_CONSTRUCTOR(pc_register_road) {
    const char *k = getenv("PC_ROAD_KEEP"), *p = getenv("PC_ROAD_SPLIT"), *f = getenv("PC_ROAD_FACE");
    if (k) s_keep = k[0] != '0';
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
    (void)psx_mod_register_instruction_plugin(ID, 0x800234B8u, 0x3C03800Du, split_return); /* lui v1,0x800D */
}
