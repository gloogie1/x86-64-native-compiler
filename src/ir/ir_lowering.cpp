#include "compiler/ir/ir_lowering.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace compiler::ir {


void IRLowerer::emit(
    IRFunction& function,
    FunctionLoweringContext& context,
    Instruction instruction
) {
    if (is_terminated(function, context)) {
        throw std::logic_error("Cannot emit into a terminated basic block");
    }

    function.blocks[context.current_block.value]
        .instructions.push_back(std::move(instruction));
}

void IRLowerer::register_functions(const compiler::Program& program) {
    functions_.clear();

    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];

        FunctionId id{static_cast<std::uint32_t>(i)};
        functions_.emplace(function.name, FunctionInfo{
            id,
            lower_type(function.return_type.kind)
        });
    }
}

ValueId IRLowerer::fresh_value(FunctionLoweringContext& context) {
    return ValueId{context.next_value_id++};
}

LocalId IRLowerer::fresh_local(FunctionLoweringContext& context) {
    return LocalId{context.next_local_id++};
}

LocalId IRLowerer::lookup_local(const std::string& name, const FunctionLoweringContext& context) {
    const auto& scopes = context.scopes;

    for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope) {
        auto it = scope->find(name);

        if (it != scope->end()) {
            return it->second;
        }
    }

    throw std::logic_error("Local variable not found: " + name);
}

BlockId IRLowerer::create_block(IRFunction& function, FunctionLoweringContext& context, const std::string& debug_name) {
    BlockId id{context.next_block_id++};

    BasicBlock new_block{
        .id = id,
        .debug_name = debug_name,
        .instructions = {},
        .terminator = std::nullopt
    };

    function.blocks.emplace_back(std::move(new_block));

    return id;
}

void IRLowerer::set_current_block(FunctionLoweringContext& context, BlockId id) {
    context.current_block = id;
}

bool IRLowerer::is_terminated(const IRFunction& function, const FunctionLoweringContext& context) {
    return function.blocks[context.current_block.value].terminator.has_value();
}

void IRLowerer::set_terminator(IRFunction& function, const FunctionLoweringContext& context, Terminator terminator) {
    if(is_terminated(function, context)) {
        throw std::logic_error("Basic block already terminated");
    }

    function.blocks[context.current_block.value].terminator 
        = std::move(terminator);
}

IRType IRLowerer::lower_type(compiler::TypeKind type) {
    switch (type) {
        case compiler::TypeKind::I64:  
            return IRType::I64;
        case compiler::TypeKind::Bool: 
            return IRType::Bool;
        case compiler::TypeKind::Void: 
            return IRType::Void;
    }
    throw std::logic_error("Unknown TypeKind");
}

compiler::ir::UnaryOp IRLowerer::lower_unary_op(compiler::UnaryOp op) {
    switch (op) {
        case compiler::UnaryOp::Negate: 
            return compiler::ir::UnaryOp::Negate;
        case compiler::UnaryOp::LogicalNot: 
            return compiler::ir::UnaryOp::LogicalNot;
    }
    throw std::logic_error("Unknown UnaryOp");
}

compiler::ir::BinaryOp IRLowerer::lower_binary_op(compiler::BinaryOp op) {
    switch (op) {
        case compiler::BinaryOp::Add:
            return compiler::ir::BinaryOp::Add;
        case compiler::BinaryOp::Subtract:
            return compiler::ir::BinaryOp::Subtract;
        case compiler::BinaryOp::Multiply:
            return compiler::ir::BinaryOp::Multiply;
        case compiler::BinaryOp::Divide:
            return compiler::ir::BinaryOp::Divide;
        case compiler::BinaryOp::Remainder:
            return compiler::ir::BinaryOp::Remainder;

        case compiler::BinaryOp::Equal:
            return compiler::ir::BinaryOp::Equal;
        case compiler::BinaryOp::NotEqual:
            return compiler::ir::BinaryOp::NotEqual;
        case compiler::BinaryOp::Less:
            return compiler::ir::BinaryOp::Less;
        case compiler::BinaryOp::LessEqual:
            return compiler::ir::BinaryOp::LessEqual;
        case compiler::BinaryOp::Greater:
            return compiler::ir::BinaryOp::Greater;
        case compiler::BinaryOp::GreaterEqual:
            return compiler::ir::BinaryOp::GreaterEqual;

        case compiler::BinaryOp::LogicalAnd:
        case compiler::BinaryOp::LogicalOr:
            throw std::logic_error("Short-circuit binary operators require control-flow lowering");
    }

    throw std::logic_error("Unknown BinaryOp");
}

std::optional<ValueId> IRLowerer::lower_call(
    const compiler::CallExpr& expr, 
    IRFunction& function, 
    FunctionLoweringContext& context
) {
    const auto& callee = functions_.at(expr.callee);

    std::vector<ValueId> arguments;
    arguments.reserve(expr.arguments.size());

    for (const auto& argument : expr.arguments) {
        arguments.push_back(lower_expr(*argument, function, context));
    }

    std::optional<ValueId> result = std::nullopt;

    if (callee.return_type != IRType::Void) {
        result = fresh_value(context);
    }

    emit(function, context, Call{
        result,
        callee.id,
        std::move(arguments)
    });

    return result;
}

