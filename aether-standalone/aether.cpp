// AETHER Standalone Compiler & Virtual Machine (C++20)
// Zero external dependencies. Runs .ae files, inline code, bytecode disassembly, and REPL.
// Build: g++ -std=c++20 -O2 -Wall -Wextra aether.cpp -o aether

#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace aether {

struct RuntimeErr : std::runtime_error {
    int line;
    RuntimeErr(const std::string& msg, int line = 0) : std::runtime_error(msg), line(line) {}
};

struct CompileErr : std::runtime_error {
    int line;
    int col;
    CompileErr(const std::string& msg, int line = 0, int col = 0)
        : std::runtime_error(msg), line(line), col(col) {}
};

// ===================== Values =====================

struct Value;
struct ListObj;
struct MapObj;
struct StructObj;
struct EnumObj;
struct ClosureObj;
struct BuiltinObj;

using ListPtr = std::shared_ptr<ListObj>;
using MapPtr = std::shared_ptr<MapObj>;
using StructPtr = std::shared_ptr<StructObj>;
using EnumPtr = std::shared_ptr<EnumObj>;
using ClosurePtr = std::shared_ptr<ClosureObj>;
using BuiltinPtr = std::shared_ptr<BuiltinObj>;
using CellPtr = std::shared_ptr<Value>;

struct Value {
    using Data = std::variant<std::monostate, int64_t, double, bool, std::string,
                              ListPtr, MapPtr, StructPtr, EnumPtr, ClosurePtr, BuiltinPtr>;
    Data data;

    Value() : data(std::monostate{}) {}
    Value(int64_t v) : data(v) {}
    Value(double v) : data(v) {}
    Value(bool v) : data(v) {}
    Value(std::string v) : data(std::move(v)) {}
    Value(const char* v) : data(std::string(v)) {}
    Value(ListPtr v) : data(std::move(v)) {}
    Value(MapPtr v) : data(std::move(v)) {}
    Value(StructPtr v) : data(std::move(v)) {}
    Value(EnumPtr v) : data(std::move(v)) {}
    Value(ClosurePtr v) : data(std::move(v)) {}
    Value(BuiltinPtr v) : data(std::move(v)) {}

    bool is_nil() const { return std::holds_alternative<std::monostate>(data); }
    bool is_int() const { return std::holds_alternative<int64_t>(data); }
    bool is_float() const { return std::holds_alternative<double>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_str() const { return std::holds_alternative<std::string>(data); }
    bool is_list() const { return std::holds_alternative<ListPtr>(data); }
    bool is_map() const { return std::holds_alternative<MapPtr>(data); }
    bool is_struct() const { return std::holds_alternative<StructPtr>(data); }
    bool is_enum() const { return std::holds_alternative<EnumPtr>(data); }
    bool is_closure() const { return std::holds_alternative<ClosurePtr>(data); }
    bool is_builtin() const { return std::holds_alternative<BuiltinPtr>(data); }

    bool truthy() const {
        if (is_nil()) return false;
        if (is_bool()) return std::get<bool>(data);
        if (is_int()) return std::get<int64_t>(data) != 0;
        if (is_float()) return std::get<double>(data) != 0.0;
        if (is_str()) return !std::get<std::string>(data).empty();
        return true;
    }
};

struct ListObj {
    std::vector<Value> items;
};

struct MapObj {
    std::vector<std::pair<std::string, Value>> entries;
    int find(const std::string& k) const {
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].first == k) return static_cast<int>(i);
        return -1;
    }
    void set(const std::string& k, Value v) {
        int idx = find(k);
        if (idx >= 0) entries[idx].second = std::move(v);
        else entries.push_back({k, std::move(v)});
    }
};

struct StructObj {
    std::string name;
    std::vector<std::string> field_names;
    std::vector<Value> fields;
    int get_index(const std::string& f) const {
        for (size_t i = 0; i < field_names.size(); ++i)
            if (field_names[i] == f) return static_cast<int>(i);
        return -1;
    }
};

struct EnumObj {
    std::string enum_name;
    std::string variant;
    std::vector<Value> payload;
};

struct FnCode;
struct ClosureObj {
    int fn_idx;
    std::vector<CellPtr> captures;
};

struct BuiltinObj {
    std::string name;
    std::function<Value(const std::vector<Value>&, int line)> fn;
};

static std::string type_name_of(const Value& v) {
    if (v.is_nil()) return "none";
    if (v.is_int()) return "i64";
    if (v.is_float()) return "f64";
    if (v.is_bool()) return "bool";
    if (v.is_str()) return "string";
    if (v.is_list()) return "List";
    if (v.is_map()) return "Map";
    if (v.is_struct()) return std::get<StructPtr>(v.data)->name;
    if (v.is_enum()) return std::get<EnumPtr>(v.data)->enum_name;
    if (v.is_closure() || v.is_builtin()) return "fn";
    return "unknown";
}

static std::string format_value(const Value& v, bool quote_str = false) {
    if (v.is_nil()) return "none";
    if (v.is_int()) return std::to_string(std::get<int64_t>(v.data));
    if (v.is_float()) {
        double d = std::get<double>(v.data);
        std::ostringstream oss;
        oss << d;
        std::string s = oss.str();
        if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
            s.find('E') == std::string::npos && std::isfinite(d)) {
            s += ".0";
        }
        return s;
    }
    if (v.is_bool()) return std::get<bool>(v.data) ? "true" : "false";
    if (v.is_str()) {
        const auto& s = std::get<std::string>(v.data);
        return quote_str ? ("\"" + s + "\"") : s;
    }
    if (v.is_map()) {
        const auto& entries = std::get<MapPtr>(v.data)->entries;
        std::string out = "{";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i > 0) out += ", ";
            out += "\"" + entries[i].first + "\": " + format_value(entries[i].second, true);
        }
        return out + "}";
    }
    if (v.is_list()) {
        const auto& items = std::get<ListPtr>(v.data)->items;
        std::string out = "[";
        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) out += ", ";
            out += format_value(items[i], true);
        }
        return out + "]";
    }
    if (v.is_struct()) {
        const auto& st = std::get<StructPtr>(v.data);
        std::string out = st->name + "(";
        for (size_t i = 0; i < st->fields.size(); ++i) {
            if (i > 0) out += ", ";
            out += format_value(st->fields[i], true);
        }
        return out + ")";
    }
    if (v.is_enum()) {
        const auto& ev = std::get<EnumPtr>(v.data);
        if (ev->payload.empty()) return ev->variant;
        std::string out = ev->variant + "(";
        for (size_t i = 0; i < ev->payload.size(); ++i) {
            if (i > 0) out += ", ";
            out += format_value(ev->payload[i], true);
        }
        return out + ")";
    }
    if (v.is_closure()) return "<fn>";
    if (v.is_builtin()) return "<builtin:" + std::get<BuiltinPtr>(v.data)->name + ">";
    return "none";
}

static bool values_equal(const Value& a, const Value& b) {
    if (a.data.index() != b.data.index()) return false;
    if (a.is_nil()) return true;
    if (a.is_int()) return std::get<int64_t>(a.data) == std::get<int64_t>(b.data);
    if (a.is_float()) return std::get<double>(a.data) == std::get<double>(b.data);
    if (a.is_bool()) return std::get<bool>(a.data) == std::get<bool>(b.data);
    if (a.is_str()) return std::get<std::string>(a.data) == std::get<std::string>(b.data);
    if (a.is_map()) {
        const auto& ma = std::get<MapPtr>(a.data)->entries;
        const auto& mb = std::get<MapPtr>(b.data)->entries;
        if (ma.size() != mb.size()) return false;
        for (size_t i = 0; i < ma.size(); ++i)
            if (ma[i].first != mb[i].first || !values_equal(ma[i].second, mb[i].second)) return false;
        return true;
    }
    if (a.is_list()) {
        const auto& la = std::get<ListPtr>(a.data)->items;
        const auto& lb = std::get<ListPtr>(b.data)->items;
        if (la.size() != lb.size()) return false;
        for (size_t i = 0; i < la.size(); ++i)
            if (!values_equal(la[i], lb[i])) return false;
        return true;
    }
    if (a.is_struct()) {
        const auto& sa = std::get<StructPtr>(a.data);
        const auto& sb = std::get<StructPtr>(b.data);
        if (sa->name != sb->name || sa->fields.size() != sb->fields.size()) return false;
        for (size_t i = 0; i < sa->fields.size(); ++i)
            if (!values_equal(sa->fields[i], sb->fields[i])) return false;
        return true;
    }
    if (a.is_enum()) {
        const auto& ea = std::get<EnumPtr>(a.data);
        const auto& eb = std::get<EnumPtr>(b.data);
        if (ea->enum_name != eb->enum_name || ea->variant != eb->variant ||
            ea->payload.size() != eb->payload.size())
            return false;
        for (size_t i = 0; i < ea->payload.size(); ++i)
            if (!values_equal(ea->payload[i], eb->payload[i])) return false;
        return true;
    }
    if (a.is_closure()) return std::get<ClosurePtr>(a.data) == std::get<ClosurePtr>(b.data);
    if (a.is_builtin()) return std::get<BuiltinPtr>(a.data) == std::get<BuiltinPtr>(b.data);
    return false;
}

// ===================== Lexer =====================

enum class TokKind {
    Ident, Keyword, Int, Float, String, FString, Op, Newline, Indent, Dedent, Eof
};

struct Token {
    TokKind kind;
    std::string text;
    std::string value;
    int line;
    int col;
};

static const std::unordered_set<std::string> KEYWORDS = {
    "let", "var", "fn", "return", "if", "elif", "else", "while", "for", "in",
    "true", "false", "and", "or", "not", "struct", "enum", "trait", "impl",
    "match", "import", "pass", "break", "continue", "class", "as"
};

static const std::vector<std::string> OPERATORS = {
    "->", "=>", "==", "!=", "<=", ">=", "+=", "-=", "*=", "/=", "%=", "**", "..",
    ":", ",", ".", "(", ")", "[", "]", "{", "}", "+", "-", "*", "/", "%", "=", "<", ">", "|"
};

static bool is_ident_start(unsigned char c) {
    return std::isalpha(c) || c == '_' || c >= 0x80;
}

static bool is_ident_part(unsigned char c) {
    return std::isalnum(c) || c == '_' || c >= 0x80;
}

static std::vector<Token> lex(const std::string& raw_src) {
    std::string src;
    src.reserve(raw_src.size());
    for (size_t i = 0; i < raw_src.size(); ++i) {
        if (raw_src[i] == '\r') {
            src.push_back('\n');
            if (i + 1 < raw_src.size() && raw_src[i + 1] == '\n') ++i;
        } else {
            src.push_back(raw_src[i]);
        }
    }

    std::vector<Token> tokens;
    std::vector<int> indents = {0};
    size_t i = 0;
    int line = 1;
    size_t line_start = 0;
    int depth = 0;
    bool at_line_start = true;

    auto push = [&](TokKind k, size_t start, size_t end, const std::string& val = "") {
        tokens.push_back({k, src.substr(start, end - start), val, line, static_cast<int>(start - line_start) + 1});
    };

    while (i < src.size()) {
        if (at_line_start && depth == 0) {
            at_line_start = false;
            size_t j = i;
            while (j < src.size() && src[j] == ' ') ++j;
            if (j < src.size() && src[j] == '\t') {
                throw CompileErr("Tabs are not allowed in indentation, use spaces", line, static_cast<int>(j - line_start) + 1);
            }
            bool blank = (j >= src.size() || src[j] == '\n' || src[j] == '#');
            if (!blank) {
                int width = static_cast<int>(j - i);
                if (width > indents.back()) {
                    indents.push_back(width);
                    push(TokKind::Indent, i, j);
                } else {
                    while (width < indents.back()) {
                        indents.pop_back();
                        push(TokKind::Dedent, j, j);
                    }
                    if (width != indents.back()) {
                        throw CompileErr("Indentation does not match any outer level", line, static_cast<int>(j - line_start) + 1);
                    }
                }
            }
            i = j;
            continue;
        }

        char c = src[i];
        if (c == '\n') {
            if (depth == 0) {
                if (!tokens.empty() &&
                    tokens.back().kind != TokKind::Newline &&
                    tokens.back().kind != TokKind::Indent &&
                    tokens.back().kind != TokKind::Dedent) {
                    push(TokKind::Newline, i, i + 1);
                }
            }
            ++i;
            ++line;
            line_start = i;
            at_line_start = true;
            continue;
        }
        if (c == ' ' || c == '\t') { ++i; continue; }
        if (c == '#') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (c == '"' || (c == 'f' && i + 1 < src.size() && src[i + 1] == '"')) {
            size_t start = i;
            bool is_f = (c == 'f');
            if (is_f) ++i;
            ++i;
            std::string val;
            bool closed = false;
            int braces = 0;
            while (i < src.size() && src[i] != '\n') {
                char ch = src[i];
                if (ch == '"' && braces == 0) { closed = true; ++i; break; }
                if (is_f && ch == '{') ++braces;
                if (is_f && ch == '}') braces = std::max(0, braces - 1);
                if (ch == '\\' && i + 1 < src.size()) {
                    char e = src[i + 1];
                    if (e == 'n') val.push_back('\n');
                    else if (e == 't') val.push_back('\t');
                    else if (e == 'r') val.push_back('\r');
                    else if (e == '"') val.push_back('"');
                    else if (e == '\\') val.push_back('\\');
                    else if (is_f && (e == '{' || e == '}')) { val.push_back('\\'); val.push_back(e); }
                    else throw CompileErr(std::string("Unknown string escape \\") + e, line, static_cast<int>(i - line_start) + 1);
                    i += 2;
                    continue;
                }
                val.push_back(ch);
                ++i;
            }
            if (!closed) throw CompileErr("Unterminated string literal", line, static_cast<int>(start - line_start) + 1);
            push(is_f ? TokKind::FString : TokKind::String, start, i, val);
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = i;
            while (i < src.size() && (std::isdigit(static_cast<unsigned char>(src[i])) || src[i] == '_')) ++i;
            TokKind k = TokKind::Int;
            if (i + 1 < src.size() && src[i] == '.' && std::isdigit(static_cast<unsigned char>(src[i + 1]))) {
                k = TokKind::Float;
                ++i;
                while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
            }
            push(k, start, i);
            continue;
        }
        if (is_ident_start(static_cast<unsigned char>(c))) {
            size_t start = i;
            while (i < src.size() && is_ident_part(static_cast<unsigned char>(src[i]))) ++i;
            std::string text = src.substr(start, i - start);
            push(KEYWORDS.count(text) ? TokKind::Keyword : TokKind::Ident, start, i);
            continue;
        }
        bool matched = false;
        for (const auto& op : OPERATORS) {
            if (src.compare(i, op.size(), op) == 0) {
                if (op == "(" || op == "[" || op == "{") ++depth;
                if (op == ")" || op == "]" || op == "}") depth = std::max(0, depth - 1);
                push(TokKind::Op, i, i + op.size());
                i += op.size();
                matched = true;
                break;
            }
        }
        if (matched) continue;
        throw CompileErr(std::string("Unexpected character '") + c + "'", line, static_cast<int>(i - line_start) + 1);
    }

    if (!tokens.empty() && tokens.back().kind != TokKind::Newline) {
        tokens.push_back({TokKind::Newline, "", "", line, 1});
    }
    while (indents.size() > 1) {
        indents.pop_back();
        tokens.push_back({TokKind::Dedent, "", "", line, 1});
    }
    tokens.push_back({TokKind::Eof, "", "", line, 1});
    return tokens;
}

// ===================== AST =====================

struct Expr;
struct Stmt;
using ExprPtr = std::shared_ptr<Expr>;
using StmtPtr = std::shared_ptr<Stmt>;

struct Expr {
    enum Kind {
        IntLit, FloatLit, BoolLit, StrLit, FStrLit, Ident, ListLit, MapLit,
        Unary, Binary, Range, Call, Index, Field, Lambda
    };
    Kind kind;
    int line = 0;
    int64_t ival = 0;
    double fval = 0.0;
    bool bval = false;
    std::string sval;
    std::vector<ExprPtr> list;
    std::vector<std::pair<ExprPtr, ExprPtr>> map_entries;
    std::vector<std::string> fstr_parts;
    std::vector<ExprPtr> fstr_exprs;
    std::string op;
    ExprPtr lhs, rhs;
    std::vector<ExprPtr> args;
    std::vector<std::string> params;
    ExprPtr body;
};

struct MatchArm {
    std::string pattern; // "_" or variant name or literal
    bool is_wildcard = false;
    bool has_lit = false;
    ExprPtr lit_expr;
    std::vector<std::string> binds;
    std::vector<StmtPtr> body;
    int line = 0;
};

struct FnDecl {
    std::string name;
    std::string owner_type; // non-empty for methods
    std::vector<std::string> params;
    std::vector<StmtPtr> body;
    int line = 0;
};

struct Stmt {
    enum Kind {
        Let, Var, Assign, ExprStmt, Return, Break, Continue, Pass,
        If, While, For, Match, FnDef
    };
    Kind kind;
    int line = 0;
    std::string name;
    std::string op;
    ExprPtr target;
    ExprPtr value;
    std::vector<std::pair<ExprPtr, std::vector<StmtPtr>>> branches;
    std::vector<StmtPtr> else_body;
    std::vector<StmtPtr> body;
    std::vector<MatchArm> arms;
    std::shared_ptr<FnDecl> fn_decl;
};

