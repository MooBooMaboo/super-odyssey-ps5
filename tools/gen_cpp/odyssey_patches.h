// SPDX-License-Identifier: GPL-3.0-or-later
// Odyssey's per-instruction replacements, runtime-wrapped functions and HLE-by-address for main (a port of
// tools/odyssey_patches.py; the C each one writes is the same text, so the generated code matches tools/gen.py's).
// Included twice by emit.cpp: the declarations before struct Emitter, the definitions (ODYSSEY_PATCHES_IMPL) after.
// shortcut: ODYSSEY_HOOKS (extra debug hooks from the environment) is not ported; add it if the console needs it.
#ifndef ODYSSEY_PATCHES_IMPL
#include <functional>
using OdysseyPatch = std::function<std::string(Emitter &, U)>;
using OdysseyPatches = std::map<U, OdysseyPatch>;
static OdysseyPatches odyssey_patches(const std::string &build);
static std::map<U, std::string> odyssey_wrappers(const std::string &build);
static std::map<U, std::string> odyssey_hle(const std::string &build);
#else
namespace odyssey {
static const std::string MAIN_100 = "3ca12dfaaf9c82da", MAIN_141 = "b424be150a8e7d78";

static std::string px(U v)  // Python's f'{v:#x}'
{
    std::ostringstream s;
    s << "0x" << std::hex << v;
    return s.str();
}

static void expect_word(Emitter &e, U a, uint32_t want)
{
    uint32_t w = uint32_t(e.d.word(a));
    if (w != want)
        throw std::runtime_error("odyssey patch " + px(a) + ": word " + px(w) + ", expected " + px(want));
}

static std::string heap_lock(Emitter &e, U a)
{
    expect_word(e, a, 0x1a891108);  // csel w8, w8, w9, ne
    return "c->x[8] = (uint32_t)c->x[8];  /* " + px(a) + ": csel w8, w8, w9, ne -> heap lock always on */";
}

struct Wide { uint32_t word; int reg; std::string k; };

static OdysseyPatch wide(Wide w, const char *suffix)
{
    return [w, suffix](Emitter &e, U a) {
        expect_word(e, a, w.word);
        std::string r = std::to_string(w.reg);
        return e.render_single(a) +
               " { extern float odyssey_wide(void), odyssey_wide_camera(void), odyssey_wide_drawinfo(uint64_t); FP_SETS(" +
               r + ", VSF32(" + r + ") * " + w.k + "); }  /* " + px(a) + ": wide screen" + suffix + " */";
    };
}

static OdysseyPatch draw_distance(uint32_t word, int reg, char op)
{
    return [=](Emitter &e, U a) {
        expect_word(e, a, word);
        std::string r = std::to_string(reg);
        return e.render_single(a) + " { extern float odyssey_draw_distance(void); FP_SETS(" + r + ", VSF32(" + r +
               ") " + op + " odyssey_draw_distance()); }  /* " + px(a) + ": draw distance */";
    };
}

static OdysseyPatch shadow_distance(uint32_t word, int reg)
{
    return [=](Emitter &e, U a) {
        expect_word(e, a, word);
        std::string code = e.render_single(a);
        if (reg == 3)
            return code + " { extern void odyssey_shadow_far(Cpu *); odyssey_shadow_far(c); }  /* " + px(a) +
                   ": shadow distance (the far of the shadow map) */";
        std::string r = std::to_string(reg);
        return code + " { extern float odyssey_shadow_distance(void); FP_SETS(" + r + ", VSF32(" + r +
               ") * odyssey_shadow_distance()); }  /* " + px(a) + ": shadow distance */";
    };
}

static OdysseyPatch fov(uint32_t word)
{
    return [=](Emitter &e, U a) {
        expect_word(e, a, word);
        return e.render_single(a) + " { extern float odyssey_fov(float); FP_SETS(2, odyssey_fov(VSF32(2))); }  /* " +
               px(a) + ": field of view */";
    };
}

static std::string debug_hook(Emitter &e, U a)
{
    auto i = instruction(uint32_t(e.d.word(a)), a);
    if (i.kind != "op" && i.kind != "trap" && i.kind != "ret")
        throw std::runtime_error(px(a) + ": no hook on a " + i.kind);
    return "{ extern void odyssey_debug_hook(Cpu *, uint64_t); odyssey_debug_hook(c, " + px(a) + "ull); } " +
           e.render_single(a);
}

static void expect_bl(Emitter &e, U a, U target, const char *what)
{
    auto i = instruction(uint32_t(e.d.word(a)), a);
    if (i.kind != "bl" || i.target != target)
        throw std::runtime_error(px(a) + ": unexpected " + what);
}

static OdysseyPatch particle_tick(U target)
{
    return [=](Emitter &e, U a) {
        expect_bl(e, a, target, "particle update call");
        return "{ extern _Bool odyssey_skip_extra_particle_update(void); extern void f_" + px(target).substr(2) +
               "(Cpu *); if (!odyssey_skip_extra_particle_update()) { " + e.render_single(a) + " } }";
    };
}

static std::string coop_camera(Emitter &, U a)
{
    return "void odyssey_coop_near_zero(Cpu *); c->x[30] = " + px(a + 4) + "ull; odyssey_coop_near_zero(c);";
}

static OdysseyPatch tank_reset_gyro(U target, U view_off)
{
    return [=](Emitter &e, U a) {
        expect_bl(e, a, target, "resetGyro call");
        return "{ extern void f_" + px(target).substr(2) + "(Cpu *); uint64_t poser = c->x[0]; " +
               "if (poser && *(const uint64_t *)(uintptr_t)(poser + " + px(view_off) + ")) { " + e.render_single(a) +
               " } }  /* " + px(a) + ": resetGyro only with a camera view (#138) */";
    };
}

static OdysseyPatch sherm_aim(uint32_t word, int reg, int axis)
{
    return [=](Emitter &e, U a) {
        expect_word(e, a, word);
        std::string r = std::to_string(reg);
        return "{ extern float odyssey_sherm_aim(int); FP_SETS(" + r + ", VSF32(" + r + ") * odyssey_sherm_aim(" +
               std::to_string(axis) + ")); } " + e.render_single(a) + "  /* " + px(a) + ": Sherm aim speed (#165) */";
    };
}

// 1.0.0 address -> (word, s register, factor): WIDE_SITES
static const std::map<U, Wide> WIDE_100 = {
    {0x7000837914, {0x2d580663, 3, "odyssey_wide()"}},
    {0x7000837a54, {0x2d578e61, 3, "odyssey_wide_camera()"}},
    {0x7000a63c94, {0x1e230000, 0, "odyssey_wide_drawinfo(c->x[20])"}},
    {0x7000a63cb4, {0x1e230000, 0, "odyssey_wide()"}},
    {0x70001e813c, {0x1e230000, 0, "odyssey_wide()"}},
    {0x70001e816c, {0x1e230001, 1, "odyssey_wide()"}},
    {0x70003fb8b0, {0x1e230000, 0, "odyssey_wide()"}},
    {0x7000883064, {0x1e230008, 8, "odyssey_wide()"}},
};
struct Draw { uint32_t word; int reg; char op; };
static const std::map<U, Draw> DRAW_100 = {
    {0x7000842c24, {0xbd402101, 1, '*'}},
    {0x7000969760, {0xbd401e63, 3, '*'}},
    {0x700094ca48, {0x1e200908, 8, '/'}},
};
// 1.0.0 site -> 1.4.1 site: SITES_141
static const std::map<U, U> SITES_141 = {
    {0x7000743fa0, 0x7000954ea4}, {0x7000837914, 0x70005adf40}, {0x7000837a54, 0x70005ae094},
    {0x7000a63c94, 0x70006330d4}, {0x7000a63cb4, 0x70006330fc}, {0x70001e813c, 0x70001ca548},
    {0x70001e816c, 0x70001ca57c}, {0x70003fb8b0, 0x70003a1008}, {0x7000883064, 0x70005fcdc4},
    {0x700094c428, 0x70006b9ec0}, {0x70004ccbc8, 0x7000473354}, {0x7000b398d0, 0x700091e0ac},
    {0x7000b39d2c, 0x700091e2a4}, {0x7000842c24, 0x70005ba67c}, {0x7000969760, 0x70006d8f88},
    {0x700094ca48, 0x70006bad48},
};
}  // namespace odyssey

