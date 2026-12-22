#include <sys/asm.h>

#if defined(__riscv_vector) && !defined(__riscv_e) && !defined(__OPTIMIZE_SIZE__) && !defined(PREFER_SIZE_OVER_SPEED)
ENTRY(strchrnul)
  /* Start with a smaller group for short strings.  */
  vsetvli a2, zero, e8, m2, ta, ma
.Lloop:
  vle8ff.v v8, (a0)
  vmseq.vx v1, v8, a1
  vmseq.vi v2, v8, 0
  vmor.mm v1, v1, v2
  vfirst.m a3, v1      /* first occurrence of a1 or \0 */
  bgez a3, .Lfound
  csrr a2, vl
  add a0, a0, a2
  vsetvli a2, zero, e8, m8, ta, ma
  j .Lloop
.Lfound:
  add a0, a0, a3
  ret
END(strchrnul)
#endif