struct StructDecl {
    std::string name;
    std::vector<std::string> fields;
    std::vector<std::shared_ptr<FnDecl>> methods;
};

struct EnumDecl {
    std::string name;
    std::vector<std::string> variants;
};

struct Program {
    std::vector<StructDecl> structs;
    std::vector<EnumDecl> enums;
    std::vector<std::shared_ptr<FnDecl>> functions;
    std::vector<std::shared_ptr<FnDecl>> methods;
    std::vector<StmtPtr> top_stmts;
    std::vector<std::string> imports;
};

// ===================== Parser =====================

class Parser {
    std::vector<Token> toks;
    size_t pos = 0;

    const Token& peek(int off = 0) const {
        size_t idx = pos + off;
        if (idx >= toks.size()) return toks.back();
        return toks[idx];
    }
    const Token& advance() {
        const Token& t = peek();
        if (pos + 1 < toks.size()) ++pos;
        return t;
    }
    bool check(TokKind k, const std::string& text = "") const {
        const auto& t = peek();
        return t.kind == k && (text.empty() || t.text == text);
    }
    bool match_op(const std::string& text) {
        if (check(TokKind::Op, text)) { advance(); return true; }
        return false;
    }
    bool match_kw(const std::string& text) {
        if (check(TokKind::Keyword, text)) { advance(); return true; }
        return false;
    }
    const Token& expect(TokKind k, const std::string& text = "", const std::string& msg = "") {
        if (check(k, text)) return advance();
        const auto& t = peek();
        std::string m = msg.empty()
            ? ("Expected '" + (text.empty() ? "token" : text) + "', got '" + t.text + "'")
            : msg;
        throw CompileErr(m, t.line, t.col);
    }
    void skip_newlines() {
        while (check(TokKind::Newline)) advance();
    }
    void skip_type_annot() {
        // Consume generic/fn/ident type syntax cleanly
        if (match_kw("fn")) {
            if (match_op("(")) {
                int d = 1;
                while (d > 0 && !check(TokKind::Eof)) {
                    if (match_op("(")) ++d;
                    else if (match_op(")")) --d;
                    else advance();
                }
            }
            if (match_op("->")) skip_type_annot();
            return;
        }
        if (check(TokKind::Ident) || check(TokKind::Keyword)) advance();
        if (match_op("<")) {
            int d = 1;
            while (d > 0 && !check(TokKind::Eof)) {
                if (match_op("<")) ++d;
                else if (match_op(">")) --d;
                else advance();
            }
        }
    }
    void skip_generics() {
        if (match_op("<")) {
            int d = 1;
            while (d > 0 && !check(TokKind::Eof)) {
                if (match_op("<")) ++d;
                else if (match_op(">")) --d;
                else advance();
            }
        }
    }

    std::vector<StmtPtr> parse_block() {
        expect(TokKind::Op, ":", "Expected ':' before block");
        if (!check(TokKind::Newline)) {
            auto s = parse_simple_stmt();
            if (check(TokKind::Newline)) advance();
            return {s};
        }
        advance(); // newline
        skip_newlines();
        expect(TokKind::Indent, "", "Expected indented block");
        std::vector<StmtPtr> out;
        while (!check(TokKind::Dedent) && !check(TokKind::Eof)) {
            skip_newlines();
            if (check(TokKind::Dedent) || check(TokKind::Eof)) break;
            out.push_back(parse_stmt());
            skip_newlines();
        }
        if (check(TokKind::Dedent)) advance();
        return out;
    }

    std::shared_ptr<FnDecl> parse_fn(const std::string& owner = "") {
        auto fn = std::make_shared<FnDecl>();
        fn->line = peek().line;
        fn->owner_type = owner;
        expect(TokKind::Keyword, "fn");
        fn->name = expect(TokKind::Ident, "", "Expected function name").text;
        skip_generics();
        expect(TokKind::Op, "(");
        if (!check(TokKind::Op, ")")) {
            do {
                if (check(TokKind::Op, ")")) break;
                std::string pname = expect(TokKind::Ident, "", "Expected parameter name").text;
                if (match_op(":")) skip_type_annot();
                fn->params.push_back(pname);
            } while (match_op(","));
        }
        expect(TokKind::Op, ")");
        if (match_op("->")) skip_type_annot();
        if (check(TokKind::Op, ":")) {
            fn->body = parse_block();
        } else {
            // Trait method signature without body
            if (check(TokKind::Newline)) advance();
        }
        return fn;
    }

    StructDecl parse_struct() {
        StructDecl sd;
        expect(TokKind::Keyword, "struct");
        sd.name = expect(TokKind::Ident, "", "Expected struct name").text;
        skip_generics();
        expect(TokKind::Op, ":");
        expect(TokKind::Newline);
        skip_newlines();
        expect(TokKind::Indent);
        while (!check(TokKind::Dedent) && !check(TokKind::Eof)) {
            skip_newlines();
            if (check(TokKind::Dedent) || check(TokKind::Eof)) break;
            if (check(TokKind::Keyword, "fn")) {
                sd.methods.push_back(parse_fn(sd.name));
            } else if (match_kw("pass")) {
                if (check(TokKind::Newline)) advance();
            } else {
                std::string fname = expect(TokKind::Ident, "", "Expected field name").text;
                expect(TokKind::Op, ":");
                skip_type_annot();
                sd.fields.push_back(fname);
                if (check(TokKind::Newline)) advance();
            }
        }
        if (check(TokKind::Dedent)) advance();
        return sd;
    }

    EnumDecl parse_enum() {
        EnumDecl ed;
        expect(TokKind::Keyword, "enum");
        ed.name = expect(TokKind::Ident, "", "Expected enum name").text;
        skip_generics();
        expect(TokKind::Op, ":");
        expect(TokKind::Newline);
        skip_newlines();
        expect(TokKind::Indent);
        while (!check(TokKind::Dedent) && !check(TokKind::Eof)) {
            skip_newlines();
            if (check(TokKind::Dedent) || check(TokKind::Eof)) break;
            if (match_kw("pass")) { if (check(TokKind::Newline)) advance(); continue; }
            std::string vname = expect(TokKind::Ident, "", "Expected enum variant").text;
            if (match_op("(")) {
                int d = 1;
                while (d > 0 && !check(TokKind::Eof)) {
                    if (match_op("(")) ++d;
                    else if (match_op(")")) --d;
                    else advance();
                }
            }
            ed.variants.push_back(vname);
            if (check(TokKind::Newline)) advance();
        }
        if (check(TokKind::Dedent)) advance();
        return ed;
    }

    void skip_trait() {
        expect(TokKind::Keyword, "trait");
        expect(TokKind::Ident);
        skip_generics();
        if (match_op(":")) {
            if (check(TokKind::Newline)) {
                advance();
                skip_newlines();
                if (check(TokKind::Indent)) {
                    advance();
                    int d = 1;
                    while (d > 0 && !check(TokKind::Eof)) {
                        if (check(TokKind::Indent)) ++d;
                        else if (check(TokKind::Dedent)) --d;
                        advance();
                    }
                }
            } else {
                while (!check(TokKind::Newline) && !check(TokKind::Eof)) advance();
            }
        }
    }

    std::vector<std::shared_ptr<FnDecl>> parse_impl() {
        std::vector<std::shared_ptr<FnDecl>> methods;
        expect(TokKind::Keyword, "impl");
        skip_generics();
        std::string first = expect(TokKind::Ident, "", "Expected type or trait name").text;
        skip_generics();
        std::string target = first;
        if (check(TokKind::Ident, "for")) {
            advance();
            target = expect(TokKind::Ident, "", "Expected target type name").text;
            skip_generics();
        }
        expect(TokKind::Op, ":");
        expect(TokKind::Newline);
        skip_newlines();
        expect(TokKind::Indent);
        while (!check(TokKind::Dedent) && !check(TokKind::Eof)) {
            skip_newlines();
            if (check(TokKind::Dedent) || check(TokKind::Eof)) break;
            if (match_kw("pass")) { if (check(TokKind::Newline)) advance(); continue; }
            methods.push_back(parse_fn(target));
        }
        if (check(TokKind::Dedent)) advance();
        return methods;
    }

    StmtPtr parse_simple_stmt() {
        int line = peek().line;
        if (match_kw("let") || match_kw("var")) {
            bool is_var = (toks[pos - 1].text == "var");
            auto s = std::make_shared<Stmt>();
            s->kind = is_var ? Stmt::Var : Stmt::Let;
            s->line = line;
            s->name = expect(TokKind::Ident, "", "Expected variable name").text;
            if (match_op(":")) skip_type_annot();
            expect(TokKind::Op, "=", "Expected '=' in variable declaration");
            s->value = parse_expr();
            return s;
        }
        if (match_kw("return")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Return;
            s->line = line;
            if (!check(TokKind::Newline) && !check(TokKind::Dedent) && !check(TokKind::Eof)) {
                s->value = parse_expr();
            }
            return s;
        }
        if (match_kw("break")) {
            auto s = std::make_shared<Stmt>(); s->kind = Stmt::Break; s->line = line; return s;
        }
        if (match_kw("continue")) {
            auto s = std::make_shared<Stmt>(); s->kind = Stmt::Continue; s->line = line; return s;
        }
        if (match_kw("pass")) {
            auto s = std::make_shared<Stmt>(); s->kind = Stmt::Pass; s->line = line; return s;
        }
        ExprPtr e = parse_expr();
        static const std::vector<std::string> assign_ops = {"=", "+=", "-=", "*=", "/=", "%="};
        for (const auto& aop : assign_ops) {
            if (match_op(aop)) {
                auto s = std::make_shared<Stmt>();
                s->kind = Stmt::Assign;
                s->line = line;
                s->op = aop;
                s->target = e;
                s->value = parse_expr();
                return s;
            }
        }
        auto s = std::make_shared<Stmt>();
        s->kind = Stmt::ExprStmt;
        s->line = line;
        s->value = e;
        return s;
    }

    StmtPtr parse_stmt() {
        skip_newlines();
        int line = peek().line;
        if (check(TokKind::Keyword, "if")) {
            advance();
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::If;
            s->line = line;
            ExprPtr cond = parse_expr();
            auto body = parse_block();
            s->branches.push_back({cond, body});
            skip_newlines();
            while (match_kw("elif")) {
                ExprPtr ec = parse_expr();
                auto eb = parse_block();
                s->branches.push_back({ec, eb});
                skip_newlines();
            }
            if (match_kw("else")) {
                s->else_body = parse_block();
            }
            return s;
        }
        if (match_kw("while")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::While;
            s->line = line;
            s->value = parse_expr();
            s->body = parse_block();
            return s;
        }
        if (match_kw("for")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::For;
            s->line = line;
            s->name = expect(TokKind::Ident, "", "Expected loop variable").text;
            expect(TokKind::Keyword, "in", "Expected 'in' in for loop");
            s->value = parse_expr();
            s->body = parse_block();
            return s;
        }
        if (match_kw("match")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::Match;
            s->line = line;
            s->value = parse_expr();
            expect(TokKind::Op, ":");
            expect(TokKind::Newline);
            skip_newlines();
            expect(TokKind::Indent);
            while (!check(TokKind::Dedent) && !check(TokKind::Eof)) {
                skip_newlines();
                if (check(TokKind::Dedent) || check(TokKind::Eof)) break;
                MatchArm arm;
                arm.line = peek().line;
                if (check(TokKind::Ident, "_")) {
                    advance();
                    arm.is_wildcard = true;
                    arm.pattern = "_";
                } else if (check(TokKind::Int) || check(TokKind::String) || check(TokKind::Keyword, "true") || check(TokKind::Keyword, "false")) {
                    arm.has_lit = true;
                    arm.lit_expr = parse_primary();
                } else {
                    arm.pattern = expect(TokKind::Ident, "", "Expected match pattern").text;
                    if (match_op("(")) {
                        if (!check(TokKind::Op, ")")) {
                            do {
                                arm.binds.push_back(expect(TokKind::Ident, "", "Expected binding name").text);
                            } while (match_op(","));
                        }
                        expect(TokKind::Op, ")");
                    }
                }
                arm.body = parse_block();
                s->arms.push_back(arm);
            }
            if (check(TokKind::Dedent)) advance();
            return s;
        }
        if (check(TokKind::Keyword, "fn")) {
            auto s = std::make_shared<Stmt>();
            s->kind = Stmt::FnDef;
            s->line = line;
            s->fn_decl = parse_fn();
            return s;
        }
        auto s = parse_simple_stmt();
        if (check(TokKind::Newline)) advance();
        return s;
    }

    ExprPtr parse_expr() { return parse_or(); }

    ExprPtr parse_or() {
        auto lhs = parse_and();
        while (match_kw("or")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = lhs->line; e->op = "or";
            e->lhs = lhs; e->rhs = parse_and();
            lhs = e;
        }
        return lhs;
    }
    ExprPtr parse_and() {
        auto lhs = parse_not();
        while (match_kw("and")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = lhs->line; e->op = "and";
            e->lhs = lhs; e->rhs = parse_not();
            lhs = e;
        }
        return lhs;
    }
    ExprPtr parse_not() {
        if (match_kw("not")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Unary; e->line = peek().line; e->op = "not";
            e->rhs = parse_not();
            return e;
        }
        return parse_cmp();
    }
    ExprPtr parse_cmp() {
        auto lhs = parse_range();
        while (true) {
            std::string op;
            if (check(TokKind::Op, "==")) op = "==";
            else if (check(TokKind::Op, "!=")) op = "!=";
            else if (check(TokKind::Op, "<")) op = "<";
            else if (check(TokKind::Op, "<=")) op = "<=";
            else if (check(TokKind::Op, ">")) op = ">";
            else if (check(TokKind::Op, ">=")) op = ">=";
            else if (check(TokKind::Keyword, "in")) op = "in";
            else break;
            advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = lhs->line; e->op = op;
            e->lhs = lhs; e->rhs = parse_range();
            lhs = e;
        }
        return lhs;
    }
    ExprPtr parse_range() {
        auto lhs = parse_add();
        if (match_op("..")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Range; e->line = lhs->line;
            e->lhs = lhs; e->rhs = parse_add();
            return e;
        }
        return lhs;
    }
    ExprPtr parse_add() {
        auto lhs = parse_mul();
        while (check(TokKind::Op, "+") || check(TokKind::Op, "-")) {
            std::string op = advance().text;
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = lhs->line; e->op = op;
            e->lhs = lhs; e->rhs = parse_mul();
            lhs = e;
        }
        return lhs;
    }
    ExprPtr parse_mul() {
        auto lhs = parse_pow();
        while (check(TokKind::Op, "*") || check(TokKind::Op, "/") || check(TokKind::Op, "%")) {
            std::string op = advance().text;
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = lhs->line; e->op = op;
            e->lhs = lhs; e->rhs = parse_pow();
            lhs = e;
        }
        return lhs;
    }
    ExprPtr parse_pow() {
        auto base = parse_unary();
        if (match_op("**")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Binary; e->line = base->line; e->op = "**";
            e->lhs = base; e->rhs = parse_pow();
            return e;
        }
        return base;
    }
    ExprPtr parse_unary() {
        if (match_op("-")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Unary; e->line = toks[pos - 1].line; e->op = "-";
            e->rhs = parse_unary();
            return e;
        }
        return parse_postfix();
    }
    ExprPtr parse_postfix() {
        auto expr = parse_primary();
        while (true) {
            // Optional generic type arguments on call like identity<i64>(42)
            if (check(TokKind::Op, "<") && expr->kind == Expr::Ident) {
                size_t saved = pos;
                bool ok = false;
                try {
                    advance(); // <
                    int d = 1;
                    while (d > 0 && !check(TokKind::Eof)) {
                        if (check(TokKind::Op, "<")) { ++d; advance(); }
                        else if (check(TokKind::Op, ">")) { --d; advance(); }
                        else if (check(TokKind::Ident) || check(TokKind::Op, ",") || check(TokKind::Keyword, "fn") ||
                                 check(TokKind::Op, "(") || check(TokKind::Op, ")") || check(TokKind::Op, "->")) {
                            advance();
                        } else {
                            break;
                        }
                    }
                    if (d == 0 && check(TokKind::Op, "(")) ok = true;
                } catch (...) { ok = false; }
                if (!ok) pos = saved;
            }
            if (match_op("(")) {
                auto call = std::make_shared<Expr>();
                call->kind = Expr::Call; call->line = expr->line; call->lhs = expr;
                if (!check(TokKind::Op, ")")) {
                    do {
                        if (check(TokKind::Op, ")")) break;
                        call->args.push_back(parse_expr());
                    } while (match_op(","));
                }
                expect(TokKind::Op, ")");
                expr = call;
            } else if (match_op("[")) {
                auto idx = std::make_shared<Expr>();
                idx->kind = Expr::Index; idx->line = expr->line; idx->lhs = expr;
                idx->rhs = parse_expr();
                expect(TokKind::Op, "]");
                expr = idx;
            } else if (match_op(".")) {
                auto fld = std::make_shared<Expr>();
                fld->kind = Expr::Field; fld->line = expr->line; fld->lhs = expr;
                fld->sval = expect(TokKind::Ident, "", "Expected field or method name").text;
                expr = fld;
            } else {
                break;
            }
        }
        return expr;
    }

