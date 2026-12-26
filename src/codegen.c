#include "codegen.h"

#include "lex.h"
#include "ast.h"
#include "table.h"
#include "variable.h"

#include <llvm-c/Core.h>
#include <llvm-c/Analysis.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h> // for error checking exactly
#include <stdint.h>

// i think this err formatting works
static struct codegen_val codegen_err(struct codegen *c, const struct lex_token *token, const char *msg) {
    c->had_error = true;
    if (token != NULL) 
        fprintf(stderr, "[line %d] codegen err: %s (at '%.*s')\n", token->line, msg, (int) token->length, token->start);
    else
        fprintf(stderr, "codegen err: %s\n", msg);
    return (struct codegen_val) {.value = NULL, .type = LEX_ERROR};
}

// alloca helper
static LLVMValueRef create_entry_block_alloca(LLVMContextRef ctx, LLVMValueRef func, LLVMTypeRef type, const char *name, int length) {
    LLVMBuilderRef tmp_builder = LLVMCreateBuilderInContext(ctx);
    LLVMBasicBlockRef entry = LLVMGetEntryBasicBlock(func);
    LLVMValueRef first_instruction = LLVMGetFirstInstruction(entry);

    if (first_instruction)
        LLVMPositionBuilderBefore(tmp_builder, first_instruction);
    else
        LLVMPositionBuilderAtEnd(tmp_builder, entry);

    char *used_name = malloc((size_t)(length + 1));
    if (used_name == NULL) {
        LLVMDisposeBuilder(tmp_builder);
        return NULL;
    }
    memcpy(used_name, name, (size_t)length);
    used_name[length] = '\0';

    LLVMValueRef alloca_ptr = LLVMBuildAlloca(tmp_builder, type, used_name);
    LLVMDisposeBuilder(tmp_builder);
    free(used_name);
    return alloca_ptr;
}

// err msging helper. for vartypes only
static const char *lex_type_to_str(enum lex_type type) {
    switch (type) {
        case LEX_I8:
            return "i8";
        case LEX_I16:
            return "i16";
        case LEX_I32:
            return "i32";
        case LEX_I64:
            return "i64";
        case LEX_F32:
            return "f32";
        case LEX_F64:
            return "f64";
        case LEX_STR_TYPE:
        case LEX_STR_LIT:
            return "str";
        default:
            return "unknown type";
    }
}

// printf helpers
static void define_printf(struct codegen *c) {
    if (c->printf_func != NULL)
        return;
    // default i32_type
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(c->ctx);
    LLVMTypeRef param_types[] = {LLVMPointerTypeInContext(c->ctx, 0)};
    c->printf_type = LLVMFunctionType(i32_type, param_types, 1, 1); // CAN accept variable # args
    c->printf_func= LLVMAddFunction(c->module, "printf", c->printf_type);
}

static LLVMValueRef get_format(struct codegen *c, LLVMValueRef *format_slot, const char *format, const char *name) {
    if (*format_slot == NULL)
        *format_slot = LLVMBuildGlobalStringPtr(c->builder, format, name);
    return *format_slot;
}

static void emit_print(struct codegen *c, struct codegen_val val) {
    define_printf(c);
    LLVMValueRef arg_format = NULL;
    LLVMValueRef arg_val = val.value;

    switch (val.type) {
        case LEX_I8:
        case LEX_I16:
            // fill in the bits. what am i supposed to name this??
            arg_val = LLVMBuildSExt(c->builder, val.value, LLVMInt32TypeInContext(c->ctx), "isext");
            arg_format = get_format(c, &c->i32_fmt, "%d\n", "i32_fmt");
            break;
        case LEX_I32:
            arg_format = get_format(c, &c->i32_fmt, "%d\n", "i32_fmt");
            break;
        case LEX_I64:
            arg_format = get_format(c, &c->i64_fmt, "%lld\n", "i64_fmt");
            break;
        case LEX_F32:
            arg_val = LLVMBuildFPExt(c->builder, val.value, LLVMDoubleTypeInContext(c->ctx), "fpext");
            arg_format = get_format(c, &c->f64_fmt, "%f\n", "f64_fmt");
            break;
        case LEX_F64:
            arg_format = get_format(c, &c->f64_fmt, "%f\n", "f64_fmt");
            break;
        case LEX_STR_TYPE:
            arg_format = get_format(c, &c->str_fmt, "%s\n", "str_fmt");
            break;
        default:
            codegen_err(c, NULL, "cannot print unsupported datatype");
            return;
    }
    // call it
    LLVMValueRef printf_args[] = {arg_format, arg_val};
    LLVMBuildCall2(c->builder, c->printf_type, c->printf_func, printf_args, 2, "printf_call");
}

