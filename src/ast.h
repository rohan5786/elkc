// header for ast funcs/defns.

#ifndef AST_H
#define AST_H

#include "lex.h"

// enum elk_type {
//     TYPE_I8, TYPE_I16, TYPE_I32, TYPE_I64,
//     TYPE_F32, TYPE_F64,
//     TYPE_UNKOWN,
// };

// unfortunately, I think this needs to be split into leaf and non-leaf cases, or include 'expr', 'if', 'func', ...

enum ast_kind {
  // AST_STMT, // lhs = rhs;
  AST_EXPR,
  AST_LEAF,
  AST_VAR_DECL,
  // AST_VAR_READ,
  AST_FUNC_DECL,
  AST_FUNC_CALL,
  AST_ASSIGN,
  AST_RET,
  AST_IF,
  AST_REP,
  // doesn't work :(
  // AST_INT_LIT,
  // AST_FLOAT_LIT,
  // AST_UNARY,
  // AST_BINARY,
  // AST_CAST,
};

// ok, so my thoughts are that any ast_node should contain: its value, its
// children (?), its type (how to deal with children) its value is exactly one:
// i) a list of children; ii) token to pass
struct ast_node {
  union {
    struct ast_node_list* children;  // iff ! a leaf node
  };
  const struct lex_token* value;
  enum ast_kind kind;
};

struct ast_node_list {
  struct ast_node* list;
  size_t length;
  size_t capacity;
};

struct ast_node_list* create_ast_node_list(void);

// two methods for creating, then adding children
struct ast_node* make_ast_node(enum ast_kind kind,
                               const struct lex_token* value);
void add_ast_child(struct ast_node* parent_node, struct ast_node* child_node);

void append_ast_node(struct ast_node_list* list, struct ast_node* node);

void free_ast_node(struct ast_node* node);
void free_ast_list(struct ast_node_list* list);

void dump_ast_node_list(struct ast_node_list* list);

// DEBUG
void print_ast_node(const struct ast_node* node, int depth);

#endif