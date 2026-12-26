#ifndef VARIABLE_H
#define VARIABLE_H

#include <llvm-c/Core.h>
#include "table.h"
#include "lex.h"
#include "codegen.h"

LLVMTypeRef lex_type_to_llvm_type(struct codegen *c, enum lex_type type);
int var_decl(struct codegen *c, LLVMValueRef alloca_ptr, struct var_table *cur_scope, const char *name, int length, enum lex_type type, LLVMValueRef value);
LLVMValueRef var_read(struct codegen *c, struct var_table *cur_scope, const char *name, int length);
void var_write(struct codegen *c, struct var_table *cur_scope, const char *name, int length, LLVMValueRef value);

#endif