#include "compiler/ir/ir.hpp"
#include "compiler/ir/ir_lowering.hpp"
#include "compiler/ir/ir_printer.hpp"

#include "compiler/lexer/lexer.hpp"
#include "compiler/parser/parser.hpp"
#include "compiler/semantic/semantic_analyzer.hpp"
#include "compiler/source/source_file.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <gtest/gtest.h>


compiler::Program parse_checked(const std::string& text) {
    compiler::SourceFile source{"test.xc", text};
    compiler::Lexer lexer{source};
    std::vector<compiler::Token> tokens;

    while (true) {
        compiler::LexResult result = lexer.next();

        if (auto* error = std::get_if<compiler::LexError>(&result)) {
            throw std::runtime_error("Lexing failed: " + error->message);
        }

        compiler::Token token = std::get<compiler::Token>(result);
        bool is_eof = token.kind == compiler::TokenKind::Eof;

        tokens.push_back(std::move(token));

        if (is_eof) {
            break;
        }
    }

    compiler::Parser parser{source, std::move(tokens)};
    compiler::ProgramParseResult parsed = parser.parse_program();

    if (auto* error = std::get_if<compiler::ParseError>(&parsed)) {
        throw std::runtime_error(
            "Parsing failed: " + error->message +
            "\nOffset: " + std::to_string(error->span.begin) +
            "\nSource:\n" + text
        );
    }

    compiler::Program program = std::get<compiler::Program>(std::move(parsed));

    compiler::SemanticAnalyzer analyzer;
    if (auto error = analyzer.analyze(program)) {
        throw std::runtime_error("Semantic analysis failed: " + error->message);
    }

    return program;
}

void expect_lowering(const std::string& source, const std::string& expected) {
    auto ast = parse_checked(source);

    compiler::ir::IRLowerer lowerer;
    auto ir = lowerer.lower_program(ast);

    const std::string actual = compiler::ir::dump_ir(ir);

    EXPECT_EQ(actual, expected)
        << "\nExpected IR:\n" << expected
        << "\nActual IR:\n" << actual;
}

void expect_block_lowering(const std::string& source, const std::string& expected) {
    auto ast = parse_checked(source);

    for (auto& function : ast.functions) {
        for (auto& stmt : function.body->statements) {
            if (auto* node = dynamic_cast<compiler::IfStmt*>(stmt.get())) {
                const auto* condition =
                    dynamic_cast<const compiler::BoolLiteralExpr*>(node->condition.get());

                ASSERT_NE(condition, nullptr);
                ASSERT_TRUE(condition->value);
                ASSERT_EQ(node->else_branch, nullptr);

                compiler::StmtPtr block = std::move(node->then_branch);
                stmt = std::move(block);
            }
        }
    }

    compiler::ir::IRLowerer lowerer;
    auto ir = lowerer.lower_program(ast);

    const std::string actual = compiler::ir::dump_ir(ir);

    EXPECT_EQ(actual, expected)
        << "\nExpected IR:\n" << expected
        << "\nActual IR:\n" << actual;
}

TEST(IRLoweringTest, IntegerConstantReturn) {
    const std::string source = R"(
fn main() -> i64 {
    return 42;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 42
    ret %v0
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, BooleanConstantReturn) {
    const std::string source = R"(
fn main() -> bool {
    return true;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.bool true
    ret %v0
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, MultipleFunctions) {
    const std::string source = R"(
fn first() -> i64 {
    return 10;
}

fn second() -> i64 {
    return 20;
}
)";

    const std::string expected = R"(fn @first() -> i64 {
bb0:
    %v0 = const.i64 10
    ret %v0
}

fn @second() -> i64 {
bb0:
    %v0 = const.i64 20
    ret %v0
}
)";

    expect_lowering(source, expected);
}


