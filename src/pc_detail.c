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
 * Close-up path. The renderers skip a face when a corner is nearer than half the projection distance H (the GTE's
 * FLAG). For a low-level car nearer than 200 units, or the view's own car, the game sets [$sp+0x70] (0x80027AD4..
 * 0x80027B88) and draws with the matrix and H halved (0x800277F8: 512 -> 256), so faces survive to half that distance.
 * A level-0 car never gets the flag, as the game only draws its first car so. Every car at level 0 skipped the path,
 * and a car passing the camera was torn open (demo, recording 2026-12-19 18-21 at 2.2 s). Cars whose level "full"
 * raised take the game's own test at 0x80027B90 (close_up).
 *
 * Closed bodies. Even there a face with one corner nearer than the limit was left out whole, and for a few frames a car
 * passing right beside the camera missed a wing or a door (the original does the same). In the car and driver renderers
 * a corner that near now moves straight forward to the limit before it is projected (near_rtpt, near_rtps), when the
 * face has another corner in front of it. Every face takes the same point for a shared corner, so the body stays closed.
 * Not while the camera is inside the car's outline (near_inside): the countdown camera moves through a car (USA, "2"),
 * and the faces the game leaves out there would cover the view.
 *
 * Steady cars after the finish. Once the race is over the cars' tilt and their place in the view round by a step from
 * frame to frame, and in the close results views the car shook by a screen row (headlights and wheel arches flickered;
 * recording 2026-12-22 14-20-47). The draw takes a running mean of both (steady_in, steady_shift); PC_CAR_STEADY=0 turns
 * it off for a test run.
 *
 * Both options are on ("far", "full") by default; "original" restores the game's own behaviour. PC_VIEW=<segments> and PC_CAR_DETAIL=1/0 override the launcher
 * for a test run. Debug: mod_cmd pc_detail [stats | reset].
 * Addresses: SCUS-94187 CAR.EXE; scratchpad.md "Feature 2 research" (local). */

#include <math.h>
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
#define REG_S5 21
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
 * triangles depth test among themselves at any distance (selective depth). The headrest hoop is a semi-transparent
 * cutout (GP0 0x3E) drawn after the head, so see-through car faces are tested too, without writing depth (2).
 * PC_CAR_DEPTH=0 keeps painter order. */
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
static int s_raised_level; /* this car would have drawn at level 1 */
static uint64_t s_close;
static int models_on(void) { return s_car_full && rd8(PC_PLAYERS) == 1 && full_slot(1); }

/* 0x80027A60 bne $t1,$zr: $t1 = the car's requested level; [$sp+0x68] = 1 for the time trial ghost (fixed slot). */
static void draw_level(struct CPUState* cpu, uint32_t a) {
    (void)a;
    s_raised_level = 0;
    if (!cpu->gpr[REG_T1] || !models_on() || rd32(cpu->gpr[REG_SP] + 0x68u)) return;
    cpu->gpr[REG_T1] = 0;
    s_raised_level = 1;
    s_forced++;
}
/* 0x80027A8C slt $v1,$v1,$v0: $v1 = level-0 slots used this frame, $v0 = the cap. */
static void draw_cap(struct CPUState* cpu, uint32_t a) {
    (void)a;
    const uint32_t used = cpu->gpr[REG_V1];
    if ((int32_t)used < (int32_t)cpu->gpr[REG_V0] || !models_on() || !full_slot(used)) return;
    cpu->gpr[REG_V0] = used + 1u;
    s_raised_level = 1;
    s_extra++;
}
/* 0x80027B90 lw $t2,0x68($sp): both levels meet here; $s5 = the car, [$sp+0xB8] = the view's own car, [$sp+0x70] = the
 * close-up flag. The distance is the game's: the car's position (s16 x, z at 0x800D9224, 0x800D9228, 0x94 apart)
 * from the camera's (0x800CC610, 0x800CC614), squared, up to 39,999. */
