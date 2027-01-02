/*
 * How long is an x86-64 instruction, and where are its parts?  Nothing is run here.
 * Written from the opcode maps in Intel's manual (volume 2, appendix A). What is not
 * listed is refused, never guessed: AVX, AVX-512, XOP, 3DNow!, and opcodes that are not valid
 * in 64-bit mode or that only a system may use.
 */
struct insn { u8 b[16]; int len, op, modrm, rex, disp; bool riprel, pfx67; };

/* op is the last opcode byte, with 0x100 for 0F xx and 0x13800 or 0x13a00 for 0F 38 xx and 0F 3A xx */
static bool insn_has_modrm( int op )
{
    if (op < 0x40) return (op & 7) < 4;
    if (op < 0x100) return op == 0x63 || op == 0x69 || op == 0x6b || (op >= 0x80 && op <= 0x8f) || op == 0xc0 || op == 0xc1 ||
                           op == 0xc6 || op == 0xc7 || (op >= 0xd0 && op <= 0xd3) || (op >= 0xd8 && op <= 0xdf) ||
                           op == 0xf6 || op == 0xf7 || op == 0xfe || op == 0xff;
    if (op >= 0x13800) return true;
    return !((op >= 0x105 && op <= 0x10b) || (op >= 0x130 && op <= 0x137) || op == 0x177 || (op >= 0x180 && op <= 0x18f) ||
             (op >= 0x1a0 && op <= 0x1a2) || (op >= 0x1a8 && op <= 0x1aa) || (op >= 0x1c8 && op <= 0x1cf));
}

static bool insn_is_valid( int op )
{
    if (op < 0x40) return (op & 7) < 6;             /* 06, 07 and so on; 26, 2E, 36, 3E are prefixes */
    if (op < 0x100) return !(op < 0x50 || (op >= 0x60 && op <= 0x62) || (op >= 0x64 && op <= 0x67) || op == 0x82 || op == 0x9a ||
                             op == 0xc4 || op == 0xc5 || op == 0xce || (op >= 0xd4 && op <= 0xd6) || op == 0xea ||
                             op == 0xf0 || op == 0xf2 || op == 0xf3);
    if (op >= 0x13800) return true;
    return !(op == 0x104 || op == 0x10a || op == 0x10c || op == 0x10e || op == 0x10f || (op >= 0x120 && op <= 0x127) ||
             (op >= 0x136 && op <= 0x13f) || (op >= 0x178 && op <= 0x17b) || op == 0x1a6 || op == 0x1a7 || op == 0x1ff);
}

/* bytes of immediate after the operand; for a call or jump, its distance */
static int insn_immediate( int op, int reg, bool osz, bool rexw, bool pfx67 )
{
    const int full = osz && !rexw ? 2 : 4;

    if (op < 0x40) return (op & 7) == 4 ? 1 : (op & 7) == 5 ? full : 0;
    if (op >= 0x70 && op <= 0x7f) return 1;
    if (op >= 0xb0 && op <= 0xb7) return 1;
    if (op >= 0xb8 && op <= 0xbf) return rexw ? 8 : full;
    if (op >= 0xa0 && op <= 0xa3) return pfx67 ? 4 : 8;         /* an address */
    if (op >= 0x180 && op <= 0x18f) return 4;
    if (op >= 0x13a00) return 1;
    switch (op)
    {
    case 0x68: case 0x69: case 0x81: case 0xa9: case 0xc7: return full;
    case 0x6a: case 0x6b: case 0x80: case 0x83: case 0xa8: case 0xc0: case 0xc1: case 0xc6: case 0xcd:
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: case 0xe4: case 0xe5: case 0xe6: case 0xe7: case 0xeb:
    case 0x170: case 0x171: case 0x172: case 0x173: case 0x1a4: case 0x1ac: case 0x1ba:
    case 0x1c2: case 0x1c4: case 0x1c5: case 0x1c6: return 1;
    case 0xc2: case 0xca: return 2;
    case 0xc8: return 3;
    case 0xe8: case 0xe9: return 4;
    case 0xf6: return reg < 2 ? 1 : 0;
    case 0xf7: return reg < 2 ? full : 0;
    }
    return 0;
}

/* `have` bytes of code can be read; false if the instruction is unknown or longer than that */
static bool insn_decode( const u8 *code, int have, struct insn *in )
{
    bool osz = false, rexw;
    int i = 0, reg = 0;

    memset( in, 0, sizeof(*in) );
    memcpy( in->b, code, have < 15 ? have : 15 );       /* missing bytes are 0: checked at the end */
    for (;; i++)
    {
        const u8 b = in->b[i];
        if (i == 11) return false;
        if (b == 0x67) in->pfx67 = true;
        else if (b == 0x66) osz = true;
        else if (b != 0xf2 && b != 0xf3 && b != 0xf0 && b != 0x2e && b != 0x36 && b != 0x3e && b != 0x26 && b != 0x64 && b != 0x65) break;
    }
    in->rex = -1;
    if ((in->b[i] & 0xf0) == 0x40) in->rex = i++;
    rexw = in->rex >= 0 && (in->b[in->rex] & 8);
    in->op = in->b[i++];
    if (in->op == 0x0f)
    {
        in->op = 0x100 | in->b[i++];
        if (in->op == 0x138 || in->op == 0x13a) in->op = in->op << 8 | in->b[i++];
    }
    if (!insn_is_valid( in->op )) return false;
    /* 16-bit jumps, calls and returns: processors do not agree on them */
    if (osz && ((in->op >= 0x70 && in->op <= 0x7f) || (in->op >= 0x180 && in->op <= 0x18f) || (in->op >= 0xe0 && in->op <= 0xe3) ||
                in->op == 0xe8 || in->op == 0xe9 || in->op == 0xeb || in->op == 0xc2 || in->op == 0xc3)) return false;
    in->modrm = i;
    in->disp = i + 1;
    if (insn_has_modrm( in->op ))
    {
        const u8 rm = in->b[i++];
        const int mod = rm >> 6;

        reg = rm >> 3 & 7;
        if (in->op == 0x8f && reg) return false;                            /* XOP */
        if ((in->op == 0xc6 || in->op == 0xc7) && reg) return false;        /* xabort, xbegin */
        if (osz && in->op == 0xff && reg >= 2 && reg <= 5) return false;
        in->riprel = (rm & 0xc7) == 5;
        if (in->riprel && in->pfx67) return false;
        if (mod != 3 && (rm & 7) == 4)
        {
            in->disp = i + 1;
            if (!mod && (in->b[i] & 7) == 5) i += 4;
            i++;
        }
        else if (in->riprel) i += 4;
        if (mod == 1) i++;
        if (mod == 2) i += 4;
    }
    in->len = i + insn_immediate( in->op, reg, osz, rexw, in->pfx67 );
    return in->len <= 15 && in->len <= have;
}
