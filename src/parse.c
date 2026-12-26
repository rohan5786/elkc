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

static struct ast_node *binary_ast_node(const struct lex_token *operator, struct ast_node *left_node, struct ast_node *right_node) {
    struct ast_node *operator_node = make_ast_node(AST_EXPR, operator);
    add_ast_child(operator_node, left_node);
    add_ast_child(operator_node, right_node);
    return operator_node;
}

static void panic_mode_recovery(struct parser *p) {
    if (!reached_end(p))
        p->pos++;
    
    while (!reached_end(p)) {
        if (p->pos > 0 && p->list->list[p->pos - 1].type == LEX_SEMICOLON)
            return;
    
        const struct lex_token *token = peek_token(p);
        if (token == NULL) 
            return;
        
        switch (token->type) {
            case LEX_IF:
            case LEX_REP:
            case LEX_RET:
            case LEX_I8:
            case LEX_I16:
            case LEX_I32:
            case LEX_I64:
            case LEX_F32:
            case LEX_F64:
            case LEX_STR_TYPE:
                return;
            default:
                break;
        }

        p->pos++;
    }
}

// descent
// ok, so my thoughts on structure of descent are:
// statement --> expression --> additive|multiplicative|unary|primary

// forward decl
static struct ast_node *parse_expression(struct parser *p);
static struct ast_node *parse_primary(struct parser *p) {
    const struct lex_token *cur_token = peek_token(p);

    if (cur_token == NULL || cur_token->type == LEX_EOF) {
        err_msg(p, cur_token, "expected expression");
        return NULL;
    }

    // numbers + str support
    if (cur_token->type == LEX_INT || cur_token->type == LEX_FLOAT || cur_token->type == LEX_STR_LIT || cur_token->type == LEX_IDENTIFIER) {
        if (!reached_end(p)) p->pos++;
        return make_ast_node(AST_LEAF, cur_token);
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

    err_msg(p, cur_token, "could not parse expression");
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

static struct ast_node *parse_expression(struct parser *p) {
    // note: at the moment we will go directly to eval of arithmetic exp
    return parse_additive(p);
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
        err_msg(p, var_name, "expected identifier");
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

// [30, 36]
static bool is_type(enum lex_type type) { return type >= LEX_I8 && type <= LEX_STR_TYPE; }

static struct ast_node *parse_statement(struct parser *p) {
    // var decl is the new first!
    struct ast_node *stmt;
    const struct lex_token *first_token = peek_token(p);
    if (is_type(peek_token(p)->type)) {
        // // DEBUG
        // printf("parse_statement(...): a statement is entering var_decl\n");

        stmt = var_declaration(p);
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
        struct ast_node *statement = parse_statement(&p);

        if (!statement) {
            panic_mode_recovery(&p);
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