// Graphics DMA paths: VIF1 (-> VU1) and GIF (-> GS).
//
// VIF1 is a resumable state machine because EAGL synchronises VIF1 and GIF (PATH3) with interrupts:
// a VIFcode with the I bit raises INTC 5 and stalls VIF1 until the handler writes VIF1_FBRST.STC,
// and GIF chains stop on tags with the IRQ bit (TIE) until the DMAC handler restarts them.
#include "ee_ops.h"
#include "ee_runtime.h"
#include "gs.h"
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

void kernel_raise_intc(int cause);
void kernel_raise_dmac(int ch);
// Graphics thread (see "graphics thread" below): these forward to the main thread when called from it.
void gt_raise_intc(int cause);
void gt_set_reg(u32 addr, u64 v);
void gt_dma_done(int ch);
void hw_set_dma_handler(int ch, void (*h)(u32 base, u32 chcr));
u64 hw_reg(u32 addr);
void hw_set_reg(u32 addr, u64 v);
extern u32 g_dma_last_tag_hi;

u8 g_vu1_mem[0x4000];      // VU1 data memory (16 KB)
u8 g_vu1_code[0x4000];     // VU1 micro memory (16 KB)
static u64 s_gif_qwords = 0, s_vif1_qwords = 0, s_gif_kicks = 0, s_vu1_calls = 0;

static inline const u8* dma_mem(u32 a) {
    return (a & 0x80000000u) ? g_spr + (a & 0x3ff0) : ee_ptr(a & (EE_RAM_SIZE - 16));
}

// ---------------------------------------------------------------- VIF1 state
// Word FIFO backed by a vector with a read index: VIFcode payloads are consumed in place (no per-word
// deque operations, no copies).
struct WordFifo {
    std::vector<u32> buf; size_t rd = 0;
    bool empty() const { return rd >= buf.size(); }
    size_t size() const { return buf.size() - rd; }
    u32 front() const { return buf[rd]; }
    void pop_front() { rd++; compact(); }
    void skip(size_t n) { rd += n; compact(); }
    void push_back(u32 w) { buf.push_back(w); }
    void append(const u32* w, size_t n) { buf.insert(buf.end(), w, w + n); }
    const u32* at(size_t i) const { return &buf[rd + i]; }
    void clear() { buf.clear(); rd = 0; }
    void compact() { if (rd >= buf.size()) { buf.clear(); rd = 0; } else if (rd > 65536 && rd * 2 > buf.size()) { buf.erase(buf.begin(), buf.begin() + rd); rd = 0; } }
};
struct Vif1 {
    u32 cl = 1, wl = 1, mask = 0, mode = 0, itop = 0, itops = 0, base = 0, ofst = 0, tops = 0, top = 0, dbf = 0;
    u32 row[4] = {}, col[4] = {};
    u32 code = 0, mark = 0, err = 0;
    bool mrk = false;          // STAT.MRK: a MARK VIFcode ran since the CPU last wrote the MARK register
    bool stalled = false;      // stopped after an I-bit VIFcode until FBRST.STC
    bool pending_int = false;
    WordFifo fifo;             // words received from DMA, not yet consumed
};
static Vif1 v1;

void gt_sync();
u32 vif1_read_reg(u32 a) {
    gt_sync();                                       // VIF1 state lives on the graphics thread
    switch (a & 0xff0) {
        case 0xc00: return (v1.stalled ? (1u << 10) | (1u << 11) : 0) | (v1.dbf << 7) | (v1.mrk ? 1u << 6 : 0);   // STAT: VIS/INT, DBF, MRK
        case 0xc20: return v1.err;                                   // ERR
        case 0xc30: return v1.mark;                                  // MARK (the game's frame profiler indexes a table with it)
        case 0xc40: return v1.cl | (v1.wl << 8);                     // CYCLE
        case 0xc50: return v1.mode;  case 0xc70: return v1.mask;     // MODE, MASK (0xc60 NUM reads 0 between packets)
        case 0xc80: return v1.code;
        case 0xc90: return v1.itops; case 0xca0: return v1.base; case 0xcb0: return v1.ofst;
        case 0xcc0: return v1.tops; case 0xcd0: return v1.itop; case 0xce0: return v1.top;
    }
    if ((a & 0xfc0) == 0xd00) return v1.row[(a >> 4) & 3];           // R0-R3
    if ((a & 0xfc0) == 0xd40) return v1.col[(a >> 4) & 3];           // C0-C3
    return 0;
}

static void vif1_dma_pump();
void vif1_run_pub();
void gt_push_vif1_reg(u32 a, u32 v);
void vif1_write_reg(u32 a, u32 v) { gt_push_vif1_reg(a, v); }
static bool s_gate_vif = false, s_gate_gif = false;      // see gate_run
static void vif1_write_reg_exec(u32 a, u32 v) {
    if ((a & 0xff0) == 0xc10) {                       // FBRST
        s_gate_vif = false;
        if (v & 1) { v1.fifo.clear(); v1.stalled = false; }   // RST
        if (v & 8) {                                   // STC: cancel stall, resume
            v1.stalled = false;
            vif1_dma_pump();
        }
    } else if ((a & 0xff0) == 0xc20) v1.err = v;
    else if ((a & 0xff0) == 0xc30) { v1.mark = v & 0xffff; v1.mrk = false; }
}

u32 vif1_top() { return v1.top; }
u32 vif1_itop() { return v1.itop; }
void vif1_set_tops(u32 top, u32 itop) { v1.top = top; v1.itop = itop; }      // --vu1-bench
static void vif1_fifo_write_exec(const u32* w) { v1.fifo.append(w, 4); vif1_run_pub(); }
void gt_push_data(int kind, const u32* w);
void vif1_fifo_write(const u32* w) { gt_push_data(0, w); }

// ---------------------------------------------------------------- UNPACK
static inline u32 elem(const u8* d, int bits, int i, bool usn) {
    switch (bits) {
        case 32: { u32 x; std::memcpy(&x, d + i * 4, 4); return x; }
        case 16: { u16 x; std::memcpy(&x, d + i * 2, 2); return usn ? (u32)x : (u32)(s32)(s16)x; }
        default: { u8 x = d[i]; return usn ? (u32)x : (u32)(s32)(s8)x; }
    }
}

static u32 unpack_bytes(u32 cmd, u32 num) {
    if (num == 0) num = 256;
    u32 vn = (cmd >> 2) & 3, vl = cmd & 3;
    u32 bits = (vn == 3 && vl == 3) ? 16 : (32 >> vl) * (vn + 1);
    u32 n = num;
    if (v1.wl > v1.cl) n = v1.cl * (num / v1.wl) + std::min(num % v1.wl, v1.cl);
    return (n * bits + 7) / 8;
}

