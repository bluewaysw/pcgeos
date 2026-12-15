/* zlibconf.h -- build options of the GEOS zlib */

#ifndef _ZLIBCONF_H
#define _ZLIBCONF_H

/*************************************************************************/
/* Define USE_ASSEMBLER_IMPLEMENTATION to use the assembler routines.    */
/* Each routine has its C code in the #else branch of the same #ifdef,   */
/* so remove the define to use only the C code. The assembler routines   */
/* use only 8086 instructions in Watcom _asm blocks. Other compilers     */
/* (for example gcc for the host tests) always use the C code.           */
/* Write jmp short only where the target is in range: the assembler     */
/* makes an out-of-range backward jmp short a near jmp without error.    */
/* PM-TODO: Examine each _asm block for real-mode segment arithmetic.    */

#if defined(__WATCOMC__) && defined(_M_I86)
#define USE_ASSEMBLER_IMPLEMENTATION
#endif

#endif /* _ZLIBCONF_H */
