#include "z80.h"
#include "z80_macros.h"
#include "memory.h"
#include "io.h"
#include "ula.h"
#include "models.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

Z80_Registers Z80_registers;

static uint8_t sz53[0x100];
static uint8_t sz53p[0x100];
static uint8_t parity[0x100];

static bool iff2_read = false;
static bool interrupt_just_enabled = false;
static bool halted = false;

static const uint8_t halfcarry_add[8] = { 0, FLAG_H, FLAG_H, FLAG_H, 0, 0, 0, FLAG_H };
static const uint8_t halfcarry_sub[8] = { 0, 0, FLAG_H, 0, FLAG_H, 0, FLAG_H, FLAG_H };
static const uint8_t overflow_add[8] = { 0, 0, 0, FLAG_V, FLAG_V, 0, 0, 0 };
static const uint8_t overflow_sub[8] = { 0, FLAG_V, 0, 0, 0, 0, FLAG_V, 0 };

// Set by a DD or FD prefix followed by another prefix: the first one acts as a NOP, and the next call goes on from
// the prefix already fetched. No interrupt is accepted until the chain ends.
static bool retry_opcode;
static uint8_t last_q;
static uint8_t opcode;

static void _0xcb(void);
static void _0xdd(void);
static void _0xed(void);
static void _0xfd(void);
static void _0xddcb(void);
static void _0xfdcb(void);

static inline uint8_t contend_memory_read(uint16_t addr)
{
    ULA_memory_access_tacts(addr, 2);
    return Memory_read(addr);
}

static inline void contend_memory_write(uint16_t addr, uint8_t data)
{
    ULA_memory_access_tacts(addr, 2);
    Memory_write(addr, data);
}


static inline void contend(uint16_t addr, int tacts)
{
    ULA_memory_tacts(addr, tacts);
}

// T-states without MREQ: each one is contended on its own, on the models that contend them
static inline void contend_read_no_mreq(uint16_t addr, int tacts)
{
    while (tacts--)
    {
        ULA_internal_tacts(addr, 1);
    }
}

static inline void contend_write_no_mreq(uint16_t addr, int tacts)
{
    while (tacts--)
    {
        ULA_internal_tacts(addr, 1);
    }
}

static inline uint16_t popw(void)
{
    const uint8_t low = contend_memory_read(SP++);
    return (uint16_t)(low | (contend_memory_read(SP++) << 8));
}

static inline void pushw(uint16_t value)
{
    contend_memory_write(--SP, (uint8_t)(value >> 8));
    contend_memory_write(--SP, (uint8_t)value);
}

static inline void ret(void)
{
    PC = popw();
    MP = PC;
}

// The address is in MP
static inline void call(void)
{
    contend_read_no_mreq(PC, 1);
    ++PC;
    pushw(PC);
    PC = MP;
}

static inline void rst(uint16_t address)
{
    pushw(PC);
    PC = address;
    MP = PC;
}

// The address is in MP
static inline void jp(void)
{
    PC = MP;
}

static inline void jr(void)
{
    const int8_t offset = (int8_t)contend_memory_read(PC);
    contend_read_no_mreq(PC, 5);
    PC = (uint16_t)(PC + offset + 1);
    MP = PC;
}

static inline uint8_t z80_in(uint16_t port)
{
    MP = (uint16_t)(port + 1);
    const uint8_t value = IO_read(port);
    F = (uint8_t)((F & FLAG_C) | sz53p[value]);
    Q = F;
    return value;
}

// LD (nnnn),rr
static inline void ldw_nn_rr(uint16_t value)
{
    uint16_t addr = contend_memory_read(PC++);
    addr |= (uint16_t)(contend_memory_read(PC++) << 8);
    contend_memory_write(addr++, (uint8_t)value);
    MP = addr;
    contend_memory_write(addr, (uint8_t)(value >> 8));
}

// LD rr,(nnnn)
static inline uint16_t ldw_rr_nn(void)
{
    uint16_t addr = contend_memory_read(PC++);
    addr |= (uint16_t)(contend_memory_read(PC++) << 8);
    const uint8_t low = contend_memory_read(addr++);
    MP = addr;
    return (uint16_t)(low | (contend_memory_read(addr) << 8));
}

static inline void swap(uint16_t *a, uint16_t *b)
{
    const uint16_t t = *a;
    *a = *b;
    *b = t;
}

// A block instruction that repeats copies bits 13 and 11 of its address (PC, already moved back) to flags 5 and 3.
// They're only seen if an interrupt comes before the next repetition (David Banks' research).
static inline void block_repeat_flags(void)
{
    F = (uint8_t)((F & ~(FLAG_3 | FLAG_5)) | ((PC >> 8) & (FLAG_3 | FLAG_5)));
}

// INIR, INDR, OTIR and OTDR also change H and P/V when they repeat. data is the byte transferred, B already decremented.
static inline void block_io_repeat_flags(uint8_t data)
{
    block_repeat_flags();

    if (F & FLAG_C)
    {
        F &= (uint8_t)~FLAG_H;

        if (data & 0x80)
        {
            F ^= parity[(B - 1) & 0x07] ^ FLAG_P;

            if ((B & 0x0f) == 0x00)
            {
                F |= FLAG_H;
            }
        }
        else
        {
            F ^= parity[(B + 1) & 0x07] ^ FLAG_P;

            if ((B & 0x0f) == 0x0f)
            {
                F |= FLAG_H;
            }
        }
    }
    else
    {
        F ^= parity[B & 0x07] ^ FLAG_P;
    }
}


static inline void add_a(uint8_t value)
{
    uint16_t temp = A + value;
    uint8_t lookup = ((A & 0x88) >> 3) | ((value & 0x88) >> 2) | ((temp & 0x88) >> 1);
    A = (uint8_t)temp;
    F = ((temp & 0x100) ? FLAG_C : 0) | halfcarry_add[lookup & 0x07] | overflow_add[lookup >> 4] | sz53[A];
    Q = F;
}

static inline void adc_a(uint8_t value)
{
    uint16_t temp = (uint16_t)(A + value + (F & FLAG_C));
    uint8_t lookup = ((A & 0x88) >> 3) | ((value & 0x88) >> 2) | ((temp & 0x88) >> 1);
    A = (uint8_t)temp;
    F = ((temp & 0x100) ? FLAG_C : 0) | halfcarry_add[lookup & 0x07] | overflow_add[lookup >> 4] | sz53[A];
    Q = F;
}

static inline void sub_a(uint8_t value)
{
    uint16_t temp = A - value;
    uint8_t lookup = ((A & 0x88) >> 3) | ((value & 0x88) >> 2) | ((temp & 0x88) >> 1);
    A = (uint8_t)temp;
    F = ((temp & 0x100) ? FLAG_C : 0) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | sz53[A];
    Q = F;
}

static inline void sbc_a(uint8_t value)
{
    uint16_t temp = (uint16_t)(A - value - (F & FLAG_C));
    uint8_t lookup = ((A & 0x88) >> 3) | ((value & 0x88) >> 2) | ((temp & 0x88) >> 1);
    A = (uint8_t)temp;
    F = ((temp & 0x100) ? FLAG_C : 0) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | sz53[A];
    Q = F;
}

static inline void and_a(uint8_t value)
{
    A &= value;
    F = FLAG_H | sz53p[A];
    Q = F;
}

static inline void xor_a(uint8_t value)
{
    A ^= value;
    F = sz53p[A];
    Q = F;
}

static inline void or_a(uint8_t value)
{
    A |= value;
    F = sz53p[A];
    Q = F;
}

static inline void cp_a(uint8_t value)
{
    uint16_t temp = A - value;
    uint8_t lookup = ((A & 0x88) >> 3) | ((value & 0x88) >> 2) | ((temp & 0x88) >> 1);
    F = (uint8_t)(((temp & 0x100) ? FLAG_C : (temp ? 0 : FLAG_Z)) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | (value & (FLAG_3 | FLAG_5)) | (temp & FLAG_S));
    Q = F;
}

// ADD of 16 bits: returns the result for HL, IX or IY
static inline uint16_t add16(uint16_t value1, uint16_t value2)
{
    uint32_t temp = value1 + value2;
    uint8_t lookup = (uint8_t)(((value1 & 0x0800) >> 11) | ((value2 & 0x0800) >> 10) | ((temp & 0x0800) >> 9));
    MP = (uint16_t)(value1 + 1);
    F = (uint8_t)((F & (FLAG_V | FLAG_Z | FLAG_S)) | ((temp & 0x10000) ? FLAG_C : 0) | ((temp >> 8) & (FLAG_3 | FLAG_5)) | halfcarry_add[lookup]);
    Q = F;
    return (uint16_t)temp;
}

static inline void adc_hl(uint16_t value)
{
    uint32_t temp = HL + value + (F & FLAG_C);
    uint8_t lookup = (uint8_t)(((HL & 0x8800) >> 11) | ((value & 0x8800) >> 10) | ((temp & 0x8800) >> 9));
    MP = (uint16_t)(HL + 1);
    HL = (uint16_t)temp;
    F = ((temp & 0x10000) ? FLAG_C : 0) | overflow_add[lookup >> 4] | (H & (FLAG_3 | FLAG_5 | FLAG_S)) | halfcarry_add[lookup & 0x07] | (HL ? 0 : FLAG_Z);
    Q = F;
}

static inline void sbc_hl(uint16_t value)
{
    uint32_t temp = HL - value - (F & FLAG_C);
    uint8_t lookup = (uint8_t)(((HL & 0x8800) >> 11) | ((value & 0x8800) >> 10) | ((temp & 0x8800) >> 9));
    MP = (uint16_t)(HL + 1);
    HL = (uint16_t)temp;
    F = ((temp & 0x10000) ? FLAG_C : 0) | FLAG_N | overflow_sub[lookup >> 4] | (H & (FLAG_3 | FLAG_5 | FLAG_S)) | halfcarry_sub[lookup & 0x07] | (HL ? 0 : FLAG_Z);
    Q = F;
}

static inline uint8_t inc8(uint8_t value)
{
    ++value;
    F = (uint8_t)((F & FLAG_C) | (value == 0x80 ? FLAG_V : 0) | (value & 0x0f ? 0 : FLAG_H) | sz53[value]);
    Q = F;
    return value;
}

static inline uint8_t dec8(uint8_t value)
{
    F = (uint8_t)((F & FLAG_C) | (value & 0x0f ? 0 : FLAG_H) | FLAG_N);
    --value;
    F |= (uint8_t)((value == 0x7f ? FLAG_V : 0) | sz53[value]);
    Q = F;
    return value;
}

static inline uint8_t rlc(uint8_t value)
{
    value = (uint8_t)((value << 1) | (value >> 7));
    F = (uint8_t)((value & FLAG_C) | sz53p[value]);
    Q = F;
    return value;
}

static inline uint8_t rrc(uint8_t value)
{
    F = value & FLAG_C;
    value = (uint8_t)((value >> 1) | (value << 7));
    F |= sz53p[value];
    Q = F;
    return value;
}

static inline uint8_t rl(uint8_t value)
{
    const uint8_t result = (uint8_t)((value << 1) | (F & FLAG_C));
    F = (uint8_t)((value >> 7) | sz53p[result]);
    Q = F;
    return result;
}

static inline uint8_t rr(uint8_t value)
{
    const uint8_t result = (uint8_t)((value >> 1) | (F << 7));
    F = (uint8_t)((value & FLAG_C) | sz53p[result]);
    Q = F;
    return result;
}

static inline uint8_t sla(uint8_t value)
{
    F = value >> 7;
    value = (uint8_t)(value << 1);
    F |= sz53p[value];
    Q = F;
    return value;
}

static inline uint8_t sra(uint8_t value)
{
    F = value & FLAG_C;
    value = (uint8_t)((value & 0x80) | (value >> 1));
    F |= sz53p[value];
    Q = F;
    return value;
}

// SLL (undocumented): like SLA, with bit 0 set
static inline uint8_t sll(uint8_t value)
{
    F = value >> 7;
    value = (uint8_t)((value << 1) | 0x01);
    F |= sz53p[value];
    Q = F;
    return value;
}

static inline uint8_t srl(uint8_t value)
{
    F = value & FLAG_C;
    value >>= 1;
    F |= sz53p[value];
    Q = F;
    return value;
}

// BIT n,r: flags 5 and 3 from the value tested
static inline void bit(int n, uint8_t value)
{
    F = (uint8_t)((F & FLAG_C) | FLAG_H | (value & (FLAG_3 | FLAG_5)));
    if (!(value & (0x01 << n)))
    {
        F |= FLAG_P | FLAG_Z;
    }
    if (n == 7 && (value & 0x80))
    {
        F |= FLAG_S;
    }
    Q = F;
}

// BIT n,(HL) and BIT n,(IX+d): flags 5 and 3 from the high byte of MEMPTR
static inline void bit_mp(int n, uint8_t value)
{
    F = (uint8_t)((F & FLAG_C) | FLAG_H | (MPH & (FLAG_3 | FLAG_5)));
    if (!(value & (0x01 << n)))
    {
        F |= FLAG_P | FLAG_Z;
    }
    if (n == 7 && (value & 0x80))
    {
        F |= FLAG_S;
    }
    Q = F;
}

