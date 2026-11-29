// Meow: a tiny cat-themed programming language.
// Build:  g++ -std=c++17 -O2 -pthread -o meow meow.cpp
// Run:    ./meow toys.meow      (or just ./meow for the REPL)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>
#include <pthread.h>
#include <unistd.h>

using namespace std;

// ------------------------------------------------------------------
// Errors and colors
// ------------------------------------------------------------------

struct MeowError { int line; string msg; string file; };

static bool useColor() {
    static int c = -1;
    if (c < 0) c = (isatty(2) && !getenv("NO_COLOR")) ? 1 : 0;
    return c == 1;
}
static string paint(const string& s, int r, int g, int b) {
    if (!useColor()) return s;
    return "\x1b[38;2;" + to_string(r) + ";" + to_string(g) + ";" + to_string(b) + "m" + s + "\x1b[0m";
}

// ------------------------------------------------------------------
// Lexer (indentation blocks, like Python)
// ------------------------------------------------------------------

enum TT { T_NUM, T_STR, T_ID, T_KW, T_OP, T_NL, T_IND, T_DED, T_END };
struct Tok { TT t; string s; double n = 0; int line = 0; };

static const set<string> KEYWORDS = {
    "roger", "purr", "nap", "wood", "alpha", "beta", "tung", "rizz", "in", "as",
    "break", "continue", "mew", "sniff", "true", "false", "nothing", "whiskas",
    "purina", "sheba", "sigma", "yeet", "and", "or", "not", "eat"};

static vector<Tok> lexSource(const string& src, const string& file) {
    vector<Tok> out;
    vector<int> ind{0};
    int depth = 0;
    vector<string> lines;
    {
        string cur;
        for (char ch : src) {
            if (ch == '\n') { lines.push_back(cur); cur.clear(); }
            else if (ch != '\r') cur += ch;
        }
        lines.push_back(cur);
    }
    for (size_t li = 0; li < lines.size(); li++) {
        const string& L = lines[li];
        int ln = (int)li + 1;
        size_t i = 0;
        if (depth == 0) {
            int col = 0;
            while (i < L.size() && (L[i] == ' ' || L[i] == '\t')) { col += (L[i] == '\t') ? 4 : 1; i++; }
            if (i >= L.size()) continue;
            if (L[i] == '/' && i + 1 < L.size() && L[i + 1] == '/') continue;
            if (col > ind.back()) { ind.push_back(col); out.push_back({T_IND, "", 0, ln}); }
            else {
                while (col < ind.back()) { ind.pop_back(); out.push_back({T_DED, "", 0, ln}); }
                if (col != ind.back())
                    throw MeowError{ln, "this line's indentation doesn't line up with any block above it (a tab counts as 4 spaces)", file};
            }
        }
        while (i < L.size()) {
            char c = L[i];
            if (c == ' ' || c == '\t') { i++; continue; }
            if (c == '/' && i + 1 < L.size() && L[i + 1] == '/') break;
            if (isdigit((unsigned char)c)) {
                size_t j = i;
                while (j < L.size() && isdigit((unsigned char)L[j])) j++;
                if (j + 1 < L.size() && L[j] == '.' && isdigit((unsigned char)L[j + 1])) {
                    j++;
                    while (j < L.size() && isdigit((unsigned char)L[j])) j++;
                }
                string w = L.substr(i, j - i);
                out.push_back({T_NUM, w, stod(w), ln});
                i = j;
                continue;
            }
            if (isalpha((unsigned char)c) || c == '_') {
                size_t j = i;
                while (j < L.size() && (isalnum((unsigned char)L[j]) || L[j] == '_')) j++;
                string w = L.substr(i, j - i);
                out.push_back({KEYWORDS.count(w) ? T_KW : T_ID, w, 0, ln});
                i = j;
                continue;
            }
            if (c == '"') {
                string s;
                i++;
                bool closed = false;
                while (i < L.size()) {
                    char d = L[i];
                    if (d == '"') { closed = true; i++; break; }
                    if (d == '\\' && i + 1 < L.size()) {
                        char e = L[i + 1];
                        if (e == 'n') s += '\n';
                        else if (e == 't') s += '\t';
                        else s += e;
                        i += 2;
                        continue;
                    }
                    s += d;
                    i++;
                }
                if (!closed) throw MeowError{ln, "this text never ends (it's missing a closing \")", file};
                out.push_back({T_STR, s, 0, ln});
                continue;
            }
            string two = L.substr(i, 2);
            if (two == "==" || two == "!=" || two == "<=" || two == ">=" || two == "+=" || two == "-=" ||
                two == "*=" || two == "/=") {
                out.push_back({T_OP, two, 0, ln});
                i += 2;
                continue;
            }
            if (string("+-*/%<>=()[],:.").find(c) != string::npos) {
                if (c == '(' || c == '[') depth++;
                if (c == ')' || c == ']') depth = max(0, depth - 1);
                out.push_back({T_OP, string(1, c), 0, ln});
                i++;
                continue;
            }
            throw MeowError{ln, string("I don't know what '") + c + "' is", file};
        }
        if (depth == 0) out.push_back({T_NL, "", 0, ln});
    }
    int last = (int)lines.size();
    if (depth != 0) throw MeowError{last, "a ( or [ was never closed", file};
    while (ind.size() > 1) { ind.pop_back(); out.push_back({T_DED, "", 0, last}); }
    out.push_back({T_END, "", 0, last});
    return out;
}

// ------------------------------------------------------------------
// AST
// ------------------------------------------------------------------

enum K {
    N_NUM, N_STR, N_BOOL, N_NOTHING, N_VAR, N_LIST, N_DICT, N_BIN, N_NEG, N_NOT, N_CALL, N_INDEX, N_ATTR,
    N_LET, N_ASSIGN, N_EXPR, N_MEW, N_SNIFF, N_IF, N_WHILE, N_REPEAT, N_FOREACH, N_BREAK, N_CONTINUE,
    N_RETURN, N_EXIT, N_FUNC, N_CLASS, N_SIGMA, N_EAT, N_BLOCK
};
struct Node;
using NP = shared_ptr<Node>;
struct Node {
    K k;
    int line = 0;
    string s;
    double n = 0;
    int a = 0, b = 0;
    vector<NP> c;
    vector<string> names;
};
static NP mk(K k, int line) {
    auto n = make_shared<Node>();
    n->k = k;
    n->line = line;
    return n;
}

// ------------------------------------------------------------------
// Parser
// ------------------------------------------------------------------

