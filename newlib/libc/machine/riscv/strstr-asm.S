#include <sys/asm.h>

#if defined(__riscv_vector) && !defined(__riscv_e) && !defined(__OPTIMIZE_SIZE__) && !defined(PREFER_SIZE_OVER_SPEED)
.hidden __riscv_strstr
ENTRY(strstr)
  lbu a2, 0(a1)
  beqz a2, .Lret
  lbu a3, 1(a1)
  beqz a3, .Lone

  li a4, 0
.Lloop:
  vsetvli a5, zero, e8, m4, ta, ma
  vle8ff.v v8, (a0)
  /* Compare adjacent bytes, carrying the last byte of the previous chunk
     in a4.  The first byte of the needle is never NUL.  */
  vslide1up.vx v12, v8, a4
  vmseq.vx v1, v12, a2
  vmseq.vx v2, v8, a3
  vmseq.vi v3, v8, 0
  vmand.mm v1, v1, v2
  vmor.mm v1, v1, v3
  vfirst.m t0, v1
  bgez t0, .Lfound
  csrr a5, vl
  add a0, a0, a5
  lbu a4, -1(a0)
  j .Lloop

.Lfound:
  add a0, a0, t0
  lbu a4, 0(a0)
  beqz a4, .Lnotfound
  addi a0, a0, -1
  lbu a4, 2(a1)
  beqz a4, .Lret
  /* Let the generic implementation handle the rest of the search.  */
  tail __riscv_strstr
.Lone:
  mv a1, a2
  tail strchr
.Lnotfound:
  li a0, 0
.Lret:
  ret
END(strstr)
#endif