static int32_t rds16(uint32_t a) { return (int16_t)(rd32(a & ~3u) >> ((a & 2u) * 8)); }
static void close_up(struct CPUState* cpu, uint32_t a) {
    (void)a;
    if (!s_raised_level || cpu->gpr[REG_T1]) return;
    s_raised_level = 0;
    const uint32_t car = cpu->gpr[REG_S5], sp = cpu->gpr[REG_SP];
    if (car >= 8u) return;
    const int64_t dx = rds16(0x800D9224u + car * 0x94u) - rds16(0x800CC610u);
    const int64_t dz = rds16(0x800D9228u + car * 0x94u) - rds16(0x800CC614u);
    if (car != rd32(sp + 0xB8u) && dx * dx + dz * dz > 39999) return;
    wr32(sp + 0x70u, 1u);
    s_close++;
}

/* Steady cars once the race is over. The car's rotation (3x3 s16 at 0x800D9A6C, 0x278 apart) holds its pitch and roll
 * in whole angle steps (1/4096 turn), and after the finish they flick 1 to 3 steps from frame to frame as the car rolls
 * on: in the close results orbit the whole car shakes by a screen row. The car draw builds the car's view matrix from it
 * in 0x8001F8E8 (camera matrix times the car's rotation, 0x80027DBC); for that call only, the rotation is a running mean
 * of the game's (a quarter of each new frame), and the game's own words go back when the call returns (0x80027DC4).
 * Game state is not changed. A jump of more than 1/16 (a new race, a turn) takes the game's matrix at once. */
#define PC_CAR_ROT   0x800D9A6Cu
#define PC_CAR_ROT_N 0x278u
#define PC_RACE_TICK 0x8009BABCu
#define PC_RACE_PHASE 0x800CC2E8u
#define PC_OVERLAY   0x8005E988u
static int s_steady = 1; /* PC_CAR_STEADY=0 */
typedef struct { uint32_t tick, ttick; int live, tlive; double r[9], t[3]; int32_t held[3]; } Steady;
static Steady s_st[8];
static uint32_t s_st_at, s_st_raw[5];
static uint32_t s_st_cur = 8u; /* the car being drawn, from 0x80027DBC to 0x8002827C */
static int s_st_body;          /* its body has not been projected yet */
static uint64_t s_steadied;
static int race_over(Steady* st) {
    if (rd32(PC_OVERLAY) == 2u && (int8_t)rd8(PC_RACE_PHASE) == -1) return 1;
    st->live = st->tlive = 0;
    return 0;
}
/* Put the running mean in place of the car's rotation for one call (s_st_at, s_st_raw: the game's own words). */
static void steady_swap(uint32_t car) {
    Steady* st = &s_st[car];
    const uint32_t at = PC_CAR_ROT + car * PC_CAR_ROT_N, tick = rd32(PC_RACE_TICK);
    uint32_t raw[5];
    double m[9];
    for (int i = 0; i < 5; i++) raw[i] = rd32(at + 4u * (uint32_t)i);
    for (int k = 0; k < 9; k++) m[k] = (int16_t)(raw[k >> 1] >> ((k & 1) * 16));
    double far = 0;
    for (int k = 0; k < 9; k++) far = fmax(far, fabs(m[k] - st->r[k]));
    if (!st->live || tick - st->tick > 2u || far > 256.0) {
        memcpy(st->r, m, sizeof m);
        st->live = 1;
        st->tick = tick;
        return; /* the game's own matrix */
    }
    if (tick != st->tick) { /* once per game frame, however often the car is drawn */
        for (int k = 0; k < 9; k++) st->r[k] += 0.25 * (m[k] - st->r[k]);
        st->tick = tick;
    }
    double o[9]; /* rows made orthonormal again, scaled to 4096 */
    memcpy(o, st->r, sizeof o);
    for (int r = 0; r < 3; r++) {
        double* v = o + r * 3;
        for (int q = 0; q < r; q++) {
            const double* u = o + q * 3;
            const double d = v[0] * u[0] + v[1] * u[1] + v[2] * u[2];
            for (int k = 0; k < 3; k++) v[k] -= d * u[k];
        }
        const double n = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (n < 1.0) return;
        for (int k = 0; k < 3; k++) v[k] /= n;
    }
    uint32_t w[5];
    memcpy(w, raw, sizeof w);
    for (int k = 0; k < 9; k++) {
        const uint32_t h = (uint16_t)(int16_t)lrint(o[k] * 4096.0), sh = (uint32_t)(k & 1) * 16u;
        w[k >> 1] = (w[k >> 1] & ~(0xFFFFu << sh)) | (h << sh);
    }
    for (int i = 0; i < 5; i++) wr32(at + 4u * (uint32_t)i, w[i]);
    memcpy(s_st_raw, raw, sizeof raw);
    s_st_at = at;
    s_steadied++;
}
static void steady_in(struct CPUState* cpu, uint32_t a) { /* 0x80027DBC jal 0x8001F8E8: $s0 = car * 0x278 */
    (void)a;
    s_st_at = 0;
    s_st_cur = 8u;
    const uint32_t car = cpu->gpr[REG_S5];
    if (!s_steady || car >= 8u || cpu->gpr[REG_S0] != car * PC_CAR_ROT_N || !race_over(&s_st[car])) return;
    s_st_cur = car;
    s_st_body = 1;
    steady_swap(car);
}
static void steady_out(struct CPUState* cpu, uint32_t a) { /* 0x80027DC4, where 0x8001F8E8 returns */
    (void)cpu;
    (void)a;
    if (!s_st_at) return;
    for (int i = 0; i < 5; i++) wr32(s_st_at + 4u * (uint32_t)i, s_st_raw[i]);
    s_st_at = 0;
}