struct Parser {
    vector<Tok> t;
    size_t p = 0;
    string file;
    bool sawSigma = false;

    Tok& cur() { return t[p]; }
    Tok& peek(int o = 1) { return t[min(p + o, t.size() - 1)]; }
    bool isOp(const string& s) { return cur().t == T_OP && cur().s == s; }
    bool isKw(const string& s) { return cur().t == T_KW && cur().s == s; }
    [[noreturn]] void fail(const string& m, int line = -1) { throw MeowError{line < 0 ? cur().line : line, m, file}; }
    void expectOp(const string& s) {
        if (!isOp(s)) fail("I expected a '" + s + "' here");
        p++;
    }
    void expectEnd() {
        if (cur().t == T_NL) { p++; return; }
        if (cur().t == T_END || cur().t == T_DED) return;
        string what = cur().s.empty() ? "that" : "'" + cur().s + "'";
        fail("I didn't expect " + what + " here (one statement per line)");
    }

    vector<NP> parseProgram() {
        vector<NP> out;
        while (cur().t != T_END) {
            if (cur().t == T_NL) { p++; continue; }
            if (cur().t == T_IND) fail("this line is indented, but nothing above it ends with ':'");
            out.push_back(parseStatement());
        }
        return out;
    }

    NP parseBody() {
        NP b = mk(N_BLOCK, cur().line);
        if (cur().t == T_NL) {
            p++;
            if (cur().t != T_IND) fail("I expected an indented block after the ':'");
            p++;
            while (cur().t != T_DED && cur().t != T_END) {
                if (cur().t == T_NL) { p++; continue; }
                b->c.push_back(parseStatement());
            }
            if (cur().t == T_DED) p++;
        } else {
            b->c.push_back(parseStatement());
        }
        return b;
    }

    NP parseStatement() {
        int line = cur().line;
        if (cur().t == T_KW) {
            const string w = cur().s;
            if (w == "roger") return parseFunc();
            if (w == "purr") {
                p++;
                NP n = mk(N_RETURN, line);
                if (cur().t != T_NL && cur().t != T_END && cur().t != T_DED) n->c.push_back(parseExpr());
                expectEnd();
                return n;
            }
            if (w == "nap" || w == "wood" || w == "whiskas" || w == "purina") return parseLet();
            if (w == "alpha") return parseIf();
            if (w == "tung") {
                p++;
                NP n = mk(N_WHILE, line);
                n->c.push_back(parseExpr());
                expectOp(":");
                n->c.push_back(parseBody());
                return n;
            }
            if (w == "rizz") return parseRizz();
            if (w == "break" || w == "continue") {
                p++;
                expectEnd();
                return mk(w == "break" ? N_BREAK : N_CONTINUE, line);
            }
            if (w == "mew") {
                p++;
                NP n = mk(N_MEW, line);
                if (cur().t != T_NL && cur().t != T_END && cur().t != T_DED) {
                    n->c.push_back(parseExpr());
                    while (isOp(",")) { p++; n->c.push_back(parseExpr()); }
                }
                expectEnd();
                return n;
            }
            if (w == "sniff") {
                p++;
                if (cur().t != T_ID) fail("after sniff I need a name, like: sniff answer");
                NP n = mk(N_SNIFF, line);
                n->s = cur().s;
                p++;
                expectEnd();
                return n;
            }
            if (w == "sheba") return parseClass();
            if (w == "sigma") {
                p++;
                NP n = mk(N_SIGMA, line);
                if (cur().t == T_ID) { n->s = cur().s; p++; }
                else n->s = "sigma";
                if (sawSigma) fail("a Meow program can only have one sigma", line);
                sawSigma = true;
                expectOp(":");
                n->c.push_back(parseBody());
                return n;
            }
            if (w == "yeet") {
                p++;
                NP n = mk(N_EXIT, line);
                if (cur().t != T_NL && cur().t != T_END && cur().t != T_DED) n->c.push_back(parseExpr());
                expectEnd();
                return n;
            }
            if (w == "eat") {
                p++;
                if (cur().t != T_STR) fail("after eat I need a file name in quotes, like: eat \"tools.meow\"");
                NP n = mk(N_EAT, line);
                n->s = cur().s;
                p++;
                expectEnd();
                return n;
            }
            if (w != "true" && w != "false" && w != "nothing" && w != "not")
                fail("'" + w + "' can't start a line here");
        }
        NP e = parseExpr();
        static const set<string> assignOps = {"=", "+=", "-=", "*=", "/="};
        if (cur().t == T_OP && assignOps.count(cur().s)) {
            string op = cur().s;
            if (e->k != N_VAR && e->k != N_INDEX && e->k != N_ATTR) fail("you can't put a value into that");
            p++;
            NP rhs = parseExpr();
            NP n = mk(N_ASSIGN, line);
            n->c.push_back(e);
            if (op == "=") n->c.push_back(rhs);
            else {
                NP b = mk(N_BIN, line);
                b->s = op.substr(0, 1);
                b->c.push_back(e);
                b->c.push_back(rhs);
                n->c.push_back(b);
            }
            expectEnd();
            return n;
        }
        NP n = mk(N_EXPR, line);
        n->c.push_back(e);
        expectEnd();
        return n;
    }

    NP parseLet() {
        int line = cur().line;
        NP n = mk(N_LET, line);
        string w = cur().s;
        p++;
        if (w == "wood") {
            if (!isKw("nap")) fail("after wood I need nap, like: wood nap pi = 3");
            p++;
            n->b = 1;
            w = "nap";
        }
        n->a = (w == "whiskas") ? 1 : (w == "purina") ? 2 : 0;
        if (cur().t != T_ID) fail("after " + w + " I need a name");
        n->s = cur().s;
        p++;
        if (isOp("=")) {
            p++;
            n->c.push_back(parseExpr());
        } else {
            if (n->b) fail("a wood nap needs a value, like: wood nap pi = 3", line);
            n->c.push_back(mk(n->a == 1 ? N_LIST : n->a == 2 ? N_DICT : N_NOTHING, line));
        }
        expectEnd();
        return n;
    }

    NP parseIf() {
        int line = cur().line;
        p++;  // alpha
        NP n = mk(N_IF, line);
        n->c.push_back(parseExpr());
        expectOp(":");
        n->c.push_back(parseBody());
        if (isKw("beta")) {
            p++;
            if (isKw("alpha")) n->c.push_back(parseIf());
            else {
                expectOp(":");
                n->c.push_back(parseBody());
            }
        }
        return n;
    }

