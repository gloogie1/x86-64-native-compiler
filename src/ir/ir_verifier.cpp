#include "compiler/ir/ir_verifier.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>

namespace compiler::ir {

namespace {

VerificationResult verify_locals(const IRFunction& function) {
    for (std::size_t i = 0; i < function.locals.size(); ++i) {
        const auto& local = function.locals[i];

        if (local.id.value != i) {
            return VerificationError{
                "Function '" + function.name +
                "': invalid local ID at index " + std::to_string(i)
            };
        }

        if (local.type == IRType::Void) {
            return VerificationError{
                "Function '" + function.name +
                "': local " + std::to_string(i) + " has void type"
            };
        }
    }

    return std::nullopt;
}

VerificationResult verify_parameters(const IRFunction& function) {
    if (function.parameter_types.size() != function.parameter_locals.size()) {
        return VerificationError{
            "Function '" + function.name +
            "': parameter type and local counts differ"
        };
    }

    std::unordered_set<std::uint32_t> seen;

    for (std::size_t i = 0; i < function.parameter_types.size(); ++i) {
        const auto type = function.parameter_types[i];
        const auto local_id = function.parameter_locals[i];

        if (type == IRType::Void) {
            return VerificationError{
                "Function '" + function.name +
                "': parameter " + std::to_string(i) + " has void type"
            };
        }

        if (local_id.value >= function.locals.size()) {
            return VerificationError{
                "Function '" + function.name +
                "': parameter " + std::to_string(i) +
                " references invalid local ID"
            };
        }

        const auto& local = function.locals[local_id.value];

        if (local.type != type) {
            return VerificationError{
                "Function '" + function.name +
                "': parameter " + std::to_string(i) +
                " has mismatched local type"
            };
        }

        if (!seen.insert(local_id.value).second) {
            return VerificationError{
                "Function '" + function.name +
                "': duplicate parameter local ID " +
                std::to_string(local_id.value)
            };
        }
    }

    return std::nullopt;
}

VerificationResult verify_blocks(const IRFunction& function) {
    if (function.blocks.empty()) {
        return VerificationError{
            "Function '" + function.name + "': missing entry block"
        };
    }

    for (std::size_t i = 0; i < function.blocks.size(); ++i) {
        const auto& block = function.blocks[i];

        if (block.id.value != i) {
            return VerificationError{
                "Function '" + function.name +
                "': invalid block ID at index " + std::to_string(i)
            };
        }

        if (!block.terminator.has_value()) {
            return VerificationError{
                "Function '" + function.name +
                "': block bb" + std::to_string(i) +
                " has no terminator"
            };
        }

        const auto& terminator = *block.terminator;

        if (const auto* branch =
                std::get_if<BranchTerminator>(&terminator)) {

            if (branch->target.value >= function.blocks.size()) {
                return VerificationError{
                    "Function '" + function.name +
                    "': invalid branch target bb" +
                    std::to_string(branch->target.value) +
                    " in bb" + std::to_string(i)
                };
            }
        }

        if (const auto* branch =
                std::get_if<CondBranchTerminator>(&terminator)) {

            if (branch->true_target.value >= function.blocks.size()) {
                return VerificationError{
                    "Function '" + function.name +
                    "': invalid true branch target in bb" +
                    std::to_string(i)
                };
            }

            if (branch->false_target.value >= function.blocks.size()) {
                return VerificationError{
                    "Function '" + function.name +
                    "': invalid false branch target in bb" +
                    std::to_string(i)
                };
            }
        }
    }

    return std::nullopt;
}

struct ValueDefinition {
    IRType type;
    BlockId block;
    std::size_t instruction_index;
};

using DefinitionTable = std::unordered_map<std::uint32_t, ValueDefinition>;

std::optional<IRType> binary_result_type(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add:
        case BinaryOp::Subtract:
        case BinaryOp::Multiply:
        case BinaryOp::Divide:
        case BinaryOp::Remainder:
            return IRType::I64;
        case BinaryOp::Equal:
        case BinaryOp::NotEqual:
        case BinaryOp::Less:
        case BinaryOp::LessEqual:
        case BinaryOp::Greater:
        case BinaryOp::GreaterEqual:
            return IRType::Bool;
    }
    return std::nullopt;
}

//Record each result once, even if its ID is sparse or it is never used.
VerificationResult collect_definitions(
    const IRProgram& program,
    const IRFunction& function,
    DefinitionTable& definitions
) {
    for (const auto& block : function.blocks) {
        for (std::size_t i = 0; i < block.instructions.size(); ++i) {
            const auto& instruction = block.instructions[i];
            const auto location = [&]() {
                return "Function '" + function.name + "', bb" +
                       std::to_string(block.id.value) + ", instruction " +
                       std::to_string(i) + ": ";
            };

            ValueId result{};
            IRType type{};
            if (const auto* constant = std::get_if<ConstI64>(&instruction)) {
                result = constant->result;
                type = IRType::I64;
            } else if (const auto* boolean = std::get_if<ConstBool>(&instruction)) {
                result = boolean->result;
                type = IRType::Bool;
            } else if (const auto* load = std::get_if<LoadLocal>(&instruction)) {
                if (load->local.value >= function.locals.size()) {
                    return VerificationError{location() + "invalid load local ID " +
                                             std::to_string(load->local.value)};
                }
                result = load->result;
                type = function.locals[load->local.value].type;
            } else if (const auto* store = std::get_if<StoreLocal>(&instruction)) {
                if (store->local.value >= function.locals.size()) {
                    return VerificationError{location() + "invalid store local ID " +
                                             std::to_string(store->local.value)};
                }
                continue; // A store changes a local without defining a ValueId.
            } else if (const auto* unary = std::get_if<Unary>(&instruction)) {
                result = unary->result;
                if (unary->op == UnaryOp::Negate) {
                    type = IRType::I64;
                } else if (unary->op == UnaryOp::LogicalNot) {
                    type = IRType::Bool;
                } else {
                    return VerificationError{location() + "unknown unary operator"};
                }
            } else if (const auto* binary = std::get_if<Binary>(&instruction)) {
                result = binary->result;
                const auto result_type = binary_result_type(binary->op);
                if (!result_type) {
                    return VerificationError{location() + "unknown binary operator"};
                }
                type = *result_type;
            } else if (const auto* call = std::get_if<Call>(&instruction)) {
                if (call->callee.value >= program.functions.size()) {
                    return VerificationError{location() + "invalid callee ID " +
                                             std::to_string(call->callee.value)};
                }
                type = program.functions[call->callee.value].return_type;

                // Even a discarded non-void expression produces a result.
                const bool expects_result = type != IRType::Void;
                const bool invalid_result = call->result.has_value() != expects_result;
                if (invalid_result) {
                    return VerificationError{location() + "invalid call result"};
                }
                if (!call->result) {
                    continue;
                }
                result = *call->result;
            } else {
                return VerificationError{location() + "unhandled instruction"};
            }

            const auto [first, inserted] = definitions.emplace(
                result.value, ValueDefinition{type, block.id, i}
            );
            if (!inserted) {
                return VerificationError{
                    location() + "duplicate definition of %v" + std::to_string(result.value) +
                    " (first defined in bb" + std::to_string(first->second.block.value) +
                    ", instruction " + std::to_string(first->second.instruction_index) + ")"
                };
            }
        }
    }
    return std::nullopt;
}

//The complete table resolves IDs even when blocks appear out of execution order.
VerificationResult verify_value_use(
    ValueId value,
    BlockId use_block,
    std::size_t use_index,
    const DefinitionTable& definitions
) {
    const auto found = definitions.find(value.value);
    if (found == definitions.end()) {
        return VerificationError{
            "undefined value %v" + std::to_string(value.value) + " in bb" +
            std::to_string(use_block.value) + " at position " + std::to_string(use_index)
        };
    }

    const auto& definition = found->second;
    // Instruction indices are comparable only within a single basic block.
    const bool invalid_order = definition.block == use_block &&
                               definition.instruction_index >= use_index;
    if (invalid_order) {
        return VerificationError{
            "use before definition of %v" + std::to_string(value.value) +
            " in bb" + std::to_string(use_block.value) + " at position " +
            std::to_string(use_index) + " (defined at position " +
            std::to_string(definition.instruction_index) + ")"
        };
    }
    return std::nullopt;
}

VerificationResult verify_value_uses(
    const IRFunction& function,
    const DefinitionTable& definitions
) {
    for (const auto& block : function.blocks) {
        for (std::size_t i = 0; i < block.instructions.size(); ++i) {
            const auto& instruction = block.instructions[i];
            const auto check = [&](ValueId operand) {
                return verify_value_use(operand, block.id, i, definitions);
            };

            if (const auto* store = std::get_if<StoreLocal>(&instruction)) {
                if (auto error = check(store->value)) {
                    return error;
                }
            } else if (const auto* unary = std::get_if<Unary>(&instruction)) {
                if (auto error = check(unary->operand)) {
                    return error;
                }
            } else if (const auto* binary = std::get_if<Binary>(&instruction)) {
                if (auto error = check(binary->left)) {
                    return error;
                }
                if (auto error = check(binary->right)) {
                    return error;
                }
            } else if (const auto* call = std::get_if<Call>(&instruction)) {
                for (ValueId argument : call->arguments) {
                    if (auto error = check(argument)) {
                        return error;
                    }
                }
            }
        }

        // Stage 1 guaranteed a terminator. Its position follows every instruction.
        const auto& term = *block.terminator;
        const auto end = block.instructions.size();
        if (const auto* branch = std::get_if<CondBranchTerminator>(&term)) {
            if (auto error = verify_value_use(branch->condition, block.id, end, definitions)) {
                return error;
            }
        } else if (const auto* ret = std::get_if<ReturnTerminator>(&term)) {
            if (ret->value) {
                if (auto error = verify_value_use(*ret->value, block.id, end, definitions)) {
                    return error;
                }
            }
        }
    }
    return std::nullopt;
}

//Run after definition and use verification. Every value, local and callee
VerificationResult verify_types(
    const IRProgram& program,
    const IRFunction& function,
    const DefinitionTable& definitions
) {
    const auto type_of = [&](ValueId id) {
        return definitions.at(id.value).type;
    };

    for (const auto& block : function.blocks) {
        const auto location = [&]() {
            return "Function '" + function.name + "', bb" +
                   std::to_string(block.id.value);
        };

        for (std::size_t i = 0; i < block.instructions.size(); ++i) {
            const auto& instruction = block.instructions[i];
            const auto error = [&](const std::string& message) {
                return VerificationError{
                    location() + ", instruction " + std::to_string(i) + ": " + message
                };
            };

            if (const auto* store = std::get_if<StoreLocal>(&instruction)) {
                if (type_of(store->value) != function.locals[store->local.value].type) {
                    return error("store value type differs from local type");
                }
            } else if (const auto* unary = std::get_if<Unary>(&instruction)) {
                const auto expected = unary->op == UnaryOp::Negate ? IRType::I64 : IRType::Bool;
                if (type_of(unary->operand) != expected) {
                    return error("invalid unary operand type");
                }
            } else if (const auto* binary = std::get_if<Binary>(&instruction)) {
                const auto left = type_of(binary->left);
                const auto right = type_of(binary->right);
                if (binary->op == BinaryOp::Equal || binary->op == BinaryOp::NotEqual) {
                    if (left != right || (left != IRType::I64 && left != IRType::Bool)) {
                        return error("equality requires matching i64 or bool operands");
                    }
                } else if (left != IRType::I64 || right != IRType::I64) {
                    return error("arithmetic and ordering require two i64 operands");
                }
            } else if (const auto* call = std::get_if<Call>(&instruction)) {
                const auto& callee = program.functions[call->callee.value];
                if (call->arguments.size() != callee.parameter_types.size()) {
                    return error("wrong argument count for '" + callee.name + "'");
                }
                for (std::size_t j = 0; j < call->arguments.size(); ++j) {
                    if (type_of(call->arguments[j]) != callee.parameter_types[j]) {
                        return error("wrong type for argument " + std::to_string(j) +
                                     " of '" + callee.name + "'");
                    }
                }
            }
        }

        const auto& term = *block.terminator;
        if (const auto* branch = std::get_if<CondBranchTerminator>(&term)) {
            if (type_of(branch->condition) != IRType::Bool) {
                return VerificationError{location() + ": branch condition must be bool"};
            }
        } else if (const auto* ret = std::get_if<ReturnTerminator>(&term)) {
            if (function.return_type == IRType::Void) {
                if (ret->value) {
                    return VerificationError{location() + ": void function returns a value"};
                }
            } else if (!ret->value) {
                return VerificationError{location() + ": missing return value"};
            } else if (type_of(*ret->value) != function.return_type) {
                return VerificationError{location() + ": wrong return value type"};
            }
        }
    }
    return std::nullopt;
}

VerificationResult verify_function(const IRProgram& program, const IRFunction& function) {
    if (auto error = verify_locals(function)) {
        return error;
    }

    if (auto error = verify_parameters(function)) {
        return error;
    }

    if (auto error = verify_blocks(function)) {
        return error;
    }

    DefinitionTable definitions;
    if (auto error = collect_definitions(program, function, definitions)) {
        return error;
    }
    if (auto error = verify_value_uses(function, definitions)) {
        return VerificationError{"Function '" + function.name + "': " + error->message};
    }
    return verify_types(program, function, definitions);
}

} // namespace

VerificationResult verify_ir(const IRProgram& program) {
    std::unordered_set<std::string> function_names;

    for (std::size_t i = 0; i < program.functions.size(); ++i) {
        const auto& function = program.functions[i];

        if (function.id.value != i) {
            return VerificationError{
                "Function '" + function.name +
                "': invalid function ID at index " + std::to_string(i)
            };
        }

        if (!function_names.insert(function.name).second) {
            return VerificationError{
                "Duplicate function name '" + function.name + "'"
            };
        }

        if (auto error = verify_function(program, function)) {
            return error;
        }
    }

    return std::nullopt;
}

} // namespace compiler::ir
