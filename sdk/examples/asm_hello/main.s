; main written in assembly, using the C library: puts and printf.
        .global main

main:   enter 16
        la    r1, greeting
        call  puts
        li    r1, 10
        call  triangle              ; 1 + 2 + ... + 10
        store r1, -16(sp)           ; variadic argument on the stack
        la    r1, format            ; fixed argument in r1
        addi  sp, sp, -16
        call  printf
        addi  sp, sp, 16
        li    r1, 0                 ; return 0 from main
        leave 16

; int triangle(int n): local helper, not visible to other units
triangle:
        li    r2, 0
.next:  beqz  r1, .done
        add   r2, r2, r1
        addi  r1, r1, -1
        j     .next
.done:  mov   r1, r2
        ret

        .data
greeting: .asciz "Hello from Pyro-32 assembly!"
format:   .asciz "triangle(10) = %d\n"