    NP parseRizz() {
        int line = cur().line;
        p++;
        if (cur().t == T_ID && peek().t == T_KW && peek().s == "in") {
            NP n = mk(N_FOREACH, line);
            n->s = cur().s;
            p += 2;
            n->c.push_back(parseExpr());
            expectOp(":");
            n->c.push_back(parseBody());
            return n;
        }
        NP n = mk(N_REPEAT, line);
        n->c.push_back(parseExpr());
        if (isKw("as")) {
            p++;
            if (cur().t != T_ID) fail("after 'as' I need a name");
            n->s = cur().s;
            p++;
        }
        expectOp(":");
        n->c.push_back(parseBody());
        return n;
    }

    NP parseFunc() {
        int line = cur().line;
        p++;
        if (cur().t != T_ID) fail("after roger I need a name, like: roger add(a, b):");
        NP n = mk(N_FUNC, line);
        n->s = cur().s;
        p++;
        expectOp("(");
        if (!isOp(")")) {
            while (true) {
                if (cur().t != T_ID) fail("I expected a parameter name");
                n->names.push_back(cur().s);
                p++;
                if (isOp(",")) { p++; continue; }
                break;
            }
        }
        expectOp(")");
        expectOp(":");
        n->c.push_back(parseBody());
        return n;
    }

    NP parseClass() {
        int line = cur().line;
        p++;
        if (cur().t != T_ID) fail("after sheba I need a name, like: sheba Cat:");
        NP n = mk(N_CLASS, line);
        n->s = cur().s;
        p++;
        expectOp(":");
        NP body = parseBody();
        for (auto& st : body->c) {
            if (st->k != N_LET && st->k != N_FUNC)
                fail("inside a sheba you can only use nap (fields) and roger (methods)", st->line);
            n->c.push_back(st);
        }
        return n;
    }

    // ----- expressions -----
    NP bin(const string& op, NP l, NP r, int line) {
        NP n = mk(N_BIN, line);
        n->s = op;
        n->c = {l, r};
        return n;
    }
    NP parseExpr() { return parseOr(); }
    NP parseOr() {
        NP l = parseAnd();
        while (isKw("or")) {
            int line = cur().line;
            p++;
            l = bin("or", l, parseAnd(), line);
        }
        return l;
    }
    NP parseAnd() {
        NP l = parseNot();
        while (isKw("and")) {
            int line = cur().line;
            p++;
            l = bin("and", l, parseNot(), line);
        }
        return l;
    }
    NP parseNot() {
        if (isKw("not")) {
            int line = cur().line;
            p++;
            NP n = mk(N_NOT, line);
            n->c.push_back(parseNot());
            return n;
        }
        return parseCmp();
    }
    NP parseCmp() {
        NP l = parseAdd();
        while (cur().t == T_OP && (cur().s == "==" || cur().s == "!=" || cur().s == "<" || cur().s == ">" ||
                                   cur().s == "<=" || cur().s == ">=")) {
            string op = cur().s;
            int line = cur().line;
            p++;
            l = bin(op, l, parseAdd(), line);
        }
        return l;
    }
    NP parseAdd() {
        NP l = parseMul();
        while (cur().t == T_OP && (cur().s == "+" || cur().s == "-")) {
            string op = cur().s;
            int line = cur().line;
            p++;
            l = bin(op, l, parseMul(), line);
        }
        return l;
    }
    NP parseMul() {
        NP l = parseUnary();
        while (cur().t == T_OP && (cur().s == "*" || cur().s == "/" || cur().s == "%")) {
            string op = cur().s;
            int line = cur().line;
            p++;
            l = bin(op, l, parseUnary(), line);
        }
        return l;
    }
    NP parseUnary() {
        if (isOp("-")) {
            int line = cur().line;
            p++;
            NP n = mk(N_NEG, line);
            n->c.push_back(parseUnary());
            return n;
        }
        return parsePostfix();
    }
    NP parsePostfix() {
        NP e = parsePrimary();
        while (true) {
            int line = cur().line;
            if (isOp("(")) {
                p++;
                NP n = mk(N_CALL, line);
                n->c.push_back(e);
                if (!isOp(")")) {
                    while (true) {
                        n->c.push_back(parseExpr());
                        if (isOp(",")) { p++; continue; }
                        break;
                    }
                }
                expectOp(")");
                e = n;
            } else if (isOp("[")) {
                p++;
                NP n = mk(N_INDEX, line);
                n->c.push_back(e);
                n->c.push_back(parseExpr());
                expectOp("]");
                e = n;
            } else if (isOp(".")) {
                p++;
                if (cur().t != T_ID) fail("after '.' I need a name");
                NP n = mk(N_ATTR, line);
                n->c.push_back(e);
                n->s = cur().s;
                p++;
                e = n;
            } else break;
        }
        return e;
    }
    NP parsePrimary() {
        int line = cur().line;
        Tok tk = cur();
        if (tk.t == T_NUM) { p++; NP n = mk(N_NUM, line); n->n = tk.n; return n; }
        if (tk.t == T_STR) { p++; NP n = mk(N_STR, line); n->s = tk.s; return n; }
        if (tk.t == T_ID) { p++; NP n = mk(N_VAR, line); n->s = tk.s; return n; }
        if (tk.t == T_KW) {
            if (tk.s == "true" || tk.s == "false") { p++; NP n = mk(N_BOOL, line); n->a = tk.s == "true"; return n; }
            if (tk.s == "nothing") { p++; return mk(N_NOTHING, line); }
            fail("'" + tk.s + "' can't be used inside an expression");
        }
        if (isOp("[")) {
            p++;
            NP n = mk(N_LIST, line);
            if (!isOp("]")) {
                while (true) {
                    n->c.push_back(parseExpr());
                    if (isOp(",")) { p++; continue; }
                    break;
                }
            }
            expectOp("]");
            return n;
        }
        if (isOp("(")) {
            p++;
            if (isOp(":") && peek().t == T_OP && peek().s == ")") {
                p += 2;
                return mk(N_DICT, line);
            }
            NP first = parseExpr();
            if (isOp(":")) {
                NP n = mk(N_DICT, line);
                p++;
                n->c.push_back(first);
                n->c.push_back(parseExpr());
                while (isOp(",")) {
                    p++;
                    n->c.push_back(parseExpr());
                    expectOp(":");
                    n->c.push_back(parseExpr());
                }
                expectOp(")");
                return n;
            }
            expectOp(")");
            return first;
        }
        string what = tk.t == T_NL ? "the end of the line" : tk.t == T_END ? "the end of the file" : "'" + tk.s + "'";
        fail("I expected a value here but found " + what);
    }
};

