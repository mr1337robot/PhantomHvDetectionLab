OPTION CASEMAP:NONE

.code

; Descriptor-table helpers for the probe driver. MASM keeps these instructions
; isolated from C compiler intrinsic availability and preserves the exact
; long-mode memory layout consumed by HVDETECT_DESCRIPTOR.
AsmHvDetectSgdt PROC
    ; Store GDTR limit/base into the caller-provided 10-byte buffer.
    sgdt fword ptr [rcx]
    ret
AsmHvDetectSgdt ENDP

AsmHvDetectSidt PROC
    ; Store IDTR limit/base into the caller-provided 10-byte buffer.
    sidt fword ptr [rcx]
    ret
AsmHvDetectSidt ENDP

AsmHvDetectSldt PROC
    ; Return LDTR selector in AX/RAX.
    sldt ax
    ret
AsmHvDetectSldt ENDP

AsmHvDetectStr PROC
    ; Return task-register selector in AX/RAX.
    str ax
    ret
AsmHvDetectStr ENDP

END
