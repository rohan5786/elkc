#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#include "parse.h"

#include "lex.h"
#include "ast.h"

// mimick elk-lang recursive descent

// helpers
static void err_msg(struct parser *p, const struct lex_token *token, const char *msg) {
    p->had_error = true;
    if (token != NULL)
        fprintf(stderr, "[line %d] syntax err: %s (got '%.*s')\n", token->line, msg, (int) token->length, token->start);
    else
        fprintf(stderr, "syntax err: %s (unexpected end of input)\n", msg);
}

static const struct lex_token *peek_token(const struct parser *p) {
    if (p->pos >= p->list->length)
        return NULL;

    return &p->list->list[p->pos];
}

static bool reached_end(const struct parser *p) {
    const struct lex_token *token = peek_token(p);
    return token == NULL || token->type == LEX_EOF;
}

// equivalent of match_then_next(...)
static bool match_lex_type(struct parser *p, enum lex_type type) {
    const struct lex_token *token = peek_token(p);
    if (token == NULL || token->type != type)
        return false;
    
    p->pos++;
    return true;
}

static bool is_var_type(enum lex_type type) { return type >= LEX_I8 && type <= LEX_STR_TYPE; }
static bool is_func_type(enum lex_type type) { return is_var_type(type) || type == LEX_VOID; }
static struct ast_node *parse_statement(struct parser *p);

static struct ast_node *binary_ast_node(const struct lex_token *operator, struct ast_node *left_node, struct ast_node *right_node) {
    struct ast_node *operator_node = make_ast_node(AST_EXPR, operator);
    add_ast_child(operator_node, left_node);
    add_ast_child(operator_node, right_node);
    return operator_node;
}

static void panic_mode_recovery(struct parser *p, size_t stmt_start_index, const bool func_stop) {
    if (func_stop && peek_token(p) != NULL && peek_token(p)->type == LEX_RIGHT_BRACE)
        return;
    
    // iff didn't advance past stmt start token, skip first
    if (p->pos == stmt_start_index && !reached_end(p))
        p->pos++;
    
    while (!reached_end(p)) {
        if (p->pos > 0 && p->list->list[p->pos - 1].type == LEX_SEMICOLON)
            break;
        
        const struct lex_token *cur = peek_token(p);
        if (cur == NULL || is_func_type(cur->type))
            return;
        switch (cur->type) {
            case LEX_RIGHT_BRACE:
                if (func_stop) return;
            case LEX_IF:
            case LEX_ELSE:
            case LEX_REP:
                return;
            default:
                break;
        }
        p->pos++;
    }
}

// forward decl
static struct ast_node *parse_expression(struct parser *p);

// this is only called in parse_primary when p->pos is at the name
static struct ast_node *parse_func_call(struct parser *p) {
    struct ast_node *node = make_ast_node(AST_FUNC_CALL, &p->list->list[p->pos - 1]);
    p->pos++; // past LEX_LEFT_PAREN which is lar checked

    while (peek_token(p) != NULL && peek_token(p)->type != LEX_RIGHT_PAREN && peek_token(p)->type != LEX_EOF) {
        struct ast_node *param = parse_expression(p);
        if (param == NULL) {
            free_ast_node(node);
            return NULL;
        }
        add_ast_child(node, param);

        const struct lex_token *next = peek_token(p);
        if (next == NULL || next->type == LEX_RIGHT_PAREN || next->type == LEX_EOF)
            break;
        if (!match_lex_type(p, LEX_COMMA)) {
            err_msg(p, next, "expected ',' or ')' in argument list");
            free_ast_node(node);
            return NULL;
        }
        next = peek_token(p);
        if (next != NULL && next->type == LEX_RIGHT_PAREN) {
            err_msg(p, next, "unexpected trailing ',' in argument list");
            free_ast_node(node);
            return NULL;
        }   
    }

    if (!match_lex_type(p, LEX_RIGHT_PAREN)) {
        err_msg(p, peek_token(p), "expected ')");
        free_ast_node(node);
        return NULL;
    }

    return node;
}

// descent
// ok, so my thoughts on structure of descent are:
// statement --> expression --> additive|multiplicative|unary|primary

static struct ast_node *parse_primary(struct parser *p) {
    const struct lex_token *cur_token = peek_token(p);

    if (cur_token == NULL || cur_token->type == LEX_EOF) {
        err_msg(p, cur_token, "expected expression");
        return NULL;
    }