// ------------------------------------------------------------------
// Values
// ------------------------------------------------------------------

struct Env;
using EnvP = shared_ptr<Env>;
struct Value;
struct DictT;
struct Func;
struct ClassDef;
struct Instance;
struct Builtin;

struct Value {
    enum Ty { NIL, BOOL, NUM, STR, LIST, DICT, FUNC, BUILTIN, CLASS, INST, BOUND } ty = NIL;
    bool b = false;
    double n = 0;
    string s;
    shared_ptr<vector<Value>> list;
    shared_ptr<DictT> dict;
    shared_ptr<Func> fn;
    shared_ptr<ClassDef> cls;
    shared_ptr<Instance> inst;
    shared_ptr<Builtin> bi;
};

struct DictT { vector<pair<Value, Value>> items; };
struct Func { string name; vector<string> params; NP body; EnvP closure; };
struct ClassDef { string name; vector<NP> fields; map<string, shared_ptr<Func>> methods; EnvP env; };
struct Instance { shared_ptr<ClassDef> cls; map<string, Value> fields; };
struct Builtin { string name; function<Value(vector<Value>&, int)> f; };
struct Env {
    unordered_map<string, pair<Value, bool>> vars;
    EnvP parent;
    explicit Env(EnvP p = nullptr) : parent(p) {}
};

static Value mkNil() { return Value(); }
static Value mkNum(double d) { Value v; v.ty = Value::NUM; v.n = d; return v; }
static Value mkStr(const string& s) { Value v; v.ty = Value::STR; v.s = s; return v; }
static Value mkBool(bool b) { Value v; v.ty = Value::BOOL; v.b = b; return v; }
static Value mkList(vector<Value> items = {}) {
    Value v; v.ty = Value::LIST; v.list = make_shared<vector<Value>>(std::move(items)); return v;
}
static Value mkDict() { Value v; v.ty = Value::DICT; v.dict = make_shared<DictT>(); return v; }

static string fmtNum(double d) {
    if (d == floor(d) && fabs(d) < 1e19) {
        char buf[64];
        snprintf(buf, sizeof buf, "%.0f", d);
        if (string(buf) == "-0") return "0";
        return buf;
    }
    char buf[64];
    snprintf(buf, sizeof buf, "%.15g", d);
    return buf;
}

enum Flow { F_NONE, F_BREAK, F_CONTINUE, F_RETURN };
struct ExitEx { int code; };

// ------------------------------------------------------------------
// Interpreter
// ------------------------------------------------------------------

struct Interp {
    EnvP globals = make_shared<Env>();
    string curFile = "main.meow", progName, baseDir;
    NP pendingSigma;
    bool repl = false;
    int callDepth = 0, loopDepth = 0;
    Value retVal;
    set<string> imported;

    [[noreturn]] void err(int line, const string& m) {
        throw MeowError{line, m, progName.empty() ? curFile : progName};
    }

    string typeName(const Value& v) {
        switch (v.ty) {
            case Value::NIL: return "nothing";
            case Value::BOOL: return "true/false";
            case Value::NUM: return "number";
            case Value::STR: return "text";
            case Value::LIST: return "list";
            case Value::DICT: return "dict";
            case Value::FUNC: case Value::BOUND: case Value::BUILTIN: return "function";
            case Value::CLASS: return "sheba";
            case Value::INST: return v.inst->cls->name;
        }
        return "thing";
    }

    int dictFind(DictT& d, const Value& k) {
        for (size_t i = 0; i < d.items.size(); i++)
            if (eq(d.items[i].first, k)) return (int)i;
        return -1;
    }

    bool eq(const Value& a, const Value& b) {
        if (a.ty != b.ty) return false;
        switch (a.ty) {
            case Value::NIL: return true;
            case Value::BOOL: return a.b == b.b;
            case Value::NUM: return a.n == b.n;
            case Value::STR: return a.s == b.s;
            case Value::LIST:
                if (a.list->size() != b.list->size()) return false;
                for (size_t i = 0; i < a.list->size(); i++)
                    if (!eq((*a.list)[i], (*b.list)[i])) return false;
                return true;
            case Value::DICT:
                if (a.dict->items.size() != b.dict->items.size()) return false;
                for (auto& kv : a.dict->items) {
                    int f = dictFind(*b.dict, kv.first);
                    if (f < 0 || !eq(kv.second, b.dict->items[f].second)) return false;
                }
                return true;
            case Value::FUNC: return a.fn == b.fn;
            case Value::CLASS: return a.cls == b.cls;
            case Value::INST: return a.inst == b.inst;
            case Value::BOUND: return a.inst == b.inst && a.fn == b.fn;
            case Value::BUILTIN: return a.bi == b.bi;
        }
        return false;
    }

    bool truthy(const Value& v) {
        if (v.ty == Value::NIL) return false;
        if (v.ty == Value::BOOL) return v.b;
        if (v.ty == Value::NUM) return v.n != 0;
        return true;
    }

    string toStr(const Value& v, bool inner = false) {
        switch (v.ty) {
            case Value::NIL: return "nothing";
            case Value::BOOL: return v.b ? "true" : "false";
            case Value::NUM: return fmtNum(v.n);
            case Value::STR: return inner ? "\"" + v.s + "\"" : v.s;
            case Value::LIST: {
                string r = "[";
                for (size_t i = 0; i < v.list->size(); i++) {
                    if (i) r += ", ";
                    r += toStr((*v.list)[i], true);
                }
                return r + "]";
            }
            case Value::DICT: {
                if (v.dict->items.empty()) return "(:)";
                string r = "(";
                for (size_t i = 0; i < v.dict->items.size(); i++) {
                    if (i) r += ", ";
                    r += toStr(v.dict->items[i].first, true) + ": " + toStr(v.dict->items[i].second, true);
                }
                return r + ")";
            }
            case Value::FUNC: case Value::BOUND: return "<roger " + v.fn->name + ">";
            case Value::BUILTIN: return "<built-in " + v.bi->name + ">";
            case Value::CLASS: return "<sheba " + v.cls->name + ">";
            case Value::INST: return "<" + v.inst->cls->name + ">";
        }
        return "?";
    }

