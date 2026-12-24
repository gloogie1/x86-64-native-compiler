#include "compiler/ir/ir_verifier.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace compiler::ir;

BasicBlock return_block(std::uint32_t id) {
    return BasicBlock{
        .id = BlockId{id},
        .debug_name = "return",
        .instructions = {},
        .terminator = ReturnTerminator{std::nullopt}
    };
}

IRProgram make_valid_program() {
    IRFunction function{
        .id = FunctionId{0},
        .name = "main",
        .return_type = IRType::Void,
        .parameter_types = {},
        .parameter_locals = {},
        .locals = {},
        .blocks = {return_block(0)}
    };

    return IRProgram{{function}};
}

IRProgram make_parameter_program() {
    auto program = make_valid_program();
    auto& function = program.functions[0];
    function.parameter_types = {IRType::I64, IRType::Bool};
    function.parameter_locals = {LocalId{0}, LocalId{1}};
    function.locals = {
        Local{LocalId{0}, IRType::I64, "count"},
        Local{LocalId{1}, IRType::Bool, "ready"}
    };
    return program;
}

IRProgram make_conditional_program() {
    auto program = make_valid_program();
    auto& blocks = program.functions[0].blocks;
    blocks[0].instructions.push_back(ConstBool{ValueId{0}, true});
    blocks[0].terminator = CondBranchTerminator{
        ValueId{0}, BlockId{1}, BlockId{2}
    };
    blocks.push_back(return_block(1));
    blocks.push_back(return_block(2));
    return program;
}

void expect_valid(const IRProgram& program) {
    if (auto error = verify_ir(program)) {
        FAIL() << error->message;
    }
}

// Check a diagnostic fragment so an unrelated failure cannot satisfy a test.
void expect_invalid(const IRProgram& program, const std::string& fragment) {
    const auto error = verify_ir(program);
    ASSERT_TRUE(error.has_value()) << "Expected rejection: " << fragment;
    EXPECT_NE(error->message.find(fragment), std::string::npos)
        << "Expected: " << fragment << "\nActual: " << error->message;
}

// Programs and function identity

TEST(IRVerifierTest, ValidVoidFunctionWithEmptyTerminatedBlock) {
    expect_valid(make_valid_program());
}

TEST(IRVerifierTest, ValidIntegerFunction) {
    auto program = make_valid_program();
    auto& function = program.functions[0];
    function.return_type = IRType::I64;
    function.blocks[0].instructions.push_back(ConstI64{ValueId{0}, 42});
    function.blocks[0].terminator = ReturnTerminator{ValueId{0}};
    expect_valid(program);
}

TEST(IRVerifierTest, BlockIdsRestartInEachFunction) {
    auto program = make_valid_program();
    auto second = program.functions[0];
    second.id = FunctionId{1};
    second.name = "other";
    program.functions.push_back(std::move(second));
    expect_valid(program);
}

TEST(IRVerifierTest, InvalidFunctionId) {
    auto program = make_valid_program();
    program.functions[0].id = FunctionId{1};
    expect_invalid(program, "invalid function ID");
}

TEST(IRVerifierTest, DuplicateFunctionName) {
    auto program = make_valid_program();
    auto second = program.functions[0];
    second.id = FunctionId{1};
    program.functions.push_back(std::move(second));
    expect_invalid(program, "Duplicate function name");
}

// Locals and parameters

TEST(IRVerifierTest, DuplicateLocalNamesAreAllowed) {
    auto program = make_valid_program();
    program.functions[0].locals = {
        Local{LocalId{0}, IRType::I64, "x"},
        Local{LocalId{1}, IRType::Bool, "x"}
    };
    expect_valid(program);
}

TEST(IRVerifierTest, InvalidLocalId) {
    auto program = make_valid_program();
    program.functions[0].locals.push_back(Local{LocalId{1}, IRType::I64, "x"});
    expect_invalid(program, "invalid local ID");
}

TEST(IRVerifierTest, VoidLocal) {
    auto program = make_valid_program();
    program.functions[0].locals.push_back(Local{LocalId{0}, IRType::Void, "x"});
    expect_invalid(program, "void type");
}

TEST(IRVerifierTest, ValidParameters) {
    expect_valid(make_parameter_program());
}

TEST(IRVerifierTest, ParameterCountMismatch) {
    auto program = make_parameter_program();
    program.functions[0].parameter_locals.pop_back();
    expect_invalid(program, "counts differ");
}

TEST(IRVerifierTest, VoidParameter) {
    auto program = make_parameter_program();
    program.functions[0].parameter_types[0] = IRType::Void;
    expect_invalid(program, "parameter 0 has void type");
}