    // numbers + str support
    if (cur_token->type == LEX_INT || cur_token->type == LEX_FLOAT || cur_token->type == LEX_STR_LIT) {
        if (!reached_end(p)) p->pos++;
        return make_ast_node(AST_LEAF, cur_token);
    }
    
    if (cur_token->type == LEX_IDENTIFIER) {
        if (!reached_end(p))
            p->pos++;
        const bool is_func = peek_token(p) != NULL && peek_token(p)->type == LEX_LEFT_PAREN;
        return is_func ? parse_func_call(p) : make_ast_node(AST_LEAF, cur_token);
    }

    // parentheses
    if (cur_token->type == LEX_LEFT_PAREN) {
        if (!reached_end(p)) p->pos++;
        
        struct ast_node *inner_expr = parse_expression(p);
        if (inner_expr == NULL)
            return NULL;

        if (!match_lex_type(p, LEX_RIGHT_PAREN)) {
            err_msg(p, peek_token(p), "expected ')'");
            free_ast_node(inner_expr);
            return NULL;
        }

        return inner_expr;
    }

    err_msg(p, cur_token, "couldn't parse expression");
    return NULL;
}

static struct ast_node *parse_unary(struct parser *p) {
    const struct lex_token *operator = peek_token(p);
    if (operator != NULL && (operator->type == LEX_MINUS || operator->type == LEX_PLUS)) {
        if (!reached_end(p)) p->pos++;
        
        // notice that recursion here allows for any n minuses/pluses...
        struct ast_node *operand = parse_unary(p);
        if (operand == NULL)
            return NULL;
        
        struct ast_node *node = make_ast_node(AST_EXPR, operator);
        add_ast_child(node, operand);
        return node;
    }
    return parse_primary(p);
}

static struct ast_node *parse_multiplicative(struct parser *p) {
    struct ast_node *left_node = parse_unary(p);
    if (left_node == NULL)
        return NULL;
    
    while (!reached_end(p)) {
        const struct lex_token *operator = peek_token(p);
        if (operator->type != LEX_STAR && operator->type != LEX_SLASH && operator->type != LEX_PERCENT)
            break;

        if (!reached_end(p)) p->pos++;
        
        struct ast_node *right_node = parse_unary(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(operator, left_node, right_node);
    }
    return left_node;
}

static struct ast_node *parse_additive(struct parser *p) {
    struct ast_node *left_node = parse_multiplicative(p);
    if (left_node == NULL)
        return NULL;
    
    while (!reached_end(p)) {
        // look for +/- symbols. if there are none, break; else, look for the right node and make the node
        const struct lex_token *operator = peek_token(p);
        if (operator->type != LEX_PLUS && operator->type != LEX_MINUS)
            break;
        
        if (!reached_end(p)) p->pos++;

        // look for right node
        struct ast_node *right_node = parse_multiplicative(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(operator, left_node, right_node); // left becomes the root/operator node
    }

    return left_node;
}

static struct ast_node *parse_comparison(struct parser *p) {
    struct ast_node *left_node = parse_additive(p);
    if (left_node == NULL)
        return NULL;

    while (!reached_end(p)) {
        const struct lex_token *op = peek_token(p);
        if (op->type != LEX_LESS && op->type != LEX_LESS_EQUAL && op->type != LEX_GREATER && op->type != LEX_GREATER_EQUAL)
            break;

        if (!reached_end(p)) p->pos++;
        struct ast_node *right_node = parse_additive(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(op, left_node, right_node);
    }
    return left_node;
}

static struct ast_node *parse_equality(struct parser *p) {
    struct ast_node *left_node = parse_comparison(p);
    if (left_node == NULL)
        return NULL;

    while (!reached_end(p)) {
        const struct lex_token *op = peek_token(p);
        if (op->type != LEX_EQUAL_EQUAL && op->type != LEX_BANG_EQUAL)
            break;

        if (!reached_end(p)) p->pos++;
        struct ast_node *right_node = parse_comparison(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(op, left_node, right_node);
    }
    return left_node;
}

static struct ast_node *parse_logical_and(struct parser *p) {
    struct ast_node *left_node = parse_equality(p);
    if (left_node == NULL)
        return NULL;

    while (!reached_end(p)) {
        const struct lex_token *op = peek_token(p);
        if (op->type != LEX_AND_AND)
            break;

        if (!reached_end(p)) p->pos++;
        struct ast_node *right_node = parse_equality(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(op, left_node, right_node);
    }
    return left_node;
}

static struct ast_node *parse_logical_or(struct parser *p) {
    struct ast_node *left_node = parse_logical_and(p);
    if (left_node == NULL)
        return NULL;

