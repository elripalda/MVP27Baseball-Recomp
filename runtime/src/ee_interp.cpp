// Interpreter for code the game loads into RAM at run time.
//
// Everything in the executable is recompiled ahead of time, but the game also runs code that is not in the
// executable: its sound banks carry small compiled routines (one per sound module: a straight line of calls into
// the audio library with pointer fix-ups in between) which the audio library calls every tick through its service
// list (0x5074b0). Without them no ambience, crowd or effect module ever runs. This executes such code one
// instruction at a time with the same macros the recompiled code uses; calls into the executable go to the
// recompiled functions, calls to other loaded code come back here.
//
// The same interpreter runs the parts of the program a mod has changed (mod_iso.cpp): ee_mod_program compares the mod's
// program with the original one and marks every function with a changed instruction; those run from the mod's code here,
// everything else stays recompiled. So any version of a mod works without knowing its changes beforehand.
#include "ee_ops.h"
#include "ee_runtime.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

void ee_call(EEContext* c, u32 addr);

static constexpr u32 CODE_LO = 0x00100000, CODE_HI = 0x008542a4;          // the program's code
bool g_mod_code = false; u8 g_mod_fn[(CODE_HI - CODE_LO + 31) / 32];
static std::vector<u8> s_mod_code;                                        // the mod's version of it
// The changed functions the game runs all the time are too slow for the interpreter: their changed instructions are in
// patches.txt (option mod27) and compiled in. They are used only where the player's mod has exactly these changes.
bool g_opt_mod27 = false, g_opt_modrows = false, g_opt_bigmem = std::getenv("MVP_32MB") == nullptr;
static bool compiled_in(u32 s, u32 e, const u8* mod, u32 changed) {     // of the function s..e
    u32 n = 0; for (size_t i = 0; i < g_ee_mod_patches_count; i++) { const EEModPatch& p = g_ee_mod_patches[i]; if (p.addr < s || p.addr >= e) continue; if (std::memcmp(mod + (p.addr - CODE_LO), &p.word, 4)) return false; n++; }
    return n == changed;                                                  // (all changes, and nothing else)
}
// Versions of the mod that were known when this was built have all their functions compiled in as well (mod_native.py): by address, which of g_ee_mod_fns stands there. 0: none.
static std::vector<u16> s_native;
static bool compiled_whole(u32 s, u32 e, const u8* mod, size_t size) {
    u64 h = 0xcbf29ce484222325ull; for (u32 a = s - CODE_LO; a < e - CODE_LO + 4 && a < size; a++) h = (h ^ mod[a]) * 0x100000001b3ull;
    const EEModFn* b = g_ee_mod_fns, *z = b + g_ee_mod_fns_count; for (; b != z; b++) if (b->start == s && b->end == e && b->hash == h) {
        if (s_native.empty()) s_native.assign((CODE_HI - CODE_LO) / 4, 0); const u16 k = (u16)(b - g_ee_mod_fns + 1); s_native[(s - CODE_LO) / 4] = k; if (b->labels) for (const u32* l = b->labels; *l; l++) s_native[(*l - CODE_LO) / 4] = k; return true; }
    return false;
}
// Runs once, after the original program has been loaded: puts the mod's program in its place. Returns the number of
// functions that differ, -1 if this is not a version of the same program. skip: functions that stay ours.
#include "mod_fixes.h"
int ee_mod_program(const std::vector<u8>& elf_, const std::vector<u32>& skip) {
    std::vector<u8> elf = elf_;
    if (elf.size() < 0x1000 || std::memcmp(elf.data(), "\x7f" "ELF", 4) != 0) return -1;
    u32 ph[8]; std::memcpy(ph, &elf[52], 32);                             // one segment, at the same place as the original's
    if (ph[2] != CODE_LO || (u64)ph[1] + ph[4] > elf.size() || ph[4] < CODE_HI - CODE_LO || CODE_LO + ph[5] > 0x02000000) return -1;
    {   u8* q = &elf[ph[1]]; const size_t all = sizeof MOD_FIXES / sizeof MOD_FIXES[0]; size_t k = 0; for (const auto& f : MOD_FIXES) k += !std::memcmp(q + (f[0] - CODE_LO), &f[1], 4);
        if (k == all) { for (const auto& f : MOD_FIXES) std::memcpy(q + (f[0] - CODE_LO), &f[2], 4); fprintf(stderr, "mod program: with the %d corrections of its version 1.0.8\n", (int)all); } }
    const u8* p = &elf[ph[1]]; int n = 0, native = 0, whole = 0; s_native.clear(); u32 words = 0, a = CODE_LO;
    auto differs = [&](u32 at) { return std::memcmp(p + (at - CODE_LO), g_ram + at, 4) != 0; };
    for (size_t i = 0; i < g_ee_funcs_count; i++) {
        const u32 s = g_ee_funcs[i].start, e = i + 1 < g_ee_funcs_count ? g_ee_funcs[i + 1].start : CODE_HI;
        u32 d = 0; for (a = s; a < e && a < CODE_HI; a += 4) d += differs(a);
        const bool known = compiled_in(s, e, p, d); if (known) { if (d) g_opt_mod27 = true, words += d, native++; continue; }
        words += d; bool ours = false; for (u32 k : skip) ours |= k == s;
        if (!ours) { g_mod_fn[(s - CODE_LO) >> 5] |= 1 << ((s >> 2) & 7); n++; const bool w = compiled_whole(s, e, p, ph[4]); whole += w; if (!w && std::getenv("MVP_INTERP_STATS")) fprintf(stderr, "mod program: %08x stays in the interpreter\n", s); }
    }
    s_mod_code.assign(p, p + (CODE_HI - CODE_LO));
    std::memcpy(g_ram + CODE_LO, p, ph[4]);
    g_mod_code = n > 0; g_opt_modrows = n + native > 0;
    fprintf(stderr, "mod program: %u changed instructions in %d functions, %d of them compiled in\n", words, n + native, native + whole);
    return n;
}
static inline bool code_changed(u32 start) { return g_mod_fn[(start - CODE_LO) >> 5] >> ((start >> 2) & 7) & 1; }
// Instructions of the program come from the program itself, not from memory: parts of it are overlays there.
static inline u32 fetch(u32 pc) { if (g_mod_code && pc - CODE_LO < CODE_HI - CODE_LO) { u32 w; std::memcpy(&w, &s_mod_code[pc - CODE_LO], 4); return w; } return ee_rd<u32>(pc); }