// Fast path for the common case (no write mask, MODE 0): one specialised loop per format.
template <int VN, int VL, bool USN>
static void unpack_fast(const u8* src, u32 addr, u32 num, u32 cl, u32 wl) {
    constexpr int bits = 32 >> VL, ncomp = VN + 1;
    constexpr bool v45 = VN == 3 && VL == 3;
    constexpr u32 in_bytes = v45 ? 2 : (u32)(bits / 8) * ncomp;
    u32 cycle = 0;
    for (u32 w = 0; w < num; w++) {
        u32 val[4];
        if constexpr (v45) {
            u16 p; std::memcpy(&p, src, 2);
            val[0] = (p & 0x1f) << 3; val[1] = ((p >> 5) & 0x1f) << 3; val[2] = ((p >> 10) & 0x1f) << 3; val[3] = (p >> 15) << 7;
        } else {
            u32 e[4];
            for (int k = 0; k < ncomp; k++) {
                if constexpr (bits == 32) std::memcpy(&e[k], src + k * 4, 4);
                else if constexpr (bits == 16) { u16 x; std::memcpy(&x, src + k * 2, 2); e[k] = USN ? (u32)x : (u32)(s32)(s16)x; }
                else { u8 x = src[k]; e[k] = USN ? (u32)x : (u32)(s32)(s8)x; }
            }
            if constexpr (ncomp == 1) val[0] = val[1] = val[2] = val[3] = e[0];
            else if constexpr (ncomp == 2) { val[0] = e[0]; val[1] = e[1]; val[2] = e[0]; val[3] = e[1]; }
            else if constexpr (ncomp == 3) { val[0] = e[0]; val[1] = e[1]; val[2] = e[2]; val[3] = 0; }
            else { val[0] = e[0]; val[1] = e[1]; val[2] = e[2]; val[3] = e[3]; }
        }
        src += in_bytes;
        std::memcpy(g_vu1_mem + ((addr * 16) & 0x3ff0), val, 16);
        cycle++; addr++;
        if (cycle == wl) { addr += cl - wl; cycle = 0; }
    }
}
// General case (write mask, MODE 1/2 row add, or wl > cl filling): same loop as do_unpack_slow, with the
// element decode specialised per format and the per-row mask decoded once.
template <int VN, int VL, bool USN>
static void unpack_general(const u8* src, u32 addr, u32 num, u32 cl, u32 wl, bool masked) {
    constexpr int bits = 32 >> VL, ncomp = VN + 1;
    constexpr bool v45 = VN == 3 && VL == 3;
    constexpr u32 in_bytes = v45 ? 2 : (u32)(bits / 8) * ncomp;
    u8 mrow[4][4];
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) mrow[r][k] = masked ? (v1.mask >> (r * 8 + k * 2)) & 3 : 0;
    const u32 mode = v1.mode;
    u32 cycle = 0;
    for (u32 w = 0; w < num; w++) {
        bool from_data = (wl <= cl) || (cycle < cl);
        u32 val[4] = {0, 0, 0, 0};
        if (from_data) {
            if constexpr (v45) {
                u16 p; std::memcpy(&p, src, 2);
                val[0] = (p & 0x1f) << 3; val[1] = ((p >> 5) & 0x1f) << 3; val[2] = ((p >> 10) & 0x1f) << 3; val[3] = (p >> 15) << 7;
            } else {
                u32 e[4];
                for (int k = 0; k < ncomp; k++) {
                    if constexpr (bits == 32) std::memcpy(&e[k], src + k * 4, 4);
                    else if constexpr (bits == 16) { u16 x; std::memcpy(&x, src + k * 2, 2); e[k] = USN ? (u32)x : (u32)(s32)(s16)x; }
                    else { u8 x = src[k]; e[k] = USN ? (u32)x : (u32)(s32)(s8)x; }
                }
                if constexpr (ncomp == 1) val[0] = val[1] = val[2] = val[3] = e[0];
                else if constexpr (ncomp == 2) { val[0] = e[0]; val[1] = e[1]; val[2] = e[0]; val[3] = e[1]; }
                else if constexpr (ncomp == 3) { val[0] = e[0]; val[1] = e[1]; val[2] = e[2]; }
                else { val[0] = e[0]; val[1] = e[1]; val[2] = e[2]; val[3] = e[3]; }
            }
            src += in_bytes;
        }
        u32* dst = (u32*)(g_vu1_mem + ((addr * 16) & 0x3ff0));
        u32 row_idx = cycle < 3 ? cycle : 3;
        for (int k = 0; k < 4; k++) {
            u32 m = mrow[row_idx][k];
            if (!from_data && !masked) m = 1;
            u32 out;
            if (m == 0) {
                out = val[k];
                if (mode == 1) out += v1.row[k];
                else if (mode == 2) { out += v1.row[k]; v1.row[k] = out; }
            } else if (m == 1) out = v1.row[k];
            else if (m == 2) out = v1.col[row_idx];
            else continue;
            dst[k] = out;
        }
        cycle++; addr++;
        if (wl <= cl) { if (cycle == wl) { addr += cl - wl; cycle = 0; } }
        else if (cycle == wl) cycle = 0;
    }
}
typedef void (*UnpackGenFn)(const u8*, u32, u32, u32, u32, bool);
#define UNG(vn, vl) {unpack_general<vn, vl, false>, unpack_general<vn, vl, true>}
static const UnpackGenFn kUnpackGen[16][2] = { UNG(0,0), UNG(0,1), UNG(0,2), UNG(0,3), UNG(1,0), UNG(1,1), UNG(1,2), UNG(1,3),
                                               UNG(2,0), UNG(2,1), UNG(2,2), UNG(2,3), UNG(3,0), UNG(3,1), UNG(3,2), UNG(3,3) };
#undef UNG
typedef void (*UnpackFn)(const u8*, u32, u32, u32, u32);
#define UNP(vn, vl) {unpack_fast<vn, vl, false>, unpack_fast<vn, vl, true>}
static const UnpackFn kUnpack[16][2] = { UNP(0,0), UNP(0,1), UNP(0,2), UNP(0,3), UNP(1,0), UNP(1,1), UNP(1,2), UNP(1,3),
                                         UNP(2,0), UNP(2,1), UNP(2,2), UNP(2,3), UNP(3,0), UNP(3,1), UNP(3,2), UNP(3,3) };
#undef UNP

static void do_unpack_slow(u32 code, const u8* data) {
    u32 cmd = (code >> 24) & 0x7f, num = (code >> 16) & 0xff, imm = code & 0xffff;
    if (num == 0) num = 256;
    u32 vn = (cmd >> 2) & 3, vl = cmd & 3;
    bool usn = imm & 0x4000, masked = cmd & 0x10;
    u32 addr = (imm & 0x3ff) + ((imm & 0x8000) ? v1.tops : 0);
    int bits = 32 >> vl;
    int ncomp = vn + 1;
    bool v45 = (vn == 3 && vl == 3);
    u32 in_bytes = v45 ? 2 : (u32)(bits / 8) * ncomp;
    u32 cl = v1.cl ? v1.cl : 1, wl = v1.wl ? v1.wl : 1;
    u32 cycle = 0;
    const u8* src = data;
    for (u32 w = 0; w < num; w++) {
        bool from_data = (wl <= cl) || (cycle < cl);
        u32 val[4] = {0, 0, 0, 0};
        if (from_data) {
            if (v45) {
                u16 p; std::memcpy(&p, src, 2);
                val[0] = (p & 0x1f) << 3; val[1] = ((p >> 5) & 0x1f) << 3; val[2] = ((p >> 10) & 0x1f) << 3; val[3] = (p >> 15) << 7;
            } else if (ncomp == 1) {
                u32 x = elem(src, bits, 0, usn); val[0] = val[1] = val[2] = val[3] = x;
            } else {
                for (int k = 0; k < ncomp; k++) val[k] = elem(src, bits, k, usn);
                if (ncomp == 2) { val[2] = val[0]; val[3] = val[1]; }
            }
            src += in_bytes;
        }
        u32* dst = (u32*)(g_vu1_mem + ((addr * 16) & 0x3ff0));
        u32 row_idx = std::min(cycle, 3u);
        for (int k = 0; k < 4; k++) {
            u32 m = masked ? (v1.mask >> (row_idx * 8 + k * 2)) & 3 : 0;
            if (!from_data && !masked) m = 1;
            u32 out;
            switch (m) {
                case 0:
                    out = val[k];
                    if (v1.mode == 1) out += v1.row[k];
                    else if (v1.mode == 2) { out += v1.row[k]; v1.row[k] = out; }
                    break;
                case 1: out = v1.row[k]; break;
                case 2: out = v1.col[row_idx]; break;
                default: continue;                                  // write protected
            }
            dst[k] = out;
        }
        cycle++; addr++;
        if (wl <= cl) { if (cycle == wl) { addr += cl - wl; cycle = 0; } }
        else if (cycle == wl) cycle = 0;
    }
}
static void do_unpack(u32 code, const u8* data) {
    u32 cmd = (code >> 24) & 0x7f, num = (code >> 16) & 0xff, imm = code & 0xffff;
    u32 n = num ? num : 256; u32 cl = v1.cl ? v1.cl : 1, wl = v1.wl ? v1.wl : 1;
    u32 fmt = cmd & 0xf;
    if (fmt == 0x3 || fmt == 0x7 || fmt == 0xb) { do_unpack_slow(code, data); return; }   // invalid formats
    u32 addr = (imm & 0x3ff) + ((imm & 0x8000) ? v1.tops : 0);
    const int usn = (imm & 0x4000) ? 1 : 0;
    // fast path: no write mask, MODE 0, writing at least as many vectors as skipping; otherwise the general one
    const bool simple = !(cmd & 0x10) && v1.mode == 0 && wl <= cl;
    static const bool check = std::getenv("MVP_UNPACKCHECK") != nullptr;      // compare with the reference path
    if (!check) {
        if (simple) kUnpack[fmt][usn](data, addr, n, cl, wl); else kUnpackGen[fmt][usn](data, addr, n, cl, wl, (cmd & 0x10) != 0);
        return;
    }
    static u8 before[0x4000], fast[0x4000]; static u64 checked = 0, bad = 0;
    u32 row_before[4]; std::memcpy(row_before, v1.row, sizeof row_before);
    std::memcpy(before, g_vu1_mem, 0x4000);
    if (simple) kUnpack[fmt][usn](data, addr, n, cl, wl); else kUnpackGen[fmt][usn](data, addr, n, cl, wl, (cmd & 0x10) != 0);
    u32 row_fast[4]; std::memcpy(row_fast, v1.row, sizeof row_fast); std::memcpy(v1.row, row_before, sizeof row_before);
    std::memcpy(fast, g_vu1_mem, 0x4000); std::memcpy(g_vu1_mem, before, 0x4000);
    do_unpack_slow(code, data);
    checked++;
    if ((std::memcmp(fast, g_vu1_mem, 0x4000) || std::memcmp(row_fast, v1.row, sizeof row_fast)) && bad++ < 10)
        fprintf(stderr, "unpack mismatch cmd=%02x num=%u imm=%04x cl=%u wl=%u mode=%u %s\n", cmd, n, imm, cl, wl, v1.mode, simple ? "fast" : "general");
    if ((checked & 0xfffff) == 0) fprintf(stderr, "unpack check: %llu checked, %llu bad\n", (unsigned long long)checked, (unsigned long long)bad);
}