static OdysseyPatches odyssey_patches(const std::string &build)
{
    using namespace odyssey;
    OdysseyPatches p;
    if (build == MAIN_100) {
        p[0x7000743fa0] = heap_lock;
        for (auto &[a, w] : WIDE_100)
            p[a] = wide(w, "");
        for (auto &[a, w] : DRAW_100)
            p[a] = draw_distance(w.word, w.reg, w.op);
        p[0x7000a1e574] = shadow_distance(0x1e210800, 0);
        p[0x7000a1dfa0] = shadow_distance(0x4ea81d03, 3);
        p[0x7000837a50] = fov(0x1e220822);
        p[0x700094c428] = debug_hook;
        p[0x70004ccbc8] = debug_hook;
        p[0x7000b398d0] = particle_tick(0x7000b45ae8);
        p[0x7000b39d2c] = particle_tick(0x7000b45ae8);
        p[0x700044dfb8] = coop_camera;
        for (U a : {0x700018c3c8ull, 0x700018c5acull, 0x700018c6c8ull})
            p[a] = tank_reset_gyro(0x7000835b20, 0xa8);
        p[0x700018c554] = sherm_aim(0x1e232800, 0, 1);
        p[0x700018c558] = sherm_aim(0x1e222821, 1, 0);
    } else if (build == MAIN_141) {
        p[SITES_141.at(0x7000743fa0)] = heap_lock;
        for (auto &[a, w] : WIDE_100) {
            Wide w141 = w;
            if (a == 0x7000a63c94)
                w141.k = "odyssey_wide_drawinfo(c->x[19])";  // (1.4.1: the DrawInfo is in x19)
            p[SITES_141.at(a)] = wide(w141, " (1.4.1)");
        }
        p[0x700079e6a4] = shadow_distance(0x1e210800, 0);
        p[0x700079e190] = shadow_distance(0x4ea81d03, 3);
        p[0x70005ae090] = fov(0x1e220822);
        for (auto &[a, w] : DRAW_100)
            p[SITES_141.at(a)] = draw_distance(w.word, w.reg, w.op);
        p[SITES_141.at(0x700094c428)] = debug_hook;
        p[SITES_141.at(0x70004ccbc8)] = debug_hook;
        p[SITES_141.at(0x7000b398d0)] = particle_tick(0x700092c020);
        p[SITES_141.at(0x7000b39d2c)] = particle_tick(0x700092c020);
        p[0x70003f0cd4] = coop_camera;
        for (U a : {0x7000170b04ull, 0x7000170bb4ull, 0x7000170cd0ull})
            p[a] = tank_reset_gyro(0x70005abe10, 0xb0);
        p[0x7000170dd8] = sherm_aim(0x1e232800, 0, 1);
        p[0x7000170ddc] = sherm_aim(0x1e222821, 1, 0);
    }
    return p;
}

static std::map<U, std::string> odyssey_wrappers(const std::string &build)
{
    using namespace odyssey;
    if (build == MAIN_100)
        return {{0x7000aeee10, "odyssey_coop_find_glyph"}, {0x70001ee25c, "odyssey_coop_set_tutorial"},
                {0x70008b3820, "odyssey_coop_set_pane"}};
    if (build == MAIN_141)
        return {{0x70008e2b6c, "odyssey_coop_find_glyph"}, {0x70001cd6e0, "odyssey_coop_set_tutorial"},
                {0x70006314e0, "odyssey_coop_set_pane"}};
    return {};
}

static std::map<U, std::string> odyssey_hle(const std::string &build)
{
    if (build == odyssey::MAIN_141)
        return {{0x700097bfa0, "_ZN4sead6system4HaltEv"},
                {0x70004dba00, "_ZN14GameDataHolder44readFromSaveDataBufferCommonFileOnlyLanguageEv"},
                {0x70000c1310, "_ZNK18ProjectCameraInput14calcInputStickEPN4sead7Vector2IfEE"}};
    return {};
}
#endif