ValueId IRLowerer::lower_short_circuit(
    const compiler::BinaryExpr& expr,
    IRFunction& function,
    FunctionLoweringContext& context
) {
    // Lower the left operand
    ValueId left = lower_expr(*expr.left, function, context);

    // Create compiler-generated temporary local
    LocalId local_id = fresh_local(context);
    Local shortcircuit{local_id, IRType::Bool, "short_circuit"};

    function.locals.push_back(std::move(shortcircuit));
    emit(function, context, StoreLocal{local_id, left});

    // Create destination blocks
    BlockId rhs_block = create_block(function, context, "logical.rhs");
    BlockId merge_block = create_block(function, context, "logical.end");

    // Determine whether to evaluate the right operand
    if (expr.op == compiler::BinaryOp::LogicalAnd) {
        set_terminator(function, context, CondBranchTerminator{
            left, rhs_block, merge_block
        });
    } else {
        set_terminator(function, context, CondBranchTerminator{
            left, merge_block, rhs_block
        });
    }

    // Lower the right operand
    set_current_block(context, rhs_block);

    ValueId right = lower_expr(*expr.right, function, context);
    emit(function, context, StoreLocal{local_id, right});

    set_terminator(function, context, BranchTerminator{
        merge_block
    });

    // Load the final result
    set_current_block(context, merge_block);

    ValueId result = fresh_value(context);
    emit(function, context, LoadLocal{result, local_id});

    return result;
}

ValueId IRLowerer::lower_expr(
    const compiler::Expr& expr, 
    IRFunction& function, 
    FunctionLoweringContext& context
) {
    if (const auto* node = dynamic_cast<const compiler::IntegerLiteralExpr*>(&expr)) {
        ValueId result = fresh_value(context);
        emit(function, context, ConstI64{result, node->value});
        return result;
    }

    if (const auto* node = dynamic_cast<const compiler::BoolLiteralExpr*>(&expr)) {
        ValueId result = fresh_value(context);
        emit(function, context, ConstBool{result, node->value});
        return result;
    }

    if (const auto* node = dynamic_cast<const compiler::UnaryExpr*>(&expr)) {
        ValueId rec_result = lower_expr(*node->operand, function, context);
        ValueId result = fresh_value(context);
        emit(function, context, Unary{
            result, lower_unary_op(node->op), rec_result
        });
        return result;
    }

    if (const auto* node = dynamic_cast<const compiler::BinaryExpr*>(&expr)) {
        if (node->op == compiler::BinaryOp::LogicalAnd ||
            node->op == compiler::BinaryOp::LogicalOr) {
            return lower_short_circuit(*node, function, context);
        }
        
        ValueId left_result = lower_expr(*node->left, function, context);
        ValueId right_result = lower_expr(*node->right, function, context);
        ValueId result = fresh_value(context);
        emit(function, context, Binary{
            result, lower_binary_op(node->op), left_result, right_result
        });
        return result;
    }

    if (const auto* node = dynamic_cast<const compiler::VariableExpr*>(&expr)) {
        LocalId local_id = lookup_local(node->name, context);
        ValueId result = fresh_value(context);
        emit(function, context, LoadLocal{result, local_id});
        return result;
    }

    if (const auto* node = dynamic_cast<const compiler::CallExpr*>(&expr)) {
        std::optional<ValueId> result= lower_call(*node, function, context);
        
        if (result.has_value()) {
            return *result;
        }

        throw std::logic_error("Void function call used in value context");
    }


    throw std::logic_error("Expression lowering not implemented");
}

