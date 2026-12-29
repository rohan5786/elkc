#ifndef FUNC_H
#define FUNC_H

#include "codegen.h"
#include "table.h"

/*
this should be structured with a vartable for the current function scope,
(note: CANNOT declare function inside of another --- too annoying to deal with rn)
key + length for name,
return type of function (lex_type again lol...)
*/

// I think this will require the redesign of 'struct var_entry' to contain a union for params vs. lex_type

// -1 = undefined in scope; 0 = good; 1 = incorrect param count; 2 = mismatched return
int func_decl(struct codegen *c, struct var_table *cur_scope, enum lex_type ret_type, enum lex_type *params, size_t param_count, const char *name, int length);
int func_call(struct codegen *c, struct var_table *cur_scope, LLVMValueRef *params, size_t param_count, const char *name, int length, struct codegen_val *res_val);

#endif