static void _NOP_(void) /* NOP          */ { };
static void _0x01(void) /* LD BC,nnnn   */ { C = contend_memory_read(PC++); B = contend_memory_read(PC++); };
static void _0x02(void) /* LD (BC),A    */ { MPL = (uint8_t)(BC + 1); MPH = A; contend_memory_write(BC, A); };
static void _0x03(void) /* INC BC       */ { contend_read_no_mreq(IR, 2); ++BC; };
static void _0x04(void) /* INC B        */ { B = inc8(B); };
static void _0x05(void) /* DEC B        */ { B = dec8(B); };
static void _0x06(void) /* LD B,nn      */ { B = contend_memory_read(PC++); };
static void _0x07(void) /* RLCA         */ { A = (uint8_t)((A << 1) | (A >> 7)); F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | (A & (FLAG_C | FLAG_3 | FLAG_5)); Q = F; };
static void _0x08(void) /* EX AF,AF'    */ { swap(&AF, &AF_); };
static void _0x09(void) /* ADD HL,BC    */ { contend_read_no_mreq(IR, 7); HL = add16(HL, BC); };
static void _0x0a(void) /* LD A,(BC)    */ { MP = BC + 1; A = contend_memory_read(BC); };
static void _0x0b(void) /* DEC BC       */ { contend_read_no_mreq(IR, 2); --BC; };
static void _0x0c(void) /* INC C        */ { C = inc8(C); };
static void _0x0d(void) /* DEC C        */ { C = dec8(C); };
static void _0x0e(void) /* LD C,nn      */ { C = contend_memory_read(PC++); };
static void _0x0f(void) /* RRCA         */ { F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | (A & FLAG_C); A = (uint8_t)((A >> 1) | (A << 7)); F |= (A & (FLAG_3 | FLAG_5)); Q = F; };
static void _0x10(void) /* DJNZ offset  */ { contend_read_no_mreq(IR, 1); --B; if (B) { jr(); } else { contend(PC, 3); ++PC; } };
static void _0x11(void) /* LD DE,nnnn   */ { E = contend_memory_read(PC++); D = contend_memory_read(PC++); };
static void _0x12(void) /* LD (DE),A    */ { MPL = (uint8_t)(DE + 1); MPH = A; contend_memory_write(DE, A); };
static void _0x13(void) /* INC DE       */ { contend_read_no_mreq(IR, 2); ++DE; };
static void _0x14(void) /* INC D        */ { D = inc8(D); };
static void _0x15(void) /* DEC D        */ { D = dec8(D); };
static void _0x16(void) /* LD D,nn      */ { D = contend_memory_read(PC++); };
static void _0x17(void) /* RLA          */ { uint8_t v = A; A = (uint8_t)((A << 1) | (F & FLAG_C)); F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | (A & (FLAG_3 | FLAG_5)) | (v >> 7); Q = F; };
static void _0x18(void) /* JR offset    */ { jr(); };
static void _0x19(void) /* ADD HL,DE    */ { contend_read_no_mreq(IR, 7); HL = add16(HL, DE); };
static void _0x1a(void) /* LD A,(DE)    */ { MP = DE + 1; A = contend_memory_read(DE); };
static void _0x1b(void) /* DEC DE       */ { contend_read_no_mreq(IR, 2); --DE; };
static void _0x1c(void) /* INC E        */ { E = inc8(E); };
static void _0x1d(void) /* DEC E        */ { E = dec8(E); };
static void _0x1e(void) /* LD E,nn      */ { E = contend_memory_read(PC++); };
static void _0x1f(void) /* RRA          */ { uint8_t v = A; A = (uint8_t)((A >> 1) | (F << 7)); F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | (A & (FLAG_3 | FLAG_5)) | (v & FLAG_C); Q = F; };
static void _0x20(void) /* JR NZ,offset */ { if (!(F & FLAG_Z)) { jr(); } else { contend(PC, 3); ++PC; } };
static void _0x21(void) /* LD HL,nnnn   */ { L = contend_memory_read(PC++); H = contend_memory_read(PC++); };
static void _0x22(void) /* LD (nnnn),HL */ { ldw_nn_rr(HL); };
static void _0x23(void) /* INC HL       */ { contend_read_no_mreq(IR, 2); ++HL; };
static void _0x24(void) /* INC H        */ { H = inc8(H); };
static void _0x25(void) /* DEC H        */ { H = dec8(H); };
static void _0x26(void) /* LD H,nn      */ { H = contend_memory_read(PC++); };
static void _0x27(void) /* DAA          */ { uint8_t a = 0, c = (F & FLAG_C); if ((F & FLAG_H) || ((A & 0x0f) > 9)) a = 6; if (c || (A > 0x99)) a |= 0x60; if (A > 0x99) c = FLAG_C; if (F & FLAG_N) { sub_a(a); } else { add_a(a); } F = (F & ~(FLAG_C | FLAG_P)) | c | parity[A]; Q = F; };
static void _0x28(void) /* JR Z,offset  */ { if (F & FLAG_Z) { jr(); } else { contend(PC, 3); ++PC; } };
static void _0x29(void) /* ADD HL,HL    */ { contend_read_no_mreq(IR, 7); HL = add16(HL, HL); };
static void _0x2a(void) /* LD HL,(nnnn) */ { HL = ldw_rr_nn(); };
static void _0x2b(void) /* DEC HL       */ { contend_read_no_mreq(IR, 2); --HL; };
static void _0x2c(void) /* INC L        */ { L = inc8(L); };
static void _0x2d(void) /* DEC L        */ { L = dec8(L); };
static void _0x2e(void) /* LD L,nn      */ { L = contend_memory_read(PC++); };
static void _0x2f(void) /* CPL          */ { A ^= 0xff; F = (F & (FLAG_C | FLAG_P | FLAG_Z | FLAG_S)) | (A & (FLAG_3 | FLAG_5)) | (FLAG_N | FLAG_H); Q = F; };
static void _0x30(void) /* JR NC,offset */ { if (!(F & FLAG_C)) { jr(); } else { contend(PC,3); ++PC; } };
static void _0x31(void) /* LD SP,nnnn   */ { SPL = contend_memory_read(PC++); SPH = contend_memory_read(PC++); };
static void _0x32(void) /* LD (nnnn),A  */ { uint16_t v = contend_memory_read(PC++); v |= contend_memory_read(PC++) << 8; MPL = (uint8_t)(v + 1); MPH = A; contend_memory_write(v, A); };
static void _0x33(void) /* INC SP       */ { contend_read_no_mreq(IR, 2); ++SP; };
static void _0x34(void) /* INC (HL)     */ { uint8_t v = contend_memory_read(HL); contend_read_no_mreq(HL, 1); v = inc8(v); contend_memory_write(HL, v); };
static void _0x35(void) /* DEC (HL)     */ { uint8_t v = contend_memory_read(HL); contend_read_no_mreq(HL, 1); v = dec8(v); contend_memory_write(HL, v); };
static void _0x36(void) /* LD (HL),nn   */ { contend_memory_write(HL, contend_memory_read(PC++)); };
static void _0x37(void) /* SCF          */ { F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | ((IS_CMOS ? A : ((last_q ^ F) | A)) & (FLAG_3 | FLAG_5)) | FLAG_C; Q = F; };
static void _0x38(void) /* JR C,offset  */ { if (F & FLAG_C) { jr(); } else { contend(PC, 3); ++PC; } };
static void _0x39(void) /* ADD HL,SP    */ { contend_read_no_mreq(IR, 7); HL = add16(HL, SP); };
static void _0x3a(void) /* LD A,(nnnn)  */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC++); A = contend_memory_read(MP++); };
static void _0x3b(void) /* DEC SP       */ { contend_read_no_mreq(IR, 2); --SP; };
static void _0x3c(void) /* INC A        */ { A = inc8(A); };
static void _0x3d(void) /* DEC A        */ { A = dec8(A); };
static void _0x3e(void) /* LD A,nn      */ { A = contend_memory_read(PC++); };
static void _0x3f(void) /* CCF          */ { F = (F & (FLAG_P | FLAG_Z | FLAG_S)) | ((F & FLAG_C) ? FLAG_H : FLAG_C) | ((IS_CMOS ? A : ((last_q ^ F) | A)) & (FLAG_3 | FLAG_5)); Q = F; };
static void _0x41(void) /* LD B,C       */ { B = C; };
static void _0x42(void) /* LD B,D       */ { B = D; };
static void _0x43(void) /* LD B,E       */ { B = E; };
static void _0x44(void) /* LD B,H       */ { B = H; };
static void _0x45(void) /* LD B,L       */ { B = L; };
static void _0x46(void) /* LD B,(HL)    */ { B = contend_memory_read(HL); };
static void _0x47(void) /* LD B,A       */ { B = A; };
static void _0x48(void) /* LD C,B       */ { C = B; };
static void _0x4a(void) /* LD C,D       */ { C = D; };
static void _0x4b(void) /* LD C,E       */ { C = E; };
static void _0x4c(void) /* LD C,H       */ { C = H; };
static void _0x4d(void) /* LD C,L       */ { C = L; };
static void _0x4e(void) /* LD C,(HL)    */ { C = contend_memory_read(HL); };
static void _0x4f(void) /* LD C,A       */ { C = A; };
static void _0x50(void) /* LD D,B       */ { D = B; };
static void _0x51(void) /* LD D,C       */ { D = C; };
static void _0x53(void) /* LD D,E       */ { D = E; };
static void _0x54(void) /* LD D,H       */ { D = H; };
static void _0x55(void) /* LD D,L       */ { D = L; };
static void _0x56(void) /* LD D,(HL)    */ { D = contend_memory_read(HL); };
static void _0x57(void) /* LD D,A       */ { D = A; };
static void _0x58(void) /* LD E,B       */ { E = B; };
static void _0x59(void) /* LD E,C       */ { E = C; };
static void _0x5a(void) /* LD E,D       */ { E = D; };
static void _0x5c(void) /* LD E,H       */ { E = H; };
static void _0x5d(void) /* LD E,L       */ { E = L; };
static void _0x5e(void) /* LD E,(HL)    */ { E = contend_memory_read(HL); };
static void _0x5f(void) /* LD E,A       */ { E = A; };
static void _0x60(void) /* LD H,B       */ { H = B; };
static void _0x61(void) /* LD H,C       */ { H = C; };
static void _0x62(void) /* LD H,D       */ { H = D; };
static void _0x63(void) /* LD H,E       */ { H = E; };
static void _0x65(void) /* LD H,L       */ { H = L; };
static void _0x66(void) /* LD H,(HL)    */ { H = contend_memory_read(HL); };
static void _0x67(void) /* LD H,A       */ { H = A; };
static void _0x68(void) /* LD L,B       */ { L = B; };
static void _0x69(void) /* LD L,C       */ { L = C; };
static void _0x6a(void) /* LD L,D       */ { L = D; };
static void _0x6b(void) /* LD L,E       */ { L = E; };
static void _0x6c(void) /* LD L,H       */ { L = H; };
static void _0x6e(void) /* LD L,(HL)    */ { L = contend_memory_read(HL); };
static void _0x6f(void) /* LD L,A       */ { L = A; };
static void _0x70(void) /* LD (HL),B    */ { contend_memory_write(HL, B); };
static void _0x71(void) /* LD (HL),C    */ { contend_memory_write(HL, C); };
static void _0x72(void) /* LD (HL),D    */ { contend_memory_write(HL, D); };
static void _0x73(void) /* LD (HL),E    */ { contend_memory_write(HL, E); };
static void _0x74(void) /* LD (HL),H    */ { contend_memory_write(HL, H); };
static void _0x75(void) /* LD (HL),L    */ { contend_memory_write(HL, L); };
static void _0x76(void) /* HALT         */ { halted = true; --PC; };
static void _0x77(void) /* LD (HL),A    */ { contend_memory_write(HL, A); };
static void _0x78(void) /* LD A,B       */ { A = B; };
static void _0x79(void) /* LD A,C       */ { A = C; };
static void _0x7a(void) /* LD A,D       */ { A = D; };
static void _0x7b(void) /* LD A,E       */ { A = E; };
static void _0x7c(void) /* LD A,H       */ { A = H; };
static void _0x7d(void) /* LD A,L       */ { A = L; };
static void _0x7e(void) /* LD A,(HL)    */ { A = contend_memory_read(HL); };
static void _0x80(void) /* ADD A,B      */ { add_a(B); };
static void _0x81(void) /* ADD A,C      */ { add_a(C); };
static void _0x82(void) /* ADD A,D      */ { add_a(D); };
static void _0x83(void) /* ADD A,E      */ { add_a(E); };
static void _0x84(void) /* ADD A,H      */ { add_a(H); };
static void _0x85(void) /* ADD A,L      */ { add_a(L); };
static void _0x86(void) /* ADD A,(HL)   */ { uint8_t v = contend_memory_read(HL); add_a(v); };
static void _0x87(void) /* ADD A,A      */ { add_a(A); };
static void _0x88(void) /* ADC A,B      */ { adc_a(B); };
static void _0x89(void) /* ADC A,C      */ { adc_a(C); };
static void _0x8a(void) /* ADC A,D      */ { adc_a(D); };
static void _0x8b(void) /* ADC A,E      */ { adc_a(E); };
static void _0x8c(void) /* ADC A,H      */ { adc_a(H); };
static void _0x8d(void) /* ADC A,L      */ { adc_a(L); };
static void _0x8e(void) /* ADC A,(HL)   */ { uint8_t v = contend_memory_read(HL); adc_a(v); };
static void _0x8f(void) /* ADC A,A      */ { adc_a(A); };
static void _0x90(void) /* SUB A,B      */ { sub_a(B); };
static void _0x91(void) /* SUB A,C      */ { sub_a(C); };
static void _0x92(void) /* SUB A,D      */ { sub_a(D); };
static void _0x93(void) /* SUB A,E      */ { sub_a(E); };
static void _0x94(void) /* SUB A,H      */ { sub_a(H); };
static void _0x95(void) /* SUB A,L      */ { sub_a(L); };
static void _0x96(void) /* SUB A,(HL)   */ { uint8_t v = contend_memory_read(HL); sub_a(v); };
static void _0x97(void) /* SUB A,A      */ { sub_a(A); };
static void _0x98(void) /* SBC A,B      */ { sbc_a(B); };
static void _0x99(void) /* SBC A,C      */ { sbc_a(C); };
static void _0x9a(void) /* SBC A,D      */ { sbc_a(D); };
static void _0x9b(void) /* SBC A,E      */ { sbc_a(E); };
static void _0x9c(void) /* SBC A,H      */ { sbc_a(H); };
static void _0x9d(void) /* SBC A,L      */ { sbc_a(L); };
static void _0x9e(void) /* SBC A,(HL)   */ { uint8_t v = contend_memory_read(HL); sbc_a(v); };
static void _0x9f(void) /* SBC A,A      */ { sbc_a(A); };
static void _0xa0(void) /* AND A,B      */ { and_a(B); };
static void _0xa1(void) /* AND A,C      */ { and_a(C); };
static void _0xa2(void) /* AND A,D      */ { and_a(D); };
static void _0xa3(void) /* AND A,E      */ { and_a(E); };
static void _0xa4(void) /* AND A,H      */ { and_a(H); };
static void _0xa5(void) /* AND A,L      */ { and_a(L); };
static void _0xa6(void) /* AND A,(HL)   */ { uint8_t v = contend_memory_read(HL); and_a(v); };
static void _0xa7(void) /* AND A,A      */ { and_a(A); };
static void _0xa8(void) /* XOR A,B      */ { xor_a(B); };
static void _0xa9(void) /* XOR A,C      */ { xor_a(C); };
static void _0xaa(void) /* XOR A,D      */ { xor_a(D); };
static void _0xab(void) /* XOR A,E      */ { xor_a(E); };
static void _0xac(void) /* XOR A,H      */ { xor_a(H); };
static void _0xad(void) /* XOR A,L      */ { xor_a(L); };
static void _0xae(void) /* XOR A,(HL)   */ { uint8_t v = contend_memory_read(HL); xor_a(v); };
static void _0xaf(void) /* XOR A,A      */ { xor_a(A); };
static void _0xb0(void) /* OR A,B       */ { or_a(B); };
static void _0xb1(void) /* OR A,C       */ { or_a(C); };
static void _0xb2(void) /* OR A,D       */ { or_a(D); };
static void _0xb3(void) /* OR A,E       */ { or_a(E); };
static void _0xb4(void) /* OR A,H       */ { or_a(H); };
static void _0xb5(void) /* OR A,L       */ { or_a(L); };
static void _0xb6(void) /* OR A,(HL)    */ { uint8_t v = contend_memory_read(HL); or_a(v); };
static void _0xb7(void) /* OR A,A       */ { or_a(A); };
static void _0xb8(void) /* CP B         */ { cp_a(B); };
static void _0xb9(void) /* CP C         */ { cp_a(C); };
static void _0xba(void) /* CP D         */ { cp_a(D); };
static void _0xbb(void) /* CP E         */ { cp_a(E); };
static void _0xbc(void) /* CP H         */ { cp_a(H); };
static void _0xbd(void) /* CP L         */ { cp_a(L); };
static void _0xbe(void) /* CP (HL)      */ { uint8_t v = contend_memory_read(HL); cp_a(v); };
static void _0xbf(void) /* CP A         */ { cp_a(A); };
static void _0xc0(void) /* RET NZ       */ { contend_read_no_mreq(IR, 1); if (!(F & FLAG_Z)) { ret(); } };
static void _0xc1(void) /* POP BC       */ { BC = popw(); };
static void _0xc2(void) /* JP NZ,nnnn   */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_Z)) { jp(); } else { ++PC; } };
static void _0xc3(void) /* JP nnnn      */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); jp(); };
static void _0xc4(void) /* CALL NZ,nnnn */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_Z)) { call(); } else { ++PC; } };
static void _0xc5(void) /* PUSH BC      */ { contend_read_no_mreq(IR, 1); pushw(BC); };
static void _0xc6(void) /* ADD A,nn     */ { uint8_t v = contend_memory_read(PC++); add_a(v); };
static void _0xc7(void) /* RST 00       */ { contend_read_no_mreq(IR, 1); rst(0x00); };
static void _0xc8(void) /* RET Z        */ { contend_read_no_mreq(IR, 1); if (F & FLAG_Z) { ret(); } };
static void _0xc9(void) /* RET          */ { ret(); };
static void _0xca(void) /* JP Z,nnnn    */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_Z) { jp(); } else { ++PC; } };
static void _0xcc(void) /* CALL Z,nnnn  */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_Z) { call(); } else { ++PC; } };
static void _0xcd(void) /* CALL nnnn    */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); call(); };
static void _0xce(void) /* ADC A,nn     */ { uint8_t v = contend_memory_read(PC++); adc_a(v); };
static void _0xcf(void) /* RST 8        */ { contend_read_no_mreq(IR, 1); rst(0x08); };
static void _0xd0(void) /* RET NC       */ { contend_read_no_mreq(IR, 1); if (!(F & FLAG_C)) { ret(); } };
static void _0xd1(void) /* POP DE       */ { DE = popw(); };
static void _0xd2(void) /* JP NC,nnnn   */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_C)) { jp(); } else { ++PC; } };
static void _0xd3(void) /* OUT (nn),A   */ { uint8_t v = contend_memory_read(PC++); uint16_t port = (uint16_t)(v | (A << 8)); MPH = A; MPL = v + 1; IO_write(port, A); };
static void _0xd4(void) /* CALL NC,nnnn */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_C)) { call(); } else { ++PC; } };
static void _0xd5(void) /* PUSH DE      */ { contend_read_no_mreq(IR, 1); pushw(DE); };
static void _0xd6(void) /* SUB nn       */ { uint8_t v = contend_memory_read(PC++); sub_a(v); };
static void _0xd7(void) /* RST 10       */ { contend_read_no_mreq(IR, 1); rst(0x10); };
static void _0xd8(void) /* RET C        */ { contend_read_no_mreq(IR, 1); if (F & FLAG_C) { ret(); } };
static void _0xd9(void) /* EXX          */ { swap(&BC, &BC_); swap(&DE, &DE_); swap(&HL, &HL_); };
static void _0xda(void) /* JP C,nnnn    */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_C) { jp(); } else { ++PC; } };
static void _0xdb(void) /* IN A,(nn)    */ { uint16_t port = (uint16_t)(contend_memory_read(PC++) + (A << 8)); A = IO_read(port); MP = port + 1; };
static void _0xdc(void) /* CALL C,nnnn  */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_C) { call(); } else { ++PC; } };
static void _0xde(void) /* SBC A,nn     */ { uint8_t v = contend_memory_read(PC++); sbc_a(v); };
static void _0xdf(void) /* RST 18       */ { contend_read_no_mreq(IR, 1); rst(0x18); };
static void _0xe0(void) /* RET PO       */ { contend_read_no_mreq(IR, 1); if (!(F & FLAG_P)) { ret(); } };
static void _0xe1(void) /* POP HL       */ { HL = popw(); };
static void _0xe2(void) /* JP PO,nnnn   */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_P)) { jp(); } else { ++PC; } };
static void _0xe3(void) /* EX (SP),HL   */ { uint8_t vl = contend_memory_read(SP), vh = contend_memory_read(SP + 1); contend_read_no_mreq(SP + 1, 1); contend_memory_write(SP + 1, H); contend_memory_write(SP, L); contend_read_no_mreq(SP, 2); L = MPL = vl; H = MPH = vh; };
static void _0xe4(void) /* CALL PO,nnnn */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_P)) { call(); } else { ++PC; } };
static void _0xe5(void) /* PUSH HL      */ { contend_read_no_mreq(IR, 1); pushw(HL); };
static void _0xe6(void) /* AND nn       */ { and_a(contend_memory_read(PC++)); };
static void _0xe7(void) /* RST 20       */ { contend_read_no_mreq(IR, 1); rst(0x20); };
static void _0xe8(void) /* RET PE       */ { contend_read_no_mreq(IR, 1); if (F & FLAG_P) { ret(); } };
static void _0xe9(void) /* JP HL        */ { PC = HL; };
static void _0xea(void) /* JP PE,nnnn   */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_P) { jp(); } else { ++PC; } };
static void _0xeb(void) /* EX DE,HL     */ { swap(&DE, &HL); };
static void _0xec(void) /* CALL PE,nnnn */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_P) { call(); } else { ++PC; } };
static void _0xee(void) /* XOR A,nn     */ { xor_a(contend_memory_read(PC++)); };
static void _0xef(void) /* RST 28       */ { contend_read_no_mreq(IR, 1); rst(0x28); };
static void _0xf0(void) /* RET P        */ { contend_read_no_mreq(IR, 1); if (!(F & FLAG_S)) { ret(); } };
static void _0xf1(void) /* POP AF       */ { AF = popw(); };
static void _0xf2(void) /* JP P,nnnn    */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_S)) { jp(); } else { ++PC; } };
static void _0xf3(void) /* DI           */ { IFF1 = false; IFF2 = false; };
static void _0xf4(void) /* CALL P,nnnn  */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (!(F & FLAG_S)) { call(); } else { ++PC; } };
static void _0xf5(void) /* PUSH AF      */ { contend_read_no_mreq(IR, 1); pushw(AF); };
static void _0xf6(void) /* OR nn        */ { or_a(contend_memory_read(PC++)); };
static void _0xf7(void) /* RST 30       */ { contend_read_no_mreq(IR, 1); rst(0x30); };
static void _0xf8(void) /* RET M        */ { contend_read_no_mreq(IR, 1); if (F & FLAG_S) { ret(); } };
static void _0xf9(void) /* LD SP,HL     */ { contend_read_no_mreq(IR, 1); contend_read_no_mreq(IR, 1); SP = HL; };
static void _0xfa(void) /* JP M,nnnn    */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_S) { jp(); } else { ++PC; } };
static void _0xfb(void) /* EI           */ { IFF1 = true; IFF2 = true; interrupt_just_enabled = true; };
static void _0xfc(void) /* CALL M,nnnn  */ { MPL = contend_memory_read(PC++); MPH = contend_memory_read(PC); if (F & FLAG_S) { call(); } else { ++PC; } };
static void _0xfe(void) /* CP nn        */ { uint8_t v = contend_memory_read(PC++); cp_a(v); };
static void _0xff(void) /* RST 38       */ { contend_read_no_mreq(IR, 1); rst(0x38); };

