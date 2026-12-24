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

// Lab 3.3A. A ValueId belongs to one function, across all its blocks.

TEST(IRDefinitionsTest, SparseValueIds) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions = {
        ConstI64{ValueId{42}, 7},
        Unary{ValueId{5}, UnaryOp::Negate, ValueId{42}}
    };
    expect_valid(program);
}

TEST(IRDefinitionsTest, DuplicateInSameBlock) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions = {
        ConstI64{ValueId{0}, 1}, ConstI64{ValueId{0}, 2}
    };
    expect_invalid(program, "duplicate definition of %v0");
}

TEST(IRDefinitionsTest, DuplicateInDifferentBlocks) {
    auto program = make_conditional_program();
    auto& blocks = program.functions[0].blocks;
    blocks[1].instructions.push_back(ConstI64{ValueId{1}, 10});
    blocks[2].instructions.push_back(ConstI64{ValueId{1}, 20});
    expect_invalid(program, "duplicate definition of %v1");
}

TEST(IRDefinitionsTest, SameIdInSeparateFunctions) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions.push_back(ConstI64{ValueId{0}, 7});
    auto other = program.functions[0];
    other.name = "other";
    other.id = FunctionId{1};
    program.functions.push_back(std::move(other));
    expect_valid(program);
}

TEST(IRDefinitionsTest, InvalidLoadLocal) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions.push_back(LoadLocal{ValueId{0}, LocalId{0}});
    expect_invalid(program, "invalid load local ID");
}

TEST(IRDefinitionsTest, InvalidStoreLocal) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions = {
        ConstI64{ValueId{0}, 7}, StoreLocal{LocalId{0}, ValueId{0}}
    };
    expect_invalid(program, "invalid store local ID");
}

TEST(IRDefinitionsTest, RepeatedStoresDoNotRedefineAValue) {
    auto program = make_parameter_program();
    program.functions[0].blocks[0].instructions = {
        LoadLocal{ValueId{0}, LocalId{0}},
        StoreLocal{LocalId{0}, ValueId{0}},
        StoreLocal{LocalId{0}, ValueId{0}}
    };
    expect_valid(program);
}

TEST(IRDefinitionsTest, InvalidCallee) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions.push_back(
        Call{std::nullopt, FunctionId{1}, {}}
    );
    expect_invalid(program, "invalid callee ID");
}

// The caller is void. The later callee returns a value that the caller discards.
IRProgram make_call_program() {
    auto program = make_valid_program();
    auto callee = program.functions[0];
    callee.id = FunctionId{1};
    callee.name = "answer";
    callee.return_type = IRType::I64;
    callee.blocks[0].instructions.push_back(ConstI64{ValueId{0}, 42});
    callee.blocks[0].terminator = ReturnTerminator{ValueId{0}};
    program.functions.push_back(std::move(callee));
    program.functions[0].blocks[0].instructions.push_back(
        Call{ValueId{0}, FunctionId{1}, {}}
    );
    return program;
}

TEST(IRDefinitionsTest, NonVoidCallNeedsResultEvenIfUnused) {
    auto program = make_call_program();
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    std::get<Call>(program.functions[0].blocks[0].instructions[0]).result.reset();
    expect_invalid(program, "invalid call result");
}

TEST(IRDefinitionsTest, VoidCallCannotDefineResult) {
    auto program = make_valid_program();
    auto& instructions = program.functions[0].blocks[0].instructions;
    instructions.push_back(Call{std::nullopt, FunctionId{0}, {}});
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    std::get<Call>(instructions[0]).result = ValueId{0};
    expect_invalid(program, "invalid call result");
}

TEST(IRDefinitionsTest, CallResultCannotBeRedefined) {
    auto program = make_call_program();
    program.functions[0].blocks[0].instructions.push_back(ConstI64{ValueId{0}, 8});
    expect_invalid(program, "duplicate definition of %v0");
}

// Lab 3.3B. Uses include operands of instructions and terminators.

TEST(IRUsesTest, UndefinedUnaryOperand) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions.push_back(
        Unary{ValueId{1}, UnaryOp::Negate, ValueId{7}}
    );
    expect_invalid(program, "undefined value %v7");
}

