#pragma once
// Small, safe formula evaluator used by driver files, e.g. "-45 + 175*x/65535".
#include <functional>
#include <string>

namespace ng {
// Looks up a variable. Return false when it is unknown.
using VarFn = std::function<bool(const std::string&, double&)>;
// Returns false and sets err on a syntax error, unknown name or non-finite result.
bool evalExpr(const std::string& expr, const VarFn& vars, double& out, std::string& err);
}  // namespace ng