    // ----- environments -----
    Value* find(EnvP e, const string& k, bool* isConst = nullptr) {
        for (Env* x = e.get(); x; x = x->parent.get()) {
            auto it = x->vars.find(k);
            if (it != x->vars.end()) {
                if (isConst) *isConst = it->second.second;
                return &it->second.first;
            }
        }
        return nullptr;
    }

    void define(EnvP e, const string& name, const Value& v, bool isConst, int line) {
        auto it = e->vars.find(name);
        if (it != e->vars.end() && it->second.second) err(line, name + " is a wood nap, it can't change");
        e->vars[name] = {v, isConst};
    }

    // ----- helpers -----
    long toIndex(const Value& i, size_t size, int line) {
        if (i.ty != Value::NUM || i.n != floor(i.n)) err(line, "a position has to be a whole number");
        long k = (long)i.n;
        if (k < 0) k += (long)size;
        if (k < 0 || k >= (long)size)
            err(line, "position " + fmtNum(i.n) + " is outside (it only has " + to_string(size) + (size == 1 ? " thing)" : " things)"));
        return k;
    }

    Value getIndex(const Value& o, const Value& i, int line) {
        if (o.ty == Value::LIST) return (*o.list)[toIndex(i, o.list->size(), line)];
        if (o.ty == Value::STR) return mkStr(string(1, o.s[toIndex(i, o.s.size(), line)]));
        if (o.ty == Value::DICT) {
            int f = dictFind(*o.dict, i);
            if (f < 0) err(line, "there's no key " + toStr(i, true) + " in this dict");
            return o.dict->items[f].second;
        }
        err(line, "you can't use [ ] on a " + typeName(o));
    }

    void setIndex(const Value& o, const Value& i, const Value& v, int line) {
        if (o.ty == Value::LIST) { (*o.list)[toIndex(i, o.list->size(), line)] = v; return; }
        if (o.ty == Value::DICT) {
            int f = dictFind(*o.dict, i);
            if (f < 0) o.dict->items.push_back({i, v});
            else o.dict->items[f].second = v;
            return;
        }
        err(line, "you can't put things into a " + typeName(o) + " with [ ]");
    }

    Value binop(const string& op, const Value& a, const Value& b, int line) {
        if (op == "==") return mkBool(eq(a, b));
        if (op == "!=") return mkBool(!eq(a, b));
        if (op == "<" || op == ">" || op == "<=" || op == ">=") {
            int c;
            if (a.ty == Value::NUM && b.ty == Value::NUM) c = a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
            else if (a.ty == Value::STR && b.ty == Value::STR) c = a.s < b.s ? -1 : a.s > b.s ? 1 : 0;
            else err(line, "you can't compare a " + typeName(a) + " with a " + typeName(b));
            if (op == "<") return mkBool(c < 0);
            if (op == ">") return mkBool(c > 0);
            if (op == "<=") return mkBool(c <= 0);
            return mkBool(c >= 0);
        }
        if (op == "+") {
            if (a.ty == Value::NUM && b.ty == Value::NUM) return mkNum(a.n + b.n);
            if (a.ty == Value::STR || b.ty == Value::STR) return mkStr(toStr(a) + toStr(b));
            if (a.ty == Value::LIST && b.ty == Value::LIST) {
                vector<Value> r = *a.list;
                r.insert(r.end(), b.list->begin(), b.list->end());
                return mkList(r);
            }
            err(line, "you tried to add a " + typeName(b) + " to a " + typeName(a));
        }
        if (a.ty != Value::NUM || b.ty != Value::NUM) {
            if (op == "-") err(line, "you tried to subtract a " + typeName(b) + " from a " + typeName(a));
            if (op == "*") err(line, "you tried to multiply a " + typeName(a) + " by a " + typeName(b));
            if (op == "/") err(line, "you tried to divide a " + typeName(a) + " by a " + typeName(b));
            err(line, "you tried to use % on a " + typeName(a) + " and a " + typeName(b));
        }
        if (op == "-") return mkNum(a.n - b.n);
        if (op == "*") return mkNum(a.n * b.n);
        if (op == "/") {
            if (b.n == 0) err(line, "you can't divide by zero, even a cat knows that");
            return mkNum(a.n / b.n);
        }
        if (op == "%") {
            if (b.n == 0) err(line, "you can't mod by zero");
            return mkNum(fmod(a.n, b.n));
        }
        err(line, "I don't know the operator " + op);
    }

    // ----- calls -----
    Value callFunc(shared_ptr<Func> f, vector<Value>& args, shared_ptr<Instance> self, int line) {
        if (args.size() != f->params.size())
            err(line, "roger " + f->name + " wants " + to_string(f->params.size()) + " thing(s) but got " +
                          to_string(args.size()));
        if (callDepth > 4000) err(line, "roger " + f->name + " keeps calling itself and never stops");
        struct Guard {
            Interp* me; int savedLoop;
            Guard(Interp* m) : me(m), savedLoop(m->loopDepth) { me->callDepth++; me->loopDepth = 0; }
            ~Guard() { me->callDepth--; me->loopDepth = savedLoop; }
        } guard(this);
        EnvP e = make_shared<Env>(f->closure);
        if (self) {
            Value sv; sv.ty = Value::INST; sv.inst = self;
            e->vars["self"] = {sv, false};
        }
        for (size_t i = 0; i < args.size(); i++) e->vars[f->params[i]] = {args[i], false};
        Flow fl = exec(f->body, e);
        if (fl == F_RETURN) {
            Value r = std::move(retVal);
            retVal = Value();
            return r;
        }
        return mkNil();
    }

    Value callValue(const Value& f, vector<Value>& args, int line) {
        if (f.ty == Value::FUNC) return callFunc(f.fn, args, nullptr, line);
        if (f.ty == Value::BOUND) return callFunc(f.fn, args, f.inst, line);
        if (f.ty == Value::BUILTIN) return f.bi->f(args, line);
        if (f.ty == Value::CLASS) {
            auto inst = make_shared<Instance>();
            inst->cls = f.cls;
            EnvP ce = make_shared<Env>(f.cls->env);
            for (auto& fn : f.cls->fields) inst->fields[fn->s] = eval(fn->c[0], ce);
            auto it = f.cls->methods.find("init");
            if (it != f.cls->methods.end()) callFunc(it->second, args, inst, line);
            else if (!args.empty())
                err(line, "sheba " + f.cls->name + " has no roger init, so it can't take things in ()");
            Value v; v.ty = Value::INST; v.inst = inst;
            return v;
        }
        err(line, "a " + typeName(f) + " isn't something you can call");
    }