    ExprPtr parse_fstring(const Token& t) {
        auto e = std::make_shared<Expr>();
        e->kind = Expr::FStrLit;
        e->line = t.line;
        const std::string& raw = t.value;
        std::string cur;
        size_t i = 0;
        while (i < raw.size()) {
            if (raw[i] == '\\' && i + 1 < raw.size() && (raw[i + 1] == '{' || raw[i + 1] == '}')) {
                cur.push_back(raw[i + 1]);
                i += 2;
                continue;
            }
            if (raw[i] == '{') {
                e->fstr_parts.push_back(cur);
                cur.clear();
                ++i;
                int d = 1;
                std::string inner;
                while (i < raw.size() && d > 0) {
                    if (raw[i] == '{') ++d;
                    else if (raw[i] == '}') --d;
                    if (d > 0) inner.push_back(raw[i]);
                    ++i;
                }
                auto sub_toks = lex(inner);
                Parser sub(std::move(sub_toks));
                e->fstr_exprs.push_back(sub.parse_expr());
            } else {
                cur.push_back(raw[i++]);
            }
        }
        e->fstr_parts.push_back(cur);
        return e;
    }

    ExprPtr parse_primary() {
        const Token& t = peek();
        if (t.kind == TokKind::Int) {
            advance();
            std::string clean;
            for (char c : t.text) if (c != '_') clean.push_back(c);
            auto e = std::make_shared<Expr>();
            e->kind = Expr::IntLit; e->line = t.line;
            try { e->ival = std::stoll(clean); }
            catch (...) { throw CompileErr("Integer literal out of i64 range", t.line, t.col); }
            return e;
        }
        if (t.kind == TokKind::Float) {
            advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::FloatLit; e->line = t.line; e->fval = std::stod(t.text);
            return e;
        }
        if (t.kind == TokKind::String) {
            advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::StrLit; e->line = t.line; e->sval = t.value;
            return e;
        }
        if (t.kind == TokKind::FString) {
            advance();
            return parse_fstring(t);
        }
        if (match_kw("true") || match_kw("false")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::BoolLit; e->line = t.line; e->bval = (t.text == "true");
            return e;
        }
        if (match_kw("fn")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Lambda; e->line = t.line;
            expect(TokKind::Op, "(");
            if (!check(TokKind::Op, ")")) {
                do {
                    std::string p = expect(TokKind::Ident).text;
                    if (match_op(":")) skip_type_annot();
                    e->params.push_back(p);
                } while (match_op(","));
            }
            expect(TokKind::Op, ")");
            if (match_op("->")) skip_type_annot();
            expect(TokKind::Op, "=>", "Expected '=>' in lambda");
            e->body = parse_expr();
            return e;
        }
        if (t.kind == TokKind::Ident) {
            advance();
            auto e = std::make_shared<Expr>();
            e->kind = Expr::Ident; e->line = t.line; e->sval = t.text;
            return e;
        }
        if (match_op("{")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::MapLit; e->line = t.line;
            if (!check(TokKind::Op, "}")) {
                do {
                    if (check(TokKind::Op, "}")) break;
                    auto k = parse_expr();
                    expect(TokKind::Op, ":", "Expected ':' in map literal");
                    auto v = parse_expr();
                    e->map_entries.push_back({k, v});
                } while (match_op(","));
            }
            expect(TokKind::Op, "}");
            return e;
        }
        if (match_op("[")) {
            auto e = std::make_shared<Expr>();
            e->kind = Expr::ListLit; e->line = t.line;
            if (!check(TokKind::Op, "]")) {
                do {
                    if (check(TokKind::Op, "]")) break;
                    e->list.push_back(parse_expr());
                } while (match_op(","));
            }
            expect(TokKind::Op, "]");
            return e;
        }
        if (match_op("(")) {
            auto e = parse_expr();
            expect(TokKind::Op, ")");
            return e;
        }
        throw CompileErr("Unexpected token '" + t.text + "'", t.line, t.col);
    }

public:
    explicit Parser(std::vector<Token> tokens) : toks(std::move(tokens)) {}

    Program parse_program() {
        Program prog;
        while (!check(TokKind::Eof)) {
            skip_newlines();
            if (check(TokKind::Eof)) break;
            if (check(TokKind::Keyword, "struct")) {
                auto sd = parse_struct();
                for (auto& m : sd.methods) prog.methods.push_back(m);
                prog.structs.push_back(std::move(sd));
            } else if (check(TokKind::Keyword, "enum")) {
                prog.enums.push_back(parse_enum());
            } else if (check(TokKind::Keyword, "trait")) {
                skip_trait();
            } else if (check(TokKind::Keyword, "impl")) {
                auto ms = parse_impl();
                for (auto& m : ms) prog.methods.push_back(m);
            } else if (check(TokKind::Keyword, "fn")) {
                prog.functions.push_back(parse_fn());
            } else if (match_kw("import")) {
                if (check(TokKind::String)) {
                    prog.imports.push_back(advance().value);
                } else if (check(TokKind::Ident)) {
                    std::string mod = advance().text;
                    if (mod.size() < 3 || mod.substr(mod.size() - 3) != ".ae") mod += ".ae";
                    prog.imports.push_back(mod);
                }
                while (!check(TokKind::Newline) && !check(TokKind::Eof)) advance();
            } else {
                prog.top_stmts.push_back(parse_stmt());
            }
        }
        return prog;
    }
};

// ===================== Bytecode =====================

enum class Op {
    CONST, LOAD, STORE, CLOAD, CSTORE, GLOAD, GSTORE,
    POP, DUP,
    ADD, SUB, MUL, DIV, MOD, POW, NEG, NOT,
    EQ, NE, LT, LE, GT, GE, IN, CONCAT,
    JMP, JF, JF_KEEP, JT_KEEP,
    CALL, CALLM, RET, HALT,
    LIST, MAP, STRUCT, VARIANT, CLOSURE, RANGE,
    GETF, SETF, INDEX, SETINDEX,
    IS_VARIANT, UNPACK,
    ITER_INIT, ITER_NEXT
};

static const char* op_name(Op op) {
    switch (op) {
        case Op::CONST: return "CONST"; case Op::LOAD: return "LOAD"; case Op::STORE: return "STORE";
        case Op::CLOAD: return "CLOAD"; case Op::CSTORE: return "CSTORE";
        case Op::GLOAD: return "GLOAD"; case Op::GSTORE: return "GSTORE";
        case Op::POP: return "POP"; case Op::DUP: return "DUP";
        case Op::ADD: return "ADD"; case Op::SUB: return "SUB"; case Op::MUL: return "MUL";
        case Op::DIV: return "DIV"; case Op::MOD: return "MOD"; case Op::POW: return "POW";
        case Op::NEG: return "NEG"; case Op::NOT: return "NOT";
        case Op::EQ: return "EQ"; case Op::NE: return "NE"; case Op::LT: return "LT";
        case Op::LE: return "LE"; case Op::GT: return "GT"; case Op::GE: return "GE";
        case Op::IN: return "IN"; case Op::CONCAT: return "CONCAT";
        case Op::JMP: return "JMP"; case Op::JF: return "JF";
        case Op::JF_KEEP: return "JF_KEEP"; case Op::JT_KEEP: return "JT_KEEP";
        case Op::CALL: return "CALL"; case Op::CALLM: return "CALLM";
        case Op::RET: return "RET"; case Op::HALT: return "HALT";
        case Op::LIST: return "LIST"; case Op::MAP: return "MAP"; case Op::STRUCT: return "STRUCT";
        case Op::VARIANT: return "VARIANT"; case Op::CLOSURE: return "CLOSURE";
        case Op::RANGE: return "RANGE";
        case Op::GETF: return "GETF"; case Op::SETF: return "SETF";
        case Op::INDEX: return "INDEX"; case Op::SETINDEX: return "SETINDEX";
        case Op::IS_VARIANT: return "IS_VARIANT"; case Op::UNPACK: return "UNPACK";
        case Op::ITER_INIT: return "ITER_INIT"; case Op::ITER_NEXT: return "ITER_NEXT";
    }
    return "?";
}

struct Instr {
    Op op;
    int a = 0;
    int b = 0;
    std::string s;
    Value val;
    int line = 0;
};

struct FnCode {
    std::string name;
    int arity = 0;
    int num_locals = 0;
    std::vector<Instr> code;
    std::vector<std::string> local_names;
    // Capture plan: each entry is (is_from_parent_capture, index_in_parent)
    std::vector<std::pair<bool, int>> capture_plan;
};

struct Bytecode {
    std::vector<FnCode> functions;
    std::unordered_map<std::string, int> globals_map;
    std::vector<std::string> global_names;
    std::unordered_map<std::string, std::vector<std::string>> structs;
    std::unordered_map<std::string, int> methods; // "Type.method" -> fn_idx
    std::unordered_map<std::string, std::string> variants; // Variant -> Enum
    int entry = 0;
    int main_fn = -1;
};

// ===================== Compiler =====================

struct LoopCtx {
    std::vector<int> breaks;
    std::vector<int> continues;
};

struct ScopeVar {
    int slot;
    bool is_mut;
};

struct CompUnit {
    FnCode fn;
    CompUnit* parent = nullptr;
    std::vector<std::unordered_map<std::string, ScopeVar>> scopes;
    std::unordered_map<std::string, int> captures; // name -> capture index
    std::vector<LoopCtx> loops;
    bool is_init = false;

    CompUnit(const std::string& name, int arity, CompUnit* p, bool init = false)
        : parent(p), is_init(init) {
        fn.name = name;
        fn.arity = arity;
        scopes.emplace_back();
    }

    int add_local(const std::string& name, bool is_mut) {
        int slot = fn.num_locals++;
        fn.local_names.push_back(name);
        scopes.back()[name] = {slot, is_mut};
        return slot;
    }

    int emit(Op op, int line, int a = 0, int b = 0, const std::string& s = "", Value v = {}) {
        int idx = static_cast<int>(fn.code.size());
        fn.code.push_back({op, a, b, s, std::move(v), line});
        return idx;
    }

    void patch(int idx, int target) {
        fn.code[idx].a = target;
    }

    std::pair<bool, ScopeVar> find_local(const std::string& name) const {
        for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
            auto it = scopes[i].find(name);
            if (it != scopes[i].end()) return {true, it->second};
        }
        return {false, {0, false}};
    }

    int resolve_capture(const std::string& name) {
        auto it = captures.find(name);
        if (it != captures.end()) return it->second;
        if (!parent || parent->is_init) return -1;
        auto [found, sv] = parent->find_local(name);
        if (found) {
            int cidx = static_cast<int>(fn.capture_plan.size());
            fn.capture_plan.push_back({false, sv.slot});
            captures[name] = cidx;
            return cidx;
        }
        int pc = parent->resolve_capture(name);
        if (pc >= 0) {
            int cidx = static_cast<int>(fn.capture_plan.size());
            fn.capture_plan.push_back({true, pc});
            captures[name] = cidx;
            return cidx;
        }
        return -1;
    }
};

class Compiler {
    Bytecode bc;
    std::unordered_map<std::string, bool> global_mut;

    int ensure_global(const std::string& name, bool is_mut = false) {
        auto it = bc.globals_map.find(name);
        if (it != bc.globals_map.end()) return it->second;
        int idx = static_cast<int>(bc.global_names.size());
        bc.globals_map[name] = idx;
        bc.global_names.push_back(name);
        global_mut[name] = is_mut;
        return idx;
    }

    int add_fn(FnCode f) {
        int idx = static_cast<int>(bc.functions.size());
        bc.functions.push_back(std::move(f));
        return idx;
    }

    void emit_load_var(CompUnit& u, const std::string& name, int line) {
        auto [found, sv] = u.find_local(name);
        if (found) { u.emit(Op::LOAD, line, sv.slot); return; }
        int cidx = u.resolve_capture(name);
        if (cidx >= 0) { u.emit(Op::CLOAD, line, cidx); return; }
        auto git = bc.globals_map.find(name);
        if (git != bc.globals_map.end()) { u.emit(Op::GLOAD, line, git->second); return; }
        auto vit = bc.variants.find(name);
        if (vit != bc.variants.end()) {
            u.emit(Op::VARIANT, line, 0, 0, vit->second + "::" + name);
            return;
        }
        throw CompileErr("Undefined identifier '" + name + "'", line);
    }

    void emit_store_var(CompUnit& u, const std::string& name, int line) {
        auto [found, sv] = u.find_local(name);
        if (found) {
            if (!sv.is_mut) throw CompileErr("Cannot assign to immutable variable '" + name + "' (use 'var')", line);
            u.emit(Op::STORE, line, sv.slot);
            return;
        }
        int cidx = u.resolve_capture(name);
        if (cidx >= 0) { u.emit(Op::CSTORE, line, cidx); return; }
        auto git = bc.globals_map.find(name);
        if (git != bc.globals_map.end()) {
            if (!global_mut[name]) throw CompileErr("Cannot assign to immutable variable '" + name + "' (use 'var')", line);
            u.emit(Op::GSTORE, line, git->second);
            return;
        }
        throw CompileErr("Undefined variable '" + name + "'", line);
    }

    static Op binary_op(const std::string& op) {
        if (op == "+") return Op::ADD;
        if (op == "-") return Op::SUB;
        if (op == "*") return Op::MUL;
        if (op == "/") return Op::DIV;
        if (op == "%") return Op::MOD;
        if (op == "**") return Op::POW;
        if (op == "==") return Op::EQ;
        if (op == "!=") return Op::NE;
        if (op == "<") return Op::LT;
        if (op == "<=") return Op::LE;
        if (op == ">") return Op::GT;
        if (op == ">=") return Op::GE;
        if (op == "in") return Op::IN;
        throw CompileErr("Unknown operator: " + op);
    }

    void compile_expr(CompUnit& u, const ExprPtr& e) {
        switch (e->kind) {
            case Expr::IntLit: u.emit(Op::CONST, e->line, 0, 0, "", Value(e->ival)); break;
            case Expr::FloatLit: u.emit(Op::CONST, e->line, 0, 0, "", Value(e->fval)); break;
            case Expr::BoolLit: u.emit(Op::CONST, e->line, 0, 0, "", Value(e->bval)); break;
            case Expr::StrLit: u.emit(Op::CONST, e->line, 0, 0, "", Value(e->sval)); break;
            case Expr::FStrLit: {
                int count = 0;
                for (size_t i = 0; i < e->fstr_parts.size(); ++i) {
                    u.emit(Op::CONST, e->line, 0, 0, "", Value(e->fstr_parts[i]));
                    ++count;
                    if (i < e->fstr_exprs.size()) {
                        compile_expr(u, e->fstr_exprs[i]);
                        ++count;
                    }
                }
                u.emit(Op::CONCAT, e->line, count);
                break;
            }
            case Expr::Ident: emit_load_var(u, e->sval, e->line); break;
            case Expr::ListLit:
                for (auto& item : e->list) compile_expr(u, item);
                u.emit(Op::LIST, e->line, static_cast<int>(e->list.size()));
                break;
            case Expr::MapLit:
                for (auto& [k, v] : e->map_entries) {
                    compile_expr(u, k);
                    compile_expr(u, v);
                }
                u.emit(Op::MAP, e->line, static_cast<int>(e->map_entries.size()));
                break;
            case Expr::Unary:
                compile_expr(u, e->rhs);
                u.emit(e->op == "-" ? Op::NEG : Op::NOT, e->line);
                break;
            case Expr::Binary:
                if (e->op == "and") {
                    compile_expr(u, e->lhs);
                    int j = u.emit(Op::JF_KEEP, e->line);
                    u.emit(Op::POP, e->line);
                    compile_expr(u, e->rhs);
                    u.patch(j, static_cast<int>(u.fn.code.size()));
                } else if (e->op == "or") {
                    compile_expr(u, e->lhs);
                    int j = u.emit(Op::JT_KEEP, e->line);
                    u.emit(Op::POP, e->line);
                    compile_expr(u, e->rhs);
                    u.patch(j, static_cast<int>(u.fn.code.size()));
                } else {
                    compile_expr(u, e->lhs);
                    compile_expr(u, e->rhs);
                    u.emit(binary_op(e->op), e->line);
                }
                break;
            case Expr::Range:
                compile_expr(u, e->lhs);
                compile_expr(u, e->rhs);
                u.emit(Op::RANGE, e->line);
                break;
            case Expr::Index:
                compile_expr(u, e->lhs);
                compile_expr(u, e->rhs);
                u.emit(Op::INDEX, e->line);
                break;
            case Expr::Field:
                compile_expr(u, e->lhs);
                u.emit(Op::GETF, e->line, 0, 0, e->sval);
                break;
            case Expr::Call:
                if (e->lhs->kind == Expr::Ident && bc.structs.count(e->lhs->sval)) {
                    for (auto& arg : e->args) compile_expr(u, arg);
                    u.emit(Op::STRUCT, e->line, static_cast<int>(e->args.size()), 0, e->lhs->sval);
                } else if (e->lhs->kind == Expr::Ident && bc.variants.count(e->lhs->sval)) {
                    for (auto& arg : e->args) compile_expr(u, arg);
                    std::string ename = bc.variants[e->lhs->sval];
                    u.emit(Op::VARIANT, e->line, static_cast<int>(e->args.size()), 0, ename + "::" + e->lhs->sval);
                } else if (e->lhs->kind == Expr::Field) {
                    compile_expr(u, e->lhs->lhs);
                    for (auto& arg : e->args) compile_expr(u, arg);
                    u.emit(Op::CALLM, e->line, static_cast<int>(e->args.size()), 0, e->lhs->sval);
                } else {
                    compile_expr(u, e->lhs);
                    for (auto& arg : e->args) compile_expr(u, arg);
                    u.emit(Op::CALL, e->line, static_cast<int>(e->args.size()));
                }
                break;
            case Expr::Lambda: {
                CompUnit lam("<lambda>", static_cast<int>(e->params.size()), &u);
                for (auto& p : e->params) lam.add_local(p, false);
                compile_expr(lam, e->body);
                lam.emit(Op::RET, e->line);
                int fidx = add_fn(std::move(lam.fn));
                u.emit(Op::CLOSURE, e->line, fidx);
                break;
            }
        }
    }

