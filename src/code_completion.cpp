#include "code_completion.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <unordered_set>

namespace intro {
namespace {

struct BuiltinSymbol {
    const char* label;
    const char* detail;
    CompletionKind kind;
    const char* scope;
};

#define SYMBOL(label, detail, kind, scope) {label, detail, kind, scope}

const BuiltinSymbol kEngineSymbols[] = {
#include "completion_data.inc"
};

#undef SYMBOL

struct KeywordEntry {
    const char* label;
    const char* detail;
};

const KeywordEntry kKeywords[] = {
    {"alignas", "关键字"}, {"alignof", "关键字"}, {"and", "关键字"},
    {"and_eq", "关键字"}, {"asm", "关键字"}, {"auto", "关键字"},
    {"bitand", "关键字"}, {"bitor", "关键字"}, {"bool", "关键字"},
    {"break", "关键字"}, {"case", "关键字"}, {"catch", "关键字"},
    {"char", "关键字"}, {"char8_t", "关键字"}, {"char16_t", "关键字"},
    {"char32_t", "关键字"}, {"class", "关键字"}, {"compl", "关键字"},
    {"concept", "关键字"}, {"const", "关键字"}, {"consteval", "关键字"},
    {"constexpr", "关键字"}, {"constinit", "关键字"}, {"const_cast", "关键字"},
    {"continue", "关键字"}, {"co_await", "关键字"}, {"co_return", "关键字"},
    {"co_yield", "关键字"}, {"decltype", "关键字"}, {"default", "关键字"},
    {"delete", "关键字"}, {"do", "关键字"}, {"double", "关键字"},
    {"dynamic_cast", "关键字"}, {"else", "关键字"}, {"enum", "关键字"},
    {"explicit", "关键字"}, {"export", "关键字"}, {"extern", "关键字"},
    {"false", "关键字"}, {"float", "关键字"}, {"for", "关键字"},
    {"friend", "关键字"}, {"goto", "关键字"}, {"if", "关键字"},
    {"inline", "关键字"}, {"int", "关键字"}, {"long", "关键字"},
    {"mutable", "关键字"}, {"namespace", "关键字"}, {"new", "关键字"},
    {"noexcept", "关键字"}, {"not", "关键字"}, {"not_eq", "关键字"},
    {"nullptr", "关键字"}, {"operator", "关键字"}, {"or", "关键字"},
    {"or_eq", "关键字"}, {"private", "关键字"}, {"protected", "关键字"},
    {"public", "关键字"}, {"register", "关键字"}, {"reinterpret_cast", "关键字"},
    {"requires", "关键字"}, {"return", "关键字"}, {"short", "关键字"},
    {"signed", "关键字"}, {"sizeof", "关键字"}, {"static", "关键字"},
    {"static_assert", "关键字"}, {"static_cast", "关键字"}, {"struct", "关键字"},
    {"switch", "关键字"}, {"template", "关键字"}, {"this", "关键字"},
    {"thread_local", "关键字"}, {"throw", "关键字"}, {"true", "关键字"},
    {"try", "关键字"}, {"typedef", "关键字"}, {"typeid", "关键字"},
    {"typename", "关键字"}, {"union", "关键字"}, {"unsigned", "关键字"},
    {"using", "关键字"}, {"virtual", "关键字"}, {"void", "关键字"},
    {"volatile", "关键字"}, {"wchar_t", "关键字"}, {"while", "关键字"},
    {"xor", "关键字"}, {"xor_eq", "关键字"},
};

const BuiltinSymbol kStdSymbols[] = {
    // Types.
    {"string", "type", CompletionKind::Type, "std"},
    {"wstring", "type", CompletionKind::Type, "std"},
    {"string_view", "type", CompletionKind::Type, "std"},
    {"vector", "type", CompletionKind::Type, "std"},
    {"array", "type", CompletionKind::Type, "std"},
    {"deque", "type", CompletionKind::Type, "std"},
    {"list", "type", CompletionKind::Type, "std"},
    {"forward_list", "type", CompletionKind::Type, "std"},
    {"map", "type", CompletionKind::Type, "std"},
    {"multimap", "type", CompletionKind::Type, "std"},
    {"unordered_map", "type", CompletionKind::Type, "std"},
    {"set", "type", CompletionKind::Type, "std"},
    {"multiset", "type", CompletionKind::Type, "std"},
    {"unordered_set", "type", CompletionKind::Type, "std"},
    {"unordered_multiset", "type", CompletionKind::Type, "std"},
    {"stack", "type", CompletionKind::Type, "std"},
    {"queue", "type", CompletionKind::Type, "std"},
    {"priority_queue", "type", CompletionKind::Type, "std"},
    {"pair", "type", CompletionKind::Type, "std"},
    {"tuple", "type", CompletionKind::Type, "std"},
    {"optional", "type", CompletionKind::Type, "std"},
    {"variant", "type", CompletionKind::Type, "std"},
    {"any", "type", CompletionKind::Type, "std"},
    {"unique_ptr", "type", CompletionKind::Type, "std"},
    {"shared_ptr", "type", CompletionKind::Type, "std"},
    {"weak_ptr", "type", CompletionKind::Type, "std"},
    {"function", "type", CompletionKind::Type, "std"},
    {"thread", "type", CompletionKind::Type, "std"},
    {"mutex", "type", CompletionKind::Type, "std"},
    {"lock_guard", "type", CompletionKind::Type, "std"},
    {"unique_lock", "type", CompletionKind::Type, "std"},
    {"atomic", "type", CompletionKind::Type, "std"},
    {"chrono", "namespace", CompletionKind::Namespace, "std"},
    {"filesystem", "namespace", CompletionKind::Namespace, "std"},
    {"regex", "type", CompletionKind::Type, "std"},
    {"iterator", "type", CompletionKind::Type, "std"},
    {"ostream", "type", CompletionKind::Type, "std"},
    {"istream", "type", CompletionKind::Type, "std"},
    {"iostream", "type", CompletionKind::Type, "std"},
    {"stringstream", "type", CompletionKind::Type, "std"},
    {"ostringstream", "type", CompletionKind::Type, "std"},
    {"istringstream", "type", CompletionKind::Type, "std"},
    {"ifstream", "type", CompletionKind::Type, "std"},
    {"ofstream", "type", CompletionKind::Type, "std"},
    {"fstream", "type", CompletionKind::Type, "std"},
    {"numeric_limits", "type", CompletionKind::Type, "std"},
    {"allocator", "type", CompletionKind::Type, "std"},
    {"bitset", "type", CompletionKind::Type, "std"},
    {"complex", "type", CompletionKind::Type, "std"},
    {"exception", "type", CompletionKind::Type, "std"},
    {"runtime_error", "type", CompletionKind::Type, "std"},
    {"logic_error", "type", CompletionKind::Type, "std"},
    {"invalid_argument", "type", CompletionKind::Type, "std"},
    {"out_of_range", "type", CompletionKind::Type, "std"},
    {"overflow_error", "type", CompletionKind::Type, "std"},
    {"length_error", "type", CompletionKind::Type, "std"},
    {"domain_error", "type", CompletionKind::Type, "std"},
    {"size_t", "type", CompletionKind::Type, "std"},
    {"ptrdiff_t", "type", CompletionKind::Type, "std"},
    {"int8_t", "type", CompletionKind::Type, "std"},
    {"uint8_t", "type", CompletionKind::Type, "std"},
    {"int16_t", "type", CompletionKind::Type, "std"},
    {"uint16_t", "type", CompletionKind::Type, "std"},
    {"int32_t", "type", CompletionKind::Type, "std"},
    {"uint32_t", "type", CompletionKind::Type, "std"},
    {"int64_t", "type", CompletionKind::Type, "std"},
    {"uint64_t", "type", CompletionKind::Type, "std"},
    {"byte", "type", CompletionKind::Type, "std"},
    {"new_handler", "type", CompletionKind::Type, "std"},
    {"nested_exception", "type", CompletionKind::Type, "std"},
    {"negation", "type", CompletionKind::Type, "std"},
    {"negative_binomial_distribution", "type", CompletionKind::Type, "std"},
    // Stream objects and manipulators.
    {"cin", "std::istream", CompletionKind::Variable, "std"},
    {"cout", "std::ostream", CompletionKind::Variable, "std"},
    {"cerr", "std::ostream", CompletionKind::Variable, "std"},
    {"clog", "std::ostream", CompletionKind::Variable, "std"},
    {"endl", "manipulator", CompletionKind::Function, "std"},
    {"flush", "manipulator", CompletionKind::Function, "std"},
    {"getline", "std::istream& getline(...)", CompletionKind::Function, "std"},
    {"setprecision", "manipulator", CompletionKind::Function, "std"},
    {"setw", "manipulator", CompletionKind::Function, "std"},
    {"setfill", "manipulator", CompletionKind::Function, "std"},
    {"fixed", "manipulator", CompletionKind::Function, "std"},
    {"scientific", "manipulator", CompletionKind::Function, "std"},
    {"boolalpha", "manipulator", CompletionKind::Function, "std"},
    {"hex", "manipulator", CompletionKind::Function, "std"},
    {"dec", "manipulator", CompletionKind::Function, "std"},
    {"oct", "manipulator", CompletionKind::Function, "std"},
    // Algorithms and helpers.
    {"min", "std::min(a, b)", CompletionKind::Function, "std"},
    {"max", "std::max(a, b)", CompletionKind::Function, "std"},
    {"clamp", "std::clamp(v, lo, hi)", CompletionKind::Function, "std"},
    {"swap", "std::swap(a, b)", CompletionKind::Function, "std"},
    {"move", "std::move(value)", CompletionKind::Function, "std"},
    {"forward", "std::forward<T>(value)", CompletionKind::Function, "std"},
    {"make_pair", "std::make_pair(a, b)", CompletionKind::Function, "std"},
    {"make_tuple", "std::make_tuple(...)", CompletionKind::Function, "std"},
    {"make_unique", "std::make_unique<T>(...)", CompletionKind::Function, "std"},
    {"make_shared", "std::make_shared<T>(...)", CompletionKind::Function, "std"},
    {"get", "std::get<I>(tuple)", CompletionKind::Function, "std"},
    {"sort", "std::sort(first, last)", CompletionKind::Function, "std"},
    {"stable_sort", "std::stable_sort(first, last)", CompletionKind::Function, "std"},
    {"partial_sort", "std::partial_sort(first, middle, last)", CompletionKind::Function, "std"},
    {"nth_element", "std::nth_element(first, nth, last)", CompletionKind::Function, "std"},
    {"find", "std::find(first, last, value)", CompletionKind::Function, "std"},
    {"find_if", "std::find_if(first, last, pred)", CompletionKind::Function, "std"},
    {"find_if_not", "std::find_if_not(first, last, pred)", CompletionKind::Function, "std"},
    {"count", "std::count(first, last, value)", CompletionKind::Function, "std"},
    {"count_if", "std::count_if(first, last, pred)", CompletionKind::Function, "std"},
    {"all_of", "std::all_of(first, last, pred)", CompletionKind::Function, "std"},
    {"any_of", "std::any_of(first, last, pred)", CompletionKind::Function, "std"},
    {"none_of", "std::none_of(first, last, pred)", CompletionKind::Function, "std"},
    {"copy", "std::copy(first, last, out)", CompletionKind::Function, "std"},
    {"copy_if", "std::copy_if(first, last, out, pred)", CompletionKind::Function, "std"},
    {"fill", "std::fill(first, last, value)", CompletionKind::Function, "std"},
    {"fill_n", "std::fill_n(first, count, value)", CompletionKind::Function, "std"},
    {"transform", "std::transform(first, last, out, op)", CompletionKind::Function, "std"},
    {"accumulate", "std::accumulate(first, last, init)", CompletionKind::Function, "std"},
    {"iota", "std::iota(first, last, value)", CompletionKind::Function, "std"},
    {"lower_bound", "std::lower_bound(first, last, value)", CompletionKind::Function, "std"},
    {"upper_bound", "std::upper_bound(first, last, value)", CompletionKind::Function, "std"},
    {"binary_search", "std::binary_search(first, last, value)", CompletionKind::Function,
     "std"},
    {"reverse", "std::reverse(first, last)", CompletionKind::Function, "std"},
    {"rotate", "std::rotate(first, middle, last)", CompletionKind::Function, "std"},
    {"unique", "std::unique(first, last)", CompletionKind::Function, "std"},
    {"remove", "std::remove(first, last, value)", CompletionKind::Function, "std"},
    {"remove_if", "std::remove_if(first, last, pred)", CompletionKind::Function, "std"},
    {"erase", "std::erase(container, value)", CompletionKind::Function, "std"},
    {"replace", "std::replace(first, last, old, new)", CompletionKind::Function, "std"},
    {"replace_if", "std::replace_if(first, last, pred, new)", CompletionKind::Function, "std"},
    {"to_string", "std::to_string(value)", CompletionKind::Function, "std"},
    {"stoi", "std::stoi(text)", CompletionKind::Function, "std"},
    {"stol", "std::stol(text)", CompletionKind::Function, "std"},
    {"stoll", "std::stoll(text)", CompletionKind::Function, "std"},
    {"stoul", "std::stoul(text)", CompletionKind::Function, "std"},
    {"stoull", "std::stoull(text)", CompletionKind::Function, "std"},
    {"stof", "std::stof(text)", CompletionKind::Function, "std"},
    {"stod", "std::stod(text)", CompletionKind::Function, "std"},
    {"min_element", "std::min_element(first, last)", CompletionKind::Function, "std"},
    {"max_element", "std::max_element(first, last)", CompletionKind::Function, "std"},
    {"next_permutation", "std::next_permutation(first, last)", CompletionKind::Function,
     "std"},
    {"prev_permutation", "std::prev_permutation(first, last)", CompletionKind::Function,
     "std"},
    {"distance", "std::distance(first, last)", CompletionKind::Function, "std"},
    {"advance", "std::advance(it, n)", CompletionKind::Function, "std"},
    {"next", "std::next(it, n)", CompletionKind::Function, "std"},
    {"prev", "std::prev(it, n)", CompletionKind::Function, "std"},
    {"begin", "std::begin(container)", CompletionKind::Function, "std"},
    {"end", "std::end(container)", CompletionKind::Function, "std"},
    {"data", "std::data(container)", CompletionKind::Function, "std"},
    {"size", "std::size(container)", CompletionKind::Function, "std"},
    {"empty", "std::empty(container)", CompletionKind::Function, "std"},
    {"back_inserter", "std::back_inserter(container)", CompletionKind::Function, "std"},
    {"inserter", "std::inserter(container, it)", CompletionKind::Function, "std"},
    {"greater", "type", CompletionKind::Type, "std"},
    {"less", "type", CompletionKind::Type, "std"},
    {"equal_to", "type", CompletionKind::Type, "std"},
    {"plus", "type", CompletionKind::Type, "std"},
    {"minus", "type", CompletionKind::Type, "std"},
    {"multiplies", "type", CompletionKind::Type, "std"},
    {"divides", "type", CompletionKind::Type, "std"},
    // <cmath> / <cstdlib> names. Also offered in the global namespace below.
    {"abs", "std::abs(value)", CompletionKind::Function, "std"},
    {"fabs", "std::fabs(value)", CompletionKind::Function, "std"},
    {"sqrt", "std::sqrt(value)", CompletionKind::Function, "std"},
    {"pow", "std::pow(base, exp)", CompletionKind::Function, "std"},
    {"sin", "std::sin(radians)", CompletionKind::Function, "std"},
    {"cos", "std::cos(radians)", CompletionKind::Function, "std"},
    {"tan", "std::tan(radians)", CompletionKind::Function, "std"},
    {"asin", "std::asin(value)", CompletionKind::Function, "std"},
    {"acos", "std::acos(value)", CompletionKind::Function, "std"},
    {"atan", "std::atan(value)", CompletionKind::Function, "std"},
    {"atan2", "std::atan2(y, x)", CompletionKind::Function, "std"},
    {"sinh", "std::sinh(value)", CompletionKind::Function, "std"},
    {"cosh", "std::cosh(value)", CompletionKind::Function, "std"},
    {"tanh", "std::tanh(value)", CompletionKind::Function, "std"},
    {"floor", "std::floor(value)", CompletionKind::Function, "std"},
    {"ceil", "std::ceil(value)", CompletionKind::Function, "std"},
    {"round", "std::round(value)", CompletionKind::Function, "std"},
    {"nearbyint", "std::nearbyint(value)", CompletionKind::Function, "std"},
    {"nearbyintf", "std::nearbyintf(value)", CompletionKind::Function, "std"},
    {"nearbyintl", "std::nearbyintl(value)", CompletionKind::Function, "std"},
    {"trunc", "std::trunc(value)", CompletionKind::Function, "std"},
    {"fmod", "std::fmod(x, y)", CompletionKind::Function, "std"},
    {"remainder", "std::remainder(x, y)", CompletionKind::Function, "std"},
    {"exp", "std::exp(value)", CompletionKind::Function, "std"},
    {"log", "std::log(value)", CompletionKind::Function, "std"},
    {"log10", "std::log10(value)", CompletionKind::Function, "std"},
    {"log2", "std::log2(value)", CompletionKind::Function, "std"},
    {"negate", "type", CompletionKind::Type, "std"},
    {"negation_v", "variable template", CompletionKind::Constant, "std"},
    // Common member methods (used after `.` / `->` when the receiver type is
    // known from a simple declaration scan).
    {"size", "成员函数", CompletionKind::Method, "std::string"},
    {"length", "成员函数", CompletionKind::Method, "std::string"},
    {"empty", "成员函数", CompletionKind::Method, "std::string"},
    {"clear", "成员函数", CompletionKind::Method, "std::string"},
    {"push_back", "成员函数", CompletionKind::Method, "std::string"},
    {"pop_back", "成员函数", CompletionKind::Method, "std::string"},
    {"append", "成员函数", CompletionKind::Method, "std::string"},
    {"substr", "成员函数", CompletionKind::Method, "std::string"},
    {"find", "成员函数", CompletionKind::Method, "std::string"},
    {"rfind", "成员函数", CompletionKind::Method, "std::string"},
    {"find_first_of", "成员函数", CompletionKind::Method, "std::string"},
    {"find_last_of", "成员函数", CompletionKind::Method, "std::string"},
    {"find_first_not_of", "成员函数", CompletionKind::Method, "std::string"},
    {"find_last_not_of", "成员函数", CompletionKind::Method, "std::string"},
    {"compare", "成员函数", CompletionKind::Method, "std::string"},
    {"c_str", "成员函数", CompletionKind::Method, "std::string"},
    {"data", "成员函数", CompletionKind::Method, "std::string"},
    {"begin", "成员函数", CompletionKind::Method, "std::string"},
    {"end", "成员函数", CompletionKind::Method, "std::string"},
    {"rbegin", "成员函数", CompletionKind::Method, "std::string"},
    {"rend", "成员函数", CompletionKind::Method, "std::string"},
    {"front", "成员函数", CompletionKind::Method, "std::string"},
    {"back", "成员函数", CompletionKind::Method, "std::string"},
    {"at", "成员函数", CompletionKind::Method, "std::string"},
    {"insert", "成员函数", CompletionKind::Method, "std::string"},
    {"erase", "成员函数", CompletionKind::Method, "std::string"},
    {"replace", "成员函数", CompletionKind::Method, "std::string"},
    {"resize", "成员函数", CompletionKind::Method, "std::string"},
    {"reserve", "成员函数", CompletionKind::Method, "std::string"},
    {"capacity", "成员函数", CompletionKind::Method, "std::string"},
    {"copy", "成员函数", CompletionKind::Method, "std::string"},
    {"starts_with", "成员函数", CompletionKind::Method, "std::string"},
    {"ends_with", "成员函数", CompletionKind::Method, "std::string"},
    {"npos", "静态常量", CompletionKind::Constant, "std::string"},
    {"size", "成员函数", CompletionKind::Method, "std::vector"},
    {"empty", "成员函数", CompletionKind::Method, "std::vector"},
    {"clear", "成员函数", CompletionKind::Method, "std::vector"},
    {"push_back", "成员函数", CompletionKind::Method, "std::vector"},
    {"pop_back", "成员函数", CompletionKind::Method, "std::vector"},
    {"emplace_back", "成员函数", CompletionKind::Method, "std::vector"},
    {"insert", "成员函数", CompletionKind::Method, "std::vector"},
    {"erase", "成员函数", CompletionKind::Method, "std::vector"},
    {"begin", "成员函数", CompletionKind::Method, "std::vector"},
    {"end", "成员函数", CompletionKind::Method, "std::vector"},
    {"rbegin", "成员函数", CompletionKind::Method, "std::vector"},
    {"rend", "成员函数", CompletionKind::Method, "std::vector"},
    {"front", "成员函数", CompletionKind::Method, "std::vector"},
    {"back", "成员函数", CompletionKind::Method, "std::vector"},
    {"at", "成员函数", CompletionKind::Method, "std::vector"},
    {"data", "成员函数", CompletionKind::Method, "std::vector"},
    {"resize", "成员函数", CompletionKind::Method, "std::vector"},
    {"reserve", "成员函数", CompletionKind::Method, "std::vector"},
    {"capacity", "成员函数", CompletionKind::Method, "std::vector"},
    {"assign", "成员函数", CompletionKind::Method, "std::vector"},
    {"swap", "成员函数", CompletionKind::Method, "std::vector"},
    {"size", "成员函数", CompletionKind::Method, "std::array"},
    {"fill", "成员函数", CompletionKind::Method, "std::array"},
    {"begin", "成员函数", CompletionKind::Method, "std::array"},
    {"end", "成员函数", CompletionKind::Method, "std::array"},
    {"at", "成员函数", CompletionKind::Method, "std::array"},
    {"front", "成员函数", CompletionKind::Method, "std::array"},
    {"back", "成员函数", CompletionKind::Method, "std::array"},
    {"data", "成员函数", CompletionKind::Method, "std::array"},
    {"size", "成员函数", CompletionKind::Method, "std::map"},
    {"empty", "成员函数", CompletionKind::Method, "std::map"},
    {"clear", "成员函数", CompletionKind::Method, "std::map"},
    {"insert", "成员函数", CompletionKind::Method, "std::map"},
    {"emplace", "成员函数", CompletionKind::Method, "std::map"},
    {"erase", "成员函数", CompletionKind::Method, "std::map"},
    {"find", "成员函数", CompletionKind::Method, "std::map"},
    {"count", "成员函数", CompletionKind::Method, "std::map"},
    {"at", "成员函数", CompletionKind::Method, "std::map"},
    {"begin", "成员函数", CompletionKind::Method, "std::map"},
    {"end", "成员函数", CompletionKind::Method, "std::map"},
    {"first", "字段", CompletionKind::Field, "std::pair"},
    {"second", "字段", CompletionKind::Field, "std::pair"},
    {"get", "成员函数", CompletionKind::Method, "std::unique_ptr"},
    {"reset", "成员函数", CompletionKind::Method, "std::unique_ptr"},
    {"release", "成员函数", CompletionKind::Method, "std::unique_ptr"},
    {"get", "成员函数", CompletionKind::Method, "std::shared_ptr"},
    {"reset", "成员函数", CompletionKind::Method, "std::shared_ptr"},
    {"use_count", "成员函数", CompletionKind::Method, "std::shared_ptr"},
    {"has_value", "成员函数", CompletionKind::Method, "std::optional"},
    {"value", "成员函数", CompletionKind::Method, "std::optional"},
    {"value_or", "成员函数", CompletionKind::Method, "std::optional"},
    {"reset", "成员函数", CompletionKind::Method, "std::optional"},
    {"emplace", "成员函数", CompletionKind::Method, "std::optional"},
};

const BuiltinSymbol kGlobalSymbols[] = {
    {"printf", "int printf(const char*, ...)", CompletionKind::Function, ""},
    {"fprintf", "int fprintf(FILE*, const char*, ...)", CompletionKind::Function, ""},
    {"sprintf", "int sprintf(char*, const char*, ...)", CompletionKind::Function, ""},
    {"snprintf", "int snprintf(char*, size_t, const char*, ...)", CompletionKind::Function,
     ""},
    {"scanf", "int scanf(const char*, ...)", CompletionKind::Function, ""},
    {"sscanf", "int sscanf(const char*, const char*, ...)", CompletionKind::Function, ""},
    {"malloc", "void* malloc(size_t)", CompletionKind::Function, ""},
    {"calloc", "void* calloc(size_t, size_t)", CompletionKind::Function, ""},
    {"realloc", "void* realloc(void*, size_t)", CompletionKind::Function, ""},
    {"free", "void free(void*)", CompletionKind::Function, ""},
    {"memcpy", "void* memcpy(void*, const void*, size_t)", CompletionKind::Function, ""},
    {"memmove", "void* memmove(void*, const void*, size_t)", CompletionKind::Function, ""},
    {"memset", "void* memset(void*, int, size_t)", CompletionKind::Function, ""},
    {"memcmp", "int memcmp(const void*, const void*, size_t)", CompletionKind::Function, ""},
    {"strlen", "size_t strlen(const char*)", CompletionKind::Function, ""},
    {"strcmp", "int strcmp(const char*, const char*)", CompletionKind::Function, ""},
    {"strcpy", "char* strcpy(char*, const char*)", CompletionKind::Function, ""},
    {"strcat", "char* strcat(char*, const char*)", CompletionKind::Function, ""},
    {"fabs", "double fabs(double)", CompletionKind::Function, ""},
    {"sqrt", "double sqrt(double)", CompletionKind::Function, ""},
    {"pow", "double pow(double, double)", CompletionKind::Function, ""},
    {"sin", "double sin(double)", CompletionKind::Function, ""},
    {"cos", "double cos(double)", CompletionKind::Function, ""},
    {"tan", "double tan(double)", CompletionKind::Function, ""},
    {"asin", "double asin(double)", CompletionKind::Function, ""},
    {"acos", "double acos(double)", CompletionKind::Function, ""},
    {"atan", "double atan(double)", CompletionKind::Function, ""},
    {"atan2", "double atan2(double, double)", CompletionKind::Function, ""},
    {"floor", "double floor(double)", CompletionKind::Function, ""},
    {"ceil", "double ceil(double)", CompletionKind::Function, ""},
    {"round", "double round(double)", CompletionKind::Function, ""},
    {"fmod", "double fmod(double, double)", CompletionKind::Function, ""},
    {"exp", "double exp(double)", CompletionKind::Function, ""},
    {"log", "double log(double)", CompletionKind::Function, ""},
    {"log10", "double log10(double)", CompletionKind::Function, ""},
    {"abs", "int abs(int)", CompletionKind::Function, ""},
    {"labs", "long labs(long)", CompletionKind::Function, ""},
    {"rand", "int rand()", CompletionKind::Function, ""},
    {"srand", "void srand(unsigned)", CompletionKind::Function, ""},
    {"time", "time_t time(time_t*)", CompletionKind::Function, ""},
    {"clock", "clock_t clock()", CompletionKind::Function, ""},
    {"exit", "void exit(int)", CompletionKind::Function, ""},
    {"abort", "void abort()", CompletionKind::Function, ""},
    {"assert", "void assert(int)", CompletionKind::Macro, ""},
    {"NULL", "null pointer constant", CompletionKind::Macro, ""},
    {"EOF", "end-of-file constant", CompletionKind::Macro, ""},
    {"FILE", "C stream type", CompletionKind::Type, ""},
    {"size_t", "type", CompletionKind::Type, ""},
    {"ptrdiff_t", "type", CompletionKind::Type, ""},
    {"int8_t", "type", CompletionKind::Type, ""},
    {"uint8_t", "type", CompletionKind::Type, ""},
    {"int16_t", "type", CompletionKind::Type, ""},
    {"uint16_t", "type", CompletionKind::Type, ""},
    {"int32_t", "type", CompletionKind::Type, ""},
    {"uint32_t", "type", CompletionKind::Type, ""},
    {"int64_t", "type", CompletionKind::Type, ""},
    {"uint64_t", "type", CompletionKind::Type, ""},
};

char LowerAsciiChar(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string LowerAsciiCopy(std::string_view text) {
    std::string lower;
    lower.reserve(text.size());
    for (char c : text) {
        lower.push_back(LowerAsciiChar(c));
    }
    return lower;
}

bool StartsWithNoCase(std::string_view label, std::string_view prefix) {
    if (prefix.size() > label.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (LowerAsciiChar(label[i]) != LowerAsciiChar(prefix[i])) {
            return false;
        }
    }
    return true;
}

// Fuzzy score in the spirit of VSCode's quick suggestions:
// 0 = prefix, 1 = substring, 2 = ordered subsequence, -1 = no match.
int MatchScore(std::string_view label, std::string_view prefix) {
    if (prefix.empty()) {
        return 0;
    }
    if (StartsWithNoCase(label, prefix)) {
        return 0;
    }
    const std::string lowerLabel = LowerAsciiCopy(label);
    const std::string lowerPrefix = LowerAsciiCopy(prefix);
    if (lowerLabel.find(lowerPrefix) != std::string::npos) {
        return 1;
    }
    std::size_t at = 0;
    for (char c : lowerLabel) {
        if (at < lowerPrefix.size() && c == lowerPrefix[at]) {
            ++at;
        }
    }
    return at == lowerPrefix.size() ? 2 : -1;
}

std::string LastTypeSegment(std::string type) {
    // Strip trailing whitespace / pointer / reference punctuation.
    while (!type.empty() && std::isspace(static_cast<unsigned char>(type.back()))) {
        type.pop_back();
    }
    while (!type.empty() && (type.back() == '*' || type.back() == '&' ||
                             type.back() == ' ' || type.back() == '\t')) {
        type.pop_back();
    }
    const std::size_t colons = type.rfind("::");
    if (colons != std::string::npos) {
        type.erase(0, colons + 2);
    }
    const std::size_t angle = type.find('<');
    if (angle != std::string::npos) {
        type.erase(angle);
    }
    // Only the first identifier of the remaining text is the type name.
    std::string out;
    for (char c : type) {
        if (IsCompletionWordChar(c)) {
            out.push_back(c);
        } else if (!out.empty()) {
            break;
        }
    }
    return out;
}

std::string WordBefore(const std::string& text, std::size_t end) {
    std::size_t at = end;
    while (at > 0 && std::isspace(static_cast<unsigned char>(text[at - 1]))) {
        --at;
    }
    std::size_t begin = at;
    while (begin > 0 && IsCompletionWordChar(text[begin - 1])) {
        --begin;
    }
    return text.substr(begin, at - begin);
}

// Parses the template argument of `GetComponent<IE::Transform>()` / `new Type`.
std::string TypeFromInitializer(const std::string& text, std::size_t from,
                                std::size_t limit) {
    const std::string window = text.substr(from, std::min(limit, from + 160) - from);
    std::size_t at = 0;
    while ((at = window.find("GetComponent<", at)) != std::string::npos) {
        const std::size_t open = at + std::string("GetComponent").size();
        const std::size_t close = window.find('>', open + 1);
        if (close != std::string::npos) {
            return LastTypeSegment(window.substr(open + 1, close - open - 1));
        }
        break;
    }
    at = 0;
    while ((at = window.find("new ", at)) != std::string::npos) {
        at += 4;
        while (at < window.size() && std::isspace(static_cast<unsigned char>(window[at]))) {
            ++at;
        }
        std::size_t begin = at;
        while (at < window.size() &&
               (IsCompletionWordChar(window[at]) || window[at] == ':')) {
            ++at;
        }
        if (at > begin) {
            return LastTypeSegment(window.substr(begin, at - begin));
        }
        break;
    }
    return {};
}

std::string InferReceiverType(const std::string& text, std::size_t caret,
                              const std::string& receiver) {
    if (receiver.empty()) {
        return {};
    }
    std::size_t searchEnd = std::min(caret, text.size());
    while (searchEnd > 0) {
        const std::size_t pos = text.rfind(receiver, searchEnd - 1);
        if (pos == std::string::npos) {
            break;
        }
        searchEnd = pos;
        const bool leftOk = pos == 0 || !IsCompletionWordChar(text[pos - 1]);
        const std::size_t after = pos + receiver.size();
        const bool rightOk = after >= text.size() || !IsCompletionWordChar(text[after]);
        if (!leftOk || !rightOk) {
            continue;
        }
        std::size_t at = pos;
        for (int depth = 0; depth < 8; ++depth) {
            while (at > 0 && std::isspace(static_cast<unsigned char>(text[at - 1]))) {
                --at;
            }
            if (at == 0) {
                break;
            }
            if (text[at - 1] == '*' || text[at - 1] == '&') {
                --at;
                continue;
            }
            if (text[at - 1] == '>') {
                // `std::vector<T> name`
                int angleDepth = 0;
                std::size_t scan = at;
                while (scan > 0) {
                    --scan;
                    if (text[scan] == '>') {
                        ++angleDepth;
                    } else if (text[scan] == '<') {
                        --angleDepth;
                        if (angleDepth == 0) {
                            break;
                        }
                    }
                }
                if (angleDepth == 0 && scan < at && text[scan] == '<') {
                    return LastTypeSegment(WordBefore(text, scan));
                }
                break;
            }
            const std::string word = WordBefore(text, at);
            if (word.empty()) {
                break;
            }
            if (word == "const" || word == "volatile" || word == "static" ||
                word == "mutable" || word == "constexpr" || word == "inline" ||
                word == "typename" || word == "class" || word == "struct") {
                at -= word.size();
                continue;
            }
            if (word == "auto") {
                std::size_t limit = text.find(';', after);
                if (limit == std::string::npos) {
                    limit = text.size();
                }
                const std::size_t eq = text.find('=', after);
                if (eq != std::string::npos && eq < limit) {
                    const std::string inferred = TypeFromInitializer(text, eq + 1, limit);
                    if (!inferred.empty()) {
                        return inferred;
                    }
                }
                break;
            }
            if (word == "return" || word == "if" || word == "else" || word == "while" ||
                word == "for" || word == "switch" || word == "case" || word == "new" ||
                word == "delete" || word == "throw" || word == "sizeof") {
                break;
            }
            return LastTypeSegment(word);
        }
    }
    return {};
}

const BuiltinSymbol* FindFirstSymbol(const BuiltinSymbol* symbols, std::size_t count,
                                     std::string_view label) {
    for (std::size_t i = 0; i < count; ++i) {
        if (label == symbols[i].label) {
            return &symbols[i];
        }
    }
    return nullptr;
}

struct Candidate {
    CompletionItem item;
    int score = 0;
    int priority = 0;
    int order = 0;
    std::string sortLabel;
};

void AddCandidate(std::vector<Candidate>& candidates, const CompletionItem& item,
                  std::string_view prefix, int priority, int order) {
    const int score = MatchScore(item.label, prefix);
    if (score < 0) {
        return;
    }
    Candidate candidate;
    candidate.item = item;
    candidate.score = score;
    candidate.priority = priority;
    candidate.order = order;
    candidate.sortLabel = LowerAsciiCopy(item.label);
    candidates.push_back(std::move(candidate));
}

void AddSymbol(std::vector<Candidate>& candidates, const BuiltinSymbol& symbol,
               std::string_view prefix, int priority, int order) {
    CompletionItem item;
    item.label = symbol.label;
    item.detail = symbol.detail;
    item.insertText = symbol.label;
    item.kind = symbol.kind;
    AddCandidate(candidates, item, prefix, priority, order);
}

} // namespace

bool IsCompletionWordChar(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
           u == '_';
}

bool IsCompletionWordStart(char c) {
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '_';
}

const char* CompletionKindGlyph(CompletionKind kind) {
    switch (kind) {
    case CompletionKind::Keyword:
        return "K";
    case CompletionKind::Type:
        return "T";
    case CompletionKind::Function:
        return "F";
    case CompletionKind::Method:
        return "M";
    case CompletionKind::Field:
        return "f";
    case CompletionKind::Constant:
        return "C";
    case CompletionKind::Enum:
        return "E";
    case CompletionKind::Namespace:
        return "N";
    case CompletionKind::Macro:
        return "P";
    case CompletionKind::Variable:
        return "V";
    }
    return "?";
}

CompletionResult CppCompletions(const std::string& text, std::size_t caretInput) {
    CompletionResult result;
    const std::size_t caret = std::min(caretInput, text.size());
    std::size_t start = caret;
    while (start > 0 && IsCompletionWordChar(text[start - 1])) {
        --start;
    }
    // Do not try to complete numbers or a word that starts with a digit.
    if (start < caret && !IsCompletionWordStart(text[start])) {
        return result;
    }
    result.replaceStart = start;
    result.replaceEnd = caret;
    result.prefix = text.substr(start, caret - start);

    enum class Context { Global, Member, Scope };
    Context context = Context::Global;
    std::size_t qualifierEnd = start;
    if (start >= 2 && text[start - 2] == '-' && text[start - 1] == '>') {
        context = Context::Member;
        qualifierEnd = start - 2;
    } else if (start >= 1 && text[start - 1] == '.' &&
               !(start >= 2 && text[start - 2] == '.')) {
        context = Context::Member;
        qualifierEnd = start - 1;
    } else if (start >= 2 && text[start - 2] == ':' && text[start - 1] == ':') {
        context = Context::Scope;
        qualifierEnd = start - 2;
    }
    result.memberAccess = context == Context::Member;

    std::string receiver;
    std::string templateReceiver;
    if (context == Context::Member) {
        receiver = WordBefore(text, qualifierEnd);
        if (receiver.empty() && qualifierEnd > 0 && text[qualifierEnd - 1] == '>') {
            int depth = 0;
            std::size_t scan = qualifierEnd;
            while (scan > 0) {
                --scan;
                if (text[scan] == '>') {
                    ++depth;
                } else if (text[scan] == '<') {
                    --depth;
                    if (depth == 0) {
                        break;
                    }
                }
            }
            if (depth == 0 && text[scan] == '<') {
                templateReceiver = text.substr(scan + 1, qualifierEnd - scan - 2);
            }
        }
    } else if (context == Context::Scope) {
        std::size_t at = qualifierEnd;
        while (at > 0) {
            const char c = text[at - 1];
            if (IsCompletionWordChar(c) || c == ':') {
                --at;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                std::size_t probe = at;
                while (probe > 0 && std::isspace(static_cast<unsigned char>(text[probe - 1]))) {
                    --probe;
                }
                if (probe > 0 && (IsCompletionWordChar(text[probe - 1]) || text[probe - 1] == ':')) {
                    at = probe;
                } else {
                    break;
                }
            } else {
                break;
            }
        }
        std::string qualifier = text.substr(at, qualifierEnd - at);
        while (!qualifier.empty() && qualifier.front() == ':') {
            qualifier.erase(0, 1);
        }
        result.qualifier = qualifier;
    }

    std::vector<Candidate> candidates;
    int order = 0;
    const std::size_t engineCount = sizeof(kEngineSymbols) / sizeof(kEngineSymbols[0]);
    const std::size_t stdCount = sizeof(kStdSymbols) / sizeof(kStdSymbols[0]);
    const std::size_t globalCount = sizeof(kGlobalSymbols) / sizeof(kGlobalSymbols[0]);

    if (context == Context::Global) {
        for (std::size_t i = 0; i < engineCount; ++i) {
            if (kEngineSymbols[i].scope[0] == '\0') {
                AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
            }
        }
        // Common C++ standard names are available unqualified so typing a
        // prefix such as `ne` offers nearbyint / negate / next just like a
        // file that has `using namespace std;`.
        for (std::size_t i = 0; i < stdCount; ++i) {
            if (std::string_view(kStdSymbols[i].scope) == "std") {
                AddSymbol(candidates, kStdSymbols[i], result.prefix, 2, order++);
            }
        }
        for (std::size_t i = 0; i < globalCount; ++i) {
            AddSymbol(candidates, kGlobalSymbols[i], result.prefix, 1, order++);
        }
        for (const KeywordEntry& keyword : kKeywords) {
            CompletionItem item;
            item.label = keyword.label;
            item.detail = keyword.detail;
            item.insertText = keyword.label;
            item.kind = CompletionKind::Keyword;
            AddCandidate(candidates, item, result.prefix, 1, order++);
        }
        // Symbols brought in by `using namespace IE;`.
        if (text.find("using namespace IE") != std::string::npos) {
            for (std::size_t i = 0; i < engineCount; ++i) {
                if (std::string_view(kEngineSymbols[i].scope) == "IE") {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
                }
            }
        }
    } else if (context == Context::Scope) {
        const std::string& qualifier = result.qualifier;
        for (std::size_t i = 0; i < engineCount; ++i) {
            if (qualifier == kEngineSymbols[i].scope) {
                AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
            }
        }
        for (std::size_t i = 0; i < stdCount; ++i) {
            if (qualifier == kStdSymbols[i].scope) {
                AddSymbol(candidates, kStdSymbols[i], result.prefix, 1, order++);
            }
        }
        if (qualifier == "std" || qualifier == "IE") {
            // `std::` and `IE::` above already enumerate their direct scope.
            // Nested members are intentionally not listed without another `::`.
        }
    } else {
        std::string receiverType = templateReceiver.empty()
                                        ? InferReceiverType(text, caret, receiver)
                                        : templateReceiver;
        // A template receiver may still carry `IE::Transform` / `const T*`.
        if (!receiverType.empty() && receiverType.find(':') != std::string::npos) {
            receiverType = LastTypeSegment(receiverType);
        }
        if (receiverType.empty() && !receiver.empty()) {
            // If the receiver is itself a type-ish identifier (e.g. `Vector3::`)
            // it is handled by the scope path, not here.
        }
        std::vector<std::string> scopes;
        if (!receiverType.empty()) {
            scopes.push_back(receiverType);
            scopes.push_back("IE::" + receiverType);
            scopes.push_back("std::" + receiverType);
        }
        auto addScopedMembers = [&]() {
            for (std::size_t i = 0; i < engineCount; ++i) {
                const std::string scope = kEngineSymbols[i].scope;
                if (std::find(scopes.begin(), scopes.end(), scope) != scopes.end()) {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 1, order++);
                }
            }
            for (std::size_t i = 0; i < stdCount; ++i) {
                const std::string scope = kStdSymbols[i].scope;
                if (std::find(scopes.begin(), scopes.end(), scope) != scopes.end()) {
                    AddSymbol(candidates, kStdSymbols[i], result.prefix, 1, order++);
                }
            }
        };
        addScopedMembers();
        if (candidates.empty()) {
            // Unknown receiver type: keep completion useful by listing every
            // engine/std member. This mirrors the fallback behaviour of the
            // original editor's lightweight completion rather than guessing a
            // wrong specific type.
            for (std::size_t i = 0; i < engineCount; ++i) {
                if (kEngineSymbols[i].scope[0] != '\0') {
                    AddSymbol(candidates, kEngineSymbols[i], result.prefix, 2, order++);
                }
            }
            for (std::size_t i = 0; i < stdCount; ++i) {
                if (kStdSymbols[i].scope[0] != '\0') {
                    AddSymbol(candidates, kStdSymbols[i], result.prefix, 2, order++);
                }
            }
        }
    }