void IRLowerer::lower_stmt(
    const compiler::Stmt& stmt, 
    IRFunction& function, 
    FunctionLoweringContext& context
) {
    if (const auto* node = dynamic_cast<const compiler::ReturnStmt*>(&stmt)) {
        if (node->value) {
            ValueId result = lower_expr(*node->value, function, context);
            set_terminator(function, context, ReturnTerminator{result});
        } else {
            set_terminator(function, context, ReturnTerminator{std::nullopt});
        }
        return;
    }

    if (const auto* node = dynamic_cast<const compiler::VariableDeclStmt*>(&stmt)) {
        LocalId local_id = fresh_local(context);
        IRType type = lower_type(node->type.kind);

        Local local{local_id, type, node->name};

        function.locals.push_back(local);
        
        if (node->initializer != nullptr){
            ValueId init_result = lower_expr(*node->initializer, function, context);
            emit(function, context, StoreLocal{local_id, init_result});
        }
        context.scopes.back().emplace(node->name, local_id);

        return;
    }

    if (const auto* node = dynamic_cast<const compiler::AssignmentStmt*>(&stmt)) {
        LocalId local_id = lookup_local(node->name, context);
        ValueId value = lower_expr(*node->value, function, context);
        emit(function, context, StoreLocal{local_id, value});

        return;
    }

    if (const auto* node = dynamic_cast<const compiler::BlockStmt*>(&stmt)) {
        context.scopes.emplace_back();

        for (const auto& statement : node->statements) {
            if (is_terminated(function, context)) {
                break;
            }

            lower_stmt(*statement, function, context);
        }

        context.scopes.pop_back();

        return;
    }

    if (const auto* node = dynamic_cast<const compiler::ExprStmt*>(&stmt)) {
        if (const auto* expr = dynamic_cast<const compiler::CallExpr*>(node->expression.get())) {
            lower_call(*expr, function, context);
        } else {
            lower_expr(*node->expression, function, context);
        }

        return;
    }

    if (const auto* node = dynamic_cast<const compiler::IfStmt*>(&stmt)) {
        ValueId condition = lower_expr(*node->condition, function, context);

        BlockId then_block = create_block(function, context, "if.then");

        // If without else
        if (!node->else_branch) {
            BlockId merge_block = create_block(function, context, "if.end");

            set_terminator(function, context, CondBranchTerminator{
                condition, then_block, merge_block
            });

            set_current_block(context, then_block);
            lower_stmt(*node->then_branch, function, context);

            if (!is_terminated(function, context)) {
                set_terminator(function, context, BranchTerminator{
                    merge_block
                });
            }

            set_current_block(context, merge_block);
            return;
        }

        // If with else
        BlockId else_block = create_block(function, context, "if.else");

        set_terminator(function, context, CondBranchTerminator{
            condition, then_block, else_block
        });

        // Lower then branch
        set_current_block(context, then_block);
        lower_stmt(*node->then_branch, function, context);

        BlockId then_end = context.current_block;
        bool then_terminated = is_terminated(function, context);

        // Lower else branch
        set_current_block(context, else_block);
        lower_stmt(*node->else_branch, function, context);

        BlockId else_end = context.current_block;
        bool else_terminated = is_terminated(function, context);

        // Both branches terminate, so no merge block is needed
        if (then_terminated && else_terminated) {
            return;
        }

        BlockId merge_block = create_block(function, context, "if.end");

        // Connect unterminated branches to the merge block
        if (!then_terminated) {
            set_current_block(context, then_end);
            set_terminator(function, context, BranchTerminator{
                merge_block
            });
        }

        if (!else_terminated) {
            set_current_block(context, else_end);
            set_terminator(function, context, BranchTerminator{
                merge_block
            });
        }

        set_current_block(context, merge_block);
        return;
    }

    if (const auto* node = dynamic_cast<const compiler::WhileStmt*>(&stmt)) {

        BlockId condition_block = create_block(function, context, "while.cond");
        BlockId body_block = create_block(function, context, "while.body");
        BlockId exit_block = create_block(function, context, "while.end");


        set_terminator(function, context, BranchTerminator{
            condition_block
        });

        set_current_block(context, condition_block);

        ValueId condition = lower_expr(*node->condition, function, context);

        set_terminator(function, context, CondBranchTerminator{
            condition, body_block, exit_block
        });


        set_current_block(context, body_block);
        lower_stmt(*node->body, function, context);


        if (!is_terminated(function, context)) {
            set_terminator(function, context, BranchTerminator{
                condition_block
            });
        }

        set_current_block(context, exit_block);
        return;
    }

    throw std::logic_error("Statement lowering not implemented");
}

IRFunction IRLowerer::lower_function(const compiler::FunctionDecl& function){

    FunctionLoweringContext context;
    context.scopes.emplace_back();

    std::vector<IRType> parameter_types;
    std::vector<LocalId> parameter_locals;
    std::vector<Local> locals;

    for(std::size_t i = 0; i < function.parameters.size(); ++i){
        const auto& parameter = function.parameters[i];
        IRType type = lower_type(parameter.type.kind);
        LocalId id{static_cast<std::uint32_t>(i)};

        parameter_types.push_back(type);
        parameter_locals.push_back(id);
        locals.push_back(Local{id, type, parameter.name});
        context.scopes.back().emplace(parameter.name, id);
    }

    context.next_local_id = static_cast<std::uint32_t>(function.parameters.size());

    BasicBlock entry{
        .id = BlockId{0},
        .debug_name = "entry",
        .instructions = {},
        .terminator = std::nullopt
    };
    
    IRFunction result{
        .id = functions_.at(function.name).id,
        .name = function.name,
        .return_type = lower_type(function.return_type.kind),
        .parameter_types = std::move(parameter_types),
        .parameter_locals = std::move(parameter_locals),
        .locals = std::move(locals),
        .blocks = {std::move(entry)}
    };

    for (const auto& stmt : function.body->statements) {
        if (is_terminated(result, context)) {
            break;
        }

        lower_stmt(*stmt, result, context);
    }

    if (!is_terminated(result, context)) {
        if (result.return_type == IRType::Void) {
            set_terminator(result, context, ReturnTerminator{
                std::nullopt
            });
        } else {
            throw std::logic_error(
                "Non-void function reached end without returning a value"
            );
        }
    }

    return result;
}

IRProgram IRLowerer::lower_program(const compiler::Program& program) {
    register_functions(program);

    IRProgram result;

    for(const auto& function: program.functions){
        result.functions.push_back(lower_function(function));
    }

    return result;
}

} // namespace compiler::ir