/* The car's translation in camera space (whole units: about a screen row each in the close views) rounds either way
 * from frame to frame as well, through the chain of matrices the draw builds. Where the body's first triangle is
 * projected (RTPT 0x80028378, the first one after 0x80027DBC) the translation moves only when its running mean is 3/4
 * of a unit away; the same small offset goes on every matrix the car's draw loads until it ends (0x8002827C), so the
 * wheels, the lights and the driver stay on the body. More than 4 units of change is real motion and is taken at once. */
static int32_t s_st_delta[3], s_st_last[3];
static uint64_t s_st_shifted;
static void steady_end(struct CPUState* cpu, uint32_t a) { /* 0x8002827C lw ra,0xA4(sp): the car draw returns */
    (void)cpu;
    (void)a;
    s_st_cur = 8u;
}
static void steady_shift(struct CPUState* cpu, uint32_t a) { /* before each RTPT / RTPS of the car draw */
    if (s_st_cur >= 8u) return;
    uint32_t* tr = cpu->gte_ctrl + 5;
    if (s_st_body) {
        if (a != 0x80028378u) return;
        s_st_body = 0;
        Steady* st = &s_st[s_st_cur];
        const uint32_t tick = rd32(PC_RACE_TICK);
        double far = 0;
        for (int i = 0; i < 3; i++) far = fmax(far, fabs((int32_t)tr[i] - st->t[i]));
        if (!st->tlive || tick - st->ttick > 2u || far > 4.0) {
            for (int i = 0; i < 3; i++) st->t[i] = st->held[i] = (int32_t)tr[i];
            st->tlive = 1;
        } else if (tick != st->ttick) {
            for (int i = 0; i < 3; i++) {
                st->t[i] += 0.25 * ((int32_t)tr[i] - st->t[i]);
                if (fabs(st->t[i] - st->held[i]) >= 0.75) st->held[i] = (int32_t)lrint(st->t[i]);
            }
        }
        st->ttick = tick;
        for (int i = 0; i < 3; i++) {
            s_st_delta[i] = st->held[i] - (int32_t)tr[i];
            s_st_last[i] = (int32_t)tr[i] + 1; /* differs: shift this matrix */
        }
    }
    if ((int32_t)tr[0] == s_st_last[0] && (int32_t)tr[1] == s_st_last[1] && (int32_t)tr[2] == s_st_last[2]) return;
    for (int i = 0; i < 3; i++) {
        s_st_last[i] = (int32_t)tr[i] + s_st_delta[i];
        tr[i] = (uint32_t)s_st_last[i];
    }
    s_st_shifted++;
}

/* The car's shadow (0x800295B0) is a quad whose corners (x, y, z s16 at car + 0x114 + 8 * corner, a quarter of the
 * world unit: the car's position at car + 0xAC divided by 4) are worked out each frame from the light and rounded
 * one by one. After the finish a corner flicks a unit or two against the car, and the shadow's edge beside the front
 * wheel jumped by several screen rows (the dark wedge). For the projection (0x80029BD8 to the function's end,
 * 0x80029D68) each corner sits at the car's position plus a held running mean of its offset from it, the same hold
 * as the car's own; the game's words go back afterwards. */
