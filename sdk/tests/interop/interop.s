; Assembly half of the C <-> assembly ABI test (docs/SDK_ABI.md).
        .global asm_add3, asm_sum, asm_apply, asm_mul64, asm_add64, asm_sum7
        .global asm_hello, asm_clobber, asm_counter, asm_table, asm_get_c

; int asm_add3(int a, int b, int c)
asm_add3:
        add   r1, r1, r2
        add   r1, r1, r3
        ret

; int asm_sum(const int *p, int n)
asm_sum:
        li    r3, 0
.loop:  beqz  r2, .done
        load  r4, 0(r1)
        add   r3, r3, r4
        addi  r1, r1, 4
        addi  r2, r2, -1
        j     .loop
.done:  mov   r1, r3
        ret

; int asm_apply(int (*f)(int), int x): f(x) + f(x + 1), or -1 if SP moved
asm_apply:
        enter 16
        store r1, 4(sp)             ; f
        store r2, 8(sp)             ; x
        mov   r3, r1
        mov   r1, r2
        callr r3                    ; f(x): clobbers r1-r5, r7
        store r1, 12(sp)
        load  r3, 4(sp)
        load  r1, 8(sp)
        addi  r1, r1, 1
        callr r3                    ; f(x + 1)
        load  r2, 12(sp)
        add   r1, r1, r2
        leave 16

; long long asm_mul64(int a, int b): full signed product in r2:r1
asm_mul64:
        mul   r3, r1, r2
        mulh  r2, r1, r2
        mov   r1, r3
        ret

; long long asm_add64(long long a, long long b): a in r2:r1, b in r4:r3
asm_add64:
        add   r1, r1, r3
        sltu  r5, r1, r3            ; carry
        add   r2, r2, r4
        add   r2, r2, r5
        ret

; int asm_sum7(int a, int b, int c, int d, int e, int f, int g): f, g on the stack
asm_sum7:
        add   r1, r1, r2
        add   r1, r1, r3
        add   r1, r1, r4
        add   r1, r1, r5
        load  r2, 0(sp)             ; f
        add   r1, r1, r2
        load  r2, 4(sp)             ; g
        add   r1, r1, r2
        ret

; void asm_hello(void): printf("asm: counter %d, c_value %d\n", asm_counter, c_value)
asm_hello:
        enter 16
        la    r2, asm_counter
        load  r2, 0(r2)
        la    r3, c_value           ; a C global
        load  r3, 0(r3)
        store r2, -16(sp)           ; variadic words go on the stack ...
        store r3, -12(sp)
        la    r1, fmt               ; ... the fixed format in r1
        addi  sp, sp, -16
        call  printf
        addi  sp, sp, 16
        leave 16

; void asm_clobber(void): trashes every caller-saved register
asm_clobber:
        li    r1, -1
        li    r2, -2
        li    r3, -3
        li    r4, -4
        li    r5, -5
        ret

; int asm_get_c(int i): calls the C function c_square(i) + asm_table[i]
asm_get_c:
        enter 16
        store r1, 4(sp)
        call  c_square
        load  r2, 4(sp)
        la    r3, asm_table
        add   r2, r2, r2
        add   r2, r2, r2
        add   r3, r3, r2
        load  r3, 0(r3)
        add   r1, r1, r3
        leave 16

        .data
asm_counter:
        .word 7
asm_table:
        .word 100, 200, 300
        .word asm_add3              ; a code address, relocated at link time
fmt:    .asciz "asm: counter %d, c_value %d\n"

        .text
        .global asm_swap
; Pair asm_swap(Pair p): r1 points to result, r2 to the passed value.
; c_adjust(Pair) has the same ABI. Its callee copies before modifying p.
asm_swap:
        enter 16
        load r3, 0(r2)
        load r4, 4(r2)
        store r4, 4(sp)
        store r3, 8(sp)
        addi r2, sp, 4
        call c_adjust
        leave 16