static LLVMValueRef get_or_declare_func(struct codegen *c, const char *name, LLVMTypeRef func_type) {
    LLVMValueRef func = LLVMGetNamedFunction(c->module, name);
    if (func == NULL)
        func = LLVMAddFunction(c->module, name, func_type);
    return func;
}

// IMPORTANT: note: based on GC choices, this is susceptible to change. idrk what to do yet
static LLVMValueRef emit_str_concat(struct codegen *c, LLVMValueRef left_str, LLVMValueRef right_str) {
    // used functions
    LLVMTypeRef i8_type = LLVMInt8TypeInContext(c->ctx);
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(c->ctx);
    LLVMTypeRef i64_type = LLVMInt64TypeInContext(c->ctx);
    LLVMTypeRef void_type = LLVMVoidTypeInContext(c->ctx);
    LLVMTypeRef ptr_type = LLVMPointerTypeInContext(c->ctx, 0);

    // malloc, strlen, memcpy ==> void *, size_t, void *
    LLVMTypeRef malloc_type = LLVMFunctionType(ptr_type, (LLVMTypeRef []) { i64_type }, 1, 0);
    LLVMTypeRef strlen_type = LLVMFunctionType(i64_type, (LLVMTypeRef []) { ptr_type }, 1, 0);
    LLVMTypeRef memcpy_type = LLVMFunctionType(ptr_type, (LLVMTypeRef []) { ptr_type, ptr_type, i64_type }, 3, 0);
    LLVMTypeRef exit_type = LLVMFunctionType(void_type, (LLVMTypeRef []) { i32_type }, 1, 0);
    LLVMTypeRef puts_type = LLVMFunctionType(i32_type, (LLVMTypeRef []) { ptr_type }, 1, 0); // runtime err msg for malloc failure

    LLVMValueRef malloc_func = get_or_declare_func(c, "malloc", malloc_type);
    LLVMValueRef strlen_func = get_or_declare_func(c, "strlen", strlen_type);
    LLVMValueRef memcpy_func = get_or_declare_func(c, "memcpy", memcpy_type);
    LLVMValueRef exit_func = get_or_declare_func(c, "exit", exit_type);
    LLVMValueRef puts_func = get_or_declare_func(c, "puts", puts_type);

    // now, concatenation. process is very simple;
    // get len1, len2. then malloc a space in memory and copy over using memcpy
    LLVMValueRef len1 = LLVMBuildCall2(
        c->builder, strlen_type, strlen_func, (LLVMValueRef []) { left_str }, 1, "len1"
    );
    LLVMValueRef len2 = LLVMBuildCall2(
        c->builder, strlen_type, strlen_func, (LLVMValueRef []) { right_str }, 1, "len2"
    );

    // (only one \0 ==> len1 + len2 + 1). nt = null terminator
    LLVMValueRef len2_with_nt = LLVMBuildAdd(c->builder, len2, LLVMConstInt(i64_type, 1, 0), "len2_with_nt");
    LLVMValueRef total_len = LLVMBuildAdd(c->builder, len1, len2_with_nt, "total_len");

    // allocate buffer
    LLVMValueRef buffer = LLVMBuildCall2(
        c->builder, malloc_type, malloc_func, (LLVMValueRef []) { total_len }, 1, "malloc_len"
    );
    
    // null check (malloc); bb = basic block
    LLVMBasicBlockRef current_bb = LLVMGetInsertBlock(c->builder);
    LLVMValueRef current_func = LLVMGetBasicBlockParent(current_bb); // inside of func
    
    LLVMBasicBlockRef malloc_bad_bb = LLVMAppendBasicBlockInContext(c->ctx, current_func, "malloc_bad");
    LLVMBasicBlockRef malloc_good_bb = LLVMAppendBasicBlockInContext(c->ctx, current_func, "malloc_good");

    LLVMValueRef buffer_is_null = LLVMBuildIsNull(c->builder, buffer, "buffer_is_null");
    LLVMBuildCondBr(c->builder, buffer_is_null, malloc_bad_bb, malloc_good_bb);

    // malloc bad
    LLVMPositionBuilderAtEnd(c->builder, malloc_bad_bb);

    // err messaging at runtime
    LLVMValueRef err_msg = LLVMBuildGlobalStringPtr(c->builder, "runtime err: malloc failure in str concat", "err_msg");
    LLVMBuildCall2(c->builder, puts_type, puts_func, (LLVMValueRef []) { err_msg }, 1, "");

    LLVMBuildCall2(c->builder, exit_type, exit_func, (LLVMValueRef []) { LLVMConstInt(i32_type, 1, 0) }, 1, ""); // exit 1
    LLVMBuildUnreachable(c->builder);
    // malloc good
    LLVMPositionBuilderAtEnd(c->builder, malloc_good_bb); // (continue)

    // memcpy
    LLVMBuildCall2(
        c->builder, memcpy_type, memcpy_func, (LLVMValueRef []) { buffer, left_str, len1 }, 3, "memcpy1"
    );
    LLVMValueRef buffer_tail_ptr = LLVMBuildGEP2(
        c->builder, i8_type, buffer, (LLVMValueRef []) { len1 }, 1, "buffer_tail_ptr"
    );
    LLVMBuildCall2(
        c->builder, memcpy_type, memcpy_func, (LLVMValueRef []) {buffer_tail_ptr, right_str, len2_with_nt}, 3, "memcpy2"
    );

    return buffer;
}

