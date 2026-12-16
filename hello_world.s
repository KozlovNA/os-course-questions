.section .rodata
message:
    .ascii "Hello, world!\n"
.set message_len, . - message

.section .text
.global _start
_start:
    # write(1, message, message_len)
    mov $1, %eax
    mov $1, %edi
    lea message(%rip), %rsi
    mov $message_len, %edx
    syscall

    # exit(0)
    mov $60, %eax
    xor %edi, %edi
    syscall

.section .note.GNU-stack,"",@progbits