    // ----- expressions -----
    Value eval(const NP& n, EnvP env) {
        switch (n->k) {
            case N_NUM: return mkNum(n->n);
            case N_STR: return mkStr(n->s);
            case N_BOOL: return mkBool(n->a);
            case N_NOTHING: return mkNil();
            case N_VAR: {
                Value* v = find(env, n->s);
                if (!v) err(n->line, "I don't know anything called '" + n->s + "' (did you nap it first?)");
                return *v;
            }
            case N_LIST: {
                vector<Value> items;
                for (auto& c : n->c) items.push_back(eval(c, env));
                return mkList(items);
            }
            case N_DICT: {
                Value d = mkDict();
                for (size_t i = 0; i + 1 < n->c.size(); i += 2) {
                    Value k = eval(n->c[i], env), v = eval(n->c[i + 1], env);
                    int f = dictFind(*d.dict, k);
                    if (f < 0) d.dict->items.push_back({k, v});
                    else d.dict->items[f].second = v;
                }
                return d;
            }
            case N_NEG: {
                Value v = eval(n->c[0], env);
                if (v.ty != Value::NUM) err(n->line, "you can't put a minus in front of a " + typeName(v));
                return mkNum(-v.n);
            }
            case N_NOT: return mkBool(!truthy(eval(n->c[0], env)));
            case N_BIN: {
                if (n->s == "and") {
                    Value l = eval(n->c[0], env);
                    return truthy(l) ? eval(n->c[1], env) : l;
                }
                if (n->s == "or") {
                    Value l = eval(n->c[0], env);
                    return truthy(l) ? l : eval(n->c[1], env);
                }
                Value l = eval(n->c[0], env), r = eval(n->c[1], env);
                return binop(n->s, l, r, n->line);
            }
            case N_CALL: {
                Value f = eval(n->c[0], env);
                vector<Value> args;
                for (size_t i = 1; i < n->c.size(); i++) args.push_back(eval(n->c[i], env));
                return callValue(f, args, n->line);
            }
            case N_INDEX: {
                Value o = eval(n->c[0], env), i = eval(n->c[1], env);
                return getIndex(o, i, n->line);
            }
            case N_ATTR: {
                Value o = eval(n->c[0], env);
                if (o.ty != Value::INST) err(n->line, "a " + typeName(o) + " has no '" + n->s + "'");
                auto it = o.inst->fields.find(n->s);
                if (it != o.inst->fields.end()) return it->second;
                auto m = o.inst->cls->methods.find(n->s);
                if (m != o.inst->cls->methods.end()) {
                    Value b; b.ty = Value::BOUND; b.fn = m->second; b.inst = o.inst;
                    return b;
                }
                err(n->line, o.inst->cls->name + " has no '" + n->s + "'");
            }
            default: err(n->line, "internal error: that isn't an expression");
        }
    }

    // ----- statements -----
    struct LoopGuard {
        Interp* me;
        explicit LoopGuard(Interp* m) : me(m) { me->loopDepth++; }
        ~LoopGuard() { me->loopDepth--; }
    };

    Flow exec(const NP& n, EnvP env) {
        switch (n->k) {
            case N_BLOCK:
                for (auto& s : n->c) {
                    Flow f = exec(s, env);
                    if (f != F_NONE) return f;
                }
                return F_NONE;
            case N_EXPR: eval(n->c[0], env); return F_NONE;
            case N_LET: {
                Value v = eval(n->c[0], env);
                if (n->a == 1 && v.ty != Value::LIST) err(n->line, "whiskas needs a list, like [1, 2, 3]");
                if (n->a == 2 && v.ty != Value::DICT) err(n->line, "purina needs a dict, like (\"a\": 1)");
                define(env, n->s, v, n->b == 1, n->line);
                return F_NONE;
            }
            case N_ASSIGN: {
                NP t = n->c[0];
                Value v = eval(n->c[1], env);
                if (t->k == N_VAR) {
                    bool cst = false;
                    Value* slot = find(env, t->s, &cst);
                    if (!slot) err(n->line, "I don't know '" + t->s + "' yet. Make it first with: nap " + t->s + " = ...");
                    if (cst) err(n->line, t->s + " is a wood nap, it can't change");
                    *slot = v;
                } else if (t->k == N_INDEX) {
                    Value o = eval(t->c[0], env), i = eval(t->c[1], env);
                    setIndex(o, i, v, n->line);
                } else {
                    Value o = eval(t->c[0], env);
                    if (o.ty != Value::INST) err(n->line, "only a sheba can have things like ." + t->s);
                    o.inst->fields[t->s] = v;
                }
                return F_NONE;
            }
            case N_MEW: {
                string out;
                for (size_t i = 0; i < n->c.size(); i++) {
                    if (i) out += " ";
                    out += toStr(eval(n->c[i], env));
                }
                cout << out << "\n";
                return F_NONE;
            }
            case N_SNIFF: {
                string line;
                Value v;
                if (getline(cin, line)) {
                    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                    char* end = nullptr;
                    double d = strtod(line.c_str(), &end);
                    if (!line.empty() && *end == 0) v = mkNum(d);
                    else v = mkStr(line);
                }
                Value* slot = find(env, n->s);
                if (slot) *slot = v;
                else env->vars[n->s] = {v, false};
                return F_NONE;
            }
            case N_IF:
                if (truthy(eval(n->c[0], env))) return exec(n->c[1], env);
                if (n->c.size() > 2) return exec(n->c[2], env);
                return F_NONE;
            case N_WHILE: {
                LoopGuard g(this);
                while (truthy(eval(n->c[0], env))) {
                    Flow f = exec(n->c[1], env);
                    if (f == F_BREAK) break;
                    if (f == F_RETURN) return f;
                }
                return F_NONE;
            }
            case N_REPEAT: {
                Value c = eval(n->c[0], env);
                if (c.ty != Value::NUM) err(n->line, "rizz needs a number of times, but got a " + typeName(c));
                long count = (long)c.n;
                LoopGuard g(this);
                for (long i = 0; i < count; i++) {
                    if (!n->s.empty()) env->vars[n->s] = {mkNum((double)i), false};
                    Flow f = exec(n->c[1], env);
                    if (f == F_BREAK) break;
                    if (f == F_RETURN) return f;
                }
                return F_NONE;
            }
            case N_FOREACH: {
                Value it = eval(n->c[0], env);
                LoopGuard g(this);
                if (it.ty == Value::LIST) {
                    for (size_t i = 0; i < it.list->size(); i++) {
                        env->vars[n->s] = {(*it.list)[i], false};
                        { Flow f = exec(n->c[1], env); if (f == F_BREAK) break; if (f == F_RETURN) return f; }
                    }
                } else if (it.ty == Value::STR) {
                    for (size_t i = 0; i < it.s.size(); i++) {
                        env->vars[n->s] = {mkStr(string(1, it.s[i])), false};
                        { Flow f = exec(n->c[1], env); if (f == F_BREAK) break; if (f == F_RETURN) return f; }
                    }
                } else if (it.ty == Value::DICT) {
                    vector<Value> keys;
                    for (auto& kv : it.dict->items) keys.push_back(kv.first);
                    for (auto& k : keys) {
                        env->vars[n->s] = {k, false};
                        { Flow f = exec(n->c[1], env); if (f == F_BREAK) break; if (f == F_RETURN) return f; }
                    }
                } else err(n->line, "you can't rizz through a " + typeName(it));
                return F_NONE;
            }
            case N_BREAK:
                if (loopDepth == 0) err(n->line, "break only works inside a loop");
                return F_BREAK;
            case N_CONTINUE:
                if (loopDepth == 0) err(n->line, "continue only works inside a loop");
                return F_CONTINUE;
            case N_RETURN:
                if (callDepth == 0) err(n->line, "purr only works inside a roger");
                retVal = n->c.empty() ? mkNil() : eval(n->c[0], env);
                return F_RETURN;
            case N_EXIT: {
                int code = 0;
                if (!n->c.empty()) {
                    Value v = eval(n->c[0], env);
                    if (v.ty == Value::NUM) code = (int)v.n;
                }
                throw ExitEx{code};
            }
            case N_FUNC: {
                auto f = make_shared<Func>();
                f->name = n->s;
                f->params = n->names;
                f->body = n->c[0];
                f->closure = env;
                Value v; v.ty = Value::FUNC; v.fn = f;
                define(env, n->s, v, false, n->line);
                return F_NONE;
            }
            case N_CLASS: {
                auto cd = make_shared<ClassDef>();
                cd->name = n->s;
                cd->env = env;
                for (auto& st : n->c) {
                    if (st->k == N_LET) cd->fields.push_back(st);
                    else {
                        auto f = make_shared<Func>();
                        f->name = st->s;
                        f->params = st->names;
                        f->body = st->c[0];
                        f->closure = env;
                        cd->methods[st->s] = f;
                    }
                }
                Value v; v.ty = Value::CLASS; v.cls = cd;
                define(env, n->s, v, false, n->line);
                return F_NONE;
            }
            case N_SIGMA:
                pendingSigma = n;
                return F_NONE;
            case N_EAT: doImport(n); return F_NONE;
            default: err(n->line, "internal error: that isn't a statement");
        }
    }

