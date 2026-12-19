#define FLAG_C 0x01
#define FLAG_N 0x02
#define FLAG_P 0x04
#define FLAG_V FLAG_P
#define FLAG_3 0x08
#define FLAG_H 0x10
#define FLAG_5 0x20
#define FLAG_Z 0x40
#define FLAG_S 0x80

#define A Z80_registers.af.b.h
#define F Z80_registers.af.b.l
#define AF Z80_registers.af.w

#define B Z80_registers.bc.b.h
#define C Z80_registers.bc.b.l
#define BC Z80_registers.bc.w

#define D Z80_registers.de.b.h
#define E Z80_registers.de.b.l
#define DE Z80_registers.de.w

#define H Z80_registers.hl.b.h
#define L Z80_registers.hl.b.l
#define HL Z80_registers.hl.w

#define A_ Z80_registers.af_.b.h
#define F_ Z80_registers.af_.b.l
#define AF_ Z80_registers.af_.w

#define B_ Z80_registers.bc_.b.h
#define C_ Z80_registers.bc_.b.l
#define BC_ Z80_registers.bc_.w

#define D_ Z80_registers.de_.b.h
#define E_ Z80_registers.de_.b.l
#define DE_ Z80_registers.de_.w

#define H_ Z80_registers.hl_.b.h
#define L_ Z80_registers.hl_.b.l
#define HL_ Z80_registers.hl_.w

#define IXH Z80_registers.ix.b.h
#define IXL Z80_registers.ix.b.l
#define IX Z80_registers.ix.w

#define IYH Z80_registers.iy.b.h
#define IYL Z80_registers.iy.b.l
#define IY Z80_registers.iy.w

#define SPH Z80_registers.sp.b.h
#define SPL Z80_registers.sp.b.l
#define SP Z80_registers.sp.w

#define PCH Z80_registers.pc.b.h
#define PCL Z80_registers.pc.b.l
#define PC Z80_registers.pc.w

#define I Z80_registers.i
#define R Z80_registers.r
#define IR ((uint16_t)((I << 8) | (R7 & 0x80) | (R & 0x7f)))

#define R7 Z80_registers.r7
#define Q Z80_registers.q

#define MPH Z80_registers.mem_ptr.b.h
#define MPL Z80_registers.mem_ptr.b.l
#define MP Z80_registers.mem_ptr.w

#define IFF1 Z80_registers.iff1
#define IFF2 Z80_registers.iff2
#define IM Z80_registers.im

#define IS_CMOS 0

#define CONTEND(addr, tacts) ULA_memory_tacts(addr, tacts)
#define CONTEND_READ_NO_MREQ(addr, tacts) ULA_internal_tacts(addr, tacts)
#define CONTEND_WRITE_NO_MREQ(addr, tacts) ULA_internal_tacts(addr, tacts)

#define INC(r)                                                                         \
    ++r;                                                                               \
    F = (F & FLAG_C) | (r == 0x80 ? FLAG_V : 0) | (r & 0x0f ? 0 : FLAG_H) | sz53[(r)]; \
    Q = F

#define DEC(r)                                           \
    F = (F & FLAG_C) | (r & 0x0f ? 0 : FLAG_H) | FLAG_N; \
    --r;                                                 \
    F |= (r == 0x7f ? FLAG_V : 0) | sz53[r];             \
    Q = F

#define AND(r)             \
    A &= r;                \
    F = FLAG_H | sz53p[A]; \
    Q = F

#define XOR(r)    \
    A ^= r;       \
    F = sz53p[A]; \
    Q = F

#define OR(r)     \
    A |= r;       \
    F = sz53p[A]; \
    Q = F

#define RET         \
    POPW(PCL, PCH); \
    MP = PC

#define POPW(rl, rh)                \
    rl = contend_memory_read(SP++); \
    rh = contend_memory_read(SP++)

#define PUSHW(rl, rh)               \
    contend_memory_write(--SP, rh); \
    contend_memory_write(--SP, rl)

#define CALL                     \
    CONTEND_READ_NO_MREQ(PC, 1); \
    ++PC;                        \
    PUSHW(PCL, PCH);             \
    PC = MP

#define RST(r)       \
    PUSHW(PCL, PCH); \
    PC = r;          \
    MP = PC

#define Z80_IN(r, port)              \
    {                                \
        MP = port + 1;               \
        r = IO_read(port);           \
        F = (F & FLAG_C) | sz53p[r]; \
        Q = F;                       \
    }