static void _0xcb00(void) /* RLC B      */ { B = rlc(B); };
static void _0xcb01(void) /* RLC C      */ { C = rlc(C); };
static void _0xcb02(void) /* RLC D      */ { D = rlc(D); };
static void _0xcb03(void) /* RLC E      */ { E = rlc(E); };
static void _0xcb04(void) /* RLC H      */ { H = rlc(H); };
static void _0xcb05(void) /* RLC L      */ { L = rlc(L); };
static void _0xcb06(void) /* RLC (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = rlc(t); contend_memory_write(HL, t); };
static void _0xcb07(void) /* RLC A      */ { A = rlc(A); };
static void _0xcb08(void) /* RRC B      */ { B = rrc(B); };
static void _0xcb09(void) /* RRC C      */ { C = rrc(C); };
static void _0xcb0a(void) /* RRC D      */ { D = rrc(D); };
static void _0xcb0b(void) /* RRC E      */ { E = rrc(E); };
static void _0xcb0c(void) /* RRC H      */ { H = rrc(H); };
static void _0xcb0d(void) /* RRC L      */ { L = rrc(L); };
static void _0xcb0e(void) /* RRC (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = rrc(t); contend_memory_write(HL, t); };
static void _0xcb0f(void) /* RRC A      */ { A = rrc(A); };
static void _0xcb10(void) /* RL B       */ { B = rl(B); };
static void _0xcb11(void) /* RL C       */ { C = rl(C); };
static void _0xcb12(void) /* RL D       */ { D = rl(D); };
static void _0xcb13(void) /* RL E       */ { E = rl(E); };
static void _0xcb14(void) /* RL H       */ { H = rl(H); };
static void _0xcb15(void) /* RL L       */ { L = rl(L); };
static void _0xcb16(void) /* RL (HL)    */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = rl(t); contend_memory_write(HL, t); };
static void _0xcb17(void) /* RL A       */ { A = rl(A); };
static void _0xcb18(void) /* RR B       */ { B = rr(B); };
static void _0xcb19(void) /* RR C       */ { C = rr(C); };
static void _0xcb1a(void) /* RR D       */ { D = rr(D); };
static void _0xcb1b(void) /* RR E       */ { E = rr(E); };
static void _0xcb1c(void) /* RR H       */ { H = rr(H); };
static void _0xcb1d(void) /* RR L       */ { L = rr(L); };
static void _0xcb1e(void) /* RR (HL)    */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = rr(t); contend_memory_write(HL, t); };
static void _0xcb1f(void) /* RR A       */ { A = rr(A); };
static void _0xcb20(void) /* SLA B      */ { B = sla(B); };
static void _0xcb21(void) /* SLA C      */ { C = sla(C); };
static void _0xcb22(void) /* SLA D      */ { D = sla(D); };
static void _0xcb23(void) /* SLA E      */ { E = sla(E); };
static void _0xcb24(void) /* SLA H      */ { H = sla(H); };
static void _0xcb25(void) /* SLA L      */ { L = sla(L); };
static void _0xcb26(void) /* SLA (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = sla(t); contend_memory_write(HL, t); };
static void _0xcb27(void) /* SLA A      */ { A = sla(A); };
static void _0xcb28(void) /* SRA B      */ { B = sra(B); };
static void _0xcb29(void) /* SRA C      */ { C = sra(C); };
static void _0xcb2a(void) /* SRA D      */ { D = sra(D); };
static void _0xcb2b(void) /* SRA E      */ { E = sra(E); };
static void _0xcb2c(void) /* SRA H      */ { H = sra(H); };
static void _0xcb2d(void) /* SRA L      */ { L = sra(L); };
static void _0xcb2e(void) /* SRA (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = sra(t); contend_memory_write(HL, t); };
static void _0xcb2f(void) /* SRA A      */ { A = sra(A); };
static void _0xcb30(void) /* SLL B      */ { B = sll(B); };
static void _0xcb31(void) /* SLL C      */ { C = sll(C); };
static void _0xcb32(void) /* SLL D      */ { D = sll(D); };
static void _0xcb33(void) /* SLL E      */ { E = sll(E); };
static void _0xcb34(void) /* SLL H      */ { H = sll(H); };
static void _0xcb35(void) /* SLL L      */ { L = sll(L); };
static void _0xcb36(void) /* SLL (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = sll(t); contend_memory_write(HL, t); };
static void _0xcb37(void) /* SLL A      */ { A = sll(A); };
static void _0xcb38(void) /* SRL B      */ { B = srl(B); };
static void _0xcb39(void) /* SRL C      */ { C = srl(C); };
static void _0xcb3a(void) /* SRL D      */ { D = srl(D); };
static void _0xcb3b(void) /* SRL E      */ { E = srl(E); };
static void _0xcb3c(void) /* SRL H      */ { H = srl(H); };
static void _0xcb3d(void) /* SRL L      */ { L = srl(L); };
static void _0xcb3e(void) /* SRL (HL)   */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); t = srl(t); contend_memory_write(HL, t); };
static void _0xcb3f(void) /* SRL A      */ { A = srl(A); };
static void _0xcb40(void) /* BIT 0,B    */ { bit(0, B); };
static void _0xcb41(void) /* BIT 0,C    */ { bit(0, C); };
static void _0xcb42(void) /* BIT 0,D    */ { bit(0, D); };
static void _0xcb43(void) /* BIT 0,E    */ { bit(0, E); };
static void _0xcb44(void) /* BIT 0,H    */ { bit(0, H); };
static void _0xcb45(void) /* BIT 0,L    */ { bit(0, L); };
static void _0xcb46(void) /* BIT 0,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(0, t); };
static void _0xcb47(void) /* BIT 0,A    */ { bit(0, A); };
static void _0xcb48(void) /* BIT 1,B    */ { bit(1, B); };
static void _0xcb49(void) /* BIT 1,C    */ { bit(1, C); };
static void _0xcb4a(void) /* BIT 1,D    */ { bit(1, D); };
static void _0xcb4b(void) /* BIT 1,E    */ { bit(1, E); };
static void _0xcb4c(void) /* BIT 1,H    */ { bit(1, H); };
static void _0xcb4d(void) /* BIT 1,L    */ { bit(1, L); };
static void _0xcb4e(void) /* BIT 1,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(1, t); };
static void _0xcb4f(void) /* BIT 1,A    */ { bit(1, A); };
static void _0xcb50(void) /* BIT 2,B    */ { bit(2, B); };
static void _0xcb51(void) /* BIT 2,C    */ { bit(2, C); };
static void _0xcb52(void) /* BIT 2,D    */ { bit(2, D); };
static void _0xcb53(void) /* BIT 2,E    */ { bit(2, E); };
static void _0xcb54(void) /* BIT 2,H    */ { bit(2, H); };
static void _0xcb55(void) /* BIT 2,L    */ { bit(2, L); };
static void _0xcb56(void) /* BIT 2,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(2, t); };
static void _0xcb57(void) /* BIT 2,A    */ { bit(2, A); };
static void _0xcb58(void) /* BIT 3,B    */ { bit(3, B); };
static void _0xcb59(void) /* BIT 3,C    */ { bit(3, C); };
static void _0xcb5a(void) /* BIT 3,D    */ { bit(3, D); };
static void _0xcb5b(void) /* BIT 3,E    */ { bit(3, E); };
static void _0xcb5c(void) /* BIT 3,H    */ { bit(3, H); };
static void _0xcb5d(void) /* BIT 3,L    */ { bit(3, L); };
static void _0xcb5e(void) /* BIT 3,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(3, t); };
static void _0xcb5f(void) /* BIT 3,A    */ { bit(3, A); };
static void _0xcb60(void) /* BIT 4,B    */ { bit(4, B); };
static void _0xcb61(void) /* BIT 4,C    */ { bit(4, C); };
static void _0xcb62(void) /* BIT 4,D    */ { bit(4, D); };
static void _0xcb63(void) /* BIT 4,E    */ { bit(4, E); };
static void _0xcb64(void) /* BIT 4,H    */ { bit(4, H); };
static void _0xcb65(void) /* BIT 4,L    */ { bit(4, L); };
static void _0xcb66(void) /* BIT 4,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(4, t); };
static void _0xcb67(void) /* BIT 4,A    */ { bit(4, A); };
static void _0xcb68(void) /* BIT 5,B    */ { bit(5, B); };
static void _0xcb69(void) /* BIT 5,C    */ { bit(5, C); };
static void _0xcb6a(void) /* BIT 5,D    */ { bit(5, D); };
static void _0xcb6b(void) /* BIT 5,E    */ { bit(5, E); };
static void _0xcb6c(void) /* BIT 5,H    */ { bit(5, H); };
static void _0xcb6d(void) /* BIT 5,L    */ { bit(5, L); };
static void _0xcb6e(void) /* BIT 5,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(5, t); };
static void _0xcb6f(void) /* BIT 5,A    */ { bit(5, A); };
static void _0xcb70(void) /* BIT 6,B    */ { bit(6, B); };
static void _0xcb71(void) /* BIT 6,C    */ { bit(6, C); };
static void _0xcb72(void) /* BIT 6,D    */ { bit(6, D); };
static void _0xcb73(void) /* BIT 6,E    */ { bit(6, E); };
static void _0xcb74(void) /* BIT 6,H    */ { bit(6, H); };
static void _0xcb75(void) /* BIT 6,L    */ { bit(6, L); };
static void _0xcb76(void) /* BIT 6,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(6, t); };
static void _0xcb77(void) /* BIT 6,A    */ { bit(6, A); };
static void _0xcb78(void) /* BIT 7,B    */ { bit(7, B); };
static void _0xcb79(void) /* BIT 7,C    */ { bit(7, C); };
static void _0xcb7a(void) /* BIT 7,D    */ { bit(7, D); };
static void _0xcb7b(void) /* BIT 7,E    */ { bit(7, E); };
static void _0xcb7c(void) /* BIT 7,H    */ { bit(7, H); };
static void _0xcb7d(void) /* BIT 7,L    */ { bit(7, L); };
static void _0xcb7e(void) /* BIT 7,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); bit_mp(7, t); };
static void _0xcb7f(void) /* BIT 7,A    */ { bit(7, A); };
static void _0xcb80(void) /* RES 0,B    */ { B &= 0xfe; };
static void _0xcb81(void) /* RES 0,C    */ { C &= 0xfe; };
static void _0xcb82(void) /* RES 0,D    */ { D &= 0xfe; };
static void _0xcb83(void) /* RES 0,E    */ { E &= 0xfe; };
static void _0xcb84(void) /* RES 0,H    */ { H &= 0xfe; };
static void _0xcb85(void) /* RES 0,L    */ { L &= 0xfe; };
static void _0xcb86(void) /* RES 0,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xfe); };
static void _0xcb87(void) /* RES 0,A    */ { A &= 0xfe; };
static void _0xcb88(void) /* RES 1,B    */ { B &= 0xfd; };
static void _0xcb89(void) /* RES 1,C    */ { C &= 0xfd; };
static void _0xcb8a(void) /* RES 1,D    */ { D &= 0xfd; };
static void _0xcb8b(void) /* RES 1,E    */ { E &= 0xfd; };
static void _0xcb8c(void) /* RES 1,H    */ { H &= 0xfd; };
static void _0xcb8d(void) /* RES 1,L    */ { L &= 0xfd; };
static void _0xcb8e(void) /* RES 1,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xfd); };
static void _0xcb8f(void) /* RES 1,A    */ { A &= 0xfd; };
static void _0xcb90(void) /* RES 2,B    */ { B &= 0xfb; };
static void _0xcb91(void) /* RES 2,C    */ { C &= 0xfb; };
static void _0xcb92(void) /* RES 2,D    */ { D &= 0xfb; };
static void _0xcb93(void) /* RES 2,E    */ { E &= 0xfb; };
static void _0xcb94(void) /* RES 2,H    */ { H &= 0xfb; };
static void _0xcb95(void) /* RES 2,L    */ { L &= 0xfb; };
static void _0xcb96(void) /* RES 2,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xfb); };
static void _0xcb97(void) /* RES 2,A    */ { A &= 0xfb; };
static void _0xcb98(void) /* RES 3,B    */ { B &= 0xf7; };
static void _0xcb99(void) /* RES 3,C    */ { C &= 0xf7; };
static void _0xcb9a(void) /* RES 3,D    */ { D &= 0xf7; };
static void _0xcb9b(void) /* RES 3,E    */ { E &= 0xf7; };
static void _0xcb9c(void) /* RES 3,H    */ { H &= 0xf7; };
static void _0xcb9d(void) /* RES 3,L    */ { L &= 0xf7; };
static void _0xcb9e(void) /* RES 3,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xf7); };
static void _0xcb9f(void) /* RES 3,A    */ { A &= 0xf7; };
static void _0xcba0(void) /* RES 4,B    */ { B &= 0xef; };
static void _0xcba1(void) /* RES 4,C    */ { C &= 0xef; };
static void _0xcba2(void) /* RES 4,D    */ { D &= 0xef; };
static void _0xcba3(void) /* RES 4,E    */ { E &= 0xef; };
static void _0xcba4(void) /* RES 4,H    */ { H &= 0xef; };
static void _0xcba5(void) /* RES 4,L    */ { L &= 0xef; };
static void _0xcba6(void) /* RES 4,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xef); };
static void _0xcba7(void) /* RES 4,A    */ { A &= 0xef; };
static void _0xcba8(void) /* RES 5,B    */ { B &= 0xdf; };
static void _0xcba9(void) /* RES 5,C    */ { C &= 0xdf; };
static void _0xcbaa(void) /* RES 5,D    */ { D &= 0xdf; };
static void _0xcbab(void) /* RES 5,E    */ { E &= 0xdf; };
static void _0xcbac(void) /* RES 5,H    */ { H &= 0xdf; };
static void _0xcbad(void) /* RES 5,L    */ { L &= 0xdf; };
static void _0xcbae(void) /* RES 5,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xdf); };
static void _0xcbaf(void) /* RES 5,A    */ { A &= 0xdf; };
static void _0xcbb0(void) /* RES 6,B    */ { B &= 0xbf; };
static void _0xcbb1(void) /* RES 6,C    */ { C &= 0xbf; };
static void _0xcbb2(void) /* RES 6,D    */ { D &= 0xbf; };
static void _0xcbb3(void) /* RES 6,E    */ { E &= 0xbf; };
static void _0xcbb4(void) /* RES 6,H    */ { H &= 0xbf; };
static void _0xcbb5(void) /* RES 6,L    */ { L &= 0xbf; };
static void _0xcbb6(void) /* RES 6,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0xbf); };
static void _0xcbb7(void) /* RES 6,A    */ { A &= 0xbf; };
static void _0xcbb8(void) /* RES 7,B    */ { B &= 0x7f; };
static void _0xcbb9(void) /* RES 7,C    */ { C &= 0x7f; };
static void _0xcbba(void) /* RES 7,D    */ { D &= 0x7f; };
static void _0xcbbb(void) /* RES 7,E    */ { E &= 0x7f; };
static void _0xcbbc(void) /* RES 7,H    */ { H &= 0x7f; };
static void _0xcbbd(void) /* RES 7,L    */ { L &= 0x7f; };
static void _0xcbbe(void) /* RES 7,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t & 0x7f); };
static void _0xcbbf(void) /* RES 7,A    */ { A &= 0x7f; };
static void _0xcbc0(void) /* SET 0,B    */ { B |= 0x01; };
static void _0xcbc1(void) /* SET 0,C    */ { C |= 0x01; };
static void _0xcbc2(void) /* SET 0,D    */ { D |= 0x01; };
static void _0xcbc3(void) /* SET 0,E    */ { E |= 0x01; };
static void _0xcbc4(void) /* SET 0,H    */ { H |= 0x01; };
static void _0xcbc5(void) /* SET 0,L    */ { L |= 0x01; };
static void _0xcbc6(void) /* SET 0,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x01); };
static void _0xcbc7(void) /* SET 0,A    */ { A |= 0x01; };
static void _0xcbc8(void) /* SET 1,B    */ { B |= 0x02; };
static void _0xcbc9(void) /* SET 1,C    */ { C |= 0x02; };
static void _0xcbca(void) /* SET 1,D    */ { D |= 0x02; };
static void _0xcbcb(void) /* SET 1,E    */ { E |= 0x02; };
static void _0xcbcc(void) /* SET 1,H    */ { H |= 0x02; };
static void _0xcbcd(void) /* SET 1,L    */ { L |= 0x02; };
static void _0xcbce(void) /* SET 1,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x02); };
static void _0xcbcf(void) /* SET 1,A    */ { A |= 0x02; };
static void _0xcbd0(void) /* SET 2,B    */ { B |= 0x04; };
static void _0xcbd1(void) /* SET 2,C    */ { C |= 0x04; };
static void _0xcbd2(void) /* SET 2,D    */ { D |= 0x04; };
static void _0xcbd3(void) /* SET 2,E    */ { E |= 0x04; };
static void _0xcbd4(void) /* SET 2,H    */ { H |= 0x04; };
static void _0xcbd5(void) /* SET 2,L    */ { L |= 0x04; };
static void _0xcbd6(void) /* SET 2,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x04); };
static void _0xcbd7(void) /* SET 2,A    */ { A |= 0x04; };
static void _0xcbd8(void) /* SET 3,B    */ { B |= 0x08; };
static void _0xcbd9(void) /* SET 3,C    */ { C |= 0x08; };
static void _0xcbda(void) /* SET 3,D    */ { D |= 0x08; };
static void _0xcbdb(void) /* SET 3,E    */ { E |= 0x08; };
static void _0xcbdc(void) /* SET 3,H    */ { H |= 0x08; };
static void _0xcbdd(void) /* SET 3,L    */ { L |= 0x08; };
static void _0xcbde(void) /* SET 3,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x08); };
static void _0xcbdf(void) /* SET 3,A    */ { A |= 0x08; };
static void _0xcbe0(void) /* SET 4,B    */ { B |= 0x10; };
static void _0xcbe1(void) /* SET 4,C    */ { C |= 0x10; };
static void _0xcbe2(void) /* SET 4,D    */ { D |= 0x10; };
static void _0xcbe3(void) /* SET 4,E    */ { E |= 0x10; };
static void _0xcbe4(void) /* SET 4,H    */ { H |= 0x10; };
static void _0xcbe5(void) /* SET 4,L    */ { L |= 0x10; };
static void _0xcbe6(void) /* SET 4,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x10); };
static void _0xcbe7(void) /* SET 4,A    */ { A |= 0x10; };
static void _0xcbe8(void) /* SET 5,B    */ { B |= 0x20; };
static void _0xcbe9(void) /* SET 5,C    */ { C |= 0x20; };
static void _0xcbea(void) /* SET 5,D    */ { D |= 0x20; };
static void _0xcbeb(void) /* SET 5,E    */ { E |= 0x20; };
static void _0xcbec(void) /* SET 5,H    */ { H |= 0x20; };
static void _0xcbed(void) /* SET 5,L    */ { L |= 0x20; };
static void _0xcbee(void) /* SET 5,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x20); };
static void _0xcbef(void) /* SET 5,A    */ { A |= 0x20; };
static void _0xcbf0(void) /* SET 6,B    */ { B |= 0x40; };
static void _0xcbf1(void) /* SET 6,C    */ { C |= 0x40; };
static void _0xcbf2(void) /* SET 6,D    */ { D |= 0x40; };
static void _0xcbf3(void) /* SET 6,E    */ { E |= 0x40; };
static void _0xcbf4(void) /* SET 6,H    */ { H |= 0x40; };
static void _0xcbf5(void) /* SET 6,L    */ { L |= 0x40; };
static void _0xcbf6(void) /* SET 6,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x40); };
static void _0xcbf7(void) /* SET 6,A    */ { A |= 0x40; };
static void _0xcbf8(void) /* SET 7,B    */ { B |= 0x80; };
static void _0xcbf9(void) /* SET 7,C    */ { C |= 0x80; };
static void _0xcbfa(void) /* SET 7,D    */ { D |= 0x80; };
static void _0xcbfb(void) /* SET 7,E    */ { E |= 0x80; };
static void _0xcbfc(void) /* SET 7,H    */ { H |= 0x80; };
static void _0xcbfd(void) /* SET 7,L    */ { L |= 0x80; };
static void _0xcbfe(void) /* SET 7,(HL) */ { uint8_t t = contend_memory_read(HL); contend_read_no_mreq(HL, 1); contend_memory_write(HL, t | 0x80); };
static void _0xcbff(void) /* SET 7,A    */ { A |= 0x80; };

