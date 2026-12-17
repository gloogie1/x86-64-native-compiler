#pragma once

#include "compiler/ast/ast.hpp"
#include "compiler/ir/ir.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace compiler::ir {

class IRLowerer {
public:
    IRProgram lower_program(const compiler::Program& program);

private:

    struct FunctionLoweringContext {
        std::uint32_t next_value_id = 0;
        std::uint32_t next_local_id = 0;
        std::uint32_t next_block_id = 1;

        BlockId current_block{0};

        std::vector<std::unordered_map<std::string, LocalId>> scopes;
    };

    struct FunctionInfo {
        FunctionId id;
        IRType return_type;
    };

    std::unordered_map<std::string, FunctionInfo> functions_;

    void emit(IRFunction& function, FunctionLoweringContext& context, Instruction instruction);
    void register_functions(const compiler::Program& program);
    ValueId fresh_value(FunctionLoweringContext& context);
    LocalId fresh_local(FunctionLoweringContext& context);
    LocalId lookup_local(const std::string& name, const FunctionLoweringContext& context);
    
    BlockId create_block(IRFunction& function, FunctionLoweringContext& context, const std::string& debug_name);
    void set_current_block(FunctionLoweringContext& context, BlockId id);

    bool is_terminated(const IRFunction& function, const FunctionLoweringContext& context);
    void set_terminator(IRFunction& function, const FunctionLoweringContext& context, Terminator terminator);

    IRType lower_type(compiler::TypeKind type);
    UnaryOp lower_unary_op(compiler::UnaryOp op);
    compiler::ir::BinaryOp lower_binary_op(compiler::BinaryOp op);
    std::optional<ValueId> lower_call(const compiler::CallExpr& expr, IRFunction& function, FunctionLoweringContext& context);
    ValueId lower_short_circuit(const compiler::BinaryExpr& expr, IRFunction& function, FunctionLoweringContext& context);


    ValueId lower_expr(const compiler::Expr& expr, IRFunction& function, FunctionLoweringContext& context);
    void lower_stmt(const compiler::Stmt& stmt, IRFunction& function, FunctionLoweringContext& context);
    IRFunction lower_function(const compiler::FunctionDecl& function);
};

} // namespace compiler::ir