#define CP(r)                                                                                                                                                                           \
    {                                                                                                                                                                                   \
        uint16_t temp = A - r;                                                                                                                                                          \
        uint8_t lookup = ((A & 0x88) >> 3) | ((r & 0x88) >> 2) | ((temp & 0x88) >> 1);                                                                                                  \
        F = (uint8_t)(((temp & 0x100) ? FLAG_C : (temp ? 0 : FLAG_Z)) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | (r & (FLAG_3 | FLAG_5)) | (temp & FLAG_S)); \
        Q = F;                                                                                                                                                                          \
    }

#define ADD(r)                                                                                                  \
    {                                                                                                           \
        uint16_t temp = A + r;                                                                                  \
        uint8_t lookup = ((A & 0x88) >> 3) | ((r & 0x88) >> 2) | ((temp & 0x88) >> 1);                          \
        A = (uint8_t)temp;                                                                                      \
        F = ((temp & 0x100) ? FLAG_C : 0) | halfcarry_add[lookup & 0x07] | overflow_add[lookup >> 4] | sz53[A]; \
        Q = F;                                                                                                  \
    }

#define ADC(r)                                                                                                  \
    {                                                                                                           \
        uint16_t temp = (uint16_t)(A + r + (F & FLAG_C));                                                       \
        uint8_t lookup = ((A & 0x88) >> 3) | ((r & 0x88) >> 2) | ((temp & 0x88) >> 1);                          \
        A = (uint8_t)temp;                                                                                      \
        F = ((temp & 0x100) ? FLAG_C : 0) | halfcarry_add[lookup & 0x07] | overflow_add[lookup >> 4] | sz53[A]; \
        Q = F;                                                                                                  \
    }

#define ADDW(r1, r2)                                                                                                                                   \
    {                                                                                                                                                  \
        uint32_t temp = r1 + r2;                                                                                                                       \
        uint8_t lookup = (uint8_t)(((r1 & 0x0800) >> 11) | ((r2 & 0x0800) >> 10) | ((temp & 0x0800) >> 9));                                            \
        MP = (uint16_t)(r1 + 1);                                                                                                                       \
        r1 = (uint16_t)temp;                                                                                                                           \
        F = (uint8_t)((F & (FLAG_V | FLAG_Z | FLAG_S)) | ((temp & 0x10000) ? FLAG_C : 0) | ((temp >> 8) & (FLAG_3 | FLAG_5)) | halfcarry_add[lookup]); \
        Q = F;                                                                                                                                         \
    }

#define ADCW(r)                                                                                                                                                \
    {                                                                                                                                                          \
        uint32_t temp = HL + r + (F & FLAG_C);                                                                                                                 \
        uint8_t lookup = (uint8_t)(((HL & 0x8800) >> 11) | ((r & 0x8800) >> 10) | ((temp & 0x8800) >> 9));                                                     \
        MP = (uint16_t)(HL + 1);                                                                                                                               \
        HL = (uint16_t)temp;                                                                                                                                   \
        F = ((temp & 0x10000) ? FLAG_C : 0) | overflow_add[lookup >> 4] | (H & (FLAG_3 | FLAG_5 | FLAG_S)) | halfcarry_add[lookup & 0x07] | (HL ? 0 : FLAG_Z); \
        Q = F;                                                                                                                                                 \
    }

#define SUB(r)                                                                                                           \
    {                                                                                                                    \
        uint16_t temp = A - r;                                                                                           \
        uint8_t lookup = ((A & 0x88) >> 3) | ((r & 0x88) >> 2) | ((temp & 0x88) >> 1);                                   \
        A = (uint8_t)temp;                                                                                               \
        F = ((temp & 0x100) ? FLAG_C : 0) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | sz53[A]; \
        Q = F;                                                                                                           \
    }

#define SBC(r)                                                                                                           \
    {                                                                                                                    \
        uint16_t temp = (uint16_t)(A - r - (F & FLAG_C));                                                                \
        uint8_t lookup = ((A & 0x88) >> 3) | ((r & 0x88) >> 2) | ((temp & 0x88) >> 1);                                   \
        A = (uint8_t)temp;                                                                                               \
        F = ((temp & 0x100) ? FLAG_C : 0) | FLAG_N | halfcarry_sub[lookup & 0x07] | overflow_sub[lookup >> 4] | sz53[A]; \
        Q = F;                                                                                                           \
    }