TEST(IRLoweringTest, UnaryNegation) {
    const std::string source = R"(
fn main() -> i64 {
    return -42;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 42
    %v1 = neg %v0
    ret %v1
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, UnaryLogicalNot) {
    const std::string source = R"(
fn main() -> bool {
    return !true;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.bool true
    %v1 = not %v0
    ret %v1
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, NestedUnary) {
    const std::string source = R"(
fn main() -> i64 {
    return --42;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 42
    %v1 = neg %v0
    %v2 = neg %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}


TEST(IRLoweringTest, BinaryAddition) {
    const std::string source = R"(
fn main() -> i64 {
    return 10 + 20;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    %v1 = const.i64 20
    %v2 = add %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, NestedArithmetic) {
    const std::string source = R"(
fn main() -> i64 {
    return (10 + 20) * 3;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    %v1 = const.i64 20
    %v2 = add %v0, %v1
    %v3 = const.i64 3
    %v4 = mul %v2, %v3
    ret %v4
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, BinaryComparison) {
    const std::string source = R"(
fn main() -> bool {
    return 10 < 20;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.i64 10
    %v1 = const.i64 20
    %v2 = lt %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, BinaryEquality) {
    const std::string source = R"(
fn main() -> bool {
    return true == false;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.bool true
    %v1 = const.bool false
    %v2 = eq %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, MixedUnaryBinary) {
    const std::string source = R"(
fn main() -> i64 {
    return -10 + 20;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    %v1 = neg %v0
    %v2 = const.i64 20
    %v3 = add %v1, %v2
    ret %v3
}
)";

    expect_lowering(source, expected);
}


TEST(IRLoweringTest, RemainingArithmeticOperators) {
    const std::string source = R"(
fn main() -> i64 {
    return ((20 - 5) / 3) % 2;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 20
    %v1 = const.i64 5
    %v2 = sub %v0, %v1
    %v3 = const.i64 3
    %v4 = div %v2, %v3
    %v5 = const.i64 2
    %v6 = rem %v4, %v5
    ret %v6
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, RemainingComparisonOperators) {
    const std::string source = R"(
fn main() -> bool {
    let a: bool = 10 <= 20;
    let b: bool = 10 > 20;
    let c: bool = 10 >= 20;
    return 10 != 20;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.i64 10
    %v1 = const.i64 20
    %v2 = le %v0, %v1
    store $l0, %v2
    %v3 = const.i64 10
    %v4 = const.i64 20
    %v5 = gt %v3, %v4
    store $l1, %v5
    %v6 = const.i64 10
    %v7 = const.i64 20
    %v8 = ge %v6, %v7
    store $l2, %v8
    %v9 = const.i64 10
    %v10 = const.i64 20
    %v11 = ne %v9, %v10
    ret %v11
}
)";

    expect_lowering(source, expected);
}


TEST(IRLoweringTest, InitializedLocal) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 42;
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 42
    store $l0, %v0
    %v1 = load $l0
    ret %v1
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, DeclarationWithoutInitializer) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64;
    x = 42;
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 42
    store $l0, %v0
    %v1 = load $l0
    ret %v1
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, BooleanLocal) {
    const std::string source = R"(
fn main() -> bool {
    let flag: bool = true;
    return !flag;
}
)";

    const std::string expected = R"(fn @main() -> bool {
bb0:
    %v0 = const.bool true
    store $l0, %v0
    %v1 = load $l0
    %v2 = not %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, LocalAssignment) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    x = 20;
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.i64 20
    store $l0, %v1
    %v2 = load $l0
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, SelfReferentialAssignment) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    x = x + 5;
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = load $l0
    %v2 = const.i64 5
    %v3 = add %v1, %v2
    store $l0, %v3
    %v4 = load $l0
    ret %v4
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, MultipleLocals) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    let y: i64 = 20;
    return x + y;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.i64 20
    store $l1, %v1
    %v2 = load $l0
    %v3 = load $l1
    %v4 = add %v2, %v3
    ret %v4
}
)";

    expect_lowering(source, expected);
}


TEST(IRLoweringTest, ParameterRead) {
    const std::string source = R"(
fn main(x: i64) -> i64 {
    return x;
}
)";

    const std::string expected = R"(fn @main($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    ret %v0
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, MultipleParameters) {
    const std::string source = R"(
fn subtract(a: i64, b: i64) -> i64 {
    return a - b;
}
)";

    const std::string expected = R"(fn @subtract($l0: i64, $l1: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = load $l1
    %v2 = sub %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ParameterAndLocal) {
    const std::string source = R"(
fn main(x: i64) -> i64 {
    let y: i64 = x + 5;
    return y;
}
)";

    const std::string expected = R"(fn @main($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = const.i64 5
    %v2 = add %v0, %v1
    store $l1, %v2
    %v3 = load $l1
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ParameterAssignment) {
    const std::string source = R"(
fn main(x: i64) -> i64 {
    x = x + 1;
    return x;
}
)";

    const std::string expected = R"(fn @main($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = const.i64 1
    %v2 = add %v0, %v1
    store $l0, %v2
    %v3 = load $l0
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, NestedScope) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    {
        let y: i64 = 20;
        x = x + y;
    }
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.i64 20
    store $l1, %v1
    %v2 = load $l0
    %v3 = load $l1
    %v4 = add %v2, %v3
    store $l0, %v4
    %v5 = load $l0
    ret %v5
}
)";

    expect_lowering(source, expected);
}

/*not completed yet finish the remaining lowering first 
TEST(IRLoweringTest, VariableShadowing) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    if (true) {
        let x: i64 = 20;
        x = x + 5;
    }
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.bool true
    br_if %v1, bb1, bb2
bb1:
    %v2 = const.i64 20
    store $l1, %v2
    %v3 = load $l1
    %v4 = const.i64 5
    %v5 = add %v3, %v4
    store $l1, %v5
    br bb2
bb2:
    %v6 = load $l0
    ret %v6
}
)";

    expect_lowering(source, expected);
}


/*
TEST(IRLoweringTest, ShadowingInitializer) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    if (true) {
        let x: i64 = x + 5;
        x = x * 2;
    }
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:

}
)";

    expect_block_lowering(source, expected);
}

TEST(IRLoweringTest, NestedBlockReturn) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 10;
    if (true) {
        let y: i64 = 20;
        return x + y;
        y = 30;
    }
    x = 40;
    return x;
}
)";

    const std::string expected = R"(fn @main() -> i64 {
bb0:

}
)";

    expect_block_lowering(source, expected);
}

//complete yourself
TEST(IRLoweringTest, LocalIdUniquenessAcrossScopes) {
    const std::string source = R"(
fn main(a: i64) -> i64 {
    let x: i64 = 10;
    if (true) {
        let y: i64 = 20;
        x = x + y;
    }
    if (true) {
        let y: i64 = 30;
        x = x + y;
    }
    let z: i64 = 40;
    return a + x + z;
}
)";

    const std::string expected = R"(fn @main($l0: i64) -> i64 {
bb0:

}
)";

    expect_block_lowering(source, expected);
}
*/