    void compile_stmt(CompUnit& u, const StmtPtr& s) {
        switch (s->kind) {
            case Stmt::Pass: break;
            case Stmt::Let:
            case Stmt::Var: {
                bool is_mut = (s->kind == Stmt::Var);
                compile_expr(u, s->value);
                if (u.is_init && u.scopes.size() == 1) {
                    int gidx = ensure_global(s->name, is_mut);
                    u.emit(Op::GSTORE, s->line, gidx);
                } else {
                    int slot = u.add_local(s->name, is_mut);
                    u.emit(Op::STORE, s->line, slot);
                }
                break;
            }
            case Stmt::Assign: {
                if (s->target->kind == Expr::Ident) {
                    if (s->op == "=") {
                        compile_expr(u, s->value);
                    } else {
                        emit_load_var(u, s->target->sval, s->line);
                        compile_expr(u, s->value);
                        u.emit(binary_op(s->op.substr(0, 1)), s->line);
                    }
                    emit_store_var(u, s->target->sval, s->line);
                } else if (s->target->kind == Expr::Index) {
                    compile_expr(u, s->target->lhs);
                    compile_expr(u, s->target->rhs);
                    if (s->op == "=") {
                        compile_expr(u, s->value);
                    } else {
                        compile_expr(u, s->target->lhs);
                        compile_expr(u, s->target->rhs);
                        u.emit(Op::INDEX, s->line);
                        compile_expr(u, s->value);
                        u.emit(binary_op(s->op.substr(0, 1)), s->line);
                    }
                    u.emit(Op::SETINDEX, s->line);
                } else if (s->target->kind == Expr::Field) {
                    compile_expr(u, s->target->lhs);
                    if (s->op == "=") {
                        compile_expr(u, s->value);
                    } else {
                        compile_expr(u, s->target->lhs);
                        u.emit(Op::GETF, s->line, 0, 0, s->target->sval);
                        compile_expr(u, s->value);
                        u.emit(binary_op(s->op.substr(0, 1)), s->line);
                    }
                    u.emit(Op::SETF, s->line, 0, 0, s->target->sval);
                } else {
                    throw CompileErr("Invalid assignment target", s->line);
                }
                break;
            }
            case Stmt::ExprStmt:
                compile_expr(u, s->value);
                u.emit(Op::POP, s->line);
                break;
            case Stmt::Return:
                if (s->value) compile_expr(u, s->value);
                else u.emit(Op::CONST, s->line, 0, 0, "", Value());
                u.emit(Op::RET, s->line);
                break;
            case Stmt::Break:
                if (u.loops.empty()) throw CompileErr("'break' outside loop", s->line);
                u.loops.back().breaks.push_back(u.emit(Op::JMP, s->line));
                break;
            case Stmt::Continue:
                if (u.loops.empty()) throw CompileErr("'continue' outside loop", s->line);
                u.loops.back().continues.push_back(u.emit(Op::JMP, s->line));
                break;
            case Stmt::If: {
                std::vector<int> end_jumps;
                for (auto& [cond, body] : s->branches) {
                    compile_expr(u, cond);
                    int jf = u.emit(Op::JF, cond->line);
                    u.scopes.emplace_back();
                    for (auto& st : body) compile_stmt(u, st);
                    u.scopes.pop_back();
                    end_jumps.push_back(u.emit(Op::JMP, s->line));
                    u.patch(jf, static_cast<int>(u.fn.code.size()));
                }
                if (!s->else_body.empty()) {
                    u.scopes.emplace_back();
                    for (auto& st : s->else_body) compile_stmt(u, st);
                    u.scopes.pop_back();
                }
                int end = static_cast<int>(u.fn.code.size());
                for (int j : end_jumps) u.patch(j, end);
                break;
            }
            case Stmt::While: {
                int start = static_cast<int>(u.fn.code.size());
                u.loops.push_back({});
                compile_expr(u, s->value);
                int jf = u.emit(Op::JF, s->line);
                u.scopes.emplace_back();
                for (auto& st : s->body) compile_stmt(u, st);
                u.scopes.pop_back();
                u.emit(Op::JMP, s->line, start);
                int end = static_cast<int>(u.fn.code.size());
                u.patch(jf, end);
                for (int j : u.loops.back().breaks) u.patch(j, end);
                for (int j : u.loops.back().continues) u.patch(j, start);
                u.loops.pop_back();
                break;
            }
            case Stmt::For: {
                u.scopes.emplace_back();
                compile_expr(u, s->value);
                int iter_slot = u.add_local("<iter>", true);
                u.emit(Op::ITER_INIT, s->line);
                u.emit(Op::STORE, s->line, iter_slot);
                int var_slot = u.add_local(s->name, true);
                int start = static_cast<int>(u.fn.code.size());
                u.loops.push_back({});
                u.emit(Op::ITER_NEXT, s->line, iter_slot, var_slot);
                int jf = u.emit(Op::JF, s->line);
                for (auto& st : s->body) compile_stmt(u, st);
                u.emit(Op::JMP, s->line, start);
                int end = static_cast<int>(u.fn.code.size());
                u.patch(jf, end);
                for (int j : u.loops.back().breaks) u.patch(j, end);
                for (int j : u.loops.back().continues) u.patch(j, start);
                u.loops.pop_back();
                u.scopes.pop_back();
                break;
            }
            case Stmt::Match: {
                u.scopes.emplace_back();
                compile_expr(u, s->value);
                int subj = u.add_local("<match>", false);
                u.emit(Op::STORE, s->line, subj);
                std::vector<int> end_jumps;
                for (auto& arm : s->arms) {
                    int jf = -1;
                    if (arm.is_wildcard) {
                        // always matches
                    } else if (arm.has_lit) {
                        u.emit(Op::LOAD, arm.line, subj);
                        compile_expr(u, arm.lit_expr);
                        u.emit(Op::EQ, arm.line);
                        jf = u.emit(Op::JF, arm.line);
                    } else {
                        u.emit(Op::LOAD, arm.line, subj);
                        u.emit(Op::IS_VARIANT, arm.line, 0, 0, arm.pattern);
                        jf = u.emit(Op::JF, arm.line);
                    }
                    u.scopes.emplace_back();
                    if (!arm.binds.empty()) {
                        u.emit(Op::LOAD, arm.line, subj);
                        u.emit(Op::UNPACK, arm.line, static_cast<int>(arm.binds.size()));
                        for (int i = static_cast<int>(arm.binds.size()) - 1; i >= 0; --i) {
                            int bs = u.add_local(arm.binds[i], false);
                            u.emit(Op::STORE, arm.line, bs);
                        }
                    }
                    for (auto& st : arm.body) compile_stmt(u, st);
                    u.scopes.pop_back();
                    end_jumps.push_back(u.emit(Op::JMP, arm.line));
                    if (jf >= 0) u.patch(jf, static_cast<int>(u.fn.code.size()));
                }
                int end = static_cast<int>(u.fn.code.size());
                for (int j : end_jumps) u.patch(j, end);
                u.scopes.pop_back();
                break;
            }
            case Stmt::FnDef: {
                CompUnit fu(s->fn_decl->name, static_cast<int>(s->fn_decl->params.size()), &u);
                for (auto& p : s->fn_decl->params) fu.add_local(p, false);
                for (auto& st : s->fn_decl->body) compile_stmt(fu, st);
                fu.emit(Op::CONST, s->line, 0, 0, "", Value());
                fu.emit(Op::RET, s->line);
                int fidx = add_fn(std::move(fu.fn));
                int slot = u.add_local(s->fn_decl->name, false);
                u.emit(Op::CLOSURE, s->line, fidx);
                u.emit(Op::STORE, s->line, slot);
                break;
            }
        }
    }

    int compile_fn_body(const std::shared_ptr<FnDecl>& f) {
        CompUnit u(f->owner_type.empty() ? f->name : (f->owner_type + "." + f->name),
                   static_cast<int>(f->params.size()), nullptr);
        for (auto& p : f->params) u.add_local(p, false);
        for (auto& st : f->body) compile_stmt(u, st);
        u.emit(Op::CONST, f->line, 0, 0, "", Value());
        u.emit(Op::RET, f->line);
        return add_fn(std::move(u.fn));
    }

public:
    Bytecode compile(const Program& prog, const std::vector<std::string>& builtin_names) {
        // Reserve globals for builtins
        for (const auto& b : builtin_names) ensure_global(b, false);
        // Register structs and enums
        for (const auto& sd : prog.structs) bc.structs[sd.name] = sd.fields;
        for (const auto& ed : prog.enums) {
            for (const auto& v : ed.variants) bc.variants[v] = ed.name;
        }
        // Reserve globals for top-level let/var declarations so functions can see them
        for (const auto& st : prog.top_stmts) {
            if (st->kind == Stmt::Let || st->kind == Stmt::Var) {
                ensure_global(st->name, st->kind == Stmt::Var);
            }
        }
        // Reserve globals for top-level functions
        for (const auto& f : prog.functions) ensure_global(f->name, false);
        // Compile top-level init
        CompUnit init("<init>", 0, nullptr, true);
        for (const auto& f : prog.functions) {
            int fidx = compile_fn_body(f);
            int gidx = bc.globals_map[f->name];
            init.emit(Op::CLOSURE, f->line, fidx);
            init.emit(Op::GSTORE, f->line, gidx);
            if (f->name == "main") bc.main_fn = fidx;
        }
        for (const auto& m : prog.methods) {
            int fidx = compile_fn_body(m);
            bc.methods[m->owner_type + "." + m->name] = fidx;
        }
        for (const auto& st : prog.top_stmts) {
            compile_stmt(init, st);
        }
        if (bc.main_fn >= 0) {
            init.emit(Op::GLOAD, 0, bc.globals_map["main"]);
            init.emit(Op::CALL, 0, 0);
            init.emit(Op::POP, 0);
        }
        init.emit(Op::HALT, 0);
        bc.entry = add_fn(std::move(init.fn));
        return bc;
    }
};


// ===================== Canvas & Step Safety =====================
struct DrawCmd {
    std::string op;
    double a = 0, b = 0, c = 0, d = 0;
    std::string s;
    std::string color;
};
static thread_local std::vector<DrawCmd> g_draw_cmds;
static thread_local uint64_t g_max_steps = 0; // 0 = unlimited (CLI)
static thread_local std::string g_base_dir = ".";
static thread_local std::function<std::string(const std::string&)> g_input_cb = nullptr;


// ===================== JSON Helpers =====================
static std::string to_json_escape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

static std::string value_to_json(const Value& v) {
    if (v.is_nil()) return "null";
    if (v.is_bool()) return std::get<bool>(v.data) ? "true" : "false";
    if (v.is_int()) return std::to_string(std::get<int64_t>(v.data));
    if (v.is_float()) return format_value(v, false);
    if (v.is_str()) return "\"" + to_json_escape(std::get<std::string>(v.data)) + "\"";
    if (v.is_list()) {
        const auto& items = std::get<ListPtr>(v.data)->items;
        std::string out = "[";
        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) out += ",";
            out += value_to_json(items[i]);
        }
        return out + "]";
    }
    if (v.is_map()) {
        const auto& entries = std::get<MapPtr>(v.data)->entries;
        std::string out = "{";
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i > 0) out += ",";
            out += "\"" + to_json_escape(entries[i].first) + "\":" + value_to_json(entries[i].second);
        }
        return out + "}";
    }
    return "\"" + to_json_escape(format_value(v, false)) + "\"";
}

class JsonParser {
    const std::string& s;
    size_t i = 0;
    int line;
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    std::string parse_str() {
        if (i >= s.size() || s[i] != '"') throw RuntimeErr("JSON: expected string", line);
        ++i;
        std::string out;
        while (i < s.size() && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char e = s[++i];
                if (e == 'n') out.push_back('\n');
                else if (e == 't') out.push_back('\t');
                else if (e == 'r') out.push_back('\r');
                else out.push_back(e);
            } else out.push_back(s[i]);
            ++i;
        }
        if (i >= s.size() || s[i] != '"') throw RuntimeErr("JSON: unterminated string", line);
        ++i;
        return out;
    }
    Value parse_val() {
        ws();
        if (i >= s.size()) throw RuntimeErr("JSON: unexpected end", line);
        char c = s[i];
        if (c == '"') return Value(parse_str());
        if (c == '{') {
            ++i; auto mp = std::make_shared<MapObj>(); ws();
            if (i < s.size() && s[i] == '}') { ++i; return Value(mp); }
            while (true) {
                ws(); std::string k = parse_str();
                ws(); if (i >= s.size() || s[i] != ':') throw RuntimeErr("JSON: expected ':'", line);
                ++i; mp->set(k, parse_val());
                ws(); if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; break; }
                throw RuntimeErr("JSON: expected ',' or '}'", line);
            }
            return Value(mp);
        }
        if (c == '[') {
            ++i; auto lp = std::make_shared<ListObj>(); ws();
            if (i < s.size() && s[i] == ']') { ++i; return Value(lp); }
            while (true) {
                lp->items.push_back(parse_val());
                ws(); if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; break; }
                throw RuntimeErr("JSON: expected ',' or ']'", line);
            }
            return Value(lp);
        }
        if (s.compare(i, 4, "true") == 0) { i += 4; return Value(true); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return Value(false); }
        if (s.compare(i, 4, "null") == 0) { i += 4; return Value(); }
        size_t start = i;
        bool is_float = false;
        if (s[i] == '-') ++i;
        while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
        if (i < s.size() && (s[i] == '.' || s[i] == 'e' || s[i] == 'E')) {
            is_float = true; ++i;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '+' || s[i] == '-' || s[i] == '.')) ++i;
        }
        std::string num = s.substr(start, i - start);
        if (num.empty()) throw RuntimeErr("JSON: invalid token", line);
        if (is_float) return Value(std::stod(num));
        return Value(static_cast<int64_t>(std::stoll(num)));
    }
public:
    JsonParser(const std::string& src, int ln) : s(src), line(ln) {}
    Value parse() { Value v = parse_val(); ws(); return v; }
};

// ===================== VM =====================

struct IterState {
    enum Kind { Range, List, Str } kind;
    int64_t cur = 0, end = 0, step = 1;
    ListPtr list;
    std::string str;
    size_t idx = 0;
};

struct Frame {
    int fn_idx;
    size_t pc = 0;
    std::vector<CellPtr> locals;
    std::vector<CellPtr> captures;
    std::unordered_map<int, IterState> iters;
};

class VM {
    const Bytecode& bc;
    std::vector<Value> stack;
    std::vector<Frame> frames;
    std::vector<Value> globals;
    std::mt19937_64 rng{std::random_device{}()};
    static constexpr size_t MAX_DEPTH = 4000;

    Value pop() {
        if (stack.empty()) throw RuntimeErr("VM stack underflow");
        Value v = std::move(stack.back());
        stack.pop_back();
        return v;
    }

    static double as_double(const Value& v, int line) {
        if (v.is_float()) return std::get<double>(v.data);
        if (v.is_int()) return static_cast<double>(std::get<int64_t>(v.data));
        throw RuntimeErr("Expected number, got " + type_name_of(v), line);
    }