#define PC_CAR_BASE 0x800CB088u
#define PC_CAR_SIZE 0x138u
typedef struct { uint32_t tick; int live; double d[12]; double held[12]; } ShadowSt;
static ShadowSt s_sh[8];
static uint32_t s_sh_at, s_sh_raw[8];
static uint64_t s_sh_held;
static void shadow_in(struct CPUState* cpu, uint32_t a) { /* 0x80029BD8 jal 0x8001F3D0: $s3 = the car, $s5 = its number */
    (void)a;
    s_sh_at = 0;
    const uint32_t car = cpu->gpr[REG_S5], base = cpu->gpr[REG_S3];
    if (!s_steady || car >= 8u || base != PC_CAR_BASE + car * PC_CAR_SIZE) return;
    ShadowSt* st = &s_sh[car];
    if (rd32(PC_OVERLAY) != 2u || (int8_t)rd8(PC_RACE_PHASE) != -1) { st->live = 0; return; }
    const uint32_t at = base + 0x114u, tick = rd32(PC_RACE_TICK);
    uint32_t raw[8];
    for (int i = 0; i < 8; i++) raw[i] = rd32(at + 4u * (uint32_t)i);
    double p[3], rel[12], far = 0;
    for (int i = 0; i < 3; i++) p[i] = (int32_t)rd32(base + 0xACu + 4u * (uint32_t)i) / 4.0;
    for (int k = 0; k < 4; k++) {
        rel[k * 3 + 0] = (int16_t)raw[k * 2] - p[0];
        rel[k * 3 + 1] = (int16_t)(raw[k * 2] >> 16) - p[1];
        rel[k * 3 + 2] = (int16_t)raw[k * 2 + 1] - p[2];
    }
    for (int i = 0; i < 12; i++) far = fmax(far, fabs(rel[i] - st->d[i]));
    if (!st->live || tick - st->tick > 2u || far > 4.0) {
        memcpy(st->d, rel, sizeof rel);
        memcpy(st->held, rel, sizeof rel);
        st->live = 1;
        st->tick = tick;
        return;
    }
    if (tick != st->tick) {
        for (int i = 0; i < 12; i++) {
            st->d[i] += 0.25 * (rel[i] - st->d[i]);
            if (fabs(st->d[i] - st->held[i]) >= 0.75) st->held[i] = st->d[i];
        }
        st->tick = tick;
    }
    uint32_t w[8];
    for (int k = 0; k < 4; k++) {
        const uint32_t x = (uint16_t)(int16_t)lrint(p[0] + st->held[k * 3 + 0]);
        const uint32_t y = (uint16_t)(int16_t)lrint(p[1] + st->held[k * 3 + 1]);
        const uint32_t z = (uint16_t)(int16_t)lrint(p[2] + st->held[k * 3 + 2]);
        w[k * 2] = x | y << 16;
        w[k * 2 + 1] = (raw[k * 2 + 1] & 0xFFFF0000u) | z;
    }
    for (int i = 0; i < 8; i++) wr32(at + 4u * (uint32_t)i, w[i]);
    memcpy(s_sh_raw, raw, sizeof raw);
    s_sh_at = at;
    s_sh_held++;
}
static void shadow_out(struct CPUState* cpu, uint32_t a) { /* 0x80029D68 lw ra,0xC4(sp): the shadow is drawn */
    (void)cpu;
    (void)a;
    if (!s_sh_at) return;
    for (int i = 0; i < 8; i++) wr32(s_sh_at + 4u * (uint32_t)i, s_sh_raw[i]);
    s_sh_at = 0;
}

/* Closed bodies (above): RTPT with the corners in V0..V2, RTPS with a quad's fourth in V0. The depth of a corner is row 3
 * of the rotation times the corner plus TRZ; the GTE flags a depth of H / 2 or less. */
