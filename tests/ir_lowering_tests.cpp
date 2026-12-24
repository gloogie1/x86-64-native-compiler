#include "compiler/ir/ir.hpp"
#include "compiler/ir/ir_lowering.hpp"
#include "compiler/ir/ir_printer.hpp"
#include "compiler/ir/ir_verifier.hpp"

#include "compiler/lexer/lexer.hpp"
#include "compiler/parser/parser.hpp"
#include "compiler/semantic/semantic_analyzer.hpp"
#include "compiler/source/source_file.hpp"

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

    if (auto error = compiler::ir::verify_ir(ir)) {
        FAIL() << "Invalid lowered IR: " << error->message
               << "\nSource:\n" << source;
    }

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

// Scope and shadowing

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

    // The inner assignment changes the inner x. The final return reads the outer x.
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

    // The initializer reads the outer x before the inner binding takes effect.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.bool true
    br_if %v1, bb1, bb2
bb1:
    %v2 = load $l0
    %v3 = const.i64 5
    %v4 = add %v2, %v3
    store $l1, %v4
    %v5 = load $l1
    %v6 = const.i64 2
    %v7 = mul %v5, %v6
    store $l1, %v7
    br bb2
bb2:
    %v8 = load $l0
    ret %v8
}
)";

    expect_lowering(source, expected);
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

    // The return skips y = 30. The false edge still exists before constant folding.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    %v1 = const.bool true
    br_if %v1, bb1, bb2
bb1:
    %v2 = const.i64 20
    store $l1, %v2
    %v3 = load $l0
    %v4 = load $l1
    %v5 = add %v3, %v4
    ret %v5
bb2:
    %v6 = const.i64 40
    store $l0, %v6
    %v7 = load $l0
    ret %v7
}
)";

    expect_lowering(source, expected);
}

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

    // Each declaration gets a fresh local ID, including the two separate y bindings.
    const std::string expected = R"(fn @main($l0: i64) -> i64 {
bb0:
    %v0 = const.i64 10
    store $l1, %v0
    %v1 = const.bool true
    br_if %v1, bb1, bb2
bb1:
    %v2 = const.i64 20
    store $l2, %v2
    %v3 = load $l1
    %v4 = load $l2
    %v5 = add %v3, %v4
    store $l1, %v5
    br bb2
bb2:
    %v6 = const.bool true
    br_if %v6, bb3, bb4
bb3:
    %v7 = const.i64 30
    store $l3, %v7
    %v8 = load $l1
    %v9 = load $l3
    %v10 = add %v8, %v9
    store $l1, %v10
    br bb4
bb4:
    %v11 = const.i64 40
    store $l4, %v11
    %v12 = load $l0
    %v13 = load $l1
    %v14 = add %v12, %v13
    %v15 = load $l4
    %v16 = add %v14, %v15
    ret %v16
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, StandaloneBlockReturn) {
    const std::string source = R"(
fn main() -> i64 {
    {
        return 7;
        return 8;
    }
    return 9;
}
)";

    // A plain block shares the current basic block. Both statement loops must stop.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 7
    ret %v0
}
)";

    expect_lowering(source, expected);
}


// A. Function calls and termination

TEST(IRLoweringTest, ImplicitVoidReturn) {
    const std::string source = R"(
fn noop() -> void {
}
)";

    // An empty body still needs a terminator.
    const std::string expected = R"(fn @noop() -> void {
bb0:
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ExplicitVoidReturn) {
    const std::string source = R"(
fn noop() -> void {
    return;
}
)";

    // The explicit return already closed the entry block.
    const std::string expected = R"(fn @noop() -> void {
bb0:
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ImplicitReturnAfterStatements) {
    const std::string source = R"(
fn example() -> void {
    let x: i64 = 10;
}
)";

    // The implicit return comes after the last store.
    const std::string expected = R"(fn @example() -> void {
