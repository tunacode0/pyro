; unsigned crc32_asm(const unsigned char *data, unsigned length)
; Bitwise CRC-32 (polynomial 0xedb88320). r1 data, r2 length; result in r1.
; enter saves LR in the frame, which frees r7 as a sixth scratch register.
        .global crc32_asm

crc32_asm:
        enter 16
        li    r3, -1                ; crc = 0xffffffff
.next:  beqz  r2, .end
        lbu   r4, 0(r1)
        xor   r3, r3, r4
        li    r4, 8                 ; bits left
.bit:   li    r5, 1
        and   r5, r3, r5            ; crc & 1
        neg   r5, r5                ; 0 or 0xffffffff
        li    r7, 0xedb88320
        and   r5, r5, r7
        li    r7, 1
        shr   r3, r3, r7
        xor   r3, r3, r5            ; crc = crc >> 1 ^ (poly & -(crc & 1))
        addi  r4, r4, -1
        bnez  r4, .bit
        addi  r1, r1, 1
        addi  r2, r2, -1
        j     .next
.end:   li    r4, -1
        xor   r1, r3, r4            ; ~crc
        leave 16                    ; restores LR and returns