#define PC_NEAR_REACH 4096 /* no car is longer: past this depth nothing of it is near */
static int s_near = 1;     /* PC_CAR_NEAR=0 */
static int s_near_face;    /* the quad at hand has a corner in front: its fourth may move too */
static uint64_t s_near_moved;
static int near_limit(const struct CPUState* cpu) { return (uint16_t)cpu->gte_ctrl[26] / 2 + 3; }
static double near_depth(const struct CPUState* cpu, int x, int y, int z) {
    const uint32_t *c = cpu->gte_ctrl;
    return (int32_t)c[7] + ((double)(int16_t)c[3] * x + (double)(int16_t)(c[3] >> 16) * y + (double)(int16_t)c[4] * z) / 4096.0;
}
static double near_vertex(const struct CPUState* cpu, int slot) {
    const uint32_t xy = cpu->gte_data[slot * 2];
    return near_depth(cpu, (int16_t)xy, (int16_t)(xy >> 16), (int16_t)cpu->gte_data[slot * 2 + 1]);
}
static void near_move(struct CPUState* cpu, int slot, double z) {
    const uint32_t *c = cpu->gte_ctrl, xy = cpu->gte_data[slot * 2];
    const double r[3] = {(int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]}; /* the view direction in the car's axes */
    const double n = r[0] * r[0] + r[1] * r[1] + r[2] * r[2];
    if (n <= 0.0) return;
    const double k = (near_limit(cpu) - z) * 4096.0 / n;
    const double v[3] = {(int16_t)xy + k * r[0], (int16_t)(xy >> 16) + k * r[1], (int16_t)cpu->gte_data[slot * 2 + 1] + k * r[2]};
    int o[3];
    for (int i = 0; i < 3; i++) {
        if (v[i] < -32768.0 || v[i] > 32767.0) return;
        o[i] = (int)(v[i] < 0 ? v[i] - 0.5 : v[i] + 0.5);
    }
    cpu->gte_data[slot * 2] = (uint32_t)(uint16_t)o[0] | (uint32_t)(uint16_t)o[1] << 16;
    cpu->gte_data[slot * 2 + 1] = (uint32_t)(int32_t)o[2];
    s_near_moved++;
}
/* Is the camera inside the car's outline, seen from above? The body is drawn first (RTPT 0x80028378), in the car's own
 * axes: x -265..277 along the car, z -112..113 across. The same holds for its wheels, interior and driver, which have
 * axes of their own and follow the body. The rows of the rotation are scaled (the first two by the screen's shape), so
 * each is divided by its own length. */
