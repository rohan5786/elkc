# elkc
compiler with LLVM backend for custom programming language. (syntax defined by `elk-lang` (interpreter), but more formal notes here)

i am not exactly sure how to get the compiler to get past syntax errors yet (i think you need a helper to very basically push until the next semicolon to find 'end of statement'); for now, a program will parse indefinitely upon syntax err

see Makefile for build/run instructions

## muy helpful (conceptual background and source of information)
https://faculty.sist.shanghaitech.edu.cn/faculty/songfu/cav/Dragon-book.pdf