bb0:
    %v0 = const.i64 10
    store $l0, %v0
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, StatementsAfterReturnIgnored) {
    const std::string source = R"(
fn main() -> i64 {
    return 7;
    return 8;
}
)";

    // The second literal never gets an instruction or a value ID.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 7
    ret %v0
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ForwardFunctionCall) {
    const std::string source = R"(
fn main() -> i64 {
    return twice(3);
}

fn twice(x: i64) -> i64 {
    return x + x;
}
)";

    // Resolve the later declaration by ID. Value numbering restarts in twice.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 3
    %v1 = call @f1(%v0)
    ret %v1
}

fn @twice($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = load $l0
    %v2 = add %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, VoidFunctionCall) {
    const std::string source = R"(
fn main() -> i64 {
    ping();
    return 42;
}

fn ping() -> void {
}
)";

    // The void call produces no result. The constant gets the first value ID.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    call @f1()
    %v0 = const.i64 42
    ret %v0
}

fn @ping() -> void {
bb0:
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, MissingNonVoidReturn) {
    const std::string source = R"(
fn example(x: i64) -> i64 {
    if (x > 0) {
        return 42;
    }
}
)";

    // The false path reaches the end. Move this case to semantic tests when
    // the analyzer checks that every path returns a value.
    const auto ast = parse_checked(source);
    compiler::ir::IRLowerer lowerer;

    try {
        lowerer.lower_program(ast);
        FAIL() << "Expected lowering to reject non-void fallthrough";
    } catch (const std::logic_error& error) {
        EXPECT_STREQ(error.what(), "Non-void function reached end without returning a value");
    }
}

TEST(IRLoweringTest, NestedCallArguments) {
    const std::string source = R"(
fn main() -> i64 {
    return subtract(identity(9), identity(2));
}

fn identity(x: i64) -> i64 {
    return x;
}

fn subtract(a: i64, b: i64) -> i64 {
    return a - b;
}
)";

    // Evaluate the two inner calls left to right, then pass their results in source order.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 9
    %v1 = call @f1(%v0)
    %v2 = const.i64 2
    %v3 = call @f1(%v2)
    %v4 = call @f2(%v1, %v3)
    ret %v4
}

fn @identity($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    ret %v0
}

fn @subtract($l0: i64, $l1: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = load $l1
    %v2 = sub %v0, %v1
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, DiscardedExpressionResults) {
    const std::string source = R"(
fn answer() -> i64 {
    return 42;
}

fn run() -> void {
    answer();
    2 + 3;
}
)";

    // Both expressions produce values even though the statements discard them.
    const std::string expected = R"(fn @answer() -> i64 {
bb0:
    %v0 = const.i64 42
    ret %v0
}

fn @run() -> void {
bb0:
    %v0 = call @f0()
    %v1 = const.i64 2
    %v2 = const.i64 3
    %v3 = add %v1, %v2
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, RecursiveFunctionCall) {
    const std::string source = R"(
fn countdown(n: i64) -> i64 {
    if (n == 0) {
        return 0;
    }
    return countdown(n - 1);
}
)";

    // The recursive path calls the same function ID with the decremented argument.
    const std::string expected = R"(fn @countdown($l0: i64) -> i64 {
bb0:
    %v0 = load $l0
    %v1 = const.i64 0
    %v2 = eq %v0, %v1
    br_if %v2, bb1, bb2
bb1:
    %v3 = const.i64 0
    ret %v3
bb2:
    %v4 = load $l0
    %v5 = const.i64 1
    %v6 = sub %v4, %v5
    %v7 = call @f0(%v6)
    ret %v7
}
)";

    expect_lowering(source, expected);
}


// B. Branches and returns

TEST(IRLoweringTest, IfWithoutElse) {
    const std::string source = R"(
fn choose(flag: bool) -> i64 {
    let x: i64 = 1;
    if (flag) {
        x = 2;
    }
    return x;
}
)";

    // The false branch goes straight to the continuation. Both paths share x.
    const std::string expected = R"(fn @choose($l0: bool) -> i64 {
bb0:
    %v0 = const.i64 1
    store $l1, %v0
    %v1 = load $l0
    br_if %v1, bb1, bb2
bb1:
    %v2 = const.i64 2
    store $l1, %v2
    br bb2