    void setup_builtins() {
        auto reg = [&](const std::string& name, std::function<Value(const std::vector<Value>&, int)> fn) {
            auto it = bc.globals_map.find(name);
            if (it != bc.globals_map.end()) {
                globals[it->second] = Value(std::make_shared<BuiltinObj>(BuiltinObj{name, std::move(fn)}));
            }
        };
        reg("print", [](const std::vector<Value>& a, int) -> Value {
            for (size_t i = 0; i < a.size(); ++i) {
                if (i > 0) std::cout << ' ';
                std::cout << format_value(a[i], false);
            }
            std::cout << '\n' << std::flush;
            return {};
        });
        reg("write", [](const std::vector<Value>& a, int) -> Value {
            for (size_t i = 0; i < a.size(); ++i) {
                if (i > 0) std::cout << ' ';
                std::cout << format_value(a[i], false);
            }
            std::cout << std::flush;
            return {};
        });
        reg("input", [](const std::vector<Value>& a, int) -> Value {
            std::string prompt = a.empty() ? "" : format_value(a[0], false);
            if (g_input_cb) return Value(g_input_cb(prompt));
            if (!prompt.empty()) std::cout << prompt << std::flush;
            std::string line;
            std::getline(std::cin, line);
            return Value(line);
        });
        reg("len", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("len() expects 1 argument", line);
            if (a[0].is_list()) return Value(static_cast<int64_t>(std::get<ListPtr>(a[0].data)->items.size()));
            if (a[0].is_map()) return Value(static_cast<int64_t>(std::get<MapPtr>(a[0].data)->entries.size()));
            if (a[0].is_str()) return Value(static_cast<int64_t>(std::get<std::string>(a[0].data).size()));
            throw RuntimeErr("len() unsupported for " + type_name_of(a[0]), line);
        });
        reg("push", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_list()) throw RuntimeErr("push(list, value)", line);
            std::get<ListPtr>(a[0].data)->items.push_back(a[1]);
            return {};
        });
        reg("pop", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_list()) throw RuntimeErr("pop(list)", line);
            auto& items = std::get<ListPtr>(a[0].data)->items;
            if (items.empty()) throw RuntimeErr("pop() from empty list", line);
            Value v = items.back();
            items.pop_back();
            return v;
        });
        reg("insert", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 3 || !a[0].is_list() || !a[1].is_int()) throw RuntimeErr("insert(list, idx, val)", line);
            auto& items = std::get<ListPtr>(a[0].data)->items;
            int64_t idx = std::get<int64_t>(a[1].data);
            if (idx < 0) idx = 0;
            if (static_cast<size_t>(idx) > items.size()) idx = static_cast<int64_t>(items.size());
            items.insert(items.begin() + idx, a[2]);
            return {};
        });
        reg("sum", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_list()) throw RuntimeErr("sum(list)", line);
            const auto& items = std::get<ListPtr>(a[0].data)->items;
            if (items.empty()) return Value(int64_t(0));
            bool is_f = items[0].is_float();
            if (is_f) {
                double s = 0;
                for (const auto& x : items) s += as_double(x, line);
                return Value(s);
            }
            int64_t s = 0;
            for (const auto& x : items) {
                if (!x.is_int()) throw RuntimeErr("sum() type mismatch", line);
                s += std::get<int64_t>(x.data);
            }
            return Value(s);
        });
        reg("type_of", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("type_of() expects 1 argument", line);
            return Value(type_name_of(a[0]));
        });
        reg("int", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("int() expects 1 argument", line);
            if (a[0].is_int()) return a[0];
            if (a[0].is_float()) return Value(static_cast<int64_t>(std::get<double>(a[0].data)));
            if (a[0].is_bool()) return Value(int64_t(std::get<bool>(a[0].data) ? 1 : 0));
            if (a[0].is_str()) {
                try { return Value(static_cast<int64_t>(std::stoll(std::get<std::string>(a[0].data)))); }
                catch (...) { throw RuntimeErr("Cannot convert string to i64", line); }
            }
            throw RuntimeErr("int() unsupported for " + type_name_of(a[0]), line);
        });
        reg("float", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("float() expects 1 argument", line);
            if (a[0].is_float()) return a[0];
            if (a[0].is_int()) return Value(static_cast<double>(std::get<int64_t>(a[0].data)));
            if (a[0].is_str()) {
                try { return Value(std::stod(std::get<std::string>(a[0].data))); }
                catch (...) { throw RuntimeErr("Cannot convert string to f64", line); }
            }
            throw RuntimeErr("float() unsupported for " + type_name_of(a[0]), line);
        });
        reg("str", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("str() expects 1 argument", line);
            return Value(format_value(a[0], false));
        });
        reg("abs", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("abs() expects 1 argument", line);
            if (a[0].is_int()) return Value(static_cast<int64_t>(std::llabs(std::get<int64_t>(a[0].data))));
            return Value(std::fabs(as_double(a[0], line)));
        });
        reg("min", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() == 2) {
                if (a[0].is_int() && a[1].is_int()) return Value(std::min(std::get<int64_t>(a[0].data), std::get<int64_t>(a[1].data)));
                return Value(std::min(as_double(a[0], line), as_double(a[1], line)));
            }
            throw RuntimeErr("min(a, b)", line);
        });
        reg("max", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() == 2) {
                if (a[0].is_int() && a[1].is_int()) return Value(std::max(std::get<int64_t>(a[0].data), std::get<int64_t>(a[1].data)));
                return Value(std::max(as_double(a[0], line), as_double(a[1], line)));
            }
            throw RuntimeErr("max(a, b)", line);
        });
        reg("sin", [](const std::vector<Value>& a, int line) -> Value { return Value(std::sin(as_double(a.at(0), line))); });
        reg("cos", [](const std::vector<Value>& a, int line) -> Value { return Value(std::cos(as_double(a.at(0), line))); });
        reg("tan", [](const std::vector<Value>& a, int line) -> Value { return Value(std::tan(as_double(a.at(0), line))); });
        reg("pow", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2) throw RuntimeErr("pow(base, exp)", line);
            return Value(std::pow(as_double(a[0], line), as_double(a[1], line)));
        });
        reg("log", [](const std::vector<Value>& a, int line) -> Value { return Value(std::log(as_double(a.at(0), line))); });
        reg("sqrt", [](const std::vector<Value>& a, int line) -> Value {
            return Value(std::sqrt(as_double(a.at(0), line)));
        });
        reg("floor", [](const std::vector<Value>& a, int line) -> Value {
            return Value(static_cast<int64_t>(std::floor(as_double(a.at(0), line))));
        });
        reg("ceil", [](const std::vector<Value>& a, int line) -> Value {
            return Value(static_cast<int64_t>(std::ceil(as_double(a.at(0), line))));
        });
        reg("round", [](const std::vector<Value>& a, int line) -> Value {
            return Value(static_cast<int64_t>(std::llround(as_double(a.at(0), line))));
        });
        reg("range", [](const std::vector<Value>& a, int line) -> Value {
            int64_t start = 0, end = 0, step = 1;
            if (a.size() == 1) { end = std::get<int64_t>(a[0].data); }
            else if (a.size() == 2) { start = std::get<int64_t>(a[0].data); end = std::get<int64_t>(a[1].data); }
            else if (a.size() == 3) {
                start = std::get<int64_t>(a[0].data);
                end = std::get<int64_t>(a[1].data);
                step = std::get<int64_t>(a[2].data);
                if (step == 0) throw RuntimeErr("range() step cannot be 0", line);
            } else throw RuntimeErr("range() expects 1..3 args", line);
            auto lp = std::make_shared<ListObj>();
            if (step > 0) for (int64_t x = start; x < end; x += step) lp->items.push_back(Value(x));
            else for (int64_t x = start; x > end; x += step) lp->items.push_back(Value(x));
            return Value(lp);
        });
        reg("rand_int", [this](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_int() || !a[1].is_int()) throw RuntimeErr("rand_int(lo, hi)", line);
            std::uniform_int_distribution<int64_t> dist(std::get<int64_t>(a[0].data), std::get<int64_t>(a[1].data));
            return Value(dist(rng));
        });
        reg("map", [this](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_list()) throw RuntimeErr("map(list, fn)", line);
            auto out = std::make_shared<ListObj>();
            for (const auto& item : std::get<ListPtr>(a[0].data)->items) {
                out->items.push_back(invoke_value(a[1], {item}, line));
            }
            return Value(out);
        });
        reg("filter", [this](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_list()) throw RuntimeErr("filter(list, fn)", line);
            auto out = std::make_shared<ListObj>();
            for (const auto& item : std::get<ListPtr>(a[0].data)->items) {
                if (invoke_value(a[1], {item}, line).truthy()) out->items.push_back(item);
            }
            return Value(out);
        });

        reg("canvas", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2) throw RuntimeErr("canvas(w, h)", line);
            g_draw_cmds.push_back({"canvas", as_double(a[0], line), as_double(a[1], line), 0, 0, "", ""});
            return {};
        });
        reg("clear", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("clear(color)", line);
            g_draw_cmds.push_back({"clear", 0, 0, 0, 0, "", format_value(a[0], false)});
            return {};
        });
        reg("fill_rect", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 5) throw RuntimeErr("fill_rect(x, y, w, h, color)", line);
            g_draw_cmds.push_back({"rect", as_double(a[0], line), as_double(a[1], line), as_double(a[2], line), as_double(a[3], line), "", format_value(a[4], false)});
            return {};
        });
        reg("fill_circle", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 4) throw RuntimeErr("fill_circle(x, y, r, color)", line);
            g_draw_cmds.push_back({"circle", as_double(a[0], line), as_double(a[1], line), as_double(a[2], line), 0, "", format_value(a[3], false)});
            return {};
        });
        reg("draw_line", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 5) throw RuntimeErr("draw_line(x1, y1, x2, y2, color)", line);
            g_draw_cmds.push_back({"line", as_double(a[0], line), as_double(a[1], line), as_double(a[2], line), as_double(a[3], line), "", format_value(a[4], false)});
            return {};
        });
        reg("draw_text", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() < 4) throw RuntimeErr("draw_text(x, y, text, color, [size])", line);
            double sz = (a.size() >= 5) ? as_double(a[4], line) : 16.0;
            g_draw_cmds.push_back({"text", as_double(a[0], line), as_double(a[1], line), sz, 0, format_value(a[2], false), format_value(a[3], false)});
            return {};
        });
        reg("present", [](const std::vector<Value>&, int) -> Value { return {}; });
        reg("reverse", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_list()) throw RuntimeErr("reverse(list)", line);
            auto out = std::make_shared<ListObj>();
            const auto& items = std::get<ListPtr>(a[0].data)->items;
            out->items.assign(items.rbegin(), items.rend());
            return Value(out);
        });
        reg("sort", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_list()) throw RuntimeErr("sort(list)", line);
            auto out = std::make_shared<ListObj>();
            out->items = std::get<ListPtr>(a[0].data)->items;
            std::sort(out->items.begin(), out->items.end(), [&](const Value& x, const Value& y) {
                if (x.is_int() && y.is_int()) return std::get<int64_t>(x.data) < std::get<int64_t>(y.data);
                if (x.is_str() && y.is_str()) return std::get<std::string>(x.data) < std::get<std::string>(y.data);
                return as_double(x, line) < as_double(y, line);
            });
            return Value(out);
        });
        reg("split", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_str() || !a[1].is_str()) throw RuntimeErr("split(str, sep)", line);
            const auto& s = std::get<std::string>(a[0].data);
            const auto& sep = std::get<std::string>(a[1].data);
            auto out = std::make_shared<ListObj>();
            if (sep.empty()) { out->items.push_back(Value(s)); return Value(out); }
            size_t pos = 0, found;
            while ((found = s.find(sep, pos)) != std::string::npos) {
                out->items.push_back(Value(s.substr(pos, found - pos)));
                pos = found + sep.size();
            }
            out->items.push_back(Value(s.substr(pos)));
            return Value(out);
        });
        reg("join", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_list() || !a[1].is_str()) throw RuntimeErr("join(list, sep)", line);
            const auto& items = std::get<ListPtr>(a[0].data)->items;
            const auto& sep = std::get<std::string>(a[1].data);
            std::string res;
            for (size_t i = 0; i < items.size(); ++i) {
                if (i > 0) res += sep;
                res += format_value(items[i], false);
            }
            return Value(res);
        });
        reg("replace", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 3 || !a[0].is_str() || !a[1].is_str() || !a[2].is_str()) throw RuntimeErr("replace(str, old, new)", line);
            std::string s = std::get<std::string>(a[0].data);
            const auto& old_s = std::get<std::string>(a[1].data);
            const auto& new_s = std::get<std::string>(a[2].data);
            if (!old_s.empty()) {
                size_t pos = 0;
                while ((pos = s.find(old_s, pos)) != std::string::npos) {
                    s.replace(pos, old_s.size(), new_s);
                    pos += new_s.size();
                }
            }
            return Value(s);
        });
        reg("upper", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_str()) throw RuntimeErr("upper(str)", line);
            std::string s = std::get<std::string>(a[0].data);
            for (auto& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            return Value(s);
        });
        reg("read_file", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_str()) throw RuntimeErr("read_file(path)", line);
            std::ifstream in(std::get<std::string>(a[0].data));
            if (!in) throw RuntimeErr("Cannot read file: " + std::get<std::string>(a[0].data), line);
            std::ostringstream oss; oss << in.rdbuf();
            return Value(oss.str());
        });
        reg("write_file", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_str() || !a[1].is_str()) throw RuntimeErr("write_file(path, text)", line);
            std::ofstream out(std::get<std::string>(a[0].data));
            if (!out) throw RuntimeErr("Cannot write file: " + std::get<std::string>(a[0].data), line);
            out << std::get<std::string>(a[1].data);
            return Value(true);
        });
        reg("append_file", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_str() || !a[1].is_str()) throw RuntimeErr("append_file(path, text)", line);
            std::ofstream out(std::get<std::string>(a[0].data), std::ios::app);
            if (!out) throw RuntimeErr("Cannot append file: " + std::get<std::string>(a[0].data), line);
            out << std::get<std::string>(a[1].data);
            return Value(true);
        });
        reg("now_ms", [](const std::vector<Value>&, int) -> Value {
            auto now = std::chrono::system_clock::now().time_since_epoch();
            int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
            return Value(ms);
        });
        reg("sleep", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("sleep(ms)", line);
            int64_t ms = a[0].is_int() ? std::get<int64_t>(a[0].data) : static_cast<int64_t>(as_double(a[0], line));
            if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(std::min<int64_t>(ms, 5000)));
            return {};
        });
        reg("json_stringify", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("json_stringify(val)", line);
            return Value(value_to_json(a[0]));
        });
        reg("json_parse", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_str()) throw RuntimeErr("json_parse(str)", line);
            JsonParser jp(std::get<std::string>(a[0].data), line);
            return jp.parse();
        });
        reg("keys", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_map()) throw RuntimeErr("keys(map)", line);
            auto out = std::make_shared<ListObj>();
            for (const auto& [k, _] : std::get<MapPtr>(a[0].data)->entries) out->items.push_back(Value(k));
            return Value(out);
        });
        reg("values", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_map()) throw RuntimeErr("values(map)", line);
            auto out = std::make_shared<ListObj>();
            for (const auto& [_, v] : std::get<MapPtr>(a[0].data)->entries) out->items.push_back(v);
            return Value(out);
        });
        reg("has_key", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_map()) throw RuntimeErr("has_key(map, key)", line);
            return Value(std::get<MapPtr>(a[0].data)->find(format_value(a[1], false)) >= 0);
        });
        reg("remove", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2 || !a[0].is_map()) throw RuntimeErr("remove(map, key)", line);
            auto& entries = std::get<MapPtr>(a[0].data)->entries;
            std::string k = format_value(a[1], false);
            for (auto it = entries.begin(); it != entries.end(); ++it) {
                if (it->first == k) {
                    Value old = it->second;
                    entries.erase(it);
                    return old;
                }
            }
            return Value();
        });
        // ---- First-class Result & Option builtins (v1.8.0) ----
        reg("move", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("move(value)", line);
            return a[0];
        });
        reg("ok", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("ok(value)", line);
            auto m = std::make_shared<MapObj>();
            m->set("_tag", Value(std::string("Ok")));
            m->set("val", a[0]);
            return Value(m);
        });
        reg("err", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("err(message)", line);
            auto m = std::make_shared<MapObj>();
            m->set("_tag", Value(std::string("Err")));
            m->set("val", a[0]);
            return Value(m);
        });
        reg("some", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("some(value)", line);
            auto m = std::make_shared<MapObj>();
            m->set("_tag", Value(std::string("Some")));
            m->set("val", a[0]);
            return Value(m);
        });
        reg("none_val", [](const std::vector<Value>& a, int line) -> Value {
            if (!a.empty()) throw RuntimeErr("none_val()", line);
            auto m = std::make_shared<MapObj>();
            m->set("_tag", Value(std::string("None")));
            return Value(m);
        });
        auto get_tag = [](const Value& v) -> std::string {
            if (!v.is_map()) return "";
            auto mp = std::get<MapPtr>(v.data);
            int idx = mp->find("_tag");
            if (idx < 0 || !mp->entries[idx].second.is_str()) return "";
            return std::get<std::string>(mp->entries[idx].second.data);
        };
        reg("is_ok", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("is_ok(res)", line);
            return Value(get_tag(a[0]) == "Ok");
        });
        reg("is_err", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("is_err(res)", line);
            return Value(get_tag(a[0]) == "Err");
        });
        reg("is_some", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("is_some(opt)", line);
            return Value(get_tag(a[0]) == "Some");
        });
        reg("is_none", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("is_none(opt)", line);
            return Value(get_tag(a[0]) == "None");
        });
        reg("unwrap", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1) throw RuntimeErr("unwrap(res_or_opt)", line);
            std::string tag = get_tag(a[0]);
            if (tag == "Ok" || tag == "Some") {
                auto mp = std::get<MapPtr>(a[0].data);
                int idx = mp->find("val");
                return idx >= 0 ? mp->entries[idx].second : Value();
            }
            if (tag == "Err") {
                auto mp = std::get<MapPtr>(a[0].data);
                int idx = mp->find("val");
                std::string msg = (idx >= 0) ? format_value(mp->entries[idx].second, false) : "unknown error";
                throw RuntimeErr("called unwrap() on Err: " + msg, line);
            }
            throw RuntimeErr("called unwrap() on None or non-Result value", line);
        });
        reg("unwrap_or", [get_tag](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 2) throw RuntimeErr("unwrap_or(res_or_opt, default)", line);
            std::string tag = get_tag(a[0]);
            if (tag == "Ok" || tag == "Some") {
                auto mp = std::get<MapPtr>(a[0].data);
                int idx = mp->find("val");
                return idx >= 0 ? mp->entries[idx].second : a[1];
            }
            return a[1];
        });
        reg("lower", [](const std::vector<Value>& a, int line) -> Value {
            if (a.size() != 1 || !a[0].is_str()) throw RuntimeErr("lower(str)", line);
            std::string s = std::get<std::string>(a[0].data);
            for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return Value(s);
        });
    }

    Value invoke_value(const Value& callee, const std::vector<Value>& args, int line) {
        if (callee.is_builtin()) return std::get<BuiltinPtr>(callee.data)->fn(args, line);
        if (!callee.is_closure()) throw RuntimeErr("Value of type " + type_name_of(callee) + " is not callable", line);
        size_t target_depth = frames.size();
        push_frame(std::get<ClosurePtr>(callee.data), args, line);
        execute_until(target_depth);
        return pop();
    }

    void push_frame(const ClosurePtr& cl, const std::vector<Value>& args, int line) {
        if (frames.size() >= MAX_DEPTH) throw RuntimeErr("Stack overflow", line);
        const auto& fn = bc.functions[cl->fn_idx];
        Frame fr;
        fr.fn_idx = cl->fn_idx;
        fr.captures = cl->captures;
        fr.locals.resize(fn.num_locals);
        for (int i = 0; i < fn.num_locals; ++i) fr.locals[i] = std::make_shared<Value>();
        for (size_t i = 0; i < args.size() && i < fr.locals.size(); ++i) *fr.locals[i] = args[i];
        frames.push_back(std::move(fr));
    }

    void execute_until(size_t stop_depth) {
        uint64_t steps_executed = 0;
        while (frames.size() > stop_depth) {
            if (g_max_steps > 0 && ++steps_executed > g_max_steps) {
                throw RuntimeErr("Execution limit reached (possible infinite loop)", frames.back().pc > 0 ? bc.functions[frames.back().fn_idx].code[frames.back().pc - 1].line : 0);
            }
            Frame& f = frames.back();
            const FnCode& fn = bc.functions[f.fn_idx];
            if (f.pc >= fn.code.size()) {
                stack.push_back(Value());
                frames.pop_back();
                continue;
            }
            const Instr& ins = fn.code[f.pc++];
            switch (ins.op) {
                case Op::CONST: stack.push_back(ins.val); break;
                case Op::LOAD: stack.push_back(*f.locals[ins.a]); break;
                case Op::STORE: *f.locals[ins.a] = pop(); break;
                case Op::CLOAD: stack.push_back(*f.captures[ins.a]); break;
                case Op::CSTORE: *f.captures[ins.a] = pop(); break;
                case Op::GLOAD: stack.push_back(globals[ins.a]); break;
                case Op::GSTORE: globals[ins.a] = pop(); break;
                case Op::POP: pop(); break;
                case Op::DUP: stack.push_back(stack.back()); break;
                case Op::ADD: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) + std::get<int64_t>(b.data)));
                    else if (a.is_str() && b.is_str()) stack.push_back(Value(std::get<std::string>(a.data) + std::get<std::string>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) + as_double(b, ins.line)));
                    break;
                }
                case Op::SUB: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) - std::get<int64_t>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) - as_double(b, ins.line)));
                    break;
                }
                case Op::MUL: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) * std::get<int64_t>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) * as_double(b, ins.line)));
                    break;
                }
                case Op::DIV: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) {
                        int64_t bi = std::get<int64_t>(b.data);
                        if (bi == 0) throw RuntimeErr("Division by zero", ins.line);
                        stack.push_back(Value(std::get<int64_t>(a.data) / bi));
                    } else {
                        double bd = as_double(b, ins.line);
                        if (bd == 0.0) throw RuntimeErr("Division by zero", ins.line);
                        stack.push_back(Value(as_double(a, ins.line) / bd));
                    }
                    break;
                }
                case Op::MOD: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) {
                        int64_t bi = std::get<int64_t>(b.data);
                        if (bi == 0) throw RuntimeErr("Modulo by zero", ins.line);
                        stack.push_back(Value(std::get<int64_t>(a.data) % bi));
                    } else {
                        stack.push_back(Value(std::fmod(as_double(a, ins.line), as_double(b, ins.line))));
                    }
                    break;
                }
                case Op::POW: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int() && std::get<int64_t>(b.data) >= 0) {
                        int64_t base = std::get<int64_t>(a.data), exp = std::get<int64_t>(b.data), res = 1;
                        while (exp > 0) {
                            if (exp & 1) res *= base;
                            exp >>= 1;
                            if (exp > 0) base *= base;
                        }
                        stack.push_back(Value(res));
                    } else {
                        stack.push_back(Value(std::pow(as_double(a, ins.line), as_double(b, ins.line))));
                    }
                    break;
                }
                case Op::NEG: {
                    Value a = pop();
                    if (a.is_int()) stack.push_back(Value(-std::get<int64_t>(a.data)));
                    else stack.push_back(Value(-as_double(a, ins.line)));
                    break;
                }
                case Op::NOT: stack.push_back(Value(!pop().truthy())); break;
                case Op::EQ: { Value b = pop(), a = pop(); stack.push_back(Value(values_equal(a, b))); break; }
                case Op::NE: { Value b = pop(), a = pop(); stack.push_back(Value(!values_equal(a, b))); break; }
                case Op::LT: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) < std::get<int64_t>(b.data)));
                    else if (a.is_str() && b.is_str()) stack.push_back(Value(std::get<std::string>(a.data) < std::get<std::string>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) < as_double(b, ins.line)));
                    break;
                }
                case Op::LE: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) <= std::get<int64_t>(b.data)));
                    else if (a.is_str() && b.is_str()) stack.push_back(Value(std::get<std::string>(a.data) <= std::get<std::string>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) <= as_double(b, ins.line)));
                    break;
                }
                case Op::GT: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) > std::get<int64_t>(b.data)));
                    else if (a.is_str() && b.is_str()) stack.push_back(Value(std::get<std::string>(a.data) > std::get<std::string>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) > as_double(b, ins.line)));
                    break;
                }
                case Op::GE: {
                    Value b = pop(), a = pop();
                    if (a.is_int() && b.is_int()) stack.push_back(Value(std::get<int64_t>(a.data) >= std::get<int64_t>(b.data)));
                    else if (a.is_str() && b.is_str()) stack.push_back(Value(std::get<std::string>(a.data) >= std::get<std::string>(b.data)));
                    else stack.push_back(Value(as_double(a, ins.line) >= as_double(b, ins.line)));
                    break;
                }
                case Op::IN: {
                    Value b = pop(), a = pop();
                    bool found = false;
                    if (b.is_list()) {
                        for (const auto& x : std::get<ListPtr>(b.data)->items)
                            if (values_equal(a, x)) { found = true; break; }
                    } else if (b.is_map()) {
                        found = std::get<MapPtr>(b.data)->find(format_value(a, false)) >= 0;
                    } else if (b.is_str() && a.is_str()) {
                        found = std::get<std::string>(b.data).find(std::get<std::string>(a.data)) != std::string::npos;
                    }
                    stack.push_back(Value(found));
                    break;
                }
                case Op::CONCAT: {
                    std::vector<std::string> parts(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) parts[i] = format_value(pop(), false);
                    std::string out;
                    for (const auto& p : parts) out += p;
                    stack.push_back(Value(out));
                    break;
                }
                case Op::JMP: f.pc = static_cast<size_t>(ins.a); break;
                case Op::JF: if (!pop().truthy()) f.pc = static_cast<size_t>(ins.a); break;
                case Op::JF_KEEP: if (!stack.back().truthy()) f.pc = static_cast<size_t>(ins.a); break;
                case Op::JT_KEEP: if (stack.back().truthy()) f.pc = static_cast<size_t>(ins.a); break;
                case Op::CALL: {
                    std::vector<Value> args(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) args[i] = pop();
                    Value callee = pop();
                    if (callee.is_builtin()) {
                        stack.push_back(std::get<BuiltinPtr>(callee.data)->fn(args, ins.line));
                    } else if (callee.is_closure()) {
                        push_frame(std::get<ClosurePtr>(callee.data), args, ins.line);
                    } else {
                        throw RuntimeErr("Not callable: " + type_name_of(callee), ins.line);
                    }
                    break;
                }
                case Op::CALLM: {
                    std::vector<Value> args(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) args[i] = pop();
                    Value recv = pop();
                    std::string key = type_name_of(recv) + "." + ins.s;
                    auto mit = bc.methods.find(key);
                    if (mit != bc.methods.end()) {
                        std::vector<Value> margs = {recv};
                        margs.insert(margs.end(), args.begin(), args.end());
                        auto cl = std::make_shared<ClosureObj>(ClosureObj{mit->second, {}});
                        push_frame(cl, margs, ins.line);
                    } else {
                        auto git = bc.globals_map.find(ins.s);
                        if (git != bc.globals_map.end() && globals[git->second].is_builtin()) {
                            std::vector<Value> margs = {recv};
                            margs.insert(margs.end(), args.begin(), args.end());
                            stack.push_back(std::get<BuiltinPtr>(globals[git->second].data)->fn(margs, ins.line));
                        } else {
                            throw RuntimeErr("Unknown method '" + ins.s + "' on " + type_name_of(recv), ins.line);
                        }
                    }
                    break;
                }
                case Op::RET: {
                    Value ret = pop();
                    frames.pop_back();
                    stack.push_back(std::move(ret));
                    break;
                }
                case Op::HALT: frames.clear(); return;
                case Op::LIST: {
                    auto lp = std::make_shared<ListObj>();
                    lp->items.resize(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) lp->items[i] = pop();
                    stack.push_back(Value(lp));
                    break;
                }
                case Op::MAP: {
                    auto mp = std::make_shared<MapObj>();
                    std::vector<std::pair<std::string, Value>> rev(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) {
                        Value val = pop();
                        std::string key = format_value(pop(), false);
                        rev[i] = {std::move(key), std::move(val)};
                    }
                    for (auto& [k, v] : rev) mp->set(k, std::move(v));
                    stack.push_back(Value(mp));
                    break;
                }
                case Op::STRUCT: {
                    auto sp = std::make_shared<StructObj>();
                    sp->name = ins.s;
                    auto sit = bc.structs.find(ins.s);
                    if (sit != bc.structs.end()) sp->field_names = sit->second;
                    sp->fields.resize(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) sp->fields[i] = pop();
                    stack.push_back(Value(sp));
                    break;
                }
                case Op::VARIANT: {
                    auto ep = std::make_shared<EnumObj>();
                    auto sep = ins.s.find("::");
                    ep->enum_name = ins.s.substr(0, sep);
                    ep->variant = ins.s.substr(sep + 2);
                    ep->payload.resize(ins.a);
                    for (int i = ins.a - 1; i >= 0; --i) ep->payload[i] = pop();
                    stack.push_back(Value(ep));
                    break;
                }
                case Op::CLOSURE: {
                    const FnCode& target = bc.functions[ins.a];
                    auto cl = std::make_shared<ClosureObj>();
                    cl->fn_idx = ins.a;
                    for (auto [from_cap, idx] : target.capture_plan) {
                        cl->captures.push_back(from_cap ? f.captures[idx] : f.locals[idx]);
                    }
                    stack.push_back(Value(cl));
                    break;
                }
                case Op::RANGE: {
                    Value b = pop(), a = pop();
                    if (!a.is_int() || !b.is_int()) throw RuntimeErr("Range bounds must be i64", ins.line);
                    auto lp = std::make_shared<ListObj>();
                    for (int64_t x = std::get<int64_t>(a.data); x < std::get<int64_t>(b.data); ++x) {
                        lp->items.push_back(Value(x));
                    }
                    stack.push_back(Value(lp));
                    break;
                }
                case Op::GETF: {
                    Value obj = pop();
                    if (!obj.is_struct()) throw RuntimeErr("Field access on non-struct " + type_name_of(obj), ins.line);
                    auto sp = std::get<StructPtr>(obj.data);
                    int idx = sp->get_index(ins.s);
                    if (idx < 0) throw RuntimeErr("Unknown field '" + ins.s + "' on " + sp->name, ins.line);
                    stack.push_back(sp->fields[idx]);
                    break;
                }
                case Op::SETF: {
                    Value val = pop(), obj = pop();
                    if (!obj.is_struct()) throw RuntimeErr("Field assignment on non-struct " + type_name_of(obj), ins.line);
                    auto sp = std::get<StructPtr>(obj.data);
                    int idx = sp->get_index(ins.s);
                    if (idx < 0) throw RuntimeErr("Unknown field '" + ins.s + "' on " + sp->name, ins.line);
                    sp->fields[idx] = std::move(val);
                    break;
                }
                case Op::INDEX: {
                    Value idxv = pop(), obj = pop();
                    if (obj.is_map()) {
                        auto mp = std::get<MapPtr>(obj.data);
                        std::string k = format_value(idxv, false);
                        int idx = mp->find(k);
                        if (idx < 0) throw RuntimeErr("Key not found in map: " + k, ins.line);
                        stack.push_back(mp->entries[idx].second);
                        break;
                    }
                    if (!idxv.is_int()) throw RuntimeErr("Index must be i64", ins.line);
                    int64_t idx = std::get<int64_t>(idxv.data);
                    if (obj.is_list()) {
                        auto& items = std::get<ListPtr>(obj.data)->items;
                        if (idx < 0) idx += static_cast<int64_t>(items.size());
                        if (idx < 0 || static_cast<size_t>(idx) >= items.size()) throw RuntimeErr("List index out of bounds", ins.line);
                        stack.push_back(items[idx]);
                    } else if (obj.is_str()) {
                        const auto& s = std::get<std::string>(obj.data);
                        if (idx < 0) idx += static_cast<int64_t>(s.size());
                        if (idx < 0 || static_cast<size_t>(idx) >= s.size()) throw RuntimeErr("String index out of bounds", ins.line);
                        stack.push_back(Value(std::string(1, s[idx])));
                    } else {
                        throw RuntimeErr("Indexing unsupported for " + type_name_of(obj), ins.line);
                    }
                    break;
                }
                case Op::SETINDEX: {
                    Value val = pop(), idxv = pop(), obj = pop();
                    if (obj.is_map()) {
                        std::get<MapPtr>(obj.data)->set(format_value(idxv, false), std::move(val));
                        break;
                    }
                    if (!obj.is_list() || !idxv.is_int()) throw RuntimeErr("Invalid index assignment", ins.line);
                    auto& items = std::get<ListPtr>(obj.data)->items;
                    int64_t idx = std::get<int64_t>(idxv.data);
                    if (idx < 0) idx += static_cast<int64_t>(items.size());
                    if (idx < 0 || static_cast<size_t>(idx) >= items.size()) throw RuntimeErr("List index out of bounds", ins.line);
                    items[idx] = std::move(val);
                    break;
                }
                case Op::IS_VARIANT: {
                    Value v = pop();
                    stack.push_back(Value(v.is_enum() && std::get<EnumPtr>(v.data)->variant == ins.s));
                    break;
                }
                case Op::UNPACK: {
                    Value v = pop();
                    if (!v.is_enum()) throw RuntimeErr("Cannot unpack non-enum", ins.line);
                    const auto& pl = std::get<EnumPtr>(v.data)->payload;
                    for (int i = 0; i < ins.a; ++i) {
                        stack.push_back(i < static_cast<int>(pl.size()) ? pl[i] : Value());
                    }
                    break;
                }
                case Op::ITER_INIT: {
                    Value iterable = pop();
                    if (iterable.is_list()) {
                        IterState st; st.kind = IterState::List; st.list = std::get<ListPtr>(iterable.data); st.idx = 0;
                        int id = static_cast<int>(f.iters.size()) + 1;
                        f.iters[id] = std::move(st);
                        stack.push_back(Value(int64_t(id)));
                    } else if (iterable.is_map()) {
                        auto kl = std::make_shared<ListObj>();
                        for (const auto& [k, _] : std::get<MapPtr>(iterable.data)->entries) kl->items.push_back(Value(k));
                        IterState st; st.kind = IterState::List; st.list = kl; st.idx = 0;
                        int id = static_cast<int>(f.iters.size()) + 1;
                        f.iters[id] = std::move(st);
                        stack.push_back(Value(int64_t(id)));
                    } else if (iterable.is_str()) {
                        IterState st; st.kind = IterState::Str; st.str = std::get<std::string>(iterable.data); st.idx = 0;
                        int id = static_cast<int>(f.iters.size()) + 1;
                        f.iters[id] = std::move(st);
                        stack.push_back(Value(int64_t(id)));
                    } else {
                        throw RuntimeErr("Value is not iterable: " + type_name_of(iterable), ins.line);
                    }
                    break;
                }
                case Op::ITER_NEXT: {
                    int id = static_cast<int>(std::get<int64_t>(f.locals[ins.a]->data));
                    auto& st = f.iters[id];
                    if (st.kind == IterState::List) {
                        if (st.idx < st.list->items.size()) {
                            *f.locals[ins.b] = st.list->items[st.idx++];
                            stack.push_back(Value(true));
                        } else {
                            stack.push_back(Value(false));
                        }
                    } else {
                        if (st.idx < st.str.size()) {
                            *f.locals[ins.b] = Value(std::string(1, st.str[st.idx++]));
                            stack.push_back(Value(true));
                        } else {
                            stack.push_back(Value(false));
                        }
                    }
                    break;
                }
            }
        }
    }