TEST(IRUsesTest, BothBinaryOperandsAreChecked) {
    auto program = make_valid_program();
    auto& instructions = program.functions[0].blocks[0].instructions;
    instructions = {
        ConstI64{ValueId{0}, 3},
        Binary{ValueId{1}, BinaryOp::Add, ValueId{0}, ValueId{0}}
    };
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    auto& binary = std::get<Binary>(instructions[1]);
    binary.left = ValueId{7};
    expect_invalid(program, "undefined value %v7");
    binary.left = ValueId{0};
    binary.right = ValueId{8};
    expect_invalid(program, "undefined value %v8");
}

TEST(IRUsesTest, UndefinedStoreOperand) {
    auto program = make_parameter_program();
    program.functions[0].blocks[0].instructions.push_back(StoreLocal{LocalId{0}, ValueId{7}});
    expect_invalid(program, "undefined value %v7");
}

TEST(IRUsesTest, UndefinedSecondCallArgument) {
    auto program = make_parameter_program();
    program.functions[0].blocks[0].instructions = {
        ConstI64{ValueId{0}, 3},
        Call{std::nullopt, FunctionId{0}, {ValueId{0}, ValueId{7}}}
    };
    expect_invalid(program, "undefined value %v7");
}

TEST(IRUsesTest, UndefinedBranchCondition) {
    auto program = make_conditional_program();
    program.functions[0].blocks[0].instructions.clear();
    expect_invalid(program, "undefined value %v0");
}

TEST(IRUsesTest, UndefinedReturnValue) {
    auto program = make_valid_program();
    program.functions[0].return_type = IRType::I64;
    program.functions[0].blocks[0].terminator = ReturnTerminator{ValueId{7}};
    expect_invalid(program, "undefined value %v7");
}

TEST(IRUsesTest, PreviousFunctionCannotSupplyAnOperand) {
    auto program = make_call_program();
    // Both functions originally define %v0. Remove only the callee's definition.
    program.functions[1].blocks[0].instructions.clear();
    expect_invalid(program, "undefined value %v0");
}

TEST(IRUsesTest, EarlierUseInSameBlock) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions = {
        Unary{ValueId{1}, UnaryOp::Negate, ValueId{0}},
        ConstI64{ValueId{0}, 3}
    };
    expect_invalid(program, "use before definition of %v0");
}

TEST(IRUsesTest, InstructionCannotConsumeItsOwnResult) {
    auto program = make_valid_program();
    program.functions[0].blocks[0].instructions.push_back(
        Unary{ValueId{0}, UnaryOp::Negate, ValueId{0}}
    );
    expect_invalid(program, "use before definition of %v0");
}

TEST(IRUsesTest, TerminatorCanUseFinalInstructionResult) {
    auto program = make_valid_program();
    auto& function = program.functions[0];
    function.return_type = IRType::I64;
    function.blocks[0].instructions = {
        ConstI64{ValueId{0}, 7},
        Binary{ValueId{1}, BinaryOp::Add, ValueId{0}, ValueId{0}}
    };
    function.blocks[0].terminator = ReturnTerminator{ValueId{1}};
    expect_valid(program);
}

TEST(IRUsesTest, BlockStorageOrderCanDifferFromExecutionOrder) {
    auto program = make_valid_program();
    auto& function = program.functions[0];
    function.return_type = IRType::I64;
    auto& blocks = function.blocks;
    blocks.push_back(return_block(1));
    blocks.push_back(return_block(2));
    blocks[1].terminator = ReturnTerminator{ValueId{7}};

    // Execution visits bb2 before bb1, despite their order in the vector.
    blocks[0].terminator = BranchTerminator{BlockId{2}};
    blocks[2].instructions.push_back(ConstI64{ValueId{7}, 42});
    blocks[2].terminator = BranchTerminator{BlockId{1}};

    ASSERT_EQ(blocks[2].instructions.size(), 1u);
    const auto* constant = std::get_if<ConstI64>(&blocks[2].instructions[0]);
    ASSERT_NE(constant, nullptr);
    EXPECT_EQ(constant->result, ValueId{7});
    for (const auto index : {0u, 2u}) {
        ASSERT_TRUE(blocks[index].terminator.has_value());
        const auto* branch = std::get_if<BranchTerminator>(&*blocks[index].terminator);
        ASSERT_NE(branch, nullptr);
        EXPECT_EQ(branch->target, index == 0u ? BlockId{2} : BlockId{1});
    }
    expect_valid(program);
}