bb2:
    %v3 = load $l1
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, IfElseBothFallThrough) {
    const std::string source = R"(
fn choose(flag: bool) -> i64 {
    let x: i64;
    if (flag) {
        x = 10;
    } else {
        x = 20;
    }
    return x;
}
)";

    // Both assignments write to the same local. The two open paths need one continuation.
    const std::string expected = R"(fn @choose($l0: bool) -> i64 {
bb0:
    %v0 = load $l0
    br_if %v0, bb1, bb2
bb1:
    %v1 = const.i64 10
    store $l1, %v1
    br bb3
bb2:
    %v2 = const.i64 20
    store $l1, %v2
    br bb3
bb3:
    %v3 = load $l1
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, OnlyThenBranchReturns) {
    const std::string source = R"(
fn choose(flag: bool) -> i64 {
    let x: i64;
    if (flag) {
        return 10;
    } else {
        x = 20;
    }
    return x;
}
)";

    // Only the else path reaches the final load. Give each branch one terminator.
    const std::string expected = R"(fn @choose($l0: bool) -> i64 {
bb0:
    %v0 = load $l0
    br_if %v0, bb1, bb2
bb1:
    %v1 = const.i64 10
    ret %v1
bb2:
    %v2 = const.i64 20
    store $l1, %v2
    br bb3
bb3:
    %v3 = load $l1
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, OnlyElseBranchReturns) {
    const std::string source = R"(
fn choose(flag: bool) -> i64 {
    let x: i64;
    if (flag) {
        x = 10;
    } else {
        return 20;
    }
    return x;
}
)";

    // The then path now owns the only edge into the continuation.
    const std::string expected = R"(fn @choose($l0: bool) -> i64 {
bb0:
    %v0 = load $l0
    br_if %v0, bb1, bb2
bb1:
    %v1 = const.i64 10
    store $l1, %v1
    br bb3
bb2:
    %v2 = const.i64 20
    ret %v2
bb3:
    %v3 = load $l1
    ret %v3
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, IfElseBothReturn) {
    const std::string source = R"(
fn choose(flag: bool) -> i64 {
    if (flag) {
        return 10;
    } else {
        return 20;
    }
    return 30;
}
)";

    // Both paths return. No merge block or instructions for return 30 should remain.
    const std::string expected = R"(fn @choose($l0: bool) -> i64 {
bb0:
    %v0 = load $l0
    br_if %v0, bb1, bb2
bb1:
    %v1 = const.i64 10
    ret %v1
bb2:
    %v2 = const.i64 20
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ImplicitVoidReturnAfterIf) {
    const std::string source = R"(
fn run(stop: bool) -> void {
    if (stop) {
        return;
    }
}
)";

    // The true path returns explicitly. The false path gets the implicit return.
    const std::string expected = R"(fn @run($l0: bool) -> void {
bb0:
    %v0 = load $l0
    br_if %v0, bb1, bb2
bb1:
    ret
bb2:
    ret
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, NestedIfMerge) {
    const std::string source = R"(
fn choose(a: bool, b: bool) -> i64 {
    let x: i64 = 0;
    if (a) {
        if (b) {
            x = 1;
        }
    } else {
        x = 2;
    }
    return x;
}
)";

    // The inner merge is the exit of the outer then branch. Blocks print in ID order.
    const std::string expected = R"(fn @choose($l0: bool, $l1: bool) -> i64 {
bb0:
    %v0 = const.i64 0
    store $l2, %v0
    %v1 = load $l0
    br_if %v1, bb1, bb2
bb1:
    %v2 = load $l1
    br_if %v2, bb3, bb4
bb2:
    %v4 = const.i64 2
    store $l2, %v4
    br bb5
bb3:
    %v3 = const.i64 1
    store $l2, %v3
    br bb4
bb4:
    br bb5
bb5:
    %v5 = load $l2
    ret %v5
}
)";

    expect_lowering(source, expected);
}


// C. Loop conditions and back edges

TEST(IRLoweringTest, WhileLoop) {
    const std::string source = R"(
fn main() -> i64 {
    let x: i64 = 0;
    while (x < 10) {
        x = x + 1;
    }
    return x;
}
)";

    // Initialize x once. Reload it for each condition check, including the first one.
    const std::string expected = R"(fn @main() -> i64 {
