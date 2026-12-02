#include "RuleBase.hpp"
#include "ConstantEvaluator.hpp"

bool RuleBase::convert(const TypeRef& target, const TypeRef& source, Expression* value_expr, const Location& loc) {
    if (!target || !source) {
        return false;
    }
    if (target->is_error() || source->is_error()) {
        return true;
    }
    if (!TypeCompatibility::can_assign(target, source)) {
        Location err_loc = value_expr ? value_expr->location : loc;
        error(err_loc, "Cannot assign value of type " + source->to_string() + " to " + target->to_string());
        return false;
    }

    if (value_expr) {
        ConversionKind kind = TypeCompatibility::conversion(target, source);
        return record_conversion(m_services, *value_expr, kind);
    }
    return true;
}

bool RuleBase::record_conversion(Services& services, const Expression& expression, ConversionKind kind) {
    if (kind == ConversionKind::IntegerToBoolean) {
        const auto value = ConstantEvaluator::evaluate(&expression);
        if (value.kind == ConstantKind::Integer && value.int_val != 0 && value.int_val != 1) {
            services.diagnostics.report(expression.location,
                "Cannot convert integer value " + std::to_string(value.int_val) +
                " to boolean (only 0 and 1 are valid)");
            return false;
        }
    }

    services.model.set_conversion(&expression, kind);
    return true;
}