TEST(IRVerifierTest, InvalidParameterLocalId) {
    auto program = make_parameter_program();
    program.functions[0].parameter_locals[1] = LocalId{2};
    expect_invalid(program, "references invalid local ID");
}

TEST(IRVerifierTest, ParameterTypeMismatch) {
    auto program = make_parameter_program();
    program.functions[0].parameter_types[1] = IRType::I64;
    expect_invalid(program, "mismatched local type");
}

TEST(IRVerifierTest, DuplicateParameterLocal) {
    auto program = make_parameter_program();
    auto& function = program.functions[0];

    // Give both parameters the same type so the type check cannot mask aliasing.
    function.parameter_types[1] = IRType::I64;
    function.locals[1].type = IRType::I64;
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));

    function.parameter_locals[1] = LocalId{0};
    expect_invalid(program, "duplicate parameter local ID");
}

// Blocks and branch targets

TEST(IRVerifierTest, MissingEntryBlock) {
    auto program = make_valid_program();
    program.functions[0].blocks.clear();
    expect_invalid(program, "missing entry block");
}

TEST(IRVerifierTest, InvalidBlockId) {
    auto program = make_conditional_program();
    program.functions[0].blocks[1].id = BlockId{0};
    expect_invalid(program, "invalid block ID");
}

TEST(IRVerifierTest, MissingTerminatorInNonEntryBlock) {
    auto program = make_conditional_program();
    program.functions[0].blocks[2].terminator.reset();
    expect_invalid(program, "no terminator");
}

TEST(IRVerifierTest, InvalidUnconditionalBranchTarget) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].terminator = BranchTerminator{BlockId{1}};
    expect_invalid(program, "invalid branch target");
}

TEST(IRVerifierTest, InvalidTrueBranchTarget) {
    auto program = make_conditional_program();
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    auto& term = *program.functions[0].blocks[0].terminator;
    std::get<CondBranchTerminator>(term).true_target = BlockId{3};
    expect_invalid(program, "invalid true branch target");
}

TEST(IRVerifierTest, InvalidFalseBranchTarget) {
    auto program = make_conditional_program();
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    auto& term = *program.functions[0].blocks[0].terminator;
    std::get<CondBranchTerminator>(term).false_target = BlockId{3};
    expect_invalid(program, "invalid false branch target");
}

// Exercises. Replace each GTEST_SKIP() line with your setup and keep the assertions.

TEST(IRVerifierTest, ParameterOrderCanDifferFromLocalOrder) {
    auto program = make_parameter_program();
    auto& function = program.functions[0];

    std::swap(function.locals[0].type, function.locals[1].type);
    std::swap(function.locals[0].name, function.locals[1].name);

    std::swap(function.parameter_locals[0], function.parameter_locals[1]);

    ASSERT_EQ(function.locals.size(), 2u);
    ASSERT_EQ(function.parameter_locals.size(), 2u);
    EXPECT_EQ(function.locals[0].type, IRType::Bool);
    EXPECT_EQ(function.locals[1].type, IRType::I64);
    EXPECT_EQ(function.parameter_types, (std::vector<IRType>{IRType::I64, IRType::Bool}));
    EXPECT_NE(function.parameter_locals[0].value, 0u);
    expect_valid(program);
}

TEST(IRVerifierTest, ValidLoopBackEdge) {
    auto program = make_valid_program();
    auto& blocks = program.functions[0].blocks;

    blocks[0].terminator = BranchTerminator{BlockId{1}};

    blocks.push_back(BasicBlock{
        .id = BlockId{1},
        .debug_name = "while.cond",
        .instructions = {ConstBool{ValueId{0}, true}},
        .terminator = CondBranchTerminator{
            ValueId{0}, BlockId{2}, BlockId{3}
        }
    });

    blocks.push_back(BasicBlock{
        .id = BlockId{2},
        .debug_name = "while.body",
        .instructions = {},
        .terminator = BranchTerminator{BlockId{1}}
    });

    blocks.push_back(return_block(3));

    ASSERT_EQ(blocks.size(), 4u);
    ASSERT_TRUE(blocks[1].terminator.has_value());
    ASSERT_TRUE(std::holds_alternative<CondBranchTerminator>(*blocks[1].terminator));
    ASSERT_TRUE(blocks[2].terminator.has_value());
    const auto* back_edge = std::get_if<BranchTerminator>(&*blocks[2].terminator);
    ASSERT_NE(back_edge, nullptr);
    EXPECT_EQ(back_edge->target, blocks[1].id);
    expect_valid(program);
}

} // namespace