    // Identifiers already present in the open document. These are useful for
    // project classes (e.g. DemoSpinner) and local variable names. Use a small
    // word scanner; no full C++ parse is attempted.
    if (context == Context::Global) {
        std::unordered_set<std::string> seen;
        std::size_t at = 0;
        while (at < text.size()) {
            if (!IsCompletionWordStart(text[at])) {
                ++at;
                continue;
            }
            const std::size_t begin = at++;
            while (at < text.size() && IsCompletionWordChar(text[at])) {
                ++at;
            }
            const std::string word = text.substr(begin, at - begin);
            if (word.size() < 2 || word == result.prefix || seen.count(word) != 0) {
                continue;
            }
            // Skip words belonging to the fragment at the caret only once.
            if (begin == start && at == caret) {
                continue;
            }
            // Do not repeat built-in labels as document words.
            if (FindFirstSymbol(kEngineSymbols, engineCount, word) ||
                FindFirstSymbol(kStdSymbols, stdCount, word) ||
                FindFirstSymbol(kGlobalSymbols, globalCount, word)) {
                continue;
            }
            bool isKeyword = false;
            for (const KeywordEntry& keyword : kKeywords) {
                if (word == keyword.label) {
                    isKeyword = true;
                    break;
                }
            }
            if (isKeyword) {
                continue;
            }
            seen.insert(word);
            CompletionItem item;
            item.label = word;
            item.detail = "当前文件";
            item.insertText = word;
            item.kind = CompletionKind::Variable;
            AddCandidate(candidates, item, result.prefix, 3, order++);
        }
    }

    const bool emptyPrefix = result.prefix.empty();
    std::sort(candidates.begin(), candidates.end(),
              [&](const Candidate& a, const Candidate& b) {
                  if (a.score != b.score) {
                      return a.score < b.score;
                  }
                  if (a.priority != b.priority) {
                      return a.priority < b.priority;
                  }
                  if (!emptyPrefix && a.item.label.size() != b.item.label.size()) {
                      return a.item.label.size() < b.item.label.size();
                  }
                  if (a.sortLabel != b.sortLabel) {
                      return a.sortLabel < b.sortLabel;
                  }
                  return a.order < b.order;
              });

    std::unordered_set<std::string> emitted;
    constexpr std::size_t kMaxItems = 400;
    for (const Candidate& candidate : candidates) {
        if (emitted.count(candidate.item.label) != 0) {
            continue;
        }
        emitted.insert(candidate.item.label);
        result.items.push_back(candidate.item);
        if (result.items.size() >= kMaxItems) {
            break;
        }
    }
    return result;
}

} // namespace intro