static inline s32 s16x(u32 w) { return (s32)(s16)(w & 0xffff); }

// One instruction that is not a branch or jump. Returns false if it is not supported.
static bool exec_one(EEContext* c, u32 pc, u32 w) {
    const int op = w >> 26, rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, sa = (w >> 6) & 31, fn = w & 63;
    const s32 si = s16x(w); const u32 imm = w & 0xffff;
    if (w == 0) return true;
    switch (op) {
    case 0:
        switch (fn) {
        case 12: SYSCALL(pc); return true;
        case 13: BREAK(pc); return true;
        case 15: return true;                                         // sync
        case 17: MTHI(rs); return true;  case 19: MTLO(rs); return true;  case 41: MTSA(rs); return true;
        case 24: MULT(rd, rs, rt); return true;  case 25: MULTU(rd, rs, rt); return true;
        case 26: DIV(rd, rs, rt); return true;   case 27: DIVU(rd, rs, rt); return true;
        }
        if (rd == 0) return fn <= 63;                                 // result discarded
        switch (fn) {
        case 0: SLL(rd, rt, sa); return true;      case 2: SRL(rd, rt, sa); return true;      case 3: SRA(rd, rt, sa); return true;
        case 56: DSLL(rd, rt, sa); return true;    case 58: DSRL(rd, rt, sa); return true;    case 59: DSRA(rd, rt, sa); return true;
        case 60: DSLL32(rd, rt, sa); return true;  case 62: DSRL32(rd, rt, sa); return true;  case 63: DSRA32(rd, rt, sa); return true;
        case 4: SLLV(rd, rt, rs); return true;     case 6: SRLV(rd, rt, rs); return true;     case 7: SRAV(rd, rt, rs); return true;
        case 20: DSLLV(rd, rt, rs); return true;   case 22: DSRLV(rd, rt, rs); return true;   case 23: DSRAV(rd, rt, rs); return true;
        case 10: MOVZ(rd, rs, rt); return true;    case 11: MOVN(rd, rs, rt); return true;
        case 16: MFHI(rd); return true;            case 18: MFLO(rd); return true;            case 40: MFSA(rd); return true;
        case 32: case 33: ADDU(rd, rs, rt); return true;   case 34: case 35: SUBU(rd, rs, rt); return true;
        case 36: AND(rd, rs, rt); return true;     case 37: OR(rd, rs, rt); return true;
        case 38: XOR(rd, rs, rt); return true;     case 39: NOR(rd, rs, rt); return true;
        case 42: SLT(rd, rs, rt); return true;     case 43: SLTU(rd, rs, rt); return true;
        case 44: case 45: DADDU(rd, rs, rt); return true;  case 46: case 47: DSUBU(rd, rs, rt); return true;
        }
        return false;
    case 8: case 9: if (rt) ADDIU(rt, rs, si); return true;
    case 10: if (rt) SLTI(rt, rs, si); return true;
    case 11: if (rt) SLTIU(rt, rs, si); return true;
    case 12: if (rt) ANDI(rt, rs, imm); return true;
    case 13: if (rt) { if (imm == 0x8889 && !(pc >= 0x29d400 && pc < 0x29f000)) ORI_DT(rt, rs, imm, pc); else ORI(rt, rs, imm); } return true;     // (the time step, see ee_recomp.py)
    case 1: if (rt == 24) { MTSAB(rs, imm); return true; } if (rt == 25) { MTSAH(rs, imm); return true; } return false;
    case 14: if (rt) XORI(rt, rs, imm); return true;
    case 24: case 25: if (rt) DADDIU(rt, rs, si); return true;
    case 15: if (rt) LUI(rt, imm); return true;
    case 32: if (rt) LB(rt, rs, si); return true;    case 33: if (rt) LH(rt, rs, si); return true;
    case 34: if (rt) LWL(rt, rs, si); return true;   case 35: if (rt) LW(rt, rs, si); return true;
    case 36: if (rt) LBU(rt, rs, si); return true;   case 37: if (rt) LHU(rt, rs, si); return true;
    case 38: if (rt) LWR(rt, rs, si); return true;   case 39: if (rt) LWU(rt, rs, si); return true;
    case 26: if (rt) LDL(rt, rs, si); return true;   case 27: if (rt) LDR(rt, rs, si); return true;
    case 55: if (rt) LD(rt, rs, si); return true;    case 30: if (rt) LQ(rt, rs, si); return true;
    case 40: SB(rt, rs, si); return true;   case 41: SH(rt, rs, si); return true;   case 42: SWL(rt, rs, si); return true;
    case 43: SW(rt, rs, si); return true;   case 44: SDL(rt, rs, si); return true;  case 45: SDR(rt, rs, si); return true;
    case 46: SWR(rt, rs, si); return true;  case 63: SD(rt, rs, si); return true;   case 31: SQ(rt, rs, si); return true;
    case 49: LWC1(rt, rs, si); return true;
    case 57: SWC1(rt, rs, si); return true;
    case 47: case 51: return true;                                    // cache, pref
    case 28:
        switch (fn) {
        case 0: MADD(rd, rs, rt); return true;    case 1: MADDU(rd, rs, rt); return true;
        case 16: if (rd) MFHI1(rd); return true;  case 17: MTHI1(rs); return true;
        case 18: if (rd) MFLO1(rd); return true;  case 19: MTLO1(rs); return true;
        case 24: MULT1(rd, rs, rt); return true;  case 25: MULTU1(rd, rs, rt); return true;
        case 26: DIV1(rd, rs, rt); return true;   case 27: DIVU1(rd, rs, rt); return true;
        }
        INTERP(pc, w); return true;                                   // the multimedia instructions
    case 17: {
        const int ft = rt, fs = rd, fd = sa;
        if (rs == 0) { if (rt) MFC1(rt, fs); return true; }
        if (rs == 4) { MTC1(rt, fs); return true; }
        if (rs == 2) { if (rt) CFC1(rt, fs); return true; }
        if (rs == 6) { CTC1(rt, fs); return true; }
        if (rs == 20 && fn == 32) { CVT_S_W(fd, fs, 0); return true; }
        if (rs != 16) return false;
        switch (fn) {
        case 0: ADD_S(fd, fs, ft); return true;    case 1: SUB_S(fd, fs, ft); return true;   case 2: MUL_S(fd, fs, ft); return true;
        case 3: DIV_S(fd, fs, ft); return true;    case 4: SQRT_S(fd, fs, ft); return true;  case 5: ABS_S(fd, fs, ft); return true;
        case 6: MOV_S(fd, fs, ft); return true;    case 7: NEG_S(fd, fs, ft); return true;   case 22: RSQRT_S(fd, fs, ft); return true;
        case 24: ADDA_S(fd, fs, ft); return true;  case 25: SUBA_S(fd, fs, ft); return true; case 26: MULA_S(fd, fs, ft); return true;
        case 28: MADD_S(fd, fs, ft); return true;  case 29: MSUB_S(fd, fs, ft); return true;
        case 30: MADDA_S(fd, fs, ft); return true; case 31: MSUBA_S(fd, fs, ft); return true;
        case 36: CVT_W_S(fd, fs, ft); return true; case 40: MAX_S(fd, fs, ft); return true;  case 41: MIN_S(fd, fs, ft); return true;
        case 48: C_F_S(fd, fs, ft); return true;   case 50: C_EQ_S(fd, fs, ft); return true;
        case 52: C_LT_S(fd, fs, ft); return true;  case 54: C_LE_S(fd, fs, ft); return true;
        }
        return false;
    }
    case 16: if (rs == 0) { if (rt) MFC0(rt, rd); return true; } if (rs == 4) { MTC0(rt, rd); return true; } COP0(pc, w); return true;
    case 18:
        if (rs == 1) { if (rt) QMFC2(rt, rd); return true; }  if (rs == 5) { QMTC2(rt, rd); return true; }
        if (rs == 2) { if (rt) CFC2(rt, rd); return true; }   if (rs == 6) { CTC2(rt, rd); return true; }
        if (rs == 8) return false;
        vu0_macro(c, w); return true;
    case 54: LQC2(rt, rs, si); return true;   case 62: SQC2(rt, rs, si); return true;
    }
    return false;
}