// type conv
static bool is_int_type(enum lex_type t)   { return t == LEX_I8 || t == LEX_I16 || t == LEX_I32 || t == LEX_I64; }
static bool is_float_type(enum lex_type t) { return t == LEX_F32 || t == LEX_F64; }

static int type_rank(enum lex_type t) {
    switch (t) {
        case LEX_I8: 
            return 1;
        case LEX_I16: 
            return 2;
        case LEX_I32: 
            return 3; 
        case LEX_I64: 
            return 4;
        case LEX_F32: 
            return 5; 
        case LEX_F64: 
            return 6;
        default: 
            return 0; // str, errors, ...
    }
}
static unsigned int_bits(enum lex_type t) { return t == LEX_I8 ? 8 : t == LEX_I16 ? 16 : t == LEX_I32 ? 32 : 64; }

// does this compile-time integer constant fit in type t?
static bool const_int_fits(LLVMValueRef v, enum lex_type t) {
    unsigned bits = int_bits(t);
    if (bits >= 64) return true;
    long long x = LLVMConstIntGetSExtValue(v);
    return x >= -(1LL << (bits - 1)) && x <= (1LL << (bits - 1)) - 1;
}

static struct codegen_val codegen_convert(struct codegen *c, struct codegen_val v, enum lex_type target, const struct lex_token *where, bool explicit_cast) {
    if (v.type == LEX_STR_LIT) v.type = LEX_STR_TYPE; // one tag for "is it type 'str'?"
    if (v.type == target) return v;
    if (type_rank(v.type) == 0 || type_rank(target) == 0)
        return codegen_err(c, where, "cannot convert between str and numeric types");

    LLVMTypeRef to = lex_type_to_llvm_type(c, target);
    bool widening = type_rank(target) > type_rank(v.type);

    if (!widening && !explicit_cast) {
        bool const_ok = (
            is_int_type(v.type) && 
            is_int_type(target) && 
            LLVMIsAConstantInt(v.value) && 
            const_int_fits(v.value, target)) || 
            (v.type == LEX_F64 && target == LEX_F32 && LLVMIsAConstantFP(v.value)
        );
        if (!const_ok) {
            if (is_int_type(v.type) && is_int_type(target) && LLVMIsAConstantInt(v.value))
                return codegen_err(c, where, "constant does not fit in the target integer type");
            return codegen_err(c, where, "implicit narrowing conversion; an explicit cast is required");
        }
    }