public:
    explicit VM(const Bytecode& bc) : bc(bc), globals(bc.global_names.size()) {
        setup_builtins();
    }

    void run() {
        auto cl = std::make_shared<ClosureObj>(ClosureObj{bc.entry, {}});
        push_frame(cl, {}, 0);
        execute_until(0);
    }
};

static const std::vector<std::string> BUILTIN_NAMES = {
    "print", "write", "input", "len", "push", "pop", "insert", "sum", "type_of",
    "int", "float", "str", "abs", "min", "max", "sqrt", "sin", "cos", "tan", "pow", "log", "floor", "ceil", "round",
    "range", "rand_int", "map", "filter", "canvas", "clear", "fill_rect", "fill_circle", "draw_line", "draw_text", "present", "reverse", "sort", "split", "join", "replace", "upper", "lower", "read_file", "write_file", "append_file", "keys", "values", "has_key", "remove", "now_ms", "sleep", "json_stringify", "json_parse", "ok", "err", "some", "none_val", "is_ok", "is_err", "is_some", "is_none", "unwrap", "unwrap_or", "move"
};

static void disassemble(const Bytecode& bc) {
    for (size_t fi = 0; fi < bc.functions.size(); ++fi) {
        const auto& fn = bc.functions[fi];
        std::cout << "== fn #" << fi << " " << fn.name << " (arity=" << fn.arity << ", locals=" << fn.num_locals << ") ==\n";
        for (size_t i = 0; i < fn.code.size(); ++i) {
            const auto& ins = fn.code[i];
            std::cout << "  " << i << "\t" << op_name(ins.op);
            if (ins.op == Op::CONST) std::cout << "\t" << format_value(ins.val, true);
            else if (!ins.s.empty()) std::cout << "\t" << ins.s << (ins.a ? (" (" + std::to_string(ins.a) + ")") : "");
            else if (ins.a || ins.b) std::cout << "\t" << ins.a << (ins.b ? ("," + std::to_string(ins.b)) : "");
            std::cout << "\t; line " << ins.line << "\n";
        }
    }
}