// Is there something at `a` that can be run? Loaded routines set up a stack frame first; a wild pointer hardly ever
// points at "addiu sp, sp, -n".
bool ee_ram_code_at(u32 a) {
    a &= 0x1fffffff;
    if (a < 0x008542a4 || a >= EE_RAM_SIZE - 8 || (a & 3)) return false;
    const u32 w = ee_rd<u32>(a);
    return (w >> 16) == 0x27bd && (w & 0x8000);
}

u64 g_interp_calls = 0, g_interp_steps = 0;
// MVP_INTERP_STATS=1: which of a mod's functions take the most instructions (at exit), to know what belongs in patches.txt
static const bool s_stats = std::getenv("MVP_INTERP_STATS") != nullptr;
static std::map<u32, std::pair<u64, u64>> s_stat;
void ee_interp_stats() {
    std::vector<std::pair<u64, u32>> v; for (auto& e : s_stat) v.push_back({e.second.second, e.first}); std::sort(v.rbegin(), v.rend());
    for (size_t i = 0; i < v.size() && i < 60; i++) fprintf(stderr, "[interp] %08x: %llu instructions in %llu calls\n", v[i].second, (unsigned long long)v[i].first, (unsigned long long)s_stat[v[i].second].first);
}

// Runs the routine at `pc` until it returns (jr ra).
void ee_interpret(EEContext* c, u32 pc) {
    static const bool off = std::getenv("MVP_NO_INTERP") != nullptr;
    if (off) { c->r[2].UD[0] = 0; return; }
    if (!s_native.empty() && pc - CODE_LO < CODE_HI - CODE_LO) if (const u16 k = s_native[(pc - CODE_LO) >> 2]) { const EEModFn& f = g_ee_mod_fns[k - 1]; if (f.at) f.at(c, pc); else f.fn(c); return; }
    g_interp_calls++;
    const u32 entry = pc; const bool program = pc < CODE_HI;
    struct Count { u32 at; u32 n = 0; ~Count() { if (s_stats) { auto& s = s_stat[at]; s.first++; s.second += n; } } } count{entry};
    for (u32 steps = 0;; steps++) {
        count.n++;
        if (steps > 4000000 && !program) { rlog("interp", "routine at %08x does not end, left at %08x", entry, pc); return; }
        g_interp_steps++;
        const u32 w = fetch(pc);
        const int op = w >> 26, rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, fn = w & 63;
        // ---- control flow: the decision is made first, then the delay slot runs, then the jump
        int kind = 0; bool taken = false, likely = false; u32 target = 0;       // kind: 1 branch, 2 jump, 3 call, 4 return
        const u32 btgt = pc + 4 + ((u32)s16x(w) << 2), jtgt = ((pc + 4) & 0xf0000000u) | ((w & 0x03ffffffu) << 2);
        if (op == 2) { kind = 2; target = jtgt; }
        else if (op == 3) { kind = 3; target = jtgt; LINK(31, pc + 8); }
        else if (op == 0 && fn == 8) { target = GPR_U32(rs); kind = rs == 31 ? 4 : 2; }
        else if (op == 0 && fn == 9) { kind = 3; target = GPR_U32(rs); LINK(rd, pc + 8); }
        else if (op == 4 || op == 20) { kind = 1; taken = GPR_S(rs) == GPR_S(rt); likely = op == 20; }
        else if (op == 5 || op == 21) { kind = 1; taken = GPR_S(rs) != GPR_S(rt); likely = op == 21; }
        else if (op == 6 || op == 22) { kind = 1; taken = GPR_S(rs) <= 0; likely = op == 22; }
        else if (op == 7 || op == 23) { kind = 1; taken = GPR_S(rs) > 0; likely = op == 23; }
        else if (op == 1 && (rt & 0x0c) == 0) {                                  // bltz bgez bltzl bgezl
            kind = 1; taken = (rt & 1) ? GPR_S(rs) >= 0 : GPR_S(rs) < 0; likely = (rt & 2) != 0;
        } else if (op == 1 && (rt & 0x1c) == 0x10) {                             // bltzal bgezal (+ likely)
            taken = (rt & 1) ? GPR_S(rs) >= 0 : GPR_S(rs) < 0; likely = (rt & 2) != 0; LINK(31, pc + 8);
            kind = taken ? 3 : 1; target = btgt;
        } else if (op == 17 && rs == 8) { kind = 1; taken = (rt & 1) ? c->fcc : !c->fcc; likely = (rt & 2) != 0; }
        if (kind == 0) {
            if (!exec_one(c, pc, w)) { rlog("interp", "unsupported instruction %08x at %08x (routine %08x): left", w, pc, entry); return; }
            pc += 4; continue;
        }
        if (kind == 1 && !taken && likely) { pc += 8; continue; }                // a "likely" branch not taken skips its delay slot
        {   // delay slot
            const u32 dw = fetch(pc + 4);
            if (!exec_one(c, pc + 4, dw)) { rlog("interp", "unsupported instruction %08x in a delay slot at %08x (routine %08x): left", dw, pc + 4, entry); return; }
        }
        if (kind == 1) {
            if (!taken) { pc += 8; continue; }
            if (btgt <= pc) ee_poll(c);                                          // loops: let interrupts and other threads in
            pc = btgt; continue;
        }
        if (kind == 4) return;
        if (kind == 3) { ee_call(c, target); pc += 8; continue; }                // recompiled code, or loaded code (comes back here)
        // jump: on within loaded code or the changed program, or a tail call into the executable
        if (g_mod_code && target - CODE_LO < CODE_HI - CODE_LO && (!ee_find_func(target) || code_changed(target))) { if (target <= pc) ee_poll(c); pc = target; continue; }
        if (((target & 0x1fffffff) >= 0x008542a4) && (target & 0x1fffffff) < EE_RAM_SIZE) { if (target <= pc) ee_poll(c); pc = target; continue; }
        ee_call(c, target); return;
    }
}