    while (!reached_end(p)) {
        const struct lex_token *op = peek_token(p);
        if (op->type != LEX_OR_OR)
            break;

        if (!reached_end(p)) p->pos++;
        struct ast_node *right_node = parse_logical_and(p);
        if (right_node == NULL) {
            free_ast_node(left_node);
            return NULL;
        }
        left_node = binary_ast_node(op, left_node, right_node);
    }
    return left_node;
}

static struct ast_node *parse_expression(struct parser *p) {
    return parse_logical_or(p);
}


static struct ast_node *var_declaration(struct parser *p) {
    const struct lex_token *var_type = &p->list->list[p->pos++];

    // i think NULL works? since its value isn't being accessed only its children
    struct ast_node *node = make_ast_node(AST_VAR_DECL, NULL); 

    // so, the order of intake is <type> <name> [equals, omited] <value>
    // ==> the ast_node_list order is <type> <name> <value> nodes

    struct ast_node *var_type_node = make_ast_node(AST_LEAF, var_type);
    add_ast_child(node, var_type_node);

    const struct lex_token *var_name = peek_token(p);
    if (!match_lex_type(p, LEX_IDENTIFIER)) {
        err_msg(p, var_name, "expected variable identifier");
        return NULL;
    }
    
    struct ast_node *var_name_node = make_ast_node(AST_LEAF, var_name);
    add_ast_child(node, var_name_node);

    if (!match_lex_type(p, LEX_EQUAL)) {
        err_msg(p, peek_token(p), "expected '=' for assignment");
        return NULL;
    }
    struct ast_node *var_val_node = parse_expression(p); // rhs
    if (var_val_node == NULL) {
        err_msg(p, peek_token(p), "couldn't parse expression");
        return NULL;
    }
    add_ast_child(node, var_val_node);

    return node;
}

// [0] = <ret_type>; [1] = <name>; [2] = <params_node>; [3] = <value>
static struct ast_node *func_declaration(struct parser *p) {
    const struct lex_token *ret_type = &p->list->list[p->pos++];

    struct ast_node *node = make_ast_node(AST_FUNC_DECL, NULL);

    struct ast_node *ret_type_node = make_ast_node(AST_LEAF, ret_type);
    add_ast_child(node, ret_type_node);

    const struct lex_token *func_name = peek_token(p);
    if (!match_lex_type(p, LEX_IDENTIFIER)) {
        err_msg(p, func_name, "expected function identifier");
        free_ast_node(node);
        return NULL;
    }
    struct ast_node *func_name_node = make_ast_node(AST_LEAF, func_name);
    add_ast_child(node, func_name_node);

    if (!match_lex_type(p, LEX_LEFT_PAREN)) {
        err_msg(p, peek_token(p), "expected '('");
        free_ast_node(node);
        return NULL;
    }
    
    // only AST_EXPR bc children are the only thing checked
    struct ast_node *params_node = make_ast_node(AST_EXPR, NULL);
    while (peek_token(p)->type != LEX_RIGHT_PAREN && peek_token(p)->type != LEX_EOF) {
        const struct lex_token *p_type = peek_token(p);
        if (!is_var_type(p_type->type)) {
            err_msg(p, p_type, "invalid parameter type");
            free_ast_node(params_node);
            free_ast_node(node);
            return NULL;
        }
        p->pos++; // consume type

        const struct lex_token *p_name = peek_token(p);
        if (!match_lex_type(p, LEX_IDENTIFIER)) {
            err_msg(p, p_name, "expected parameter identifier");
            free_ast_node(params_node);
            free_ast_node(node);
            return NULL;
        }
        
        struct ast_node *p_type_node = make_ast_node(AST_LEAF, p_type);
        struct ast_node *p_name_node = make_ast_node(AST_LEAF, p_name);
        add_ast_child(params_node, p_type_node);
        add_ast_child(params_node, p_name_node);

        if (peek_token(p)->type == LEX_RIGHT_PAREN || peek_token(p)->type == LEX_EOF)
            break;
        
        // comma
        if (!match_lex_type(p, LEX_COMMA)) {
            err_msg(p, peek_token(p), "expected ',' or ')' after parameter");
            free_ast_node(params_node);
            free_ast_node(node);
            return NULL;
        }
        // having (<...>,) is fine, final trailing comma is ignored
    }

