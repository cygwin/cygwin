#if defined(__riscv_vector) && !defined(__riscv_e) && !defined(__OPTIMIZE_SIZE__) && !defined(PREFER_SIZE_OVER_SPEED)
/* strstr-asm.S finds the first occurrence of the first two bytes.  */
# define strstr __riscv_strstr
#endif
#include "../../string/strstr.c"
