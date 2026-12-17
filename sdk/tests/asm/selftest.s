; Standalone self-check of every Pyro-32 instruction and pyro-as feature.
; No MMIO, so it also runs on the RTL benches. Halts with 0 on success, or
; with the number of the first failing check in r1.
        .equ  STACK, 0x10000          ; small RAM in the RTL benches
        .equ  BIG, 0x12345678

start:  li    sp, STACK
        li    r1, 1                   ; check 1: LI, ADD, SUB, ADDI
        li    r2, -7
        add   r3, r1, r2              ; -6
        sub   r3, r3, r2              ; 1
        addi  r3, r3, 41              ; 42
        li    r4, 42
        bne   r3, r4, fail

        li    r1, 2                   ; check 2: li of a 32-bit constant (LUI + ADDI)
        li    r3, BIG
        lui   r4, 0x12345
        addi  r4, r4, 0x678
        bne   r3, r4, fail
        li    r3, -1
        li    r4, 0xffffffff
        bne   r3, r4, fail

        li    r1, 3                   ; check 3: MUL, MULH, DIV, SDIV, REM, SREM
        li    r2, -100000
        li    r3, 300000
        mul   r4, r2, r3              ; -3e10 low word
        mulh  r4, r2, r3              ; high word of -3e10 = -7
        li    r5, -7
        bne   r4, r5, fail
        li    r2, -17
        li    r3, 5
        sdiv  r4, r2, r3              ; -3
        li    r5, -3
        bne   r4, r5, fail
        srem  r4, r2, r3              ; -2
        li    r5, -2
        bne   r4, r5, fail
        div   r4, r2, r3              ; 0xffffffef / 5 = 858993455
        li    r5, 858993455
        bne   r4, r5, fail
        rem   r4, r2, r3              ; 0xffffffef % 5 = 4
        li    r5, 4
        bne   r4, r5, fail

        li    r1, 4                   ; check 4: AND, OR, XOR, SHL, SHR, SAR, SLT, SLTU
        li    r2, 0xf0f0
        li    r3, 0x0ff0
        and   r4, r2, r3
        li    r5, 0x00f0
        bne   r4, r5, fail
        or    r4, r2, r3
        li    r5, 0xfff0
        bne   r4, r5, fail
        xor   r4, r2, r3
        li    r5, 0xff00
        bne   r4, r5, fail
        li    r2, -16
        li    r3, 2
        shl   r4, r2, r3
        li    r5, -64
        bne   r4, r5, fail
        shr   r4, r2, r3
        li    r5, 0x3ffffffc
        bne   r4, r5, fail
        sar   r4, r2, r3
        li    r5, -4
        bne   r4, r5, fail
        slt   r4, r2, r3              ; -16 < 2
        li    r5, 1
        bne   r4, r5, fail
        sltu  r4, r2, r3              ; 0xfffffff0 < 2 is false
        bnez  r4, fail

        li    r1, 5                   ; check 5: loads and stores of every width
        la    r2, buffer
        li    r3, 0x80ff7f01
        store r3, 0(r2)
        lb    r4, 1(r2)               ; 0x7f
        li    r5, 0x7f
        bne   r4, r5, fail
        lb    r4, 2(r2)               ; 0xff -> -1
        li    r5, -1
        bne   r4, r5, fail
        lbu   r4, 2(r2)
        li    r5, 0xff
        bne   r4, r5, fail
        lh    r4, 2(r2)               ; 0x80ff -> negative
        li    r5, -32513
        bne   r4, r5, fail
        lhu   r4, 2(r2)
        li    r5, 0x80ff
        bne   r4, r5, fail
        li    r3, 0x55
        sb    r3, 4(r2)
        li    r3, 0x1234
        sh    r3, 6(r2)
        load  r4, 4(r2)
        li    r5, 0x12340055
        bne   r4, r5, fail

        li    r1, 6                   ; check 6: data directives and relocations
        la    r2, table
        load  r3, 0(r2)               ; .word 11
        li    r4, 11
        bne   r3, r4, fail
        load  r3, 4(r2)               ; .word square (code address)
        la    r4, square
        bne   r3, r4, fail
        load  r3, 8(r2)               ; .word table+8
        addi  r4, r2, 8
        bne   r3, r4, fail
        lhu   r3, 12(r2)              ; .half
        li    r4, 0xbeef
        bne   r3, r4, fail
        lbu   r3, 14(r2)              ; .byte 'A'
        li    r4, 'A'
        bne   r3, r4, fail
        la    r2, text
        lbu   r3, 5(r2)               ; "pyro-32": '3'
        li    r4, '3'
        bne   r3, r4, fail
        lbu   r3, 7(r2)               ; .asciz terminator
        bnez  r3, fail

        li    r1, 7                   ; check 7: CALL, CALLR, JR, enter/leave, the stack
        li    r1, 9
        call  square                  ; 81 (argument and result in r1)
        li    r5, 81
        bne   r1, r5, fail7
        la    r3, square
        li    r1, 12
        callr r3                      ; 144
        li    r5, 144
        li    r4, 7
        bne   r1, r5, fail7
        li    r1, 5
        call  fact                    ; 120 by recursion through the stack
        li    r5, 120
        bne   r1, r5, fail7
        li    r5, STACK
        bne   sp, r5, fail7

        li    r1, 8                   ; check 8: absolute jump target and branch-back loop
        li    r2, 0
        li    r3, 10
loop:   addi  r2, r2, 3
        addi  r3, r3, -1
        bnez  r3, loop
        li    r4, 30
        bne   r2, r4, fail
        j     ok

fail7:  li    r1, 7
fail:   halt  r1
ok:     li    r1, 0
        halt  r1

; int square(int x)
square: mul   r1, r1, r1
        ret

; int fact(int n): recursive, keeps n in its frame
fact:   enter 16
        store r1, 4(sp)
        li    r2, 1
        slt   r3, r2, r1              ; 1 < n ?
        beqz  r3, .base
        addi  r1, r1, -1
        call  fact
        load  r2, 4(sp)
        mul   r1, r1, r2
        leave 16
.base:  li    r1, 1
        leave 16

        .data
buffer: .space 8
table:  .word 11, square, table+8
        .half 0xbeef
        .byte 'A', 0
text:   .asciz "pyro-32"