// ---------------------------------------------------------------- VIFcode execution
void vu1_execute(u32 start_pc);                     // vu1.cpp
void vu1_code_uploaded(u32 addr, const u8* data, u32 bytes);

u64 g_prof_vu1 = 0, g_prof_gif = 0;
static void mscal(u32 addr) {
    v1.top = v1.tops; v1.itop = v1.itops;
    v1.dbf ^= 1;
    v1.tops = v1.base + (v1.dbf ? v1.ofst : 0);
    s_vu1_calls++;
    u64 t0 = prof_time_ns();
    vu1_execute(addr);
    g_prof_vu1 += prof_time_ns() - t0;
}

// Consume as many complete VIFcodes as possible from n words at w; stops on an I-bit stall. Returns the words
// consumed. Payloads are used where they are: a DMA block is parsed straight out of the game's memory (it used to
// be copied into the FIFO first, and its last packet -- usually a whole texture -- once more into a zeroed
// buffer: 45 MB a second in a match, about 4% of the main thread in memcpy and memset).
static u8 s_vif_tail[4096 + 32];
static size_t vif1_parse(const u32* w, size_t n) {
    size_t i = 0;
    while (!v1.stalled && i < n) {
        u32 code = w[i];
        u32 cmd = (code >> 24) & 0x7f, num = (code >> 16) & 0xff, imm = code & 0xffff;
        u32 need = 0;                                    // payload words
        if (cmd == 0x20) need = 1;
        else if (cmd == 0x30 || cmd == 0x31) need = 4;
        else if (cmd == 0x4a) need = (num ? num : 256) * 2;
        else if (cmd == 0x50 || cmd == 0x51) need = (imm ? imm : 65536) * 4;
        else if (cmd >= 0x60) need = (unpack_bytes(cmd, num) + 3) / 4;
        if (n - i < 1 + need) break;                      // wait for more data
        // payload: in place (UNPACK may read a few bytes past its end, so it is copied when it is the last thing there)
        const u8* data = (const u8*)(w + i + 1);
        if (cmd >= 0x60 && n - i < 1 + need + 4 && need * 4 <= 4096) {
            if (need) std::memcpy(s_vif_tail, data, need * 4);
            std::memset(s_vif_tail + need * 4, 0, 16); data = s_vif_tail;
        }
        i += 1 + need;
        v1.code = code;
        switch (cmd) {
        case 0x00: break;                                                   // NOP
        case 0x01: v1.cl = imm & 0xff; v1.wl = (imm >> 8) & 0xff; break;    // STCYCL
        case 0x02: v1.ofst = imm & 0x3ff; v1.dbf = 0; v1.tops = v1.base; break;
        case 0x03: v1.base = imm & 0x3ff; break;
        case 0x04: v1.itops = imm & 0x3ff; break;
        case 0x05: v1.mode = imm & 3; break;
        case 0x06: break;                                                   // MSKPATH3
        case 0x07: v1.mark = imm; v1.mrk = true; break;
        case 0x10: case 0x11: case 0x13: break;                             // FLUSHE/FLUSH/FLUSHA (VU1 runs synchronously)
        case 0x14: mscal(imm * 8); break;                                   // MSCAL
        case 0x15: mscal(imm * 8); break;                                   // MSCALF
        case 0x17: mscal(0xffffffffu); break;                               // MSCNT: continue at last PC
        case 0x20: std::memcpy(&v1.mask, data, 4); break;                   // STMASK
        case 0x30: std::memcpy(v1.row, data, 16); break;                    // STROW
        case 0x31: std::memcpy(v1.col, data, 16); break;                    // STCOL
        case 0x4a: {                                                        // MPG
            u32 a = imm * 8;
            for (u32 k = 0; k < need; k++) std::memcpy(g_vu1_code + ((a + k * 4) & 0x3fff), data + k * 4, 4);
            vu1_code_uploaded(a, data, need * 4);
            break;
        }
        case 0x50: case 0x51: gs_gif_write(data, need / 4, 2); break;       // DIRECT/DIRECTHL -> PATH2
        default:
            if (cmd >= 0x60) do_unpack(code, data);
            else rlog("vif1", "unknown VIFcode %08x", code);
        }
        if ((code & 0x80000000u) && cmd != 0x07) {                          // I bit: interrupt + stall
            v1.stalled = true;
            v1.pending_int = true;
        }
    }
    return i;
}
// raised when the FIFO is in order again: the handler may resume VIF1 (FBRST), which re-enters vif1_run
static bool gate_vif();
static inline void vif1_raise() { if (v1.pending_int) { v1.pending_int = false; if (!gate_vif()) gt_raise_intc(5); } }
static void vif1_run() {
    if (!v1.fifo.empty()) { v1.fifo.rd += vif1_parse(v1.fifo.at(0), v1.fifo.size()); v1.fifo.compact(); }
    vif1_raise();
}

// ---------------------------------------------------------------- DMA channel state (source chain)
struct Chan {
    bool active = false;
    u32 base = 0, chcr = 0, madr = 0, qwc = 0, tadr = 0, asr[2] = {0, 0};
    int sp = 0;
    bool last = false;        // current data block is the last one
};
static Chan s_vif1_ch, s_gif_ch;
static bool vt_worker();                         // on the vertex thread (below)

// Fetch next tag; returns false on a bad address.
static bool chain_next_tag(Chan& ch, void (*tte)(const u8*)) {
    const u8* tp = dma_mem(ch.tadr);
    if (!tp) { rlog("dma", "bad tag address %08x", ch.tadr); ch.last = true; ch.qwc = 0; return false; }
    u64 tag; std::memcpy(&tag, tp, 8);
    u32 tq = (u32)(tag & 0xffff), id = (u32)(tag >> 28) & 7;
    u32 addr = (u32)(tag >> 32) & 0x7ffffff0u;
    if (tag >> 63) addr |= 0x80000000u;
    bool irq = (tag >> 31) & 1;
    const u32 tag_hi = (u32)(tag >> 16) & 0xffff; if (!vt_worker()) g_dma_last_tag_hi = tag_hi;
    ch.chcr = (ch.chcr & 0xffff) | (tag_hi << 16);
    if ((ch.chcr & 0x40) && tte) tte(tp + 8);
    u32 cur = ch.tadr;
    ch.qwc = tq;
    switch (id) {
    case 0: ch.madr = addr; ch.tadr = cur + 16; ch.last = true; break;             // refe
    case 1: ch.madr = cur + 16; ch.tadr = cur + 16 + tq * 16; break;               // cnt
    case 2: ch.madr = cur + 16; ch.tadr = addr; break;                             // next
    case 3: case 4: ch.madr = addr; ch.tadr = cur + 16; break;                     // ref / refs
    case 5: ch.madr = cur + 16; if (ch.sp < 2) ch.asr[ch.sp++] = cur + 16 + tq * 16; ch.tadr = addr; break;  // call
    case 6: ch.madr = cur + 16; if (ch.sp > 0) ch.tadr = ch.asr[--ch.sp]; else ch.last = true; break;       // ret
    case 7: ch.madr = cur + 16; ch.last = true; break;                             // end
    }
    if (irq && (ch.chcr & 0x80)) ch.last = true;
    return true;
}

static void chan_finish(Chan& ch, int idx) {
    ch.active = false;
    gt_set_reg(ch.base, ch.chcr & ~0x100u);
    gt_set_reg(ch.base + 0x10, ch.madr); gt_set_reg(ch.base + 0x20, 0); gt_set_reg(ch.base + 0x30, ch.tadr);
    gt_dma_done(idx);
}

static const bool s_vif_copy = std::getenv("MVP_VIF_COPY") != nullptr;      // debugging: always through the FIFO
void vif1_run_pub() { vif1_run(); }
static void vif1_tte(const u8* p) { u32 w[2]; std::memcpy(w, p, 8); v1.fifo.push_back(w[0]); v1.fifo.push_back(w[1]); }