#define SBCW(r)                                                                                                                                                         \
    {                                                                                                                                                                   \
        uint32_t temp = HL - r - (F & FLAG_C);                                                                                                                          \
        uint8_t lookup = (uint8_t)(((HL & 0x8800) >> 11) | ((r & 0x8800) >> 10) | ((temp & 0x8800) >> 9));                                                              \
        MP = (uint16_t)(HL + 1);                                                                                                                                        \
        HL = (uint16_t)temp;                                                                                                                                            \
        F = ((temp & 0x10000) ? FLAG_C : 0) | FLAG_N | overflow_sub[lookup >> 4] | (H & (FLAG_3 | FLAG_5 | FLAG_S)) | halfcarry_sub[lookup & 0x07] | (HL ? 0 : FLAG_Z); \
        Q = F;                                                                                                                                                          \
    }

#define JP() PC = MP

#define JR()                                   \
    {                                          \
        int8_t temp = contend_memory_read(PC); \
        CONTEND_READ_NO_MREQ(PC, 1);           \
        CONTEND_READ_NO_MREQ(PC, 1);           \
        CONTEND_READ_NO_MREQ(PC, 1);           \
        CONTEND_READ_NO_MREQ(PC, 1);           \
        CONTEND_READ_NO_MREQ(PC, 1);           \
        PC = (uint16_t)(PC + temp);            \
        ++PC;                                  \
        MP = PC;                               \
    }

#define LDW_NNRR(rl, rh)                        \
    {                                           \
        uint16_t temp;                          \
        temp = contend_memory_read(PC++);       \
        temp |= contend_memory_read(PC++) << 8; \
        contend_memory_write(temp++, rl);       \
        MP = temp;                              \
        contend_memory_write(temp, rh);         \
    }

#define LDW_RRNN(rl, rh)                        \
    {                                           \
        uint16_t temp;                          \
        temp = contend_memory_read(PC++);       \
        temp |= contend_memory_read(PC++) << 8; \
        rl = contend_memory_read(temp++);       \
        MP = temp;                              \
        rh = contend_memory_read(temp);         \
    }

#define RLC(r)                          \
    r = (uint8_t)((r << 1) | (r >> 7)); \
    F = (r & FLAG_C) | sz53p[r];        \
    Q = F

#define RRC(r)                          \
    F = r & FLAG_C;                     \
    r = (uint8_t)((r >> 1) | (r << 7)); \
    F |= sz53p[r];                      \
    Q = F

#define RL(r)                                   \
    {                                           \
        uint8_t temp = r;                       \
        r = (uint8_t)((r << 1) | (F & FLAG_C)); \
        F = (temp >> 7) | sz53p[r];             \
        Q = F;                                  \
    }

#define RR(r)                               \
    {                                       \
        uint8_t temp = r;                   \
        r = (uint8_t)((r >> 1) | (F << 7)); \
        F = (temp & FLAG_C) | sz53p[r];     \
        Q = F;                              \
    }

#define SLA(r)     \
    F = r >> 7;    \
    r <<= 1;       \
    F |= sz53p[r]; \
    Q = F

#define SRA(r)                 \
    F = r & FLAG_C;            \
    r = (r & 0x80) | (r >> 1); \
    F |= sz53p[r];             \
    Q = F

#define SLL(r)                      \
    F = r >> 7;                     \
    r = (uint8_t)((r << 1) | 0x01); \
    F |= sz53p[r];                  \
    Q = F

#define SRL(r)      \
    F = r & FLAG_C; \
    r >>= 1;        \
    F |= sz53p[r];  \
    Q = F

#define BIT(bit, r)                                      \
    F = (F & FLAG_C) | FLAG_H | (r & (FLAG_3 | FLAG_5)); \
    if (!(r & (0x01 << bit)))                            \
        F |= FLAG_P | FLAG_Z;                            \
    if (bit == 7 && r & 0x80)                            \
        F |= FLAG_S;                                     \
    Q = F

#define BIT_MP(bit, r)                                     \
    F = (F & FLAG_C) | FLAG_H | (MPH & (FLAG_3 | FLAG_5)); \
    if (!(r & (0x01 << bit)))                              \
        F |= FLAG_P | FLAG_Z;                              \
    if (bit == 7 && r & 0x80)                              \
        F |= FLAG_S;                                       \
    Q = F

#define REP_2(r) \
    r;           \
    r

#define REP_3(r) \
    r;           \
    r;           \
    r

#define REP_4(r) \
    r;           \
    r;           \
    r;           \
    r

#define REP_5(r) \
    r;           \
    r;           \
    r;           \
    r;           \
    r

#define REP_6(r) \
    r;           \
    r;           \
    r;           \
    r;           \
    r;           \
    r

#define REP_7(r) \
    r;           \
    r;           \
    r;           \
    r;           \
    r;           \
    r;           \
    r

#define SWAP(a, b, t) \
    t = a;            \
    a = b;            \
    b = t
