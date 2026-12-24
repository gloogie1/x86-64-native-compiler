#include "compiler/ir/ir_verifier.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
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

VerificationResult verify_function(const IRFunction& function) {
    if (auto error = verify_locals(function)) {
        return error;
    }

    if (auto error = verify_parameters(function)) {
        return error;
    }

    if (auto error = verify_blocks(function)) {
        return error;
    }

    return std::nullopt;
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

        if (auto error = verify_function(function)) {
            return error;
        }
    }

    return std::nullopt;
}

} // namespace compiler::ir