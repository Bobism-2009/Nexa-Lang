#pragma once
// C files in a Nexa program: #include "lib.c", or a C header #include "lib.h".
//
// The generated program is C++, and C is not C++: malloc's result without a
// cast, restrict, designated initializers in any order, a parameter called
// "new" -- all C, all errors to a C++ compiler. And C++ mangles the names it
// calls, so a C function declared in a header the program includes was linked
// as add(int, int) and never found.
//
// So a C file's code is compiled by the C compiler, into an object linked into
// the program, and the C++ side sees only its declarations, under extern "C":
// its types, macros, prototypes and globals, with the function bodies (and what
// is private to the file) left out. That is the "view" this file makes.
//
// A header with function bodies of its own (static inline helpers) has them
// compiled as C as well: each static function is given a symbol of its own name
// (__nexa_c_<file>_<name>), so two headers with the same helper, or a helper
// named like a libc function, do not collide.

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace nexa {
namespace cinterop {

inline bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

inline std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// The text with its comments made spaces (newlines kept), so every offset into it
// is the same offset into the original.
inline std::string blankComments(const std::string& s) {
    std::string o = s;
    const size_t n = s.size();
    size_t i = 0;
    while (i < n) {
        const char c = s[i];
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && s[j] != c && s[j] != '\n') j += s[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            while (i < n && s[i] != '\n') {
                // A line comment ending in a backslash goes on to the next line.
                if (s[i] == '\\' && i + 1 < n && s[i + 1] == '\n') { o[i] = ' '; i += 2; continue; }
                o[i++] = ' ';
            }
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            const size_t e = s.find("*/", i + 2);
            const size_t end = e == std::string::npos ? n : e + 2;
            for (size_t k = i; k < end; k++) if (o[k] != '\n') o[k] = ' ';
            i = end;
            continue;
        }
        ++i;
    }
    return o;
}

// Whole words of code (outside strings and directives), each handed to f with its offset.
template <class F>
inline void forEachWord(const std::string& code, F f) {
    const size_t n = code.size();
    size_t i = 0;
    bool lineStart = true;
    while (i < n) {
        const char c = code[i];
        if (c == '\n') { lineStart = true; ++i; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '#' && lineStart) {
            while (i < n && code[i] != '\n') i += (code[i] == '\\' && i + 1 < n) ? 2 : 1;
            continue;
        }
        lineStart = false;
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && code[j] != c && code[j] != '\n') j += code[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (identChar(c) && !std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < n && identChar(code[j])) ++j;
            f(code.substr(i, j - i), i);
            i = j;
            continue;
        }
        ++i;
    }
}