    // ----- running programs -----
    void doImport(const NP& n) {
        string path = n->s;
        if (!path.empty() && path[0] != '/' && !baseDir.empty()) path = baseDir + "/" + path;
        if (imported.count(path)) return;
        imported.insert(path);
        ifstream f(path);
        if (!f) err(n->line, "I can't find the file \"" + n->s + "\" to eat");
        stringstream ss;
        ss << f.rdbuf();
        string savedFile = curFile;
        NP savedSigma = pendingSigma;
        curFile = n->s;
        vector<Tok> toks = lexSource(ss.str(), curFile);
        Parser ps;
        ps.t = toks;
        ps.file = curFile;
        for (auto& st : ps.parseProgram()) exec(st, globals);
        pendingSigma = savedSigma;
        curFile = savedFile;
    }

    void runSource(const string& src, const string& file, bool isRepl) {
        curFile = file;
        repl = isRepl;
        vector<Tok> toks = lexSource(src, file);
        Parser ps;
        ps.t = toks;
        ps.file = file;
        vector<NP> prog = ps.parseProgram();
        for (auto& st : prog) {
            if (isRepl && st->k == N_EXPR) {
                Value v = eval(st->c[0], globals);
                if (v.ty != Value::NIL) cout << toStr(v, true) << "\n";
            } else exec(st, globals);
        }
        if (pendingSigma) {
            NP s = pendingSigma;
            pendingSigma = nullptr;
            progName = s->s;
            EnvP e = make_shared<Env>(globals);
            exec(s->c[0], e);
            if (isRepl) progName.clear();
        }
    }

    // ----- built-in functions -----
    void reg(const string& name, function<Value(vector<Value>&, int)> f) {
        auto b = make_shared<Builtin>();
        b->name = name;
        b->f = f;
        Value v; v.ty = Value::BUILTIN; v.bi = b;
        globals->vars[name] = {v, false};
    }
    void need(vector<Value>& a, size_t cnt, const string& name, int line) {
        if (a.size() != cnt) err(line, name + " wants " + to_string(cnt) + " thing(s) but got " + to_string(a.size()));
    }
    double needNum(const Value& v, const string& name, int line) {
        if (v.ty != Value::NUM) err(line, name + " needs a number, but got a " + typeName(v));
        return v.n;
    }

