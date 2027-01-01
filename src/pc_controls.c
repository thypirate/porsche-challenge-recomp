/* Porsche Challenge: modern analog controls (pc.enhancement.controls).
 *
 * The game reads the pad through the BIOS (InitPad, buffers 0x800D5190 / 0x800D51BA) once per drawn frame and
 * loads a control layout for the pad type it sees (mapping table 0x800CAD30 + port * 0x16, reloaded on a type
 * change). A digital pad accelerates with Cross, brakes with Square and steers with the D-pad (ramped, self-centring).
 * A DualShock in analog mode steers with the left stick's X (linear, the game's own speed-based lock) and takes both
 * pedals from the right stick's Y: up is throttle, down is brake, twice the deflection from centre (0x80), so a
 * half-raised stick is full throttle. In analog mode Cross, Square and the D-pad do nothing in a race. Observed
 * 2026-12-16 (Stuttgart, car 0's control block 0x800D9018: steering u16, centre 0x800; throttle; brake):
 *   digital: Cross -> throttle 255, D-pad left -> steering ramps up;
 *   analog: lx 0 -> steering 3846, lx 255 -> 465; ry 0 -> throttle 255, ry 64 -> 130, ry 255 -> brake 255;
 *           Cross, Square, D-pad -> nothing.
 *
 * The runtime starts a DualShock in digital mode, and the game never switches it to analog, so a modern gamepad
 * plays with the D-pad unless the player presses the Analog shortcut. "Modern" presents a DualShock in analog mode
 * whenever a gamepad is assigned to the port (a title pad transform), and feeds it:
 *   - steering: the left stick's X, with a small dead zone (sticks rest a few percent off centre) rescaled so full
 *     lock is unchanged, around the game's own centre (steer_axis); the D-pad steers at full lock;
 *   - pedals: the right trigger (or Cross, or the right stick up) is the throttle, the left trigger (or Square, or the
 *     right stick down) the brake, each written as the right stick's Y the game reads (brake wins when both are
 *     pressed: one axis carries both pedals);
 *   - the triggers are pedals only: the default controller map also sends them as L2 (left) and R2 (right), and
 *     L2 is the game's camera button (bumper -> cockpit -> chase near -> chase far), so braking cycled the camera.
 *     While a trigger is pressed its L2 / R2 bit is dropped. R2 is also gear down, which L1 still does;
 *   - the right stick click (R3, unused by the game in a race) changes the camera instead: it is sent as L2;
 *   - every other button passes through unchanged (gears on L1/R1, menus on the D-pad and Cross).
 * Observed 2026-12-17 (headless, Stuttgart, host layer): LT 255 with the L2 bit cycled the camera on every press;
 * LT 255 without it kept the view.
 * Mirror mode: see steer_mirror below. PC_MIRROR_STEER=0 keeps the game's own mirrored stick steering (test runs).
 * A keyboard (no gamepad) keeps the game's own digital layout. "Original" leaves the pad and the steering alone.
 * PC_CONTROLS=0/1 overrides the launcher for a test run. Debug: mod_cmd pc_controls.
 * Addresses: SCUS-94187 CAR.EXE; scratchpad.md "Phase 1 step 6" and "Feature 5" (local). */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_memory.h"
#include "mod_plugins.h"

#define ID "pc.controls"

/* Active-low PS1 pad bits */
#define PAD_LEFT 0x0080u
#define PAD_RIGHT 0x0020u
#define PAD_CROSS 0x4000u
#define PAD_SQUARE 0x8000u
#define PAD_L2 0x0100u
#define PAD_R2 0x0200u
#define PAD_R3 0x0004u

#define STICK_DEAD 10 /* of 128: the left stick's dead zone around centre */
#define PEDAL_DEAD 24 /* of 255: a trigger or the right stick must pass this before it counts */
#define TRIGGER_HELD 8 /* of 255: a trigger past this is a pedal, and its L2 / R2 bit is dropped */

static int s_modern = 1, s_mirror_steer = 1;
static uint64_t s_frames, s_presented, s_mirrored;

/* Mirror mode with the stick. The game's control reader (0x80076EB4) limits how far the steering moves in one step by its
 * distance from the target, and mirrors the target (0xFF0 - steering) only after that. In mirror mode the distance is thus
 * measured to the wrong side: the steering reached a turn in 10 VBlanks instead of 22, and a centred stick held it 11 to
 * 14 off centre (player report, 0.5.3; the D-pad is not affected). Modern mirrors the target before the
 * limit, so a turn is the exact mirror image of the same turn in the normal mode. Original keeps the game's own way. */
#define PC_MIRROR 0x8005D2C0u /* nonzero: mirror mode */
#define REG_V0 2
#define REG_S0 16
static int s_flipped; /* the target of this call is mirrored already */
static void steer_mirror(struct CPUState* cpu, uint32_t a) { /* s0: the stick's target, signed from centre */
    (void)a;
    s_flipped = s_modern && s_mirror_steer && psx_mod_read_word(PC_MIRROR) != 0u;
    if (!s_flipped) return;
    cpu->gpr[REG_S0] = 0u - cpu->gpr[REG_S0];
    s_mirrored++;
}
static void steer_flip(struct CPUState* cpu, uint32_t a) { /* v0: the game's mirror setting; the neGcon comes here too */
    (void)a;
    if (s_flipped) cpu->gpr[REG_V0] = 0;
    s_flipped = 0;
}

/* The game steers by 0x7F0 - 16 * x: straight ahead is x = 127, not the pad's rest value 128, which held the steering a
 * little to the right (2 to 5 of 0x800 at speed) and let the car drift on a straight. 0 and 254 are the two full locks. */
