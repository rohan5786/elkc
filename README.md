# elkc

a compiler for *Elk*, a custom programming language I designed in C that emits (targets) LLVM IR.
> *status*: (basic) but functioning: arithmetic, strings, variables, functions, and \[basic\] control flow work.

### background
the language started as an interpreter ([elk-lang](https://github.com/rohan5786/elk-lang)); `elkc` is the i) actually functioning; ii) (hopefully) much more robust, compiled version of it.
the interpreter grew organically, and its memory behavior (what lives on the stack, what lives on the heap, when things are freed) ended up very implicit. with the design of this compiler, those semantics should explicit and purposeful. 
regarding LLVM: targetting LLVM IR gives a typed target for said explicit reasoning.

### source of info
my knowledge is gathered from the *Dragon Book* (Aho, Lam, Sethi, Ullman, *Compilers: Principles, Techniques, and Tools*, 2nd ed.), at https://faculty.sist.shanghaitech.edu.cn/faculty/songfu/cav/Dragon-book.pdf.

## how it works

```
source.elk -> lexer -> parser -> AST -> codegen -> output.ll -> clang -> executable
              lex.c    parse.c  ast.c   codegen.c
```

- the lexer and a recursive-descent parser build an AST
- codegen walks the AST once and emits LLVM IR
- variables live in a scope table (`table.c`, `variable.c`). top-level variables are LLVM globals so functions can use them; locals are stack slots (`alloca`).
- syntax errors are reported with line numbers, and the parser recovers at the next `;` so one run can report several errors.

## build + run
> need: a C compiler, `make`, `clang`, and the LLVM development files (`llvm-config` on your `PATH`). (specifically LLVM 18 targetting)

```
make build                                   # builds ./elkc
make compile file=path/to/ex.elk [out=name]  # builds and outputs ./bin/[ex|name]
make run file=path/to/ex.elk [out=name]      # compiles and runs ./bin/[ex|name]
make SAN=1                                   # build with AddressSanitizer/UBSan
make clean
```

## some functionality for reference

```
i32 x = 5;
x = x * 2 + 1;
x;                                   // prints 11

str greeting = "hello, " + "elk";
greeting;                            // prints hello, elk

i32 add(i32 a, i32 b) {
    ret a + b;
};
add(x, 4);                           // prints 15

i32 fib(i32 n) {
    if (n == 1 || n == 2) {
        ret 1;
    };
    ret fib(n - 1) + fib(n - 2);
};
fib(x);                            // prints 89
```

- *types*: `i8 i16 i32 i64`, `f32 f64`, `str`, and `void` for function returns
- *operators*: `+ - * / %`, unary `+ -`, parentheses. `+` on two strings concatenates them.
- *conversions*: widening is implicit (`i64 y = 1;` works). a constant that fits can narrow (`i8 z = 100;`). as such, any other narrowing is a compile error, and there is no cast syntax yet :(.
- *functions*: parameters, recursion, `ret`, and `void` functions. a declaration ends with `};`.
- *output*: I am (at the moment) too lazy to implement a properly defined `print` function for use, so printing of `AST_[FUNC_CALL|EXPR|LEAF]` nodes is my cheap solution (`\n` character added implicitly).

### grammar (as implemented)

```
program        -> statement* EOF
statement      -> ( funcDecl | varDecl | assignment | return | expression ) ";"
funcDecl       -> TYPE IDENT "(" params? ")" "{" statement* "}";     (* TYPE may be void *)
params         -> TYPE IDENT ( "," TYPE IDENT )*
varDecl        -> TYPE IDENT "=" expression
assignment     -> IDENT "=" expression
return         -> "ret" expression?
if             -> "if" "(" expression+ ")" "{" statement* "}" ";"
rep            -> "rep" "(" expression+ ")" "{" statement* "}" ";"
expression     -> additive
additive       -> multiplicative ( ( "+" | "-" ) multiplicative )*
multiplicative -> unary ( ( "*" | "/" | "%" ) unary )*
unary          -> ( "-" | "+" ) unary | primary
primary        -> INT | FLOAT | STRING | IDENT | call | "(" expression ")"
call           -> IDENT "(" ( expression ( "," expression )* )? ")"
```

## limitations

- cast syntax, arrays, and pointers
- string concatenation allocates with `malloc` and never frees
- nested function declarations are not supported

<!---

## roadmap

1. Comparison and logical operators, then `if`/`else` and `rep` (basic blocks, `phi`, short-circuiting).
2. Runtime library and garbage collection.
3. Arrays and pointers, with explicit stack vs. heap allocation.
4. LLVM optimization passes and differential testing against the interpreter.
5. A custom intermediate representation between the AST and LLVM IR.

--->
