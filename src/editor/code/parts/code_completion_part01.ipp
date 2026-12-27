namespace {

struct BuiltinSymbol {
    const char* label;
    const char* detail;
    CompletionKind kind;
    const char* scope;
};

#define SYMBOL(label, detail, kind, scope) {label, detail, kind, scope}

const BuiltinSymbol kEngineSymbols[] = {
#include "editor/code/completion_data.inc"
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

// ---------------------------------------------------------------------------
// Lightweight document index for user-declared classes, fields and methods.
// It deliberately does not try to be a C++ parser: it only understands the
// declaration shapes needed by member completion (class / struct bodies,
// access labels, base lists, methods, fields, locals and function parameters)
// and ignores comments, literals and preprocessor lines.
// ---------------------------------------------------------------------------

struct DocToken {
    std::string text;
    std::size_t begin = 0;
    std::size_t end = 0;
    bool ident = false;
};

struct UserMember {
    std::string name;
    std::string type;
    std::string signature;
    CompletionKind kind = CompletionKind::Field;
    bool isPublic = true;
    bool isStatic = false;
};

struct UserType {
    std::string name;
    std::vector<std::string> bases;
    std::vector<UserMember> members;
    std::size_t bodyBegin = 0;
    std::size_t bodyEnd = 0;
};

struct UserVariable {
    std::string name;
    std::string type;
    std::size_t scopeBegin = 0;
    std::size_t scopeEnd = 0;
    std::size_t declaredAt = 0;
};

struct DocumentIndex {
    std::string clean;
    std::vector<DocToken> tokens;
    std::vector<int> matching;
    std::vector<std::pair<std::size_t, std::size_t>> braces;
    std::vector<UserType> types;
    std::vector<UserVariable> variables;
};

bool IsIdentifierToken(const DocToken& token) {
    return token.ident;
}

bool IsTypeSpecifierKeyword(const std::string& word) {
    static const std::unordered_set<std::string> kTypes = {
        "auto",    "bool",     "char",     "char8_t", "char16_t",
        "char32_t", "double",  "float",    "int",     "long",
        "short",   "signed",   "unsigned", "void",    "wchar_t",
        "size_t",  "ptrdiff_t", "int8_t",  "uint8_t", "int16_t",
        "uint16_t", "int32_t", "uint32_t", "int64_t", "uint64_t",
    };
    return kTypes.count(word) != 0;
}

bool IsDeclarationQualifier(const std::string& word) {
    return word == "const" || word == "volatile" || word == "static" ||
           word == "mutable" || word == "constexpr" || word == "constinit" ||
           word == "inline" || word == "extern" || word == "register" ||
           word == "virtual" || word == "explicit" || word == "friend" ||
           word == "thread_local" || word == "typename" || word == "struct" ||
           word == "class" || word == "enum" || word == "union";
}

bool IsControlWord(const std::string& word) {
    static const std::unordered_set<std::string> kWords = {
        "if", "else", "for", "while", "switch", "catch", "return", "sizeof",
        "alignof", "decltype", "noexcept", "throw", "new", "delete", "case",
        "do", "try", "using", "namespace", "typedef", "static_assert", "public",
        "private", "protected", "this", "operator", "template", "requires",
    };
    return kWords.count(word) != 0;
}

// Replaces comments, string/character literals and preprocessor directives
// with spaces while keeping every original byte offset intact.
std::string CompletionCleanSource(const std::string& source) {
    std::string clean = source;
    const std::size_t n = clean.size();
    std::size_t i = 0;
    bool atLineStart = true;
    while (i < n) {
        const char c = clean[i];
        if (c == '\n') {
            atLineStart = true;
            ++i;
            continue;
        }
        if (atLineStart && (c == ' ' || c == '\t' || c == '\r')) {
            ++i;
            continue;
        }
        if (atLineStart && c == '#') {
            while (i < n && clean[i] != '\n') {
                clean[i++] = ' ';
            }
            continue;
        }
        atLineStart = false;
        if (c == '/' && i + 1 < n && clean[i + 1] == '/') {
            while (i < n && clean[i] != '\n') {
                clean[i++] = ' ';
            }
            continue;
        }
        if (c == '/' && i + 1 < n && clean[i + 1] == '*') {
            clean[i++] = ' ';
            clean[i++] = ' ';
            while (i < n) {
                if (clean[i] == '*' && i + 1 < n && clean[i + 1] == '/') {
                    clean[i++] = ' ';
                    clean[i++] = ' ';
                    break;
                }
                if (clean[i] != '\n') {
                    clean[i] = ' ';
                }
                ++i;
            }
            continue;
        }
        // Raw string literal: R"delimiter( ... )delimiter".
        if (c == 'R' && i + 1 < n && clean[i + 1] == '"') {
            const std::size_t open = clean.find('(', i + 2);
            if (open != std::string::npos) {
                const std::string delimiter = clean.substr(i + 2, open - i - 2);
                const std::string terminator = ")" + delimiter + "\"";
                const std::size_t close = clean.find(terminator, open + 1);
                const std::size_t end =
                    close == std::string::npos ? n : close + terminator.size();
                for (std::size_t k = i; k < end; ++k) {
                    if (clean[k] != '\n') {
                        clean[k] = ' ';
                    }
                }
                i = end;
                continue;
            }
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            clean[i++] = ' ';
            while (i < n) {
                if (clean[i] == '\\' && i + 1 < n) {
                    if (clean[i] != '\n') {
                        clean[i] = ' ';
                    }
                    if (clean[i + 1] != '\n') {
                        clean[i + 1] = ' ';
                    }
                    i += 2;
                    continue;
                }
                const char current = clean[i];
                if (current != '\n') {
                    clean[i] = ' ';
                }
                ++i;
                if (current == quote) {
                    break;
                }
            }
            continue;
        }
        ++i;
    }
    return clean;
}

std::vector<DocToken> CompletionTokenize(const std::string& clean) {
    std::vector<DocToken> tokens;
    std::size_t i = 0;
    while (i < clean.size()) {
        const unsigned char c = static_cast<unsigned char>(clean[i]);
        if (std::isspace(c)) {
            ++i;
            continue;
        }
        const std::size_t begin = i;
        if (IsCompletionWordStart(clean[i])) {
            ++i;
            while (i < clean.size() && IsCompletionWordChar(clean[i])) {
                ++i;
            }
            tokens.push_back(
                {clean.substr(begin, i - begin), begin, i, true});
        } else if (c >= '0' && c <= '9') {
            ++i;
            while (i < clean.size() &&
                   (IsCompletionWordChar(clean[i]) || clean[i] == '.')) {
                ++i;
            }
            tokens.push_back({clean.substr(begin, i - begin), begin, i, false});
        } else if ((clean[i] == ':' || clean[i] == '-') && i + 1 < clean.size() &&
                   ((clean[i] == ':' && clean[i + 1] == ':') ||
                    (clean[i] == '-' && clean[i + 1] == '>'))) {
            i += 2;
            tokens.push_back({clean.substr(begin, 2), begin, i, false});
        } else {
            ++i;
            tokens.push_back({clean.substr(begin, 1), begin, i, false});
        }
    }
    return tokens;
}

std::string JoinTypeTokens(const std::vector<DocToken>& tokens, std::size_t begin,
                           std::size_t end) {
    std::string out;
    for (std::size_t i = begin; i < end && i < tokens.size(); ++i) {
        const std::string& text = tokens[i].text;
        const bool spaceBefore =
            !out.empty() && text != "::" && text != "<" && text != ">" &&
            text != "," && text != "*" && text != "&" && text != "[" && text != "]" &&
            text != "..." && text != "(" && text != ")";
        const char last = out.empty() ? '\0' : out.back();
        const bool previousJoins =
            last == ':' || last == '<' || last == '*' || last == '&' || last == '(';
        if (spaceBefore && !previousJoins) {
            out.push_back(' ');
        }
        out += text;
    }
    return out;
}

std::string CollapseSignature(const std::string& source, std::size_t begin,
                              std::size_t end) {
    std::string out;
    bool pendingSpace = false;
    for (std::size_t i = begin; i < end && i < source.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(source[i]);
        if (std::isspace(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) {
            out.push_back(' ');
            pendingSpace = false;
        }
        out.push_back(source[i]);
    }
    return out;
}

bool ParseTypeSpecifier(const std::vector<DocToken>& tokens, std::size_t& at,
                        std::size_t limit, std::string& typeText,
                        std::string& baseName) {
    while (at < limit && tokens[at].text == "[") {
        int depth = 0;
        while (at < limit) {
            if (tokens[at].text == "[") {
                ++depth;
            } else if (tokens[at].text == "]") {
                --depth;
                if (depth == 0) {
                    ++at;
                    break;
                }
            }
            ++at;
        }
    }
    while (at < limit && IsDeclarationQualifier(tokens[at].text)) {
        ++at;
    }
    if (at >= limit) {
        return false;
    }
    const std::size_t start = at;
    if (tokens[at].ident && IsTypeSpecifierKeyword(tokens[at].text)) {
        while (at < limit && tokens[at].ident &&
               IsTypeSpecifierKeyword(tokens[at].text)) {
            ++at;
        }
    } else if (tokens[at].ident && !IsControlWord(tokens[at].text) &&
               !IsDeclarationQualifier(tokens[at].text)) {
        ++at;
        while (at + 1 < limit && tokens[at].text == "::" && tokens[at + 1].ident) {
            at += 2;
        }
        if (at < limit && tokens[at].text == "<") {
            int depth = 0;
            while (at < limit) {
                if (tokens[at].text == "<") {
                    ++depth;
                } else if (tokens[at].text == ">") {
                    --depth;
                    if (depth == 0) {
                        ++at;
                        break;
                    }
                } else if (tokens[at].text == ";" || tokens[at].text == "{") {
                    return false;
                }
                ++at;
            }
            if (depth != 0) {
                return false;
            }
        }
    } else {
        return false;
    }
    while (at < limit &&
           (tokens[at].text == "const" || tokens[at].text == "volatile")) {
        ++at;
    }
    typeText = JoinTypeTokens(tokens, start, at);
    baseName = LastTypeSegment(typeText);
    return !baseName.empty();
}

std::size_t InnermostBraceScope(const DocumentIndex& index, std::size_t tokenIndex,
                                std::size_t* scopeEnd) {
    std::size_t bestOpen = 0;
    std::size_t bestClose = index.tokens.empty() ? 0 : index.tokens.size() - 1;
    bool found = false;
    for (const auto& brace : index.braces) {
        if (brace.first < tokenIndex && tokenIndex < brace.second &&
            (!found || brace.first > bestOpen)) {
            bestOpen = brace.first;
            bestClose = brace.second;
            found = true;
        }
    }
    if (!found) {
        *scopeEnd = index.clean.size();
        return 0;
    }
    *scopeEnd = index.tokens[bestClose].end;
    return index.tokens[bestOpen].begin;
}

void AddIndexedVariable(DocumentIndex& index, std::size_t tokenIndex,
                        const std::string& name, const std::string& type) {
    if (name.empty() || type.empty()) {
        return;
    }
    UserVariable variable;
    variable.name = name;
    variable.type = type;
    std::size_t scopeEnd = index.clean.size();
    const std::size_t scopeBegin = InnermostBraceScope(index, tokenIndex, &scopeEnd);
    variable.scopeBegin = scopeBegin;
    variable.scopeEnd = scopeEnd;
    variable.declaredAt = index.tokens[tokenIndex].begin;
    index.variables.push_back(std::move(variable));
}

void TryParseVariablesAt(DocumentIndex& index, std::size_t start, std::size_t limit) {
    const std::vector<DocToken>& tokens = index.tokens;
    if (start >= limit || !tokens[start].ident) {
        return;
    }
    if (start > 0) {
        const std::string& previous = tokens[start - 1].text;
        if (previous != ";" && previous != "{" && previous != "}" &&
            previous != "(" && previous != "," && previous != ":" &&
            previous != "public" && previous != "private" &&
            previous != "protected") {
            return;
        }
    }
    std::size_t at = start;
    std::string baseType;
    std::string baseName;
    if (!ParseTypeSpecifier(tokens, at, limit, baseType, baseName)) {
        return;
    }
    // Direct initialization with parentheses is usually a function
    // declaration at this level; leave it to member parsing instead.
    auto parseDeclarator = [&](std::size_t& cursor, const std::string& typePrefix,
                               bool first) -> bool {
        const std::size_t pointerStart = cursor;
        while (cursor < limit &&
               (tokens[cursor].text == "*" || tokens[cursor].text == "&" ||
                tokens[cursor].text == "const" || tokens[cursor].text == "volatile")) {
            ++cursor;
        }
        if (cursor >= limit || !tokens[cursor].ident ||
            IsControlWord(tokens[cursor].text) ||
            IsTypeSpecifierKeyword(tokens[cursor].text)) {
            return false;
        }
        const std::size_t nameIndex = cursor;
        const std::string name = tokens[cursor].text;
        ++cursor;
        if (cursor >= limit) {
            return false;
        }
        const std::string& after = tokens[cursor].text;
        if (after != "=" && after != ";" && after != "," && after != "{" &&
            after != "[" && after != ")" && after != ":") {
            return false;
        }
        std::string type = typePrefix;
        if (!first) {
            const std::string pointerText =
                JoinTypeTokens(tokens, pointerStart, nameIndex);
            if (pointerText.rfind("*", 0) != std::string::npos ||
                pointerText.rfind("&", 0) != std::string::npos) {
                std::string suffix;
                for (std::size_t k = pointerStart; k < nameIndex; ++k) {
                    if (tokens[k].text == "*" || tokens[k].text == "&") {
                        suffix += tokens[k].text;
                    }
                }
                type += suffix;
            }
        } else {
            type = JoinTypeTokens(tokens, start, nameIndex);
        }
        AddIndexedVariable(index, nameIndex, name, type);
        // Skip an optional array suffix and initializer.
        while (cursor < limit) {
            if (tokens[cursor].text == "[") {
                int depth = 0;
                while (cursor < limit) {
                    if (tokens[cursor].text == "[") {
                        ++depth;
                    } else if (tokens[cursor].text == "]") {
                        --depth;
                        if (depth == 0) {
                            ++cursor;
                            break;
                        }
                    }
                    ++cursor;
                }
                continue;
            }
            if (tokens[cursor].text == "=" || tokens[cursor].text == "{" ||
                tokens[cursor].text == "(") {
                const std::string open = tokens[cursor].text;
                const std::string close =
                    open == "=" ? "" : (open == "{" ? "}" : ")");
                if (open == "=") {
                    ++cursor;
                    int paren = 0;
                    int bracket = 0;
                    int brace = 0;
                    int angle = 0;
                    while (cursor < limit) {
                        const std::string& text = tokens[cursor].text;
                        if (text == "(") ++paren;
                        else if (text == ")") { if (paren == 0) break; --paren; }
                        else if (text == "[") ++bracket;
                        else if (text == "]") --bracket;
                        else if (text == "{") ++brace;
                        else if (text == "}") { if (brace == 0) break; --brace; }
                        else if (text == "<") ++angle;
                        else if (text == ">") { if (angle > 0) --angle; }
                        if (paren == 0 && bracket == 0 && brace == 0 && angle == 0 &&
                            (text == "," || text == ";" || text == ")")) {
                            break;
                        }
                        ++cursor;
                    }
                } else {
                    int depth = 0;
                    while (cursor < limit) {
                        if (tokens[cursor].text == open) {
                            ++depth;
                        } else if (tokens[cursor].text == close) {
                            --depth;
                            if (depth == 0) {
                                ++cursor;
                                break;
                            }
                        }
                        ++cursor;
                    }
                }
                continue;
            }
            break;
        }
        return true;
    };
    std::size_t cursor = at;
    if (cursor >= limit) {
        return;
    }
    if (tokens[cursor].text == "(") {
        return; // function declaration, not a variable
    }
    if (!parseDeclarator(cursor, baseType, true)) {
        return;
    }
    // Additional comma-separated declarators share the base type.
    while (cursor < limit && tokens[cursor].text == ",") {
        ++cursor;
        if (!parseDeclarator(cursor, baseName, false)) {
            break;
        }
    }
}

bool ParseClassDefinitionAt(DocumentIndex& index, std::size_t keywordIndex,
                            UserType& result) {
    const std::vector<DocToken>& tokens = index.tokens;
    std::size_t at = keywordIndex + 1;
    while (at < tokens.size() &&
           (tokens[at].text == "final" || tokens[at].text == "alignas" ||
            tokens[at].text == "__declspec")) {
        if ((tokens[at].text == "alignas" || tokens[at].text == "__declspec") &&
            at + 1 < tokens.size() && tokens[at + 1].text == "(") {
            const int close = index.matching[at + 1];
            if (close < 0) {
                return false;
            }
            at = static_cast<std::size_t>(close) + 1;
            continue;
        }
        ++at;
    }
    if (at >= tokens.size() || !tokens[at].ident ||
        IsControlWord(tokens[at].text)) {
        return false;
    }
    result.name = tokens[at].text;
    ++at;
    if (at < tokens.size() && tokens[at].text == "final") {
        ++at;
    }
    if (at >= tokens.size() ||
        (tokens[at].text != ":" && tokens[at].text != "{")) {
        return false;
    }
    if (at < tokens.size() && tokens[at].text == ":") {
        ++at;
        int angle = 0;
        int paren = 0;
        std::size_t baseStart = at;
        auto addBase = [&](std::size_t begin, std::size_t end) {
            std::string name;
            for (std::size_t k = begin; k < end; ++k) {
                if (tokens[k].text == "<") {
                    break;
                }
                if (tokens[k].text == "::") {
                    if (!name.empty()) {
                        name += "::";
                    }
                    continue;
                }
                if (tokens[k].ident && tokens[k].text != "public" &&
                    tokens[k].text != "private" && tokens[k].text != "protected" &&
                    tokens[k].text != "virtual") {
                    name += tokens[k].text;
                }
            }
            if (!name.empty()) {
                result.bases.push_back(name);
            }
        };
        for (; at < tokens.size(); ++at) {
            const std::string& text = tokens[at].text;
            if (text == "<") ++angle;
            else if (text == ">") { if (angle > 0) --angle; }
            else if (text == "(") ++paren;
            else if (text == ")") { if (paren > 0) --paren; }
            if (angle == 0 && paren == 0 && (text == "," || text == "{")) {
                addBase(baseStart, at);
                if (text == ",") {
                    baseStart = at + 1;
                    continue;
                }
                break;
            }
        }
    }
    while (at < tokens.size() && tokens[at].text != "{" &&
           tokens[at].text != ";") {
        ++at;
    }
    if (at >= tokens.size() || tokens[at].text != "{" || index.matching[at] < 0) {
        return false;
    }
    result.bodyBegin = at + 1;
    result.bodyEnd = static_cast<std::size_t>(index.matching[at]);
    return true;
}