    void setupBuiltins() {
        reg("len", [this](vector<Value>& a, int line) {
            need(a, 1, "len", line);
            if (a[0].ty == Value::LIST) return mkNum((double)a[0].list->size());
            if (a[0].ty == Value::STR) return mkNum((double)a[0].s.size());
            if (a[0].ty == Value::DICT) return mkNum((double)a[0].dict->items.size());
            err(line, "len can't measure a " + typeName(a[0]));
        });
        reg("push", [this](vector<Value>& a, int line) {
            need(a, 2, "push", line);
            if (a[0].ty != Value::LIST) err(line, "push needs a list first");
            a[0].list->push_back(a[1]);
            return mkNil();
        });
        reg("pop", [this](vector<Value>& a, int line) {
            need(a, 1, "pop", line);
            if (a[0].ty != Value::LIST) err(line, "pop needs a list");
            if (a[0].list->empty()) err(line, "you can't pop from an empty list");
            Value v = a[0].list->back();
            a[0].list->pop_back();
            return v;
        });
        reg("keys", [this](vector<Value>& a, int line) {
            need(a, 1, "keys", line);
            if (a[0].ty != Value::DICT) err(line, "keys needs a dict");
            vector<Value> r;
            for (auto& kv : a[0].dict->items) r.push_back(kv.first);
            return mkList(r);
        });
        reg("values", [this](vector<Value>& a, int line) {
            need(a, 1, "values", line);
            if (a[0].ty != Value::DICT) err(line, "values needs a dict");
            vector<Value> r;
            for (auto& kv : a[0].dict->items) r.push_back(kv.second);
            return mkList(r);
        });
        reg("has", [this](vector<Value>& a, int line) {
            need(a, 2, "has", line);
            if (a[0].ty == Value::DICT) return mkBool(dictFind(*a[0].dict, a[1]) >= 0);
            if (a[0].ty == Value::LIST) {
                for (auto& x : *a[0].list) if (eq(x, a[1])) return mkBool(true);
                return mkBool(false);
            }
            if (a[0].ty == Value::STR && a[1].ty == Value::STR) return mkBool(a[0].s.find(a[1].s) != string::npos);
            err(line, "has needs a list, dict or text first");
        });
        reg("str", [this](vector<Value>& a, int line) {
            need(a, 1, "str", line);
            return mkStr(toStr(a[0]));
        });
        reg("num", [this](vector<Value>& a, int line) {
            need(a, 1, "num", line);
            if (a[0].ty == Value::NUM) return a[0];
            if (a[0].ty == Value::STR) {
                char* end = nullptr;
                double d = strtod(a[0].s.c_str(), &end);
                if (!a[0].s.empty() && *end == 0) return mkNum(d);
                err(line, "\"" + a[0].s + "\" doesn't look like a number");
            }
            err(line, "num can't turn a " + typeName(a[0]) + " into a number");
        });
        reg("type", [this](vector<Value>& a, int line) {
            need(a, 1, "type", line);
            return mkStr(typeName(a[0]));
        });
        reg("range", [this](vector<Value>& a, int line) {
            if (a.size() != 1 && a.size() != 2) err(line, "range wants 1 or 2 numbers");
            long lo = 0, hi;
            if (a.size() == 1) hi = (long)needNum(a[0], "range", line);
            else { lo = (long)needNum(a[0], "range", line); hi = (long)needNum(a[1], "range", line); }
            vector<Value> r;
            for (long i = lo; i < hi; i++) r.push_back(mkNum((double)i));
            return mkList(r);
        });
        reg("abs", [this](vector<Value>& a, int line) { need(a, 1, "abs", line); return mkNum(fabs(needNum(a[0], "abs", line))); });
        reg("floor", [this](vector<Value>& a, int line) { need(a, 1, "floor", line); return mkNum(floor(needNum(a[0], "floor", line))); });
        reg("round", [this](vector<Value>& a, int line) { need(a, 1, "round", line); return mkNum(round(needNum(a[0], "round", line))); });
        reg("sqrt", [this](vector<Value>& a, int line) {
            need(a, 1, "sqrt", line);
            double d = needNum(a[0], "sqrt", line);
            if (d < 0) err(line, "you can't take the square root of a negative number");
            return mkNum(sqrt(d));
        });
        reg("upper", [this](vector<Value>& a, int line) {
            need(a, 1, "upper", line);
            if (a[0].ty != Value::STR) err(line, "upper needs text");
            string s = a[0].s;
            for (auto& c : s) c = (char)toupper((unsigned char)c);
            return mkStr(s);
        });
        reg("lower", [this](vector<Value>& a, int line) {
            need(a, 1, "lower", line);
            if (a[0].ty != Value::STR) err(line, "lower needs text");
            string s = a[0].s;
            for (auto& c : s) c = (char)tolower((unsigned char)c);
            return mkStr(s);
        });
        reg("rand", [this](vector<Value>& a, int line) {
            need(a, 1, "rand", line);
            long n = (long)needNum(a[0], "rand", line);
            if (n <= 0) err(line, "rand needs a number bigger than 0");
            return mkNum((double)(rand() % n));
        });
        reg("sahur", [](vector<Value>&, int) { return mkNum((double)time(nullptr)); });
    }
};

// ------------------------------------------------------------------
// Main: run a file, or start the REPL
// ------------------------------------------------------------------

static void printError(const MeowError& e) {
    cerr << paint("hiss!", 255, 107, 107) << " " << paint(e.file, 216, 196, 255) << ", line "
         << paint(to_string(e.line), 255, 200, 87) << ": " << e.msg << "\n";
}

struct Args { int argc; char** argv; int rc; };

static void* realMain(void* p) {
    Args* a = (Args*)p;
    srand((unsigned)time(nullptr));
    Interp in;
    in.setupBuiltins();

    if (a->argc >= 2 && string(a->argv[1]) == "--version") {
        cout << "Meow 0.1 (purr)\n";
        a->rc = 0;
        return nullptr;
    }

    if (a->argc >= 2) {
        string path = a->argv[1];
        ifstream f(path);
        if (!f) {
            cerr << paint("hiss!", 255, 107, 107) << " I can't find the file " << path << "\n";
            a->rc = 1;
            return nullptr;
        }
        stringstream ss;
        ss << f.rdbuf();
        size_t slash = path.find_last_of('/');
        in.baseDir = slash == string::npos ? "" : path.substr(0, slash);
        string name = slash == string::npos ? path : path.substr(slash + 1);
        try {
            in.runSource(ss.str(), name, false);
        } catch (MeowError& e) {
            cout.flush();
            printError(e);
            a->rc = 1;
        } catch (ExitEx& e) {
            a->rc = e.code;
        }
        cout.flush();
        return nullptr;
    }

    // REPL
    cout << "Meow 0.1. Type yeet to leave.\n";
    string line;
    while (true) {
        cout << paint("meow> ", 177, 132, 255) << flush;
        if (!getline(cin, line)) break;
        string src = line + "\n";
        auto trimmed = [](const string& s) {
            size_t e = s.find_last_not_of(" \t\r");
            return e == string::npos ? string() : s.substr(0, e + 1);
        };
        if (!trimmed(line).empty() && trimmed(line).back() == ':') {
            while (true) {
                cout << "..... " << flush;
                string more;
                if (!getline(cin, more) || trimmed(more).empty()) break;
                src += more + "\n";
            }
        }
        try {
            in.runSource(src, "meow", true);
        } catch (MeowError& e) {
            printError(e);
        } catch (ExitEx&) {
            break;
        } catch (...) {
            cerr << "hiss! that doesn't work out here\n";
        }
        in.pendingSigma = nullptr;
    }
    return nullptr;
}

int main(int argc, char** argv) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256UL * 1024 * 1024);
    pthread_t th;
    Args a{argc, argv, 0};
    if (pthread_create(&th, &attr, realMain, &a) != 0) realMain(&a);
    else pthread_join(th, nullptr);
    return a.rc;
}
