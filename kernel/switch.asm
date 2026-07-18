[BITS 32]

; void switch_to(uint32_t *old_esp_ptr, uint32_t new_esp)
;
; Saves the callee-saved registers (ebx, esi, edi, ebp) onto the current
; stack, stashes the resulting ESP into *old_esp_ptr, then switches ESP to
; new_esp and pops the same four registers back off - which, for a freshly
; created task's stack (see kernel/sched.c's task_create, which builds a
; stack that looks exactly like it already went through this prologue),
; means `ret` lands on that task's entry point instead of returning to
; whoever called switch_to.
;
; This works identically whether called from ordinary code (cooperative
; yield()) or from deep inside an interrupt handler's call chain (preemptive
; scheduling from the timer ISR) - it only ever cares about the stack it's
; handed, never how it got there. In the interrupt case, the CPU's own
; EFLAGS/CS/EIP push plus the ISR common stub's register-save frame are
; already sitting on the interrupted task's stack below where switch_to
; starts pushing, so they get saved and restored right along with everything
; else, and a later switch back into that task resumes by unwinding back up
; through the original ISR's tail (popa/iret) exactly as if the interrupt
; had never been preempted away from.
global switch_to
switch_to:
    mov eax, [esp+4]   ; old_esp_ptr
    mov edx, [esp+8]   ; new_esp

    push ebx
    push esi
    push edi
    push ebp

    mov [eax], esp      ; *old_esp_ptr = current esp

    mov esp, edx         ; switch stacks

    pop ebp
    pop edi
    pop esi
    pop ebx

    ret