    LLVMValueRef res_val;
    if (is_int_type(v.type) && is_int_type(target)) {
        res_val = widening ? LLVMBuildSExt(c->builder, v.value, to, "sext") : LLVMBuildTrunc(c->builder, v.value, to, "trunc");
    }
    // int -> float
    else if (is_int_type(v.type)) {
        res_val = LLVMBuildSIToFP(c->builder, v.value, to, "sitofp");
    }
    // float -> float
    else if (is_float_type(target)) {
        res_val = widening ? LLVMBuildFPExt(c->builder, v.value, to, "fpext") : LLVMBuildFPTrunc(c->builder, v.value, to, "fptrunc");
    }
    // float -> int
    else {                              
        res_val = LLVMBuildFPToSI(c->builder, v.value, to, "fptosi");
    }
    return (struct codegen_val) {.value = res_val, .type = target};
}

static enum lex_type common_type(struct codegen_val l, struct codegen_val r) {
    if (l.type == LEX_STR_LIT) l.type = LEX_STR_TYPE;
    if (r.type == LEX_STR_LIT) r.type = LEX_STR_TYPE;
    if (l.type == r.type) return l.type;
    if (is_int_type(l.type) && is_int_type(r.type)) {
        if (LLVMIsAConstantInt(r.value) && !LLVMIsAConstantInt(l.value) && const_int_fits(r.value, l.type)) return l.type;
        if (LLVMIsAConstantInt(l.value) && !LLVMIsAConstantInt(r.value) && const_int_fits(l.value, r.type)) return r.type;
    }
    if (is_float_type(l.type) && is_float_type(r.type)) {
        if (LLVMIsAConstantFP(r.value) && !LLVMIsAConstantFP(l.value)) return l.type;
        if (LLVMIsAConstantFP(l.value) && !LLVMIsAConstantFP(r.value)) return r.type;
    }
    return type_rank(l.type) >= type_rank(r.type) ? l.type : r.type; // otherwise the wider one wins
}

// forward decl
static struct codegen_val codegen_node(struct codegen *c, struct ast_node *root_node);
static struct codegen_val codegen_expr_node(struct codegen *c, struct ast_node *node) {
    // operates on children. so, first check node->value/node->children existence
    if (node->value == NULL || node->children == NULL)
        return codegen_err(c, node->value, "incorrectly formed codegen node");
    
    enum lex_type operator = node->value->type;