// Whether a header is C++ rather than C: anything C does not have.
inline bool looksLikeCpp(const std::string& text) {
    const std::string code = blankComments(text);
    static const char* const words[] = {"class", "template", "namespace", "virtual", "operator", "nullptr",
                                        "constexpr", "typename", "decltype", "noexcept", "static_cast",
                                        "reinterpret_cast", "const_cast", "dynamic_cast", "using", nullptr};
    bool cpp = false;
    forEachWord(code, [&](const std::string& w, size_t) {
        for (int k = 0; words[k]; k++) if (w == words[k]) cpp = true;
    });
    if (cpp) return true;
    // :: outside strings and directives; <vector>-style includes (no .h).
    size_t i = 0;
    bool lineStart = true;
    const size_t n = code.size();
    while (i < n) {
        const char c = code[i];
        if (c == '\n') { lineStart = true; ++i; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (c == '#' && lineStart) {
            size_t e = code.find('\n', i);
            if (e == std::string::npos) e = n;
            const std::string line = code.substr(i, e - i);
            const size_t inc = line.find("include");
            const size_t lt = line.find('<');
            const size_t gt = line.find('>');
            if (inc != std::string::npos && lt != std::string::npos && gt != std::string::npos && gt > lt &&
                line.substr(lt, gt - lt).find('.') == std::string::npos) {
                return true;
            }
            i = e;
            continue;
        }
        lineStart = false;
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && code[j] != c && code[j] != '\n') j += code[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (c == ':' && i + 1 < n && code[i + 1] == ':') return true;
        ++i;
    }
    return false;
}

inline bool hasWord(const std::string& s, const char* w) {
    bool found = false;
    forEachWord(s, [&](const std::string& x, size_t) { if (x == w) found = true; });
    return found;
}

// s with the listed words made spaces.
inline std::string blankWords(std::string s, std::initializer_list<const char*> ws) {
    std::vector<std::pair<size_t, size_t>> hits;
    forEachWord(s, [&](const std::string& x, size_t at) {
        for (const char* w : ws) if (x == w) hits.emplace_back(at, x.size());
    });
    for (const auto& h : hits) for (size_t k = 0; k < h.second; k++) s[h.first + k] = ' ';
    return s;
}

// Words that are names in C and keywords in C++: a parameter called "new", a field
// called "this". Renamed in what C++ sees (the layout is the same).
inline std::string renameCppKeywords(std::string s) {
    static const char* const kw[] = {"new", "delete", "this", "private", "public", "protected", "friend",
                                     "throw", "try", "catch", "explicit", "mutable", "export", "and", "or",
                                     "not", "xor", "bitand", "bitor", "compl", "and_eq", "or_eq", "xor_eq",
                                     "not_eq", "concept", "requires", "co_await", "co_yield", "co_return",
                                     "consteval", "constinit", "char8_t", nullptr};
    std::vector<size_t> ends;
    forEachWord(s, [&](const std::string& x, size_t at) {
        for (int k = 0; kw[k]; k++) if (x == kw[k]) ends.push_back(at + x.size());
    });
    for (size_t k = ends.size(); k-- > 0;) s.insert(ends[k], "_");
    return s;
}

// Offset of the first c in s outside (), [], {} and strings; npos if none.
inline size_t topLevelFind(const std::string& s, char c) {
    int depth = 0;
    for (size_t i = 0; i < s.size(); i++) {
        const char x = s[i];
        if (x == '"' || x == '\'') {
            size_t j = i + 1;
            while (j < s.size() && s[j] != x) j += s[j] == '\\' ? 2 : 1;
            i = j;
            continue;
        }
        if (x == '(' || x == '[' || x == '{') depth++;
        else if (x == ')' || x == ']' || x == '}') depth--;
        else if (x == c && depth == 0) return i;
    }
    return std::string::npos;
}

// A function's name in a declaration head ("static int sq(int x)"), with the offset
// just past the ')' closing its parameters. The '(' of __attribute__((...)) and the
// like is not the parameter list's.
inline bool functionName(const std::string& h, std::string& name, size_t& paramsEnd) {
    size_t i = 0;
    while ((i = h.find('(', i)) != std::string::npos) {
        size_t e = i;
        while (e > 0 && (h[e - 1] == ' ' || h[e - 1] == '\t' || h[e - 1] == '\n' || h[e - 1] == '\r')) --e;
        size_t b = e;
        while (b > 0 && identChar(h[b - 1])) --b;
        const std::string w = h.substr(b, e - b);
        int depth = 0;
        size_t close = i;
        for (; close < h.size(); close++) {
            if (h[close] == '(') depth++;
            else if (h[close] == ')' && --depth == 0) break;
        }
        if (close >= h.size()) return false;
        if (w.empty() || w == "__attribute__" || w == "__declspec" || w == "__asm__" || w == "asm" ||
            w == "__attribute" || std::isdigit(static_cast<unsigned char>(w[0]))) {
            if (w.empty()) return false;  // int (*f)(int): not a plain function
            i = close + 1;
            continue;
        }
        name = w;
        paramsEnd = close + 1;
        return true;
    }
    return false;
}

inline std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

inline std::string firstWord(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = b;
    while (e < s.size() && identChar(s[e])) ++e;
    return s.substr(b, e - b);
}

struct Unit {
    std::string path;  // the C file to compile, or (with text) the file the text came from
    std::string text;  // what to compile instead of path, when it had to change
};

struct View {
    std::string hoist;  // #include <...> lines, put before extern "C"
    std::string raw;    // headers made for C++ (#include "..."), also before extern "C"
    std::string decl;   // what goes inside extern "C"
    std::vector<Unit> units;
    std::string mainHead;  // a .c file's own main ("int main(void)"), left out of decl
};

inline std::string symbolPrefix(const std::string& path) {
    std::string stem = std::filesystem::path(path).stem().string(), o = "__nexa_c_";
    for (char c : stem) o += identChar(c) ? c : '_';
    return o + "_";
}

// The view of one C file. header: a .h, whose static functions are made callable;
// in a .c a static function is private and stays out of the view. seen: files
// already viewed, so a header two files include is declared once.
inline void buildView(const std::string& path, bool header, std::set<std::string>& seen, View& v) {
    if (!seen.insert(path).second) return;
    const std::string src = readFile(path);
    const std::string code = blankComments(src);
    const std::string dir = std::filesystem::path(path).parent_path().generic_string();
    const std::string prefix = symbolPrefix(path);
    // Edits to the header's own text for its C compile: offsets into src, applied last.
    std::vector<std::pair<size_t, size_t>> blanks;          // (at, length)
    std::vector<std::pair<size_t, std::string>> inserts;    // (at, text)
    bool bodies = false;
    std::string decl = "// " + std::filesystem::path(path).filename().string() + "\n";

    auto staticWords = [&](size_t from, size_t to) {
        forEachWord(code.substr(from, to - from), [&](const std::string& w, size_t at) {
            if (w == "static" || w == "inline" || w == "__inline" || w == "__inline__" || w == "__forceinline") {
                blanks.emplace_back(from + at, w.size());
            }
        });
    };
    // A function, declared or defined: what C++ sees, and for a header the C side's renaming.
    auto function = [&](size_t from, size_t to, bool definition) {
        const std::string raw = code.substr(from, to - from);
        const bool isStatic = hasWord(raw, "static");
        if (isStatic && !header) return;  // private to its .c
        {
            // A .c file's own main is the program's to call by another name (see Parser).
            std::string name;
            size_t pe = 0;
            if (!header && functionName(raw, name, pe) && name == "main") {
                if (definition) v.mainHead = trim(raw);
                return;
            }
        }
        std::string clean = trim(blankWords(raw, {"static", "inline", "__inline", "__inline__", "__forceinline"}));
        std::string name;
        size_t pe = 0;
        if (header && isStatic && functionName(clean, name, pe)) {
            const std::string label = " __asm__(\"" + prefix + name + "\")";
            clean.insert(pe, label);
            if (definition) {
                inserts.emplace_back(from, "\n" + clean + ";\n");
            } else {
                std::string rn;
                size_t rpe = 0;
                if (functionName(raw, rn, rpe)) inserts.emplace_back(from + rpe, label);
            }
            staticWords(from, to);
        } else if (header && definition) {
            staticWords(from, to);  // a C99 inline definition makes no symbol: make it a real one
        }
        decl += renameCppKeywords(clean) + ";\n";
    };
    auto statement = [&](size_t from, size_t to) {
        const std::string s = trim(code.substr(from, to - from));
        if (s.empty()) return;
        const std::string w = firstWord(s);
        if (w == "typedef") { decl += renameCppKeywords(s) + ";\n"; return; }
        const size_t eq = topLevelFind(s, '=');
        if (eq == std::string::npos) {
            if (w == "struct" || w == "union" || w == "enum") {
                const size_t close = s.rfind('}');
                if (close != std::string::npos && trim(s.substr(close + 1)).empty()) {
                    decl += renameCppKeywords(s) + ";\n";
                    return;
                }
                if (close == std::string::npos && s.find('(') == std::string::npos &&
                    std::count(s.begin(), s.end(), ' ') <= 1) {
                    decl += s + ";\n";  // struct Tag;
                    return;
                }
            }
            std::string name;
            size_t pe = 0;
            if (s.find("(*") == std::string::npos && s.find("( *") == std::string::npos && functionName(s, name, pe)) {
                function(from, to, false);
                return;
            }
        }
        // A variable.
        if (hasWord(s, "extern")) { decl += renameCppKeywords(s) + ";\n"; return; }
        if (hasWord(s, "static")) {
            // A constant of the file's own is useful to the program; anything else static is private.
            if (hasWord(s, "const") && eq != std::string::npos && s.find('{', eq) == std::string::npos) {
                decl += renameCppKeywords(s) + ";\n";
            }
            return;
        }
        decl += "extern " + renameCppKeywords(trim(eq == std::string::npos ? s : s.substr(0, eq))) + ";\n";
    };

    const size_t n = code.size();
    size_t i = 0, start = std::string::npos;
    int depth = 0;
    bool lineStart = true;
    while (i < n) {
        const char c = code[i];
        if (c == '\n') { lineStart = true; ++i; continue; }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') { ++i; continue; }
        if (c == '#' && lineStart) {
            size_t e = i;
            while (e < n && code[e] != '\n') e += (code[e] == '\\' && e + 1 < n) ? 2 : 1;
            if (start == std::string::npos && depth == 0) {
                std::string line = code.substr(i, e - i);
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                size_t k = 1;
                while (k < line.size() && (line[k] == ' ' || line[k] == '\t')) ++k;
                const std::string kw = line.substr(k, line.find_first_of(" \t<\"", k) - k);
                if (kw == "include") {
                    const size_t lt = line.find('<'), q = line.find('"');
                    if (lt != std::string::npos && (q == std::string::npos || lt < q)) {
                        v.hoist += trim(line) + "\n";
                    } else if (q != std::string::npos) {
                        const size_t q2 = line.find('"', q + 1);
                        const std::string rel = line.substr(q + 1, q2 == std::string::npos ? std::string::npos : q2 - q - 1);
                        std::error_code ec;
                        const std::filesystem::path p = std::filesystem::absolute(std::filesystem::path(dir) / rel, ec).lexically_normal();
                        const std::string ps = p.generic_string();
                        if (std::filesystem::is_regular_file(p, ec)) {
                            const std::string inner = readFile(ps);
                            if (inner.find("__cplusplus") != std::string::npos || looksLikeCpp(inner)) {
                                if (seen.insert(ps).second) v.raw += "#include \"" + ps + "\"\n";
                            } else {
                                // A C header of its own: its view goes in first, as the include did.
                                v.decl += decl;
                                decl.clear();
                                buildView(ps, true, seen, v);
                            }
                        }
                    }
                } else if (kw != "pragma" || line.find("once") == std::string::npos) {
                    decl += line + "\n";
                }
            }
            i = e;
            lineStart = true;
            continue;
        }
        lineStart = false;
        if (start == std::string::npos) start = i;
        if (c == '"' || c == '\'') {
            size_t j = i + 1;
            while (j < n && code[j] != c && code[j] != '\n') j += code[j] == '\\' ? 2 : 1;
            i = j + 1;
            continue;
        }
        if (c == '{') {
            if (depth == 0) {
                const std::string head = code.substr(start, i - start);
                std::string name;
                size_t pe = 0;
                const std::string w = firstWord(head);
                if (w != "struct" && w != "union" && w != "enum" && w != "typedef" &&
                    topLevelFind(head, '=') == std::string::npos && head.find("(*") == std::string::npos &&
                    functionName(head, name, pe)) {
                    // A function's body: skipped over, strings and nested braces included.
                    int d = 0;
                    size_t j = i;
                    for (; j < n; j++) {
                        const char x = code[j];
                        if (x == '"' || x == '\'') {
                            size_t k = j + 1;
                            while (k < n && code[k] != x && code[k] != '\n') k += code[k] == '\\' ? 2 : 1;
                            j = k;
                            continue;
                        }
                        if (x == '{') d++;
                        else if (x == '}' && --d == 0) break;
                    }
                    function(start, i, true);
                    bodies = true;
                    i = j + 1;
                    start = std::string::npos;
                    continue;
                }
            }
            depth++;
        } else if (c == '}') {
            if (depth > 0) depth--;
        } else if (c == ';' && depth == 0) {
            statement(start, i);
            start = std::string::npos;
        }
        ++i;
    }
    v.decl += decl;
    if (header && bodies) {
        std::string text = src;
        for (const auto& b : blanks) for (size_t k = 0; k < b.second; k++) text[b.first + k] = ' ';
        std::sort(inserts.begin(), inserts.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& ins : inserts) text.insert(ins.first, ins.second);
        v.units.push_back({path, text});
    }
}

// What the generated C++ has in place of the include: the view, under extern "C",
// with C's own spellings of things C++ has under other names.
inline std::string wrap(const View& v) {
    std::string out = v.hoist + v.raw;
    static const char* const spell[][2] = {{"restrict", "__restrict"}, {"_Bool", "bool"},
                                           {"_Noreturn", "__attribute__((noreturn))"},
                                           {"_Static_assert", "static_assert"}, {"_Alignas", "alignas"},
                                           {"_Alignof", "alignof"}, {"_Thread_local", "thread_local"}};
    std::vector<const char*> used;
    for (const auto& sp : spell) {
        if (hasWord(v.decl, sp[0])) {
            out += std::string("#define ") + sp[0] + " " + sp[1] + "\n";
            used.push_back(sp[0]);
        }
    }
    out += "extern \"C\" {\n" + v.decl + "}\n";
    for (const char* u : used) out += std::string("#undef ") + u + "\n";
    return out;
}

}  // namespace cinterop
}  // namespace nexa
