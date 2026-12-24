# elkc
compiler with LLVM backend for custom programming language. (syntax defined by `elk-lang` (interpreter), but more formal notes here)

i am not exactly sure how to get the compiler to get past syntax errors yet (i think you need a helper to very basically push until the next semicolon to find 'end of statement'); for now, a program will parse indefinitely upon syntax err
    - ok, it looks like I am correct (chapter 4 describes this 'panic-mode recovery' process)
see Makefile for build/run instructions

## muy helpful (conceptual background and source of information)
https://faculty.sist.shanghaitech.edu.cn/faculty/songfu/cav/Dragon-book.pdf

## grammar

> current status: the *implemented* sections match `lex.c` / `parse.c` / `codegen.c` as of now; the *planned* sections are placeholders (will be replaced with syntax from `elk-lang`)

### notation

`rule -> ...` defines a rule; `|` is alternation, `( )` groups, `*` is zero-or-more, `+` is one-or-more, `?` is optional; `"x"` is a literal token; `UPPERCASE` names a token class from `lex.h`

## implemented

### lexical grammar

```
INT      -> digit+
FLOAT    -> digit+ "." digit+          (* a digit must follow the "." *)
STRING   -> '"' ( any-char-except-quote-newline | escape )* '"'
escape   -> "\n" | "\t" | "\r" | "\\" | "\""
IDENT    -> ( letter | "_" ) ( letter | digit | "_" )*
```

- whitespace (space, `\t`, `\r`, `\v`, `\f`, `\n`) separates tokens and is otherwise ignored (`\n` increments the line counter)
- negative numbers are not literals (unary `-`)
- keywords: `if else rep ret i8 i16 i32 i64 f32 f64 str`
- lexical errors become `LEX_ERROR` tokens (stray character, unterminated string)
- comments are *not* lexed/supported yet (notation: `//`)

### token groups

| Group | Tokens | Lexed | Parsed |
|---|---|---|---|
| delimiters | `( ) { } [ ] , . ;` | yes | `( ) ;` only |
| arithmetic | `+ - * / %` | yes | yes |
| comparison | `! != = == > >= < <=` | yes | no |
| logical / bitwise | `&& & \|\| \| ^` | yes | no |
| control keywords | `if else rep ret` | yes | no |
| type keywords | `i8 i16 i32 i64 f32 f64 str` | yes | no |
| literals | `INT FLOAT STRING` | yes | yes |
| identifiers | `IDENT` | yes | no |

### syntax grammar

```
program        -> statement* EOF
statement      -> expression ";"
expression     -> additive
additive       -> multiplicative ( ( "+" | "-" ) multiplicative )*
multiplicative -> unary ( ( "*" | "/" | "%" ) unary )*
unary          -> ( "-" | "+" ) unary | primary
primary        -> INT | FLOAT | STRING | "(" expression ")"
```

### precedence and associativity (loosest to tightest)

| level | operators | associativity |
|---|---|---|
| 1 | `+` `-` (binary) | left |
| 2 | `*` `/` `%` | left |
| 3 | `-` `+` (unary prefix) | right |
| 4 | literals, `( )` | n/a |

### static semantics (codegen)

| rule | behavior |
|---|---|
| literal types | `INT` is `i32` (error if outside the i32 range), `FLOAT` is `f64`, `STRING` is `str` |
| binary operators | both operands must have the same type (implicit conversion is not defined yet) |
| `/` and `%` on ints | signed division and remainder (`sdiv`, `srem`) |
| `%` on floats | `frem` |
| `str + str` | concatenation (allocates a new string) |
| any other operator on `str` | error |
| unary `+` / `-` | numeric types only |
| output | (*temporary*) every expression statement prints its value (to-remove when `print` is defined) |

### error recovery

'panic mode': after a syntax error, the parser skips tokens until just past the next `;`, or until a token that likely begins a statement (`if rep ret i8 i16 i32 i64 f32 f64 str`)