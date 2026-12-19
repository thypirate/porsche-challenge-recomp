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
 * TV-camera views (the attract demo; 0x8003A47C, called from 0x8002D324) build their own segment list instead
 * (0x8003A084 -> 0x80039BD4, list *0x800CC3DC, count 0x800CAC84, sized for every segment of the track): from the
 * camera's segment, up to 6 steps per direction (5 in one mode), stopping early where the camera cannot see. The
 * visible list (0x8009C844) stays empty there, so neither the walk nor the depth hooks above ran: the demo kept the
 * original view (observed 2026-12-17: demo list 9 segments typical, 13 max, over 30 s). "Far" raises the step limit
 * to PC_DEMO_WALK and halves the depth scale at the TV view's start too. The list is filled into the same 24-slot
 * cache, nearest segment first, one per frame.
 *
 * Car detail. The car draw (0x80027914) skips the lights and some parts beyond 2000 units (distance squared
 * compared with 4,000,000 at 0x80027B50) and the wheels beyond ~3162 units (10,000,000 at 0x80027B5C). "Full"
 * lifts both limits, so every drawn car keeps its wheels and lights at any distance.
 *
 * Car models. A car's polygons are prebuilt packets, one copy per display buffer, so a car model in memory can draw
 * only one car per frame. At track load (0x80026D3C) the game copies its two templates (level 0 full, level 1 low,
 * slot 0 of each) into per-frame slots: 0x800D4DE4 + level * 0x1D0 + slot * 0x74, 4 slots per level. The copy count
 * per level is the per-frame cap, 0x8005D3FC + players * 8 + level * 4: one player 1 full + 3 low, two players 2 + 2.
 * The car draw (0x80027914) takes the car's requested level (word 0x800CB088 + car * 0x138 + view * 4, by
 * distance), falls back to level 1 when the level-0 slots are used up, and skips the car when level 1 is used up
 * too: with 5 or more cars in view one is not drawn. Copies come from the game's bump heap (0x8003FAC8, low pointer
 * 0x8005E9B8), which has about 20 KB left in a race, so more copies need the 8 MB RAM package.
 * "Full" (one player, 8 MB active): the level-0 allocation makes 8 slots (indices 1..7 run on into the level-1
 * slots, 4 * 0x74 = 0x1D0), all copies of the full template, allocated above 2 MB (0x80200000 up) by swapping the
 * heap pointer around each copy; level 1 makes none. Every car then asks for level 0 and the level-0 cap follows the
 * slots that hold such a copy, so all 7 cars draw with the full model. The time trial ghost is drawn from its own
 * fixed slot (level-1 slot 1, made translucent by 0x80029F38) and keeps the game's choice of level. The draw checks
 * the slots in RAM, not a host flag, so a savestate from either setting draws correctly.
 *
 * Both options are on ("far", "full") by default; "original" restores the game's own behaviour. PC_VIEW=<segments> and PC_CAR_DETAIL=1/0 override the launcher
 * for a test run. Debug: mod_cmd pc_detail [stats | reset].
 * Addresses: SCUS-94187 CAR.EXE; scratchpad.md "Feature 2 research" (local). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_memory.h"
#include "mod_plugins.h"
#include "pgxp.h"

#define ID "pc.detail"

#define PC_PLAYERS    0x800D4977u /* u8: 1 or 2 */
#define PC_WALK_DEPTH 0x8005D2C8u /* s32: recursion depth of the segment walk (1 = main walk) */
#define PC_LIST_COUNT 0x8005D2C4u /* s32: entries in the visible segment list */
#define PC_LIST_LIMIT 28          /* of 30 list entries: overflow guard only (a walk adds at most 1 past it) */
#define PC_VIEW_FAR   18          /* segments ahead in "far" (original: the track's own 2..12, capped at 10) */
#define PC_BACK_FAR   5           /* segments kept unpacked behind in "far" (original 10) */
#define PC_WANT_DEPTH 0x8005D910u /* s32: recursion depth of the unpack-list walk */
#define PC_TRAVEL_DIR 0x8009C820u /* s32: 1 or 2, the car's direction along the track (set by the draw list) */
#define PC_DEMO_WALK  10          /* TV-camera walk steps per direction in "far" (original 6, or 5) */

#define PC_HEAP_LOW   0x8005E9B8u /* u32: the game's bump heap pointer (0x8003FAC8 allocates from it) */
#define PC_SLOT_BASE  0x800D4DE4u /* car model slots: + level * 0x1D0 + slot * 0x74 */
#define PC_SLOT_SIZE  0x74u
#define PC_SLOTS_FULL 8u          /* level 0 slots 0..3 then level 1 slots 0..3, all full copies */
#define PC_EXT_BASE   0x80200000u /* car copies above retail RAM (8 MB RAM package) */
#define PC_EXT_END    0x80800000u

