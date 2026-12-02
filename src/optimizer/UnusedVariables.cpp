#include "UnusedVariables.hpp"
#include "OptimizerUtils.hpp"
#include <algorithm>

namespace {

const VariableSymbol* direct_assignment_target(const AssignStatement* assignment,
                                               const SemanticModel& model) {
    const auto* identifier = dynamic_cast<const Identifier*>(assignment->target.get());
    return identifier ? model.variable_of(identifier) : nullptr;
}

const VariableSymbol* discardable_declaration(const VariableDeclaration* variable,
                                              const SemanticModel& model) {
    const auto* symbol = model.variable_of(variable);
    // Creating an aggregate can fail when linear memory is exhausted.
    if (symbol && symbol->type && !TypeCompatibility::is_aggregate(symbol->type) &&
        optimizer_utils::can_discard_evaluation(variable->expression.get(), model)) {
        return symbol;
    }
    return nullptr;
}

} // namespace

bool UnusedVariableEliminator::run(Program* program) {
    if (!program) return false;

    m_changed = false;
    for (auto& declaration : program->declarations) {
        if (auto* routine = dynamic_cast<RoutineDeclaration*>(declaration.get())) {
            m_discardable_targets.clear();
            std::unordered_set<const VariableSymbol*> required;
            for (const auto& statement : routine->body) {
                analyze_references(statement.get(), required);
            }
            for (const auto* symbol : required) {
                m_discardable_targets.erase(symbol);
            }
            m_used.clear();
            eliminate_in_statements(routine->body);
        }
    }
    return m_changed;
}

void UnusedVariableEliminator::analyze_references(
    const AstNode* node, std::unordered_set<const VariableSymbol*>& required) {
    if (const auto* variable = dynamic_cast<const VariableDeclaration*>(node)) {
        if (const auto* symbol = discardable_declaration(variable, m_model)) {
            m_discardable_targets.insert(symbol);
        }
    } else if (const auto* assignment = dynamic_cast<const AssignStatement*>(node)) {
        if (const auto* symbol = direct_assignment_target(assignment, m_model)) {
            // A direct target is not a read, but its RHS must still be safe to skip.
            if (!optimizer_utils::can_discard_evaluation(assignment->value.get(), m_model)) {
                required.insert(symbol);
            }
            analyze_references(assignment->value.get(), required);
            return;
        }
    } else if (const auto* identifier = dynamic_cast<const Identifier*>(node)) {
        if (const auto* symbol = m_model.variable_of(identifier)) {
            required.insert(symbol);
        }
    }
    optimizer_utils::for_each_child(node, [&](const AstNode* child) { analyze_references(child, required); });
}

void UnusedVariableEliminator::eliminate_in_statements(
    std::vector<std::unique_ptr<AstNode>>& statements) {
    for (auto it = statements.rbegin(); it != statements.rend(); ++it) {
        auto& statement = *it;
        bool discard = false;
        if (auto* variable = dynamic_cast<VariableDeclaration*>(statement.get())) {
            const auto* symbol = discardable_declaration(variable, m_model);
            discard = symbol && !m_used.contains(symbol);
        } else if (auto* assignment = dynamic_cast<AssignStatement*>(statement.get())) {
            discard = m_discardable_targets.contains(direct_assignment_target(assignment, m_model));
        }
        if (discard) {
            optimizer_utils::forget_subtree(m_model, statement.get());
            statement.reset();
            m_changed = true;
            continue;
        }

        if (auto* branch = dynamic_cast<IfStatement*>(statement.get())) {
            eliminate_in_statements(branch->then_body);
            eliminate_in_statements(branch->else_body);
            collect_uses(branch->condition.get());
        } else if (auto* loop = dynamic_cast<WhileStatement*>(statement.get())) {
            eliminate_in_statements(loop->body);
            collect_uses(loop->condition.get());
        } else if (auto* loop = dynamic_cast<ForStatement*>(statement.get())) {
            eliminate_in_statements(loop->body);
            collect_uses(loop->range_start.get());
            collect_uses(loop->range_end.get());
        } else {
            collect_uses(statement.get());
        }
    }

    std::erase_if(statements, [](const auto& statement) { return !statement; });
}

void UnusedVariableEliminator::collect_uses(const AstNode* node) {
    if (const auto* identifier = dynamic_cast<const Identifier*>(node)) {
        if (const auto* symbol = m_model.variable_of(identifier)) {
            m_used.insert(symbol);
        }
    }
    optimizer_utils::for_each_child(node, [this](const AstNode* child) { collect_uses(child); });
}