static int s_near_inside;
static void near_inside(const struct CPUState* cpu) {
    static uint32_t last[8];
    const uint32_t* c = cpu->gte_ctrl;
    if (!memcmp(last, c, sizeof last)) return;
    memcpy(last, c, sizeof last);
    const double r[9] = {(int16_t)c[0], (int16_t)(c[0] >> 16), (int16_t)c[1], (int16_t)(c[1] >> 16), (int16_t)c[2],
                         (int16_t)(c[2] >> 16), (int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]};
    double x = 0, z = 0;
    for (int i = 0; i < 3; i++) {
        const double *q = &r[3 * i], n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
        if (n <= 0.0) return;
        const double t = (int32_t)c[5 + i] * 4096.0 / n;
        x -= q[0] * t;
        z -= q[2] * t;
    }
    /* A little room around the outline. More before the nose and behind the tail: the countdown camera enters the
     * player's car from behind, and there the near limit is twice as far. A car passing beside the camera is not that. */
    const double room = near_limit(cpu) / 3.0;
    s_near_inside = x > -265 - room && x < 277 + room && z > -128 && z < 129;
}
static void near_rtpt(struct CPUState* cpu, uint32_t a) {
    steady_shift(cpu, a);
    s_near_face = 0;
    if (a == 0x80028378u) near_inside(cpu);
    if (!s_near || s_near_inside || !s_car_full || (int32_t)cpu->gte_ctrl[7] > PC_NEAR_REACH) return;
    const int lim = near_limit(cpu);
    double z[3];
    int near = 0, front = 0;
    for (int i = 0; i < 3; i++) {
        z[i] = near_vertex(cpu, i);
        if (z[i] < lim) near |= 1 << i;
        else front = 1;
    }
    /* a quad's fourth corner follows the three in the model: $t1, or $s2 / $a2 in the driver renderer */
    const uint32_t q = a == 0x80028594u || a == 0x80028A78u || a == 0x80028D6Cu || a == 0x8002938Cu ? cpu->gpr[9]
                     : a == 0x8003CE7Cu ? cpu->gpr[18] : a == 0x8003D2D8u ? cpu->gpr[6] : 0u;
    if (q && !front) front = near_depth(cpu, rds16(q + 24u), rds16(q + 26u), rds16(q + 28u)) >= lim;
    s_near_face = front;
    if (!near || !front) return;
    for (int i = 0; i < 3; i++) if (near & 1 << i) near_move(cpu, i, z[i]);
}
static void near_rtps(struct CPUState* cpu, uint32_t a) {
    steady_shift(cpu, a);
    if (!s_near_face) return;
    const double z = near_vertex(cpu, 0);
    if (z < near_limit(cpu)) near_move(cpu, 0, z);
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
    e = getenv("PC_CAR_NEAR");
    s_near = !(e && *e == '0');
    e = getenv("PC_CAR_STEADY");
    s_steady = !(e && *e == '0');
    e = getenv("PC_CAR_DEPTH");
    s_car_depth = !(e && *e == '0');
    psx_mod_set_selective_depth(s_car_full && s_car_depth ? 2 : 0);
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
        s_copies = s_forced = s_extra = s_close = 0;
        s_steadied = s_st_shifted = s_sh_held = 0;
        return snprintf(reply, (size_t)cap, "{\"reset\":1}");
    }
    return snprintf(reply, (size_t)cap,
                    "{\"view\":%d,\"car_full\":%d,\"walks\":%llu,\"raised\":%llu,\"stopped\":%llu,\"list_max\":%llu,"
                    "\"car_lifts\":%llu,\"ram8\":%d,\"models\":%d,\"copies\":%llu,\"ext_used\":%u,\"forced\":%llu,"
                    "\"extra\":%llu,\"demo_walks\":%llu,\"close_up\":%llu,\"near_moved\":%llu,\"steady\":%d,\"steadied\":%llu,"
                    "\"steady_shifted\":%llu,\"shadow_held\":%llu}",
                    s_view, s_car_full, (unsigned long long)s_walks, (unsigned long long)s_raised,
                    (unsigned long long)s_stopped, (unsigned long long)s_list_max, (unsigned long long)s_car_lifts, psx_ram_8mb_active(), models_on(),
                    (unsigned long long)s_copies, (unsigned)(s_ext - PC_EXT_BASE), (unsigned long long)s_forced,
                    (unsigned long long)s_extra, (unsigned long long)s_demo_walks, (unsigned long long)s_close,
                    (unsigned long long)s_near_moved, s_steady, (unsigned long long)s_steadied,
                    (unsigned long long)s_st_shifted, (unsigned long long)s_sh_held);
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
    (void)psx_mod_register_instruction_plugin(ID, 0x80027B90u, 0x8FAA0068u, close_up);    /* lw t2,0x68(sp) */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027DBCu, 0x0C007E3Au, steady_in);   /* jal 0x8001F8E8 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80027DC4u, 0x3C01800Eu, steady_out);  /* lui at,0x800E */
    (void)psx_mod_register_instruction_plugin(ID, 0x8002827Cu, 0x8FBF00A4u, steady_end);  /* lw ra,0xA4(sp) */
    (void)psx_mod_register_instruction_plugin(ID, 0x80029BD8u, 0x0C007CF4u, shadow_in);    /* jal 0x8001F3D0 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80029D68u, 0x8FBF00C4u, shadow_out);   /* lw ra,0xC4(sp) */
    static const uint32_t rtpt[] = {0x80028378u, 0x80028594u, 0x8002882Cu, 0x80028A78u, 0x80028D6Cu, 0x800290A8u,
                                    0x8002938Cu, 0x8003CC80u, 0x8003CE7Cu, 0x8003D0B8u, 0x8003D2D8u};
    static const uint32_t rtps[] = {0x80028654u, 0x80028B38u, 0x80028E58u, 0x80029474u, 0x8003CF48u, 0x8003D3A4u};
    for (unsigned i = 0; i < sizeof rtpt / sizeof rtpt[0]; i++)
        (void)psx_mod_register_instruction_plugin(ID, rtpt[i], 0x4A280030u, near_rtpt);
    for (unsigned i = 0; i < sizeof rtps / sizeof rtps[0]; i++)
        (void)psx_mod_register_instruction_plugin(ID, rtps[i], 0x4A180001u, near_rtps);
}
