/* saturnkit runtime -- the part of Musashi's 68000 a save state holds: all before its pointers (cycle tables, callbacks). */
#include <stddef.h>
#include "third_party/musashi/m68kcpu.h"
unsigned m68k_plain_size(void) { return (unsigned)offsetof(m68ki_cpu_core, cyc_instruction); }
void* m68k_plain(void) { return &m68ki_cpu; }
