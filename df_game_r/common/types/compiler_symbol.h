#pragma once
#define DNF_SYMBOL_STRING_INNER(value) #value
#define DNF_SYMBOL_STRING(value) DNF_SYMBOL_STRING_INNER(value)
// Explicit ELF-era assembler labels suppress GCC's automatic PE underscore.
// The compiler's target prefix keeps the same source valid on both platforms.
#define DNF_COMPILER_SYMBOL(name) DNF_SYMBOL_STRING(__USER_LABEL_PREFIX__) name