static void _RETRY_(void) /*               */ { --PC; --R; retry_opcode = true; };

static void _0xdd09(void) /* ADD IX,BC     */ { contend_read_no_mreq(IR, 7); IX = add16(IX, BC); };
static void _0xdd19(void) /* ADD IX,DE     */ { contend_read_no_mreq(IR, 7); IX = add16(IX, DE); };
static void _0xdd21(void) /* LD IX,nnnn    */ { IXL = contend_memory_read(PC++); IXH = contend_memory_read(PC++); };
static void _0xdd22(void) /* LD (nnnn),IX  */ { ldw_nn_rr(IX); };
static void _0xdd23(void) /* INC IX        */ { contend_read_no_mreq(IR, 2); ++IX; };
static void _0xdd24(void) /* INC IXH       */ { IXH = inc8(IXH); };
static void _0xdd25(void) /* DEC IXH       */ { IXH = dec8(IXH); };
static void _0xdd26(void) /* LD IXH,nn     */ { IXH = contend_memory_read(PC++); };
static void _0xdd29(void) /* ADD IX,IX     */ { contend_read_no_mreq(IR, 7); IX = add16(IX, IX); };
static void _0xdd2a(void) /* LD IX,(nnnn)  */ { IX = ldw_rr_nn(); };
static void _0xdd2b(void) /* DEC IX        */ { contend_read_no_mreq(IR, 2); --IX;  };
static void _0xdd2c(void) /* INC IXL       */ { IXL = inc8(IXL); };
static void _0xdd2d(void) /* DEC IXL       */ { IXL = dec8(IXL); };
static void _0xdd2e(void) /* LD IXL,nn     */ { IXL = contend_memory_read(PC++); };
static void _0xdd34(void) /* INC (IX+dd)   */ { uint8_t o = contend_memory_read(PC), t; contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = inc8(t); contend_memory_write(MP, t); };
static void _0xdd35(void) /* DEC (IX+dd)   */ { uint8_t o = contend_memory_read(PC), t; contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = dec8(t); contend_memory_write(MP, t); };
static void _0xdd36(void) /* LD (IX+dd),nn */ { uint8_t o = contend_memory_read(PC++), t = contend_memory_read(PC); contend_read_no_mreq(PC, 2); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, t); };
static void _0xdd39(void) /* ADD IX,SP     */ { contend_read_no_mreq(IR, 7); IX = add16(IX, SP); };
static void _0xdd44(void) /* LD B,IXH      */ { B = IXH; };
static void _0xdd45(void) /* LD B,IXL      */ { B = IXL; };
static void _0xdd46(void) /* LD B,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); B = contend_memory_read(MP); };
static void _0xdd4c(void) /* LD C,IXH      */ { C = IXH; };
static void _0xdd4d(void) /* LD C,IXL      */ { C = IXL; };
static void _0xdd4e(void) /* LD C,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); C = contend_memory_read(MP); };
static void _0xdd54(void) /* LD D,IXH      */ { D = IXH; };
static void _0xdd55(void) /* LD D,IXL      */ { D = IXL; };
static void _0xdd56(void) /* LD D,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); D = contend_memory_read(MP); };
static void _0xdd5c(void) /* LD E,IXH      */ { E = IXH; };
static void _0xdd5d(void) /* LD E,IXL      */ { E = IXL; };
static void _0xdd5e(void) /* LD E,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); E = contend_memory_read(MP); };
static void _0xdd60(void) /* LD IXH,B      */ { IXH = B; };
static void _0xdd61(void) /* LD IXH,C      */ { IXH = C; };
static void _0xdd62(void) /* LD IXH,D      */ { IXH = D; };
static void _0xdd63(void) /* LD IXH,E      */ { IXH = E; };
static void _0xdd65(void) /* LD IXH,IXL    */ { IXH = IXL; };
static void _0xdd66(void) /* LD H,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); H = contend_memory_read(MP); };
static void _0xdd67(void) /* LD IXH,A      */ { IXH = A; };
static void _0xdd68(void) /* LD IXL,B      */ { IXL = B; };
static void _0xdd69(void) /* LD IXL,C      */ { IXL = C; };
static void _0xdd6a(void) /* LD IXL,D      */ { IXL = D; };
static void _0xdd6b(void) /* LD IXL,E      */ { IXL = E; };
static void _0xdd6c(void) /* LD IXL,IXH    */ { IXL = IXH; };
static void _0xdd6e(void) /* LD L,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); L = contend_memory_read(MP); };
static void _0xdd6f(void) /* LD IXL,A      */ { IXL = A; };
static void _0xdd70(void) /* LD (IX+dd),B  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, B); };
static void _0xdd71(void) /* LD (IX+dd),C  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, C); };
static void _0xdd72(void) /* LD (IX+dd),D  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, D); };
static void _0xdd73(void) /* LD (IX+dd),E  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, E); };
static void _0xdd74(void) /* LD (IX+dd),H  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, H); };
static void _0xdd75(void) /* LD (IX+dd),L  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, L); };
static void _0xdd77(void) /* LD (IX+dd),A  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); contend_memory_write(MP, A); };
static void _0xdd7c(void) /* LD A,IXH      */ { A = IXH; };
static void _0xdd7d(void) /* LD A,IXL      */ { A = IXL; };
static void _0xdd7e(void) /* LD A,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); A = contend_memory_read(MP); };
static void _0xdd84(void) /* ADD A,IXH     */ { add_a(IXH); };
static void _0xdd85(void) /* ADD A,IXL     */ { add_a(IXL); };
static void _0xdd86(void) /* ADD A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); add_a(v); };
static void _0xdd8c(void) /* ADC A,IXH     */ { adc_a(IXH); };
static void _0xdd8d(void) /* ADC A,IXL     */ { adc_a(IXL); };
static void _0xdd8e(void) /* ADC A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); adc_a(v); };
static void _0xdd94(void) /* SUB A,IXH     */ { sub_a(IXH); };
static void _0xdd95(void) /* SUB A,IXL     */ { sub_a(IXL); };
static void _0xdd96(void) /* SUB A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); sub_a(v); };
static void _0xdd9c(void) /* SBC A,IXH     */ { sbc_a(IXH); };
static void _0xdd9d(void) /* SBC A,IXL     */ { sbc_a(IXL); };
static void _0xdd9e(void) /* SBC A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); sbc_a(v); };
static void _0xdda4(void) /* AND A,IXH     */ { and_a(IXH); };
static void _0xdda5(void) /* AND A,IXL     */ { and_a(IXL); };
static void _0xdda6(void) /* AND A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); and_a(v); };
static void _0xddac(void) /* XOR A,IXH     */ { xor_a(IXH); };
static void _0xddad(void) /* XOR A,IXL     */ { xor_a(IXL); };
static void _0xddae(void) /* XOR A,(IX+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); xor_a(v); };
static void _0xddb4(void) /* OR A,IXH      */ { or_a(IXH); };
static void _0xddb5(void) /* OR A,IXL      */ { or_a(IXL); };
static void _0xddb6(void) /* OR A,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); or_a(v); };
static void _0xddbc(void) /* CP A,IXH      */ { cp_a(IXH); };
static void _0xddbd(void) /* CP A,IXL      */ { cp_a(IXL); };
static void _0xddbe(void) /* CP A,(IX+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IX + (int8_t) o); uint8_t v = contend_memory_read(MP); cp_a(v); };
static void _0xdde1(void) /* POP IX        */ { IX = popw(); };
static void _0xdde3(void) /* EX (SP),IX    */ { uint8_t tl, th; tl = contend_memory_read(SP); th = contend_memory_read(SP + 1); contend_read_no_mreq(SP + 1, 1); contend_memory_write(SP + 1, IXH); contend_memory_write(SP, IXL); contend_write_no_mreq(SP, 2); IXL = MPL = tl; IXH = MPH = th; };
static void _0xdde5(void) /* PUSH IX       */ { contend_read_no_mreq(IR, 1); pushw(IX); };
static void _0xdde9(void) /* JP IX         */ { PC = IX; };
static void _0xddf9(void) /* LD SP,IX      */ { contend_read_no_mreq(IR, 2); SP = IX; };