bb0:
    %v0 = const.i64 0
    store $l0, %v0
    br bb1
bb1:
    %v1 = load $l0
    %v2 = const.i64 10
    %v3 = lt %v1, %v2
    br_if %v3, bb2, bb3
bb2:
    %v4 = load $l0
    %v5 = const.i64 1
    %v6 = add %v4, %v5
    store $l0, %v6
    br bb1
bb3:
    %v7 = load $l0
    ret %v7
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, WhileBodyReturns) {
    const std::string source = R"(
fn first(flag: bool) -> i64 {
    while (flag) {
        return 1;
    }
    return 0;
}
)";

    // A returning body has no back edge. The loop can still execute zero times.
    const std::string expected = R"(fn @first($l0: bool) -> i64 {
bb0:
    br bb1
bb1:
    %v0 = load $l0
    br_if %v0, bb2, bb3
bb2:
    %v1 = const.i64 1
    ret %v1
bb3:
    %v2 = const.i64 0
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, WhileWithNestedIf) {
    const std::string source = R"(
fn search(n: i64) -> i64 {
    while (n > 0) {
        if (n == 2) {
            return n;
        }
        n = n - 1;
    }
    return 0;
}
)";

    // Only the path through the decrement loops back. The other path leaves the function.
    const std::string expected = R"(fn @search($l0: i64) -> i64 {
bb0:
    br bb1
bb1:
    %v0 = load $l0
    %v1 = const.i64 0
    %v2 = gt %v0, %v1
    br_if %v2, bb2, bb3
bb2:
    %v3 = load $l0
    %v4 = const.i64 2
    %v5 = eq %v3, %v4
    br_if %v5, bb4, bb5
bb3:
    %v10 = const.i64 0
    ret %v10
bb4:
    %v6 = load $l0
    ret %v6
bb5:
    %v7 = load $l0
    %v8 = const.i64 1
    %v9 = sub %v7, %v8
    store $l0, %v9
    br bb1
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, WhileExitGetsImplicitReturn) {
    const std::string source = R"(
fn drain(n: i64) -> void {
    while (n > 0) {
        n = n - 1;
    }
}
)";

    // The implicit return belongs to the exit block. The body still has its back edge.
    const std::string expected = R"(fn @drain($l0: i64) -> void {
bb0:
    br bb1
bb1:
    %v0 = load $l0
    %v1 = const.i64 0
    %v2 = gt %v0, %v1
    br_if %v2, bb2, bb3
bb2:
    %v3 = load $l0
    %v4 = const.i64 1
    %v5 = sub %v3, %v4
    store $l0, %v5
    br bb1
bb3:
    ret
}
)";

    expect_lowering(source, expected);
}


// D. Short-circuit expressions

TEST(IRLoweringTest, ShortCircuitAnd) {
    const std::string source = R"(
fn both(a: bool, b: bool) -> bool {
    return a && b;
}
)";

    // If a is false, the stored left value is already the result. Otherwise evaluate b.
    const std::string expected = R"(fn @both($l0: bool, $l1: bool) -> bool {
bb0:
    %v0 = load $l0
    store $l2, %v0
    br_if %v0, bb1, bb2
bb1:
    %v1 = load $l1
    store $l2, %v1
    br bb2
bb2:
    %v2 = load $l2
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ShortCircuitOr) {
    const std::string source = R"(
fn either(a: bool, b: bool) -> bool {
    return a || b;
}
)";

    // The OR operator skips the right operand when a is true.
    const std::string expected = R"(fn @either($l0: bool, $l1: bool) -> bool {
bb0:
    %v0 = load $l0
    store $l2, %v0
    br_if %v0, bb2, bb1
bb1:
    %v1 = load $l1
    store $l2, %v1
    br bb2
bb2:
    %v2 = load $l2
    ret %v2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ShortCircuitAndGuardsDivision) {
    const std::string source = R"(
fn safe(x: i64) -> bool {
    return x != 0 && 10 / x > 1;
}
)";

    // The zero path must bypass the entire block containing the division.
    const std::string expected = R"(fn @safe($l0: i64) -> bool {
