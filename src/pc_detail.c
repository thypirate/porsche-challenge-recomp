/* Porsche Challenge: view distance and car detail (pc.enhancement.detail).
 *
 * Track view distance. Each frame the race builds a list of visible track segments (0x80021FDC): from the car's
 * segment it walks forward along the track graph (0x80021BCC). The walk length is the segment's own view length
 * (a byte in the track data, 2..12 on the four tracks), capped at 10 for one player and 4 for two players
 * (0x80021C6C..0x80021CC8). The length is in $s4 when the walk starts (0x80021CF8). "Far" raises it for one
 * player. Segments are drawn only from a 24-slot decompression cache (0x800CAC7C, 0x8002C210), filled one segment
 * per frame (0x8002C288) from an unpack list that walks 10 segments in both directions (0x8002BD10); "far" also
 * lengthens that walk ahead and shortens it behind (want_start). The visible list has 30 entries (0x8009C844, count
 * 0x8005D2C4); the walk stops at PC_LIST_LIMIT as an overflow guard (originally at most 12-13 are used).
 *
 * Depth. The track renderers (0x80020B54 and kin) drop every polygon whose ordering-table index, the GTE's average
 * depth OTZ >> 2, reaches the table length (lh 0x800D4704 - 30): with InitGeom's ZSF3 0x155 / ZSF4 0x100
 * (0x8004C0D4) that cuts the scene near depth 32,000, while the GTE saturates only at 65,535. "Far" halves ZSF3 and
 * ZSF4 at the start of every race view (0x80021FDC), so the same table holds twice the depth.
 *
 * Car detail. The car draw (0x80027914) skips the lights and some parts beyond 2000 units (distance squared
 * compared with 4,000,000 at 0x80027B50) and the wheels beyond ~3162 units (10,000,000 at 0x80027B5C). "Full"
 * lifts both limits, so every drawn car keeps its wheels and lights at any distance.
 *
 * Both options are off ("original") by default. PC_VIEW=<segments> and PC_CAR_DETAIL=1/0 override the launcher
 * for a test run. Debug: mod_cmd pc_detail [stats | reset].
 * Addresses: SCUS-94187 CAR.EXE; scratchpad.md "Feature 2 research" (local). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_memory.h"
#include "mod_plugins.h"

#define ID "pc.detail"

#define PC_PLAYERS    0x800D4977u /* u8: 1 or 2 */
#define PC_WALK_DEPTH 0x8005D2C8u /* s32: recursion depth of the segment walk (1 = main walk) */
#define PC_LIST_COUNT 0x8005D2C4u /* s32: entries in the visible segment list */
#define PC_LIST_LIMIT 28          /* of 30 list entries: overflow guard only (a walk adds at most 1 past it) */
#define PC_VIEW_FAR   18          /* segments ahead in "far" (original: the track's own 2..12, capped at 10) */
#define PC_BACK_FAR   5           /* segments kept unpacked behind in "far" (original 10) */
#define PC_WANT_DEPTH 0x8005D910u /* s32: recursion depth of the unpack-list walk */
#define PC_TRAVEL_DIR 0x8009C820u /* s32: 1 or 2, the car's direction along the track (set by the draw list) */

#define ZSF3_ORIG 0x155u
#define ZSF4_ORIG 0x100u

#define REG_V1 3
#define REG_A1 5
#define REG_S3 19
#define REG_S4 20
#define REG_S6 22

static int s_view;        /* 0: original, else segments ahead (one player) */
static int s_back = PC_BACK_FAR;
static int s_zsf_half = 1; /* PC_VIEW_ZSF=0 keeps the original depth scale (test) */
static int s_car_full;    /* 1: wheels and lights at any distance */
static uint64_t s_walks, s_raised, s_stopped, s_car_lifts, s_list_max;

static uint32_t rd8(uint32_t a) { return (psx_mod_read_word(a & ~3u) >> ((a & 3u) * 8)) & 0xFFu; }
static uint32_t rd32(uint32_t a) { return psx_mod_read_word(a); }

/* 0x80021CF8 beq $s4,$zr: $s4 = this walk's length. */
static void walk_start(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_view || rd8(PC_PLAYERS) != 1 || rd32(PC_WALK_DEPTH) != 1) return;
    s_walks++;
    if ((int32_t)cpu->gpr[REG_S4] < s_view) {
        cpu->gpr[REG_S4] = (uint32_t)s_view;
        s_raised++;
    }
}

/* 0x80021FDC: entry of the race view's track draw (first instruction addiu sp). */
static void view_start(struct CPUState* cpu, uint32_t a) {
    (void)a;
    static int set; /* 1 while the halved scale is in place (restored once when "far" is turned off) */
    const int far = s_view && s_zsf_half;
    if (!far && !set) return; /* original: the game's own values, untouched */
    gte_write_ctrl(cpu, 29, far ? ZSF3_ORIG / 2u : ZSF3_ORIG);
    gte_write_ctrl(cpu, 30, far ? ZSF4_ORIG / 2u : ZSF4_ORIG);
    set = far;
}