static void vif1_dma_pump() {
    Chan& ch = s_vif1_ch;
    vif1_run();
    for (int guard = 0; ch.active && guard < 1000000; guard++) {
        if (v1.stalled) return;                      // resumes on FBRST.STC
        if (ch.qwc) {
            const u8* p = dma_mem(ch.madr);
            const size_t n = (size_t)ch.qwc * 4;
            s_vif1_qwords += ch.qwc;
            ch.madr += ch.qwc * 16; ch.qwc = 0;
            if (p && v1.fifo.empty() && !s_vif_copy) {      // nothing waiting: parse the block where it is
                const size_t used = vif1_parse((const u32*)p, n);
                if (used < n) v1.fifo.append((const u32*)p + used, n - used);     // an incomplete packet, or stalled
                vif1_raise();
                continue;
            }
            if (p) v1.fifo.append((const u32*)p, n);
            vif1_run();
            continue;
        }
        u32 mode = (ch.chcr >> 2) & 3;
        if (mode == 0 || ch.last) {
            if (v1.stalled) return;
            chan_finish(ch, 1);
            return;
        }
        chain_next_tag(ch, vif1_tte);
    }
}

u64 g_game_frames = 0;
static const bool s_fps_log = std::getenv("MVP_FPS") != nullptr;
static const u64 s_t0 = host_time_ns();          // EAGL kicks one VIF1 chain per rendered frame
static void vt_frame(u64 frame);
u64 g_draw_ns = 0;                                // the work on the 3D lists of the frames, with what goes to the graphics card
static void vif1_dma_exec(u32 base, u32 chcr, u32 madr, u32 qwc, u32 tadr, u64 frame) {
    Chan& ch = s_vif1_ch;
    vt_frame(frame);
    ch.active = true; ch.base = base; ch.chcr = chcr;
    ch.madr = madr; ch.qwc = qwc; ch.tadr = tadr;
    ch.sp = 0; ch.last = false;
    const u64 t0 = host_time_ns(); vif1_dma_pump(); g_draw_ns += host_time_ns() - t0;
}
void gt_push_kick(int ch, u32 base, u32 chcr, u32 madr, u32 qwc, u32 tadr, u64 frame);
static void vif1_dma(u32 base, u32 chcr) {
    g_game_frames++; { extern void pace_game_frame(); pace_game_frame(); } { extern void pad_trace(const char*); pad_trace("the vblank starts the list"); }
    extern void sim_timing_frame(u64); sim_timing_frame(host_time_ns());   // real-time step for this frame
    static const int s_fps_n = std::getenv("MVP_FPS") ? std::max(20, std::atoi(std::getenv("MVP_FPS"))) : 300; if (s_fps_log && g_game_frames % s_fps_n == 0) {        // MVP_FPS=1: print speed every 300 frames
        static u64 last_t = 0, last_vb = 0, last_tk = 0; extern u64 kernel_vblank_count();
        u64 t = host_time_ns(), vb = kernel_vblank_count(), tk = g_sim_ticks;
        float step; std::memcpy(&step, &g_sim_dt_bits[0], 4);
        if (last_t) fprintf(stderr, "[fps] t=%.1fs frame %llu: %.1f frames/s, %.1f vblanks/s, %.1f sim ticks/s x %.2f ms = %.0f%% game speed\n", (t - s_t0) / 1e9,
                            (unsigned long long)g_game_frames, s_fps_n * 1e9 / (t - last_t), (vb - last_vb) * 1e9 / (t - last_t),
                            (tk - last_tk) * 1e9 / (t - last_t), step * 1000, (tk - last_tk) * step * 1e11 / (t - last_t)); if (last_t) { extern u64 g_vt_ahead, g_vt_dropped, g_vt_wait_ns; static u64 w0 = 0; fprintf(stderr, "[fps] clock %u, lists ahead %llu, put back %llu, waited %.2f ms a frame\n", *(u32*)(g_ram + 0x858af4), (unsigned long long)g_vt_ahead, (unsigned long long)g_vt_dropped, (g_vt_wait_ns - w0) / 1e6 / s_fps_n); w0 = g_vt_wait_ns; }
        last_t = t; last_vb = vb; last_tk = tk;
    }
    gt_push_kick(1, base, chcr, (u32)hw_reg(base + 0x10), (u32)hw_reg(base + 0x20), (u32)hw_reg(base + 0x30), g_game_frames);
}

static bool gate_gif(u32 chcr);
static void gif_dma_exec(u32 base, u32 chcr, u32 madr, u32 qwc, u32 tadr) {
    Chan& ch = s_gif_ch;
    ch.active = true; ch.base = base; ch.chcr = chcr;
    ch.madr = madr; ch.qwc = qwc; ch.tadr = tadr;
    ch.sp = 0; ch.last = false;
    s_gif_kicks++;
    for (int guard = 0; guard < 1000000; guard++) {
        if (ch.qwc) {
            if (const u8* p = dma_mem(ch.madr)) gs_gif_write(p, ch.qwc, 3);
            s_gif_qwords += ch.qwc;
            ch.madr += ch.qwc * 16; ch.qwc = 0;
            continue;
        }
        if (((ch.chcr >> 2) & 3) == 0 || ch.last) break;
        chain_next_tag(ch, nullptr);
    }
    if (gate_gif(ch.chcr)) { ch.active = false; return; }
    chan_finish(ch, 2);
}
// The game's textures (GIF channel) and its 3D lists (VIF1) run side by side and meet about a hundred times a frame: each stops at a mark and raises an interrupt, and the
// handler that comes second (0x593158, 0x593280) counts both and starts both again. On the vertex thread every one of these would have to wait for the main thread to get
// round to it. So the meeting is done here, as the two handlers do it: first the textures, then the lists. (Their counters stay at 0: the game only looks whether they are the same.)
static bool s_gate_on = false;
static bool gate_vif() {
    if (!s_gate_on || !vt_worker() || v1.code == 0x91000000u) return false;       // (that code asks for something else: the handler's)
    s_gate_vif = true; return true;
}
static bool gate_gif(u32 chcr) {
    if (!s_gate_on || !vt_worker() || ((chcr >> 28) & 7) != 1) return false;
    s_gate_gif = true; return true;
}
static void gate_run() {
    while (s_gate_vif && s_gate_gif) {
        s_gate_vif = s_gate_gif = false;
        Chan& g = s_gif_ch; gif_dma_exec(g.base, 388, g.madr, 0, g.tadr);
        v1.stalled = false; const u64 t0 = host_time_ns(); vif1_dma_pump(); g_draw_ns += host_time_ns() - t0;
    }
}
static bool gate_wanted() {                      // main thread, at every kick: are these two the ones that answer, and are they the game's own?
    extern int kernel_handlers(bool dmac, int cause, u32 fn); extern bool g_mod_code; extern u8 g_mod_fn[];
    static const bool off = std::getenv("MVP_GATE") && std::getenv("MVP_GATE")[0] == '0'; if (off) return false;
    auto changed = [](u32 a) { return g_mod_code && (g_mod_fn[(a - 0x100000u) >> 5] >> ((a >> 2) & 7) & 1); };
    return kernel_handlers(false, 5, 0x593158) == 1 && kernel_handlers(true, 2, 0x593280) == 1 && !changed(0x593158) && !changed(0x593280);
}
static void gif_dma(u32 base, u32 chcr) {
    gt_push_kick(2, base, chcr, (u32)hw_reg(base + 0x10), (u32)hw_reg(base + 0x20), (u32)hw_reg(base + 0x30), g_game_frames);
}

// DMA handlers return true if they completed the transfer themselves (asynchronously).
void gs_dma_init() {
    hw_set_dma_handler(1, vif1_dma);
    hw_set_dma_handler(2, gif_dma);
}
bool gs_dma_is_async(int ch) { return ch == 1 || ch == 2; }
void gs_dma_stats() {
    if (g_host_timing) fprintf(stderr, "time: VU1 %.1fs (incl. XGKICK rendering), GS(all paths) %.1fs\n", g_prof_vu1 / 1e9, g_prof_gif / 1e9);
    fprintf(stderr, "graphics: %llu GIF qwords (%llu kicks), %llu VIF1 qwords, %llu VU1 programs run\n",
            (unsigned long long)s_gif_qwords, (unsigned long long)s_gif_kicks, (unsigned long long)s_vif1_qwords,
            (unsigned long long)s_vu1_calls);
    extern u64 vu1_mpg_count(); extern u64 vu1_instr_count();
    fprintf(stderr, "VU1: %llu MPG uploads, %llu instruction pairs\n", (unsigned long long)vu1_mpg_count(), (unsigned long long)vu1_instr_count());
    gs_stats();
}