    // unary
    if (node->children->length == 1) {
        struct codegen_val operand = codegen_node(c, &node->children->list[0]);        

        if (operand.value == NULL)
            return operand;
        
        if (operator == LEX_PLUS) {
            if (operand.type == LEX_STR_LIT || operand.type == LEX_STR_TYPE)
                return codegen_err(c, node->value, "cannot apply unary operator '+' to type str");
            return operand;
        }
        if (operator == LEX_MINUS) {
            // str case
            if (operand.type == LEX_STR_LIT || operand.type == LEX_STR_TYPE)
                return codegen_err(c, node->value, "cannot apply unary operator '-' to type str");

            LLVMValueRef res_val = (operand.type == LEX_F32 || operand.type == LEX_F64) 
                ? LLVMBuildFNeg(c->builder, operand.value, "fnegtmp")
                : LLVMBuildNeg(c->builder, operand.value, "inegtmp");
            return (struct codegen_val) {.value = res_val, .type = operand.type};
        }
        return codegen_err(c, node->value, "unsupported unary operator");
    }
    // binary
    if (node->children->length == 2) {
        struct codegen_val left_val = codegen_node(c, &node->children->list[0]);
        if (left_val.value == NULL) 
            return left_val;
        struct codegen_val right_val = codegen_node(c, &node->children->list[1]);
        if (right_val.value == NULL)
            return right_val;
        
        // conversions
        enum lex_type common = common_type(left_val, right_val);
        left_val = codegen_convert(c, left_val, common, node->value, false);
        if (left_val.value == NULL)
            return left_val;

        right_val = codegen_convert(c, right_val, common, node->value, false);
        if (right_val.value == NULL)
            return right_val;
        
        if (left_val.type != right_val.type)
            return codegen_err(c, node->value, "operand type mismatch");
        
        bool is_float = left_val.type == LEX_F32 || left_val.type == LEX_F64;
        LLVMValueRef res_val;

        // string type case
        if (left_val.type == LEX_STR_TYPE || left_val.type == LEX_STR_LIT) {
            if (operator != LEX_PLUS)
                return codegen_err(c, node->value, "cannot perform non-concatenation operation on str types");
            res_val = emit_str_concat(c, left_val.value, right_val.value);
            return (struct codegen_val) {.value = res_val, .type = left_val.type};
        }
        
        switch (operator) {
            case LEX_PLUS:
                res_val = is_float ? LLVMBuildFAdd(c->builder, left_val.value, right_val.value, "faddtmp") : LLVMBuildAdd(c->builder, left_val.value, right_val.value, "iaddtmp");
                break;
            case LEX_MINUS:
                res_val = is_float ? LLVMBuildFSub(c->builder, left_val.value, right_val.value, "fsubtmp") : LLVMBuildSub(c->builder, left_val.value, right_val.value, "isubtmp");
                break;
            case LEX_STAR:
                res_val = is_float ? LLVMBuildFMul(c->builder, left_val.value, right_val.value, "fmultmp") : LLVMBuildMul(c->builder, left_val.value, right_val.value, "imultmp");
                break;
            case LEX_SLASH:
                res_val = is_float ? LLVMBuildFDiv(c->builder, left_val.value, right_val.value, "fdivtmp") : LLVMBuildSDiv(c->builder, left_val.value, right_val.value, "idivtmp");
                break;
            case LEX_PERCENT:
                res_val = is_float ? LLVMBuildFRem(c->builder, left_val.value, right_val.value, "fmodtmp") : LLVMBuildSRem(c->builder, left_val.value, right_val.value, "imodtmp");
                break;
            default:
                return codegen_err(c, node->value, "unsupported binary operator");
        }

        return (struct codegen_val) {.value = res_val, .type = left_val.type};
    }
    return codegen_err(c, node->value, "unsupported amount of operators");
}

static struct codegen_val codegen_build_literal(struct codegen *c, struct ast_node *node) {
    const struct lex_token *token = node->value;
    if (token == NULL || token->start == NULL)
        return codegen_err(c, token, "missing literal token"); 
    
    // copy str value
    char *buffer = malloc(token->length + 1);
    if (buffer == NULL)
        return codegen_err(c, token, "malloc err in codegen");

    memcpy(buffer, token->start, token->length);
    buffer[token->length] = '\0';

    char* end_ptr = NULL;
    errno = 0;