static void _0xfd09(void) /* ADD IY,BC     */ { contend_read_no_mreq(IR, 7); IY = add16(IY, BC); };
static void _0xfd19(void) /* ADD IY,DE     */ { contend_read_no_mreq(IR, 7); IY = add16(IY, DE); };
static void _0xfd21(void) /* LD IY,nnnn    */ { IYL = contend_memory_read(PC++); IYH = contend_memory_read(PC++); };
static void _0xfd22(void) /* LD (nnnn),IY  */ { ldw_nn_rr(IY); };
static void _0xfd23(void) /* INC IY        */ { contend_read_no_mreq(IR, 2); ++IY; };
static void _0xfd24(void) /* INC IYH       */ { IYH = inc8(IYH); };
static void _0xfd25(void) /* DEC IYH       */ { IYH = dec8(IYH); };
static void _0xfd26(void) /* LD IYH,nn     */ { IYH = contend_memory_read(PC++); };
static void _0xfd29(void) /* ADD IY,IY     */ { contend_read_no_mreq(IR, 7); IY = add16(IY, IY); };
static void _0xfd2a(void) /* LD IY,(nnnn)  */ { IY = ldw_rr_nn(); };
static void _0xfd2b(void) /* DEC IY        */ { contend_read_no_mreq(IR, 2); --IY;  };
static void _0xfd2c(void) /* INC IYL       */ { IYL = inc8(IYL); };
static void _0xfd2d(void) /* DEC IYL       */ { IYL = dec8(IYL); };
static void _0xfd2e(void) /* LD IYL,nn     */ { IYL = contend_memory_read(PC++); };
static void _0xfd34(void) /* INC (IY+dd)   */ { uint8_t o = contend_memory_read(PC), t; contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = inc8(t); contend_memory_write(MP, t); };
static void _0xfd35(void) /* DEC (IY+dd)   */ { uint8_t o = contend_memory_read(PC), t; contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = dec8(t); contend_memory_write(MP, t); };
static void _0xfd36(void) /* LD (IY+dd),nn */ { uint8_t o = contend_memory_read(PC++), t = contend_memory_read(PC); contend_read_no_mreq(PC, 2); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, t); };
static void _0xfd39(void) /* ADD IY,SP     */ { contend_read_no_mreq(IR, 7); IY = add16(IY, SP); };
static void _0xfd44(void) /* LD B,IYH      */ { B = IYH; };
static void _0xfd45(void) /* LD B,IYL      */ { B = IYL; };
static void _0xfd46(void) /* LD B,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); B = contend_memory_read(MP); };
static void _0xfd4c(void) /* LD C,IYH      */ { C = IYH; };
static void _0xfd4d(void) /* LD C,IYL      */ { C = IYL; };
static void _0xfd4e(void) /* LD C,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); C = contend_memory_read(MP); };
static void _0xfd54(void) /* LD D,IYH      */ { D = IYH; };
static void _0xfd55(void) /* LD D,IYL      */ { D = IYL; };
static void _0xfd56(void) /* LD D,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); D = contend_memory_read(MP); };
static void _0xfd5c(void) /* LD E,IYH      */ { E = IYH; };
static void _0xfd5d(void) /* LD E,IYL      */ { E = IYL; };
static void _0xfd5e(void) /* LD E,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); E = contend_memory_read(MP); };
static void _0xfd60(void) /* LD IYH,B      */ { IYH = B; };
static void _0xfd61(void) /* LD IYH,C      */ { IYH = C; };
static void _0xfd62(void) /* LD IYH,D      */ { IYH = D; };
static void _0xfd63(void) /* LD IYH,E      */ { IYH = E; };
static void _0xfd65(void) /* LD IYH,IYL    */ { IYH = IYL; };
static void _0xfd66(void) /* LD H,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); H = contend_memory_read(MP); };
static void _0xfd67(void) /* LD IYH,A      */ { IYH = A; };
static void _0xfd68(void) /* LD IYL,B      */ { IYL = B; };
static void _0xfd69(void) /* LD IYL,C      */ { IYL = C; };
static void _0xfd6a(void) /* LD IYL,D      */ { IYL = D; };
static void _0xfd6b(void) /* LD IYL,E      */ { IYL = E; };
static void _0xfd6c(void) /* LD IYL,IYH    */ { IYL = IYH; };
static void _0xfd6e(void) /* LD L,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); L = contend_memory_read(MP); };
static void _0xfd6f(void) /* LD IYL,A      */ { IYL = A; };
static void _0xfd70(void) /* LD (IY+dd),B  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, B); };
static void _0xfd71(void) /* LD (IY+dd),C  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, C); };
static void _0xfd72(void) /* LD (IY+dd),D  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, D); };
static void _0xfd73(void) /* LD (IY+dd),E  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, E); };
static void _0xfd74(void) /* LD (IY+dd),H  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, H); };
static void _0xfd75(void) /* LD (IY+dd),L  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, L); };
static void _0xfd77(void) /* LD (IY+dd),A  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); contend_memory_write(MP, A); };
static void _0xfd7c(void) /* LD A,IYH      */ { A = IYH; };
static void _0xfd7d(void) /* LD A,IYL      */ { A = IYL; };
static void _0xfd7e(void) /* LD A,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); A = contend_memory_read(MP); };
static void _0xfd84(void) /* ADD A,IYH     */ { add_a(IYH); };
static void _0xfd85(void) /* ADD A,IYL     */ { add_a(IYL); };
static void _0xfd86(void) /* ADD A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); add_a(v); };
static void _0xfd8c(void) /* ADC A,IYH     */ { adc_a(IYH); };
static void _0xfd8d(void) /* ADC A,IYL     */ { adc_a(IYL); };
static void _0xfd8e(void) /* ADC A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); adc_a(v); };
static void _0xfd94(void) /* SUB A,IYH     */ { sub_a(IYH); };
static void _0xfd95(void) /* SUB A,IYL     */ { sub_a(IYL); };
static void _0xfd96(void) /* SUB A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); sub_a(v); };
static void _0xfd9c(void) /* SBC A,IYH     */ { sbc_a(IYH); };
static void _0xfd9d(void) /* SBC A,IYL     */ { sbc_a(IYL); };
static void _0xfd9e(void) /* SBC A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); sbc_a(v); };
static void _0xfda4(void) /* AND A,IYH     */ { and_a(IYH); };
static void _0xfda5(void) /* AND A,IYL     */ { and_a(IYL); };
static void _0xfda6(void) /* AND A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); and_a(v); };
static void _0xfdac(void) /* XOR A,IYH     */ { xor_a(IYH); };
static void _0xfdad(void) /* XOR A,IYL     */ { xor_a(IYL); };
static void _0xfdae(void) /* XOR A,(IY+dd) */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); xor_a(v); };
static void _0xfdb4(void) /* OR A,IYH      */ { or_a(IYH); };
static void _0xfdb5(void) /* OR A,IYL      */ { or_a(IYL); };
static void _0xfdb6(void) /* OR A,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); or_a(v); };
static void _0xfdbc(void) /* CP A,IYH      */ { cp_a(IYH); };
static void _0xfdbd(void) /* CP A,IYL      */ { cp_a(IYL); };
static void _0xfdbe(void) /* CP A,(IY+dd)  */ { uint8_t o = contend_memory_read(PC); contend_read_no_mreq(PC, 5); ++PC; MP = (uint16_t)(IY + (int8_t) o); uint8_t v = contend_memory_read(MP); cp_a(v); };
static void _0xfde1(void) /* POP IY        */ { IY = popw(); };
static void _0xfde3(void) /* EX (SP),IY    */ { uint8_t tl, th; tl = contend_memory_read(SP); th = contend_memory_read(SP + 1); contend_read_no_mreq(SP + 1, 1); contend_memory_write(SP + 1, IYH); contend_memory_write(SP, IYL); contend_write_no_mreq(SP, 2); IYL = MPL = tl; IYH = MPH = th; };
static void _0xfde5(void) /* PUSH IY       */ { contend_read_no_mreq(IR, 1); pushw(IY); };
static void _0xfde9(void) /* JP IY         */ { PC = IY; };
static void _0xfdf9(void) /* LD SP,IY      */ { contend_read_no_mreq(IR, 2); SP = IY; };