// ---------------------------------------------------------------- graphics thread
// VIF1 (unpack, VU1 microprograms), GIF parsing and primitive setup run on their own thread, fed in order
// by the EE through a command ring: DMA kicks, VIF1/GIF FIFO writes, VIF1 FBRST, GS privileged register
// writes and vsyncs. Its side effects on EE-visible state (DMA channel registers, DMA/INTC interrupts, GS
// SIGNAL/FINISH) go back as events applied by the main thread in deliver_events, so the EE keeps running
// its game logic while the previous frame is being transformed and drawn. Experimental: MVP_GS_THREAD=1 enables it.
// Status reads of VIF1/GIF/GS registers and every vblank synchronise with it (EAGL's render watchdog
// times out otherwise); on a 4-core test machine that costs more than the overlap gains, so it is off.
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#ifndef _WIN32
#include <pthread.h>
#include <csignal>
#endif
enum { GT_AHEAD, GT_KICK_VIF1, GT_KICK_GIF, GT_VIF1_REG, GT_VIF1_FIFO, GT_GIF_FIFO, GT_GS_PRIV, GT_VSYNC };
struct GtCmd { u8 op; u32 a, b, c, d, e; u64 v; u32 w[4]; };
static const u32 GT_CAP = 1 << 14;
static GtCmd s_gt[GT_CAP];
static std::atomic<u32> s_gt_head{0}, s_gt_tail{0};    // head: produced (main), tail: consumed (graphics thread)
static std::atomic<bool> s_gt_busy{false};
static std::atomic<int> s_gt_pending_frames{0};
static bool s_gt_on = false, s_gt_started = false;
static const bool s_gt_lockstep = std::getenv("MVP_GT_SYNC") != nullptr;
void gt_sync();
static thread_local bool t_on_gt = false;
static std::mutex s_gt_mx; static std::condition_variable s_gt_cv;
struct GtEvent { u8 kind; u32 a; u64 v; };           // 0 intc, 1 set reg, 2 dma done, 3 gs event
static std::mutex s_ev_mx; static std::vector<GtEvent> s_ev; static std::atomic<bool> s_ev_any{false};
static std::condition_variable s_ev_cv;        // signalled when the graphics thread posts an event