#define STEER_CENTRE 0x7F
#define STEER_LEFT 0u
#define STEER_RIGHT 254u
static uint32_t steer_axis(uint32_t lx) {
    const int d = (int)lx - 0x80;
    int a = d < 0 ? -d : d;
    if (a <= STICK_DEAD) return STEER_CENTRE;
    if (a > 127) a = 127; /* the stick's left end is one step longer: the same turn both ways */
    /* Rescale past the dead zone so the stick's full travel is still full lock. */
    const int r = (a - STICK_DEAD) * 127 / (127 - STICK_DEAD);
    return (uint32_t)(STEER_CENTRE + (d < 0 ? -r : r));
}
static uint32_t pedal(uint32_t v) { /* 0..255 with a dead zone, rescaled to full travel */
    if (v <= PEDAL_DEAD) return 0;
    return (v - PEDAL_DEAD) * 255u / (255u - PEDAL_DEAD);
}

static int transform(const PSXModPadFrame* in, PSXModPadOutput* out) {
    s_frames++;
    if (!(in->host_flags & PSX_MOD_PAD_HOST_GAMEPAD)) return 0; /* keyboard: the game's digital layout */
    uint32_t b = in->buttons & 0xFFFFu;
    /* Triggers are pedals: drop the L2 / R2 bit the controller map sends with them (L2 is the camera button). */
    if ((in->host_flags & PSX_MOD_PAD_HOST_LT) && in->host_lt > TRIGGER_HELD) b |= PAD_L2;
    if ((in->host_flags & PSX_MOD_PAD_HOST_RT) && in->host_rt > TRIGGER_HELD) b |= PAD_R2;
    /* The camera moves to the right stick click. */
    if (!(b & PAD_R3)) b = (b | PAD_R3) & ~PAD_L2;
    /* Steering: left stick, or the D-pad at full lock. */
    uint32_t lx = steer_axis(in->lx);
    if (!(b & PAD_LEFT)) lx = STEER_LEFT;
    else if (!(b & PAD_RIGHT)) lx = STEER_RIGHT;
    /* Pedals: triggers, Cross/Square, or the right stick, whichever is pressed furthest. */
    const int ry = (int)in->ry - 0x80;
    uint32_t thr = (in->host_flags & PSX_MOD_PAD_HOST_RT) ? pedal(in->host_rt) : 0;
    uint32_t brk = (in->host_flags & PSX_MOD_PAD_HOST_LT) ? pedal(in->host_lt) : 0;
    if (ry < 0) { const uint32_t s = pedal((uint32_t)(-ry * 2 > 255 ? 255 : -ry * 2)); if (s > thr) thr = s; }
    if (ry > 0) { const uint32_t s = pedal((uint32_t)(ry * 2 > 255 ? 255 : ry * 2)); if (s > brk) brk = s; }
    if (!(b & PAD_CROSS)) thr = 255;
    if (!(b & PAD_SQUARE)) brk = 255;
    /* The game reads twice the deflection from centre: a pedal value p is a deflection of p / 2. */
    uint32_t py = 0x80;
    if (brk) py = 0x80 + (brk + 1) / 2;
    else if (thr) py = 0x80 - (thr + 1) / 2;
    out->type = PSX_MOD_PAD_DUALSHOCK;
    out->buttons = b;
    out->lx = lx;
    out->ly = 0x80;
    out->rx = 0x80;
    out->ry = py > 255 ? 255 : py;
    s_presented++;
    return 1;
}

static const PSXModPadTransform k_transform = {
    sizeof(PSXModPadTransform),
    PSX_MOD_PAD_TYPE_BIT(PSX_MOD_PAD_DIGITAL) | PSX_MOD_PAD_TYPE_BIT(PSX_MOD_PAD_DUALSHOCK),
    PSX_MOD_PAD_DUALSHOCK,
    transform,
};

static void apply(void) {
    s_modern = psx_mod_option_bool(!psx_mod_option_is("controls", "original"), "PC_CONTROLS");
    s_mirror_steer = psx_mod_option_bool(1, "PC_MIRROR_STEER");
    for (uint32_t p = 0; p < 2; p++) (void)psx_mod_set_pad_transform(p, s_modern ? &k_transform : NULL);
}
static void activate(void) {
    apply();
    fprintf(stdout, "pc: controls %s (pc.enhancement.controls 1.0)\n", s_modern ? "modern analog" : "original");
    fflush(stdout);
}
static int option_changed(const char* option_id, const char* value) {
    (void)option_id;
    (void)value;
    apply();
    return 1;
}
static int command(const char* args, char* reply, int cap) {
    (void)args;
    return snprintf(reply, (size_t)cap, "{\"modern\":%d,\"frames\":%llu,\"presented\":%llu,\"mirrored\":%llu}", s_modern,
                    (unsigned long long)s_frames, (unsigned long long)s_presented, (unsigned long long)s_mirrored);
}

PSX_MOD_CONSTRUCTOR(pc_register_controls) {
    (void)psx_mod_register_command("pc_controls", command);
    (void)psx_mod_register_instruction_plugin(ID, 0x80077A5Cu, 0x3C0338E3u, steer_mirror); /* lui v1,0x38E3 */
    (void)psx_mod_register_instruction_plugin(ID, 0x80077ACCu, 0x10400003u, steer_flip);   /* beq v0,zr */
    (void)psx_mod_register_activation_plugin(ID, activate);
    (void)psx_mod_register_option_changed_plugin(ID, option_changed);
}
