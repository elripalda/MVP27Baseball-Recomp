// ee_mmi.h - the 128-bit integer instructions of the PS2's processor. They are put into the generated code itself: every use has a fixed
// instruction word, so all of the choosing below is gone after compiling (the movies are full of them).
#pragma once
static inline s16 sat16(s32 v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (s16)v; }
EE_HOT void ee_mmi(EEContext* c, u32 pc, u32 w) {
    const int rs = (w >> 21) & 31, rt = (w >> 16) & 31, rd = (w >> 11) & 31, sa = (w >> 6) & 31, fn = w & 63;
    GPR128 S = c->r[rs], T = c->r[rt], D = c->r[rd];
    switch (fn) {
    case 4:  for (int i = 0; i < 2; i++) { s32 v = S.SW[i]; u32 x = v < 0 ? ~(u32)v : (u32)v; int n = 0; while (n < 32 && !(x & 0x80000000u)) { x <<= 1; n++; } D.UW[i] = n - 1; } break;  // PLZCW
    case 32: case 33: {                                                      // MADD1 / MADDU1
        ee_madd(c, rd, rs, rt, 1, fn == 33); return; }
    case 52: for (int i = 0; i < 8; i++) D.UH[i] = T.UH[i] << (sa & 15); break;  // PSLLH
    case 54: for (int i = 0; i < 8; i++) D.UH[i] = T.UH[i] >> (sa & 15); break;  // PSRLH
    case 55: for (int i = 0; i < 8; i++) D.SH[i] = T.SH[i] >> (sa & 15); break;  // PSRAH
    case 60: for (int i = 0; i < 4; i++) D.UW[i] = T.UW[i] << sa; break;         // PSLLW
    case 62: for (int i = 0; i < 4; i++) D.UW[i] = T.UW[i] >> sa; break;         // PSRLW
    case 63: for (int i = 0; i < 4; i++) D.SW[i] = T.SW[i] >> sa; break;         // PSRAW
    case 48: {                                                                    // PMFHL
        if (sa == 0) { D.UW[0] = c->lo.UW[0]; D.UW[1] = c->hi.UW[0]; D.UW[2] = c->lo.UW[2]; D.UW[3] = c->hi.UW[2]; }
        else if (sa == 1) { D.UW[0] = c->lo.UW[1]; D.UW[1] = c->hi.UW[1]; D.UW[2] = c->lo.UW[3]; D.UW[3] = c->hi.UW[3]; }
        else if (sa == 3) { for (int i = 0; i < 2; i++) { D.SH[i*4+0] = sat16(c->lo.SW[i*2]); D.SH[i*4+1] = sat16(c->lo.SW[i*2+1]); D.SH[i*4+2] = sat16(c->hi.SW[i*2]); D.SH[i*4+3] = sat16(c->hi.SW[i*2+1]); } }
        else { ee_interp_bad(c, pc, w); return; }
        break;
    }
    case 8:   // MMI0
        switch (sa) {
        case 0: for (int i = 0; i < 4; i++) D.UW[i] = S.UW[i] + T.UW[i]; break;   // PADDW
        case 1: for (int i = 0; i < 4; i++) D.UW[i] = S.UW[i] - T.UW[i]; break;   // PSUBW
        case 2: for (int i = 0; i < 4; i++) D.UW[i] = S.SW[i] > T.SW[i] ? ~0u : 0; break;
        case 3: for (int i = 0; i < 4; i++) D.SW[i] = S.SW[i] > T.SW[i] ? S.SW[i] : T.SW[i]; break;
        case 4: for (int i = 0; i < 8; i++) D.UH[i] = S.UH[i] + T.UH[i]; break;
        case 5: for (int i = 0; i < 8; i++) D.UH[i] = S.UH[i] - T.UH[i]; break;
        case 6: for (int i = 0; i < 8; i++) D.UH[i] = S.SH[i] > T.SH[i] ? 0xffff : 0; break;
        case 7: for (int i = 0; i < 8; i++) D.SH[i] = S.SH[i] > T.SH[i] ? S.SH[i] : T.SH[i]; break;
        case 8: for (int i = 0; i < 16; i++) D.UB[i] = S.UB[i] + T.UB[i]; break;
        case 9: for (int i = 0; i < 16; i++) D.UB[i] = S.UB[i] - T.UB[i]; break;
        case 18: D.UW[0] = T.UW[0]; D.UW[1] = S.UW[0]; D.UW[2] = T.UW[1]; D.UW[3] = S.UW[1]; break;   // PEXTLW
        case 19: D.UW[0] = T.UW[0]; D.UW[1] = T.UW[2]; D.UW[2] = S.UW[0]; D.UW[3] = S.UW[2]; break;   // PPACW
        case 22: for (int i = 0; i < 4; i++) { D.UH[i*2] = T.UH[i]; D.UH[i*2+1] = S.UH[i]; } break;   // PEXTLH
        case 23: for (int i = 0; i < 4; i++) { D.UH[i] = T.UH[i*2]; D.UH[i+4] = S.UH[i*2]; } break;   // PPACH
        case 26: for (int i = 0; i < 8; i++) { D.UB[i*2] = T.UB[i]; D.UB[i*2+1] = S.UB[i]; } break;   // PEXTLB
        case 27: for (int i = 0; i < 8; i++) { D.UB[i] = T.UB[i*2]; D.UB[i+8] = S.UB[i*2]; } break;   // PPACB
        default: ee_interp_bad(c, pc, w); return;
        }
        break;
    case 40:  // MMI1
        switch (sa) {
        case 1: for (int i = 0; i < 4; i++) D.SW[i] = S.SW[i] < 0 ? -S.SW[i] : S.SW[i]; break;
        case 2: for (int i = 0; i < 4; i++) D.UW[i] = S.UW[i] == T.UW[i] ? ~0u : 0; break;
        case 3: for (int i = 0; i < 4; i++) D.SW[i] = S.SW[i] < T.SW[i] ? S.SW[i] : T.SW[i]; break;
        case 6: for (int i = 0; i < 8; i++) D.UH[i] = S.UH[i] == T.UH[i] ? 0xffff : 0; break;
        case 7: for (int i = 0; i < 8; i++) D.SH[i] = S.SH[i] < T.SH[i] ? S.SH[i] : T.SH[i]; break;
        case 10: for (int i = 0; i < 16; i++) D.UB[i] = S.UB[i] == T.UB[i] ? 0xff : 0; break;
        case 16: ee_padduw(c, rd, rs, rt); return;
        case 18: D.UW[0] = T.UW[2]; D.UW[1] = S.UW[2]; D.UW[2] = T.UW[3]; D.UW[3] = S.UW[3]; break;   // PEXTUW
        case 22: for (int i = 0; i < 4; i++) { D.UH[i*2] = T.UH[i+4]; D.UH[i*2+1] = S.UH[i+4]; } break;
        case 26: for (int i = 0; i < 8; i++) { D.UB[i*2] = T.UB[i+8]; D.UB[i*2+1] = S.UB[i+8]; } break;
        case 27: {                                                                  // QFSRV
            u32 sh = c->sa & 15; u8 buf[32]; std::memcpy(buf, T.UB, 16); std::memcpy(buf + 16, S.UB, 16);
            std::memcpy(D.UB, buf + sh, 16); break; }
        default: ee_interp_bad(c, pc, w); return;
        }
        break;
    case 9:   // MMI2
        switch (sa) {
        case 2: for (int i = 0; i < 2; i++) D.SD[i] = (s32)(T.UW[i*2] << (S.UW[i*2] & 31)); break;   // PSLLVW
        case 3: for (int i = 0; i < 2; i++) D.SD[i] = (s32)(T.UW[i*2] >> (S.UW[i*2] & 31)); break;
        case 8: D = c->hi; break; case 9: D = c->lo; break;
        case 10: for (int i = 0; i < 4; i++) { D.UH[i*2] = T.UH[i]; D.UH[i*2+1] = S.UH[i+4]; } break;  // PINTH
        case 12: for (int i = 0; i < 2; i++) { s64 p = (s64)S.SW[i*2] * T.SW[i*2]; D.SD[i] = p; c->lo.SD[i] = (s32)p; c->hi.SD[i] = (s32)(p >> 32); } break;  // PMULTW
        case 14: D.UD[0] = T.UD[0]; D.UD[1] = S.UD[0]; break;
        case 18: D.UD[0] = S.UD[0] & T.UD[0]; D.UD[1] = S.UD[1] & T.UD[1]; break;
        case 19: D.UD[0] = S.UD[0] ^ T.UD[0]; D.UD[1] = S.UD[1] ^ T.UD[1]; break;
        case 26: D.UH[0] = T.UH[2]; D.UH[1] = T.UH[1]; D.UH[2] = T.UH[0]; D.UH[3] = T.UH[3]; D.UH[4] = T.UH[6]; D.UH[5] = T.UH[5]; D.UH[6] = T.UH[4]; D.UH[7] = T.UH[7]; break;  // PEXEH
        case 27: for (int i = 0; i < 2; i++) for (int j = 0; j < 4; j++) D.UH[i*4+j] = T.UH[i*4+3-j]; break;  // PREVH
        case 30: D.UW[0] = T.UW[2]; D.UW[1] = T.UW[1]; D.UW[2] = T.UW[0]; D.UW[3] = T.UW[3]; break;  // PEXEW
        case 31: D.UW[0] = T.UW[1]; D.UW[1] = T.UW[2]; D.UW[2] = T.UW[0]; D.UW[3] = T.UW[3]; break;  // PROT3W
        default: ee_interp_bad(c, pc, w); return;
        }
        break;
    case 41:  // MMI3
        switch (sa) {
        case 3: for (int i = 0; i < 2; i++) D.SD[i] = T.SW[i*2] >> (S.UW[i*2] & 31); break;   // PSRAVW
        case 8: c->hi = S; return; case 9: c->lo = S; return;
        case 10: for (int i = 0; i < 4; i++) { D.UH[i*2] = T.UH[i*2]; D.UH[i*2+1] = S.UH[i*2]; } break;  // PINTEH
        case 12: for (int i = 0; i < 2; i++) { u64 p = (u64)S.UW[i*2] * T.UW[i*2]; D.UD[i] = p; c->lo.SD[i] = (s32)p; c->hi.SD[i] = (s32)(p >> 32); } break;
        case 14: D.UD[0] = S.UD[1]; D.UD[1] = T.UD[1]; break;
        case 18: D.UD[0] = S.UD[0] | T.UD[0]; D.UD[1] = S.UD[1] | T.UD[1]; break;
        case 19: D.UD[0] = ~(S.UD[0] | T.UD[0]); D.UD[1] = ~(S.UD[1] | T.UD[1]); break;
        case 26: D.UH[0] = T.UH[0]; D.UH[1] = T.UH[2]; D.UH[2] = T.UH[1]; D.UH[3] = T.UH[3]; D.UH[4] = T.UH[4]; D.UH[5] = T.UH[6]; D.UH[6] = T.UH[5]; D.UH[7] = T.UH[7]; break;  // PEXCH
        case 27: for (int i = 0; i < 4; i++) { D.UH[i] = T.UH[0]; D.UH[i+4] = T.UH[4]; } break;
        case 30: D.UW[0] = T.UW[0]; D.UW[1] = T.UW[2]; D.UW[2] = T.UW[1]; D.UW[3] = T.UW[3]; break;  // PEXCW
        default: ee_interp_bad(c, pc, w); return;
        }
        break;
    default: ee_interp_bad(c, pc, w); return;
    }
    if (rd) c->r[rd] = D;
}
