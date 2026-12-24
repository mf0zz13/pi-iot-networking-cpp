// A tiny test framework, small enough to read in one sitting.
#pragma once
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
namespace nktest {
struct Failure { std::string message; };
inline std::vector<std::pair<std::string, std::function<void()>>>& cases() {
  static std::vector<std::pair<std::string, std::function<void()>>> list;
  return list;
}
struct Register { Register(const char* n, std::function<void()> f) { cases().emplace_back(n, std::move(f)); } };
template <class T> std::string show(const T& v) {
  if constexpr (requires(std::ostream& o) { o << v; }) { std::ostringstream s; s << std::boolalpha << v; return s.str(); }
  else return "(value)";
}
inline int run_all() {
  int failed = 0;
  for (auto& [name, body] : cases()) {
    try { body(); std::cout << "  ok    " << name << "\n"; }
    catch (const Failure& f) { ++failed; std::cout << "  FAIL  " << name << "\n        " << f.message << "\n"; }
    catch (const std::exception& e) { ++failed; std::cout << "  FAIL  " << name << "\n        unexpected exception: " << e.what() << "\n"; }
  }
  std::cout << (cases().size() - failed) << "/" << cases().size() << " passed\n";
  return failed ? 1 : 0;
}
}  // namespace nktest
#define NKT_CAT2(a, b) a##b
#define NKT_CAT(a, b) NKT_CAT2(a, b)
#define NKT_AT std::string(__FILE__).substr(std::string(__FILE__).find_last_of('/') + 1) + ":" + std::to_string(__LINE__) + ": "
#define TEST_CASE(name) \
  static void NKT_CAT(nkt_fn_, __LINE__)(); \
  static nktest::Register NKT_CAT(nkt_reg_, __LINE__)(name, NKT_CAT(nkt_fn_, __LINE__)); \
  static void NKT_CAT(nkt_fn_, __LINE__)()
#define CHECK(cond) do { if (!(cond)) throw nktest::Failure{NKT_AT "expected " #cond}; } while (0)
#define CHECK_EQ(actual, expected) do { const auto& nkt_a = (actual); const auto& nkt_e = (expected); \
  if (!(nkt_a == nkt_e)) throw nktest::Failure{NKT_AT #actual " was " + nktest::show(nkt_a) + ", expected " + nktest::show(nkt_e)}; } while (0)
#define CHECK_THROWS(expr, Type) do { bool nkt_ok = false; try { (void)(expr); } catch (const Type&) { nkt_ok = true; } \
  if (!nkt_ok) throw nktest::Failure{NKT_AT "expected " #expr " to throw " #Type}; } while (0)
#define TEST_MAIN() int main() { return nktest::run_all(); }
