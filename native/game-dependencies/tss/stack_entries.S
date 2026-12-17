.text
.extern _dnf_tss_prepare_stack
.extern _dnf_tss_targets
.macro DNF_TSS_THUNK number
.p2align 4
.globl _dnf_tss_entry_\number
.def _dnf_tss_entry_\number; .scl 2; .type 32; .endef
_dnf_tss_entry_\number:
    pushfl
    pushal
    movl %esp,%ebx
    andl $-16,%esp
    call _dnf_tss_prepare_stack
    movl %ebx,%esp
    popal
    popfl
    jmp *_dnf_tss_targets+4*\number
.endm
#define DNF_TSS_ENTRY(n) DNF_TSS_THUNK n
#include "stack_entries.inc"