bb0:
    %v0 = load $l0
    %v1 = const.i64 0
    %v2 = ne %v0, %v1
    store $l1, %v2
    br_if %v2, bb1, bb2
bb1:
    %v3 = const.i64 10
    %v4 = load $l0
    %v5 = div %v3, %v4
    %v6 = const.i64 1
    %v7 = gt %v5, %v6
    store $l1, %v7
    br bb2
bb2:
    %v8 = load $l1
    ret %v8
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ShortCircuitOrGuardsCall) {
    const std::string source = R"(
fn main(ready: bool) -> bool {
    return ready || check();
}

fn check() -> bool {
    return true;
}
)";

    // Only the false path may call check. A call in the entry block would be unconditional.
    const std::string expected = R"(fn @main($l0: bool) -> bool {
bb0:
    %v0 = load $l0
    store $l1, %v0
    br_if %v0, bb2, bb1
bb1:
    %v1 = call @f1()
    store $l1, %v1
    br bb2
bb2:
    %v2 = load $l1
    ret %v2
}

fn @check() -> bool {
bb0:
    %v0 = const.bool true
    ret %v0
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, NestedShortCircuit) {
    const std::string source = R"(
fn decide(a: bool, b: bool, c: bool) -> bool {
    return a && (b || c);
}
)";

    // The inner OR and outer AND need distinct locals. The inner result feeds the outer merge.
    const std::string expected = R"(fn @decide($l0: bool, $l1: bool, $l2: bool) -> bool {
bb0:
    %v0 = load $l0
    store $l3, %v0
    br_if %v0, bb1, bb2
bb1:
    %v1 = load $l1
    store $l4, %v1
    br_if %v1, bb4, bb3
bb2:
    %v4 = load $l3
    ret %v4
bb3:
    %v2 = load $l2
    store $l4, %v2
    br bb4
bb4:
    %v3 = load $l4
    store $l3, %v3
    br bb2
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ShortCircuitIfCondition) {
    const std::string source = R"(
fn choose(a: bool, b: bool, c: bool) -> i64 {
    if ((a && b) || c) {
        return 1;
    }
    return 0;
}
)";

    // The AND merge starts the OR. The OR merge is where the if chooses a path.
    const std::string expected = R"(fn @choose($l0: bool, $l1: bool, $l2: bool) -> i64 {
bb0:
    %v0 = load $l0
    store $l3, %v0
    br_if %v0, bb1, bb2
bb1:
    %v1 = load $l1
    store $l3, %v1
    br bb2
bb2:
    %v2 = load $l3
    store $l4, %v2
    br_if %v2, bb4, bb3
bb3:
    %v3 = load $l2
    store $l4, %v3
    br bb4
bb4:
    %v4 = load $l4
    br_if %v4, bb5, bb6
bb5:
    %v5 = const.i64 1
    ret %v5
bb6:
    %v6 = const.i64 0
    ret %v6
}
)";

    expect_lowering(source, expected);
}

TEST(IRLoweringTest, ShortCircuitWhileCondition) {
    const std::string source = R"(
fn drain(active: bool, n: i64) -> i64 {
    while (active && n > 0) {
        n = n - 1;
    }
    return n;
}
)";

    // Reevaluate the entire condition on each iteration. Choose the body or exit at the logical merge.
    const std::string expected = R"(fn @drain($l0: bool, $l1: i64) -> i64 {
bb0:
    br bb1
bb1:
    %v0 = load $l0
    store $l2, %v0
    br_if %v0, bb4, bb5
bb2:
    %v5 = load $l1
    %v6 = const.i64 1
    %v7 = sub %v5, %v6
    store $l1, %v7
    br bb1
bb3:
    %v8 = load $l1
    ret %v8
bb4:
    %v1 = load $l1
    %v2 = const.i64 0
    %v3 = gt %v1, %v2
    store $l2, %v3
    br bb5
bb5:
    %v4 = load $l2
    br_if %v4, bb2, bb3
}
)";

    expect_lowering(source, expected);
}