TEST(IRTypesTest, StoreMustMatchLocalType) {
    auto program = make_parameter_program();
    program.functions[0].blocks[0].instructions = {
        LoadLocal{ValueId{0}, LocalId{1}},
        StoreLocal{LocalId{0}, ValueId{0}}
    };
    expect_invalid(program, "store value type");
}

TEST(IRTypesTest, UnaryOperandMustMatchOperator) {
    auto program = make_valid_program();
    auto& instructions = program.functions[0].blocks[0].instructions;
    instructions = {
        ConstBool{ValueId{0}, true},
        Unary{ValueId{1}, UnaryOp::Negate, ValueId{0}}
    };
    expect_invalid(program, "invalid unary operand type");
    instructions[0] = ConstI64{ValueId{0}, 1};
    std::get<Unary>(instructions[1]).op = UnaryOp::LogicalNot;
    expect_invalid(program, "invalid unary operand type");
}

TEST(IRTypesTest, ArithmeticAndOrderingRequireIntegers) {
    auto program = make_valid_program();
    auto& instructions = program.functions[0].blocks[0].instructions;
    instructions = {
        ConstI64{ValueId{0}, 1},
        ConstBool{ValueId{1}, true},
        Binary{ValueId{2}, BinaryOp::Add, ValueId{0}, ValueId{1}}
    };
    expect_invalid(program, "two i64 operands");
    instructions[2] = Binary{ValueId{2}, BinaryOp::Less, ValueId{1}, ValueId{0}};
    expect_invalid(program, "two i64 operands");
}

TEST(IRTypesTest, EqualityAcceptsBooleansButRejectsMixedTypes) {
    auto program = make_valid_program();
    auto& function = program.functions[0];
    function.return_type = IRType::Bool;
    auto& block = function.blocks[0];
    block.instructions = {
        ConstBool{ValueId{0}, true},
        ConstBool{ValueId{1}, false},
        Binary{ValueId{2}, BinaryOp::NotEqual, ValueId{0}, ValueId{1}}
    };
    block.terminator = ReturnTerminator{ValueId{2}};
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    block.instructions[1] = ConstI64{ValueId{1}, 0};
    expect_invalid(program, "equality requires matching");
}

TEST(IRTypesTest, CallArgumentCount) {
    auto program = make_parameter_program();
    auto& instructions = program.functions[0].blocks[0].instructions;
    instructions = {
        ConstI64{ValueId{0}, 3},
        ConstBool{ValueId{1}, true},
        Call{std::nullopt, FunctionId{0}, {ValueId{0}}}
    };
    expect_invalid(program, "wrong argument count");
    auto& arguments = std::get<Call>(instructions[2]).arguments;
    arguments.push_back(ValueId{1});
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    arguments.push_back(ValueId{1});
    expect_invalid(program, "wrong argument count");
}

TEST(IRTypesTest, SecondCallArgumentType) {
    auto program = make_parameter_program();
    program.functions[0].blocks[0].instructions = {
        ConstI64{ValueId{0}, 3},
        Call{std::nullopt, FunctionId{0}, {ValueId{0}, ValueId{0}}}
    };
    expect_invalid(program, "wrong type for argument 1");
}

TEST(IRTypesTest, BranchRequiresBoolean) {
    auto program = make_conditional_program();
    program.functions[0].blocks[0].instructions[0] = ConstI64{ValueId{0}, 1};
    expect_invalid(program, "branch condition must be bool");
}

TEST(IRTypesTest, VoidReturnCannotHaveValue) {
    auto program = make_valid_program();
    auto& block = program.functions[0].blocks[0];
    block.instructions.push_back(ConstI64{ValueId{0}, 1});
    block.terminator = ReturnTerminator{ValueId{0}};
    expect_invalid(program, "void function returns a value");
}

TEST(IRTypesTest, NonVoidReturnRequiresValue) {
    auto program = make_valid_program();
    program.functions[0].return_type = IRType::I64;
    expect_invalid(program, "missing return value");
}

TEST(IRTypesTest, CallResultTypeComesFromCallee) {
    auto program = make_call_program();
    auto& caller = program.functions[0];
    caller.return_type = IRType::I64;
    caller.blocks[0].terminator = ReturnTerminator{ValueId{0}};
    ASSERT_NO_FATAL_FAILURE(expect_valid(program));
    caller.return_type = IRType::Bool;
    expect_invalid(program, "wrong return value type");
}

} // namespace
