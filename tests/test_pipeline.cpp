#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "ASTPrinter.hpp"
#include "ParserDriver.hpp"
#include "SemanticAnalyzer.hpp"
#include "TestUtils.hpp"
#include "WasmCodegen.hpp"
#include "WasmExecution.hpp"
#include "optimizer/AstOptimizer.hpp"

namespace {
namespace fs = std::filesystem;

void print_ast(Program& program, std::ostream& out) {
    AstPrinter printer(out);
    program.accept(printer);
}

void run_program(Program& program, SemanticModel& model, const std::string& routine_name,
                 const std::vector<std::string>& arguments, std::ostream& out) {
    out << "\n=== Execution (" << routine_name << ") ===\n";
    const auto* routine = model.global_scope().lookup_routine(routine_name, false);
    if (!routine || !routine->is_defined) {
        out << "Error: routine '" << routine_name << "' is not defined.\n";
        return;
    }

    std::string wat;
    try {
        WasmCodegen codegen;
        wat = codegen.generate_wat(program, model);
    } catch (const std::exception& error) {
        out << "WASM generation failed: " << error.what() << '\n';
        return;
    }

    const auto result = execute_wasm(wat, *routine, arguments, std::chrono::seconds{2});
    if (!result.stdout_text.empty()) {
        out << "=== Program Output ===\n" << result.stdout_text;
        if (result.stdout_text.back() != '\n') {
            out << '\n';
        }
    }
    if (!result.diagnostic.empty()) {
        out << result.diagnostic;
        if (result.diagnostic.back() != '\n') {
            out << '\n';
        }
    }

    std::visit([&out](const auto& value) {
        if constexpr (!std::is_same_v<std::decay_t<decltype(value)>, std::monostate>) {
            out << "Return value: " << std::boolalpha
                << std::setprecision(std::numeric_limits<double>::max_digits10) << value << '\n';
        }
    }, result.value);
    out << "Exit code: " << result.exit_code << '\n';
}

bool report_sample(const fs::path& sample, const std::string& routine_name,
                   const std::vector<std::string>& arguments, std::ostream& out) {
    ParserDriver parser;
    const bool parsed = parser.parse_file(sample.string());
    auto* program = dynamic_cast<Program*>(parser.get_ast());

    if (!parsed) {
        out << "=== Parsing Failed ===\n";
        for (const auto& error : parser.get_errors()) {
            out << "Error at " << error.location.row << ':' << error.location.column
                << " - " << error.message << '\n';
        }
        if (program) {
            out << "\n=== Partial AST after recovery ===\n";
            print_ast(*program, out);
        }
        return true;
    }
    if (!program) {
        out << "Error: parser returned no program.\n";
        return false;
    }

    out << "=== AST ===\n";
    print_ast(*program, out);

    SemanticAnalyzer analyzer;
    const bool valid = analyzer.analyze(program);
    out << (valid ? "\n=== Semantic Analysis OK ===\n" : "\n=== Semantic Analysis Failed ===\n");
    analyzer.get_diagnostics().print(out);
    if (!valid) {
        return true;
    }

    auto& model = analyzer.get_model();
    AstOptimizer optimizer(model);
    if (optimizer.optimize(program)) {
        out << "\n=== Optimized AST ===\n";
        print_ast(*program, out);

        SemanticAnalyzer reanalyzer;
        if (!reanalyzer.analyze(program)) {
            out << "\n=== Semantic Analysis of Optimized AST Failed ===\n";
            reanalyzer.get_diagnostics().print(out);
            return false;
        }
    } else {
        out << "\n=== Optimization ===\nAST unchanged.\n";
    }

    out.flush();
    run_program(*program, model, routine_name, arguments, out);
    return true;
}
}

int main(int argc, char** argv) {
    std::vector<fs::path> samples;
    if (argc > 1) {
        const fs::path name(argv[1]);
        if (!name.has_filename() || name.has_parent_path() || name == "." || name == "..") {
            std::cerr << "Usage: test_pipeline [sample.imp [routine [args...]]]\n";
            return 1;
        }
        samples.emplace_back(resolve_path(name.string()));
    } else {
        /*
        for (const auto& entry : fs::directory_iterator(find_tests_dir() / "samples")) {
            if (entry.is_regular_file() && entry.path().extension() == ".imp") {
                samples.push_back(entry.path());
            }
        }
        std::sort(samples.begin(), samples.end());
        */
        // Run the presentation samples in demo order by default.
        samples = {
            resolve_path("03_expressions.imp"),
            resolve_path("04_types_and_casting.imp"),
            resolve_path("08_for_loop.imp"),
            resolve_path("16_records.imp"),
            resolve_path("20_array_of_array.imp"),
            resolve_path("15_graph_dfs.imp"),
            resolve_path("17_array_return.imp"),
            resolve_path("22_syntax_error_recovery.imp"),
            resolve_path("27_semantic_scopes_readonly.imp"),
            resolve_path("30_optimization_passes.imp"),
        };
    }

    const std::string routine = argc > 2 ? argv[2] : "main";
    std::vector<std::string> arguments;
    for (int index = 3; index < argc; ++index) {
        arguments.emplace_back(argv[index]);
    }

    const auto output_dir = test_output_dir();
    bool ok = true;
    for (const auto& sample : samples) {
        const auto output_path = output_dir / (sample.stem().string() + ".txt");
        std::ofstream out(output_path);
        if (!out) {
            std::cerr << "Cannot open report " << output_path << '\n';
            ok = false;
            continue;
        }

        std::cout << sample.filename() << " -> " << output_path << '\n';
        try {
            if (!report_sample(sample, routine, arguments, out)) {
                ok = false;
            }
        } catch (const std::exception& error) {
            out << "\nPipeline failed: " << error.what() << '\n';
            ok = false;
        }
        out.close();
        if (!out) {
            std::cerr << "Cannot write report " << output_path << '\n';
            ok = false;
        }
    }
    return ok ? 0 : 1;
}