    // always take longest, consider long long (i64)
    if (token->type == LEX_INT) {
        long long parsed_int = strtoll(buffer, &end_ptr, 10); // base 10, duh!!
        const bool bad = (errno == ERANGE || end_ptr != buffer + token->length || parsed_int < INT32_MIN || parsed_int > INT32_MAX);
        free(buffer);
        if (bad)
            return codegen_err(c, token, "invalid or out-of-bounds i32 literal");
        
        LLVMValueRef val = LLVMConstInt(LLVMInt32TypeInContext(c->ctx), parsed_int, 0);
        return (struct codegen_val) {.value = val, .type = LEX_I32};
    }
    if (token->type == LEX_FLOAT) {
        double parsed_float = strtod(buffer, &end_ptr); // literally can't bounds check
        const bool bad = (errno == ERANGE || end_ptr != buffer + token->length);
        free(buffer);
        if (bad)
            return codegen_err(c, token, "invalid or out-of-bounds f64 literal");
        
        LLVMValueRef val = LLVMConstReal(LLVMDoubleTypeInContext(c->ctx), parsed_float);
        return (struct codegen_val) {.value = val, .type = LEX_F64};
    }
    // this will consider a literal and give out the type it is
    // important: note: (soon) when vartable is implemented, ast should give str literals to the tree
    if (token->type == LEX_STR_LIT) {
        if (token->length < 2 || token->start[0] != '"' || token->start[token->length - 1] != '"')
            return codegen_err(c, token, "str literal malformed");
        // includes quotes
        const char *start_char = token->start + 1;
        const char *end_char = start_char + (token->length - 2); // -1 for extra byte, -1 for \"

        char *out = malloc((size_t) (end_char - start_char + 1));
        if (out == NULL)
            return codegen_err(c, token, "malloc err in codegen");
        
        char *dst = out; // pointer to modify chars of out
        while (start_char < end_char) {
            if (*start_char != '\\' || start_char + 1 == end_char) {
                *dst++ = *start_char++;
                continue;
            }
            start_char++; // consume '\\'
            switch (*start_char) {
                case 'n': *dst++ = '\n'; break;
                case 't': *dst++ = '\t'; break;
                case 'r': *dst++ = '\r'; break;
                case '\\': *dst++ = '\\'; break;
                case '"': *dst++ = '\"'; break;
                default:
                    free(out);
                    return codegen_err(c, token, "unsupported str escape sequence");
            }
            start_char++;
        }
        *dst = '\0';

        LLVMValueRef val = LLVMBuildGlobalStringPtr(c->builder, out, "str_lit");
        free(out);
        return (struct codegen_val) {.value = val, .type = LEX_STR_TYPE};
    }
    if (token->type == LEX_IDENTIFIER) {
        free(buffer);
        struct var_entry *var = lookup_table(c->scope, token->start, (int) token->length, true);
        if (var == NULL)
            return codegen_err(c, token, "variable undefined in this scope");
        LLVMValueRef val = var_read(c, c->scope, token->start, token->length);
        if (val == NULL)
            return codegen_err(c, token, "failed to load variable");
        return (struct codegen_val) {.value = val, .type = var->type};
    }
    
    free(buffer);
    return codegen_err(c, token, "unsupported literal token :(");
}

// [0] = <type>; [1] = <name>; [2] = <val>
static struct codegen_val codegen_var_decl(struct codegen *c, struct ast_node *node) {
    if (node->children == NULL || node->children->length < 3)
        return codegen_err(c, node->value, "incorrectly formed codegen node");

    const struct lex_token *var_type = node->children->list[0].value;
    const struct lex_token *var_name = node->children->list[1].value;
    if (var_type == NULL || var_name == NULL || var_name->start == NULL)
        return codegen_err(c, node->value, "missing variable type or name");

    struct codegen_val var_val = codegen_node(c, &node->children->list[2]);
    if (var_val.value == NULL || c->had_error)
        return var_val;
    
    // conversions
    var_val = codegen_convert(c, var_val, var_type->type, var_name, false);
    if (var_val.value == NULL)
        return var_val;

    LLVMTypeRef alloca_type = lex_type_to_llvm_type(c, var_type->type);
    if (alloca_type == NULL)
        return codegen_err(c, var_type, "unsupported variable type");

    LLVMValueRef current_func = LLVMGetBasicBlockParent(LLVMGetInsertBlock(c->builder));
    LLVMValueRef alloca_ptr = create_entry_block_alloca(
        c->ctx, current_func, alloca_type, var_name->start, (int)var_name->length
    );
    if (alloca_ptr == NULL)
        return codegen_err(c, var_name, "malloc failure creating alloca name");

    // // does var val match? today I learned about snprintf
    // if (var_val.type != var_type->type) {
    //     const char *lhs_type = lex_type_to_str(var_type->type);
    //     const char *rhs_type = lex_type_to_str(var_val.type);

    //     const char *format_str = "type '%s' cannot be assigned to variable of type '%s'";
    //     size_t len = snprintf(NULL, 0, format_str, rhs_type, lhs_type);
    //     char *out = malloc(len + 1);
    //     if (out != NULL)
    //         snprintf(out, len + 1, format_str, rhs_type, lhs_type);

    //     c->had_error = true;
    //     return codegen_err(c, var_name, out);
    // }
    