void gs_priv_write(u32 addr, u64 v); void gs_vsync_exec();
// ---- the drawing thread
// The GS, with the graphics card's context, on a thread of its own (setting draw_thread). The main thread hands it everything in the order in which it did it itself before:
// stretches of the vertex thread's ring (below), register writes and vblanks, what the game's functions tell the broadcast's pictures (dt_post), and the window's picture,
// which it waits for (dt_call). Before every vblank it waits until all of it is done, so the game sees the graphics as it does without this thread; only its own work of the
// next frame and the drawing of this one go on side by side. What needs the context on the main thread (menus, a change of the window) borrows it for that time (dt_borrow).
#include <functional>
#include "settings.h"
static bool s_dt = false; static int s_dt_lent = 0; static thread_local bool t_on_dt = false;
enum { DT_VO, DT_TAIL, DT_CMD, DT_CALL };
struct DtCmd { u8 op = 0; u64 a = 0, b = 0; GtCmd c{}; std::function<void()> fn; };
static const u32 DT_CAP = 1 << 12; static DtCmd s_dq[DT_CAP]; alignas(64) static std::atomic<u32> s_dq_head{0}; alignas(64) static std::atomic<u32> s_dq_tail{0};
static std::mutex s_dq_mx; static std::condition_variable s_dq_cv; static std::atomic<bool> s_dt_sleeps{false};
u64 g_dt_wait_ns = 0, g_dt_busy_ns = 0; void host_sent_messages(); static inline void vt_pause(); static void dt_exec(DtCmd& d);
static bool dt_idle() { return s_dq_tail.load(std::memory_order_acquire) == s_dq_head.load(std::memory_order_relaxed); } bool dt_free() { return dt_idle(); }
static void dt_push(DtCmd&& d) {
    const u32 h = s_dq_head.load(std::memory_order_relaxed); while (h - s_dq_tail.load(std::memory_order_acquire) >= DT_CAP) std::this_thread::yield();
    s_dq[h % DT_CAP] = std::move(d); s_dq_head.store(h + 1, std::memory_order_seq_cst);
    if (s_dt_sleeps.load(std::memory_order_seq_cst)) { std::lock_guard<std::mutex> lk(s_dq_mx); s_dq_cv.notify_one(); }
}
static void dt_wait() {                             // main thread: until everything is drawn
    if (!s_dt || t_on_dt || dt_idle()) return;
    const u64 t0 = host_time_ns(); u64 told = t0;
    for (int n = 0; !dt_idle();) { vt_pause(); if ((++n & 255) == 0) { std::this_thread::yield(); const u64 t = host_time_ns(); if (t - told > 4000000) { told = t; host_sent_messages(); } } }      // (the driver may ask the window something, and that is the main thread's)
    g_dt_wait_ns += host_time_ns() - t0;
}
static void thread_first() {      // (a Mac may put a thread that says nothing on its slow cores)
#if defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
}
static void dt_main() {
    thread_first(); t_on_dt = true; { extern void host_thread_cores(bool); host_thread_cores(true); } { extern void prof_thread(const char*); prof_thread("draw"); }
    for (int idle = 0;;) {
        const u32 t = s_dq_tail.load(std::memory_order_relaxed);
        if (t != s_dq_head.load(std::memory_order_acquire)) { const u64 t0 = host_time_ns(); DtCmd& d = s_dq[t % DT_CAP]; dt_exec(d); d.fn = nullptr; s_dq_tail.store(t + 1, std::memory_order_release); g_dt_busy_ns += host_time_ns() - t0; idle = 0; continue; }
        if (++idle < 4000) { vt_pause(); if ((idle & 63) == 0) std::this_thread::yield(); continue; }
        { extern void frontend_ring(); frontend_ring(); }
        std::unique_lock<std::mutex> lk(s_dq_mx); s_dt_sleeps = true; if (s_dq_tail.load() == s_dq_head.load(std::memory_order_seq_cst)) s_dq_cv.wait_for(lk, std::chrono::milliseconds(2)); s_dt_sleeps = false;
    }
}
bool dt_active() { return s_dt; }
void dt_post(std::function<void()> f) { if (!s_dt || t_on_dt || s_dt_lent) { f(); return; } DtCmd d; d.op = DT_CALL; d.fn = std::move(f); dt_push(std::move(d)); }       // in its turn, without waiting
void dt_call(const std::function<void()>& f) { if (!s_dt || t_on_dt || s_dt_lent) { f(); return; } DtCmd d; d.op = DT_CALL; d.fn = f; dt_push(std::move(d)); dt_wait(); }
void dt_finish() { dt_wait(); }
void frontend_context(bool here);                   // the graphics card's context to this thread, or away from it
void dt_borrow() { if (!s_dt || t_on_dt) return; if (!s_dt_lent) { dt_call([] { frontend_context(false); }); frontend_context(true); } s_dt_lent++; }
void dt_return() { if (!s_dt || t_on_dt || !s_dt_lent) return; if (s_dt_lent == 1) { frontend_context(false); s_dt_lent = 0; dt_call([] { frontend_context(true); }); } else s_dt_lent--; }
static const bool s_gt_debug = std::getenv("MVP_GT_DEBUG") != nullptr;
static void vt_out_cmd(const GtCmd& c);
static void ahead_exec(const GtCmd& c);
static void gt_exec(const GtCmd& c) {
    if (s_gt_debug && c.op != GT_GS_PRIV && c.op != GT_VSYNC) rlog("gt-cmd", "op=%u a=%08x b=%08x c=%08x d=%x e=%08x", c.op, c.a, c.b, c.c, c.d, c.e);
    if (vt_worker() && c.op != GT_AHEAD && c.op != GT_KICK_VIF1 && c.op != GT_KICK_GIF && c.op != GT_VIF1_REG && c.op != GT_VIF1_FIFO) { vt_out_cmd(c); return; }        // the main thread's, in its turn
    if (s_dt && !t_on_dt && !t_on_gt && (c.op == GT_GIF_FIFO || c.op == GT_GS_PRIV || c.op == GT_VSYNC)) { DtCmd d; d.op = DT_CMD; d.c = c; dt_push(std::move(d)); return; }
    switch (c.op) {
    case GT_AHEAD: ahead_exec(c); break;
    case GT_KICK_VIF1: s_gate_on = c.w[0] != 0; s_gate_vif = false; vif1_dma_exec(c.a, c.b, c.c, c.d, c.e, c.v); gate_run(); s_gt_pending_frames--; break;
    case GT_KICK_GIF: s_gate_on = c.w[0] != 0; s_gate_gif = false; gif_dma_exec(c.a, c.b, c.c, c.d, c.e); gate_run(); break;
    case GT_VIF1_REG: vif1_write_reg_exec(c.a, c.b); gate_run(); break;
    case GT_VIF1_FIFO: vif1_fifo_write_exec(c.w); break;
    case GT_GIF_FIFO: gs_gif_write((const u8*)c.w, 1, 3); break;
    case GT_GS_PRIV: gs_priv_write(c.a, c.v); break;
    case GT_VSYNC: gs_vsync_exec(); break;
    }
}
// ---- the vertex thread
// A frame's work for the graphics is two halves of about the same size: VIF1 with the VU1 programs, which turn the 3D lists into packets, and the GS, which turns the packets
// into draw calls. The second half stays on the main thread (the window and the graphics card's context belong to it); the first runs on a thread of its own while the
// game is already working on its next frame. What leaves VIF1 and VU1 goes through a long ring, in the order in which it would have happened: packets, interrupts, registers,
// and all commands in between. The main thread takes it out whenever it looks for events, and before every vblank all of it. MVP_VT=0: as before, one after the other.
static bool s_vt = false, s_vt_draining = false, s_ahead = false;
static bool vt_worker() { return s_vt && t_on_gt; }
bool gt_vt_worker() { return vt_worker(); } bool gt_vt() { return s_vt; }
enum { VO_GIF, VO_GIF_AT, VO_EVENT, VO_CMD, VO_FRAME, VO_SKIP };
struct VoHead { u32 op, a, n, size; };                              // size: of the whole record, a multiple of 16
static const size_t VO_CAP = (size_t)32 << 20; static u8* s_vo = nullptr;
alignas(64) static std::atomic<u64> s_vo_head{0}; alignas(64) static std::atomic<u64> s_vo_tail{0};
static u64 s_vo_read = 0; static inline u64 vo_at() { return s_dt ? s_vo_read : s_vo_tail.load(std::memory_order_relaxed); }      // how far the main thread is in it (with a drawing thread the tail is that one's)
static inline void vt_pause() {
#if defined(__x86_64__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ __volatile__("yield");
#endif
}
static u8* vo_begin(size_t size) {                                  // room for one record in one piece
    u64 h = s_vo_head.load(std::memory_order_relaxed); const size_t at = h % VO_CAP;
    if (at + size > VO_CAP) {
        const size_t rest = VO_CAP - at; while (h + rest - s_vo_tail.load(std::memory_order_acquire) > VO_CAP) std::this_thread::yield();
        VoHead k{VO_SKIP, 0, 0, (u32)rest}; std::memcpy(s_vo + at, &k, sizeof k); h += rest; s_vo_head.store(h, std::memory_order_release);
    }
    while (h + size - s_vo_tail.load(std::memory_order_acquire) > VO_CAP) std::this_thread::yield();
    return s_vo + h % VO_CAP;
}
static void vo_end(size_t size) { s_vo_head.store(s_vo_head.load(std::memory_order_relaxed) + size, std::memory_order_release); }
static void vo_put(u32 op, u32 a, const void* p, size_t n) { const size_t size = 16 + ((n + 15) & ~(size_t)15); u8* o = vo_begin(size); VoHead k{op, a, (u32)n, (u32)size}; std::memcpy(o, &k, 16); if (n) std::memcpy(o + 16, p, n); vo_end(size); }
void vt_gif(const u8* data, u32 qwc, int path) {
    if (!s_dt && data >= g_ram && data + (size_t)qwc * 16 <= g_ram + EE_RAM_SIZE && qwc > 32) { struct { const u8* p; u64 n; } at = {data, qwc}; vo_put(VO_GIF_AT, (u32)path, &at, sizeof at); }       // (stays where it is until the end of its transfer is told, which comes after it)
    else vo_put(VO_GIF, (u32)path, data, (size_t)qwc * 16);
}
static void vt_out_cmd(const GtCmd& c) { vo_put(VO_CMD, 0, &c, sizeof c); }
static void vt_frame(u64 frame) { extern void gs_frame_begin(u64 frame); if (vt_worker()) vo_put(VO_FRAME, 0, &frame, 8); else gs_frame_begin(frame); }
static void gt_main() {
    thread_first(); t_on_gt = true; { extern void host_thread_cores(bool); host_thread_cores(true); } { extern void prof_thread(const char*); prof_thread("3d"); }
    int idle = 0;
    for (;;) {
        u32 t = s_gt_tail.load(std::memory_order_relaxed);
        if (t != s_gt_head.load(std::memory_order_acquire)) {
            s_gt_busy = true;
            gt_exec(s_gt[t % GT_CAP]);
            s_gt_tail.store(t + 1, std::memory_order_release);
            idle = 0;
            continue;
        }
        s_gt_busy = false;
        if (s_vt) { if (++idle < 4000) { vt_pause(); if ((idle & 63) == 0) std::this_thread::yield(); continue; } }
        else if (++idle < 2000) { std::this_thread::yield(); continue; }
        std::unique_lock<std::mutex> lk(s_gt_mx);
        s_gt_cv.wait_for(lk, std::chrono::microseconds(300));
    }
}
static void gt_start() {
    if (s_gt_started) return;
    s_gt_started = true;
    const char* e = std::getenv("MVP_GS_THREAD");      // experimental, off by default (no gain measured yet)
    s_gt_on = e && e[0] == '1';
    { const char* v = std::getenv("MVP_VT"); s_vt = !s_gt_on && (v ? v[0] == '1' : std::thread::hardware_concurrency() >= 2); if (s_vt) s_vo = (u8*)std::malloc(VO_CAP); s_vt = s_vt && s_vo; }
    if (!s_gt_on && !s_vt) return;
    {   // one more core for the drawing. Not with a presenter that belongs to the main thread
        extern bool frontend_can_lend(); const char* v = std::getenv("MVP_DT"); 
        s_dt = s_vt && (v ? v[0] == '1' : g_settings.draw_thread && std::thread::hardware_concurrency() >= 4) && frontend_can_lend();      // (on a Mac, too: see SDL_HINT_MAC_OPENGL_ASYNC_DISPATCH in frontend.cpp)

    }
#ifndef _WIN32
    sigset_t all, old; sigfillset(&all); pthread_sigmask(SIG_BLOCK, &all, &old);
#endif
    std::thread(gt_main).detach(); if (s_dt) std::thread(dt_main).detach();
#ifndef _WIN32
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
#endif
    if (s_dt) { frontend_context(false); dt_call([] { frontend_context(true); }); }
    rlog("gs", s_vt ? s_dt ? "vertex thread and drawing thread started" : "vertex thread started" : "graphics thread started");
}
void gt_poll_events(); static bool vt_quiet(); static bool ahead_kick(const GtCmd& c);
static void gt_push(const GtCmd& c) {
    gt_start();
    if (!s_gt_on && !s_vt) { gt_exec(c); return; }
    const bool lists = c.op <= GT_KICK_GIF || c.op == GT_VIF1_REG || c.op == GT_VIF1_FIFO;               // the thread's own work
    if (s_vt && lists && s_ahead && ahead_kick(c)) return;
    if (s_vt && !lists && vt_quiet()) { gt_exec(c); return; }                           // nothing is on its way: at once
    u32 h = s_gt_head.load(std::memory_order_relaxed);
    while (h - s_gt_tail.load(std::memory_order_acquire) >= GT_CAP) { if (s_vt) gt_poll_events(); std::this_thread::yield(); }
    s_gt[h % GT_CAP] = c;
    s_gt_head.store(h + 1, std::memory_order_release);
    if (((h + 1) & 15) == 0 || c.op == GT_KICK_VIF1 || c.op == GT_VSYNC) s_gt_cv.notify_one();
    if (s_gt_lockstep) gt_sync();                   // MVP_GT_SYNC=1: debug, wait for every command
}
void gt_poll_events();
static void vt_sync();
void gt_sync() {                                    // wait until the graphics thread has done everything queued
    if (!(s_gt_on || s_vt) || t_on_gt) return;
    if (s_vt) { vt_sync(); return; }
    s_gt_cv.notify_one();
    while (s_gt_tail.load(std::memory_order_acquire) != s_gt_head.load(std::memory_order_acquire) || s_gt_busy.load())
        std::this_thread::yield();
    gt_poll_events();
}
bool gt_active() { return s_gt_on; }
bool gt_on_graphics_thread() { return t_on_gt; }
void gt_push_kick(int ch, u32 base, u32 chcr, u32 madr, u32 qwc, u32 tadr, u64 frame) {
    GtCmd c{}; c.op = ch == 1 ? GT_KICK_VIF1 : GT_KICK_GIF; c.a = base; c.b = chcr; c.c = madr; c.d = qwc; c.e = tadr; c.v = frame; if (s_vt) c.w[0] = gate_wanted();
    if (ch == 1) {
        // keep the EE at most two frames ahead of the graphics thread
        s_gt_pending_frames++;
        while ((s_gt_on || s_vt) && s_gt_pending_frames.load() > 2) { s_gt_cv.notify_one(); std::this_thread::yield(); gt_poll_events(); }
    }
    gt_push(c);
}
// Vblanks must not run ahead of the graphics work: the game counts vblanks while it waits for a frame
// (EAGL has a render watchdog), and on hardware a frame's GS work finishes within its vblank budget.
// Called by the kernel just before it delivers a vblank.
void gt_wait_frames() {
    if (!s_gt_on && !s_vt) return;
    gt_sync(); if (s_dt) { dt_wait(); gt_poll_events(); }
}
void gt_push_vif1_reg(u32 a, u32 v) { GtCmd c{}; c.op = GT_VIF1_REG; c.a = a; c.b = v; gt_push(c); }
void gt_push_data(int kind, const u32* w) { GtCmd c{}; c.op = kind == 0 ? GT_VIF1_FIFO : GT_GIF_FIFO; std::memcpy(c.w, w, 16); gt_push(c); }
void gt_push_priv(u32 a, u64 v) { GtCmd c{}; c.op = GT_GS_PRIV; c.a = a; c.v = v; gt_push(c); }
void gt_push_vsync() { GtCmd c{}; c.op = GT_VSYNC; gt_push(c); }