/* 0x8002BDA8 blez $s6: $s6 = length of an unpack-list walk (0x8002BD10, from 0x8002BF34: travel directions 1/2
 * times branches 4/8, all 10 long in one player). Only listed segments get one of the 24 cache slots, so "far" walks
 * further in the travel direction and keeps fewer segments behind to stay inside the cache. $s4 = the walk's
 * direction and branch bits. */
static void want_start(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_view || rd8(PC_PLAYERS) != 1 || rd32(PC_WANT_DEPTH) != 1) return;
    const uint32_t dir = rd32(PC_TRAVEL_DIR);
    if (((cpu->gpr[REG_S4] ^ dir) & 1u) == 0) {
        if ((int32_t)cpu->gpr[REG_S6] < s_view) cpu->gpr[REG_S6] = (uint32_t)s_view;
    } else if ((int32_t)cpu->gpr[REG_S6] > s_back) {
        cpu->gpr[REG_S6] = (uint32_t)s_back;
    }
}

/* 0x80021E2C slt $v0,$s3,$s4: loop test of the walk; $s3 = steps taken. */
static void walk_step(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const int32_t n = (int32_t)rd32(PC_LIST_COUNT);
    if ((uint64_t)n > s_list_max) s_list_max = (uint64_t)n;
    if (!s_view) return;
    if (n >= PC_LIST_LIMIT && (int32_t)cpu->gpr[REG_S3] < (int32_t)cpu->gpr[REG_S4]) {
        cpu->gpr[REG_S3] = cpu->gpr[REG_S4]; /* end this walk */
        s_stopped++;
    }
}

/* 0x80027B50 slt $t2,$v1,$t2 (v1 = 4,000,000) and 0x80027B5C slt $t2,$a1,$t2 (a1 = 10,000,000). */
static void car_parts(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_car_full) return;
    cpu->gpr[REG_V1] = 0x7FFFFFFFu;
    s_car_lifts++;
}
static void car_wheels(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_car_full) return;
    cpu->gpr[REG_A1] = 0x7FFFFFFFu;
}

static void read_options(void) {
    char v[32];
    s_view = 0;
    if (psx_mod_current_option_value("view_distance", v, sizeof v) && !strcmp(v, "far")) s_view = PC_VIEW_FAR;
    const char* e = getenv("PC_VIEW");
    if (e && *e) s_view = atoi(e);
    if (s_view < 0) s_view = 0;
    if (s_view > 30) s_view = 30;
    e = getenv("PC_VIEW_BACK");
    s_back = e && *e ? atoi(e) : PC_BACK_FAR;
    e = getenv("PC_VIEW_ZSF");
    s_zsf_half = !(e && *e == '0');
    s_car_full = psx_mod_current_option_value("car_detail", v, sizeof v) && !strcmp(v, "full");
    e = getenv("PC_CAR_DETAIL");
    if (e && *e) s_car_full = *e == '1';
}

static void activate(void) {
    read_options();
    fprintf(stdout, "pc: detail: view %d segments ahead%s, car detail %s\n", s_view, s_view ? "" : " (original)",
            s_car_full ? "full" : "original");
    fflush(stdout);
}
static int option_changed(const char* option_id, const char* value) {
    (void)option_id;
    (void)value;
    read_options();
    return 1;
}

static int command(const char* args, char* reply, int cap) {
    if (args && !strcmp(args, "reset")) {
        s_walks = s_raised = s_stopped = s_car_lifts = s_list_max = 0;
        return snprintf(reply, (size_t)cap, "{\"reset\":1}");
    }
    return snprintf(reply, (size_t)cap,
                    "{\"view\":%d,\"car_full\":%d,\"walks\":%llu,\"raised\":%llu,\"stopped\":%llu,\"list_max\":%llu,"
                    "\"car_lifts\":%llu}",
                    s_view, s_car_full, (unsigned long long)s_walks, (unsigned long long)s_raised,
                    (unsigned long long)s_stopped, (unsigned long long)s_list_max, (unsigned long long)s_car_lifts);
}

PSX_MOD_CONSTRUCTOR(pc_register_detail) {
    (void)psx_mod_register_command("pc_detail", command);
    (void)psx_mod_register_activation_plugin(ID, activate);
    (void)psx_mod_register_option_changed_plugin(ID, option_changed);
    (void)psx_mod_register_instruction_plugin(ID, 0x80021CF8u, 0x1280004Fu, walk_start); /* beq s4,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80021E2Cu, 0x0274102Au, walk_step);  /* slt v0,s3,s4 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80021FDCu, 0x27BDFFC8u, view_start); /* addiu sp,-0x38 */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002BDA8u, 0x1AC0004Eu, want_start); /* blez s6 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027B50u, 0x006A502Au, car_parts);  /* slt t2,v1,t2 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027B5Cu, 0x00AA502Au, car_wheels); /* slt t2,a1,t2 */
}