    int var_decl_exit = var_decl(
        c,
        alloca_ptr,
        c->scope,
        var_name->start,
        (int) var_name->length,
        var_type->type,
        var_val.value
    );

    if (var_decl_exit < 0)
        return codegen_err(c, var_name, "variable table full");
    if (var_decl_exit > 0) {
        // err msg already printed in variable.c
        c->had_error = true;
        return (struct codegen_val) {.value = NULL, .type = LEX_ERROR};
    }

    LLVMValueRef read_val = var_read(c, c->scope, var_name->start, (int)var_name->length);
    if (read_val == NULL) {
        c->had_error = true;
        return (struct codegen_val) {.value = NULL, .type = LEX_ERROR};
    }

    return (struct codegen_val) {.value = read_val, .type = var_type->type};
}

// this should switch based on the various ast_node root types.
// for example, consider AST_FUNC vs. AST_IF vs. AST_REP vs. ...
// note that AST_EXPR consider binary and unary cases, thus it does it inherently
static struct codegen_val codegen_node(struct codegen *c, struct ast_node *root_node) {
    // // DEBUG
    // print_ast_node((const struct ast_node *) root_node, 0);
    // printf("\n");

    switch (root_node->kind) {
        case AST_EXPR:
            return codegen_expr_node(c, root_node);
        case AST_LEAF:
            return codegen_build_literal(c, root_node);
        case AST_VAR_DECL:
            return codegen_var_decl(c, root_node);
    }
    return codegen_err(c, root_node->value, "unknown AST node kind");
}

bool codegen_module(struct ast_node_list *stmt_list, const char *file_name) {
    LLVMContextRef context = LLVMContextCreate();
    struct codegen c = {
        .ctx = context,
        .builder = LLVMCreateBuilderInContext(context),
        .module = LLVMModuleCreateWithNameInContext(file_name, context),
        .had_error = false,
        .scope = init_table(NULL),
        .printf_func = NULL,
        .printf_type = NULL,
        .i32_fmt = NULL,
        .i64_fmt = NULL,
        .f64_fmt = NULL,
        .str_fmt = NULL,
    };
    
    // llvm func
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(c.ctx);
    LLVMTypeRef main_type = LLVMFunctionType(i32_type, NULL, 0, 0);
    LLVMValueRef main_func = LLVMAddFunction(c.module, "main", main_type);
    LLVMBasicBlockRef main_entry = LLVMAppendBasicBlockInContext(c.ctx, main_func, "main_entry");
    LLVMPositionBuilderAtEnd(c.builder, main_entry);

    /*
    now, go through each given statement in the ast_node_list. the [current] functionality of elk states that
    code is compiled without the need for a 'main(...)' function of sorts (may not be safe lol, perhaps implement),
    so the code will simply output whatever is run globally.
    */
    for (size_t i = 0; i < stmt_list->length; i++) {
        // // DEBUG
        // printf("codegen_module(...): statement %d reached\n", (int) i);

        struct codegen_val stmt_val = codegen_node(&c, &stmt_list->list[i]);
        if (stmt_val.value == NULL || c.had_error)
            break;
        emit_print(&c, stmt_val);
    }

    LLVMBuildRet(c.builder, LLVMConstInt(i32_type, 0, 0)); // 0 is for a successful run output

    char *error_msg = NULL;
    bool ok = !c.had_error;

    if (ok && LLVMVerifyModule(c.module, LLVMReturnStatusAction, &error_msg) != 0) {
        fprintf(stderr, "LLVM module verification failure: %s\n", error_msg);
        ok = false;
    }
    LLVMDisposeMessage(error_msg);
    error_msg = NULL;
    if (ok && LLVMPrintModuleToFile(c.module, "output.ll", &error_msg) != 0) {
        fprintf(stderr, "LLVM print module failure: %s\n", error_msg);
        LLVMDisposeMessage(error_msg);
        ok = false;
    }

    LLVMDisposeBuilder(c.builder);
    LLVMDisposeModule(c.module);
    LLVMContextDispose(c.ctx);

    free_total_scope(c.scope);

    return ok;
}