static void load_imports(Program& main_prog, const std::string& base_dir, std::unordered_set<std::string>& visited) {
    auto pending = main_prog.imports;
    main_prog.imports.clear();
    for (const auto& imp : pending) {
        std::string full = (base_dir.empty() || base_dir == ".") ? imp : (base_dir + "/" + imp);
        if (visited.count(full)) continue;
        visited.insert(full);
        std::ifstream f(full);
        if (!f) throw CompileErr("Cannot import file '" + imp + "'", 1);
        std::ostringstream oss; oss << f.rdbuf();
        auto tokens = lex(oss.str());
        Parser p(std::move(tokens));
        Program sub = p.parse_program();
        load_imports(sub, base_dir, visited);
        main_prog.structs.insert(main_prog.structs.begin(), sub.structs.begin(), sub.structs.end());
        main_prog.enums.insert(main_prog.enums.begin(), sub.enums.begin(), sub.enums.end());
        main_prog.functions.insert(main_prog.functions.begin(), sub.functions.begin(), sub.functions.end());
        main_prog.methods.insert(main_prog.methods.begin(), sub.methods.begin(), sub.methods.end());
        main_prog.top_stmts.insert(main_prog.top_stmts.begin(), sub.top_stmts.begin(), sub.top_stmts.end());
    }
}


// ===================== Native C Backend (--emit-c) =====================
static std::string c_escape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

static std::unordered_set<std::string> g_emit_structs;
static std::string emit_c_expr(const ExprPtr& e) {
    if (!e) return "0";
    switch (e->kind) {
        case Expr::Field:
            return "(" + emit_c_expr(e->lhs) + "." + e->sval + ")";
        case Expr::IntLit: return std::to_string(e->ival) + "LL";
        case Expr::FloatLit: return std::to_string(e->fval);
        case Expr::BoolLit: return e->bval ? "1" : "0";
        case Expr::StrLit: return "\"" + c_escape(e->sval) + "\"";
        case Expr::Ident: return e->sval;
        case Expr::Unary:
            return (e->op == "not" ? "(!(" : "(-(") + emit_c_expr(e->rhs) + "))";
        case Expr::Binary: {
            if (e->op == "**") return "pow((double)(" + emit_c_expr(e->lhs) + "), (double)(" + emit_c_expr(e->rhs) + "))";
            std::string op = e->op;
            if (op == "and") op = "&&";
            else if (op == "or") op = "||";
            return "(" + emit_c_expr(e->lhs) + " " + op + " " + emit_c_expr(e->rhs) + ")";
        }
        case Expr::Call: {
            std::string fn = emit_c_expr(e->lhs);
            if (fn == "print") {
                std::string call;
                for (size_t i = 0; i < e->args.size(); ++i) {
                    if (i > 0) call += " putchar(' '); ";
                    auto& a = e->args[i];
                    if (a->kind == Expr::StrLit) call += "fputs(" + emit_c_expr(a) + ", stdout);";
                    else if (a->kind == Expr::FStrLit) {
                        for (size_t k = 0; k < a->fstr_parts.size(); ++k) {
                            if (!a->fstr_parts[k].empty())
                                call += "fputs(\"" + c_escape(a->fstr_parts[k]) + "\", stdout); ";
                            if (k < a->fstr_exprs.size())
                                call += "printf(\"%lld\", (long long)(" + emit_c_expr(a->fstr_exprs[k]) + ")); ";
                        }
                    } else if (a->kind == Expr::FloatLit) call += "printf(\"%g\", (double)(" + emit_c_expr(a) + "));";
                    else call += "printf(\"%lld\", (long long)(" + emit_c_expr(a) + "));";
                }
                return "({ " + call + " putchar('\\n'); 0LL; })";
            }
            if (g_emit_structs.count(fn)) {
                std::string out = "(" + fn + "){";
                for (size_t i = 0; i < e->args.size(); ++i) {
                    if (i > 0) out += ", ";
                    out += emit_c_expr(e->args[i]);
                }
                return out + "}";
            }
            std::string out = fn + "(";
            for (size_t i = 0; i < e->args.size(); ++i) {
                if (i > 0) out += ", ";
                out += emit_c_expr(e->args[i]);
            }
            return out + ")";
        }
        default: return "0";
    }
}

static void emit_c_stmt(std::ostringstream& out, const StmtPtr& s, int indent) {
    std::string pad(indent * 4, ' ');
    switch (s->kind) {
        case Stmt::Pass: break;
        case Stmt::Let:
        case Stmt::Var:
            if (s->value && s->value->kind == Expr::FloatLit)
                out << pad << "double " << s->name << " = " << emit_c_expr(s->value) << ";\n";
            else if (s->value && s->value->kind == Expr::StrLit)
                out << pad << "const char* " << s->name << " = " << emit_c_expr(s->value) << ";\n";
            else if (s->value && s->value->kind == Expr::Call && s->value->lhs->kind == Expr::Ident && g_emit_structs.count(s->value->lhs->sval))
                out << pad << s->value->lhs->sval << " " << s->name << " = " << emit_c_expr(s->value) << ";\n";
            else
                out << pad << "int64_t " << s->name << " = " << emit_c_expr(s->value) << ";\n";
            break;
        case Stmt::Assign:
            out << pad << emit_c_expr(s->target) << " " << s->op << " " << emit_c_expr(s->value) << ";\n";
            break;
        case Stmt::ExprStmt:
            out << pad << emit_c_expr(s->value) << ";\n";
            break;
        case Stmt::Return:
            if (s->value) out << pad << "return " << emit_c_expr(s->value) << ";\n";
            else out << pad << "return 0;\n";
            break;
        case Stmt::Break: out << pad << "break;\n"; break;
        case Stmt::Continue: out << pad << "continue;\n"; break;
        case Stmt::If:
            for (size_t i = 0; i < s->branches.size(); ++i) {
                out << pad << (i == 0 ? "if (" : "} else if (") << emit_c_expr(s->branches[i].first) << ") {\n";
                for (const auto& st : s->branches[i].second) emit_c_stmt(out, st, indent + 1);
            }
            if (!s->else_body.empty()) {
                out << pad << "} else {\n";
                for (const auto& st : s->else_body) emit_c_stmt(out, st, indent + 1);
            }
            out << pad << "}\n";
            break;
        case Stmt::While:
            out << pad << "while (" << emit_c_expr(s->value) << ") {\n";
            for (const auto& st : s->body) emit_c_stmt(out, st, indent + 1);
            out << pad << "}\n";
            break;
        case Stmt::For:
            if (s->value && s->value->kind == Expr::Range) {
                out << pad << "for (int64_t " << s->name << " = " << emit_c_expr(s->value->lhs)
                    << "; " << s->name << " < " << emit_c_expr(s->value->rhs) << "; ++" << s->name << ") {\n";
                for (const auto& st : s->body) emit_c_stmt(out, st, indent + 1);
                out << pad << "}\n";
            }
            break;
        default: break;
    }
}

static std::string emit_c_program(const Program& prog) {
    std::ostringstream out;
    out << "/* Generated by AETHER 1.9.0 --emit-c */\n"
        << "#include <stdint.h>\n#include <stdio.h>\n#include <math.h>\n\n";
    g_emit_structs.clear();
    for (const auto& sd : prog.structs) {
        g_emit_structs.insert(sd.name);
        out << "typedef struct {\n";
        for (const auto& fn : sd.fields) out << "    int64_t " << fn << ";\n";
        out << "} " << sd.name << ";\n\n";
    }
    for (const auto& f : prog.functions) {
        if (f->name == "main") continue;
        out << "static int64_t " << f->name << "(";
        for (size_t i = 0; i < f->params.size(); ++i) {
            if (i > 0) out << ", ";
            out << "int64_t " << f->params[i];
        }
        out << ");\n";
    }
    out << "\n";
    for (const auto& f : prog.functions) {
        if (f->name == "main") continue;
        out << "static int64_t " << f->name << "(";
        for (size_t i = 0; i < f->params.size(); ++i) {
            if (i > 0) out << ", ";
            out << "int64_t " << f->params[i];
        }
        out << ") {\n";
        for (const auto& st : f->body) emit_c_stmt(out, st, 1);
        out << "    return 0;\n}\n\n";
    }
    out << "int main(void) {\n";
    for (const auto& st : prog.top_stmts) emit_c_stmt(out, st, 1);
    for (const auto& f : prog.functions) {
        if (f->name == "main") {
            for (const auto& st : f->body) emit_c_stmt(out, st, 1);
        }
    }
    out << "    return 0;\n}\n";
    return out.str();
}


// ===================== Bytecode Serialization (.aeb) =====================
static void wr_u32(std::ostream& o, uint32_t v) { o.write(reinterpret_cast<const char*>(&v), 4); }
static uint32_t rd_u32(std::istream& i) { uint32_t v = 0; i.read(reinterpret_cast<char*>(&v), 4); return v; }
static void wr_i32(std::ostream& o, int32_t v) { o.write(reinterpret_cast<const char*>(&v), 4); }
static int32_t rd_i32(std::istream& i) { int32_t v = 0; i.read(reinterpret_cast<char*>(&v), 4); return v; }
static void wr_str(std::ostream& o, const std::string& s) { wr_u32(o, static_cast<uint32_t>(s.size())); o.write(s.data(), s.size()); }
static std::string rd_str(std::istream& i) {
    uint32_t n = rd_u32(i);
    std::string s(n, '\0');
    i.read(s.data(), n);
    return s;
}

static void save_bytecode(const Bytecode& bc, const std::string& path) {
    std::ofstream o(path, std::ios::binary);
    if (!o) throw RuntimeErr("Cannot write bytecode file: " + path);
    o.write("AETH", 4);
    wr_u32(o, 1); // format version
    wr_i32(o, bc.entry);
    wr_i32(o, bc.main_fn);
    wr_u32(o, static_cast<uint32_t>(bc.global_names.size()));
    for (const auto& g : bc.global_names) wr_str(o, g);
    wr_u32(o, static_cast<uint32_t>(bc.structs.size()));
    for (const auto& [k, fs] : bc.structs) {
        wr_str(o, k); wr_u32(o, static_cast<uint32_t>(fs.size()));
        for (const auto& f : fs) wr_str(o, f);
    }
    wr_u32(o, static_cast<uint32_t>(bc.methods.size()));
    for (const auto& [k, idx] : bc.methods) { wr_str(o, k); wr_i32(o, idx); }
    wr_u32(o, static_cast<uint32_t>(bc.variants.size()));
    for (const auto& [k, v] : bc.variants) { wr_str(o, k); wr_str(o, v); }
    wr_u32(o, static_cast<uint32_t>(bc.functions.size()));
    for (const auto& fn : bc.functions) {
        wr_str(o, fn.name); wr_i32(o, fn.arity); wr_i32(o, fn.num_locals);
        wr_u32(o, static_cast<uint32_t>(fn.capture_plan.size()));
        for (auto [fc, ix] : fn.capture_plan) { uint8_t b = fc ? 1 : 0; o.write(reinterpret_cast<char*>(&b), 1); wr_i32(o, ix); }
        wr_u32(o, static_cast<uint32_t>(fn.code.size()));
        for (const auto& ins : fn.code) {
            wr_i32(o, static_cast<int32_t>(ins.op));
            wr_i32(o, ins.a); wr_i32(o, ins.b); wr_i32(o, ins.line);
            wr_str(o, ins.s);
            uint8_t tag = 0;
            if (ins.val.is_int()) tag = 1;
            else if (ins.val.is_float()) tag = 2;
            else if (ins.val.is_bool()) tag = 3;
            else if (ins.val.is_str()) tag = 4;
            o.write(reinterpret_cast<char*>(&tag), 1);
            if (tag == 1) { int64_t v = std::get<int64_t>(ins.val.data); o.write(reinterpret_cast<char*>(&v), 8); }
            else if (tag == 2) { double v = std::get<double>(ins.val.data); o.write(reinterpret_cast<char*>(&v), 8); }
            else if (tag == 3) { uint8_t v = std::get<bool>(ins.val.data) ? 1 : 0; o.write(reinterpret_cast<char*>(&v), 1); }
            else if (tag == 4) wr_str(o, std::get<std::string>(ins.val.data));
        }
    }
}

static Bytecode load_bytecode(const std::string& path) {
    std::ifstream i(path, std::ios::binary);
    if (!i) throw RuntimeErr("Cannot read bytecode file: " + path);
    char magic[4] = {};
    i.read(magic, 4);
    if (std::string(magic, 4) != "AETH") throw RuntimeErr("Invalid .aeb bytecode file");
    (void)rd_u32(i); // version
    Bytecode bc;
    bc.entry = rd_i32(i);
    bc.main_fn = rd_i32(i);
    uint32_t ng = rd_u32(i);
    for (uint32_t k = 0; k < ng; ++k) {
        std::string g = rd_str(i);
        bc.globals_map[g] = static_cast<int>(k);
        bc.global_names.push_back(g);
    }
    uint32_t ns = rd_u32(i);
    for (uint32_t k = 0; k < ns; ++k) {
        std::string sn = rd_str(i); uint32_t nf = rd_u32(i);
        std::vector<std::string> fs;
        for (uint32_t j = 0; j < nf; ++j) fs.push_back(rd_str(i));
        bc.structs[sn] = std::move(fs);
    }
    uint32_t nm = rd_u32(i);
    for (uint32_t k = 0; k < nm; ++k) { std::string key = rd_str(i); bc.methods[key] = rd_i32(i); }
    uint32_t nv = rd_u32(i);
    for (uint32_t k = 0; k < nv; ++k) { std::string key = rd_str(i); bc.variants[key] = rd_str(i); }
    uint32_t nf = rd_u32(i);
    for (uint32_t k = 0; k < nf; ++k) {
        FnCode fn;
        fn.name = rd_str(i); fn.arity = rd_i32(i); fn.num_locals = rd_i32(i);
        uint32_t nc = rd_u32(i);
        for (uint32_t j = 0; j < nc; ++j) {
            uint8_t b = 0; i.read(reinterpret_cast<char*>(&b), 1);
            fn.capture_plan.push_back({b != 0, rd_i32(i)});
        }
        uint32_t nin = rd_u32(i);
        for (uint32_t j = 0; j < nin; ++j) {
            Instr ins;
            ins.op = static_cast<Op>(rd_i32(i));
            ins.a = rd_i32(i); ins.b = rd_i32(i); ins.line = rd_i32(i);
            ins.s = rd_str(i);
            uint8_t tag = 0; i.read(reinterpret_cast<char*>(&tag), 1);
            if (tag == 1) { int64_t v = 0; i.read(reinterpret_cast<char*>(&v), 8); ins.val = Value(v); }
            else if (tag == 2) { double v = 0; i.read(reinterpret_cast<char*>(&v), 8); ins.val = Value(v); }
            else if (tag == 3) { uint8_t v = 0; i.read(reinterpret_cast<char*>(&v), 1); ins.val = Value(v != 0); }
            else if (tag == 4) ins.val = Value(rd_str(i));
            fn.code.push_back(std::move(ins));
        }
        bc.functions.push_back(std::move(fn));
    }
    return bc;
}

