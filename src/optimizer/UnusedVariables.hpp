#pragma once
#include <memory>
#include <unordered_set>
#include <vector>
#include "ast/AST.hpp"
#include "../semantics/SemanticModel.hpp"

class UnusedVariableEliminator {
public:
    explicit UnusedVariableEliminator(SemanticModel& model) : m_model(model) {}

    bool run(Program* program);

private:
    void analyze_references(const AstNode* node, std::unordered_set<const VariableSymbol*>& required);
    void eliminate_in_statements(std::vector<std::unique_ptr<AstNode>>& statements);
    void collect_uses(const AstNode* node);
    std::unordered_set<const VariableSymbol*> m_discardable_targets;
    std::unordered_set<const VariableSymbol*> m_used;
    SemanticModel& m_model;
    bool m_changed = false;
};