static void post(u8 kind, u32 a, u64 v) {
    if (s_vt) { GtEvent e{kind, a, v}; vo_put(VO_EVENT, 0, &e, sizeof e); return; }
    if (s_gt_debug) rlog("gt-ev", "post kind=%u a=%08x v=%llx", kind, a, (unsigned long long)v);
    { std::lock_guard<std::mutex> lk(s_ev_mx);
      s_ev.push_back({kind, a, v});
      s_ev_any.store(true, std::memory_order_release); }
    s_ev_cv.notify_one();
}
static void post_dt(u8 kind, u32 a, u64 v) { { std::lock_guard<std::mutex> lk(s_ev_mx); s_ev.push_back({kind, a, v}); s_ev_any.store(true, std::memory_order_release); } s_ev_cv.notify_one(); }        // (from the drawing thread)
// main thread, waiting in a guest spin loop: sleep until the graphics thread posts an event (or ns pass)
void gt_wait_event(u64 ns) {
    if (s_vt && !vt_quiet()) {                                      // the other thread is at work: something comes at any moment
        const u64 end = host_time_ns() + std::min<u64>(ns, 100000); while (s_vo_head.load(std::memory_order_acquire) == vo_at() && !vt_quiet() && host_time_ns() < end) for (int i = 0; i < 16; i++) vt_pause();
        return;
    }
    if (s_dt && !dt_idle()) { std::unique_lock<std::mutex> lk(s_ev_mx); s_ev_cv.wait_for(lk, std::chrono::nanoseconds(std::min<u64>(ns, 100000)), [] { return !s_ev.empty(); }); return; }
    if (!s_gt_on) { extern void host_sleep_ns(u64); host_sleep_ns(ns); return; }
    std::unique_lock<std::mutex> lk(s_ev_mx);
    s_ev_cv.wait_for(lk, std::chrono::nanoseconds(ns), [] { return !s_ev.empty(); });
}
void hw_gs_event(u32 bits);
static std::deque<GtEvent> s_ev_main;              // main thread: events not yet applied (order kept)
bool gt_picture_done() { return vt_quiet() && (!s_dt || dt_idle()); }       // the picture the game has started last is drawn, as far as this program goes
static bool vt_later(u8 kind, u32 a, u64 v) { if (t_on_dt) { post_dt(kind, a, v); return true; } if (t_on_gt) { post(kind, a, v); return true; } if (s_vt && (s_vt_draining || !s_ev_main.empty())) { s_ev_main.push_back({kind, a, v}); return true; } return false; }
void gt_raise_intc(int cause) { if (!vt_later(0, (u32)cause, 0)) kernel_raise_intc(cause); }
void gt_set_reg(u32 addr, u64 v) { if (!vt_later(1, addr, v)) hw_set_reg(addr, v); }
void gt_dma_done(int ch) { extern void hw_dma_done(int ch); if (!vt_later(2, (u32)ch, 0)) hw_dma_done(ch); }
void gt_gs_event(u32 bits) { if (!vt_later(3, bits, 0)) hw_gs_event(bits); }
// ---- lists ahead of their time
// The game has two buffers for its lists. The vblank interrupt starts the one that is ready, and until it has gone through, the game can't go on: it needs the buffer. So
// the 3D work and the game's own were still one after the other. But the list that waits for its vblank is finished (it could be started at any moment), so VIF1 and VU1 can
// go through it right away, while the game is at the frame after it. What comes out stays in the ring until the game really starts that list, and the pictures come at the
// same moment as ever. Should it do anything else with VIF1 in the meantime, everything is put back as it was. MVP_AHEAD=0: not ahead.
static bool s_ahead_gif = false; static GtCmd s_ahead_cmd, s_ahead_kick; u64 g_vt_ahead = 0, g_vt_dropped = 0;
static struct { Vif1 v; Chan a, b; bool gv, gg; } s_ahead_was;
extern void vu1_keep(bool back);
static void ahead_exec(const GtCmd& c) {
    s_ahead_was.v = v1; s_ahead_was.a = s_vif1_ch; s_ahead_was.b = s_gif_ch; s_ahead_was.gv = s_gate_vif; s_ahead_was.gg = s_gate_gif; vu1_keep(false);
    s_gate_on = true; s_gate_vif = s_gate_gif = false;
    gif_dma_exec(0x1000a000, c.d, c.w[2], 0, c.b); vif1_dma_exec(0x10009000, c.c, c.w[1], 0, c.a, c.v); gate_run();
}
static void ahead_drop_state() {
    const u64 h_ = s_vo_head.load(std::memory_order_acquire); if (s_dt) { s_vo_read = h_; DtCmd d; d.op = DT_TAIL; d.b = h_; dt_push(std::move(d)); } else s_vo_tail.store(h_, std::memory_order_release);
    v1 = s_ahead_was.v; s_vif1_ch = s_ahead_was.a; s_gif_ch = s_ahead_was.b; s_gate_vif = s_ahead_was.gv; s_gate_gif = s_ahead_was.gg; vu1_keep(true);
}
static void ahead_drop() {                       // something else than expected: as if nothing had been done
    while (!(s_gt_tail.load(std::memory_order_acquire) == s_gt_head.load(std::memory_order_relaxed) && !s_gt_busy.load(std::memory_order_acquire))) { if (!s_dt) s_vo_tail.store(s_vo_head.load(std::memory_order_acquire), std::memory_order_release); s_gt_cv.notify_one(); std::this_thread::yield(); }
    ahead_drop_state(); s_ahead = false; g_vt_dropped++; if (s_ahead_gif) { s_ahead_gif = false; gt_push(s_ahead_kick); }
}
static void ahead_check() {                      // MVP_AHEADCHECK=1: go through the list once more now, at its real time, and compare what comes out
    auto done = [] { while (!(s_gt_tail.load(std::memory_order_acquire) == s_gt_head.load(std::memory_order_relaxed) && !s_gt_busy.load(std::memory_order_acquire))) std::this_thread::yield(); };
    auto take = [] { std::vector<u8> o; for (u64 t = s_vo_tail.load(), h = s_vo_head.load(); t != h;) { const u8* p = s_vo + t % VO_CAP; VoHead k; std::memcpy(&k, p, 16); if (k.op != VO_SKIP) { o.insert(o.end(), p, p + 16 + k.n); if (k.op == VO_EVENT) std::memset(&o[o.size() - k.n + 1], 0, 3); } t += k.size; } return o; };
    done(); std::vector<u8> a = take(); ahead_drop_state(); s_ahead = false; { const GtCmd k = s_ahead_cmd; gt_push(k); } done(); std::vector<u8> b = take(); s_ahead = true;
    static u64 n = 0, bad = 0; n++; if (a.size() != b.size() || std::memcmp(a.data(), b.data(), a.size())) {
        size_t i = 0, d = 0; while (i < a.size() && i < b.size() && a[i] == b[i]) i++; for (size_t j = i; j < a.size() && j < b.size(); j++) d += a[j] != b[j];
        if (++bad < 60 || bad % 200 == 0) fprintf(stderr, "[ahead] frame %llu differs: %zu/%zu bytes, first at %zu, %zu differ (%llu of %llu lists)\n", (unsigned long long)g_game_frames, a.size(), b.size(), i, d, (unsigned long long)bad, (unsigned long long)n); }
    else if (n % 600 == 0) fprintf(stderr, "[ahead] %llu lists compared, %llu differ\n", (unsigned long long)n, (unsigned long long)bad);
}
static void vt_drain();
static bool ahead_kick(const GtCmd& c) {         // the game starts a list: the one that is through already?
    const GtCmd& e = s_ahead_cmd;
    if (c.op == GT_KICK_GIF && !s_ahead_gif && c.b == e.d && c.d == 0 && c.e == e.b) { s_ahead_gif = true; s_ahead_kick = c; return true; }
    if (c.op == GT_KICK_VIF1 && s_ahead_gif && c.b == e.c && c.d == 0 && c.e == e.a && c.v == e.v) { static const bool chk = std::getenv("MVP_AHEADCHECK") != nullptr; if (chk && !s_dt) ahead_check(); s_ahead = s_ahead_gif = false; g_vt_ahead++; s_gt_pending_frames--; if (s_dt) vt_drain(); return true; }
    ahead_drop(); return false;
}
void f_00595b70_orig(EEContext* c);
void hle_end_scene(EEContext* c) {               // the end of a frame in the game's 3D engine
    const u32 ctx = c->r[4].UW[0] & 0x1ffffff; { extern void pad_list_done(); pad_list_done(); } f_00595b70_orig(c); { extern void pad_log_step(u64, int); pad_log_step(g_game_frames + 1, 0); }
    static const bool off = std::getenv("MVP_AHEAD") && std::getenv("MVP_AHEAD")[0] == '0';
    auto rd = [](u32 a) { return *(const u32*)(g_ram + (a & 0x1fffffc)); };
    if (off || !s_vt || s_ahead || !s_gt_started || !rd(ctx + 2092) || (rd(0x8755bc) & 0x1ffffff) != ctx || !vt_quiet() || !gate_wanted()) return;
    const u32 va = rd(rd(0x87559c) + 4) & 0x0fffffff, ga = rd(rd(0x8755a0) + 4) & 0x0fffffff, f = rd(0x8755a4) & 192;
    if (!va || !ga || (u32)hw_reg(0x10009020) || (u32)hw_reg(0x1000a020)) return;
    GtCmd k{}; k.op = GT_AHEAD; k.a = va; k.b = ga; k.c = 0x105 | f; k.d = 0x104 | f; k.v = g_game_frames + 1; k.w[1] = (u32)hw_reg(0x10009010); k.w[2] = (u32)hw_reg(0x1000a010);
    s_ahead_cmd = k; gt_push(k); s_ahead = true; s_gt_cv.notify_one();
}
// takes everything out that is there. What it tells the game (interrupts, registers) is done afterwards, by gt_poll_events
u64 g_vt_wait_ns = 0, g_vt_syncs = 0;                                // for the log: how long the main thread waited for the other one, how often it had to
static void vt_drain() {
    if (s_vt_draining || s_ahead) return;
    if (s_dt) {                                                     // the drawing thread's work, but for the events: how far it may go
        for (u64 h; s_vo_read != (h = s_vo_head.load(std::memory_order_acquire));) {
            const u64 from = s_vo_read; u64 t = from; while (t != h) { const u8* o = s_vo + t % VO_CAP; VoHead k; std::memcpy(&k, o, 16); if (k.op == VO_EVENT) { GtEvent e; std::memcpy(&e, o + 16, sizeof e); s_ev_main.push_back(e); } t += k.size; }
            s_vo_read = t; DtCmd d; d.op = DT_VO; d.a = from; d.b = t; dt_push(std::move(d));
        }
        return;
    }
    s_vt_draining = true;
    u64 t = s_vo_tail.load(std::memory_order_relaxed);
    for (u64 h; t != (h = s_vo_head.load(std::memory_order_acquire));) while (t != h) {
        const u8* o = s_vo + t % VO_CAP; VoHead k; std::memcpy(&k, o, 16);
        switch (k.op) {
        case VO_GIF: gs_gif_write(o + 16, k.n / 16, (int)k.a); break;
        case VO_GIF_AT: { struct { const u8* p; u64 n; } at; std::memcpy(&at, o + 16, sizeof at); gs_gif_write(at.p, (u32)at.n, (int)k.a); break; }
        case VO_EVENT: { GtEvent e; std::memcpy(&e, o + 16, sizeof e); s_ev_main.push_back(e); break; }
        case VO_CMD: { GtCmd c; std::memcpy(&c, o + 16, sizeof c); gt_exec(c); break; }
        case VO_FRAME: { u64 f; std::memcpy(&f, o + 16, 8); extern void gs_frame_begin(u64 frame); gs_frame_begin(f); break; }
        }
        t += k.size; s_vo_tail.store(t, std::memory_order_release);
    }
    s_vt_draining = false;
}
static void dt_exec(DtCmd& d) {
    switch (d.op) {
    case DT_VO: for (u64 t = d.a; t != d.b;) {
        const u8* o = s_vo + t % VO_CAP; VoHead k; std::memcpy(&k, o, 16);
        switch (k.op) {
        case VO_GIF: gs_gif_write(o + 16, k.n / 16, (int)k.a); break;
        case VO_CMD: { GtCmd c; std::memcpy(&c, o + 16, sizeof c); gt_exec(c); break; }
        case VO_FRAME: { u64 f; std::memcpy(&f, o + 16, 8); extern void gs_frame_begin(u64 frame); gs_frame_begin(f); break; }
        }
        t += k.size; s_vo_tail.store(t, std::memory_order_release);
    } break;
    case DT_TAIL: s_vo_tail.store(d.b, std::memory_order_release); break;
    case DT_CMD: gt_exec(d.c); break;
    case DT_CALL: d.fn(); break;
    }
}
static bool vt_quiet() { return s_ahead ? true : s_gt_tail.load(std::memory_order_acquire) == s_gt_head.load(std::memory_order_relaxed) && !s_gt_busy.load(std::memory_order_acquire) && s_vo_head.load(std::memory_order_acquire) == vo_at() && s_ev_main.empty(); }
static void vt_sync() {
    if (s_vt_draining) return; if (s_ahead) { gt_poll_events(); return; }
    if (!(s_gt_tail.load(std::memory_order_acquire) == s_gt_head.load(std::memory_order_relaxed) && !s_gt_busy.load(std::memory_order_acquire) && s_vo_head.load(std::memory_order_acquire) == vo_at())) {
        g_vt_syncs++; s_gt_cv.notify_one(); u64 w0 = 0;
        for (int n = 0;;) {
            if (s_vo_head.load(std::memory_order_acquire) != vo_at()) { if (w0) { g_vt_wait_ns += host_time_ns() - w0; w0 = 0; } vt_drain(); n = 0; continue; }
            if (s_gt_tail.load(std::memory_order_acquire) == s_gt_head.load(std::memory_order_relaxed) && !s_gt_busy.load(std::memory_order_acquire) && s_vo_head.load(std::memory_order_acquire) == vo_at()) break;
            if (!w0) w0 = host_time_ns(); vt_pause(); if ((++n & 255) == 0) std::this_thread::yield();
        }
        if (w0) g_vt_wait_ns += host_time_ns() - w0;
    }
    gt_poll_events();
}
void gt_poll_events() {                             // main thread: apply what the graphics thread reported
    if (s_vt) { if (s_vt_draining) return; if (s_vo_head.load(std::memory_order_acquire) != vo_at()) vt_drain(); }
    if (s_ev_any.load(std::memory_order_acquire)) {
        std::vector<GtEvent> ev;
        { std::lock_guard<std::mutex> lk(s_ev_mx); ev.swap(s_ev); s_ev_any.store(false); }
        for (auto& e : ev) s_ev_main.push_back(e);
    }
    if (s_ev_main.empty()) return;
    extern void hw_dma_done(int ch); extern bool kernel_in_interrupt();
    while (!s_ev_main.empty()) {
        GtEvent e = s_ev_main.front();
        // An interrupt raised while a handler runs would only be latched and could merge with the next one of
        // the same kind (the game counts them), so interrupt events wait until no handler is active.
        if (e.kind != 1 && kernel_in_interrupt()) return;
        s_ev_main.pop_front();
        switch (e.kind) {
        case 0: kernel_raise_intc((int)e.a); break;
        case 1: hw_set_reg(e.a, e.v); break;
        case 2: hw_dma_done((int)e.a); break;
        case 3: hw_gs_event(e.a); break;
        }
    }
}