static const char* tok_kind_name(TokKind k) {
    switch (k) {
        case TokKind::Ident: return "IDENT"; case TokKind::Keyword: return "KW";
        case TokKind::Int: return "INT"; case TokKind::Float: return "FLOAT";
        case TokKind::String: return "STR"; case TokKind::FString: return "FSTR";
        case TokKind::Op: return "OP"; case TokKind::Newline: return "NL";
        case TokKind::Indent: return "INDENT"; case TokKind::Dedent: return "DEDENT";
        case TokKind::Eof: return "EOF";
    }
    return "?";
}


// ===================== Static Safety Analyzer (v1.8.0) =====================

struct SafetyIssue {
    bool is_error;
    int line;
    std::string msg;
};

class SafetyChecker {
    struct Binding {
        bool is_mut = false;
        bool used = false;
        bool moved = false;
        std::string type = "unknown";
        int line = 0;
    };
    std::vector<std::unordered_map<std::string, Binding>> scopes;
    std::unordered_map<std::string, size_t> fn_arity;
    std::unordered_map<std::string, std::unordered_set<std::string>> struct_fields;
public:
    std::vector<SafetyIssue> issues;

    void push_scope() { scopes.emplace_back(); }
    void pop_scope() {
        for (const auto& [name, b] : scopes.back()) {
            if (!b.used && !name.empty() && name[0] != '_' && name != "self") {
                issues.push_back({false, b.line, "unused variable '" + name + "'"});
            }
        }
        scopes.pop_back();
    }
    Binding* lookup(const std::string& name) {
        for (int i = static_cast<int>(scopes.size()) - 1; i >= 0; --i) {
            auto it = scopes[i].find(name);
            if (it != scopes[i].end()) return &it->second;
        }
        return nullptr;
    }

    std::string infer_type(const ExprPtr& e) {
        if (!e) return "unknown";
        switch (e->kind) {
            case Expr::IntLit: return "i64";
            case Expr::FloatLit: return "f64";
            case Expr::BoolLit: return "bool";
            case Expr::StrLit:
            case Expr::FStrLit: return "string";
            case Expr::ListLit: return "list";
            case Expr::MapLit: return "map";
            case Expr::Lambda: return "fn";
            case Expr::Ident: {
                if (auto* b = lookup(e->sval)) return b->type;
                return "unknown";
            }
            case Expr::Binary: {
                if (e->op == "==" || e->op == "!=" || e->op == "<" || e->op == ">" ||
                    e->op == "<=" || e->op == ">=" || e->op == "and" || e->op == "or") return "bool";
                auto lt = infer_type(e->lhs);
                auto rt = infer_type(e->rhs);
                if (lt == "string" && rt == "string" && e->op == "+") return "string";
                if (lt == "f64" || rt == "f64") return "f64";
                if (lt == "i64" && rt == "i64") return "i64";
                return "unknown";
            }
            case Expr::Call: {
                if (e->lhs && e->lhs->kind == Expr::Ident) {
                    const auto& n = e->lhs->sval;
                    if (n == "ok" || n == "err" || n == "some" || n == "none_val") return "map";
                    if (n == "is_ok" || n == "is_err" || n == "is_some" || n == "is_none") return "bool";
                    if (n == "int" || n == "len") return "i64";
                    if (n == "float" || n == "sqrt" || n == "sin" || n == "cos") return "f64";
                    if (n == "str" || n == "upper" || n == "lower" || n == "type_of") return "string";
                }
                return "unknown";
            }
            default: return "unknown";
        }
    }

    void check_expr(const ExprPtr& e) {
        if (!e) return;
        switch (e->kind) {
            case Expr::Ident: {
                if (auto* b = lookup(e->sval)) {
                    b->used = true;
                    if (b->moved) {
                        issues.push_back({
                            true, e->line,
                            "use of moved value '" + e->sval + "'"
                        });
                    }
                }
                break;
            }
            case Expr::Unary:
                check_expr(e->lhs);
                break;
            case Expr::Binary: {
                check_expr(e->lhs);
                check_expr(e->rhs);
                auto lt = infer_type(e->lhs);
                auto rt = infer_type(e->rhs);
                if (e->op == "-" || e->op == "*" || e->op == "/" || e->op == "%") {
                    if (lt == "string" || rt == "string" || lt == "bool" || rt == "bool") {
                        issues.push_back({
                            true, e->line,
                            "invalid operator '" + e->op + "' for types '" + lt + "' and '" + rt + "'"
                        });
                    }
                }
                break;
            }
            case Expr::Range:
            case Expr::Index:
                check_expr(e->lhs);
                check_expr(e->rhs);
                break;
            case Expr::Field:
                check_expr(e->lhs);
                break;
            case Expr::ListLit:
                for (const auto& item : e->list) check_expr(item);
                break;
            case Expr::MapLit:
                for (const auto& [k, v] : e->map_entries) {
                    check_expr(k);
                    check_expr(v);
                }
                break;
            case Expr::FStrLit:
                for (const auto& fe : e->fstr_exprs) check_expr(fe);
                break;
            case Expr::Lambda: {
                push_scope();
                for (const auto& p : e->params) scopes.back()[p] = {false, true, false, "unknown", e->line};
                check_expr(e->body);
                pop_scope();
                break;
            }
            case Expr::Call: {
                if (e->lhs && e->lhs->kind == Expr::Ident) {
                    const auto& fname = e->lhs->sval;
                    if (fname == "move" && e->args.size() == 1 && e->args[0] && e->args[0]->kind == Expr::Ident) {
                        if (auto* b = lookup(e->args[0]->sval)) {
                            b->used = true;
                            if (b->moved) {
                                issues.push_back({true, e->line, "value '" + e->args[0]->sval + "' was already moved"});
                            }
                            b->moved = true;
                        }
                        break;
                    }
                    auto it = fn_arity.find(fname);
                    if (it != fn_arity.end() && it->second != e->args.size()) {
                        issues.push_back({
                            true, e->line,
                            "function '" + fname + "' expects " + std::to_string(it->second) +
                            " arg(s), got " + std::to_string(e->args.size())
                        });
                    }
                }
                check_expr(e->lhs);
                for (const auto& a : e->args) check_expr(a);
                break;
            }
            default:
                break;
        }
    }

    void check_block(const std::vector<StmtPtr>& stmts) {
        bool terminated = false;
        for (const auto& s : stmts) {
            if (terminated) {
                issues.push_back({false, s->line, "unreachable statement after control-flow exit"});
                break;
            }
            check_stmt(s);
            if (s->kind == Stmt::Return || s->kind == Stmt::Break || s->kind == Stmt::Continue) {
                terminated = true;
            }
        }
    }

    void check_stmt(const StmtPtr& s) {
        if (!s) return;
        switch (s->kind) {
            case Stmt::Let: {
                check_expr(s->value);
                std::string t = infer_type(s->value);
                scopes.back()[s->name] = {false, false, false, t, s->line};
                break;
            }
            case Stmt::Var: {
                check_expr(s->value);
                std::string t = infer_type(s->value);
                scopes.back()[s->name] = {true, false, false, t, s->line};
                break;
            }
            case Stmt::Assign: {
                std::string rhs_t = infer_type(s->value);
                if (s->target && s->target->kind == Expr::Ident) {
                    if (auto* b = lookup(s->target->sval)) {
                        b->used = true;
                        if (!b->is_mut) {
                            issues.push_back({
                                true, s->line,
                                "cannot assign to immutable 'let' variable '" + s->target->sval +
                                "' (use 'var' for mutable binding)"
                            });
                        } else if (s->op == "=" && b->type != "unknown" && rhs_t != "unknown" && b->type != rhs_t) {
                            issues.push_back({
                                true, s->line,
                                "type mismatch: variable '" + s->target->sval + "' has type '" +
                                b->type + "', cannot assign '" + rhs_t + "'"
                            });
                        }
                        if (s->op == "=") b->moved = false;
                    }
                }
                check_expr(s->target);
                check_expr(s->value);
                break;
            }
            case Stmt::ExprStmt:
            case Stmt::Return:
                check_expr(s->value);
                break;
            case Stmt::If:
                for (const auto& [cond, body] : s->branches) {
                    check_expr(cond);
                    push_scope();
                    check_block(body);
                    pop_scope();
                }
                if (!s->else_body.empty()) {
                    push_scope();
                    check_block(s->else_body);
                    pop_scope();
                }
                break;
            case Stmt::While:
                check_expr(s->value);
                push_scope();
                check_block(s->body);
                pop_scope();
                break;
            case Stmt::For:
                check_expr(s->value);
                push_scope();
                scopes.back()[s->name] = {false, true, false, "unknown", s->line};
                check_block(s->body);
                pop_scope();
                break;
            case Stmt::Match:
                check_expr(s->value);
                for (const auto& arm : s->arms) {
                    push_scope();
                    for (const auto& bname : arm.binds) scopes.back()[bname] = {false, true, false, "unknown", arm.line};
                    check_block(arm.body);
                    pop_scope();
                }
                break;
            case Stmt::FnDef:
                if (s->fn_decl) {
                    fn_arity[s->fn_decl->name] = s->fn_decl->params.size();
                    push_scope();
                    for (const auto& p : s->fn_decl->params) scopes.back()[p] = {false, true, false, "unknown", s->fn_decl->line};
                    check_block(s->fn_decl->body);
                    pop_scope();
                }
                break;
            default:
                break;
        }
    }

    int analyze(const Program& prog) {
        for (const auto& st : prog.structs) {
            for (const auto& fld : st.fields) struct_fields[st.name].insert(fld);
        }
        for (const auto& f : prog.functions) {
            fn_arity[f->name] = f->params.size();
        }
        push_scope();
        for (const auto& st : prog.top_stmts) check_stmt(st);
        for (const auto& f : prog.functions) {
            push_scope();
            for (const auto& p : f->params) scopes.back()[p] = {false, true, false, "unknown", f->line};
            check_block(f->body);
            pop_scope();
        }
        pop_scope();

        int errors = 0;
        for (const auto& iss : issues) {
            if (iss.is_error) errors++;
        }
        return errors;
    }
};

static int run_source(const std::string& src, bool show_disasm, bool check_only = false, bool show_tokens = false, bool emit_c = false, const std::string& compile_out = "", bool safety_only = false, const std::string& native_out = "") {
    try {
        auto tokens = lex(src);
        if (show_tokens) {
            for (const auto& t : tokens) {
                std::cout << t.line << ":" << t.col << "\t" << tok_kind_name(t.kind) << "\t" << t.text << "\n";
            }
            return 0;
        }
        Parser parser(std::move(tokens));
        auto prog = parser.parse_program();
        std::unordered_set<std::string> visited;
        load_imports(prog, g_base_dir, visited);
        if (emit_c) { std::cout << emit_c_program(prog); return 0; }
        if (!native_out.empty()) {
            std::string tmp_c = native_out + ".tmp.c";
            {
                std::ofstream out(tmp_c);
                if (!out) throw RuntimeErr("cannot write temp C file: " + tmp_c);
                out << emit_c_program(prog);
            }
            std::string cmd = "gcc -O3 -w \"" + tmp_c + "\" -o \"" + native_out + "\" -lm";
            int rc = std::system(cmd.c_str());
            if (rc != 0) {
                cmd = "clang -O3 -w \"" + tmp_c + "\" -o \"" + native_out + "\" -lm";
                rc = std::system(cmd.c_str());
            }
            std::remove(tmp_c.c_str());
            if (rc != 0) {
                std::cerr << "Native build failed (requires gcc or clang).\n";
                return 1;
            }
            std::cout << "Built native binary (-O3): " << native_out << "\n";
            return 0;
        }
        if (safety_only) {
            SafetyChecker sc;
            int errs = sc.analyze(prog);
            int warns = static_cast<int>(sc.issues.size()) - errs;
            for (const auto& iss : sc.issues) {
                std::cerr << (iss.is_error ? "Safety error" : "Warning")
                          << " (line " << iss.line << "): " << iss.msg << "\n";
            }
            std::cout << "Safety check: " << errs << " error(s), " << warns << " warning(s)\n";
            return errs > 0 ? 1 : 0;
        }
        Compiler comp;
        auto bc = comp.compile(prog, BUILTIN_NAMES);
        if (!compile_out.empty()) { save_bytecode(bc, compile_out); std::cout << "Compiled bytecode to " << compile_out << "\n"; return 0; }
        if (check_only) { std::cout << "OK: no syntax or compile errors\n"; return 0; }
        if (show_disasm) {
            disassemble(bc);
            return 0;
        }
        VM vm(bc);
        vm.run();
        return 0;
    } catch (const CompileErr& e) {
        std::cerr << "Compile error (line " << e.line << ":" << e.col << "): " << e.what() << "\n";
        return 1;
    } catch (const RuntimeErr& e) {
        std::cerr << "Runtime error (line " << e.line << "): " << e.what() << "\n";
        return 2;
    }
}

} // namespace aether

int main(int argc, char** argv) {
    bool show_disasm = false;
    bool check_only = false;
    bool show_tokens = false;
    bool emit_c = false;
    bool run_bc = false;
    bool safety_only = false;
    std::string native_out;
    std::string compile_out;
    std::string inline_code;
    std::string filename;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--disasm" || arg == "-d") {
            show_disasm = true;
        } else if (arg == "--check") {
            check_only = true;
        } else if (arg == "--tokens") {
            show_tokens = true;
        } else if (arg == "--emit-c") {
            emit_c = true;
        } else if (arg == "--safety") {
            safety_only = true;
        } else if (arg == "--build-native") {
            native_out = "aether_app";
        } else if (arg == "--compile") {
            compile_out = "out.aeb";
        } else if (arg == "-o" && i + 1 < argc) {
            if (!native_out.empty()) native_out = argv[++i];
            else compile_out = argv[++i];
        } else if (arg == "--run-bc") {
            run_bc = true;
        } else if ((arg == "-c" || arg == "--code") && i + 1 < argc) {
            inline_code = argv[++i];
        } else if (arg == "-v" || arg == "--version") {
            std::cout << "AETHER 1.9.0 (C++20 Static-Safe Native Compiler & Bytecode VM)\n";
            return 0;
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "AETHER Standalone Runtime & Bytecode VM (C++20)\n"
                      << "Usage:\n"
                      << "  aether <file.ae>          Run an AETHER source file\n"
                      << "  aether -c \"<code>\"        Run inline AETHER code\n"
                      << "  aether --disasm <file.ae> Show compiled bytecode\n"
                      << "  aether --check <file.ae>  Check syntax without running\n"
                      << "  aether --tokens <file.ae> Dump lexer tokens\n"
                      << "  aether --safety <file.ae> Run static immutability/arity/dead-code checker\n"
                      << "  aether --build-native <file.ae> [-o bin] Compile to -O3 native executable\n"
                      << "  aether --emit-c <file.ae> Emit standalone native C code\n"
                      << "  aether --compile <file.ae> [-o out.aeb] Save bytecode cache\n"
                      << "  aether --run-bc <out.aeb> Run precompiled bytecode\n"
                      << "  aether --version          Show version\n"
                      << "  aether                    Start interactive REPL\n";
            return 0;
        } else {
            filename = arg;
        }
    }

    if (!inline_code.empty()) {
        return aether::run_source(inline_code, show_disasm, check_only, show_tokens, emit_c, "", safety_only, native_out);
    }
    if (!filename.empty()) {
        if (run_bc) {
            try {
                auto bc = aether::load_bytecode(filename);
                aether::VM vm(bc);
                vm.run();
                return 0;
            } catch (const std::exception& e) {
                std::cerr << "Bytecode error: " << e.what() << "\n";
                return 2;
            }
        }
        size_t slash = filename.find_last_of("/\\");
        aether::g_base_dir = (slash == std::string::npos) ? "." : filename.substr(0, slash);
        std::ifstream f(filename);
        if (!f) {
            std::cerr << "Error: cannot open file '" << filename << "'\n";
            return 1;
        }
        std::ostringstream oss;
        oss << f.rdbuf();
        return aether::run_source(oss.str(), show_disasm, check_only, show_tokens, emit_c, compile_out, safety_only, native_out);
    }

    // Interactive REPL
    std::cout << "AETHER Standalone VM (C++20) — Type 'exit' to quit.\n";
    std::string line, buf;
    while (true) {
        std::cout << (buf.empty() ? "aether> " : "...     ") << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line == "exit" || line == "quit") break;
        if (!buf.empty()) {
            if (line.empty()) {
                aether::run_source(buf, false);
                buf.clear();
            } else {
                buf += line + "\n";
            }
        } else if (!line.empty() && line.back() == ':') {
            buf = line + "\n";
        } else if (!line.empty()) {
            aether::run_source(line, false);
        }
    }
    return 0;
}
