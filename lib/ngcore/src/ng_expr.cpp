#include "ng_expr.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace ng {
namespace {
struct Parser {
  const char* p;
  const VarFn& vars;
  std::string err;
  int depth = 0;

  void ws() { while (*p == ' ' || *p == '\t' || *p == '\n') p++; }
  bool eat(const char* s) {
    ws();
    size_t n = strlen(s);
    if (strncmp(p, s, n)) return false;
    p += n;
    return true;
  }
  double fail(const std::string& m) { if (err.empty()) err = m; return NAN; }

  double ternary() {
    if (++depth > 24) return fail("formula is nested too deeply");
    double c = orr();
    if (err.empty() && eat("?")) {
      double a = ternary();
      if (!eat(":")) return fail("expected ':'");
      double b = ternary();
      c = c != 0 ? a : b;
    }
    depth--;
    return c;
  }
  double orr() { double a = andd(); while (err.empty() && eat("||")) { double b = andd(); a = (a != 0 || b != 0); } return a; }
  double andd() { double a = cmp(); while (err.empty() && eat("&&")) { double b = cmp(); a = (a != 0 && b != 0); } return a; }
  double cmp() {
    double a = sum();
    while (err.empty()) {
      if (eat("<=")) a = a <= sum();
      else if (eat(">=")) a = a >= sum();
      else if (eat("==")) a = a == sum();
      else if (eat("!=")) a = a != sum();
      else if (eat("<")) a = a < sum();
      else if (eat(">")) a = a > sum();
      else break;
    }
    return a;
  }
  double sum() {
    double a = mul();
    while (err.empty()) {
      if (eat("+")) a += mul();
      else if (eat("-")) a -= mul();
      else break;
    }
    return a;
  }
  double mul() {
    double a = unary();
    while (err.empty()) {
      if (eat("*")) a *= unary();
      else if (eat("/")) a /= unary();
      else if (eat("%")) a = std::fmod(a, unary());
      else break;
    }
    return a;
  }
  double unary() {
    int neg = 0;
    while (eat("-")) neg++;
    double v = power();
    return neg % 2 ? -v : v;
  }
  double power() {
    double a = atom();
    if (err.empty() && eat("^")) a = std::pow(a, unary());
    return a;
  }
  double atom() {
    ws();
    if (eat("(")) {
      double v = ternary();
      if (!eat(")")) return fail("missing ')'");
      return v;
    }
    if (isdigit((unsigned char)*p) || *p == '.') {
      char* e;
      double v = strtod(p, &e);
      if (e == p) return fail("bad number");
      p = e;
      return v;
    }
    if (isalpha((unsigned char)*p) || *p == '_') {
      std::string name;
      while (isalnum((unsigned char)*p) || *p == '_') name += *p++;
      if (eat("(")) return call(name);
      double v;
      if (vars && vars(name, v)) return v;
      return fail("unknown name '" + name + "'");
    }
    return fail(*p ? std::string("unexpected '") + *p + "'" : "formula ends early");
  }
  double call(const std::string& f) {
    std::vector<double> a;
    if (!eat(")")) {
      do {
        a.push_back(ternary());
        if (a.size() > 8) return fail("too many arguments");
      } while (err.empty() && eat(","));
      if (!eat(")")) return fail("missing ')'");
    }
    size_t n = a.size();
    if (n == 1) {
      if (f == "abs") return std::fabs(a[0]);
      if (f == "sqrt") return std::sqrt(a[0]);
      if (f == "exp") return std::exp(a[0]);
      if (f == "ln") return std::log(a[0]);
      if (f == "log10") return std::log10(a[0]);
      if (f == "round") return std::round(a[0]);
      if (f == "floor") return std::floor(a[0]);
    }
    if (n == 2) {
      if (f == "pow") return std::pow(a[0], a[1]);
      if (f == "min") return std::fmin(a[0], a[1]);
      if (f == "max") return std::fmax(a[0], a[1]);
      if (f == "band") return double((int64_t)a[0] & (int64_t)a[1]);
      if (f == "shr") return (a[1] < 0 || a[1] > 62) ? NAN : double((int64_t)a[0] >> (int)a[1]);
    }
    if (n == 3 && f == "clamp") return std::fmin(std::fmax(a[0], a[1]), a[2]);
    if (n == 5 && f == "map") return a[3] + (a[0] - a[1]) * (a[4] - a[3]) / (a[2] - a[1]);
    return fail("unknown function '" + f + "' with " + std::to_string(n) + " arguments");
  }
};
}  // namespace

bool evalExpr(const std::string& expr, const VarFn& vars, double& out, std::string& err) {
  if (expr.size() > 600) { err = "formula is too long"; return false; }
  Parser ps{expr.c_str(), vars};
  out = ps.ternary();
  ps.ws();
  if (ps.err.empty() && *ps.p) ps.fail(std::string("unexpected '") + *ps.p + "'");
  if (ps.err.empty() && !std::isfinite(out)) ps.err = "result is not a number";
  err = ps.err;
  return err.empty();
}
}  // namespace ng
