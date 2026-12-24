#pragma once

#include "compiler/ir/ir.hpp"

#include <optional>
#include <string>

namespace compiler::ir {

struct VerificationError {
    std::string message;
};

using VerificationResult = std::optional<VerificationError>;

VerificationResult verify_ir(const IRProgram& program);

} // namespace compiler::ir