    if (peek_token(p)->type == LEX_EOF) {
        err_msg(p, peek_token(p), "incomplete function parameter list declaration");
        free_ast_node(params_node);
        free_ast_node(node);
        return NULL;
    }
    if (!match_lex_type(p, LEX_RIGHT_PAREN)) {
        err_msg(p, peek_token(p), "expected ')'");
        free_ast_node(params_node);
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, params_node);

    // func stmts
    if (!match_lex_type(p, LEX_LEFT_BRACE)) {
        err_msg(p, peek_token(p), "expected '{'");
        free_ast_node(node);
        return NULL;
    }

    struct ast_node *stmts_node = make_ast_node(AST_EXPR, NULL);
    while (!reached_end(p) && peek_token(p)->type != LEX_RIGHT_BRACE) {
        size_t stmt_start_index = p->pos;
        struct ast_node *func_stmt = parse_statement(p);
        if (func_stmt == NULL) {
            // must stop at '}'
            panic_mode_recovery(p, stmt_start_index, true);
            continue;
        }
        
        add_ast_child(stmts_node, func_stmt);
    }

    if (!match_lex_type(p, LEX_RIGHT_BRACE)) {
        err_msg(p, peek_token(p), "expected '}'");
        free_ast_node(stmts_node);
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, stmts_node);

    return node;
}

// min length: var [decl]: <var_type> <identifier> <equals> <literal> <s.c.>
// so 6 with EOF
static bool is_var_form(struct parser *p) {
    // cannot be a var
    if (p->pos + 5 >= p->list->length)
        return false;
    const bool var_type_ok = is_var_type(peek_token(p)->type);
    const bool sequence_ok = p->list->list[p->pos + 1].type == LEX_IDENTIFIER && p->list->list[p->pos + 2].type == LEX_EQUAL;
    return var_type_ok && sequence_ok;
}

// min length: func [decl]: <ret_type> <identifier> <left_paren> <right_paren> <left_brace> <right_brace> <s.c.>
// so 8 with EOF
static bool is_func_form(struct parser *p) {
    // cannot be a func
    if (p->pos + 7 >= p->list->length)
        return false;
    const bool func_type_ok = is_func_type(peek_token(p)->type);
    const bool sequence_ok = p->list->list[p->pos + 1].type == LEX_IDENTIFIER && p->list->list[p->pos + 2].type == LEX_LEFT_PAREN;
    return func_type_ok && sequence_ok;
}

// min length: <identifier> <equals> <single_token> <s.c.>; 5 with EOF
static bool is_assign_form(struct parser *p) {
    if (p->pos + 4 >= p->list->length)
        return false;
    
    const bool identifier_ok = peek_token(p)->type == LEX_IDENTIFIER;
    const bool equal_ok = p->list->list[p->pos + 1].type == LEX_EQUAL;
    if (!identifier_ok && equal_ok) {
        err_msg(p, peek_token(p), "invalid assignment target, expected identifier");
        return false;
    }
    return identifier_ok && equal_ok;
}

static struct ast_node *assign_stmt(struct parser *p) {
    const struct lex_token *name = peek_token(p);
    p->pos += 2; // skip equals!
    struct ast_node *node = make_ast_node(AST_ASSIGN, name);
    if (node == NULL)
        return NULL;
    
    struct ast_node *rhs = parse_expression(p);
    if (rhs == NULL) {
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, rhs);
    return node;
}

static struct ast_node *ret_stmt(struct parser *p) {
    struct ast_node *node = make_ast_node(AST_RET, &p->list->list[p->pos - 1]);
    const struct lex_token *next = peek_token(p);
    // 'ret;' works
    if (next != NULL && next->type != LEX_SEMICOLON && next->type != LEX_RIGHT_BRACE && next->type != LEX_EOF) {
        struct ast_node *ret_expr = parse_expression(p);
        if (ret_expr == NULL) {
            free_ast_node(ret_expr);
            return NULL;
        }
        add_ast_child(node, ret_expr);
    }

    return node;
}

static struct ast_node *if_stmt(struct parser *p) {
    if (!match_lex_type(p, LEX_LEFT_PAREN)) {
        err_msg(p, peek_token(p), "expected '('");
        return NULL;
    }
    struct ast_node *node = make_ast_node(AST_IF, &p->list->list[p->pos - 2]);
    struct ast_node *eval = parse_expression(p);
    if (eval == NULL) {
        err_msg(p, peek_token(p), "couldn't parse if statement condition");
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, eval);
    if (!match_lex_type(p, LEX_RIGHT_PAREN)) {
        err_msg(p, peek_token(p), "expected ')'");
        free_ast_node(node);
        return NULL;
    }
    if (!match_lex_type(p, LEX_LEFT_BRACE)) {
        err_msg(p, peek_token(p), "expected '{'");
        free_ast_node(node);
        return NULL;
    }