#define ZSF3_ORIG 0x155u
#define ZSF4_ORIG 0x100u

#define REG_V0 2
#define REG_V1 3
#define REG_A1 5
#define REG_T1 9
#define REG_S0 16
#define REG_S1 17
#define REG_S3 19
#define REG_S4 20
#define REG_S6 22
#define REG_SP 29

int psx_ram_8mb_active(void); /* runtime (psx_memory.h) */

static int s_view;        /* 0: original, else segments ahead (one player) */
static int s_back = PC_BACK_FAR;
static int s_zsf_half = 1; /* PC_VIEW_ZSF=0 keeps the original depth scale (test) */
static int s_car_full;    /* 1: wheels and lights at any distance */
/* Close-up cars sort by true depth (Full car detail). In the start close-ups every face of a car and its driver is
 * nearer than the depth buffer's cutoff (SZ 1024, PSX_PGXP_DEPTH_NEAR), so they keep the game's painter order: the
 * game sorts a car's faces coarsely, and the countdown close-up (Stuttgart, race tick 78) shows another car's number
 * plate over the front wheel and the headrest over the driver's face, in the game's own frames and in 4:3 too. The
 * vertex stores of the car renderers and the driver renderer are marked (pc_scene.c, pc_car_depth_note), and marked
 * triangles depth test among themselves at any distance (selective depth). PC_CAR_DEPTH=0 keeps painter order. */
static int s_car_depth = 1;
int pc_detail_car_depth(void) { return s_car_full && s_car_depth; }
static uint64_t s_walks, s_raised, s_stopped, s_car_lifts, s_list_max;
static int s_alloc_full;          /* this track load makes full copies for every slot */
static uint32_t s_ext = PC_EXT_BASE, s_heap_saved;
static int s_swapped;
static uint64_t s_copies, s_forced, s_extra;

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

/* 0x80039C44 andi s1,s0,0xFFFF: TV-camera walk (0x80039BD4) after its step limit is stored at sp+40. */
static uint64_t s_demo_walks;
static void demo_walk(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_view || rd8(PC_PLAYERS) != 1) return;
    const uint32_t at = cpu->gpr[REG_SP] + 40u;
    if ((int32_t)rd32(at) < PC_DEMO_WALK && (int32_t)rd32(at) > 0) psx_mod_write_word(at, PC_DEMO_WALK);
    s_demo_walks++;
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

static int in_ext(uint32_t p) { return p >= PC_EXT_BASE && p < PC_EXT_END; }
static void wr32(uint32_t a, uint32_t v) { psx_mod_write_word(a, v); }

/* 0x80026D3C addu $s3,$zr,$zr: start of the slot allocation (level loop, $s3 = level). */
static void alloc_begin(struct CPUState* cpu, uint32_t a) {
    (void)cpu;
    (void)a;
    s_alloc_full = s_car_full && psx_ram_8mb_active() && rd8(PC_PLAYERS) == 1;
    s_ext = PC_EXT_BASE;
    s_swapped = 0;
}
/* 0x80026DC8 slt $v0,$s1,$s0: $s0 = slots to fill for level $s3 (slot 0 is the template itself). */
static void alloc_count(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_alloc_full) return;
    cpu->gpr[REG_S0] = cpu->gpr[REG_S3] == 0 ? PC_SLOTS_FULL : 1u;
}
/* 0x80026DD8 jal 0x80026A48 (copy the template into slot $s1) and 0x80026DE0, where it returns: the copy's
 * allocations go to the area above 2 MB. */
static void copy_call(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_alloc_full || cpu->gpr[REG_S3] != 0) return;
    s_heap_saved = rd32(PC_HEAP_LOW);
    wr32(PC_HEAP_LOW, s_ext);
    s_swapped = 1;
}
static void copy_ret(struct CPUState* cpu, uint32_t a) {
    (void)cpu;
    (void)a;
    if (!s_swapped) return;
    s_ext = rd32(PC_HEAP_LOW);
    wr32(PC_HEAP_LOW, s_heap_saved);
    s_swapped = 0;
    s_copies++;
}

/* Slot n of the level-0 run holds a full copy above 2 MB (made by "full" at this track's load). */
static int full_slot(uint32_t n) {
    return n < PC_SLOTS_FULL && in_ext(rd32(PC_SLOT_BASE + n * PC_SLOT_SIZE));
}
static int models_on(void) { return s_car_full && rd8(PC_PLAYERS) == 1 && full_slot(1); }

