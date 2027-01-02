/* Lengths of instructions in insn.h against those of the assembler. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8;
#include "insn.h"

#define I(...) "1: " __VA_ARGS__ "\n2: .pushsection __DATA,__insns\n .quad 1b, 2b\n .popsection\n"
/* the ways to write an operand: register, base, index, displacements, no base, rip */
#define M(a, b) I(a " (%rbx)" b) I(a " (%r13)" b) I(a " (%rsp)" b) I(a " (%r12)" b) I(a " 8(%rbp)" b) I(a " 8(%r12,%rcx,4)" b) \
    I(a " 0x12345(%rsi)" b) I(a " 0x12345(%r9,%r10,8)" b) I(a " 0x1234(,%rdx,2)" b) I(a " 0x1234" b) I(a " 0x1234(%rip)" b) I(a " %fs:8(%eax)" b)

__asm__( ".text\n .private_extern _code\n_code:\n"
    M("addb %cl,", "") M("movl", ",%r9d") M("movq %rax,", "") M("leaq", ",%r15") M("xorw %cx,", "") M("lock; cmpxchgq %rcx,", "")
    M("addb $1,", "") M("addw $0x1234,", "") M("addl $0x123456,", "") M("addq $0x123456,", "") M("addq $1,", "")
    M("movb $1,", "") M("movw $0x1234,", "") M("movl $5,", "") M("movq $5,", "") M("testb $1,", "") M("testw $0x1234,", "")
    M("testl $5,", "") M("testq $5,", "") M("notb", "") M("negq", "") M("divl", "") M("shll $3,", "") M("shlq %cl,", "") M("rorb", "")
    M("imull $5,", ",%eax") M("imulq $0x12345,", ",%rax") M("imulw $0x1234,", ",%ax") M("movslq", ",%rax") M("movzbl", ",%eax")
    M("incl", "") M("pushq", "") M("popq", "") M("jmpq *", "") M("callq *", "") M("btl $3,", "") M("shldl $3, %eax,", "")
    M("movups", ",%xmm3") M("movdqu %xmm9,", "") M("pshufd $1,", ",%xmm1") M("cmpps $1,", ",%xmm1") M("pinsrw $1,", ",%xmm1")
    M("shufps $1,", ",%xmm12") M("pshufb", ",%xmm1") M("palignr $3,", ",%xmm1") M("pextrd $1, %xmm1,", "") M("crc32b", ",%eax")
    M("roundsd $1,", ",%xmm2") M("popcntq", ",%rax") M("setne", "") M("cmovbq", ",%rcx") M("fxsave", "") M("fldl", "") M("fildll", "")
    M("prefetcht0", "") M("nopw", "") M("cmpxchg16b", "") M("movntiq %rax,", "") M("cvtsi2sdq", ",%xmm1") M("movnti %eax,", "")
    I("addb $1,%al") I("addw $0x1234,%ax") I("addl $0x123456,%eax") I("subq $0x123456,%rax") I("testb $1,%al") I("testq $0x12345,%rax")
    I("movb $1,%r9b") I("movw $0x1234,%cx") I("movl $5,%ecx") I("movabsq $0x1122334455667788,%r11") I("movabsq 0x1122334455667788,%rax")
    I("movabsb %al,0x1122334455667788") I("pushq $1") I("pushq $0x12345") I("pushw $0x1234") I("pushq %r9") I("popq %rcx") I("ret")
    I("retq $8") I("enter $16,$1") I("leave") I("int3") I("int $3") I("jmp 1b") I("jmp _code") I("jne 1b") I("jne _code") I("call _code")
    I("loop 1b") I("jrcxz 1b") I("jecxz 1b") I("syscall") I("cpuid") I("rdtsc") I("ud2") I("pushfq") I("popfq") I("cqto") I("cwtl") I("cbtw")
    I("lahf") I("rep; movsb") I("rep; stosq") I("repne; scasw") I("lodsl") I("xchg %rax,%r8") I("bswap %r8") I("nop") I("pause") I("emms")
    I("mfence") I("hlt") I("inb $1,%al") I("psrlq $3,%xmm1") I("pslldq $3,%xmm9") I("psrad $3,%mm1") I("maskmovdqu %xmm1,%xmm0")
    I("movmskpd %xmm1,%eax") I("pmovmskb %xmm9,%eax") I("fldz") I("fstp %st(1)") I("fnstsw %ax") I("shrdq %cl,%rax,%rbx") I("bsfq %rax,%rcx")
    I("btq $40,%rax") I("rdrand %rax") I("pextrw $1,%xmm1,%eax") I("xlatb") I("stc") I("notw %cx") I("rolw $3,%cx") I("sarq %r14")
    ".byte 0xc3\n .space 16\n" );

extern const u8 *const begin[][2] __asm__( "section$start$__DATA$__insns" ), *const end[][2] __asm__( "section$end$__DATA$__insns" );

int main( void )
{
    /* refused, never guessed: AVX (2 and 3 bytes of prefix), AVX-512, XOP, xbegin, mov to cr0, 16-bit jump and return, two REX
     * prefixes, not valid in 64-bit mode, undefined, only prefixes */
    static const u8 refused[][15] = { { 0xc5,0xf8,0x58,0xc1 }, { 0xc4,0xe2,0x79,0x18,0x00 }, { 0x62,0xf1,0x7c,0x48,0x58,0xc1 },
        { 0x8f,0xe8,0x78,0xc0,0xc1,1 }, { 0xc7,0xf8 }, { 0x0f,0x22,0xc0 }, { 0x66,0xe9 }, { 0x66,0xc3 }, { 0x48,0x48,0x90 }, { 0x06 },
        { 0x9a }, { 0xea }, { 0x0f,0xff }, { 0x0f,0x04 }, { 0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66,0x66 } };
    const u8 *const (*i)[2];
    int count = 0, bad = 0, k;
    struct insn in;

    for (i = begin; i < end; i++, count++)
    {
        const int len = (*i)[1] - (*i)[0];
        const bool ok = insn_decode( (*i)[0], 15, &in );

        if (ok && in.len == len && !insn_decode( (*i)[0], len - 1, &in ) && insn_decode( (*i)[0], len, &in )) continue;
        printf( "FAIL: %d, want %d:", ok ? in.len : 0, len );
        for (k = 0; k < len; k++) printf( " %02x", (*i)[0][k] );
        puts( "" );
        bad++;
    }
    for (k = 0; k < (int)(sizeof(refused) / sizeof(*refused)); k++)
        if (insn_decode( refused[k], 15, &in )) { printf( "FAIL: number %d of the instructions to refuse: %d bytes\n", k, in.len ); bad++; }
    printf( "%d instructions, %d wrong\n", count, bad );
    return bad || count < 700;
}