    struct ast_node *stmts_node = make_ast_node(AST_EXPR, NULL);
    while (!reached_end(p) && peek_token(p)->type != LEX_RIGHT_BRACE) {
        size_t stmt_start_index = p->pos;
        struct ast_node *if_stmt = parse_statement(p);
        if (if_stmt == NULL) {
            // must stop at '}'
            panic_mode_recovery(p, stmt_start_index, true);
            continue;
        }
        add_ast_child(stmts_node, if_stmt);
    }

    if (!match_lex_type(p, LEX_RIGHT_BRACE)) {
        err_msg(p, peek_token(p), "expected '}'");
        free_ast_node(stmts_node);
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, stmts_node);
    // else case, pretend it DNE for now!

    return node;
}

static struct ast_node *rep_stmt(struct parser *p) {
    if (!match_lex_type(p, LEX_LEFT_PAREN)) {
        err_msg(p, peek_token(p), "expected '('");
        return NULL;
    }
    struct ast_node *node = make_ast_node(AST_REP, &p->list->list[p->pos - 2]);
    struct ast_node *condition = parse_expression(p);
    if (condition == NULL) {
        err_msg(p, peek_token(p), "couldn't parse rep statement condition");
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, condition);

    if (!match_lex_type(p, LEX_RIGHT_PAREN)) {
        err_msg(p, peek_token(p), "expected ')'");
        free_ast_node(node);
        return NULL;
    }

    if (!match_lex_type(p, LEX_LEFT_BRACE)) {
        err_msg(p, peek_token(p), "expected '{'");
        free_ast_node(node);
        return NULL;
    }

    struct ast_node *stmts_node = make_ast_node(AST_EXPR, NULL);
    while (!reached_end(p) && peek_token(p)->type != LEX_RIGHT_BRACE) {
        size_t stmt_start_index = p->pos;
        struct ast_node *rep_stmt = parse_statement(p);
        if (rep_stmt == NULL) {
            // must stop at '}'
            panic_mode_recovery(p, stmt_start_index, true);
            continue;
        }
        add_ast_child(stmts_node, rep_stmt);
    }

    if (!match_lex_type(p, LEX_RIGHT_BRACE)) {
        err_msg(p, peek_token(p), "expected '}'");
        free_ast_node(stmts_node);
        free_ast_node(node);
        return NULL;
    }
    add_ast_child(node, stmts_node);

    return node;
}

static struct ast_node *parse_statement(struct parser *p) {
    struct ast_node *stmt;
    const struct lex_token *first_token = peek_token(p);

    // fix needed: check following tokens,
    // var [decl]: <var_type> <identifier> <equals> ...
    // func [decl]: <ret_type> <identifier> <left_paren> ...
    if (is_func_form(p)) {
        stmt = func_declaration(p);
    }
    else if (is_var_form(p)) {
        stmt = var_declaration(p);
    }
    else if (is_assign_form(p)) {
        stmt = assign_stmt(p);
    }
    else if (match_lex_type(p, LEX_IF)) {
        stmt = if_stmt(p);
    }
    else if (match_lex_type(p, LEX_REP)) {
        stmt = rep_stmt(p);
    }
    else if (match_lex_type(p, LEX_RET)) {
        stmt = ret_stmt(p);
    }
    else {
        stmt = parse_expression(p);
    }
    if (stmt == NULL) {
        err_msg(p, first_token, "couldn't parse statement");
        return NULL;
    }

    // equivalent of 'finish(...)'
    if (!match_lex_type(p, LEX_SEMICOLON)) {
        err_msg(p, peek_token(p), "expected ';'");
        free_ast_node(stmt);
        return NULL;
    }

    return stmt;
}

struct ast_node_list *parse(const struct lex_token_list *token_list) {
    struct parser p = {
        .list = token_list,
        .pos = 0,
        .had_error = false,
    };
    struct ast_node_list *node_list = create_ast_node_list();
    
    while (!reached_end(&p)) {
        size_t stmt_start_index = p.pos;
        struct ast_node *statement = parse_statement(&p);

        if (statement == NULL) {
            panic_mode_recovery(&p, stmt_start_index, false);
            continue;
        }
        append_ast_node(node_list, statement);
        free(statement); // make sure the children stay in the list
    }

    if (p.had_error) {
        free_ast_list(node_list);
        return NULL;
    }

    return node_list;
}