/* 0x80027A60 bne $t1,$zr: $t1 = the car's requested level; [$sp+0x68] = 1 for the time trial ghost (fixed slot). */
static void draw_level(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!cpu->gpr[REG_T1] || !models_on() || rd32(cpu->gpr[REG_SP] + 0x68u)) return;
    cpu->gpr[REG_T1] = 0;
    s_forced++;
}
/* 0x80027A8C slt $v1,$v1,$v0: $v1 = level-0 slots used this frame, $v0 = the cap. */
static void draw_cap(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const uint32_t used = cpu->gpr[REG_V1];
    if ((int32_t)used < (int32_t)cpu->gpr[REG_V0] || !models_on() || !full_slot(used)) return;
    cpu->gpr[REG_V0] = used + 1u;
    s_extra++;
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
    e = getenv("PC_CAR_DEPTH");
    s_car_depth = !(e && *e == '0');
    psx_mod_set_selective_depth(s_car_full && s_car_depth);
}

static void activate(void) {
    read_options();
    /* Precise culling: the car draw culls back faces with NCLIP on the integer SXY. On a full model far away
     * (Alpine grid, race tick 220: the car ahead about 35 px wide) faces of the inside and the deck that are edge-on
     * on the PS1 grid pass that test, and the depth buffer cannot hide them (the body's faces there are culled the
     * same way): black stripes and broken tail lights across the rear, in the game's own frames, with the depth
     * buffer, the far depth scale and perspective texturing each off as well. NCLIP on the exact positions removes
     * them. The game itself draws the low model that far, so the original setting never showed it. The runtime arms
     * it only with geometry correction and never in netplay; PSX_PGXP_CULLING=0 turns it off for A/B runs (as in
     * the Syphon Filter ports' character geometry). */
    pgxp_mod_request(1, 0, 1);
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
        s_walks = s_raised = s_stopped = s_car_lifts = s_list_max = s_demo_walks = 0;
        s_copies = s_forced = s_extra = 0;
        return snprintf(reply, (size_t)cap, "{\"reset\":1}");
    }
    return snprintf(reply, (size_t)cap,
                    "{\"view\":%d,\"car_full\":%d,\"walks\":%llu,\"raised\":%llu,\"stopped\":%llu,\"list_max\":%llu,"
                    "\"car_lifts\":%llu,\"ram8\":%d,\"models\":%d,\"copies\":%llu,\"ext_used\":%u,\"forced\":%llu,"
                    "\"extra\":%llu,\"demo_walks\":%llu}",
                    s_view, s_car_full, (unsigned long long)s_walks, (unsigned long long)s_raised,
                    (unsigned long long)s_stopped, (unsigned long long)s_list_max, (unsigned long long)s_car_lifts, psx_ram_8mb_active(), models_on(),
                    (unsigned long long)s_copies, (unsigned)(s_ext - PC_EXT_BASE), (unsigned long long)s_forced,
                    (unsigned long long)s_extra, (unsigned long long)s_demo_walks);
}

PSX_MOD_CONSTRUCTOR(pc_register_detail) {
    (void)psx_mod_register_command("pc_detail", command);
    (void)psx_mod_register_activation_plugin(ID, activate);
    (void)psx_mod_register_option_changed_plugin(ID, option_changed);
    (void)psx_mod_register_instruction_plugin(ID, 0x80021CF8u, 0x1280004Fu, walk_start); /* beq s4,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80021E2Cu, 0x0274102Au, walk_step);  /* slt v0,s3,s4 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80021FDCu, 0x27BDFFC8u, view_start); /* addiu sp,-0x38 */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002BDA8u, 0x1AC0004Eu, want_start); /* blez s6 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80039C44u, 0x3211FFFFu, demo_walk);  /* andi s1,s0,0xFFFF */
    (void)psx_mod_register_instruction_plugin(ID, 0x8003A47Cu, 0x27BDFFE0u, view_start); /* TV view: addiu sp,-0x20 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027B50u, 0x006A502Au, car_parts);  /* slt t2,v1,t2 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027B5Cu, 0x00AA502Au, car_wheels); /* slt t2,a1,t2 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80026D3Cu, 0x00009821u, alloc_begin); /* addu s3,zr,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80026DC8u, 0x0230102Au, alloc_count); /* slt v0,s1,s0 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80026DD8u, 0x0C009A92u, copy_call);   /* jal 0x80026A48 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80026DE0u, 0x26310001u, copy_ret);    /* addiu s1,s1,1 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027A60u, 0x1520000Eu, draw_level);  /* bne t1,zr */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027A8Cu, 0x0062182Au, draw_cap);    /* slt v1,v1,v0 */
}
