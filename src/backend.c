// M0: generates basic llvm IR for:  i32 add(i32 a, i32 b) -> called in main -> printed to stdout

#include <stdio.h>
#include <llvm-c/Core.h>
#include <llvm-c/Analysis.h>

// 'void' signifies no arguments. otherwise it's 'unspecified'
int main(void) {
    
    // LLVM context, module, IR builder
    LLVMContextRef context = LLVMContextCreate();
    LLVMModuleRef module = LLVMModuleCreateWithNameInContext("elk_test_compiler_module", context);
    LLVMBuilderRef builder = LLVMCreateBuilderInContext(context);

    // convenience
    LLVMTypeRef i32_type = LLVMInt32TypeInContext(context);

    // define function signature. for the purpose of example, we will define:
    // i32 add(i32 a, i32 b)
    LLVMTypeRef param_types[] = { i32_type, i32_type };
    LLVMTypeRef add_func_type = LLVMFunctionType(i32_type, param_types, 2, 0);
    LLVMValueRef add_func = LLVMAddFunction(module, "add", add_func_type);

    // NEW: main function that calls add_func
    LLVMTypeRef main_func_type = LLVMFunctionType(i32_type, NULL, 0, 0);
    LLVMValueRef main_func = LLVMAddFunction(module, "main", main_func_type);

    // NEW: define printf function
    LLVMTypeRef printf_param_types[] = { LLVMPointerTypeInContext(context, 0) };
    LLVMTypeRef printf_func_type = LLVMFunctionType(i32_type, printf_param_types, 1, 1);
    LLVMValueRef printf_func = LLVMAddFunction(module, "printf", printf_func_type);

    // create the basic block and position the builder to build IR at the end
    LLVMBasicBlockRef add_entry = LLVMAppendBasicBlockInContext(context, add_func, "add_entry");
    LLVMPositionBuilderAtEnd(builder, add_entry);
    
    // emit the IR instructions
    LLVMValueRef a = LLVMGetParam(add_func, 0); // 0-start indexing
    LLVMValueRef b = LLVMGetParam(add_func, 1);
    LLVMValueRef sum = LLVMBuildAdd(builder, a, b, "sumtmp");
    LLVMBuildRet(builder, sum);

    // NEW: create block inside main to insert instructions there
    LLVMBasicBlockRef main_entry = LLVMAppendBasicBlockInContext(context, main_func, "main_entry");
    LLVMPositionBuilderAtEnd(builder, main_entry);

    LLVMValueRef args_for_add_func[] = {
        LLVMConstInt(i32_type, 2, 0), 
        LLVMConstInt(i32_type, 3, 0)
    };

    // NEW: emit IR instructions for main to call i32 add(i32 a, i32 b)
    LLVMValueRef call_add = LLVMBuildCall2(builder, add_func_type, add_func, args_for_add_func, 2, "addtmp");

    // printf arguments
    LLVMValueRef format_str = LLVMBuildGlobalStringPtr(builder, "%d\n", "format");
    LLVMValueRef printf_args[] = { format_str, call_add }; // the format string is being passed the results of call_add (a %d! or i32)
    
    // call printf that we have defined
    LLVMBuildCall2(builder, printf_func_type, printf_func, printf_args, 2, "printf_call");
    LLVMBuildRet(builder, LLVMConstInt(i32_type, 0, 0)); // return 0 from main for success
    
    // verify generated IR module
    char* error = NULL;
    LLVMVerifyModule(module, LLVMAbortProcessAction, &error);
    LLVMDisposeMessage(error);

    error = NULL; // dangling ptr

    // write LLVM IR -> output.ll. can also print to stdout with LLVMDumpModule()
    // alternatively, if exit code != 0
    if (LLVMPrintModuleToFile(module, "output.ll", &error) != 0) {
        fprintf(stderr, "error writing IR: %s\n", error);
        LLVMDisposeMessage(error);
        return 1;
    }
    
    // clean up LLVM resources
    LLVMDisposeBuilder(builder);
    LLVMDisposeModule(module);
    LLVMContextDispose(context);

    // extra print
    printf("output.ll successfully generated.\n");
    return 0;
}