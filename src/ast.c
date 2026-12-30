#include "ast.h"

#include <stdio.h>
#include <stdlib.h>

// more than this is way way too much
#define MIN_AST_LIST_CAPACITY 8

// used in parse.c
// this is for proper mem alloc
struct ast_node_list *create_ast_node_list(void) {
	struct ast_node_list *list = calloc(1, sizeof(*list));
	if (list == NULL) {
		fprintf(stderr, "err: calloc failure in ast node list\n");
		exit(EXIT_FAILURE);
	}
	return list;
}

struct ast_node *make_ast_node(enum ast_kind kind, const struct lex_token *value) {
	struct ast_node *node = calloc(1, sizeof(*node));
	if (node == NULL) {
		fprintf(stderr, "err: calloc failure in ast node\n");
		exit(EXIT_FAILURE);
	}
	node->kind = kind;
	node->value = value;
	return node;
}

void add_ast_child(struct ast_node *parent_node, struct ast_node *child_node) {
	if (parent_node->children == NULL)
	parent_node->children = create_ast_node_list();

	append_ast_node(parent_node->children, child_node);
	free(child_node);  // because parent_node->children now owns child_node, free
						// the original owner
}

void append_ast_node(struct ast_node_list *list, struct ast_node *node) {
	if (list->length == list->capacity) {
		size_t new_capacity = list->capacity == 0 ? MIN_AST_LIST_CAPACITY : 2  *list->capacity;
		struct ast_node *new_list =	realloc(list->list, new_capacity  *sizeof(struct ast_node));
		if (new_list == NULL) {
			fprintf(stderr, "err: realloc failure in ast node list\n");
			free(list->list);
			exit(EXIT_FAILURE);
		}

		list->list = new_list;
		list->capacity = new_capacity;
	}
	list->list[list->length++] = *node;
}

// memory stuff
static void destroy_ast_node(struct ast_node *node) {
	if (node == NULL) return;

	switch (node->kind) {
		case AST_LEAF:
			break;
		default:
			free_ast_list(node->children);
			node->children = NULL;
			break;
	}
}

void free_ast_node(struct ast_node *node) {
	if (node == NULL) return;
	destroy_ast_node(node);
	free(node);
}

void free_ast_list(struct ast_node_list *list) {
	if (list == NULL) return;

	for (size_t i = 0; i < list->length; i++) destroy_ast_node(&list->list[i]);

	free(list->list);
	free(list);
}

// void free_ast_node(struct ast_node *node) {
//     if (node == NULL) return;

//     switch (node->kind) {
//     case AST_INT_LIT:
//     case AST_FLOAT_LIT:
//         // note: free(node->value) here only if the ast owns the token memory
//         break;
//     case AST_BINARY:
//     case AST_UNARY:
//         free_ast_list(node->children);
//         break;
//     }
//     // destroy_ast_node(node);

//     free(node);
// }

// void free_ast_list(struct ast_node_list *list) {
//   if (list == NULL) return;

//   for (size_t i = 0; i < list->length; i++)
//     free_ast_node(&list->list[i]);

//   free(list->list);
//   free(list);
// }

// note: leave as static for now, [may?] be useful later

static const char *ast_node_to_str(const struct ast_node *node) {
	switch (node->kind) {
		case AST_LEAF:
			return "AST_LEAF";
		case AST_EXPR:
			return "AST_EXPR";
		case AST_VAR_DECL:
			return "AST_VAR_DECL";
		// case AST_VAR_READ:
		// 	return "AST_VAR_READ";
		case AST_FUNC_DECL:
			return "AST_FUNC_DECL";
		case AST_FUNC_CALL:
			return "AST_FUNC_CALL";
		case AST_ASSIGN:
			return "AST_ASSIGN";
		case AST_RET:
			return "AST_RET";
		case AST_IF:
			return "AST_IF";
		case AST_REP:
			return "AST_REP";
		default:
			return "AST_UNKNOWN";
	}
}

// forward decl for print_ast_node
static void print_ast_list_indented(const struct ast_node_list *list,
                                    int depth);

void print_ast_node(const struct ast_node *node, int depth) {
	if (node == NULL) return;

	// print indent (\t spaces per level)
	for (int i = 0; i < depth; i++) printf("\t");

	const char *node_kind = ast_node_to_str(node);

	int len = (node->value && node->value->start) ? (int)node->value->length : 4;
	const char *token_str =
      (node->value && node->value->start) ? node->value->start : "null";

	switch (node->kind) {
		case AST_LEAF:
			printf("[ %10s | %10.*s ]\n", node_kind, len, token_str);
			break;
		default:
			printf("[ %10s | %10.*s ]\n", node_kind, len, token_str);
			print_ast_list_indented(node->children, depth + 1);
			break;
  }
}

static void print_ast_list_indented(const struct ast_node_list *list,
                                    int depth) {
	if (list == NULL) return;

	for (size_t i = 0; i < list->length; i++)
		print_ast_node(&list->list[i], depth);
}

void dump_ast_node_list(struct ast_node_list *list) {
	print_ast_list_indented(list, 0);
}