#define NX_CAT_INNER(a,b) a##b
#define NX_CAT(a,b) NX_CAT_INNER(a,b)
#define NX_SYMBOL(name) NX_CAT(__USER_LABEL_PREFIX__,name)
.text
.p2align 2
.globl NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm)
#ifdef _WIN32
.def NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm); .scl 2; .type 32; .endef
.section .drectve
.ascii " -export:_ZN10Encryption21DecodeDressStringWideEPKwPwm"
.text
#else
.type NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm), @function
#endif
NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm):
    push %ebp
    mov %esp,%ebp
    and $-16,%esp
    push 20(%ebp)
    push 16(%ebp)
    push 12(%ebp)
    push 8(%ebp)
    call NX_SYMBOL(dnf_nx_decode_wide_native)
    leave
    ret
#ifndef _WIN32
.size NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm), .-NX_SYMBOL(_ZN10Encryption21DecodeDressStringWideEPKwPwm)
.section .note.GNU-stack,"",@progbits
#endif