static void _0xxxcb00(void) /* LD B,RLC (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = rlc(B); contend_memory_write(MP, B); };
static void _0xxxcb01(void) /* LD C,RLC (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = rlc(C); contend_memory_write(MP, C); };
static void _0xxxcb02(void) /* LD D,RLC (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = rlc(D); contend_memory_write(MP, D); };
static void _0xxxcb03(void) /* LD E,RLC (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = rlc(E); contend_memory_write(MP, E); };
static void _0xxxcb04(void) /* LD H,RLC (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = rlc(H); contend_memory_write(MP, H); };
static void _0xxxcb05(void) /* LD L,RLC (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = rlc(L); contend_memory_write(MP, L); };
static void _0xxxcb06(void) /* RLC (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = rlc(t); contend_memory_write(MP, t); };
static void _0xxxcb07(void) /* LD A,RLC (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = rlc(A); contend_memory_write(MP, A); };
static void _0xxxcb08(void) /* LD B,RRC (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = rrc(B); contend_memory_write(MP, B); };
static void _0xxxcb09(void) /* LD C,RRC (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = rrc(C); contend_memory_write(MP, C); };
static void _0xxxcb0a(void) /* LD D,RRC (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = rrc(D); contend_memory_write(MP, D); };
static void _0xxxcb0b(void) /* LD E,RRC (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = rrc(E); contend_memory_write(MP, E); };
static void _0xxxcb0c(void) /* LD H,RRC (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = rrc(H); contend_memory_write(MP, H); };
static void _0xxxcb0d(void) /* LD L,RRC (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = rrc(L); contend_memory_write(MP, L); };
static void _0xxxcb0e(void) /* RRC (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = rrc(t); contend_memory_write(MP, t); };
static void _0xxxcb0f(void) /* LD A,RRC (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = rrc(A); contend_memory_write(MP, A); };
static void _0xxxcb10(void) /* LD B,RL (REG+dd)    */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = rl(B); contend_memory_write(MP, B); };
static void _0xxxcb11(void) /* LD C,RL (REG+dd)    */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = rl(C); contend_memory_write(MP, C); };
static void _0xxxcb12(void) /* LD D,RL (REG+dd)    */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = rl(D); contend_memory_write(MP, D); };
static void _0xxxcb13(void) /* LD E,RL (REG+dd)    */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = rl(E); contend_memory_write(MP, E); };
static void _0xxxcb14(void) /* LD H,RL (REG+dd)    */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = rl(H); contend_memory_write(MP, H); };
static void _0xxxcb15(void) /* LD L,RL (REG+dd)    */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = rl(L); contend_memory_write(MP, L); };
static void _0xxxcb16(void) /* RL (REG+dd)         */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = rl(t); contend_memory_write(MP, t); };
static void _0xxxcb17(void) /* LD A,RL (REG+dd)    */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = rl(A); contend_memory_write(MP, A); };
static void _0xxxcb18(void) /* LD B,RR (REG+dd)    */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = rr(B); contend_memory_write(MP, B); };
static void _0xxxcb19(void) /* LD C,RR (REG+dd)    */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = rr(C); contend_memory_write(MP, C); };
static void _0xxxcb1a(void) /* LD D,RR (REG+dd)    */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = rr(D); contend_memory_write(MP, D); };
static void _0xxxcb1b(void) /* LD E,RR (REG+dd)    */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = rr(E); contend_memory_write(MP, E); };
static void _0xxxcb1c(void) /* LD H,RR (REG+dd)    */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = rr(H); contend_memory_write(MP, H); };
static void _0xxxcb1d(void) /* LD L,RR (REG+dd)    */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = rr(L); contend_memory_write(MP, L); };
static void _0xxxcb1e(void) /* RR (REG+dd)         */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = rr(t); contend_memory_write(MP, t); };
static void _0xxxcb1f(void) /* LD A,RR (REG+dd)    */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = rr(A); contend_memory_write(MP, A); };
static void _0xxxcb20(void) /* LD B,SLA (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = sla(B); contend_memory_write(MP, B); };
static void _0xxxcb21(void) /* LD C,SLA (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = sla(C); contend_memory_write(MP, C); };
static void _0xxxcb22(void) /* LD D,SLA (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = sla(D); contend_memory_write(MP, D); };
static void _0xxxcb23(void) /* LD E,SLA (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = sla(E); contend_memory_write(MP, E); };
static void _0xxxcb24(void) /* LD H,SLA (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = sla(H); contend_memory_write(MP, H); };
static void _0xxxcb25(void) /* LD L,SLA (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = sla(L); contend_memory_write(MP, L); };
static void _0xxxcb26(void) /* SLA (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = sla(t); contend_memory_write(MP, t); };
static void _0xxxcb27(void) /* LD A,SLA (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = sla(A); contend_memory_write(MP, A); };
static void _0xxxcb28(void) /* LD B,SRA (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = sra(B); contend_memory_write(MP, B); };
static void _0xxxcb29(void) /* LD C,SRA (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = sra(C); contend_memory_write(MP, C); };
static void _0xxxcb2a(void) /* LD D,SRA (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = sra(D); contend_memory_write(MP, D); };
static void _0xxxcb2b(void) /* LD E,SRA (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = sra(E); contend_memory_write(MP, E); };
static void _0xxxcb2c(void) /* LD H,SRA (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = sra(H); contend_memory_write(MP, H); };
static void _0xxxcb2d(void) /* LD L,SRA (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = sra(L); contend_memory_write(MP, L); };
static void _0xxxcb2e(void) /* SRA (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = sra(t); contend_memory_write(MP, t); };
static void _0xxxcb2f(void) /* LD A,SRA (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = sra(A); contend_memory_write(MP, A); };
static void _0xxxcb30(void) /* LD B,SLL (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = sll(B); contend_memory_write(MP, B); };
static void _0xxxcb31(void) /* LD C,SLL (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = sll(C); contend_memory_write(MP, C); };
static void _0xxxcb32(void) /* LD D,SLL (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = sll(D); contend_memory_write(MP, D); };
static void _0xxxcb33(void) /* LD E,SLL (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = sll(E); contend_memory_write(MP, E); };
static void _0xxxcb34(void) /* LD H,SLL (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = sll(H); contend_memory_write(MP, H); };
static void _0xxxcb35(void) /* LD L,SLL (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = sll(L); contend_memory_write(MP, L); };
static void _0xxxcb36(void) /* SLL (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = sll(t); contend_memory_write(MP, t); };
static void _0xxxcb37(void) /* LD A,SLL (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = sll(A); contend_memory_write(MP, A); };
static void _0xxxcb38(void) /* LD B,SRL (REG+dd)   */ { B = contend_memory_read(MP); contend_read_no_mreq(MP, 1); B = srl(B); contend_memory_write(MP, B); };
static void _0xxxcb39(void) /* LD C,SRL (REG+dd)   */ { C = contend_memory_read(MP); contend_read_no_mreq(MP, 1); C = srl(C); contend_memory_write(MP, C); };
static void _0xxxcb3a(void) /* LD D,SRL (REG+dd)   */ { D = contend_memory_read(MP); contend_read_no_mreq(MP, 1); D = srl(D); contend_memory_write(MP, D); };
static void _0xxxcb3b(void) /* LD E,SRL (REG+dd)   */ { E = contend_memory_read(MP); contend_read_no_mreq(MP, 1); E = srl(E); contend_memory_write(MP, E); };
static void _0xxxcb3c(void) /* LD H,SRL (REG+dd)   */ { H = contend_memory_read(MP); contend_read_no_mreq(MP, 1); H = srl(H); contend_memory_write(MP, H); };
static void _0xxxcb3d(void) /* LD L,SRL (REG+dd)   */ { L = contend_memory_read(MP); contend_read_no_mreq(MP, 1); L = srl(L); contend_memory_write(MP, L); };
static void _0xxxcb3e(void) /* SRL (REG+dd)        */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); t = srl(t); contend_memory_write(MP, t); };
static void _0xxxcb3f(void) /* LD A,SRL (REG+dd)   */ { A = contend_memory_read(MP); contend_read_no_mreq(MP, 1); A = srl(A); contend_memory_write(MP, A); };
static void _0xxxcb47(void) /* BIT 0,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(0, t); };
static void _0xxxcb4f(void) /* BIT 1,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(1, t); };
static void _0xxxcb57(void) /* BIT 2,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(2, t); };
static void _0xxxcb5f(void) /* BIT 3,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(3, t); };
static void _0xxxcb67(void) /* BIT 4,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(4, t); };
static void _0xxxcb6f(void) /* BIT 5,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(5, t); };
static void _0xxxcb77(void) /* BIT 6,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(6, t); };
static void _0xxxcb7f(void) /* BIT 7,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); bit_mp(7, t); };
static void _0xxxcb80(void) /* LD B,RES 0,(REG+dd) */ { B = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcb81(void) /* LD C,RES 0,(REG+dd) */ { C = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcb82(void) /* LD D,RES 0,(REG+dd) */ { D = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcb83(void) /* LD E,RES 0,(REG+dd) */ { E = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcb84(void) /* LD H,RES 0,(REG+dd) */ { H = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcb85(void) /* LD L,RES 0,(REG+dd) */ { L = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcb86(void) /* RES 0,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xfe); };
static void _0xxxcb87(void) /* LD A,RES 0,(REG+dd) */ { A = contend_memory_read(MP) & 0xfe; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcb88(void) /* LD B,RES 1,(REG+dd) */ { B = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcb89(void) /* LD C,RES 1,(REG+dd) */ { C = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcb8a(void) /* LD D,RES 1,(REG+dd) */ { D = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcb8b(void) /* LD E,RES 1,(REG+dd) */ { E = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcb8c(void) /* LD H,RES 1,(REG+dd) */ { H = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcb8d(void) /* LD L,RES 1,(REG+dd) */ { L = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcb8e(void) /* RES 1,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xfd); };
static void _0xxxcb8f(void) /* LD A,RES 1,(REG+dd) */ { A = contend_memory_read(MP) & 0xfd; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcb90(void) /* LD B,RES 2,(REG+dd) */ { B = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcb91(void) /* LD C,RES 2,(REG+dd) */ { C = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcb92(void) /* LD D,RES 2,(REG+dd) */ { D = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcb93(void) /* LD E,RES 2,(REG+dd) */ { E = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcb94(void) /* LD H,RES 2,(REG+dd) */ { H = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcb95(void) /* LD L,RES 2,(REG+dd) */ { L = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcb96(void) /* RES 2,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xfb); };
static void _0xxxcb97(void) /* LD A,RES 2,(REG+dd) */ { A = contend_memory_read(MP) & 0xfb; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcb98(void) /* LD B,RES 3,(REG+dd) */ { B = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcb99(void) /* LD C,RES 3,(REG+dd) */ { C = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcb9a(void) /* LD D,RES 3,(REG+dd) */ { D = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcb9b(void) /* LD E,RES 3,(REG+dd) */ { E = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcb9c(void) /* LD H,RES 3,(REG+dd) */ { H = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcb9d(void) /* LD L,RES 3,(REG+dd) */ { L = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcb9e(void) /* RES 3,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xf7); };
static void _0xxxcb9f(void) /* LD A,RES 3,(REG+dd) */ { A = contend_memory_read(MP) & 0xf7; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcba0(void) /* LD B,RES 4,(REG+dd) */ { B = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcba1(void) /* LD C,RES 4,(REG+dd) */ { C = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcba2(void) /* LD D,RES 4,(REG+dd) */ { D = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcba3(void) /* LD E,RES 4,(REG+dd) */ { E = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcba4(void) /* LD H,RES 4,(REG+dd) */ { H = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcba5(void) /* LD L,RES 4,(REG+dd) */ { L = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcba6(void) /* RES 4,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xef); };
static void _0xxxcba7(void) /* LD A,RES 4,(REG+dd) */ { A = contend_memory_read(MP) & 0xef; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcba8(void) /* LD B,RES 5,(REG+dd) */ { B = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcba9(void) /* LD C,RES 5,(REG+dd) */ { C = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbaa(void) /* LD D,RES 5,(REG+dd) */ { D = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbab(void) /* LD E,RES 5,(REG+dd) */ { E = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbac(void) /* LD H,RES 5,(REG+dd) */ { H = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbad(void) /* LD L,RES 5,(REG+dd) */ { L = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbae(void) /* RES 5,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xdf); };
static void _0xxxcbaf(void) /* LD A,RES 5,(REG+dd) */ { A = contend_memory_read(MP) & 0xdf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbb0(void) /* LD B,RES 6,(REG+dd) */ { B = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbb1(void) /* LD C,RES 6,(REG+dd) */ { C = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbb2(void) /* LD D,RES 6,(REG+dd) */ { D = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbb3(void) /* LD E,RES 6,(REG+dd) */ { E = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbb4(void) /* LD H,RES 6,(REG+dd) */ { H = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbb5(void) /* LD L,RES 6,(REG+dd) */ { L = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbb6(void) /* RES 6,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0xbf); };
static void _0xxxcbb7(void) /* LD A,RES 6,(REG+dd) */ { A = contend_memory_read(MP) & 0xbf; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbb8(void) /* LD B,RES 7,(REG+dd) */ { B = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbb9(void) /* LD C,RES 7,(REG+dd) */ { C = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbba(void) /* LD D,RES 7,(REG+dd) */ { D = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbbb(void) /* LD E,RES 7,(REG+dd) */ { E = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbbc(void) /* LD H,RES 7,(REG+dd) */ { H = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbbd(void) /* LD L,RES 7,(REG+dd) */ { L = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbbe(void) /* RES 7,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t & 0x7f); };
static void _0xxxcbbf(void) /* LD A,RES 7,(REG+dd) */ { A = contend_memory_read(MP) & 0x7f; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbc0(void) /* LD B,SET 0,(REG+dd) */ { B = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbc1(void) /* LD C,SET 0,(REG+dd) */ { C = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbc2(void) /* LD D,SET 0,(REG+dd) */ { D = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbc3(void) /* LD E,SET 0,(REG+dd) */ { E = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbc4(void) /* LD H,SET 0,(REG+dd) */ { H = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbc5(void) /* LD L,SET 0,(REG+dd) */ { L = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbc6(void) /* SET 0,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x01); };
static void _0xxxcbc7(void) /* LD A,SET 0,(REG+dd) */ { A = contend_memory_read(MP) | 0x01; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbc8(void) /* LD B,SET 1,(REG+dd) */ { B = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbc9(void) /* LD C,SET 1,(REG+dd) */ { C = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbca(void) /* LD D,SET 1,(REG+dd) */ { D = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbcb(void) /* LD E,SET 1,(REG+dd) */ { E = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbcc(void) /* LD H,SET 1,(REG+dd) */ { H = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbcd(void) /* LD L,SET 1,(REG+dd) */ { L = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbce(void) /* SET 1,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x02); };
static void _0xxxcbcf(void) /* LD A,SET 1,(REG+dd) */ { A = contend_memory_read(MP) | 0x02; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbd0(void) /* LD B,SET 2,(REG+dd) */ { B = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbd1(void) /* LD C,SET 2,(REG+dd) */ { C = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbd2(void) /* LD D,SET 2,(REG+dd) */ { D = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbd3(void) /* LD E,SET 2,(REG+dd) */ { E = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbd4(void) /* LD H,SET 2,(REG+dd) */ { H = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbd5(void) /* LD L,SET 2,(REG+dd) */ { L = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbd6(void) /* SET 2,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x04); };
static void _0xxxcbd7(void) /* LD A,SET 2,(REG+dd) */ { A = contend_memory_read(MP) | 0x04; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbd8(void) /* LD B,SET 3,(REG+dd) */ { B = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbd9(void) /* LD C,SET 3,(REG+dd) */ { C = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbda(void) /* LD D,SET 3,(REG+dd) */ { D = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbdb(void) /* LD E,SET 3,(REG+dd) */ { E = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbdc(void) /* LD H,SET 3,(REG+dd) */ { H = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbdd(void) /* LD L,SET 3,(REG+dd) */ { L = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbde(void) /* SET 3,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x08); };
static void _0xxxcbdf(void) /* LD A,SET 3,(REG+dd) */ { A = contend_memory_read(MP) | 0x08; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbe0(void) /* LD B,SET 4,(REG+dd) */ { B = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbe1(void) /* LD C,SET 4,(REG+dd) */ { C = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbe2(void) /* LD D,SET 4,(REG+dd) */ { D = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbe3(void) /* LD E,SET 4,(REG+dd) */ { E = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbe4(void) /* LD H,SET 4,(REG+dd) */ { H = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbe5(void) /* LD L,SET 4,(REG+dd) */ { L = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbe6(void) /* SET 4,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x10); };
static void _0xxxcbe7(void) /* LD A,SET 4,(REG+dd) */ { A = contend_memory_read(MP) | 0x10; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbe8(void) /* LD B,SET 5,(REG+dd) */ { B = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbe9(void) /* LD C,SET 5,(REG+dd) */ { C = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbea(void) /* LD D,SET 5,(REG+dd) */ { D = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbeb(void) /* LD E,SET 5,(REG+dd) */ { E = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbec(void) /* LD H,SET 5,(REG+dd) */ { H = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbed(void) /* LD L,SET 5,(REG+dd) */ { L = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbee(void) /* SET 5,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x20); };
static void _0xxxcbef(void) /* LD A,SET 5,(REG+dd) */ { A = contend_memory_read(MP) | 0x20; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbf0(void) /* LD B,SET 6,(REG+dd) */ { B = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbf1(void) /* LD C,SET 6,(REG+dd) */ { C = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbf2(void) /* LD D,SET 6,(REG+dd) */ { D = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbf3(void) /* LD E,SET 6,(REG+dd) */ { E = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbf4(void) /* LD H,SET 6,(REG+dd) */ { H = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbf5(void) /* LD L,SET 6,(REG+dd) */ { L = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbf6(void) /* SET 6,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x40); };
static void _0xxxcbf7(void) /* LD A,SET 6,(REG+dd) */ { A = contend_memory_read(MP) | 0x40; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };
static void _0xxxcbf8(void) /* LD B,SET 7,(REG+dd) */ { B = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, B); };
static void _0xxxcbf9(void) /* LD C,SET 7,(REG+dd) */ { C = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, C); };
static void _0xxxcbfa(void) /* LD D,SET 7,(REG+dd) */ { D = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, D); };
static void _0xxxcbfb(void) /* LD E,SET 7,(REG+dd) */ { E = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, E); };
static void _0xxxcbfc(void) /* LD H,SET 7,(REG+dd) */ { H = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, H); };
static void _0xxxcbfd(void) /* LD L,SET 7,(REG+dd) */ { L = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, L); };
static void _0xxxcbfe(void) /* SET 7,(REG+dd)      */ { uint8_t t = contend_memory_read(MP); contend_read_no_mreq(MP, 1); contend_memory_write(MP, t | 0x80); };
static void _0xxxcbff(void) /* LD A,SET 7,(REG+dd) */ { A = contend_memory_read(MP) | 0x80; contend_read_no_mreq(MP, 1); contend_memory_write(MP, A); };

static void _0xed40(void) /* IN B,(C)      */ { B = z80_in(BC); };
static void _0xed41(void) /* OUT (C),B     */ { IO_write(BC, B); MP = BC + 1; };
static void _0xed42(void) /* SBC HL,BC     */ { contend_read_no_mreq(IR, 7); sbc_hl(BC); };
static void _0xed43(void) /* LD (nnnn),BC  */ { ldw_nn_rr(BC); };
static void _0xed7c(void) /* NEG           */ { uint8_t v = A; A = 0; sub_a(v); };
static void _0xed7d(void) /* RETN          */ { IFF1=IFF2; ret(); };
static void _0xed6e(void) /* IM 0          */ { IM = 0; };
static void _0xed47(void) /* LD I,A        */ { contend_read_no_mreq(IR, 1); I = A; };
static void _0xed48(void) /* IN C,(C)      */ { C = z80_in(BC); };
static void _0xed49(void) /* OUT (C),C     */ { IO_write(BC, C); MP = BC + 1; };
static void _0xed4a(void) /* ADC HL,BC     */ { contend_read_no_mreq(IR, 7); adc_hl(BC); };
static void _0xed4b(void) /* LD BC,(nnnn)  */ { BC = ldw_rr_nn(); };
static void _0xed4f(void) /* LD R,A        */ { contend_read_no_mreq(IR, 1); R = R7 = A; };
static void _0xed50(void) /* IN D,(C)      */ { D = z80_in(BC); };
static void _0xed51(void) /* OUT (C),D     */ { IO_write(BC, D); MP = BC + 1; };
static void _0xed52(void) /* SBC HL,DE     */ { contend_read_no_mreq(IR, 7); sbc_hl(DE); };
static void _0xed53(void) /* LD (nnnn),DE  */ { ldw_nn_rr(DE); };
static void _0xed76(void) /* IM 1          */ { IM = 1; };
static void _0xed57(void) /* LD A,I        */ { contend_read_no_mreq(IR, 1); A = I; F = (F & FLAG_C) | sz53[A] | (IFF2 ? FLAG_V : 0); Q = F; iff2_read = true; };
static void _0xed58(void) /* IN E,(C)      */ { E = z80_in(BC); };
static void _0xed59(void) /* OUT (C),E     */ { IO_write(BC, E); MP = BC + 1; };
static void _0xed5a(void) /* ADC HL,DE     */ { contend_read_no_mreq(IR, 7); adc_hl(DE); };
static void _0xed5b(void) /* LD DE,(nnnn)  */ { DE = ldw_rr_nn(); };
static void _0xed7e(void) /* IM 2          */ { IM = 2; };
static void _0xed5f(void) /* LD A,R        */ { contend_read_no_mreq(IR, 1); A = (R & 0x7f) | (R7 & 0x80); F = (F & FLAG_C) | sz53[A] | (IFF2 ? FLAG_V : 0); Q = F; iff2_read = true; };
static void _0xed60(void) /* IN H,(C)      */ { H = z80_in(BC); };
static void _0xed61(void) /* OUT (C),H     */ { IO_write(BC, H); MP = BC + 1; };
static void _0xed62(void) /* SBC HL,HL     */ { contend_read_no_mreq(IR, 7); sbc_hl(HL); };
static void _0xed63(void) /* LD (nnnn),HL  */ { ldw_nn_rr(HL); };
static void _0xed67(void) /* RRD           */ { uint8_t v = contend_memory_read(HL); contend_read_no_mreq(HL, 4); contend_memory_write(HL, (uint8_t)((A << 4) | (v >> 4))); A = (A & 0xf0) | (v & 0x0f); F = (F & FLAG_C) | sz53p[A]; Q = F; MP = HL + 1; };
static void _0xed68(void) /* IN L,(C)      */ { L = z80_in(BC); };
static void _0xed69(void) /* OUT (C),L     */ { IO_write(BC, L); MP = BC + 1; };
static void _0xed6a(void) /* ADC HL,HL     */ { contend_read_no_mreq(IR, 7); adc_hl(HL); };
static void _0xed6b(void) /* LD HL,(nnnn)  */ { HL = ldw_rr_nn(); };
static void _0xed6f(void) /* RLD           */ { uint8_t v = contend_memory_read(HL); contend_read_no_mreq(HL, 4); contend_memory_write(HL, (uint8_t)((v << 4) | (A & 0x0f))); A = (A & 0xf0) | (v >> 4 ); F = (F & FLAG_C) | sz53p[A]; Q = F; MP = HL + 1; };
static void _0xed70(void) /* IN F,(C)      */ { uint8_t t; MP = BC + 1; t = IO_read(BC); F = (F & FLAG_C) | sz53p[t]; Q = F; }; // Only the flags change, the value is discarded
static void _0xed71(void) /* OUT (C),0     */ { IO_write(BC, IS_CMOS ? 0xff : 0); MP = BC + 1; };
static void _0xed72(void) /* SBC HL,SP     */ { contend_read_no_mreq(IR, 7); sbc_hl(SP); };
static void _0xed73(void) /* LD (nnnn),SP  */ { ldw_nn_rr(SP); };
static void _0xed78(void) /* IN A,(C)      */ { A = z80_in(BC); };
static void _0xed79(void) /* OUT (C),A     */ { IO_write(BC, A); MP = BC + 1; };
static void _0xed7a(void) /* ADC HL,SP     */ { contend_read_no_mreq(IR, 7); adc_hl(SP); };
static void _0xed7b(void) /* LD SP,(nnnn)  */ { SP = ldw_rr_nn(); };
static void _0xeda0(void) /* LDI           */ { uint8_t v = contend_memory_read(HL); BC--; contend_memory_write(DE, v); contend_write_no_mreq(DE, 2); ++DE; ++HL; v += A; F = (F & (FLAG_C | FLAG_Z | FLAG_S)) | (BC ? FLAG_V : 0) | (v & FLAG_3) | ((v & 0x02) ? FLAG_5 : 0); Q = F; };;
static void _0xeda1(void) /* CPI           */ { uint8_t v = contend_memory_read(HL), t = A - v, l = ((A & 0x08) >> 3) | ((v & 0x08) >> 2) | ((t & 0x08) >> 1); contend_read_no_mreq(HL, 5); ++HL; --BC; F = (F & FLAG_C) | (BC ? (FLAG_V | FLAG_N) : FLAG_N) | halfcarry_sub[l] | (t ? 0 : FLAG_Z) | (t & FLAG_S); if (F & FLAG_H) t--; F |= (t & FLAG_3) | ((t & 0x02) ? FLAG_5 : 0); Q = F; ++MP; };
static void _0xeda2(void) /* INI           */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = IO_read(BC); contend_memory_write(HL, t1); MP = BC + 1; --B; ++HL; t2 = (uint8_t)(t1 + C + 1); F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | ( parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; };
static void _0xeda3(void) /* OUTI          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = contend_memory_read(HL); --B; MP = BC + 1; IO_write(BC, t1); ++HL; t2 = t1 + L; F = ((t1 & 0x80) ? FLAG_N : 0) |((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; };
static void _0xeda8(void) /* LDD           */ { uint8_t t = contend_memory_read(HL); --BC; contend_memory_write(DE, t); contend_write_no_mreq(DE, 2); --DE; --HL; t += A; F = (F & (FLAG_C | FLAG_Z | FLAG_S)) | (BC ? FLAG_V : 0) | (t & FLAG_3) | ((t & 0x02) ? FLAG_5 : 0); Q = F; };
static void _0xeda9(void) /* CPD           */ { uint8_t v = contend_memory_read(HL), t = A - v, l = ((A & 0x08) >> 3) | ((v & 0x08) >> 2 ) | ((t & 0x08) >> 1); contend_read_no_mreq(HL, 5); --HL; --BC; F = (F & FLAG_C) | (BC ? (FLAG_V | FLAG_N) : FLAG_N) | halfcarry_sub[l] | (t ? 0 : FLAG_Z) | (t & FLAG_S); if (F & FLAG_H) --t; F |= (t & FLAG_3) | ((t & 0x02) ? FLAG_5 : 0); Q = F; --MP; };
static void _0xedaa(void) /* IND           */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = IO_read(BC); contend_memory_write(HL, t1); MP = BC - 1; --B; --HL; t2 = (uint8_t)(t1 + C - 1); F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; };
static void _0xedab(void) /* OUTD          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = contend_memory_read(HL); --B; MP = BC - 1; IO_write(BC, t1); --HL; t2 = t1 + L; F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; };
static void _0xedb0(void) /* LDIR          */ { uint8_t t = contend_memory_read(HL); contend_memory_write(DE, t); contend_write_no_mreq(DE, 2); --BC; t += A; F = (F & (FLAG_C | FLAG_Z | FLAG_S)) | (BC ? FLAG_V : 0) | (t & FLAG_3) | ((t & 0x02) ? FLAG_5 : 0); Q = F; if (BC) { contend_write_no_mreq(DE, 5); PC -= 2; MP = PC + 1; block_repeat_flags(); Q = F; } ++HL; ++DE; };
static void _0xedb1(void) /* CPIR          */ { uint8_t v = contend_memory_read(HL), t = A - v, l = ((A & 0x08) >> 3) | ((v & 0x08) >> 2) | ((t & 0x08) >> 1); contend_read_no_mreq(HL, 5); --BC; F = (F & FLAG_C) | (BC ? (FLAG_V | FLAG_N) : FLAG_N) | halfcarry_sub[l] | (t ? 0 : FLAG_Z) | (t & FLAG_S); if (F & FLAG_H) --t; F |= (t & FLAG_3) | ((t & 0x02) ? FLAG_5 : 0); Q = F; if ((F & (FLAG_V | FLAG_Z)) == FLAG_V) { contend_read_no_mreq(HL, 5); PC -= 2; MP = PC + 1; block_repeat_flags(); Q = F; } else { ++MP; } ++HL; };
static void _0xedb2(void) /* INIR          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 =IO_read(BC); contend_memory_write(HL, t1); MP = BC + 1; --B; t2 = (uint8_t)(t1 + C + 1); F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; if (B) { contend_write_no_mreq(HL, 5); PC -= 2; MP = PC + 1; block_io_repeat_flags(t1); Q = F; } ++HL; };
static void _0xedb3(void) /* OTIR          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = contend_memory_read(HL); --B; MP = BC + 1; IO_write(BC, t1); ++HL; t2 = t1 + L; F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; if (B) { contend_read_no_mreq(BC, 5); PC -= 2; MP = PC + 1; block_io_repeat_flags(t1); Q = F; } };
static void _0xedb8(void) /* LDDR          */ { uint8_t b = contend_memory_read(HL); contend_memory_write(DE, b); contend_write_no_mreq(DE, 2); --BC; b += A; F = (F & (FLAG_C | FLAG_Z | FLAG_S)) | (BC ? FLAG_V : 0) | (b & FLAG_3) | ((b & 0x02) ? FLAG_5 : 0); Q = F; if (BC) { contend_write_no_mreq(DE, 5); PC -= 2; MP = PC + 1; block_repeat_flags(); Q = F; } --HL; --DE; };
static void _0xedb9(void) /* CPDR          */ { uint8_t v = contend_memory_read(HL), b = A - v, l = ((A & 0x08) >> 3) | ((v & 0x08) >> 2) | ((b & 0x08) >> 1); contend_read_no_mreq(HL, 5); --BC; F = (F & FLAG_C) | (BC ? (FLAG_V | FLAG_N) : FLAG_N) | halfcarry_sub[l] | (b ? 0 : FLAG_Z) | (b & FLAG_S); if (F & FLAG_H) --b; F |= (b & FLAG_3) | ((b & 0x02) ? FLAG_5 : 0); Q = F; if ((F & (FLAG_V | FLAG_Z)) == FLAG_V) { contend_read_no_mreq(HL, 5); PC -= 2; MP = PC + 1; block_repeat_flags(); Q = F; } else { --MP; } --HL; };
static void _0xedba(void) /* INDR          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = IO_read(BC); contend_memory_write(HL, t1); MP = BC - 1; --B; t2 = (uint8_t)(t1 + C - 1); F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; if (B) { contend_write_no_mreq(HL, 5); PC -= 2; MP = PC + 1; block_io_repeat_flags(t1); Q = F; } --HL; };
static void _0xedbb(void) /* OTDR          */ { uint8_t t1, t2; contend_read_no_mreq(IR, 1); t1 = contend_memory_read(HL); --B; MP = BC - 1; IO_write(BC, t1); --HL; t2 = t1 + L; F = ((t1 & 0x80) ? FLAG_N : 0) | ((t2 < t1) ? FLAG_H | FLAG_C : 0) | (parity[(t2 & 0x07) ^ B] ? FLAG_P : 0) | sz53[B]; Q = F; if (B) { contend_read_no_mreq(BC, 5); PC -= 2; MP = PC + 1; block_io_repeat_flags(t1); Q = F; } };

static void(*const opcodes[0x100])(void) =
{
    _NOP_, _0x01, _0x02, _0x03, _0x04, _0x05, _0x06, _0x07, _0x08, _0x09, _0x0a, _0x0b, _0x0c, _0x0d, _0x0e, _0x0f,
    _0x10, _0x11, _0x12, _0x13, _0x14, _0x15, _0x16, _0x17, _0x18, _0x19, _0x1a, _0x1b, _0x1c, _0x1d, _0x1e, _0x1f,
    _0x20, _0x21, _0x22, _0x23, _0x24, _0x25, _0x26, _0x27, _0x28, _0x29, _0x2a, _0x2b, _0x2c, _0x2d, _0x2e, _0x2f,
    _0x30, _0x31, _0x32, _0x33, _0x34, _0x35, _0x36, _0x37, _0x38, _0x39, _0x3a, _0x3b, _0x3c, _0x3d, _0x3e, _0x3f,
    _NOP_, _0x41, _0x42, _0x43, _0x44, _0x45, _0x46, _0x47, _0x48, _NOP_, _0x4a, _0x4b, _0x4c, _0x4d, _0x4e, _0x4f,
    _0x50, _0x51, _NOP_, _0x53, _0x54, _0x55, _0x56, _0x57, _0x58, _0x59, _0x5a, _NOP_, _0x5c, _0x5d, _0x5e, _0x5f,
    _0x60, _0x61, _0x62, _0x63, _NOP_, _0x65, _0x66, _0x67, _0x68, _0x69, _0x6a, _0x6b, _0x6c, _NOP_, _0x6e, _0x6f,
    _0x70, _0x71, _0x72, _0x73, _0x74, _0x75, _0x76, _0x77, _0x78, _0x79, _0x7a, _0x7b, _0x7c, _0x7d, _0x7e, _NOP_,
    _0x80, _0x81, _0x82, _0x83, _0x84, _0x85, _0x86, _0x87, _0x88, _0x89, _0x8a, _0x8b, _0x8c, _0x8d, _0x8e, _0x8f,
    _0x90, _0x91, _0x92, _0x93, _0x94, _0x95, _0x96, _0x97, _0x98, _0x99, _0x9a, _0x9b, _0x9c, _0x9d, _0x9e, _0x9f,
    _0xa0, _0xa1, _0xa2, _0xa3, _0xa4, _0xa5, _0xa6, _0xa7, _0xa8, _0xa9, _0xaa, _0xab, _0xac, _0xad, _0xae, _0xaf,
    _0xb0, _0xb1, _0xb2, _0xb3, _0xb4, _0xb5, _0xb6, _0xb7, _0xb8, _0xb9, _0xba, _0xbb, _0xbc, _0xbd, _0xbe, _0xbf,
    _0xc0, _0xc1, _0xc2, _0xc3, _0xc4, _0xc5, _0xc6, _0xc7, _0xc8, _0xc9, _0xca, _0xcb, _0xcc, _0xcd, _0xce, _0xcf,
    _0xd0, _0xd1, _0xd2, _0xd3, _0xd4, _0xd5, _0xd6, _0xd7, _0xd8, _0xd9, _0xda, _0xdb, _0xdc, _0xdd, _0xde, _0xdf,
    _0xe0, _0xe1, _0xe2, _0xe3, _0xe4, _0xe5, _0xe6, _0xe7, _0xe8, _0xe9, _0xea, _0xeb, _0xec, _0xed, _0xee, _0xef,
    _0xf0, _0xf1, _0xf2, _0xf3, _0xf4, _0xf5, _0xf6, _0xf7, _0xf8, _0xf9, _0xfa, _0xfb, _0xfc, _0xfd, _0xfe, _0xff
};

static void(*const opcodes_CB[0x100])(void) =
{
    _0xcb00, _0xcb01, _0xcb02, _0xcb03, _0xcb04, _0xcb05, _0xcb06, _0xcb07, _0xcb08, _0xcb09, _0xcb0a, _0xcb0b, _0xcb0c, _0xcb0d, _0xcb0e, _0xcb0f,
    _0xcb10, _0xcb11, _0xcb12, _0xcb13, _0xcb14, _0xcb15, _0xcb16, _0xcb17, _0xcb18, _0xcb19, _0xcb1a, _0xcb1b, _0xcb1c, _0xcb1d, _0xcb1e, _0xcb1f,
    _0xcb20, _0xcb21, _0xcb22, _0xcb23, _0xcb24, _0xcb25, _0xcb26, _0xcb27, _0xcb28, _0xcb29, _0xcb2a, _0xcb2b, _0xcb2c, _0xcb2d, _0xcb2e, _0xcb2f,
    _0xcb30, _0xcb31, _0xcb32, _0xcb33, _0xcb34, _0xcb35, _0xcb36, _0xcb37, _0xcb38, _0xcb39, _0xcb3a, _0xcb3b, _0xcb3c, _0xcb3d, _0xcb3e, _0xcb3f,
    _0xcb40, _0xcb41, _0xcb42, _0xcb43, _0xcb44, _0xcb45, _0xcb46, _0xcb47, _0xcb48, _0xcb49, _0xcb4a, _0xcb4b, _0xcb4c, _0xcb4d, _0xcb4e, _0xcb4f,
    _0xcb50, _0xcb51, _0xcb52, _0xcb53, _0xcb54, _0xcb55, _0xcb56, _0xcb57, _0xcb58, _0xcb59, _0xcb5a, _0xcb5b, _0xcb5c, _0xcb5d, _0xcb5e, _0xcb5f,
    _0xcb60, _0xcb61, _0xcb62, _0xcb63, _0xcb64, _0xcb65, _0xcb66, _0xcb67, _0xcb68, _0xcb69, _0xcb6a, _0xcb6b, _0xcb6c, _0xcb6d, _0xcb6e, _0xcb6f,
    _0xcb70, _0xcb71, _0xcb72, _0xcb73, _0xcb74, _0xcb75, _0xcb76, _0xcb77, _0xcb78, _0xcb79, _0xcb7a, _0xcb7b, _0xcb7c, _0xcb7d, _0xcb7e, _0xcb7f,
    _0xcb80, _0xcb81, _0xcb82, _0xcb83, _0xcb84, _0xcb85, _0xcb86, _0xcb87, _0xcb88, _0xcb89, _0xcb8a, _0xcb8b, _0xcb8c, _0xcb8d, _0xcb8e, _0xcb8f,
    _0xcb90, _0xcb91, _0xcb92, _0xcb93, _0xcb94, _0xcb95, _0xcb96, _0xcb97, _0xcb98, _0xcb99, _0xcb9a, _0xcb9b, _0xcb9c, _0xcb9d, _0xcb9e, _0xcb9f,
    _0xcba0, _0xcba1, _0xcba2, _0xcba3, _0xcba4, _0xcba5, _0xcba6, _0xcba7, _0xcba8, _0xcba9, _0xcbaa, _0xcbab, _0xcbac, _0xcbad, _0xcbae, _0xcbaf,
    _0xcbb0, _0xcbb1, _0xcbb2, _0xcbb3, _0xcbb4, _0xcbb5, _0xcbb6, _0xcbb7, _0xcbb8, _0xcbb9, _0xcbba, _0xcbbb, _0xcbbc, _0xcbbd, _0xcbbe, _0xcbbf,
    _0xcbc0, _0xcbc1, _0xcbc2, _0xcbc3, _0xcbc4, _0xcbc5, _0xcbc6, _0xcbc7, _0xcbc8, _0xcbc9, _0xcbca, _0xcbcb, _0xcbcc, _0xcbcd, _0xcbce, _0xcbcf,
    _0xcbd0, _0xcbd1, _0xcbd2, _0xcbd3, _0xcbd4, _0xcbd5, _0xcbd6, _0xcbd7, _0xcbd8, _0xcbd9, _0xcbda, _0xcbdb, _0xcbdc, _0xcbdd, _0xcbde, _0xcbdf,
    _0xcbe0, _0xcbe1, _0xcbe2, _0xcbe3, _0xcbe4, _0xcbe5, _0xcbe6, _0xcbe7, _0xcbe8, _0xcbe9, _0xcbea, _0xcbeb, _0xcbec, _0xcbed, _0xcbee, _0xcbef,
    _0xcbf0, _0xcbf1, _0xcbf2, _0xcbf3, _0xcbf4, _0xcbf5, _0xcbf6, _0xcbf7, _0xcbf8, _0xcbf9, _0xcbfa, _0xcbfb, _0xcbfc, _0xcbfd, _0xcbfe, _0xcbff
};

static void(*const opcodes_DD[0x100])(void) =
{
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd09, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd19, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _0xdd21, _0xdd22, _0xdd23, _0xdd24, _0xdd25, _0xdd26, _RETRY_, _RETRY_, _0xdd29, _0xdd2a, _0xdd2b, _0xdd2c, _0xdd2d, _0xdd2e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd34, _0xdd35, _0xdd36, _RETRY_, _RETRY_, _0xdd39, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd44, _0xdd45, _0xdd46, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd4c, _0xdd4d, _0xdd4e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd54, _0xdd55, _0xdd56, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd5c, _0xdd5d, _0xdd5e, _RETRY_,
    _0xdd60, _0xdd61, _0xdd62, _0xdd63,   _NOP_, _0xdd65, _0xdd66, _0xdd67, _0xdd68, _0xdd69, _0xdd6a, _0xdd6b, _0xdd6c,   _NOP_, _0xdd6e, _0xdd6f,
    _0xdd70, _0xdd71, _0xdd72, _0xdd73, _0xdd74, _0xdd75, _RETRY_, _0xdd77, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd7c, _0xdd7d, _0xdd7e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd84, _0xdd85, _0xdd86, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd8c, _0xdd8d, _0xdd8e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd94, _0xdd95, _0xdd96, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdd9c, _0xdd9d, _0xdd9e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xdda4, _0xdda5, _0xdda6, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xddac, _0xddad, _0xddae, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xddb4, _0xddb5, _0xddb6, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xddbc, _0xddbd, _0xddbe, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xddcb, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _0xdde1, _RETRY_, _0xdde3, _RETRY_, _0xdde5, _RETRY_, _RETRY_, _RETRY_, _0xdde9, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xddf9, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_
};

static void(*const opcodes_FD[0x100])(void) =
{
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd09, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd19, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _0xfd21, _0xfd22, _0xfd23, _0xfd24, _0xfd25, _0xfd26, _RETRY_, _RETRY_, _0xfd29, _0xfd2a, _0xfd2b, _0xfd2c, _0xfd2d, _0xfd2e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd34, _0xfd35, _0xfd36, _RETRY_, _RETRY_, _0xfd39, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd44, _0xfd45, _0xfd46, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd4c, _0xfd4d, _0xfd4e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd54, _0xfd55, _0xfd56, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd5c, _0xfd5d, _0xfd5e, _RETRY_,
    _0xfd60, _0xfd61, _0xfd62, _0xfd63,   _NOP_, _0xfd65, _0xfd66, _0xfd67, _0xfd68, _0xfd69, _0xfd6a, _0xfd6b, _0xfd6c,   _NOP_, _0xfd6e, _0xfd6f,
    _0xfd70, _0xfd71, _0xfd72, _0xfd73, _0xfd74, _0xfd75, _RETRY_, _0xfd77, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd7c, _0xfd7d, _0xfd7e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd84, _0xfd85, _0xfd86, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd8c, _0xfd8d, _0xfd8e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd94, _0xfd95, _0xfd96, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfd9c, _0xfd9d, _0xfd9e, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfda4, _0xfda5, _0xfda6, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfdac, _0xfdad, _0xfdae, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfdb4, _0xfdb5, _0xfdb6, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfdbc, _0xfdbd, _0xfdbe, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfdcb, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _0xfde1, _RETRY_, _0xfde3, _RETRY_, _0xfde5, _RETRY_, _RETRY_, _RETRY_, _0xfde9, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_,
    _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _0xfdf9, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_, _RETRY_
};

static void(*const opcodes_ED[0x100])(void) =
{
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
    _0xed40, _0xed41, _0xed42, _0xed43, _0xed7c, _0xed7d, _0xed6e, _0xed47, _0xed48, _0xed49, _0xed4a, _0xed4b, _0xed7c, _0xed7d, _0xed6e, _0xed4f,
    _0xed50, _0xed51, _0xed52, _0xed53, _0xed7c, _0xed7d, _0xed76, _0xed57, _0xed58, _0xed59, _0xed5a, _0xed5b, _0xed7c, _0xed7d, _0xed7e, _0xed5f,
    _0xed60, _0xed61, _0xed62, _0xed63, _0xed7c, _0xed7d, _0xed6e, _0xed67, _0xed68, _0xed69, _0xed6a, _0xed6b, _0xed7c, _0xed7d, _0xed6e, _0xed6f,
    _0xed70, _0xed71, _0xed72, _0xed73, _0xed7c, _0xed7d, _0xed76,   _NOP_, _0xed78, _0xed79, _0xed7a, _0xed7b, _0xed7c, _0xed7d, _0xed7e,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
    _0xeda0, _0xeda1, _0xeda2, _0xeda3,   _NOP_,   _NOP_,   _NOP_,   _NOP_, _0xeda8, _0xeda9, _0xedaa, _0xedab,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
    _0xedb0, _0xedb1, _0xedb2, _0xedb3,   _NOP_,   _NOP_,   _NOP_,   _NOP_, _0xedb8, _0xedb9, _0xedba, _0xedbb,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,
        _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_,   _NOP_
};

static void(*const opcodes_XXCB[0x100])(void) =
{
    _0xxxcb00, _0xxxcb01, _0xxxcb02, _0xxxcb03, _0xxxcb04, _0xxxcb05, _0xxxcb06, _0xxxcb07, _0xxxcb08, _0xxxcb09, _0xxxcb0a, _0xxxcb0b, _0xxxcb0c, _0xxxcb0d, _0xxxcb0e, _0xxxcb0f,
    _0xxxcb10, _0xxxcb11, _0xxxcb12, _0xxxcb13, _0xxxcb14, _0xxxcb15, _0xxxcb16, _0xxxcb17, _0xxxcb18, _0xxxcb19, _0xxxcb1a, _0xxxcb1b, _0xxxcb1c, _0xxxcb1d, _0xxxcb1e, _0xxxcb1f,
    _0xxxcb20, _0xxxcb21, _0xxxcb22, _0xxxcb23, _0xxxcb24, _0xxxcb25, _0xxxcb26, _0xxxcb27, _0xxxcb28, _0xxxcb29, _0xxxcb2a, _0xxxcb2b, _0xxxcb2c, _0xxxcb2d, _0xxxcb2e, _0xxxcb2f,
    _0xxxcb30, _0xxxcb31, _0xxxcb32, _0xxxcb33, _0xxxcb34, _0xxxcb35, _0xxxcb36, _0xxxcb37, _0xxxcb38, _0xxxcb39, _0xxxcb3a, _0xxxcb3b, _0xxxcb3c, _0xxxcb3d, _0xxxcb3e, _0xxxcb3f,
    _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb47, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f, _0xxxcb4f,
    _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb57, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f, _0xxxcb5f,
    _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb67, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f, _0xxxcb6f,
    _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb77, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f, _0xxxcb7f,
    _0xxxcb80, _0xxxcb81, _0xxxcb82, _0xxxcb83, _0xxxcb84, _0xxxcb85, _0xxxcb86, _0xxxcb87, _0xxxcb88, _0xxxcb89, _0xxxcb8a, _0xxxcb8b, _0xxxcb8c, _0xxxcb8d, _0xxxcb8e, _0xxxcb8f,
    _0xxxcb90, _0xxxcb91, _0xxxcb92, _0xxxcb93, _0xxxcb94, _0xxxcb95, _0xxxcb96, _0xxxcb97, _0xxxcb98, _0xxxcb99, _0xxxcb9a, _0xxxcb9b, _0xxxcb9c, _0xxxcb9d, _0xxxcb9e, _0xxxcb9f,
    _0xxxcba0, _0xxxcba1, _0xxxcba2, _0xxxcba3, _0xxxcba4, _0xxxcba5, _0xxxcba6, _0xxxcba7, _0xxxcba8, _0xxxcba9, _0xxxcbaa, _0xxxcbab, _0xxxcbac, _0xxxcbad, _0xxxcbae, _0xxxcbaf,
    _0xxxcbb0, _0xxxcbb1, _0xxxcbb2, _0xxxcbb3, _0xxxcbb4, _0xxxcbb5, _0xxxcbb6, _0xxxcbb7, _0xxxcbb8, _0xxxcbb9, _0xxxcbba, _0xxxcbbb, _0xxxcbbc, _0xxxcbbd, _0xxxcbbe, _0xxxcbbf,
    _0xxxcbc0, _0xxxcbc1, _0xxxcbc2, _0xxxcbc3, _0xxxcbc4, _0xxxcbc5, _0xxxcbc6, _0xxxcbc7, _0xxxcbc8, _0xxxcbc9, _0xxxcbca, _0xxxcbcb, _0xxxcbcc, _0xxxcbcd, _0xxxcbce, _0xxxcbcf,
    _0xxxcbd0, _0xxxcbd1, _0xxxcbd2, _0xxxcbd3, _0xxxcbd4, _0xxxcbd5, _0xxxcbd6, _0xxxcbd7, _0xxxcbd8, _0xxxcbd9, _0xxxcbda, _0xxxcbdb, _0xxxcbdc, _0xxxcbdd, _0xxxcbde, _0xxxcbdf,
    _0xxxcbe0, _0xxxcbe1, _0xxxcbe2, _0xxxcbe3, _0xxxcbe4, _0xxxcbe5, _0xxxcbe6, _0xxxcbe7, _0xxxcbe8, _0xxxcbe9, _0xxxcbea, _0xxxcbeb, _0xxxcbec, _0xxxcbed, _0xxxcbee, _0xxxcbef,
    _0xxxcbf0, _0xxxcbf1, _0xxxcbf2, _0xxxcbf3, _0xxxcbf4, _0xxxcbf5, _0xxxcbf6, _0xxxcbf7, _0xxxcbf8, _0xxxcbf9, _0xxxcbfa, _0xxxcbfb, _0xxxcbfc, _0xxxcbfd, _0xxxcbfe, _0xxxcbff
};

static void _0xcb(void)   { contend(PC, 4); opcode = Memory_read(PC++); ++R; opcodes_CB[opcode](); };
static void _0xdd(void)   { contend(PC, 4); opcode = Memory_read(PC++); ++R; opcodes_DD[opcode](); };
static void _0xed(void)   { contend(PC, 4); opcode = Memory_read(PC++); ++R; opcodes_ED[opcode](); };
static void _0xfd(void)   { contend(PC, 4); opcode = Memory_read(PC++); ++R; opcodes_FD[opcode](); };
static void _0xddcb(void) { contend(PC, 3); MP = (uint16_t)(IX + (int8_t) Memory_read(PC)); ++PC; contend(PC, 3); opcode = Memory_read(PC); contend_read_no_mreq(PC, 2); ++PC; opcodes_XXCB[opcode](); };
static void _0xfdcb(void) { contend(PC, 3); MP = (uint16_t)(IY + (int8_t)Memory_read(PC)); ++PC; contend(PC, 3); opcode = Memory_read(PC); contend_read_no_mreq(PC, 2); ++PC; opcodes_XXCB[opcode](); };

void Z80_init(void)
{
    for (int i = 0; i < 0x100; i++)
    {
        sz53[i] = (uint8_t)(i & (FLAG_3 | FLAG_5 | FLAG_S));

        int j = i;
        int p = 0;
        for (int k = 0; k < 8; k++)
        {
            p ^= (j & 1);
            j >>= 1;
        }

        parity[i] = (p > 0 ? 0 : FLAG_P);

        sz53p[i] = sz53[i] | parity[i];
    }

    sz53[0] |= FLAG_Z;
    sz53p[0] |= FLAG_Z;

    AF = AF_= 0xffff;
    I = R = R7 = 0;
    PC = 0;
    SP = 0xffff;
    IFF1 = IFF2 = false;
    IM = 0;
    iff2_read = false;
    halted = false;
    interrupt_just_enabled = false;
    retry_opcode = false;
    Q = 0;
    BC = DE = HL = 0;
    BC_= DE_= HL_= 0;
    IX = IY = 0;
    MP = 0;
}

void Z80_set_halted(bool halt)
{
    halted = halt;
}

void Z80_execute_instruction(void)
{
    // After a repeated prefix, the opcode was already fetched (with its contention) by the previous prefix
    if (retry_opcode)
    {
        retry_opcode = false;
    }
    else if (halted && Memory_read(PC) == 0x76)
    {
        // While halted, PC stays on the HALT, but the Z80 keeps fetching the byte after it and runs NOPs. It's only
        // seen with a HALT on the last byte of contended memory (HALT2INT).
        ULA_m1_t4_tact((uint16_t)(PC + 1));

        iff2_read = false;
        interrupt_just_enabled = false;

        ++R;
        last_q = Q;
        Q = 0;
        return;
    }
    else
    {
        ULA_m1_t4_tact(PC);
        opcode = Memory_read(PC);

        iff2_read = false;
        interrupt_just_enabled = false;
    }

    ++R;
    ++PC;
    last_q = Q;
    Q = 0;

    opcodes[opcode]();
}

bool Z80_request_interrupt(void)
{
    if (!IFF1 || interrupt_just_enabled || retry_opcode)
    {
        return false;
    }

    if ( iff2_read && !IS_CMOS)
    {
        F &= ~FLAG_P;
    }

    if (halted)
    {
        ++PC;
        halted = false;
    }

    IFF1 = IFF2 = false;

    if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
    {
        Memory_write(IR, 0xff);
    }

    ++R;

    ULA_internal_tacts(0, 7);

    contend_memory_write(--SP, PCH);
    contend_memory_write(--SP, PCL);

    if (IM == 2)
    {
        uint16_t vec = (uint16_t)((0x100 * I) + 0xff);
        PCL = contend_memory_read(vec++);
        PCH = contend_memory_read(vec);
    }
    else
    {
        PC = 0x0038;
    }

    MP = PC;
    Q = 0;

    return true;
}

void Z80_xor_byte(uint8_t byte)
{
    xor_a(byte);
}

void Z80_cp_byte(uint8_t byte)
{
    cp_a(byte);
}

void Z80_inc_byte_register(uint8_t *byte_register)
{
    *byte_register = inc8(*byte_register);
}
