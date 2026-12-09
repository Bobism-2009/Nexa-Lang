#pragma once

#include "Parser.hpp"
#include "Modules.hpp"
#include "PlatformEmit.hpp"
#include "StbImageRuntime.hpp"
#include "UiRuntime.hpp"
#include <algorithm>
#include <string>
#include <sstream>
#include <cstdio>
#include <map>
#include <set>
#include <functional>
#include <vector>
#include <deque>
#include <cctype>
#include <limits>
#include <optional>

namespace nexa {

// Lines starting with #include in inline_cpp bodies are hoisted to file scope (C++ requires includes outside functions).
inline void collectInlineCppIncludeLines(const std::string& body, std::vector<std::string>& order, std::set<std::string>& seen) {
    std::istringstream ss(body);
    std::string line;
    while (std::getline(ss, line)) {
        size_t start = 0;
        while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) start++;
        if (start + 8 <= line.size() && line.compare(start, 8, "#include") == 0) {
            std::string inc = line.substr(start);
            if (seen.insert(inc).second) order.push_back(inc);
        }
    }
}

inline std::string stripInlineCppIncludeLines(const std::string& body) {
    std::ostringstream rest;
    std::istringstream ss(body);
    std::string line;
    while (std::getline(ss, line)) {
        size_t start = 0;
        while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) start++;
        if (start + 8 <= line.size() && line.compare(start, 8, "#include") == 0) continue;
        rest << line << "\n";
    }
    std::string r = rest.str();
    while (!r.empty() && (r.back() == '\n' || r.back() == '\r')) r.pop_back();
    return r;
}

inline void walkAstForInlineCppIncludes(const AstNode& n, std::vector<std::string>& order, std::set<std::string>& seen) {
    if (n.type == AstNode::Type::InlineCpp) collectInlineCppIncludeLines(n.value, order, seen);
    for (const AstNode& c : n.children) walkAstForInlineCppIncludes(c, order, seen);
}

// Decomposition of an integer literal's token text, as the lexer produced it.
// `base` is 16 for 0x/0X, 8 for a leading zero, 10 otherwise; `magnitude` is the
// digits' value with the sign stripped. `valid` is false for text that is not a
// plain integer literal, in which case nothing else has been filled in.
struct IntLiteralText {
    bool valid = false;
    bool negative = false;
    int base = 10;
    unsigned long long magnitude = 0;
};

inline IntLiteralText parseIntLiteralText(const std::string& text) {
    IntLiteralText lit;
    size_t i = 0;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
        lit.negative = (text[i] == '-');
        i++;
    }
    if (i >= text.size()) return lit;
    if (text[i] == '0' && i + 1 < text.size() && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
        lit.base = 16;
        i += 2;
        if (i >= text.size()) return lit;
    } else if (text[i] == '0' && i + 1 < text.size()) {
        lit.base = 8;
        i++;
    }
    const unsigned long long uMax = std::numeric_limits<unsigned long long>::max();
    for (size_t j = i; j < text.size(); ++j) {
        unsigned char c = static_cast<unsigned char>(text[j]);
        unsigned long long d;
        if (c >= '0' && c <= '9') d = static_cast<unsigned long long>(c - '0');
        else if (c >= 'a' && c <= 'f') d = static_cast<unsigned long long>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = static_cast<unsigned long long>(c - 'A' + 10);
        else return lit;  // not an integer literal (a float, a suffix, something else)
        if (d >= static_cast<unsigned long long>(lit.base)) return lit;
        const unsigned long long b = static_cast<unsigned long long>(lit.base);
        if (lit.magnitude > (uMax - d) / b) return lit;  // the lexer rejects these; leave the text alone
        lit.magnitude = lit.magnitude * b + d;
    }
    lit.valid = true;
    return lit;
}

// The C++ spelling of an integer literal the Nexa lexer accepted.
//
// C++ gives an unsuffixed *decimal* literal the first type that fits from
// int -> long -> long long, and that list has no unsigned fallback. A decimal
// above i64 max therefore has no type the standard offers: clang takes
// `unsigned long long` under protest and warns -Wimplicitly-unsigned-literal,
// pointing at machine-written C++ the user never typed. A ULL suffix names the
// type the compiler was already choosing, so the value and the type are
// unchanged and the warning goes away. Hex and octal need nothing — their
// candidate type lists already include the unsigned types.
//
// `-9223372036854775808` is the one negative that needs care. It is a negation
// applied to 9223372036854775808, which is itself past i64 max, so the literal
// went unsigned and the negation wrapped back to the same magnitude: emitted
// verbatim, `-9223372036854775808 < 0` was *false*. Building i64 min by
// subtraction keeps the expression `long long` and the comparison honest.
inline std::string emitIntLiteral(const std::string& text) {
    const IntLiteralText lit = parseIntLiteralText(text);
    if (!lit.valid || lit.base != 10) return text;
    const unsigned long long i64Max = 9223372036854775807ULL;
    if (lit.magnitude <= i64Max) return text;
    if (!lit.negative) return text + "ULL";
    if (lit.magnitude == i64Max + 1) return "(-9223372036854775807LL - 1)";
    return text;  // out of range for i64 either way; the lexer already refused it
}

// Sentinel comment a debug build emits around every statement; a final pass rewrites each one
// into a real `#line` directive so the debugger maps generated C++ back to the .nxa source.
//
// Why a marker instead of writing `#line` directly: the snap-back directive has to name the line
// number it sits on, and two later passes (duplicate-#include removal, inactive platform guards)
// delete whole lines. Any number computed during emission would be stale by the time the text is
// final. Emitting a placeholder and numbering it last is the only order that can be correct.
//
// A marker is only honoured when it is the whole line (indentation aside), because `#line` is only
// legal as the first token on a line. That also makes the failure mode safe: a marker that somehow
// ends up spliced mid-line stays an ordinary comment instead of becoming a syntax error.
inline const std::string& nexaLineMark() {
    static const std::string mark = "//__nexa_line_mark__";
    return mark;
}

// Quote a path for a `#line` directive. Only backslash and double quote need escaping, which is
// what makes Windows paths safe here.
inline std::string nexaLineFileLiteral(const std::string& path) {
    std::string q = "\"";
    for (char c : path) {
        if (c == '\\' || c == '"') q += '\\';
        q += c;
    }
    q += '"';
    return q;
}

// Converts Nexa AST to C++ source code
// Formats an f-string's {value:spec}. The spec is read at compile time (Transpiler::
// parseFmtSpec), so these take it already taken apart. Width counts characters, not
// bytes: a UTF-8 sequence is one.
static const char* const kFmtRuntime = R"NEXAFMT([[maybe_unused]] static std::string __nexa_fmt_pad(const std::string& __sign, const std::string& __body, const char* __fill, char __align, int __width) {
    int __n = 0;
    for (unsigned char __c : __sign) if ((__c & 0xC0) != 0x80) __n++;
    for (unsigned char __c : __body) if ((__c & 0xC0) != 0x80) __n++;
    if (__n >= __width) return __sign + __body;
    const int __pad = __width - __n;
    auto __rep = [&](int __k) { std::string __s; for (int __i = 0; __i < __k; __i++) __s += __fill; return __s; };
    if (__align == '=') return __sign + __rep(__pad) + __body;
    if (__align == '<') return __sign + __body + __rep(__pad);
    if (__align == '^') return __rep(__pad / 2) + __sign + __body + __rep(__pad - __pad / 2);
    return __rep(__pad) + __sign + __body;
}
[[maybe_unused]] static std::string __nexa_fmt_group(const std::string& __d) {
    std::string __o;
    const size_t __k = __d.size();
    for (size_t __i = 0; __i < __k; __i++) {
        if (__i != 0 && (__k - __i) % 3 == 0) __o += ',';
        __o += __d[__i];
    }
    return __o;
}
[[maybe_unused]] static std::string __nexa_fmt_u(unsigned long long __m, bool __neg, const char* __fill, char __align, char __sign, int __width, bool __comma, char __type) {
    std::string __d;
    if (__type == 'x' || __type == 'X' || __type == 'o' || __type == 'b') {
        const unsigned __base = __type == 'o' ? 8u : __type == 'b' ? 2u : 16u;
        const char* __dig = __type == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
        do { __d.insert(__d.begin(), __dig[__m % __base]); __m /= __base; } while (__m != 0);
    } else {
        __d = std::to_string(__m);
        if (__comma) __d = __nexa_fmt_group(__d);
    }
    return __nexa_fmt_pad(__neg ? "-" : (__sign == '+' ? "+" : ""), __d, __fill, __align, __width);
}
[[maybe_unused]] static std::string __nexa_fmt_i(long long __v, const char* __fill, char __align, char __sign, int __width, bool __comma, char __type) {
    const bool __neg = __v < 0;
    const unsigned long long __m = __neg ? 0ULL - static_cast<unsigned long long>(__v) : static_cast<unsigned long long>(__v);
    return __nexa_fmt_u(__m, __neg, __fill, __align, __sign, __width, __comma, __type);
}
[[maybe_unused]] static std::string __nexa_fmt_f(double __v, const char* __fill, char __align, char __sign, int __width, bool __comma, int __prec, char __type) {
    const bool __neg = __v < 0;
    double __a = __neg ? -__v : __v;
    if (__type == '%') __a *= 100.0;
    char __b[512];
    if (__type == 'e') std::snprintf(__b, sizeof(__b), "%.*e", __prec < 0 ? 6 : __prec, __a);
    else if (__prec >= 0 || __type == 'f' || __type == '%') std::snprintf(__b, sizeof(__b), "%.*f", __prec < 0 ? 6 : __prec, __a);
    else if (__comma) {
        // {x:,} with no .digits: %g would say 1.23457e+06, leaving nothing to group, so
        // write it out in full and drop the zeros after the point.
        std::snprintf(__b, sizeof(__b), "%.6f", __a);
        std::string __t = __b;
        while (!__t.empty() && __t.back() == '0') __t.pop_back();
        if (!__t.empty() && __t.back() == '.') __t.pop_back();
        std::snprintf(__b, sizeof(__b), "%s", __t.c_str());
    }
    else std::snprintf(__b, sizeof(__b), "%g", __a);
    std::string __d = __b;
    if (__comma) {
        size_t __k = 0;
        while (__k < __d.size() && __d[__k] >= '0' && __d[__k] <= '9') __k++;
        __d = __nexa_fmt_group(__d.substr(0, __k)) + __d.substr(__k);
    }
    if (__type == '%') __d += '%';
    return __nexa_fmt_pad(__neg ? "-" : (__sign == '+' ? "+" : ""), __d, __fill, __align, __width);
}
[[maybe_unused]] static std::string __nexa_fmt_s(std::string __v, const char* __fill, char __align, int __width, int __prec) {
    if (__prec >= 0) {
        size_t __i = 0;
        int __n = 0;
        for (; __i < __v.size(); __i++) {
            if ((static_cast<unsigned char>(__v[__i]) & 0xC0) != 0x80) {
                if (__n == __prec) break;
                __n++;
            }
        }
        __v.resize(__i);
    }
    return __nexa_fmt_pad("", __v, __fill, __align, __width);
}

)NEXAFMT";

class Transpiler {
public:
    Transpiler(const std::vector<AstNode>& ast, const Modules& modules, bool preserveNames = false, bool buildDll = false,
              CppTarget target = hostCppTarget(), bool lineDirectives = false, const std::string& generatedCppPath = "")
        : ast_(ast), modules_(modules), preserveNames_(preserveNames), buildDll_(buildDll), target_(target),
          lineDirectives_(lineDirectives), generatedCppPath_(generatedCppPath) {}

    // Valid after transpile(): which C++ features the generated code actually uses.
    // Lets the build step drop exception/RTTI machinery when nothing needs it.
    const Modules::CppUsage& cppUsage() const { return cppUsage_; }

    // A struct field, method or enum variant may be named anything Nexa allows, but a
    // C++ keyword (a field `class`, a method `operator`, a variant `virtual`) cannot be
    // a C++ member name. Each one, and every use of it, is renamed with a trailing _
    // before anything is emitted.
    void renameKeywordMembers() {
        std::set<std::string> kw;
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::StructDef) {
                for (const std::string& f : n.paramNames) if (isCppKeyword(f)) kw.insert(f);
                for (const AstNode& m : n.children) {
                    if (m.type == AstNode::Type::Function && isCppKeyword(m.value)) kw.insert(m.value);
                }
            } else if (n.type == AstNode::Type::EnumDef) {
                for (const std::string& v : n.paramNames) if (isCppKeyword(v)) kw.insert(v);
                for (const AstNode& var : n.children) {
                    if (var.type != AstNode::Type::EnumVariant) continue;
                    for (const std::string& f : var.paramNames) if (isCppKeyword(f)) kw.insert(f);
                }
            }
        }
        if (kw.empty()) return;
        auto fix = [&](std::string& s) { if (kw.count(s)) s += "_"; };
        std::function<void(AstNode&)> walk = [&](AstNode& n) {
            switch (n.type) {
                case AstNode::Type::StructDef:
                case AstNode::Type::EnumDef:
                case AstNode::Type::EnumVariant:
                case AstNode::Type::ExprStructLit:
                case AstNode::Type::ExprEnumLit:
                case AstNode::Type::LetDestructure:
                    for (std::string& f : n.paramNames) fix(f);
                    break;
                case AstNode::Type::ExprMember:
                case AstNode::Type::StrMethod:
                    fix(n.value);
                    break;
                case AstNode::Type::FnCall:
                    if (n.initValue == "." || n.initValue == "->") fix(n.value);
                    break;
                case AstNode::Type::SwitchCase:
                    if (n.caseIsEnum) fix(n.initValue);  // case Mode.virtual:
                    break;
                case AstNode::Type::MatchArm:
                    if (n.caseIsEnum) fix(n.initValue);
                    for (AstNode& d : n.paramDefaults) walk(d);  // its guard
                    break;
                default:
                    break;
            }
            for (AstNode& c : n.children) walk(c);
        };
        for (const AstNode& n : ast_) {
            AstNode& m = const_cast<AstNode&>(n);
            if (m.type == AstNode::Type::StructDef) {
                for (AstNode& meth : m.children) {
                    if (meth.type == AstNode::Type::Function) fix(meth.value);
                }
            }
            walk(m);
        }
    }

    std::string transpile() {
        std::ostringstream out;
        renameKeywordMembers();
        // try / catch / throw by NexaC itself, not C++ exceptions, where it can see every
        // path an error takes. Foreign C++ that can throw its own keeps the exception
        // runtime: inline_cpp! or an included C++ file that throws or catches, a library
        // NexaC cannot read, and std:: named in the program. C, the C++ that cannot throw,
        // and a standard-library throw inside it (which ends the program with its message,
        // as in a program without try/catch) do not. A library's caller is not Nexa: see
        // dllWrapsErrors.
        ownErrors_ = ownErrorsAllowed_ && !modules_.inlineCppNeedsCxxRuntime() && !modules_.hasThrowingHeader() &&
                     !astNamesStd(ast_) && ownErrorsEligible();
        if (!ownErrors_) { mayThrowFns_.clear(); mayThrowMethods_.clear(); ownErrLambdas_.clear(); valueCalls_.clear(); fnValuesThrow_ = false; throwingDefers_.clear(); throwingGlobals_.clear(); deferJumps_.clear(); deferJumpKinds_.clear(); }

        if (target_ == CppTarget::Wasm) {
            out << "#define NEXA_WASM 1\n";
        }

        Modules::CppUsage& cppUsage = cppUsage_;
        cppUsage = Modules::CppUsage{};
        cppUsage.wasm = target_ == CppTarget::Wasm;
        std::function<void(const AstNode&)> detectCppUsage = [&](const AstNode& n) {
            if (n.initFromDllLoad) cppUsage.dll = true;
            if (n.initFromReadln) cppUsage.ioReadln = true;
            switch (n.type) {
                case AstNode::Type::IoPrint:
                case AstNode::Type::IoPrintln: cppUsage.ioPrint = true; break;
                case AstNode::Type::IoFlush: cppUsage.ioFlush = true; break;
                case AstNode::Type::IoReadln:
                case AstNode::Type::IoEof: cppUsage.ioReadln = true; break;
                case AstNode::Type::IoGetline: cppUsage.ioGetline = true; break;
                case AstNode::Type::IoToInt:
                    // Each of the four brings only its own helper.
                    if (n.value.empty()) cppUsage.ioToInt = true;
                    else if (n.value == "to_float") cppUsage.ioToFloat = true;
                    else if (n.value == "parse_int") cppUsage.ioParseInt = true;
                    else if (n.value == "parse_long") cppUsage.ioParseLong = true;
                    else if (n.value == "parse_float") cppUsage.ioParseFloat = true;
                    if (n.value == "parse_int" || n.value == "parse_long" || n.value == "parse_float") cppUsage.result = true;
                    break;
                case AstNode::Type::OsSystem: cppUsage.osSystem = true; break;
                case AstNode::Type::OsExec: cppUsage.osExec = true; break;
                case AstNode::Type::OsGetenv: cppUsage.osGetenv = true; break;
                case AstNode::Type::OsPlatform: cppUsage.osPlatform = true; break;
                case AstNode::Type::OsExeDir: cppUsage.osExeDir = true; break;
                case AstNode::Type::OsGetProcessId: cppUsage.osGetProcessId = true; break;
                case AstNode::Type::OsHideConsoleWindow:
                case AstNode::Type::OsShowConsoleWindow:
                case AstNode::Type::OsMinimizeConsoleWindow:
                case AstNode::Type::OsMaximizeConsoleWindow:
                    cppUsage.osWindowControl = true;
                    if (n.type == AstNode::Type::OsMaximizeConsoleWindow) cppUsage.osMaximizeConsole = true;
                    break;
                case AstNode::Type::OsMessageBox: cppUsage.osMessageBox = true; break;
                case AstNode::Type::OsLock: cppUsage.osLock = true; break;
                case AstNode::Type::OsShutdown: cppUsage.osShutdown = true; break;
                case AstNode::Type::OsReboot: cppUsage.osReboot = true; break;
                case AstNode::Type::OsSuspend: cppUsage.osSuspend = true; break;
                case AstNode::Type::OsLogout: cppUsage.osLogout = true; break;
                case AstNode::Type::OsSetVolume:
                case AstNode::Type::OsGetVolume:
                case AstNode::Type::OsMute:
                case AstNode::Type::OsUnmute:
                case AstNode::Type::OsToggleMute: cppUsage.osAudio = true; break;
                case AstNode::Type::OsSetBrightness: cppUsage.osBrightnessSet = true; break;
                case AstNode::Type::OsGetBrightness: cppUsage.osBrightnessGet = true; break;
                case AstNode::Type::OsClipSet: cppUsage.osClipSet = true; break;
                case AstNode::Type::OsClipGet: cppUsage.osClipGet = true; break;
                case AstNode::Type::OsType: cppUsage.osType = true; break;
                case AstNode::Type::OsNotify: cppUsage.osNotify = true; break;
                case AstNode::Type::OsOpen: cppUsage.osDesktop = true; break;
                case AstNode::Type::OsLoad: cppUsage.osLoad = true; break;
                case AstNode::Type::OsSave: cppUsage.osSave = true; break;
                case AstNode::Type::OsPlay: cppUsage.osPlay = true; break;
                case AstNode::Type::OsSpawn:
                case AstNode::Type::OsWait:
                case AstNode::Type::OsKill: cppUsage.osSpawn = true; break;
                case AstNode::Type::OsInjectDll: cppUsage.osInjectDll = true; break;
                case AstNode::Type::OsInject:
                    cppUsage.osInject = true;
                    cppUsage.osInjectDll = true;
                    cppUsage.osGetProcessId = true;
                    break;
                case AstNode::Type::OsAllocConsole: cppUsage.osAllocConsole = true; break;
                case AstNode::Type::OsTempDir: cppUsage.osTempDir = true; break;
                case AstNode::Type::OsArch: cppUsage.osArch = true; break;
                case AstNode::Type::OsCpuCount: cppUsage.osCpuCount = true; break;
                case AstNode::Type::OsWhich: cppUsage.osWhich = true; break;
                case AstNode::Type::OsUnsetenv: cppUsage.osSetenv = true; break;
                case AstNode::Type::OsExecutable: cppUsage.osExeDir = true; break;
                case AstNode::Type::OsCwd:
                case AstNode::Type::OsChdir: cppUsage.osCwd = true; break;
                case AstNode::Type::OsInfo: cppUsage.osInfo = true; break;
                case AstNode::Type::OsExit: cppUsage.osExit = true; break;
                case AstNode::Type::OsHostname: cppUsage.osHostname = true; break;
                case AstNode::Type::OsLocalIp: cppUsage.osLocalIp = true; break;
                case AstNode::Type::OsUsername: cppUsage.osUsername = true; break;
                case AstNode::Type::OsHome: cppUsage.osHome = true; break;
                case AstNode::Type::OsSetenv: cppUsage.osSetenv = true; break;
                case AstNode::Type::OsGrepKeys: cppUsage.osGrepKeys = true; break;
                case AstNode::Type::OsKeyPressed: cppUsage.osKeyPressed = true; break;
                case AstNode::Type::FileRead:
                    cppUsage.fileRead = true;
                    break;
                case AstNode::Type::FileWrite:
                case AstNode::Type::FileAppend:
                    cppUsage.fileWrite = true;
                    break;
                case AstNode::Type::FileExists:
                case AstNode::Type::FileMkdir:
                case AstNode::Type::FileCall:
                    // Plain stdio, so none of the path helpers come with it.
                    if (n.value == "write_at") { cppUsage.fileWriteAt = true; break; }
                    cppUsage.fileFs = true;
                    if (n.value == "size") cppUsage.fileSize64 = true;
                    if (n.value == "modified") cppUsage.fileModified = true;
                    if (n.value == "stem") cppUsage.fileStem = true;
                    if (n.value == "walk") cppUsage.fileWalk = true;
                    if (n.value == "lines") { cppUsage.fileLines = true; cppUsage.fileRead = true; }
                    break;
                case AstNode::Type::RandomInt:
                case AstNode::Type::RandomSeed: cppUsage.random = true; break;
                case AstNode::Type::RandomCall:
                    cppUsage.random = true;
                    if (n.value == "float" || n.value == "chance") cppUsage.randomFloat = true;
                    if (n.value == "chance") cppUsage.randomChance = true;
                    if (n.value == "bool") cppUsage.randomBool = true;
                    if (n.value == "index") cppUsage.randomIndex = true;
                    if (n.value == "shuffle") cppUsage.randomShuffle = true;
                    break;
                case AstNode::Type::MathCall: cppUsage.math = true; break;
                case AstNode::Type::PhysicsCall: {
                    const std::string& m = n.value;
                    const bool world = m == "sphere" || m == "box" || m == "capsule" || m == "mass" ||
                        m == "bounce" || m == "velocity" || m == "set" || m == "remove" ||
                        m == "gravity" || m == "step" || m == "x" || m == "y" || m == "z" ||
                        m == "vx" || m == "vy" || m == "vz" || m == "x1" || m == "y1" || m == "z1" ||
                        m == "x2" || m == "y2" || m == "z2";
                    const bool squishy = m == "squishy" || m == "soft" || m == "squash" ||
                        m == "snx" || m == "sny" || m == "snz";
                    const bool cloth = m == "cloth" || m == "pin" || m == "unpin" || m == "wind" ||
                        m == "cx" || m == "cy" || m == "cz";
                    if (squishy) cppUsage.physicsSquish = true;
                    if (cloth) cppUsage.physicsCloth = true;
                    if (m == "mesh" || squishy || cloth || world) cppUsage.physicsBody = true;
                    else cppUsage.physicsQuery = true;
                    if (m == "mesh" || m == "ray_mesh") {
                        cppUsage.physicsMesh = true;
                        cppUsage.gfx3d = true;
                        cppUsage.gfx3dModel = true;
                    }
                    break;
                }
                case AstNode::Type::InlineAsm:
                    cppUsage.asm_ = true;
                    if (n.declType != "att") cppUsage.asmIntel = true;
                    break;
                case AstNode::Type::TermCall: {
                    const std::string& m = n.value;
                    if (n.children.empty() && termFlagConst(m)) { cppUsage.termConsts.insert(m); break; }
                    if (termIsFlagMethod(m)) { cppUsage.termFlags = true; break; }
                    if (m == "color" || m == "bg" || m == "bold" || m == "dim" || m == "italic" ||
                        m == "underline" || m == "reverse") cppUsage.termStyle = true;
                    else if (m == "clear" || m == "clear_line" || m == "clear_eol" || m == "move" || m == "home" ||
                             m == "hide_cursor" || m == "show_cursor" || m == "cursor" || m == "alt_screen")
                        cppUsage.termScreen = true;
                    else if (m == "raw" || m == "getkey" || m == "key_available") cppUsage.termRaw = true;
                    else if (m == "progress") cppUsage.termProgress = true;
                    else if (m == "spinner") cppUsage.termSpinner = true;
                    else if (m == "width" || m == "height") cppUsage.termSize = true;
                    break;
                }
                case AstNode::Type::CryptoCall: {
                    const std::string& fn = n.value;
                    const bool hexLit = (fn == "hex_encode" || fn == "hex_decode") &&
                        !n.children.empty() && cryptoArgIsLiteral(n.children[0]);
                    if (!hexLit) cppUsage.crypto = true;
                    if ((fn == "hex_encode" || fn == "hex_decode") && !hexLit) cppUsage.cryptoHex = true;
                    else if (fn == "xor") cppUsage.cryptoXor = true;
                    else if (fn == "base64_encode" || fn == "base64_decode") cppUsage.cryptoBase64 = true;
                    else if (fn == "sha256") {
                        cppUsage.cryptoSha256 = true;
                        cppUsage.cryptoHex = true;
                    } else if (fn == "sha1") {
                        cppUsage.cryptoSha1 = true;
                        cppUsage.cryptoHex = true;
                    } else if (fn == "hmac_sha256") {
                        cppUsage.cryptoHmac = true;
                        cppUsage.cryptoSha256 = true;
                        cppUsage.cryptoHex = true;
                    } else if (fn == "random_bytes") cppUsage.cryptoRandom = true;
                    break;
                }
                case AstNode::Type::HttpCall:
                    cppUsage.http = true;
                    cppUsage.result = true;
                    if (httpVerbIsServer(n.value)) cppUsage.httpServer = true;
                    else if (n.value == "request") cppUsage.httpResponse = true;
                    else cppUsage.httpSimple = true;
                    break;
                case AstNode::Type::TcpCall:
                    cppUsage.tcp = true;
                    if (n.value == "connect") cppUsage.tcpConnect = true;
                    else if (n.value == "listen" || n.value == "accept") cppUsage.tcpListen = true;
                    if (n.value == "timeout" || (n.value == "connect" && n.children.size() > 2)) cppUsage.tcpTimeout = true;
                    break;
                case AstNode::Type::UpnpCall: cppUsage.upnp = true; break;
                case AstNode::Type::UdpCall:
                    cppUsage.udp = true;
                    if (n.value == "sender" || n.value == "sender_port") cppUsage.udpSender = true;
                    break;
                case AstNode::Type::GfxCall:
                    cppUsage.gfx = true;
                    noteGfxUsage(n, cppUsage);
                    break;
                case AstNode::Type::UiCall:
                    // The widgets read the mouse and typed text; the keys a
                    // text box edits with come from the event loop's own
                    // count (GfxNeed::ui). The window is gfx's.
                    cppUsage.gfx = true;
                    cppUsage.ui = true;
                    cppUsage.gfxMouse = true;
                    cppUsage.gfxTyped = true;
                    cppUsage.gfxWheel = true;  // lists and tables scroll with it
                    break;
                case AstNode::Type::Gfx3dCall:
                    cppUsage.gfx3d = true;
                    noteGfx3dUsage(n, cppUsage);
                    break;
                case AstNode::Type::JsonCall: cppUsage.json = true; break;
                case AstNode::Type::ResultMake: cppUsage.result = true; break;
                case AstNode::Type::StrMethod:
                    if (!tryFoldStrMethodToExpr(n, nullptr)) cppUsage.str = true;
                    break;
                case AstNode::Type::TimeSleep: cppUsage.timeSleep = true; break;
                case AstNode::Type::TimeNowMs: cppUsage.timeChrono = true; break;
                case AstNode::Type::TimeCall:
                    // The clock itself is always wanted; the calendar and the
                    // formatter only by the calls that reach them.
                    cppUsage.timeWall = true;
                    if (n.value != "unix" && n.value != "unix_ms") cppUsage.timeCalendar = true;
                    if (n.value == "format" || n.value == "format_utc") cppUsage.timeFormat = true;
                    break;
                case AstNode::Type::ThreadSpawn:
                    cppUsage.thread = true;
                    if (!n.children.empty() || (ownErrors_ && mayThrowFns_.count(n.value))) cppUsage.threadLambda = true;
                    break;
                case AstNode::Type::ThreadJoin: cppUsage.thread = true; break;
                case AstNode::Type::ExprBits: cppUsage.bits = true; break;
                case AstNode::Type::ThreadMutex:
                case AstNode::Type::ThreadLock: cppUsage.threadMutex = true; break;
                case AstNode::Type::ThreadWorker:
                case AstNode::Type::ThreadWorkerJoin:
                    cppUsage.thread = true;
                    cppUsage.threadWorker = true;
                    break;
                case AstNode::Type::ThreadRun:
                    cppUsage.thread = true;
                    cppUsage.threadWorker = true;
                    if (n.children.size() > 1 && !n.children[1].children.empty()) cppUsage.threadLambda = true;
                    break;
                case AstNode::Type::DllLoad: cppUsage.dll = true; cppUsage.dllLoadExpr = true; break;
                case AstNode::Type::DllCall: cppUsage.dll = true; break;
                case AstNode::Type::TryCatch:
                case AstNode::Type::Throw: if (!ownErrors_) cppUsage.exceptions = true; break;
                default: break;
            }
            if (n.declType == "json" || n.fnReturnType == "json" ||
                n.declType.find("json") != std::string::npos ||
                n.fnReturnType.find("json") != std::string::npos) {
                cppUsage.json = true;
            }
            if (nexaIsResultType(n.declType) || nexaIsResultType(n.fnReturnType) ||
                n.declType.find("Result[") != std::string::npos ||
                n.fnReturnType.find("Result[") != std::string::npos) {
                cppUsage.result = true;
            }
            for (const std::string& pt : n.paramTypes) {
                if (pt == "json" || pt.find("json") != std::string::npos) cppUsage.json = true;
                if (nexaIsResultType(pt) || pt.find("Result[") != std::string::npos) cppUsage.result = true;
            }
            for (const AstNode& c : n.children) detectCppUsage(c);
            if (n.type == AstNode::Type::MatchArm) for (const AstNode& d : n.paramDefaults) detectCppUsage(d);
        };
        for (const AstNode& node : ast_) detectCppUsage(node);

        // C++ includes from enabled modules
        if (buildDll_) {
            out << "#ifdef _WIN32\n";
            out << "#define NEXA_EXPORT __declspec(dllexport)\n";
            out << "#else\n";
            out << "#define NEXA_EXPORT __attribute__((visibility(\"default\")))\n";
            out << "#endif\n\n";
        }
        std::string moduleCppIncludes = modules_.getCppIncludes(cppUsage);
        out << moduleCppIncludes;
        if (lineDirectives_) out << kIndexCheckRuntime;
        // Where __nexa_show goes if a slice or map is printed; known only once
        // the program has been written out, so the line is filled in (or
        // dropped) then.
        out << kShowMarker << "\n";
        // And __nexa_none_fail, if an Option's .value() is read; nothing otherwise.
        out << kNoneMarker;
        std::vector<std::string> inlineCppHoisted;
        std::set<std::string> inlineCppSeen;
        for (const AstNode& node : ast_) walkAstForInlineCppIncludes(node, inlineCppHoisted, inlineCppSeen);
        for (const std::string& inc : inlineCppHoisted) out << inc << "\n";
        structFields_.clear();
        structFieldOrder_.clear();
        structFieldDefaults_.clear();
        structCppNames_.clear();
        genericStructs_.clear();
        structInst_.clear();
        structLitApplied_.clear();
        genericEnums_.clear();
        enumInst_.clear();
        enumLitApplied_.clear();
        enumMemberApplied_.clear();
        enumCppNames_.clear();
        enumVariants_.clear();
        enumPayload_.clear();
        enumOrder_.clear();
        enumFirstVariant_.clear();
        privateDeclFile_.clear();
        structDefFile_.clear();
        privateStructMembers_.clear();
        methodTypeSpecs_.clear();
        methodTypeSpecSeen_.clear();
        shapeSpecs_.clear();
        shapeSpecSeen_.clear();
        std::set<std::string> typeNames;
        int structId = 0;
        int enumId = 0;
        for (const AstNode& node : ast_) {
            if (!node.isPrivate) continue;
            if (node.type == AstNode::Type::Function || node.type == AstNode::Type::StructDef ||
                node.type == AstNode::Type::EnumDef || node.type == AstNode::Type::ShapeDef ||
                node.type == AstNode::Type::TypeAlias || node.type == AstNode::Type::Variable) {
                privateDeclFile_[node.value] = node.srcFile;
            }
        }
        if (modules_.hasHttp()) {
            // std/http's own structs: known like any struct, but defined by the
            // runtime, so they are seeded here and never emitted below. The
            // names belong to the module -- a program that redefines one lands
            // in the duplicate-type-name check with everything else.
            structFields_["HttpResponse"]["status"] = "int";
            structFields_["HttpResponse"]["body"] = "string";
            structFields_["HttpResponse"]["headers"] = "[]string";
            structFieldOrder_["HttpResponse"] = { "status", "body", "headers" };
            structCppNames_["HttpResponse"] = "__nexa_http_response";
            typeNames.insert("HttpResponse");
            structFields_["HttpServer"]["port"] = "int";
            structFields_["HttpServer"]["socket"] = "int";
            structFieldOrder_["HttpServer"] = { "port", "socket" };
            structCppNames_["HttpServer"] = "__nexa_http_server";
            typeNames.insert("HttpServer");
            structFields_["HttpRequest"]["method"] = "string";
            structFields_["HttpRequest"]["path"] = "string";
            structFields_["HttpRequest"]["body"] = "string";
            structFields_["HttpRequest"]["headers"] = "[]string";
            structFields_["HttpRequest"]["socket"] = "int";
            structFieldOrder_["HttpRequest"] = { "method", "path", "body", "headers", "socket" };
            // __nexa_http_request is already the client call http.request, so
            // the struct a server accepts is __nexa_http_incoming: in C++ a
            // function of that name would hide a struct of that name.
            structCppNames_["HttpRequest"] = "__nexa_http_incoming";
            typeNames.insert("HttpRequest");
        }
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::StructDef) {
                if (!typeNames.insert(node.value).second) {
                    throw std::runtime_error("Duplicate type name '" + node.value + "'");
                }
                // struct Slot[T] is a pattern. Slot[int] is the struct, made
                // later, once something names int. The pattern itself is not emitted.
                if (!node.typeParams.empty()) {
                    genericStructs_[node.value] = &node;
                    continue;
                }
                noteStructPrivMembers(node);
                for (size_t i = 0; i < node.paramNames.size(); i++) {
                    structFields_[node.value][node.paramNames[i]] = node.paramTypes[i];
                    if (i < node.paramHasDefault.size() && node.paramHasDefault[i]) {
                        structFieldDefaults_[node.value][node.paramNames[i]] = &node.paramDefaults[i];
                    }
                }
                structFieldOrder_[node.value] = node.paramNames;
                for (const AstNode& meth : node.children) {
                    if (meth.type == AstNode::Type::Function) {
                        structMethods_[node.value][meth.value] = &meth;
                    }
                }
                structCppNames_[node.value] = preserveNames_ ? cppSafeName(node.value) : ("__nexa_S" + std::to_string(structId++));
            } else if (node.type == AstNode::Type::EnumDef) {
                if (!typeNames.insert(node.value).second) {
                    throw std::runtime_error("Duplicate type name '" + node.value + "'");
                }
                // enum Option[T] is a pattern. Option[int] is the enum, made later.
                if (!node.typeParams.empty()) {
                    genericEnums_[node.value] = &node;
                    continue;
                }
                for (const std::string& v : node.paramNames) {
                    enumVariants_[node.value].insert(v);
                }
                enumOrder_[node.value] = node.paramNames;
                for (const AstNode& var : node.children) {
                    if (var.type != AstNode::Type::EnumVariant || var.paramNames.empty()) continue;
                    auto& fields = enumPayload_[node.value][var.value];
                    for (size_t i = 0; i < var.paramNames.size(); i++) {
                        std::string ty = (i < var.paramTypes.size() && !var.paramTypes[i].empty()) ? var.paramTypes[i] : "int";
                        fields.push_back(EnumField{var.paramNames[i], std::move(ty)});
                    }
                }
                enumFirstVariant_[node.value] = node.paramNames[0];
                enumCppNames_[node.value] = preserveNames_ ? cppSafeName(node.value) : ("__nexa_E" + std::to_string(enumId++));
            } else if (node.type == AstNode::Type::ShapeDef) {
                if (!typeNames.insert(node.value).second) {
                    throw std::runtime_error("Duplicate type name '" + node.value + "'");
                }
                std::vector<ShapeSig> sigs;
                for (const AstNode& meth : node.children) {
                    if (meth.type != AstNode::Type::Function) continue;
                    ShapeSig sig;
                    sig.name = meth.value;
                    for (size_t i = 0; i < meth.paramNames.size(); i++) {
                        sig.paramTypes.push_back(canonicalParamType(meth, i));
                    }
                    sig.ret = inferReturnNexaType(meth);
                    sigs.push_back(std::move(sig));
                }
                shapes_[node.value] = std::move(sigs);
            }
        }
        structId_ = structId;
        enumId_ = enumId;
        if (!genericStructs_.empty() || !genericEnums_.empty()) materializeGenericStructs();
        bool needsString = false;
        bool needsCstr = false;
        bool needsCstdlib = false;
        bool needsCstddef = false;
        for (const auto& sn : structFields_) {
            for (const auto& fn : sn.second) {
                if (fn.second == "string") {
                    needsString = true;
                    break;
                }
            }
            if (needsString) break;
        }
        std::function<void(const AstNode&)> checkNeedsString = [&](const AstNode& n) {
            if (n.type == AstNode::Type::ExprCast) {
                if (n.value == "string") needsString = true;
                if (nexaIsFloatType(n.value) || nexaIsNumericIntType(n.value)) {
                    needsString = true;
                    needsCstdlib = true;
                }
            }
            if (n.type == AstNode::Type::Variable && (n.initUninitialized || n.initFromReadln || n.initFromFileRead || (!n.initIsInt && !n.initFromDllLoad && n.children.empty()))) needsString = true;
            if (n.type == AstNode::Type::Variable && !n.children.empty() && exprProducesString(n.children[0])) needsString = true;
            if (n.type == AstNode::Type::FnCall && modules_.hasCppHeader() && libcHeaderReturnHint(n.value) == "string") {
                needsString = true;
                needsCstr = true;
            }
            if (n.type == AstNode::Type::Variable) {
                for (const auto& c : n.children) checkNeedsString(c);
            }
            if (n.type == AstNode::Type::Variable && !n.children.empty() && n.children[0].type == AstNode::Type::ExprArrayLiteral) {
                for (const auto& c : n.children[0].children) { if (exprProducesString(c)) { needsString = true; break; } }
            }
            if (n.type == AstNode::Type::IoPrintln || n.type == AstNode::Type::IoPrint) {
                for (const AstNode& a : n.children) {
                    if (exprProducesString(a)) { needsString = true; }
                    checkNeedsString(a);
                }
            }
            if (n.type == AstNode::Type::OsSystem && !n.children.empty() && exprProducesString(n.children[0])) needsString = true;
            if (n.type == AstNode::Type::Throw && !n.children.empty() && exprProducesString(n.children[0])) needsString = true;
            if (n.type == AstNode::Type::While && n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsString(c); }
            if (n.type == AstNode::Type::For && n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsString(c); }
            if (n.type == AstNode::Type::ForIn) {
                needsString = true;
                if (n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsString(c); }
            }
            if (n.type == AstNode::Type::IfElse) { for (size_t i = 1; i < n.children.size(); i++) { for (const auto& c : n.children[i].children) checkNeedsString(c); } }
            if (n.type == AstNode::Type::TryCatch && n.children.size() >= 2) {
                for (const auto& c : n.children[0].children) checkNeedsString(c);
                for (const auto& c : n.children[1].children) checkNeedsString(c);
            }
            if (n.type == AstNode::Type::Block) { for (const auto& c : n.children) checkNeedsString(c); }
        };
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::MainFunction || node.type == AstNode::Type::Function) {
                for (const AstNode& c : node.children) checkNeedsString(c);
                for (const std::string& pt : node.paramTypes) {
                    if (pt == "string") needsString = true;
                }
                if (node.type == AstNode::Type::Function && node.fnReturnType == "string") needsString = true;
            }
            if (node.type == AstNode::Type::Variable && (node.declType == "string" || (node.initUninitialized && !nexaIsIntegerType(node.declType) && node.declType != "bool" && !nexaIsFloatType(node.declType) && !isPointerType(node.declType) && !isStructDeclType(node.declType) && !isEnumDeclType(node.declType)) || node.initFromFileRead || (!node.initIsInt && !node.initFromDllLoad && node.children.empty()))) needsString = true;
            if (node.type == AstNode::Type::Variable && !node.children.empty() && exprProducesString(node.children[0])) needsString = true;
            if (node.type == AstNode::Type::Variable && !node.children.empty() && node.children[0].type == AstNode::Type::ExprArrayLiteral) {
                for (const auto& c : node.children[0].children) { if (exprProducesString(c)) { needsString = true; break; } }
            }
        }
        bool needsVector = false;
        std::function<void(const AstNode&)> checkNeedsVector = [&](const AstNode& n) {
            if (n.type == AstNode::Type::OsInfo && n.value == "environ") {
                needsVector = true;
                needsString = true;
            }
            if (n.type == AstNode::Type::Variable && n.initFromArray) needsVector = true;
            if (n.type == AstNode::Type::Variable && !n.children.empty() && n.children[0].type == AstNode::Type::ExprArrayLiteral) needsVector = true;
            if (n.type == AstNode::Type::ExprArrayLiteral || n.type == AstNode::Type::ExprArrayIndex || n.type == AstNode::Type::AssnIndex) needsVector = true;
            if (n.type == AstNode::Type::While && n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsVector(c); }
            if (n.type == AstNode::Type::For && n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsVector(c); }
            if (n.type == AstNode::Type::ForIn) needsVector = true;
            if (n.type == AstNode::Type::ForIn && n.children.size() > 1) { for (const auto& c : n.children[1].children) checkNeedsVector(c); }
            if (n.type == AstNode::Type::IfElse) { for (size_t i = 1; i < n.children.size(); i++) { for (const auto& c : n.children[i].children) checkNeedsVector(c); } }
            if (n.type == AstNode::Type::TryCatch && n.children.size() >= 2) {
                for (const auto& c : n.children[0].children) checkNeedsVector(c);
                for (const auto& c : n.children[1].children) checkNeedsVector(c);
            }
            if (n.type == AstNode::Type::Block) { for (const auto& c : n.children) checkNeedsVector(c); }
        };
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::MainFunction || node.type == AstNode::Type::Function) {
                for (const auto& c : node.children) checkNeedsVector(c);
            }
            if (node.type == AstNode::Type::Variable && node.initFromArray) needsVector = true;
            if (node.type == AstNode::Type::Variable && !node.children.empty() && node.children[0].type == AstNode::Type::ExprArrayLiteral) needsVector = true;
            if (node.type == AstNode::Type::MainFunction && node.paramNames.size() == 1 && node.paramTypes.size() == 1 &&
                node.paramTypes[0] == "[]string") {
                needsVector = true;
                needsString = true;
            }
        }
        auto typeMentionsSizeT = [](const std::string& t) {
            size_t i = 0;
            while (i < t.size() && t[i] == '*') i++;
            return t.compare(i, std::string::npos, "size_t") == 0;
        };
        std::function<void(const AstNode&)> checkNeedsCstddef = [&](const AstNode& n) {
            if (typeMentionsSizeT(n.declType) || typeMentionsSizeT(n.fnReturnType) || typeMentionsSizeT(n.value)) {
                needsCstddef = true;
            }
            if (n.type == AstNode::Type::OsInfo && (n.value == "total_mem" || n.value == "avail_mem")) {
                needsCstddef = true;
            }
            for (const std::string& pt : n.paramTypes) {
                if (typeMentionsSizeT(pt)) needsCstddef = true;
            }
            if (needsCstddef) return;
            for (const AstNode& c : n.children) checkNeedsCstddef(c);
        };
        for (const AstNode& node : ast_) {
            checkNeedsCstddef(node);
            if (needsCstddef) break;
        }
        bool needsMap = false;
        bool needsFunctional = false;
        bool needsFmt = false;
        bool needsDefer = false;
        std::function<void(const std::string&)> noteContainerType = [&](const std::string& t) {
            if (nexaIsSliceType(t)) {
                needsVector = true;
                noteContainerType(nexaSliceElem(t));
            } else if (nexaIsMapType(t)) {
                needsMap = true;
                std::string k, v;
                if (nexaSplitMapType(t, k, v)) {
                    noteContainerType(k);
                    noteContainerType(v);
                }
            } else if (nexaIsFnType(t)) {
                needsFunctional = true;
                std::vector<std::string> params;
                std::string ret;
                if (nexaSplitFnType(t, params, ret)) {
                    for (const std::string& p : params) noteContainerType(p);
                    noteContainerType(ret);
                }
            } else if (nexaIsResultType(t)) {
                noteContainerType(nexaResultInner(t));
            } else if (t == "string" || (t.size() >= 7 && t.compare(0, 7, "[]strin") == 0)) {
                needsString = true;
            }
        };
        std::function<void(const AstNode&)> checkNeedsContainers = [&](const AstNode& n) {
            noteContainerType(n.declType);
            noteContainerType(n.fnReturnType);
            for (const std::string& pt : n.paramTypes) noteContainerType(pt);
            if (n.type == AstNode::Type::ExprLambda) needsFunctional = true;
            if (n.type == AstNode::Type::FnCall && (n.value == "push" || n.value == "pop" || n.value == "clear" ||
                    n.value == "insert" || n.value == "keys" || n.value == "values")) {
                needsVector = true;
            }
            // The slice algorithms, gated on `.` because unlike push/pop these share
            // their names with plausible user functions -- a program with its own
            // fn min(a, b) has no slice in it and should not gain <vector>.
            if (n.type == AstNode::Type::FnCall && n.initValue == "." &&
                    (n.value == "sort" || n.value == "sort_desc" || n.value == "sort_by" || n.value == "reverse" ||
                     n.value == "join" || n.value == "min" || n.value == "max" || n.value == "sum")) {
                needsVector = true;
                // join builds a std::string out of a []string; every other one hands
                // back an element or nothing, so it is the only one of these that can
                // introduce a string to a program that had none.
                if (n.value == "join") needsString = true;
            }
            if (n.type == AstNode::Type::ExprSlice) needsVector = true;
            if (n.type == AstNode::Type::ExprMapLiteral) {
                needsMap = true;
                for (const AstNode& c : n.children) if (exprProducesString(c)) needsString = true;
            }
            // checkNeedsVector above only walks statement positions, so container uses
            // nested inside an expression (io.println(s.split(v)[0])) land here instead.
            if (n.type == AstNode::Type::ExprArrayLiteral || n.type == AstNode::Type::ExprArrayIndex ||
                n.type == AstNode::Type::AssnIndex || n.type == AstNode::Type::ForIn) {
                needsVector = true;
            }
            if (n.type == AstNode::Type::StrMethod && (n.value == "split" || n.value == "tokens")) {
                needsVector = true;
                needsString = true;
            }
            if (n.type == AstNode::Type::StrMethod && n.value == "__fmt") {
                needsFmt = true;
                needsString = true;
            }
            // len()/slicing over a folded string literal promotes it with std::string(...).
            if (n.type == AstNode::Type::ExprLen || n.type == AstNode::Type::ExprSlice ||
                (n.type == AstNode::Type::ExprAdd && exprProducesString(n))) {
                needsString = true;
            }
            // So does a comparison whose two operands both emit as bare C++ string literals:
            // emitComparison promotes the left one rather than compare two const char*
            // addresses. This runs before function signatures are registered, so it stays
            // purely syntactic -- inferring a type here would throw on a forward call.
            if (isComparisonNodeType(n.type) && n.children.size() >= 2 &&
                mayEmitBareCppStringLiteral(n.children[0]) && mayEmitBareCppStringLiteral(n.children[1]) &&
                !(isPlainStringLiteralChain(n.children[0]) && isPlainStringLiteralChain(n.children[1]))) {
                needsString = true;
            }
            if (n.type == AstNode::Type::FnCall && (n.value == "has" || n.value == "remove" ||
                    n.value == "keys" || n.value == "values")) {
                needsMap = true;
            }
            if (n.type == AstNode::Type::Defer) needsDefer = true;
            for (const AstNode& c : n.children) checkNeedsContainers(c);
            // Field and parameter defaults sit outside children: only a map literal
            // there is looked for, so a program without one emits what it did.
            std::function<bool(const AstNode&)> hasMapLit = [&](const AstNode& x) {
                if (x.type == AstNode::Type::ExprMapLiteral) return true;
                for (const AstNode& c : x.children) if (hasMapLit(c)) return true;
                return false;
            };
            for (const AstNode& d : n.paramDefaults) if (hasMapLit(d)) checkNeedsContainers(d);
            if (n.type == AstNode::Type::MatchArm) for (const AstNode& d : n.paramDefaults) checkNeedsContainers(d);
        };
        for (const AstNode& node : ast_) checkNeedsContainers(node);
        if (needsString && moduleCppIncludes.find("#include <string>\n") == std::string::npos) out << "#include <string>\n";
        if (needsVector && moduleCppIncludes.find("#include <vector>\n") == std::string::npos) out << "#include <vector>\n";
        if (needsMap && moduleCppIncludes.find("#include <map>\n") == std::string::npos) out << "#include <map>\n";
        // A marker, not the include: a program whose only function literals are handed to
        // xs.find / filter / ... names no std::function, and keeps the header out.
        if (needsFunctional && moduleCppIncludes.find("#include <functional>\n") == std::string::npos) out << kFunctionalMarker;
        // Float->string helper that matches io.print's "%g" formatting (e.g. 12.0 -> "12", not "12.000000").
        if (needsString && moduleCppIncludes.find("#include <cstdio>\n") == std::string::npos) out << "#include <cstdio>\n";
        if (needsCstdlib && moduleCppIncludes.find("#include <cstdlib>\n") == std::string::npos) out << "#include <cstdlib>\n";
        if (needsCstddef && moduleCppIncludes.find("#include <cstddef>\n") == std::string::npos) out << "#include <cstddef>\n";
        if (!moduleCppIncludes.empty() || !inlineCppHoisted.empty() || needsString || needsVector || needsMap || needsFunctional || needsCstdlib || needsCstddef) out << "\n";
        if (needsString) out << "[[maybe_unused]] static std::string __nexa_f2s(double __v) { char __b[32]; std::snprintf(__b, sizeof(__b), \"%g\", __v); return std::string(__b); }\n\n";
        // xs.sort(): kSortRuntime, put in after the emit only if a call reached it.
        if (needsVector) out << kSortMarker;
        if (needsFmt) out << kFmtRuntime;
        if (ownErrors_) {
            // With threads, each has its own error: one thread's throw is not another's.
            std::string rt = kOwnErrorsRuntime;
            if (cppUsage_.thread || buildDll_) {
                for (const char* v : {"static bool __nexa_err", "static std::string __nexa_err_msg"}) {
                    const size_t at = rt.find(v);
                    if (at != std::string::npos) rt.insert(at + 7, "thread_local ");
                }
            }
            out << rt;
        }
        if (ownErrors_ && !throwingDefers_.empty()) out << kOwnDeferRuntime;
        // The string methods a call reached (s.split, s.trim, ...), filled in after the emit.
        out << kStrMarker;
        if (needsCstr) out << "[[maybe_unused]] static std::string __nexa_cstr(const char* __p) { return __p ? std::string(__p) : std::string(); }\n\n";
        if (needsDefer) {
            // A defer runs its body when the guard is destroyed -- at block exit,
            // by any path, in reverse order of the defers in the block.
            // With C++'s exceptions, one thrown in a defer goes on to the catch around it, as
            // NexaC's own do: a destructor is noexcept unless it says otherwise.
            const bool deferMayThrow = !ownErrors_ && astUsesThrow(ast_);
            out << "template <class __NxF> struct __nexa_Defer {\n"
                   "    __NxF __f; bool __on;\n"
                   "    __nexa_Defer(__NxF __fn) : __f(__fn), __on(true) {}\n"
                   "    __nexa_Defer(__nexa_Defer&& __o) : __f(__o.__f), __on(__o.__on) { __o.__on = false; }\n"
                   "    __nexa_Defer(const __nexa_Defer&) = delete;\n"
                   "    __nexa_Defer& operator=(const __nexa_Defer&) = delete;\n"
                   << (deferMayThrow ? "    ~__nexa_Defer() noexcept(false) { if (__on) __f(); }\n"
                                     : "    ~__nexa_Defer() { if (__on) __f(); }\n")
                   << "};\n"
                   "template <class __NxF> __nexa_Defer<__NxF> __nexa_make_defer(__NxF __fn) { return __nexa_Defer<__NxF>(__fn); }\n\n";
        }

        bool wroteUserCppHeaders = false;
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::CppHeaderInclude) {
                out << node.value << "\n";
                wroteUserCppHeaders = true;
            }
        }
        if (wroteUserCppHeaders) out << "\n";
        // A value from a C/C++ header or inline C++ has a type NexaC guesses (int). Its
        // text -- to print it, add it to a string, put it in an f-string -- comes from
        // what C++ says it is instead: a std::string, a const char* (NULL is ""), a char,
        // a bool, a number (floats as Nexa prints them) or an enum.
        hasForeignCode_ = modules_.hasCppHeader() || modules_.hasInlineCpp();
        if (hasForeignCode_) out << kForeignTextRuntime;

        // Decide, once, which parameters can be bound by const reference instead of copied.
        // This has to happen before the first signature goes out, which is a struct's
        // in-body method declaration: a declaration and its out-of-line definition have to
        // agree, and C++ says so with "does not match any declaration".
        // Before any struct is emitted: a method parameter that names a shape
        // would otherwise fail while writing the C++ type.
        semCheckShapePlaces();
        semCheckTypeParams();
        analyzeParamPassing();

        // A struct that keys a map needs an order (std::map sorts its keys): field by
        // field, in the order written. Only those get one, and the structs inside them,
        // since a field such as a Result has no order of its own.
        std::set<std::string> keyStructs;
        {
            std::vector<std::string> types;
            std::function<void(const AstNode&)> gather = [&](const AstNode& n) {
                types.push_back(n.declType);
                types.push_back(n.fnReturnType);
                for (const std::string& t : n.paramTypes) types.push_back(t);
            };
            for (const AstNode& n : ast_) walkAstNode(n, gather);
            std::vector<std::string> todo;
            for (const std::string& t : types) {
                for (size_t at = t.find("map["); at != std::string::npos; at = t.find("map[", at + 4)) {
                    size_t depth = 0, end = at + 4;
                    for (; end < t.size(); ++end) {
                        if (t[end] == '[') depth++;
                        else if (t[end] == ']') { if (depth == 0) break; depth--; }
                    }
                    std::string key = t.substr(at + 4, end - at - 4);
                    if (isStructDeclType(key)) key = structNameFromDecl(key);
                    if (structFields_.count(key) && structCppNames_.count(key)) todo.push_back(key);
                }
            }
            while (!todo.empty()) {
                const std::string s = todo.back();
                todo.pop_back();
                if (!keyStructs.insert(s).second) continue;
                for (const auto& f : structFields_[s]) {
                    std::string ft = f.second;
                    if (isStructDeclType(ft)) ft = structNameFromDecl(ft);
                    if (structCppNames_.count(ft)) todo.push_back(ft);
                }
            }
        }

        // A struct may name one written later. A value field needs that struct
        // finished first; a pointer only needs the name. A cycle of value fields
        // has no layout. Source order is kept when it already works, so a program
        // that does not rely on this emits the same C++.
        std::map<std::string, const AstNode*> structByName;
        std::map<std::string, const AstNode*> enumByName;
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::StructDef) {
                if (node.typeParams.empty()) structByName[node.value] = &node;
            } else if (node.type == AstNode::Type::EnumDef) {
                if (node.typeParams.empty()) enumByName[node.value] = &node;
            }
        }
        for (const AstNode& node : structInst_) structByName[node.value] = &node;
        for (const AstNode& node : enumInst_) enumByName[node.value] = &node;
        std::set<std::string> structDone, enumDone, structForward;
        std::vector<std::string> structStack;
        std::set<std::string> structStackSet;

        auto emitEnumNow = [&](const AstNode& node) {
            const std::string& nexaName = node.value;
            std::string cppName = enumCppNames_.at(nexaName);
            if (!enumHasPayload(nexaName)) {
                out << "enum class " << cppName << " : int {\n";
                for (size_t i = 0; i < node.paramNames.size(); i++) {
                    out << "    " << node.paramNames[i];
                    if (i + 1 < node.paramNames.size()) out << ",";
                    out << "\n";
                }
                out << "};\n\n";
                return;
            }
            out << "struct " << cppName << " {\n";
            out << "    int __tag;\n";
            for (size_t vi = 0; vi < node.paramNames.size(); vi++) {
                const auto fields = enumPayloadFields(nexaName, node.paramNames[vi]);
                for (const EnumField& f : fields) {
                    out << "    " << nexaTypeToCpp(f.type) << " " << enumFieldCpp(nexaName, node.paramNames[vi], f.name) << ";\n";
                }
            }
            bool closure = false;
            for (size_t vi = 0; vi < node.paramNames.size() && !closure; vi++) {
                for (const EnumField& f : enumPayloadFields(nexaName, node.paramNames[vi])) {
                    std::set<std::string> seen;
                    if (typeHoldsClosure(f.type, seen)) closure = true;
                }
            }
            if (!closure) {
                out << "    bool operator==(const " << cppName << "& __o) const {\n";
                out << "        if (__tag != __o.__tag) return false;\n";
                for (size_t vi = 0; vi < node.paramNames.size(); vi++) {
                    const auto fields = enumPayloadFields(nexaName, node.paramNames[vi]);
                    if (fields.empty()) continue;
                    out << "        if (__tag == " << vi << ") return ";
                    for (size_t fi = 0; fi < fields.size(); fi++) {
                        if (fi) out << " && ";
                        std::string c = enumFieldCpp(nexaName, node.paramNames[vi], fields[fi].name);
                        out << c << " == __o." << c;
                    }
                    out << ";\n";
                }
                out << "        return true;\n";
                out << "    }\n";
                out << "    bool operator!=(const " << cppName << "& __o) const { return !(*this == __o); }\n";
            }
            out << "};\n\n";
        };
        auto emitStructNow = [&](const AstNode& node) {
            const std::string& nexaName = node.value;
            std::string cppName = structCppNames_.at(nexaName);
            out << "struct " << cppName << " {\n";
                for (size_t i = 0; i < node.paramNames.size(); i++) {
                    out << "    " << nexaTypeToCpp(node.paramTypes[i]) << " " << node.paramNames[i];
                    // A field default becomes a C++ default member initializer, so a plain
                    // `let p: Point;` and an aggregate `{}` both pick it up. The struct stays
                    // an aggregate in C++17, so `Point{a, b}` still works.
                    if (i < node.paramHasDefault.size() && node.paramHasDefault[i]) {
                        out << " = " << emitStructFieldDefault(node.paramDefaults[i], node.paramTypes[i]);
                    }
                    out << ";\n";
                }
                // A closure has no ==, so a struct holding one (anywhere inside it)
                // has none either.
                std::set<std::string> seen;
                if (structHoldsClosure(nexaName, seen)) {
                    for (const AstNode& meth : node.children) {
                        if (meth.type == AstNode::Type::Function) emitStructMethodDecl(out, meth);
                    }
                    out << "};\n\n";
                    return;
                }
                out << "    bool operator==(const " << cppName << "& __o) const {\n";
                if (node.paramNames.empty()) {
                    out << "        return true;\n";
                } else {
                    out << "        return ";
                    for (size_t i = 0; i < node.paramNames.size(); i++) {
                        if (i) out << " && ";
                        out << node.paramNames[i] << " == __o." << node.paramNames[i];
                    }
                    out << ";\n";
                }
                out << "    }\n";
                out << "    bool operator!=(const " << cppName << "& __o) const { return !(*this == __o); }\n";
                if (keyStructs.count(nexaName)) {
                    out << "    bool operator<(const " << cppName << "& __o) const {\n";
                    for (size_t i = 0; i < node.paramNames.size(); i++) {
                        const std::string& f = node.paramNames[i];
                        out << "        if (" << f << " < __o." << f << ") return true;\n";
                        out << "        if (__o." << f << " < " << f << ") return false;\n";
                    }
                    out << "        return false;\n";
                    out << "    }\n";
                }
                for (const AstNode& meth : node.children) {
                    if (meth.type == AstNode::Type::Function) emitStructMethodDecl(out, meth);
                }
                out << "};\n\n";
        };

        std::function<void(const std::string&)> emitEnumNamed;
        std::function<void(const std::string&)> emitStructNamed;
        emitEnumNamed = [&](const std::string& name) {
            if (!enumDone.insert(name).second) return;
            auto it = enumByName.find(name);
            if (it == enumByName.end()) return;
            if (enumHasPayload(name)) {
                std::function<void(const std::string&)> emitDeps = [&](const std::string& t) {
                    if (t.empty() || isPointerType(t)) return;
                    if (typeContainsEnumValue(t, name)) {
                        throw std::runtime_error(name + " holds " + name + " by value");
                    }
                    if (isStructDeclType(t)) {
                        const std::string sn = structNameFromDecl(t);
                        if (structStackSet.count(sn)) {
                            throw std::runtime_error(name + " holds " + sn + " by value, and " + sn + " holds " + name);
                        }
                        if (structByName.count(sn)) emitStructNamed(sn);
                        return;
                    }
                    if (isEnumDeclType(t)) {
                        const std::string en = enumNameFromDecl(t);
                        if (en != name) emitEnumNamed(en);
                        return;
                    }
                    if (nexaIsSliceType(t)) { emitDeps(nexaSliceElem(t)); return; }
                    if (nexaIsResultType(t)) { emitDeps(nexaResultInner(t)); return; }
                    if (nexaIsMapType(t)) {
                        std::string k, v;
                        if (nexaSplitMapType(t, k, v)) { emitDeps(k); emitDeps(v); }
                    }
                };
                for (const auto& vf : enumPayload_[name]) {
                    for (const EnumField& f : vf.second) emitDeps(f.type);
                }
            }
            emitEnumNow(*it->second);
        };
        // behindPointer: the immediate pointee of a pointer may be incomplete.
        // valueComplete: a by-value struct must be finished. A method's return
        // type may name an unfinished struct; a field, a parameter of another
        // type, a slice, a map or a Result may not. A method may take its own
        // struct by value (Point::span(Point)) — that is not a field cycle.
        std::function<void(const std::string&, bool, bool, std::map<std::string, bool>&,
                           std::vector<std::string>&, std::vector<std::string>&, std::set<std::string>&)> noteType;
        noteType = [&](const std::string& t, bool behindPointer, bool valueComplete,
                       std::map<std::string, bool>& structs, std::vector<std::string>& structOrder,
                       std::vector<std::string>& enums, std::set<std::string>& enumSeen) {
            if (t.empty()) return;
            if (isPointerType(t)) {
                noteType(pointerPointeeType(t), true, valueComplete, structs, structOrder, enums, enumSeen);
                return;
            }
            if (nexaIsSliceType(t)) {
                noteType(nexaSliceElem(t), false, true, structs, structOrder, enums, enumSeen);
                return;
            }
            if (nexaIsResultType(t)) {
                noteType(nexaResultInner(t), false, true, structs, structOrder, enums, enumSeen);
                return;
            }
            if (nexaIsMapType(t)) {
                std::string k, v;
                if (nexaSplitMapType(t, k, v)) {
                    noteType(k, false, true, structs, structOrder, enums, enumSeen);
                    noteType(v, false, true, structs, structOrder, enums, enumSeen);
                }
                return;
            }
            if (nexaIsFnType(t)) {
                std::vector<std::string> params;
                std::string ret;
                if (nexaSplitFnType(t, params, ret)) {
                    for (const std::string& p : params)
                        noteType(p, false, true, structs, structOrder, enums, enumSeen);
                    noteType(ret, false, true, structs, structOrder, enums, enumSeen);
                }
                return;
            }
            if (isStructDeclType(t)) {
                const std::string n = structNameFromDecl(t);
                if (!structByName.count(n)) return;
                const bool complete = !behindPointer && valueComplete;
                auto it = structs.find(n);
                if (it == structs.end()) {
                    structs[n] = complete;
                    structOrder.push_back(n);
                } else if (complete) {
                    it->second = true;
                }
                return;
            }
            if (isEnumDeclType(t)) {
                const std::string n = enumNameFromDecl(t);
                if (enumByName.count(n) && enumSeen.insert(n).second) enums.push_back(n);
            }
        };
        emitStructNamed = [&](const std::string& name) {
            if (structDone.count(name)) return;
            if (!structStackSet.insert(name).second) {
                const AstNode* at = structStack.empty() ? nullptr : structByName[structStack.back()];
                std::string msg;
                if (at && !at->srcFile.empty()) msg += at->srcFile + ": ";
                auto it = structStack.begin();
                for (; it != structStack.end(); ++it) if (*it == name) break;
                msg += "struct " + *it;
                if (it + 1 == structStack.end()) {
                    msg += " contains " + name + " by value";
                } else {
                    for (auto j = it + 1; j != structStack.end(); ++j)
                        msg += " contains " + *j + " by value, and " + *j;
                    msg += " contains " + name + " by value";
                }
                if (at && at->line) msg += " at line " + std::to_string(at->line);
                throw std::runtime_error(msg);
            }
            structStack.push_back(name);
            const AstNode& node = *structByName.at(name);
            std::map<std::string, bool> depKind;
            std::vector<std::string> depOrder, enumDeps;
            std::set<std::string> enumSeen;
            auto consider = [&](const std::string& t, bool valueComplete) {
                noteType(t, false, valueComplete, depKind, depOrder, enumDeps, enumSeen);
            };
            for (const std::string& ft : node.paramTypes) consider(ft, true);
            for (const AstNode& meth : node.children) {
                if (meth.type != AstNode::Type::Function) continue;
                for (const std::string& pt : meth.paramTypes) {
                    if (isStructDeclType(pt) && structNameFromDecl(pt) == name) continue;
                    consider(pt, true);
                }
                consider(meth.fnReturnType, false);
            }
            for (const std::string& e : enumDeps) emitEnumNamed(e);
            for (const std::string& d : depOrder) {
                if (depKind[d]) emitStructNamed(d);
            }
            for (const std::string& d : depOrder) {
                if (depKind[d] || d == name || structDone.count(d) || structForward.count(d)) continue;
                out << "struct " << structCppNames_.at(d) << ";\n";
                structForward.insert(d);
            }
            emitStructNow(node);
            structDone.insert(name);
            structStack.pop_back();
            structStackSet.erase(name);
        };

        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::StructDef) {
                if (node.typeParams.empty()) emitStructNamed(node.value);
            } else if (node.type == AstNode::Type::EnumDef) {
                if (node.typeParams.empty()) emitEnumNamed(node.value);
            }
        }
        for (const AstNode& node : structInst_) emitStructNamed(node.value);
        for (const AstNode& node : enumInst_) emitEnumNamed(node.value);

        varStructScopes_.clear();
        varStructScopes_.push_back({});
        buildFnOverloadTableAndInitGlobalNexaDecl();
        // Give every empty `[]` the element type of the place it was written, so
        // that the checks below and codegen both see []string rather than []int.
        stampEmptySliceLiterals();
        // Diagnose undefined names, redeclarations, bad initializers, unknown fields and
        // stray break/continue here, while a Nexa file and line are still attached to the
        // AST. Anything that survives this is the C++ backend's problem.
        checkSemantics();
        // A shape parameter is compiled once per struct that is actually passed.
        // Nothing here runs unless the program wrote a shape, and a function
        // that is never called is left out entirely.
        discoverShapes();
        for (const auto& kv : globalNexaDecl_) {
            if (isStructDeclType(kv.second)) {
                varStructScopes_[0][kv.first] = structNameFromDecl(kv.second);
            }
        }

        auto fnNameInitOnly = [&](const std::string& name) -> std::string {
            if (preserveNames_) return cppSafeName(name);
            return "__nexa_fn_" + std::to_string(slotForZeroArgFunctionNamed(name));
        };

        // Emit top-level items in source order: globals, file-scope inline_cpp!, functions, main
        std::map<std::string, std::string> globalVarMap;
        std::map<std::string, bool> globalVarIsString;
        std::map<std::string, bool> globalVarIsFloat;
        std::map<std::string, bool> globalVarIsChar;
        std::map<std::string, bool> globalVarIsBool;
        std::map<std::string, bool> globalVarIsEnum;
        std::map<std::string, bool> globalVarIsArray;
        std::map<std::string, bool> globalVarIsConst;
        int globalIdx = 0;
        bool justEmittedGlobal = false;
        bool wroteMain = false;

        // Emit forward declarations for every function so call sites can appear before
        // the function body. Without this, NexaC emits functions in source order with
        // no prototypes, which forces users to topologically order their definitions.
        {
            bool wroteAnyProto = false;
            for (size_t astIdx = 0; astIdx < ast_.size(); ++astIdx) {
                const AstNode& node = ast_[astIdx];
                if (node.type != AstNode::Type::Function) continue;
                if (node.isExtern) {
                    emitExternDecl(out, node);
                    wroteAnyProto = true;
                    continue;
                }
                const std::vector<ShapeSpec>* shapeSpecs = nullptr;
                size_t specCount = 1;
                if (fnHasShapeParams(node) || fnHasTypeParams(node)) {
                    shapeSpecs = shapeSpecsForAst(astIdx);
                    if (!shapeSpecs) continue;
                    specCount = shapeSpecs->size();
                }
                for (size_t spi = 0; spi < specCount; ++spi) {
                    AstNode rewritten;
                    const AstNode* emitPtr = &node;
                    if (shapeSpecs && !(*shapeSpecs)[spi].subst.empty()) {
                        rewritten = node;
                        substTypeTree(rewritten, (*shapeSpecs)[spi].subst);
                        auto by = paramByRef_.find(&node);
                        if (by != paramByRef_.end()) paramByRef_[&rewritten] = by->second;
                        emitPtr = &rewritten;
                    } else if (shapeSpecs) {
                        specAst_ = &node;
                        specTypes_ = (*shapeSpecs)[spi].types;
                    }
                    const AstNode& fn = *emitPtr;
                    std::string cppName = shapeSpecs ? (*shapeSpecs)[spi].cppName : cppFnNameForAstIndex(astIdx);
                    bool hasValRet = false, hasVoidRet = false;
                    stmtsClassifyReturns(fn.children, hasValRet, hasVoidRet);
                    std::string retCpp;
                    if (!fn.fnReturnType.empty()) {
                        if (fn.fnReturnType == "void") retCpp = "void";
                        else                              retCpp = nexaTypeToCpp(fn.fnReturnType);
                    } else {
                        retCpp = hasValRet ? "int" : "void";
                    }
                    out << ((buildDll_ && !shapeSpecs && !dllWrapsErrors(fn)) ? "extern \"C\" NEXA_EXPORT " : "static ") << retCpp << " " << cppName << "(";
                    for (size_t i = 0; i < fn.paramNames.size(); i++) {
                        if (i > 0) out << ", ";
                        std::string nexaT = "int";
                        if (i < fn.paramTypes.size() && !fn.paramTypes[i].empty()) {
                            nexaT = canonicalParamType(fn, i);
                        }
                        out << (buildDll_ ? dllExportParamCpp(nexaT) : paramSigCpp(fn, i));
                    }
                    out << ");\n";
                    wroteAnyProto = true;
                    if (emitPtr != &node) paramByRef_.erase(emitPtr);
                    specAst_ = nullptr;
                    specTypes_.clear();
                }
            }
            if (wroteAnyProto) out << "\n";
        }
        if (!methodTypeSpecs_.empty()) {
            for (const MethodTypeSpec& sp : methodTypeSpecs_) {
                AstNode rewritten = *sp.method;
                substTypeTree(rewritten, sp.subst);
                bool voidFn = false;
                std::string retCpp = structMethodReturnCpp(rewritten, &voidFn);
                const std::string& structCpp = structCppNames_.at(sp.structName);
                out << "static " << retCpp << " " << sp.cppName << "(" << structCpp << "& __nexa_self";
                for (size_t i = 0; i < rewritten.paramNames.size(); i++) {
                    out << ", " << paramSigCpp(rewritten, i);
                }
                out << ");\n";
            }
            out << "\n";
        }
        for (size_t astIdx = 0; astIdx < ast_.size(); ++astIdx) {
            const AstNode& node = ast_[astIdx];
            // A global let's initializer is at file scope, where C++ has no statement-expressions.
            emitAtFileScope_ = node.type == AstNode::Type::Variable;
            if (emitAtFileScope_) {
                // ... and it reads the globals: let loud = words.join(",") calls a []string's join.
                nexaDeclStack_.clear();
                nexaDeclStack_.push_back(globalNexaDecl_);
            }
            if (node.type == AstNode::Type::Include || node.type == AstNode::Type::CppHeaderInclude) {
                continue;
            }
            if (node.type != AstNode::Type::Variable) {
                if (justEmittedGlobal) {
                    out << "\n";
                    justEmittedGlobal = false;
                }
            }
            if (node.type != AstNode::Type::Variable && node.type != AstNode::Type::InlineCpp &&
                node.type != AstNode::Type::InlineAsm &&
                node.type != AstNode::Type::Function && node.type != AstNode::Type::MainFunction &&
                node.type != AstNode::Type::StructDef && node.type != AstNode::Type::EnumDef) {
                continue;
            }
            if (node.type == AstNode::Type::StructDef || node.type == AstNode::Type::EnumDef) {
                continue;
            }
            if (node.type == AstNode::Type::InlineCpp) {
                emitInlineCppFileScope(out, stripInlineCppIncludeLines(node.value));
                out << "\n";
                continue;
            }
            if (node.type == AstNode::Type::InlineAsm) {
                out << "__asm__(" << asmTemplate(node, false) << ");\n";
                continue;
            }
            if (node.type == AstNode::Type::Function) {
                if (node.isExtern) continue;
                const std::vector<ShapeSpec>* shapeSpecs = nullptr;
                size_t specCount = 1;
                if (fnHasShapeParams(node) || fnHasTypeParams(node)) {
                    shapeSpecs = shapeSpecsForAst(astIdx);
                    if (!shapeSpecs) continue;
                    specCount = shapeSpecs->size();
                }
                for (size_t spi = 0; spi < specCount; ++spi) {
                AstNode rewritten;
                const AstNode* emitPtr = &node;
                if (shapeSpecs && !(*shapeSpecs)[spi].subst.empty()) {
                    rewritten = node;
                    substTypeTree(rewritten, (*shapeSpecs)[spi].subst);
                    auto by = paramByRef_.find(&node);
                    if (by != paramByRef_.end()) paramByRef_[&rewritten] = by->second;
                    emitPtr = &rewritten;
                } else if (shapeSpecs) {
                    specAst_ = &node;
                    specTypes_ = (*shapeSpecs)[spi].types;
                }
                const AstNode& fn = *emitPtr;
                std::string cppName = shapeSpecs ? (*shapeSpecs)[spi].cppName : cppFnNameForAstIndex(astIdx);
                bool hasValRet = false, hasVoidRet = false;
                stmtsClassifyReturns(fn.children, hasValRet, hasVoidRet);
                if (hasValRet && hasVoidRet) {
                    throw std::runtime_error("function '" + fn.value + "' mixes 'return;' and 'return expr;'");
                }
                bool voidFn = false;
                std::string retCpp;
                if (!fn.fnReturnType.empty()) {
                    if (fn.fnReturnType == "void") {
                        if (hasValRet) {
                            throw std::runtime_error("cannot return a value from void function '" + fn.value + "'");
                        }
                        voidFn = true;
                        retCpp = "void";
                    } else {
                        if (hasVoidRet) {
                            throw std::runtime_error(
                                "return with no value in function '" + fn.value + "' that returns " + fn.fnReturnType);
                        }
                        voidFn = false;
                        retCpp = nexaTypeToCpp(fn.fnReturnType);
                    }
                } else {
                    voidFn = !hasValRet;
                    retCpp = hasValRet ? "int" : "void";
                }
                out << ((buildDll_ && !shapeSpecs && !dllWrapsErrors(fn)) ? "extern \"C\" NEXA_EXPORT " : "static ") << retCpp << " " << cppName << "(";
                std::map<std::string, std::string> varMap = globalVarMap;
                int varIdx = 0;
                std::vector<std::pair<std::string, std::string>> dllStringParams;
                for (size_t i = 0; i < fn.paramNames.size(); i++) {
                    if (i > 0) out << ", ";
                    std::string pname = preserveNames_ ? preservedVarName(fn.paramNames[i], varMap) : ("__nexa_param_" + std::to_string(i));
                    std::string nexaT = "int";
                    if (i < fn.paramTypes.size() && !fn.paramTypes[i].empty()) {
                        nexaT = canonicalParamType(fn, i);
                    }
                    if (buildDll_ && nexaT == "string") {
                        std::string cname = "__nexa_c_" + pname;
                        out << "const char* " << cname;
                        dllStringParams.push_back({pname, cname});
                    } else {
                        out << paramSigCpp(fn, i) << " " << pname;
                    }
                    varMap[fn.paramNames[i]] = pname;
                }
                out << ") {\n";
                for (const auto& sp : dllStringParams) {
                    out << "    std::string " << sp.first << " = " << sp.second << " ? " << sp.second << " : \"\";\n";
                }
                varIdx = static_cast<int>(fn.paramNames.size());
                std::map<std::string, bool> varIsString = globalVarIsString;
                std::map<std::string, bool> varIsConst = globalVarIsConst;
                std::map<std::string, bool> varIsFloat = globalVarIsFloat;
                std::map<std::string, bool> varIsChar = globalVarIsChar;
                std::map<std::string, bool> varIsBool = globalVarIsBool;
                std::map<std::string, bool> varIsEnum = globalVarIsEnum;
                for (size_t i = 0; i < fn.paramNames.size(); i++) {
                    bool isStr = (i < fn.paramTypes.size() && fn.paramTypes[i] == "string");
                    varIsString[fn.paramNames[i]] = isStr;
                    varIsFloat[fn.paramNames[i]] = (i < fn.paramTypes.size() && nexaIsFloatType(fn.paramTypes[i]));
                    varIsChar[fn.paramNames[i]] = (i < fn.paramTypes.size() && fn.paramTypes[i] == "char");
                    varIsBool[fn.paramNames[i]] = (i < fn.paramTypes.size() && fn.paramTypes[i] == "bool");
                    varIsEnum[fn.paramNames[i]] = (i < fn.paramTypes.size() && isEnumDeclType(fn.paramTypes[i]));
                }
                varStructPush();
                for (size_t i = 0; i < fn.paramNames.size(); i++) {
                    std::string pt = canonicalParamType(fn, i);
                    if (isStructDeclType(pt)) {
                        varStructDeclare(fn.paramNames[i], structNameFromDecl(pt));
                    }
                }
                nexaDeclStack_.push_back(globalNexaDecl_);
                for (size_t i = 0; i < fn.paramNames.size(); i++) {
                    nexaDeclStack_.back()[fn.paramNames[i]] = canonicalParamType(fn, i);
                }
                emitFnRet_ = voidFn ? EmitFnRet::VoidFn : EmitFnRet::IntFn;
                tryFnRet_ = fn.fnReturnType; tryFnName_ = fn.value; tryInMain_ = false;
                inferredIntFn_ = (fn.fnReturnType.empty() && hasValRet) ? fn.value : std::string();
                emitBlockStatements(out, fn.children, varMap, varIdx, varIsString, varIsConst, varIsFloat,
                                    varIsChar, varIsBool, varIsEnum);
                emitFnRet_ = EmitFnRet::Main;
                tryInMain_ = true; tryFnRet_.clear(); tryFnName_.clear();
                inferredIntFn_.clear();
                nexaDeclStack_.pop_back();
                varStructPop();
                emitImplicitFnTail(out, fn, hasValRet);
                out << "}\n\n";
                if (!shapeSpecs && dllWrapsErrors(fn)) {
                    out << "extern \"C\" NEXA_EXPORT " << retCpp << " " << cppSafeName(fn.value) << "(";
                    std::string args;
                    for (size_t i = 0; i < fn.paramNames.size(); i++) {
                        std::string nexaT = "int";
                        if (i < fn.paramTypes.size() && !fn.paramTypes[i].empty()) nexaT = canonicalParamType(fn, i);
                        const std::string a = "__nexa_a" + std::to_string(i);
                        out << (i ? ", " : "") << (nexaT == "string" ? std::string("const char*") : paramSigCpp(fn, i)) << " " << a;
                        args += (i ? ", " : "") + a;
                    }
                    const std::string call = cppName + "(" + args + ")";
                    const std::string chk = "if (__builtin_expect(__nexa_err, 0)) { __nexa_uncaught(); std::exit(1); }";
                    if (voidFn) out << ") {\n    " << call << ";\n    " << chk << "\n}\n\n";
                    else out << ") {\n    auto __nexa_r = " << call << ";\n    " << chk << "\n    return __nexa_r;\n}\n\n";
                }
                if (emitPtr != &node) paramByRef_.erase(emitPtr);
                specAst_ = nullptr;
                specTypes_.clear();
                }
                continue;
            }
            if (node.type == AstNode::Type::MainFunction) {
                if (!buildDll_) {
                    wroteMain = true;
                    const bool sliceMain = node.paramNames.size() == 1 && node.paramTypes.size() == 1 &&
                                           node.paramTypes[0] == "[]string";
                    if (!node.paramNames.empty() && !sliceMain) {
                        throw std::runtime_error(
                            "main(...) only supports an optional single parameter (args: []string)");
                    }
                    bool mainValRet = false, mainVoidRet = false;
                    stmtsClassifyReturns(node.children, mainValRet, mainVoidRet);
                    if (mainValRet && mainVoidRet) {
                        throw std::runtime_error("main mixes 'return;' and 'return expr;'");
                    }
                    // main may return any type. int is the exit code and void exits 0,
                    // both written straight into C++'s main. Any other type is main's
                    // body as a closure that C++'s main calls: an integer it returns is
                    // the exit code, a Result's error is printed and exits 1, and any
                    // other value is dropped.
                    const std::string& mainRet = node.fnReturnType;
                    const bool typedMain = !mainRet.empty() && mainRet != "void" && mainRet != "int";
                    if (mainRet == "void") {
                        if (mainValRet) throw std::runtime_error("cannot return a value from void main()");
                    } else if (!mainRet.empty() && mainVoidRet) {
                        throw std::runtime_error("return with no value in main, which returns " + mainRet);
                    }
                    const bool mainExits = typedMain && !nexaIsResultType(mainRet) && stmtsHaveTry(node.children);
                    if (mainExits) out << "#include <cstdlib>\n";
                    if (sliceMain) {
                        out << "int main(int argc, char** argv) {\n";
                    } else {
                        out << "int main() {\n";
                    }
                    std::map<std::string, std::string> varMap = globalVarMap;
                    int varIdx = 0;
                    std::map<std::string, bool> varIsString = globalVarIsString;
                    std::map<std::string, bool> varIsConst = globalVarIsConst;
                    std::map<std::string, bool> varIsFloat = globalVarIsFloat;
                    std::map<std::string, bool> varIsChar = globalVarIsChar;
                    std::map<std::string, bool> varIsBool = globalVarIsBool;
                    std::map<std::string, bool> varIsEnum = globalVarIsEnum;
                    if (sliceMain) {
                        std::string aname = preserveNames_ ? preservedVarName(node.paramNames[0], varMap) : "__nexa_var_0";
                        varMap[node.paramNames[0]] = aname;
                        varIsString[node.paramNames[0]] = true;
                        varIdx = 1;
                        out << "    std::vector<std::string> " << aname << ";\n";
                        out << "    " << aname << ".reserve(static_cast<size_t>(argc));\n";
                        out << "    for (int __nexa_ai = 0; __nexa_ai < argc; ++__nexa_ai) {\n";
                        out << "        " << aname << ".emplace_back(argv[__nexa_ai] ? argv[__nexa_ai] : \"\");\n";
                        out << "    }\n";
                    }
                    varStructPush();
                    nexaDeclStack_.push_back(globalNexaDecl_);
                    if (sliceMain) {
                        nexaDeclStack_.back()[node.paramNames[0]] = "[]string";
                    }
                    emitFnRet_ = EmitFnRet::Main;
                    mainRetType_ = (mainRet == "void") ? std::string() : mainRet;
                    if (typedMain) {
                        out << "    auto __nexa_main = [&]() -> " << nexaTypeToCpp(mainRet)
                            << (ownErrors_ ? " /*__nexa_fnbody*/{\n" : " {\n");
                        emitFnRet_ = EmitFnRet::IntFn;
                        tryFnRet_ = mainRet; tryFnName_ = "main";
                        tryInMain_ = !nexaIsResultType(mainRet);
                        tryMainExit_ = tryInMain_;
                    }
                    emitBlockStatements(out, node.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum);
                    emitFnRet_ = EmitFnRet::Main;
                    tryInMain_ = true; tryMainExit_ = false; tryFnRet_.clear(); tryFnName_.clear();
                    mainRetType_.clear();
                    nexaDeclStack_.pop_back();
                    varStructPop();
                    if (typedMain) {
                        if (!stmtsEndWithReturn(node.children)) emitDefaultReturnForNexaFn(out, mainRet);
                        out << "    };\n";
                        if (nexaIsResultType(mainRet)) {
                            out << "    auto __nexa_main_r = __nexa_main();\n";
                            out << "    if (!__nexa_main_r.ok()) { std::fflush(stdout); std::fputs(\"error: \", stderr); "
                                   "std::fputs(__nexa_main_r.error().c_str(), stderr); std::fputc('\\n', stderr); return 1; }\n";
                            out << "    return 0;\n";
                        } else if (nexaIsNumericIntType(mainRet)) {
                            out << "    return static_cast<int>(__nexa_main());\n";
                        } else {
                            out << "    (void)__nexa_main();\n";
                            out << "    return 0;\n";
                        }
                    } else if (!stmtsEndWithReturn(node.children)) {
                        out << "    return 0;\n";
                    }
                    out << "}\n";
                }
                continue;
            }
            if (node.initFromReadln) {
                throw std::runtime_error("Global variable cannot use io.readln()");
            }
            if (node.initFromFileRead) {
                throw std::runtime_error("Global variable cannot use file.read()");
            }
            if (node.initFromDllLoad) {
                throw std::runtime_error("Global variable cannot use dll.load()");
            }
            std::string vname = preserveNames_ ? preservedVarName(node.value, globalVarMap) : ("__nexa_g_" + std::to_string(globalIdx++));
            if (!node.children.empty() && node.children[0].type == AstNode::Type::OsGetenv &&
                node.children[0].children.empty()) {
                const std::string& envName = node.children[0].value;
                out << "const char* __nexa_ge_" << globalIdx << " = getenv(\"" << escapeString(envName) << "\");\n";
                out << "std::string " << vname << " = __nexa_ge_" << globalIdx << " ? __nexa_ge_" << globalIdx << " : \"\";\n";
                globalVarMap[node.value] = globalUseName(vname);
                globalCppNames_.insert(globalUseName(vname));
                globalVarIsString[node.value] = true;
                globalVarIsArray[node.value] = false;
                globalIdx++;
                justEmittedGlobal = true;
                continue;
            }
            if (!node.children.empty() && node.children[0].type == AstNode::Type::OsPlatform) {
                out << "std::string " << vname << " = __nexa_os_platform();\n";
                globalVarMap[node.value] = globalUseName(vname);
                globalCppNames_.insert(globalUseName(vname));
                globalVarIsString[node.value] = true;
                globalVarIsArray[node.value] = false;
                justEmittedGlobal = true;
                continue;
            }
            if (!node.children.empty() && node.children[0].type == AstNode::Type::OsExeDir) {
                out << "std::string " << vname << " = __nexa_exe_dir();\n";
                globalVarMap[node.value] = globalUseName(vname);
                globalCppNames_.insert(globalUseName(vname));
                globalVarIsString[node.value] = true;
                globalVarIsArray[node.value] = false;
                justEmittedGlobal = true;
                continue;
            }
            if (!node.children.empty() && node.children[0].type == AstNode::Type::OsGetProcessId) {
                std::string rhs = emitExpr(node.children[0], globalVarMap, &globalVarIsString, &globalVarIsFloat,
                                           &globalVarIsChar, &globalVarIsBool);
                if (!node.declType.empty() && node.declType == "string") {
                    out << "std::string " << vname << " = std::to_string(" << rhs << ");\n";
                    globalVarIsString[node.value] = true;
                } else {
                    out << "int " << vname << " = " << rhs << ";\n";
                    globalVarIsString[node.value] = false;
                }
                globalVarMap[node.value] = globalUseName(vname);
                globalCppNames_.insert(globalUseName(vname));
                globalVarIsArray[node.value] = false;
                justEmittedGlobal = true;
                continue;
            }
            globalVarMap[node.value] = globalUseName(vname);
                globalCppNames_.insert(globalUseName(vname));
            globalVarIsConst[node.value] = node.isConst;
            globalVarIsFloat[node.value] = nexaIsFloatType(node.declType) || node.initIsFloat;
            globalVarIsChar[node.value] = (!node.declType.empty() && node.declType == "char") || node.initIsChar;
            globalVarIsBool[node.value] = (!node.declType.empty() && node.declType == "bool") || node.initIsBool;
            globalVarIsEnum[node.value] = !node.declType.empty() && isEnumDeclType(node.declType);
            bool isArray = node.initFromArray || (!node.children.empty() && node.children[0].type == AstNode::Type::ExprArrayLiteral);
            bool isStrArr = isArray && !node.children.empty() && arrayInitProducesString(node.children[0], globalVarIsString);
            bool isStr = !isPointerType(node.declType) && !isStructDeclType(node.declType) && !isEnumDeclType(node.declType) && (!node.declType.empty() ? (node.declType == "string") : (node.initUninitialized || (!node.initIsInt && !node.initIsBool && !node.initIsFloat && !node.initIsChar && !isArray && node.children.empty()) || (!node.children.empty() && (exprProducesString(node.children[0]) || isStrArr))));
            if (node.declType.empty() && !isArray && !node.children.empty()) {
                std::string it = inferExprNexaType(node.children[0]);
                if (it == "string") isStr = true;
                else if (nexaIsNumericIntType(it) || isPointerType(it) || it == "char" || nexaIsFloatType(it) || it == "bool") isStr = false;
            }
            globalVarIsString[node.value] = isStr;
            globalVarIsArray[node.value] = isArray || node.isFixedArray;
            if (node.initUninitialized) {
                std::string c = node.isConst ? "const " : "";
                if (node.isFixedArray) {
                    if (isStructDeclType(node.declType) || isCppDeclType(node.declType)) {
                        out << c << nexaTypeToCpp(node.declType) << " " << vname << "[" << node.arraySize << "]{};\n";
                    } else {
                        std::string cppType = nexaTypeToCpp(node.declType);
                        out << c << cppType << " " << vname << "[" << node.arraySize << "];\n";
                    }
                } else if (!node.declType.empty() && isPointerType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = nullptr;\n";
                } else if (!node.declType.empty() && nexaIsNumericIntType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = 0;\n";
                } else if (!node.declType.empty() && node.declType == "bool") {
                    out << c << "bool " << vname << " = false;\n";
                } else if (!node.declType.empty() && node.declType == "float") {
                    out << c << "double " << vname << " = 0.0;\n";
                } else if (!node.declType.empty() && node.declType == "float32") {
                    out << c << "float " << vname << " = 0.0f;\n";
                } else if (!node.declType.empty() && node.declType == "char") {
                    out << c << "char " << vname << " = '\\0';\n";
                } else if (!node.declType.empty() && isStructDeclType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << "{};\n";
                } else if (!node.declType.empty() && isCppDeclType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << "{};\n";
                } else if (!node.declType.empty() && isEnumDeclType(node.declType)) {
                    std::string en = enumNameFromDecl(node.declType);
                    std::string cpp = enumCppNames_.at(en);
                    if (enumHasPayload(en)) out << c << cpp << " " << vname << " = {};\n";
                    else out << c << cpp << " " << vname << " = " << cpp << "::" << enumFirstVariant_.at(en) << ";\n";
                } else if (!node.declType.empty() && (nexaIsSliceType(node.declType) || nexaIsMapType(node.declType) || nexaIsFnType(node.declType) || nexaIsResultType(node.declType) || node.declType == "json")) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << ";\n";
                } else {
                    out << c << "std::string " << vname << ";\n";
                }
            } else if (isArray && !node.children.empty()) {
                std::string c = node.isConst ? "const " : "";
                std::string decl = nexaDeclFromVariableAst(node);
                if (!nexaIsSliceType(decl)) decl = arrayInitProducesString(node.children[0], globalVarIsString) ? "[]string" : "[]int";
                out << c << nexaTypeToCpp(decl) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
            } else if (!node.children.empty()) {
                std::string c = node.isConst ? "const " : "";
                if (!node.declType.empty() && isPointerType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else if (!node.declType.empty() && nexaIsNumericIntType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else if (!node.declType.empty() && isEnumDeclType(node.declType)) {
                    std::string en = enumNameFromDecl(node.declType);
                    out << c << enumCppNames_.at(en) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else if (!node.declType.empty() && isStructDeclType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else if (!node.declType.empty() && isCppDeclType(node.declType)) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else if (!node.declType.empty() && (nexaIsSliceType(node.declType) || nexaIsMapType(node.declType) || nexaIsFnType(node.declType) || nexaIsResultType(node.declType) || node.declType == "json")) {
                    out << c << nexaTypeToCpp(node.declType) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                } else {
                    bool useBool = !node.declType.empty() ? (node.declType == "bool") : node.initIsBool;
                    bool useInt = !node.declType.empty() ? nexaIsNumericIntType(node.declType) : node.initIsInt;
                    bool useFloat = !node.declType.empty() ? nexaIsFloatType(node.declType) : node.initIsFloat;
                    bool use32 = node.declType == "float32";
                    bool useChar = !node.declType.empty() ? (node.declType == "char") : node.initIsChar;
                    std::string inferred;
                    if (node.declType.empty() && !node.children.empty()) {
                        inferred = inferExprNexaType(node.children[0]);
                        if (inferred == "string") {
                            useInt = false;
                            useFloat = false;
                            useChar = false;
                            useBool = false;
                        } else if (nexaIsFloatType(inferred)) {
                            useFloat = true;
                            use32 = inferred == "float32";
                            useInt = false;
                        } else if (inferred == "bool") {
                            useBool = true;
                            useInt = false;
                        } else if (inferred == "char") {
                            useChar = true;
                            useInt = false;
                        }
                    }
                    if (!inferred.empty() && isPointerType(inferred)) {
                        out << c << nexaTypeToCpp(inferred) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                    } else if (!inferred.empty() && nexaIsNumericIntType(inferred)) {
                        out << c << nexaTypeToCpp(inferred) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                    } else if (!inferred.empty() && isEnumDeclType(inferred) && enumHasPayload(enumNameFromDecl(inferred))) {
                        out << c << nexaTypeToCpp(inferred) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                    } else if (!inferred.empty() && (nexaIsFnType(inferred) || nexaIsSliceType(inferred) || nexaIsMapType(inferred) || nexaIsResultType(inferred) || isStructDeclType(inferred) || inferred == "json")) {
                        out << c << nexaTypeToCpp(inferred) << " " << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                    } else {
                        std::string cppType = c + (useBool ? "bool " : useFloat ? (use32 ? "float " : "double ") : useChar ? "char " : (useInt ? "int " : "std::string "));
                        out << cppType << vname << " = " << globalInitCpp(node, globalVarMap, globalVarIsString, globalVarIsFloat, globalVarIsChar, globalVarIsBool) << ";\n";
                    }
                }
            } else if (node.initIsBool || (!node.declType.empty() && node.declType == "bool")) {
                std::string c = node.isConst ? "const " : "";
                out << c << "bool " << vname << " = " << (node.initValue == "true" ? "true" : "false") << ";\n";
            } else if (node.initIsInt || (!node.declType.empty() && nexaIsNumericIntType(node.declType))) {
                std::string c = node.isConst ? "const " : "";
                std::string cppT = (!node.declType.empty() && nexaIsNumericIntType(node.declType)) ? nexaTypeToCpp(node.declType) : "int";
                out << c << cppT << " " << vname << " = " << emitIntLiteral(node.initValue) << ";\n";
            } else {
                std::string c = node.isConst ? "const " : "";
                out << c << "std::string " << vname << " = " << emitCppStringValue(node.initValue) << ";\n";
            }
            justEmittedGlobal = true;
        }
        emitAtFileScope_ = false;

        // Method bodies after every global, so a method can use one; each is
        // declared in its struct, so what calls it earlier already compiles.
        {
            GlobalScope g{&globalVarMap, &globalVarIsString, &globalVarIsConst, &globalVarIsFloat,
                          &globalVarIsChar, &globalVarIsBool, &globalVarIsEnum};
            for (const MethodTypeSpec& sp : methodTypeSpecs_) {
                AstNode rewritten = *sp.method;
                substTypeTree(rewritten, sp.subst);
                bool voidFn = false;
                std::string retCpp = structMethodReturnCpp(rewritten, &voidFn);
                bool hasValRet = false, hasVoidRet = false;
                stmtsClassifyReturns(rewritten.children, hasValRet, hasVoidRet);
                const std::string& structCpp = structCppNames_.at(sp.structName);
                out << retCpp << " " << sp.cppName << "(" << structCpp << "& __nexa_self";
                std::map<std::string, std::string> varMap;
                if (g.varMap) varMap = *g.varMap;
                varMap["self"] = "__nexa_self";
                for (size_t i = 0; i < rewritten.paramNames.size(); i++) {
                    std::string pname = preserveNames_
                        ? preservedVarName(rewritten.paramNames[i], varMap)
                        : ("__nexa_param_" + std::to_string(i));
                    out << ", " << paramSigCpp(rewritten, i) << " " << pname;
                    varMap[rewritten.paramNames[i]] = pname;
                }
                out << ") {\n";
                int varIdx = static_cast<int>(rewritten.paramNames.size());
                std::map<std::string, bool> varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum;
                if (g.isString) varIsString = *g.isString;
                if (g.isConst) varIsConst = *g.isConst;
                if (g.isFloat) varIsFloat = *g.isFloat;
                if (g.isChar) varIsChar = *g.isChar;
                if (g.isBool) varIsBool = *g.isBool;
                if (g.isEnum) varIsEnum = *g.isEnum;
                for (size_t i = 0; i < rewritten.paramNames.size(); i++) {
                    const std::string& pt = canonicalParamType(rewritten, i);
                    varIsString[rewritten.paramNames[i]] = (pt == "string");
                    varIsFloat[rewritten.paramNames[i]] = nexaIsFloatType(pt);
                    varIsChar[rewritten.paramNames[i]] = (pt == "char");
                    varIsBool[rewritten.paramNames[i]] = (pt == "bool");
                    varIsEnum[rewritten.paramNames[i]] = isEnumDeclType(pt);
                }
                varStructPush();
                for (size_t i = 0; i < rewritten.paramNames.size(); i++) {
                    if (isStructDeclType(canonicalParamType(rewritten, i))) {
                        varStructDeclare(rewritten.paramNames[i],
                                         structNameFromDecl(canonicalParamType(rewritten, i)));
                    }
                }
                nexaDeclStack_.push_back(globalNexaDecl_);
                for (size_t i = 0; i < rewritten.paramNames.size(); i++) {
                    nexaDeclStack_.back()[rewritten.paramNames[i]] = canonicalParamType(rewritten, i);
                }
                nexaDeclStack_.back()["self"] = "struct:" + sp.structName;
                varStructDeclare("self", sp.structName);
                methodSelfType_ = "struct:" + sp.structName;
                emitFnRet_ = voidFn ? EmitFnRet::VoidFn : EmitFnRet::IntFn;
                tryFnRet_ = rewritten.fnReturnType;
                tryFnName_ = rewritten.value;
                tryInMain_ = false;
                inferredIntFn_ = (rewritten.fnReturnType.empty() && hasValRet) ? rewritten.value : std::string();
                emitBlockStatements(out, rewritten.children, varMap, varIdx, varIsString, varIsConst,
                                    varIsFloat, varIsChar, varIsBool, varIsEnum);
                emitFnRet_ = EmitFnRet::Main;
                tryInMain_ = true;
                tryFnRet_.clear();
                tryFnName_.clear();
                inferredIntFn_.clear();
                methodSelfType_.clear();
                nexaDeclStack_.pop_back();
                varStructPop();
                emitImplicitFnTail(out, rewritten, hasValRet);
                out << "}\n\n";
            }
            for (const AstNode& node : ast_) {
                if (node.type != AstNode::Type::StructDef || !node.typeParams.empty()) continue;
                std::string cppName = structCppNames_.at(node.value);
                for (const AstNode& meth : node.children) {
                    if (meth.type == AstNode::Type::Function) emitStructMethodBody(out, meth, cppName, &g);
                }
            }
            for (const AstNode& node : structInst_) {
                std::string cppName = structCppNames_.at(node.value);
                for (const AstNode& meth : node.children) {
                    if (meth.type == AstNode::Type::Function) emitStructMethodBody(out, meth, cppName, &g);
                }
            }
        }

        // Emit DLL/SO loader hook: auto-call __init__ when library is loaded
        if (buildDll_) {
            bool hasInit = false;
            for (const AstNode& node : ast_) {
                if (node.type == AstNode::Type::Function && node.value == "__init__") {
                    hasInit = true;
                    break;
                }
            }
            if (hasInit) {
                for (const AstNode& node : ast_) {
                    if (node.type == AstNode::Type::Function && node.value == "__init__" && !node.paramNames.empty()) {
                        throw std::runtime_error("fn __init__() must have no parameters for DLL/SO auto-init");
                    }
                }
                std::string initName = fnNameInitOnly("__init__");
                // Call __init__ off the loader lock. A direct call from DllMain
                // deadlocks if it loads a library, takes a lock, or waits on a
                // thread (that thread cannot start until DllMain returns).
                out << "#ifdef _WIN32\n";
                out << "#include <windows.h>\n";
                out << "static DWORD WINAPI __nexa_dll_init_thread(LPVOID) {\n";
                out << "    " << initName << "();\n";
                out << "    return 0;\n";
                out << "}\n";
                out << "BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved) {\n";
                out << "    (void)lpvReserved;\n";
                out << "    if (fdwReason == DLL_PROCESS_ATTACH) {\n";
                out << "        DisableThreadLibraryCalls(hinstDLL);\n";
                out << "        HANDLE __nexa_init_th = CreateThread(NULL, 0, __nexa_dll_init_thread, NULL, 0, NULL);\n";
                out << "        if (__nexa_init_th) CloseHandle(__nexa_init_th);\n";
                out << "    }\n";
                out << "    return TRUE;\n";
                out << "}\n";
                out << "#else\n";
                out << "__attribute__((constructor))\n";
                out << "static void __nexa_auto_init(void) {\n";
                out << "    " << initName << "();\n";
                out << "}\n";
                out << "#endif\n\n";
            }
        }

        // If no fn main() and no C++ main from file-scope inline, but fn __init__() exists (exe entry), call __init__ from main.
        if (!buildDll_) {
            if (!wroteMain) {
                bool hasInitOnly = false;
                for (const AstNode& node : ast_) {
                    if (node.type == AstNode::Type::Function && node.value == "__init__") {
                        hasInitOnly = true;
                        break;
                    }
                }
                if (hasInitOnly) {
                    out << "int main() {\n";
                    out << "    " << fnNameInitOnly("__init__") << "();\n";
                    out << "    return 0;\n";
                    out << "}\n";
                }
            }
        }

        // Strip first, then dedup. A header that two runtime blocks both need
        // is written by both -- std/gfx and std/time each want <windows.h> --
        // and whether the two copies are duplicates is a question that can only
        // be answered once the platform ladders are gone: before the strip the
        // gfx copy sits inside `#elif defined(_WIN32)` and std/time's inside its
        // own, so neither counts as unconditional and neither is dropped. After
        // it, on a Windows build, both are plain lines in a flat file and the
        // second goes. On a build where only one branch survives, only one copy
        // was ever there to keep.
        std::string src = out.str();
        {
            // Filled in before the dedup, so a line the marker sat in front of is read as itself.
            const size_t at = src.find(kNoneMarker);
            if (at != std::string::npos) src.replace(at, std::string(kNoneMarker).size(), needNoneFail_ ? kNoneRuntime : "");
            const size_t sat = src.find(kSortMarker);
            if (sat != std::string::npos) src.replace(sat, std::string(kSortMarker).size(), needSort_ ? kSortRuntime : "");
            const size_t strat = src.find(kStrMarker);
            if (strat != std::string::npos) {
                std::string defs;
                // A piece of a string being built or printed: a string's bytes, or a C
                // string's (a literal, or a ?: of two).
                // A number or a char is written into the piece's own b[], with p null, so
                // a copy of the piece keeps its text. 320: std::to_string's %f of the largest
                // double is 316 characters.
                if (strHelpers_.count("cat") || strHelpers_.count("put")) {
                    defs += "#include <cstdio>\n"
                            "struct __nexa_sv { const char* p; size_t n; char b[320]; __nexa_sv() : p(nullptr), n(0) {} "
                            "__nexa_sv(const std::string& __s) : p(__s.data()), n(__s.size()) {} "
                            "__nexa_sv(const char* __s) : p(__s), n(__builtin_strlen(__s)) {} "
                            "const char* d() const { return p ? p : b; } };\n"
                            "[[maybe_unused]] __attribute__((noinline)) static __nexa_sv __nexa_sv_u(unsigned long long __v, bool __neg) { "
                            "__nexa_sv __o; char __t[24]; int __k = 0; do { __t[__k++] = (char)('0' + __v % 10); __v /= 10; } while (__v); "
                            "if (__neg) __o.b[__o.n++] = '-'; while (__k) __o.b[__o.n++] = __t[--__k]; return __o; }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(int __v) { return __nexa_sv_u(__v < 0 ? 0ULL - (unsigned long long)__v : (unsigned long long)__v, __v < 0); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(long __v) { return __nexa_sv_u(__v < 0 ? 0ULL - (unsigned long long)__v : (unsigned long long)__v, __v < 0); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(long long __v) { return __nexa_sv_u(__v < 0 ? 0ULL - (unsigned long long)__v : (unsigned long long)__v, __v < 0); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(unsigned __v) { return __nexa_sv_u(__v, false); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(unsigned long __v) { return __nexa_sv_u(__v, false); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(unsigned long long __v) { return __nexa_sv_u(__v, false); }\n"
                            // std::to_string of a float is %f; "..." + a float NexaC knows is %g.
                            "[[maybe_unused]] __attribute__((noinline)) static __nexa_sv __nexa_sv_fmt(const char* __f, double __v) { "
                            "__nexa_sv __o; int __k = std::snprintf(__o.b, sizeof(__o.b), __f, __v); "
                            "if (__k < 0) __k = 0; if (__k >= (int)sizeof(__o.b)) { __o.p = \"\"; __k = 0; } __o.n = (size_t)__k; return __o; }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(double __v) { return __nexa_sv_fmt(\"%f\", __v); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_n(float __v) { return __nexa_sv_fmt(\"%f\", __v); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_g(double __v) { return __nexa_sv_fmt(\"%g\", __v); }\n"
                            "[[maybe_unused]] static __nexa_sv __nexa_sv_c(char __c) { __nexa_sv __o; __o.b[0] = __c; __o.n = 1; return __o; }\n";
                }
                for (const std::string& h : strHelpers_) defs += strHelperDef(h);
                src.replace(strat, std::string(kStrMarker).size(), defs);
            }
            const size_t fat = src.find(kFunctionalMarker);
            if (fat != std::string::npos) {
                src.replace(fat, std::string(kFunctionalMarker).size(),
                            src.find("std::function") != std::string::npos ? "#include <functional>\n" : "");
            }
        }
        src = dedupUnconditionalIncludes(stripInactivePlatformGuards(src, target_));
        {
            size_t at = src.find(kShowMarker);
            if (at != std::string::npos) src.replace(at, std::string(kShowMarker).size(), needShow_ ? kShowRuntime : "");
        }
        // Own errors: every test of the error flag where a return or goto means what it says.
        if (ownErrors_ && (ownErrorsReject_ || !ownErrorsTextOk(src))) ownErrorsReject_ = true;
        if (((cppUsage_.gfx && cppUsage_.gfxImage) || (cppUsage_.gfx3d && cppUsage_.gfx3dTexture)) &&
            (target_ == CppTarget::Linux || target_ == CppTarget::Wasm)) {
            // ~8,000 lines of stb, so only a program that can reach the decoder gets it.
            // Nothing needs a stub in its place: __nexa_gfx_decode_rgba is the only caller
            // and it is emitted by the same flag, so a program without the decoder has no
            // reference to satisfy. See the GfxCall usage scan.
            src += gfxStbImageRuntimeCpp();
        }
        if (cppUsage_.ui) src += uiRuntimeCpp();
        if (target_ == CppTarget::Wasm && !ownErrors_ && (cppUsage_.exceptions || modules_.inlineCppNeedsCxxRuntime())) {
            // A C++ exception nothing catches leaves a wasm main for JavaScript, which reports
            // an unhandled rejection: std::terminate, whose handler prints "Uncaught error" and
            // flushes what was printed, never runs. Catching it at main calls it, as natively.
            for (const char* sig : {"int main() {\n", "int main(int argc, char** argv) {\n"}) {
                const std::string s = std::string("\n") + sig;
                const size_t at = src.find(s);
                if (at == std::string::npos || src.find(s, at + 1) != std::string::npos) continue;
                const bool args = s.find("argc") != std::string::npos;
                src.replace(at + 1, s.size() - 1, args ? "static int __nexa_user_main(int argc, char** argv) {\n"
                                                       : "static int __nexa_user_main() {\n");
                // Reported here and returned from, not handed to std::terminate: an ordinary
                // exit is what writes out the rest of stdout (a line with no newline yet).
                // catch (...) also catches JavaScript's own exceptions, and exit() is one of
                // them (Emscripten unwinds with it): only a C++ exception has a
                // current_exception, and the rest go on.
                src += args ? "int main(int argc, char** argv) {\n    try { return __nexa_user_main(argc, argv); }\n"
                            : "int main() {\n    try { return __nexa_user_main(); }\n";
                src += "    catch (const std::exception& __e) { std::fflush(stdout); std::fprintf(stderr, \"Uncaught error: %s\\n\", __e.what()); }\n"
                       "    catch (const std::string& __e) { std::fflush(stdout); std::fprintf(stderr, \"Uncaught error: %s\\n\", __e.c_str()); }\n"
                       "    catch (const char* __e) { std::fflush(stdout); std::fprintf(stderr, \"Uncaught error: %s\\n\", __e ? __e : \"\"); }\n"
                       "    catch (...) { if (!std::current_exception()) throw; std::fflush(stdout); std::fputs(\"Uncaught error\\n\", stderr); }\n"
                       "    return 1;\n}\n";
                break;
            }
        }
        // Last, once nothing else will add or drop a line: turn the statement markers into
        // `#line` directives. The appended gfx runtime carries no markers, and the final
        // snap-back before it already points line info back at the generated file.
        if (lineDirectives_) src = rewriteLineMarks(src);
        return src;
    }

private:
    // Brackets one statement with a begin/end marker pair. RAII because the statement loop uses
    // `continue` in several places, and a begin marker without its end would leave every following
    // line of generated glue claiming to be .nxa source.
    struct LineMarkScope {
        std::ostringstream* out = nullptr;
        LineMarkScope(bool enabled, std::ostringstream& o, const AstNode& n, const std::string& indent) {
            if (!enabled || n.line == 0 || n.srcFile.empty()) return;
            // A path containing a newline would split the marker across lines and break parsing.
            if (n.srcFile.find('\n') != std::string::npos || n.srcFile.find('\r') != std::string::npos) return;
            out = &o;
            o << indent << nexaLineMark() << " B " << n.line << " " << n.srcFile << "\n";
        }
        ~LineMarkScope() { if (out) *out << nexaLineMark() << " E\n"; }
        LineMarkScope(const LineMarkScope&) = delete;
        LineMarkScope& operator=(const LineMarkScope&) = delete;
    };

    // Recognise a marker line. `payload` receives what follows the sentinel: "E" for a snap-back,
    // or "B <line> <path>" for a statement start. Anything else is left alone as a plain comment.
    static bool parseLineMark(const std::string& line, std::string& payload) {
        const std::string& mark = nexaLineMark();
        size_t i = line.find_first_not_of(" \t");
        if (i == std::string::npos) return false;
        if (line.compare(i, mark.size(), mark) != 0) return false;
        size_t p = i + mark.size();
        if (p >= line.size() || line[p] != ' ') return false;
        payload = line.substr(p + 1);
        while (!payload.empty() && payload.back() == '\r') payload.pop_back();
        if (payload == "E") return true;
        if (payload.rfind("B ", 0) != 0) return false;
        size_t sp = payload.find(' ', 2);
        if (sp == std::string::npos || sp == 2 || sp + 1 >= payload.size()) return false;
        for (size_t k = 2; k < sp; ++k) {
            if (!std::isdigit(static_cast<unsigned char>(payload[k]))) return false;
        }
        return true;
    }

    // Rewrite markers into `#line` directives. Must run last, on the final text: each marker line
    // becomes exactly one line, so numbering stays 1:1 with the input and a snap-back is simply
    // "the line after this one" — which is only true once no later pass can move lines.
    std::string rewriteLineMarks(const std::string& src) const {
        const std::string genFile = nexaLineFileLiteral(generatedCppPath_);

        std::vector<std::string> lines;
        std::vector<std::string> marks;  // parsed payload per line, empty when not a marker
        for (size_t pos = 0;;) {
            size_t nl = src.find('\n', pos);
            lines.push_back(src.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
            marks.emplace_back();
            if (!parseLineMark(lines.back(), marks.back())) marks.back().clear();
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }

        std::ostringstream res;
        for (size_t i = 0; i < lines.size(); ++i) {
            const bool isLast = (i + 1 == lines.size());
            if (marks[i].empty()) {
                res << lines[i];
                if (!isLast) res << "\n";
                continue;
            }
            // Only the last marker of a consecutive run governs a real line of code; the ones
            // before it would be superseded on the very next line. Drop them to a blank line,
            // which keeps the 1:1 numbering the snap-backs depend on. Without this, straight-line
            // code carries a dead snap-back between every pair of statements.
            if (!isLast && !marks[i + 1].empty()) {
                res << "\n";
                continue;
            }
            if (marks[i] == "E") {
                // i is 0-based, so the next line is number i + 2.
                res << "#line " << (i + 2) << " " << genFile << "\n";
            } else {
                size_t sp = marks[i].find(' ', 2);
                res << "#line " << marks[i].substr(2, sp - 2) << " "
                    << nexaLineFileLiteral(marks[i].substr(sp + 1)) << "\n";
            }
        }
        return res.str();
    }

    const std::vector<AstNode>& ast_;
    const Modules& modules_;
    bool preserveNames_;
    // The C++ names of the program's globals: a thread job captures a local whose
    // address it takes by reference, and a global cannot be captured at all.
    std::set<std::string> globalCppNames_;
    bool hasForeignCode_ = false;  // a C/C++ header or inline C++: see kForeignTextRuntime
    int threadJobArgSeq_ = 0;  // names the argument values a thread job is started with
    bool buildDll_;
    CppTarget target_;
    // Debug builds map generated C++ back to the .nxa source with `#line` directives.
    // generatedCppPath_ is the name the snap-back directives use to leave that mapping again.
    bool lineDirectives_;
    std::string generatedCppPath_;
    Modules::CppUsage cppUsage_;
    // While emitting a function or main body: how bare `return;` / value returns are interpreted
    enum class EmitFnRet { Main, IntFn, VoidFn };
    mutable EmitFnRet emitFnRet_ = EmitFnRet::Main;
    // For `?`: the Nexa return type of the function being emitted ("" when it
    // wrote none), its name, and whether it is main. `?` needs a Result to pass
    // an error up in, or main, where the error ends the program.
    std::string tryFnRet_;
    std::string tryFnName_;
    bool tryInMain_ = true;
    // Emitting the job a thread runs: an error nothing in it catches ends the program,
    // as an uncaught C++ exception on a thread does (there is no caller to hand it to).
    bool errOnThread_ = false;
    // main with a return type other than int or void is a closure, where
    // `return 1;` is not how a failed `?` ends the program.
    bool tryMainExit_ = false;
    // The return type main wrote (not void), while main's own statements are
    // emitted: every `return` there is checked against it. Empty otherwise.
    std::string mainRetType_;
    mutable int tryCounter_ = 0;

    // ---- try / catch / throw without C++ exceptions ----
    //
    // A program that throws is emitted with errors of its own instead of C++'s: one
    // flag and one message. `throw` sets them, then goes to its catch (a label after
    // the try block) or returns from the function at once; every call to a function
    // that can throw is followed by a test of the flag that does the same. Leaving a
    // function is an ordinary return, so strings and lists are freed and defer runs.
    // Functions that cannot throw, and calls to them, are as before. The program is
    // then built without the exception runtime: about 61KB off a small one.
    //
    // Only where NexaC can see every path an error takes (ownErrorsEligible). After
    // emitting, the C++ is read once more (ownErrorsTextOk): a test that landed in a
    // lambda NexaC wrote would return from the lambda, not the function, so then the
    // program is built the old way instead -- ownErrorsRejected() -- and NexaC.cpp
    // transpiles it again with setOwnErrors(false).
    bool ownErrorsAllowed_ = true;
    bool ownErrors_ = false;
    mutable bool ownErrorsReject_ = false;
    std::set<std::string> mayThrowFns_;      // top-level functions that can throw, by name
    std::set<std::string> mayThrowMethods_;  // struct methods that can, by method name
    std::vector<std::string> errCatchLabels_;  // the catch labels of the try blocks open here
    mutable int errCounter_ = 0;
    // Function literals that can throw, handed straight to xs.find / any / all / filter /
    // map / sort_by: NexaC writes the loop that calls them, so their errors are its own too.
    std::set<const AstNode*> ownErrLambdas_;
    // Calls through a function value: f(x) with f a variable or parameter, c.run(x) with run
    // a field holding a function, an expression called (fs[0](x)), and a slice function
    // given a function value. When a function value can throw (fnValuesThrow_: a throwing
    // literal kept or passed, or a throwing function used as a value), each of these is
    // followed by the flag test. Every one emitted must be one counted here.
    std::set<const AstNode*> valueCalls_;
    bool fnValuesThrow_ = false;
    // Defers whose body can throw, each with a scope of its own and a test after it.
    std::set<const AstNode*> throwingDefers_;
    // Globals whose value can throw: worked out in a function of their own as the program
    // starts (globalInitCpp), where an error nothing catches ends it.
    std::set<const AstNode*> throwingGlobals_;
    // A break, continue or return from main that leaves the scope of a defer that can
    // throw, and the outermost such defer: it jumps to a landing after that scope, which
    // takes the defer's error on and then breaks, continues or returns. What each defer
    // has jump to it (kDeferBreak...), and the landings' numbers as they are written.
    std::map<const AstNode*, const AstNode*> deferJumps_;
    std::map<const AstNode*, int> deferJumpKinds_;
    std::map<const AstNode*, int> deferJumpIds_;
    std::map<const AstNode*, int> deferJumpUsed_;
    static constexpr int kDeferBreak = 1, kDeferContinue = 2, kDeferReturn = 4;

    static bool isSliceFnName(const std::string& v) {
        return v == "find" || v == "any" || v == "all" || v == "filter" || v == "map" || v == "sort_by";
    }

    // At a call through a function value of type fnType: the call, then the test, when one
    // can throw. One NexaC did not count, or one at file scope, builds the program with
    // C++'s exceptions instead.
    std::string valueCallChecked(const AstNode& e, const std::string& call, const std::string& fnType) const {
        if (!ownErrors_ || !fnValuesThrow_) return call;
        std::vector<std::string> params;
        std::string ret;
        if (!valueCalls_.count(&e) || emitAtFileScope_ || !nexaSplitFnType(fnType, params, ret)) {
            ownErrorsReject_ = true;
            return call;
        }
        return errChecked(call, ret == "void");
    }

    static bool isSliceFnCall(const AstNode& n) {
        return n.type == AstNode::Type::FnCall && n.initValue == "." && n.children.size() == 2 &&
               n.children[1].type == AstNode::Type::ExprLambda &&
               (n.value == "find" || n.value == "any" || n.value == "all" || n.value == "filter" ||
                n.value == "map" || n.value == "sort_by");
    }

    // A call that can raise one of NexaC's own errors.
    bool callMayRaise(const AstNode& n) const {
        if (fnValuesThrow_ && valueCalls_.count(&n)) return true;
        if (n.type != AstNode::Type::FnCall) return false;
        if (n.initValue.empty()) return mayThrowFns_.count(n.value) > 0;
        if (n.initValue != "." && n.initValue != "->") return false;
        if (n.value == "value" || mayThrowMethods_.count(n.value)) return true;
        return isSliceFnCall(n) && ownErrLambdas_.count(&n.children[1]);
    }

    // The literal as the loop calls it: once an error is set it is not called again (its
    // side effects would run after the throw), and a default value stands in for it.
    static std::string ownErrGuard(const std::string& f) {
        return "[__nexa_g = " + f + "](auto&&... __a) { return __nexa_err ? decltype(__nexa_g(__a...)){} : __nexa_g(__a...); }";
    }

public:
    void setOwnErrors(bool on) { ownErrorsAllowed_ = on; }
    bool ownErrorsRejected() const { return ownErrorsReject_; }
    // The target's std::size_t is 32 bits (wasm32, mips32 ...): a Nexa size_t, 64 bits on
    // every platform, is spelled unsigned long long there.
    void setSizeT32(bool on) { sizeT32_ = on; }

private:
    bool sizeT32_ = false;
    const char* sizeTCpp() const { return sizeT32_ ? "unsigned long long" : "std::size_t"; }

public:
    // Whether the program uses try, catch or throw: what makes a second transpile possible.
    static bool astUsesThrow(const std::vector<AstNode>& ast) {
        std::function<bool(const AstNode&)> has = [&](const AstNode& n) {
            if (n.type == AstNode::Type::TryCatch || n.type == AstNode::Type::Throw) return true;
            for (const AstNode& c : n.children) if (has(c)) return true;
            for (const AstNode& c : n.paramDefaults) if (has(c)) return true;
            return false;
        };
        for (const AstNode& n : ast) if (has(n)) return true;
        return false;
    }

private:
    static constexpr const char* kOwnErrorsRuntime = R"NEXA_ERR(#include <cstdio>
#include <cstdlib>
#include <string>
// try / catch / throw: the error a throw set, until a catch takes it.
static bool __nexa_err = false;
static std::string __nexa_err_msg;
// Raising one, out of line: each site is a test and a call, the rest is here once.
[[maybe_unused]] __attribute__((noinline, cold)) static void __nexa_raise(std::string __m) {
    __nexa_err_msg = std::move(__m);
    __nexa_err = true;
}
[[maybe_unused]] __attribute__((noinline, cold)) static void __nexa_raise_result(const std::string& __e) {
    __nexa_err_msg = __e.empty() ? std::string("Result.value() on error") : __e;
    __nexa_err = true;
}
[[maybe_unused]] __attribute__((noinline, cold)) static void __nexa_raise_none() {
    __nexa_err_msg = "Option.value() on None";
    __nexa_err = true;
}
// An error nothing caught: what was printed stays, stderr says what it was.
[[maybe_unused]] static void __nexa_uncaught() {
    std::fflush(stdout);
    std::fprintf(stderr, "Uncaught error: %s\n", __nexa_err_msg.c_str());
}

)NEXA_ERR";

    // A defer that can throw. An error on its way out when it starts is put aside, so the
    // body runs as it would have; after it, back it goes -- unless the body threw too,
    // which (as with C++'s exceptions) ends the program.
    static constexpr const char* kOwnDeferRuntime = R"NEXA_ERR([[maybe_unused]] static bool __nexa_defer_in(std::string& __m) {
    if (__builtin_expect(!__nexa_err, 1)) return false;
    __m = std::move(__nexa_err_msg);
    __nexa_err = false;
    return true;
}
[[maybe_unused]] static void __nexa_defer_out(bool __was, std::string& __m) {
    if (__builtin_expect(!__was, 1)) return;
    if (__nexa_err) { __nexa_uncaught(); std::exit(1); }
    __nexa_err_msg = std::move(__m);
    __nexa_err = true;
}

)NEXA_ERR";

    static bool fnIsVoid(const AstNode& fn) {
        if (fn.fnReturnType == "void") return true;
        if (!fn.fnReturnType.empty()) return false;
        bool hasVal = false, hasVoid = false;
        stmtsClassifyReturns(fn.children, hasVal, hasVoid);
        return !hasVal;
    }

    // Where an error goes from here: the innermost catch in this function, else out of it.
    std::string errPropagate() const {
        if (!errCatchLabels_.empty()) return "goto " + errCatchLabels_.back() + ";";
        if (errOnThread_) return "{ __nexa_uncaught(); std::_Exit(1); }";
        if (tryFnName_ == "main") return "{ __nexa_uncaught(); std::exit(1); }";  // main written with a type
        if (tryInMain_) return "{ __nexa_uncaught(); return 1; }";
        if (emitFnRet_ == EmitFnRet::VoidFn) return "return;";
        return "return {};";
    }

    // Pieces of C++ that NexaC is about to put inside a helper lambda of its own: if one
    // holds a test of the flag (a call that can throw), each is worked out first, in
    // order, into a name, in a statement expression -- a block of the function, where a
    // test can leave it -- and the pieces become those names. Returns the opening
    // "({ ...; " for the caller to close with "; })", or "" when nothing needs it.
    std::string ownHoist(std::initializer_list<std::string*> parts) const {
        if (!ownErrors_) return "";
        bool any = false;
        for (const std::string* p : parts) any = any || p->find("/*__nexa_chk*/") != std::string::npos;
        if (!any) return "";
        std::string pre = "({ ";
        for (std::string* p : parts) {
            if (p->empty()) continue;
            const std::string name = "__nexa_h" + std::to_string(errCounter_++);
            pre += "auto&& " + name + " = " + *p + "; ";
            *p = name;
        }
        return pre;
    }

    // A call to a function that can throw: the call, then the test of the flag.
    std::string errChecked(const std::string& call, bool isVoid) const {
        const std::string chk = "/*__nexa_chk*/if (__builtin_expect(__nexa_err, 0)) " + errPropagate();
        if (isVoid) return "({ " + call + "; " + chk + " })";
        const std::string t = "__nexa_t" + std::to_string(errCounter_++);
        return "({ auto " + t + " = " + call + "; " + chk + " std::move(" + t + "); })";
    }

    // The emitted C++, read for where each error test (/*__nexa_chk*/) ended up. A test
    // has to be in a function or method body of its own: in a lambda -- one of the
    // helpers NexaC wraps an expression in, a defer, a function literal -- its return
    // would leave the lambda and not the function, and the error would go unseen; in a
    // class body or at file scope there is no statement to put it in. Braces are sorted
    // as they open: a lambda (after a capture list), a function (after a parameter
    // list), a class, a namespace, or a plain block. Strings, comments, raw strings and
    // preprocessor lines are skipped. Anything that does not add up -- a brace left open,
    // a test in the wrong place -- is false, and the program is built the old way. On
    // true the markers are taken out of `src`.
    static bool ownErrorsTextOk(std::string& src) {
        const size_t n = src.size();
        std::vector<char> stack;                 // B block, F function, M main's closure, L lambda, C class, N namespace
        std::vector<std::string> parenWord;      // the word before each open '('
        std::vector<std::pair<size_t, size_t>> markers;
        std::string lastWord;                    // the last token, when it was a word
        char lastPunct = 0;                      // the last token, when it was punctuation
        bool lastWasWord = false;
        bool headStruct = false, headNamespace = false;  // since the last ; { or }
        bool afterParams = false;                // only specifiers since a ')'
        std::string paramsWord;                  // the word before that ')''s '('
        bool lambdaCapture = false, lambdaParams = false;
        int lambdaParenDepth = -1;
        bool arrow = false, fnBodyNext = false, ok = true;
        auto isId = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
        auto spec = [](const std::string& w) {
            return w == "const" || w == "noexcept" || w == "mutable" || w == "override" || w == "final" ||
                   w == "constexpr" || w == "volatile";
        };
        auto resetHead = [&] {
            headStruct = headNamespace = false;
            afterParams = lambdaCapture = lambdaParams = arrow = false;
        };
        auto punct = [&](char c) { lastPunct = c; lastWasWord = false; lastWord.clear(); };
        bool lineStart = true;
        for (size_t i = 0; i < n && ok; i++) {
            const char c = src[i];
            if (c == '\n') { lineStart = true; continue; }
            if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') continue;
            if (lineStart && c == '#') {  // a preprocessor line, continued by a backslash
                while (i < n && src[i] != '\n') {
                    if (src[i] == '\\' && i + 1 < n && src[i + 1] == '\n') i++;
                    else if (src[i] == '\\' && i + 2 < n && src[i + 1] == '\r' && src[i + 2] == '\n') i += 2;
                    i++;
                }
                lineStart = true;
                continue;
            }
            lineStart = false;
            if (c == '/' && i + 1 < n && src[i + 1] == '/') {
                while (i < n && src[i] != '\n') i++;
                lineStart = true;
                continue;
            }
            if (c == '/' && i + 1 < n && src[i + 1] == '*') {
                const size_t end = src.find("*/", i + 2);
                if (end == std::string::npos) return false;
                const std::string text = src.substr(i, end + 2 - i);
                if (text == "/*__nexa_chk*/" || text == "/*__nexa_fnbody*/") {
                    markers.push_back({i, end + 2 - i});
                    if (text == "/*__nexa_fnbody*/") {
                        fnBodyNext = true;
                    } else {
                        bool good = false;
                        for (size_t k = stack.size(); k-- > 0;) {
                            const char kind = stack[k];
                            if (kind == 'B') continue;
                            if (kind == 'M') good = true;
                            if (kind == 'F') {
                                good = true;
                                for (size_t j = 0; j < k; j++) {
                                    if (stack[j] != 'N' && stack[j] != 'C') good = false;
                                }
                            }
                            break;
                        }
                        if (!good) ok = false;
                    }
                }
                i = end + 1;
                continue;
            }
            if (c == '"' || c == '\'') {
                bool raw = false;
                if (c == '"' && lastWasWord && i > 0 && src[i - 1] == 'R' &&
                    (lastWord == "R" || lastWord == "u8R" || lastWord == "uR" || lastWord == "UR" || lastWord == "LR")) {
                    raw = true;
                }
                if (raw) {
                    const size_t open = src.find('(', i + 1);
                    if (open == std::string::npos) return false;
                    const std::string close = ")" + src.substr(i + 1, open - i - 1) + "\"";
                    const size_t end = src.find(close, open + 1);
                    if (end == std::string::npos) return false;
                    i = end + close.size() - 1;
                } else {
                    size_t j = i + 1;
                    while (j < n && src[j] != c) {
                        if (src[j] == '\\') j++;
                        if (src[j] == '\n') return false;
                        j++;
                    }
                    if (j >= n) return false;
                    i = j;
                }
                // A string after `extern` names the language of a linkage block.
                if (lastWasWord && lastWord == "extern") headNamespace = true;
                punct('"');
                continue;
            }
            if (std::isdigit(static_cast<unsigned char>(c))) {
                size_t j = i;
                while (j < n && (isId(src[j]) || src[j] == '.' || src[j] == '\'' ||
                                 ((src[j] == '+' || src[j] == '-') && (src[j - 1] == 'e' || src[j - 1] == 'E' ||
                                                                       src[j - 1] == 'p' || src[j - 1] == 'P')))) {
                    j++;
                }
                i = j - 1;
                punct('0');
                continue;
            }
            if (isId(c)) {
                size_t j = i;
                while (j < n && isId(src[j])) j++;
                const std::string w = src.substr(i, j - i);
                i = j - 1;
                if (w == "struct" || w == "class" || w == "union" || w == "enum") headStruct = true;
                if (w == "namespace") headNamespace = true;
                if (afterParams && !spec(w) && !arrow) afterParams = false;
                if (lambdaCapture && !lambdaParams && !spec(w)) lambdaCapture = false;
                if (lambdaParams && lambdaParenDepth < 0 && !spec(w) && !arrow) lambdaCapture = lambdaParams = false;
                lastWord = w;
                lastWasWord = true;
                lastPunct = 0;
                continue;
            }
            // Punctuation.
            if (c == '-' && i + 1 < n && src[i + 1] == '>') {
                arrow = true;
                i++;
                punct('>');
                continue;
            }
            switch (c) {
                case '(': {
                    parenWord.push_back(lastWasWord ? lastWord : std::string(lastPunct == ']' ? "]" : ""));
                    if (lambdaCapture && !lambdaParams && lambdaParenDepth < 0) {
                        lambdaParams = true;
                        lambdaParenDepth = static_cast<int>(parenWord.size()) - 1;
                    }
                    afterParams = false;
                    arrow = false;
                    punct('(');
                    break;
                }
                case ')': {
                    if (parenWord.empty()) return false;
                    paramsWord = parenWord.back();
                    parenWord.pop_back();
                    afterParams = true;
                    arrow = false;
                    if (lambdaParams && lambdaParenDepth == static_cast<int>(parenWord.size())) lambdaParenDepth = -1;
                    punct(')');
                    break;
                }
                case '[': {
                    // A capture list, unless it follows what it could index.
                    const bool subscript = (lastWasWord && lastWord != "return" && lastWord != "co_return") ||
                                           lastPunct == ')' || lastPunct == ']' || lastPunct == '0' || lastPunct == '"';
                    parenWord.push_back(subscript ? "[sub" : "[cap");
                    punct('[');
                    break;
                }
                case ']': {
                    if (parenWord.empty()) return false;
                    const bool capture = parenWord.back() == "[cap";
                    parenWord.pop_back();
                    lambdaCapture = capture;
                    lambdaParams = false;
                    lambdaParenDepth = -1;
                    afterParams = false;
                    punct(']');
                    break;
                }
                case '{': {
                    char kind = 'B';
                    if (lambdaCapture && (lastPunct == ']' || (lambdaParams && lambdaParenDepth < 0))) {
                        kind = fnBodyNext ? 'M' : 'L';
                    } else if (afterParams) {
                        const std::string& w = paramsWord;
                        const bool block = w == "if" || w == "for" || w == "while" || w == "switch" || w == "catch" ||
                                           w == "constexpr" || w.empty() || w == "]" || w == "return";
                        kind = block ? 'B' : 'F';
                    } else if (!lastWasWord && (lastPunct == '=' || lastPunct == ',' || lastPunct == '(' ||
                                                lastPunct == ':' || lastPunct == '?' || lastPunct == '{')) {
                        kind = 'B';
                    } else if (headStruct) {
                        kind = 'C';
                    } else if (headNamespace) {
                        kind = 'N';
                    }
                    fnBodyNext = false;
                    stack.push_back(kind);
                    resetHead();
                    punct('{');
                    break;
                }
                case '}':
                    if (stack.empty()) return false;
                    stack.pop_back();
                    resetHead();
                    punct('}');
                    break;
                case ';':
                    resetHead();
                    punct(';');
                    break;
                default:
                    if (afterParams && !arrow && c != '&' && c != '*' && c != ':' && c != '<' && c != '>' && c != ',') {
                        afterParams = false;
                    }
                    if (lambdaCapture && c != '&' && c != '*' && c != ':' && c != '<' && c != '>' && c != ',' &&
                        !(lambdaParams && lambdaParenDepth >= 0)) {
                        lambdaCapture = lambdaParams = false;
                    }
                    punct(c);
                    break;
            }
        }
        if (!ok || !stack.empty() || !parenWord.empty()) return false;
        std::string out;
        out.reserve(src.size());
        size_t at = 0;
        for (const auto& m : markers) {
            out.append(src, at, m.first - at);
            at = m.first + m.second;
        }
        out.append(src, at, std::string::npos);
        src.swap(out);
        return true;
    }

    // Which functions can throw, and whether NexaC can see every way an error travels.
    bool ownErrorsEligible() {
        if (!astUsesThrow(ast_)) return false;
        // Every function and method, top level or in a struct; true for a method.
        std::vector<std::pair<const AstNode*, bool>> bodies;
        std::set<std::string> fnNames, fnFields;  // top-level functions; fields holding a function
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Function) {
                bodies.push_back({&n, !n.receiverType.empty()});
                if (n.receiverType.empty()) fnNames.insert(n.value);
            } else if (n.type == AstNode::Type::StructDef) {
                for (const AstNode& m : n.children) {
                    if (m.type == AstNode::Type::Function) bodies.push_back({&m, true});
                }
                for (size_t i = 0; i < n.paramNames.size() && i < n.paramTypes.size(); i++) {
                    if (nexaIsFnType(n.paramTypes[i])) fnFields.insert(n.paramNames[i]);
                }
            }
        }
        // A call through a function value (see valueCalls_). A name that is no function
        // of the program's is a variable's; reading too much in here only adds tests.
        auto valueCall = [&](const AstNode& n) -> bool {
            if (n.type == AstNode::Type::ExprCall) return true;
            if (n.type != AstNode::Type::FnCall) return false;
            if (n.initValue.empty()) return !fnNames.count(n.value);
            if ((n.initValue == "." || n.initValue == "->") && fnFields.count(n.value)) return true;
            return n.initValue == "." && isSliceFnName(n.value) && n.children.size() == 2 &&
                   n.children[1].type != AstNode::Type::ExprLambda;
        };
        std::function<void(const AstNode&)> noteCalls = [&](const AstNode& n) {
            if (valueCall(n)) valueCalls_.insert(&n);
            for (const AstNode& c : n.children) noteCalls(c);
            for (const AstNode& c : n.paramDefaults) noteCalls(c);
        };
        for (const AstNode& n : ast_) noteCalls(n);
        // Whether `n` throws or calls something that can, not counting function literals.
        std::function<bool(const AstNode&)> throws = [&](const AstNode& n) -> bool {
            if (n.type == AstNode::Type::ExprLambda) return false;
            if (n.type == AstNode::Type::Throw) return true;
            if (fnValuesThrow_ && valueCalls_.count(&n)) return true;
            if (n.type == AstNode::Type::FnCall) {
                // r.value() and o.value(): an error when the Result or the Option holds none.
                if (n.initValue == "." && n.value == "value") return true;
                if (n.initValue.empty() && mayThrowFns_.count(n.value)) return true;
                if ((n.initValue == "." || n.initValue == "->") && mayThrowMethods_.count(n.value)) return true;
                // xs.map(fn (x) { ... throw ... }): the error comes out of the call.
                if (isSliceFnCall(n)) {
                    if (throws(n.children[0])) return true;
                    for (const AstNode& s : n.children[1].children) if (throws(s)) return true;
                    return false;
                }
            }
            for (const AstNode& c : n.children) if (throws(c)) return true;
            for (const AstNode& c : n.paramDefaults) if (throws(c)) return true;
            return false;
        };
        auto bodyThrows = [&](const AstNode& lam) {
            for (const AstNode& s : lam.children) if (throws(s)) return true;
            return false;
        };
        auto fixpoint = [&]() {
            for (bool grew = true; grew;) {
                grew = false;
                for (const auto& [f, isMethod] : bodies) {
                    std::set<std::string>& into = isMethod ? mayThrowMethods_ : mayThrowFns_;
                    if (into.count(f->value)) continue;
                    bool any = false;
                    for (const AstNode& s : f->children) if (throws(s)) { any = true; break; }
                    if (any) {
                        into.insert(f->value);
                        grew = true;
                    }
                }
            }
        };
        fixpoint();
        // Can a function value throw? A literal that can, other than one handed straight to a
        // slice function, or a function that can, used as a value. Then every call through a
        // value can, which can make more functions throw: the fixpoint runs again.
        std::set<const AstNode*> sliceLiterals;
        std::function<void(const AstNode&)> noteSlice = [&](const AstNode& n) {
            if (isSliceFnCall(n)) sliceLiterals.insert(&n.children[1]);
            for (const AstNode& c : n.children) noteSlice(c);
            for (const AstNode& c : n.paramDefaults) noteSlice(c);
        };
        for (const AstNode& n : ast_) noteSlice(n);
        if (!fnValuesThrow_) {
            bool any = false;
            std::function<void(const AstNode&)> look = [&](const AstNode& n) {
                if (any) return;
                if (n.type == AstNode::Type::ExprLambda && !sliceLiterals.count(&n) && bodyThrows(n)) any = true;
                if (n.type == AstNode::Type::ExprVarRef && mayThrowFns_.count(n.value)) any = true;
                for (const AstNode& c : n.children) look(c);
                for (const AstNode& c : n.paramDefaults) look(c);
            };
            for (const AstNode& n : ast_) look(n);
            if (any) {
                fnValuesThrow_ = true;
                fixpoint();
            }
        }
        // The literals that can throw: their bodies are function bodies for the tests.
        std::function<void(const AstNode&)> noteLambdas = [&](const AstNode& n) {
            if (n.type == AstNode::Type::ExprLambda && (fnValuesThrow_ || sliceLiterals.count(&n)) && bodyThrows(n)) {
                ownErrLambdas_.insert(&n);
            }
            for (const AstNode& c : n.children) noteLambdas(c);
            for (const AstNode& c : n.paramDefaults) noteLambdas(c);
        };
        for (const AstNode& n : ast_) noteLambdas(n);
        // A defer that can throw gets a scope to the end of its block, and its error is
        // taken on as the scope closes -- by the test after the scope, or by the caller's
        // test when a return leaves through it. A break or continue out of the scope, and
        // a return from main, which has no caller to test, would jump past that test: they
        // go to a landing after the scope instead (deferJumps_). A goto out of it, and a
        // return from a main written with a type (its body is a closure), keep C++'s
        // exceptions. An outer defer is seen first, so a jump goes to the outermost scope.
        bool deferOk = true;
        // inMain: 0 not in main, 1 in main, 2 in a main written with a type
        std::function<void(const AstNode&, bool, bool, int, const AstNode*)> escapes =
            [&](const AstNode& x, bool loop, bool sw, int inMain, const AstNode* d) {
            if (!deferOk || x.type == AstNode::Type::ExprLambda) return;
            int kind = 0;
            if (x.type == AstNode::Type::Break && !loop && !sw) kind = kDeferBreak;
            if (x.type == AstNode::Type::Continue && !loop) kind = kDeferContinue;
            if (x.type == AstNode::Type::Return && inMain) kind = kDeferReturn;
            if (x.type == AstNode::Type::Goto || (kind == kDeferReturn && inMain == 2)) {
                deferOk = false;
                return;
            }
            if (kind) {
                if (deferJumps_.emplace(&x, d).second) deferJumpKinds_[d] |= kind;
                return;
            }
            const bool isLoop = x.type == AstNode::Type::While || x.type == AstNode::Type::For || x.type == AstNode::Type::ForIn;
            const bool isSw = x.type == AstNode::Type::Switch;
            for (const AstNode& c : x.children) escapes(c, loop || isLoop, sw || isSw || isLoop, inMain, d);
        };
        std::function<void(const AstNode&, int)> noteDefers = [&](const AstNode& n, int inMain) {
            if (n.type == AstNode::Type::MainFunction) {
                const std::string& r = n.fnReturnType;
                inMain = (!r.empty() && r != "void" && r != "int") ? 2 : 1;
            }
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::ExprLambda) inMain = 0;
            for (size_t i = 0; i < n.children.size(); i++) {
                const AstNode& d = n.children[i];
                if (d.type == AstNode::Type::Defer && !d.children.empty() && throws(d.children[0])) {
                    throwingDefers_.insert(&d);
                    for (size_t j = i + 1; j < n.children.size(); j++) escapes(n.children[j], false, false, inMain, &d);
                }
                noteDefers(d, inMain);
            }
        };
        for (const AstNode& n : ast_) noteDefers(n, 0);
        if (!deferOk) return false;
        // Anything an error could leave by that NexaC cannot follow keeps C++'s exceptions.
        bool ok = true;
        std::function<void(const AstNode&)> scan = [&](const AstNode& n) {
            if (!ok) return;
            switch (n.type) {
                case AstNode::Type::ExprLambda: {
                    // A function literal is called through a value NexaC does not follow --
                    // unless it is handed straight to a slice function, whose loop NexaC writes.
                    if (ownErrLambdas_.count(&n)) break;
                    bool inner = false;
                    std::function<void(const AstNode&)> any = [&](const AstNode& x) {
                        if (x.type == AstNode::Type::ExprLambda) return;  // scanned on its own
                        if (x.type == AstNode::Type::Throw) inner = true;
                        if (x.type == AstNode::Type::FnCall && x.initValue == "." && x.value == "value") inner = true;
                        if (x.type == AstNode::Type::FnCall &&
                            ((x.initValue.empty() && mayThrowFns_.count(x.value)) ||
                             ((x.initValue == "." || x.initValue == "->") && mayThrowMethods_.count(x.value)))) {
                            inner = true;
                        }
                        for (const AstNode& c : x.children) any(c);
                        for (const AstNode& c : x.paramDefaults) any(c);
                    };
                    for (const AstNode& c : n.children) any(c);
                    if (inner) ok = false;
                    break;
                }
                case AstNode::Type::ExprVarRef:
                    if (mayThrowFns_.count(n.value) && !fnValuesThrow_) ok = false;  // a throwing function used as a value
                    break;
                default:
                    break;
            }
            for (const AstNode& c : n.children) scan(c);
            for (const AstNode& c : n.paramDefaults) scan(c);
        };
        for (const AstNode& n : ast_) scan(n);
        if (!ok) return false;
        // A throw or a throwing call outside a function body. A default argument is written
        // out at each call, in the caller, and is tested there like the rest of the call; a
        // global's value is worked out in a function of its own (throwingGlobals_). A
        // field's default is in the struct, where C++ has no statement to test the flag in.
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                continue;
            } else if (n.type == AstNode::Type::StructDef) {
                for (const AstNode& d : n.paramDefaults) if (throws(d)) return false;
                for (const AstNode& m : n.children) {
                    if (m.type != AstNode::Type::Function && throws(m)) return false;
                }
            } else if (throws(n)) {
                if (n.type != AstNode::Type::Variable) return false;
                throwingGlobals_.insert(&n);
            }
        }
        // inline_cpp! that names a function or method that can throw: a call from C++
        // would leave the error flag set with nothing to test it.
        bool cppCallsThrowing = false;
        std::function<void(const AstNode&)> cppScan = [&](const AstNode& n) {
            if (n.type == AstNode::Type::InlineCpp) {
                cinterop::forEachWord(n.value, [&](const std::string& w, size_t) {
                    if (mayThrowFns_.count(w) || mayThrowMethods_.count(w)) cppCallsThrowing = true;
                });
            }
            for (const AstNode& c : n.children) cppScan(c);
            for (const AstNode& c : n.paramDefaults) cppScan(c);
        };
        for (const AstNode& n : ast_) cppScan(n);
        return !cppCallsThrowing;
    }

    // Whether the program names something of the C++ standard library (std::stoi(s),
    // a std::vector<int>), whose throws a try/catch of the program is to catch.
    static bool astNamesStd(const std::vector<AstNode>& ast) {
        auto isStd = [](const std::string& s) { return s.find("std::") != std::string::npos; };
        // A name or a type, never a literal's text or C++ of the program's own.
        std::function<bool(const AstNode&)> has = [&](const AstNode& n) {
            const bool named = n.type == AstNode::Type::FnCall || n.type == AstNode::Type::ExprVarRef ||
                               n.type == AstNode::Type::ExprCast || n.type == AstNode::Type::ExprNew ||
                               n.type == AstNode::Type::ExprSizeof || n.type == AstNode::Type::ExprStructLit;
            if ((named && isStd(n.value)) || isStd(n.declType) || isStd(n.fnReturnType)) return true;
            for (const std::string& t : n.paramTypes) if (isStd(t)) return true;
            for (const AstNode& c : n.children) if (has(c)) return true;
            for (const AstNode& c : n.paramDefaults) if (has(c)) return true;
            return false;
        };
        for (const AstNode& n : ast) if (has(n)) return true;
        return false;
    }

private:
    // Set while emitting a function that wrote no return type and returns a
    // value, so is an int function by inference: its name, for the error a
    // `return` of something that is not a number gets. Empty otherwise.
    std::string inferredIntFn_;
    std::map<std::string, std::map<std::string, std::string>> structFields_;
    std::map<std::string, std::vector<std::string>> structFieldOrder_;
    // Per struct, the fields that declared a default value: field name -> default expr.
    // Used by the struct-def member initializer and by struct literals that omit the field.
    std::map<std::string, std::map<std::string, const AstNode*>> structFieldDefaults_;
    std::map<std::string, std::string> structCppNames_;
    std::map<std::string, std::string> enumCppNames_;
    std::map<std::string, std::set<std::string>> enumVariants_;
    std::map<std::string, std::string> enumFirstVariant_;
    struct EnumField {
        std::string name;
        std::string type;
    };
    // Only variants that hold fields. A plain enum is not in here.
    std::map<std::string, std::map<std::string, std::vector<EnumField>>> enumPayload_;
    std::map<std::string, std::vector<std::string>> enumOrder_;
    struct PayloadFrame {
        std::string nexaVar;
        std::string sw;
        std::string en;
        std::string variant;
    };
    std::vector<PayloadFrame> payloadEmit_;
    mutable std::vector<PayloadFrame> payloadSem_;
    mutable std::vector<std::map<std::string, std::string>> varStructScopes_;
    std::map<std::string, std::map<std::string, const AstNode*>> structMethods_;
    // struct Slot[T] lives here, not in structCppNames_. Each Slot[int] is a
    // copy in structInst_, and a program with no [T] on a struct leaves both empty.
    std::map<std::string, const AstNode*> genericStructs_;
    std::deque<AstNode> structInst_;
    mutable std::map<const AstNode*, std::string> structLitApplied_;
    int structId_ = 0;
    // enum Option[T] lives here. Each Option[int] is a copy in enumInst_.
    std::map<std::string, const AstNode*> genericEnums_;
    std::deque<AstNode> enumInst_;
    mutable std::map<const AstNode*, std::string> enumLitApplied_;
    mutable std::map<const AstNode*, std::string> enumMemberApplied_;
    int enumId_ = 0;

    // A shape names functions. It is not a C++ type. Each struct passed for
    // one gets its own copy of the function, so the call is the struct's method.
    struct ShapeSig {
        std::string name;
        std::vector<std::string> paramTypes;
        std::string ret;
    };
    std::map<std::string, std::vector<ShapeSig>> shapes_;
    struct ShapeSpec {
        std::vector<std::string> types;
        std::string cppName;
        // When the function names a type (fn first[T]), each name's concrete type.
        // Empty for a shape, and for every program that names no type.
        std::map<std::string, std::string> subst;
    };
    std::map<size_t, std::vector<ShapeSpec>> shapeSpecs_;
    std::set<std::string> shapeSpecSeen_;
    // A method that names a type (fn id[T]) is compiled once per T, as a free
    // function with an explicit self. Empty when no method names a type.
    struct MethodTypeSpec {
        std::string structName;
        const AstNode* method = nullptr;
        std::vector<std::string> types;
        std::string cppName;
        std::map<std::string, std::string> subst;
    };
    std::vector<MethodTypeSpec> methodTypeSpecs_;
    std::set<std::string> methodTypeSpecSeen_;
    // While a specialized copy is emitted, that function's parameter types
    // read as the struct that was passed. Null for every other function, so a
    // program with no shape is emitted exactly as before.
    const AstNode* specAst_ = nullptr;
    std::vector<std::string> specTypes_;
    mutable std::string methodSelfType_;
    int deferSeq_ = 0;   // unique names for defer guards

    struct FnOverloadSlot {
        size_t astIndex = 0;
        std::string name;
        std::vector<std::string> paramTypes;
        size_t minArgs = 0;  // required args (params before the first default)
    };
    std::vector<FnOverloadSlot> fnOverloadSlots_;
    std::map<std::string, std::string> globalNexaDecl_;
    // Bare file-scope names belong to one file. A name with a dot is already
    // the included file's, so it is not listed here.
    std::map<std::string, std::string> fileScopeFile_;
    // priv name -> file that wrote it. Only that file may use the name.
    std::map<std::string, std::string> privateDeclFile_;
    // struct name -> file that wrote the struct (for priv fields/methods).
    std::map<std::string, std::string> structDefFile_;
    // struct name -> priv field or method names. Only structDefFile_ may use them.
    std::map<std::string, std::set<std::string>> privateStructMembers_;
    mutable std::vector<std::map<std::string, std::string>> nexaDeclStack_;
    int matchValueSeq_ = 0;  // names the temporary each value-giving match binds
    bool emitAtFileScope_ = false;  // emitting a global let's initializer
    // The opening of a helper lambda: a global let's initializer has no frame to capture,
    // and C++ refuses [&] at file scope.
    std::string lamOpen() const { return emitAtFileScope_ ? "([](){" : "([&](){"; }
    // A break, continue or return that leaves the scope of a defer that can throw: the
    // goto to that scope's landing (see deferJumps_). Otherwise `plain`, the statement.
    int deferJumpSeq_ = 0;
    std::string deferJump(const AstNode& jump, int kind, const char* plain) {
        const auto it = deferJumps_.find(&jump);
        if (!ownErrors_ || it == deferJumps_.end() || !deferJumpIds_.count(it->second)) return std::string(plain) + "\n";
        deferJumpUsed_[it->second] |= kind;
        const char* label = kind == kDeferBreak ? "__nexa_djb" : kind == kDeferContinue ? "__nexa_djc" : "__nexa_djr";
        return "goto " + std::string(label) + std::to_string(deferJumpIds_.at(it->second)) + ";\n";
    }
    // A global's value. One that can throw is worked out in a function of its own, run as
    // the program starts: there the flag can be tested, and an error nothing catches ends
    // the program with "Uncaught error", as an uncaught C++ exception there did.
    template <class VM, class B>
    std::string globalInitCpp(const AstNode& node, VM& vm, B& isStr, B& isFloat, B& isChar, B& isBool) {
        if (!throwingGlobals_.count(&node)) return emitExpr(node.children[0], vm, &isStr, &isFloat, &isChar, &isBool);
        const bool savedExit = errOnThread_;
        emitAtFileScope_ = false;
        errOnThread_ = true;
        const std::string v = emitExpr(node.children[0], vm, &isStr, &isFloat, &isChar, &isBool);
        errOnThread_ = savedExit;
        emitAtFileScope_ = true;
        return "[]() /*__nexa_fnbody*/{ return " + v + "; }()";
    }

    std::string canonicalParamType(const AstNode& fn, size_t i) const {
        if (specAst_ == &fn && i < specTypes_.size()) {
            const std::string& t = specTypes_[i];
            return t.empty() ? "int" : t;
        }
        if (i >= fn.paramTypes.size()) return "int";
        const std::string& pt = fn.paramTypes[i];
        return pt.empty() ? "int" : pt;
    }

    // =====================================================================
    // Pass heavy parameters by const reference
    //
    // `fn total(xs: []int)` used to emit `int total(std::vector<int> xs)`, so every call
    // deep-copied the whole slice — and the same for string, map, struct, Result and json
    // parameters. C passes a pointer; we emit `const std::vector<int>&` wherever that is
    // observationally identical to the copy.
    //
    // The copy is only observable one way: the callee changes the caller's object during
    // the call and then reads the parameter, where a copy would still hold the old value.
    // So a parameter is bound by reference only when all three hold:
    //
    //   1. the callee never modifies it — no assignment, element or field store, mutating
    //      method, `&p`, or hand-off to a function whose signature we cannot see;
    //   2. the callee, transitively, writes nothing the caller's argument could alias: no
    //      global, no `self` field (a method can be called as `p.merge(p)`), nothing
    //      through a pointer;
    //   3. the program never takes a global's address, never splices in inline_cpp!, and
    //      never starts a thread — the three ways a write can happen out of this walk's
    //      sight.
    //
    // Anything that fails a test keeps its by-value signature. This removes copies; it
    // does not change what a program prints.
    // =====================================================================

    // Root variable of an lvalue chain: xs, xs[i], p.a.b, *p, xs[1:2] all root at a name.
    static std::string exprRootVarName(const AstNode& e) {
        switch (e.type) {
            case AstNode::Type::ExprVarRef:
                return e.value;
            case AstNode::Type::ExprArrayIndex:
            case AstNode::Type::ExprMember:
            case AstNode::Type::ExprSlice:
            case AstNode::Type::ExprDeref:
                return e.children.empty() ? std::string() : exprRootVarName(e.children[0]);
            default:
                return std::string();
        }
    }

    static void walkAstNode(const AstNode& n, const std::function<void(const AstNode&)>& f) {
        f(n);
        for (const AstNode& c : n.children) walkAstNode(c, f);
        for (const AstNode& d : n.paramDefaults) walkAstNode(d, f);
    }

    static bool isAssignStmtType(AstNode::Type t) {
        switch (t) {
            case AstNode::Type::Assignment:
            case AstNode::Type::AssnAdd:
            case AstNode::Type::AssnSub:
            case AstNode::Type::AssnMul:
            case AstNode::Type::AssnDiv:
            case AstNode::Type::AssnMod:
            case AstNode::Type::AssnBitAnd:
            case AstNode::Type::AssnBitOr:
            case AstNode::Type::AssnBitXor:
            case AstNode::Type::AssnShl:
            case AstNode::Type::AssnShr:
            case AstNode::Type::AssnIndex:
            case AstNode::Type::IncPost:
            case AstNode::Type::DecPost:
                return true;
            default:
                return false;
        }
    }

    // Built-in container methods known to leave the receiver alone.
    static bool isReadOnlyBuiltinMethod(const std::string& m) {
        return m == "len" || m == "size" || m == "has" || m == "contains" || m == "index_of" ||
               m == "last_index_of" ||
               m == "get" || m == "get_at" || m == "keys" || m == "values" || m == "count" ||
               m == "empty" || m == "ok" || m == "value" || m == "error" || m == "stringify" ||
               m == "join" || m == "min" || m == "max" || m == "sum" || m == "first" || m == "last" ||
               m == "find" || m == "any" || m == "all" || m == "filter" || m == "map";
    }


    // xs.sort_by(f), in place and stable: elements f does not put apart keep their
    // order, which is the point of sorting records by one field. Runs of 32 are
    // insertion-sorted where they lie, so a short slice allocates nothing; a longer
    // one gets one buffer of n elements and bottom-up merges that ping-pong between
    // it and the slice, through two pointers that swap, so the merge is emitted once.
    // A []bool's bits have no pointer, so it names the two in turn instead. Elements
    // are moved, never copied, and the element type is spelled out (not auto) so a
    // []bool's bit proxies are read as values.
    static std::string emitSliceSortBy(const std::string& recv, const std::string& f,
                                       const std::string& elemCpp, const std::string& open) {
        const bool bits = elemCpp == "bool";
        auto merge = [](const std::string& S, const std::string& D) {
            return " for (size_t __lo = 0; __lo < __n; __lo += 2 * __w) {"
                   " size_t __m = __n - __lo > __w ? __lo + __w : __n;"
                   " size_t __hi = __n - __m > __w ? __m + __w : __n;"
                   " size_t __i = __lo, __j = __m, __k = __lo;"
                   " while (__i < __m && __j < __hi) { if (__f(" + S + "[__j], " + S + "[__i])) " + D +
                   "[__k++] = std::move(" + S + "[__j++]); else " + D + "[__k++] = std::move(" + S + "[__i++]); }"
                   " while (__i < __m) " + D + "[__k++] = std::move(" + S + "[__i++]);"
                   " while (__j < __hi) " + D + "[__k++] = std::move(" + S + "[__j++]); }";
        };
        return open + " auto& __v = " + recv + "; auto&& __f = " + f + "; size_t __n = __v.size();"
               " for (size_t __s = 0; __s < __n; __s += 32) { size_t __e = __n - __s > 32 ? __s + 32 : __n;"
               " for (size_t __i = __s + 1; __i < __e; __i++) { " + elemCpp + " __x = std::move(__v[__i]); size_t __j = __i;"
               " for (; __j > __s && __f(__x, __v[__j - 1]); __j--) __v[__j] = std::move(__v[__j - 1]);"
               " __v[__j] = std::move(__x); } }"
               " if (__n <= 32) return;"
               " std::vector<" + elemCpp + "> __b(__n); bool __inB = false;" +
               (bits ? " for (size_t __w = 32; __w < __n; __w *= 2) { if (!__inB) {" + merge("__v", "__b") + " } else {" +
                           merge("__b", "__v") + " } __inB = !__inB; }"
                     : " " + elemCpp + "* __src = __v.data(); " + elemCpp + "* __dst = __b.data();"
                       " for (size_t __w = 32; __w < __n; __w *= 2) {" + merge("__src", "__dst") +
                       " " + elemCpp + "* __t = __src; __src = __dst; __dst = __t; __inB = !__inB; }") +
               " if (__inB) for (size_t __i = 0; __i < __n; __i++) __v[__i] = std::move(__b[__i]); })()";
    }

    // Type of an lvalue chain (xs, p.a.b, xs[i], *p) rooted at `rootName`, given that
    // name's Nexa type. Empty when the chain leaves what the tables know.
    std::string chainTypeFrom(const AstNode& e, const std::string& rootName,
                              const std::string& rootType) const {
        switch (e.type) {
            case AstNode::Type::ExprVarRef:
                return e.value == rootName ? rootType : std::string();
            case AstNode::Type::ExprDeref: {
                if (e.children.empty()) return std::string();
                std::string t = chainTypeFrom(e.children[0], rootName, rootType);
                return isPointerType(t) ? pointerPointeeType(t) : std::string();
            }
            case AstNode::Type::ExprSlice:
                return e.children.empty() ? std::string()
                                          : chainTypeFrom(e.children[0], rootName, rootType);
            case AstNode::Type::ExprArrayIndex: {
                if (e.children.empty()) return std::string();
                std::string t = chainTypeFrom(e.children[0], rootName, rootType);
                if (nexaIsSliceType(t)) return nexaSliceElem(t);
                if (nexaIsMapType(t)) {
                    std::string k, v;
                    return nexaSplitMapType(t, k, v) ? v : std::string();
                }
                if (t == "string") return "char";
                return std::string();
            }
            case AstNode::Type::ExprMember: {
                if (e.children.empty()) return std::string();
                std::string t = chainTypeFrom(e.children[0], rootName, rootType);
                if (isPointerType(t)) t = pointerPointeeType(t);
                if (!isStructDeclType(t)) return std::string();
                auto s = structFields_.find(structNameFromDecl(t));
                if (s == structFields_.end()) return std::string();
                auto f = s->second.find(e.value);
                return f == s->second.end() ? std::string() : f->second;
            }
            default:
                return std::string();
        }
    }

    // Does `call` (a `.`/`->` method call) modify the object it is called on? A user's own
    // struct method is emitted as a non-const member function, so calling one counts —
    // both because it may write a field and because it would not compile against a const
    // reference. An unrecognised receiver type is assumed to be modified.
    bool methodCallMutatesReceiver(const AstNode& call, const std::string& rootName,
                                   const std::string& rootType) const {
        if (call.children.empty()) return true;
        std::string recvT = chainTypeFrom(call.children[0], rootName, rootType);
        if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
        if (isStructDeclType(recvT)) return true;
        if (recvT.empty()) return true;
        return !isReadOnlyBuiltinMethod(call.value);
    }

    // Deliberately reads ast_ rather than fnOverloadSlots_: this analysis runs before the
    // overload table is built, because struct method declarations are emitted before that.
    bool isUserFunctionName(const std::string& name) const {
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Function && !n.isExtern && n.value == name) return true;
        }
        return false;
    }

    // Parameter types worth a reference. Scalars, enums, pointers and closures are already
    // cheap; `cpp:` header types are left alone because we do not know what they support.
    bool typeIsHeavyParam(const std::string& t) const {
        if (t == "string" || t == "json") return true;
        if (nexaIsSliceType(t) || nexaIsMapType(t) || nexaIsResultType(t)) return true;
        if (isStructDeclType(t)) return structCppNames_.count(structNameFromDecl(t)) > 0;
        return false;
    }

    bool typeHoldsClosure(const std::string& t, std::set<std::string>& seen) const {
        if (nexaIsFnType(t)) return true;
        if (nexaIsSliceType(t)) return typeHoldsClosure(nexaSliceElem(t), seen);
        if (nexaIsResultType(t)) return typeHoldsClosure(nexaResultInner(t), seen);
        if (nexaIsMapType(t)) {
            std::string k, v;
            return nexaSplitMapType(t, k, v) && (typeHoldsClosure(k, seen) || typeHoldsClosure(v, seen));
        }
        if (isStructDeclType(t)) return structHoldsClosure(structNameFromDecl(t), seen);
        return false;
    }
    bool structHoldsClosure(const std::string& name, std::set<std::string>& seen) const {
        if (!seen.insert(name).second) return false;
        auto it = structFields_.find(name);
        if (it == structFields_.end()) return false;
        for (const auto& kv : it->second) {
            if (typeHoldsClosure(kv.second, seen)) return true;
        }
        return false;
    }

    // std::map::operator[] is non-const and inserts a default element on a miss, so a map
    // reached through a const reference neither compiles nor keeps today's behaviour. A
    // parameter whose type contains a map anywhere therefore may not be indexed.
    bool typeMentionsMap(const std::string& t, std::set<std::string>& seen) const {
        if (nexaIsMapType(t)) return true;
        if (nexaIsSliceType(t)) return typeMentionsMap(nexaSliceElem(t), seen);
        if (nexaIsResultType(t)) return typeMentionsMap(nexaResultInner(t), seen);
        if (isStructDeclType(t)) {
            std::string s = structNameFromDecl(t);
            if (!seen.insert(s).second) return false;
            auto it = structFields_.find(s);
            if (it == structFields_.end()) return false;
            for (const auto& kv : it->second) {
                if (typeMentionsMap(kv.second, seen)) return true;
            }
        }
        return false;
    }

    bool bodyMutatesName(const std::vector<AstNode>& body, const std::string& name,
                         const std::string& nameType, bool indexingIsSafe) const {
        bool hit = false;
        std::function<void(const AstNode&)> visit = [&](const AstNode& n) {
            if (hit) return;
            if (isAssignStmtType(n.type)) {
                if (n.value == name) hit = true;
                return;
            }
            switch (n.type) {
                case AstNode::Type::AssnMember:
                case AstNode::Type::AssnDeref:
                case AstNode::Type::ExprAddrOf:
                case AstNode::Type::StmtDelete:
                    if (!n.children.empty() && exprRootVarName(n.children[0]) == name) hit = true;
                    break;
                case AstNode::Type::ExprArrayIndex:
                    if (!indexingIsSafe && !n.children.empty() &&
                        exprRootVarName(n.children[0]) == name) {
                        hit = true;
                    }
                    break;
                case AstNode::Type::FnCall:
                case AstNode::Type::ExprCall:
                    if (n.initValue == "." || n.initValue == "->") {
                        if (!n.children.empty() && exprRootVarName(n.children[0]) == name &&
                            methodCallMutatesReceiver(n, name, nameType)) {
                            hit = true;
                        }
                    } else if (!isUserFunctionName(n.value)) {
                        // A C header, an extern declaration or a closure variable can take
                        // the argument by non-const reference; we cannot see the signature.
                        for (const AstNode& a : n.children) {
                            if (exprRootVarName(a) == name) hit = true;
                        }
                    }
                    break;
                default:
                    break;
            }
        };
        for (const AstNode& s : body) walkAstNode(s, visit);
        return hit;
    }

    bool bodyWritesNonLocal(const AstNode& fn, const std::set<std::string>& globals) const {
        const bool isMethod = !fn.receiverType.empty();
        bool hit = false;
        auto aliasable = [&](const std::string& root) {
            return !root.empty() && (globals.count(root) > 0 || (isMethod && root == "self"));
        };
        auto rootTypeOf = [&](const std::string& root) -> std::string {
            if (isMethod && root == "self") return fn.receiverType;
            auto it = passGlobalTypes_.find(root);
            return it == passGlobalTypes_.end() ? std::string() : it->second;
        };
        // Names that hold a pointer: what is stored through one with a plain dot
        // can be the caller's, as with ->.
        std::set<std::string> pointerNames;
        for (size_t i = 0; i < fn.paramNames.size(); i++) {
            if (isPointerType(canonicalParamType(fn, i))) pointerNames.insert(fn.paramNames[i]);
        }
        std::function<void(const AstNode&)> lets = [&](const AstNode& n) {
            if (n.type != AstNode::Type::Variable) return;
            bool ptr = isPointerType(n.declType);
            if (!ptr && !n.children.empty()) {
                const AstNode::Type t = n.children[0].type;
                ptr = t == AstNode::Type::ExprAddrOf || t == AstNode::Type::ExprNew;
            }
            if (ptr) pointerNames.insert(n.value);
        };
        for (const AstNode& s : fn.children) walkAstNode(s, lets);
        // A closure can do anything its maker could, including change the caller's
        // variables: calling one -- a fn value in a parameter, a local, a global or a
        // struct field, or (expr)(...) -- counts as a write the caller can see.
        std::set<std::string> valueNames(fn.paramNames.begin(), fn.paramNames.end());
        std::function<void(const AstNode&)> named = [&](const AstNode& n) {
            if (n.type == AstNode::Type::Variable) valueNames.insert(n.value);
        };
        for (const AstNode& s : fn.children) walkAstNode(s, named);
        auto isClosureField = [&](const std::string& name) {
            for (const auto& st : structFields_) {
                auto f = st.second.find(name);
                if (f != st.second.end() && nexaIsFnType(f->second)) return true;
            }
            return false;
        };
        std::function<void(const AstNode&)> visit = [&](const AstNode& n) {
            if (hit) return;
            if (n.type == AstNode::Type::ExprCall) { hit = true; return; }
            if (n.type == AstNode::Type::FnCall) {
                if (n.initValue.empty() && !isUserFunctionName(n.value) &&
                    (valueNames.count(n.value) || globals.count(n.value))) { hit = true; return; }
                if ((n.initValue == "." || n.initValue == "->") && isClosureField(n.value)) { hit = true; return; }
            }
            if (isAssignStmtType(n.type)) {
                if (aliasable(n.value)) hit = true;
                return;
            }
            switch (n.type) {
                case AstNode::Type::AssnDeref:
                case AstNode::Type::InlineCpp:
                case AstNode::Type::InlineAsm:
                    hit = true;  // a store through a pointer can land anywhere
                    break;
                case AstNode::Type::AssnMember:
                    if (!n.children.empty()) {
                        const std::string root = exprRootVarName(n.children[0]);
                        if (n.children[0].isArrowMember) hit = true;
                        else if (aliasable(root)) hit = true;
                        else if (pointerNames.count(root)) hit = true;  // p.x = v through a pointer
                    }
                    break;
                case AstNode::Type::FnCall:
                case AstNode::Type::ExprCall:
                    if (n.initValue == "->") {
                        if (!isReadOnlyBuiltinMethod(n.value)) hit = true;
                    } else if (n.initValue == ".") {
                        std::string root = n.children.empty() ? std::string()
                                                             : exprRootVarName(n.children[0]);
                        if (aliasable(root) && methodCallMutatesReceiver(n, root, rootTypeOf(root))) {
                            hit = true;
                        } else if (pointerNames.count(root) && !isReadOnlyBuiltinMethod(n.value)) {
                            hit = true;  // p.push(x), p.items.push(x) through a pointer
                        }
                    } else if (!isUserFunctionName(n.value)) {
                        for (const AstNode& a : n.children) {
                            if (aliasable(exprRootVarName(a))) hit = true;
                        }
                    }
                    break;
                default:
                    break;
            }
        };
        for (const AstNode& s : fn.children) walkAstNode(s, visit);
        return hit;
    }

    void collectCalledNames(const AstNode& fn, std::set<std::string>& out) const {
        std::function<void(const AstNode&)> visit = [&](const AstNode& n) {
            if (n.type != AstNode::Type::FnCall && n.type != AstNode::Type::ExprCall) return;
            out.insert(n.value);  // by name: method and free-function names share one table
        };
        for (const AstNode& s : fn.children) walkAstNode(s, visit);
    }

    void analyzeParamPassing() {
        paramByRef_.clear();
        passGlobalTypes_.clear();
        // Exported DLL functions keep the C ABI their declaration promises.
        if (buildDll_) return;

        std::set<std::string> globals;
        for (const AstNode& n : ast_) {
            if (n.type != AstNode::Type::Variable) continue;
            globals.insert(n.value);
            // Only the written-down type; an inferred one stays unknown, which makes the
            // answer more conservative rather than wrong.
            if (!n.declType.empty()) passGlobalTypes_[n.value] = n.declType;
        }

        bool aliasUnsafeProgram = false;
        std::function<void(const AstNode&)> scanProgram = [&](const AstNode& n) {
            switch (n.type) {
                case AstNode::Type::InlineCpp:
                case AstNode::Type::ThreadSpawn:
                case AstNode::Type::ThreadWorker:
                case AstNode::Type::ThreadRun:
                    aliasUnsafeProgram = true;
                    break;
                case AstNode::Type::ExprAddrOf:
                    if (!n.children.empty() && globals.count(exprRootVarName(n.children[0]))) {
                        aliasUnsafeProgram = true;
                    }
                    break;
                default:
                    break;
            }
        };
        for (const AstNode& n : ast_) walkAstNode(n, scanProgram);
        if (aliasUnsafeProgram) return;

        struct PassFn {
            const AstNode* node = nullptr;
            bool writes = false;
            std::set<std::string> calls;
        };
        std::vector<PassFn> fns;
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Function && !n.isExtern) {
                fns.push_back({&n, false, {}});
            } else if (n.type == AstNode::Type::StructDef) {
                if (!n.typeParams.empty()) continue;
                for (const AstNode& m : n.children) {
                    if (m.type == AstNode::Type::Function) fns.push_back({&m, false, {}});
                }
            }
        }
        for (const AstNode& n : structInst_) {
            for (const AstNode& m : n.children) {
                if (m.type == AstNode::Type::Function) fns.push_back({&m, false, {}});
            }
        }
        for (PassFn& f : fns) {
            f.writes = bodyWritesNonLocal(*f.node, globals);
            collectCalledNames(*f.node, f.calls);
        }
        // Propagate "writes something the caller can see" along the call graph, by name, to
        // a fixed point. Two functions sharing a name (overloads, or a method and a free
        // function) share one entry, which only makes the answer more conservative.
        for (bool changed = true; changed;) {
            changed = false;
            std::set<std::string> writerNames;
            for (const PassFn& f : fns) {
                if (f.writes) writerNames.insert(f.node->value);
            }
            for (PassFn& f : fns) {
                if (f.writes) continue;
                for (const std::string& c : f.calls) {
                    if (writerNames.count(c)) {
                        f.writes = true;
                        changed = true;
                        break;
                    }
                }
            }
        }

        for (const PassFn& f : fns) {
            std::vector<bool> byRef(f.node->paramNames.size(), false);
            if (!f.writes) {
                for (size_t i = 0; i < f.node->paramNames.size(); i++) {
                    std::string t = canonicalParamType(*f.node, i);
                    if (!typeIsHeavyParam(t)) continue;
                    std::set<std::string> seen;
                    bool indexingIsSafe = !typeMentionsMap(t, seen);
                    if (!bodyMutatesName(f.node->children, f.node->paramNames[i], t, indexingIsSafe)) {
                        byRef[i] = true;
                    }
                }
            }
            paramByRef_[f.node] = std::move(byRef);
        }
    }

    bool paramIsByRef(const AstNode& fn, size_t i) const {
        auto it = paramByRef_.find(&fn);
        if (it == paramByRef_.end() || i >= it->second.size()) return false;
        return it->second[i];
    }

    std::string paramSigCpp(const AstNode& fn, size_t i) const {
        std::string cpp = nexaTypeToCpp(canonicalParamType(fn, i));
        return paramIsByRef(fn, i) ? ("const " + cpp + "&") : cpp;
    }

    std::map<const AstNode*, std::vector<bool>> paramByRef_;
    std::map<std::string, std::string> passGlobalTypes_;

    static size_t fnMinArgs(const AstNode& fn) {
        size_t minArgs = fn.paramNames.size();
        for (size_t i = 0; i < fn.paramHasDefault.size(); ++i) {
            if (fn.paramHasDefault[i]) {
                minArgs = i;
                break;
            }
        }
        return minArgs;
    }

    static bool typesMatchForOverload(const std::string& formal, const std::string& actual) {
        if (formal == actual) return true;
        if (nexaIsFloatType(formal) && (actual == "int" || nexaIsFloatType(actual))) return true;
        if (nexaIsNumericIntType(formal) && nexaIsNumericIntType(actual)) return true;
        // null is compatible with any pointer parameter
        if (isPointerType(formal) && actual == "null") return true;
        // C strings: string literals/values pass to *char extern params
        if (isPointerType(formal) && pointerPointeeType(formal) == "char" && actual == "string") return true;
        return false;
    }

    std::string inferReturnNexaType(const AstNode& fn) const {
        if (!fn.fnReturnType.empty()) return fn.fnReturnType;
        if (fn.isExtern) return "int";
        bool hasValRet = false, hasVoidRet = false;
        stmtsClassifyReturns(fn.children, hasValRet, hasVoidRet);
        if (hasValRet) return "int";
        return "void";
    }

    static std::string libcHeaderReturnHint(const std::string& name) {
        // Used only when a C/C++ header was #included. char* APIs become Nexa string.
        std::string bare = name;
        size_t col = name.rfind("::");
        if (col != std::string::npos) bare = name.substr(col + 2);
        static const char* kString[] = {
            "getenv", "strerror", "strstr", "strchr", "strrchr", "strcpy", "strncpy",
            "strcat", "strncat", "strtok", "strdup", "strpbrk", "asctime", "ctime",
            "tmpnam", "gets", nullptr
        };
        static const char* kVoidPtr[] = {
            "malloc", "calloc", "realloc", "memcpy", "memmove", "memset",
            "fopen", "freopen", "bsearch", nullptr
        };
        static const char* kVoid[] = {
            "free", "exit", "abort", "srand", "perror", "clearerr", "rewind", "qsort", nullptr
        };
        static const char* kFloat[] = {
            "atof", "strtod", "sin", "cos", "tan", "asin", "acos", "atan", "atan2",
            "sqrt", "fabs", "pow", "floor", "ceil", "log", "log10", "exp", nullptr
        };
        static const char* kSizeT[] = {
            "fread", "fwrite", "strftime", nullptr
        };
        auto has = [&](const char* const* tbl) {
            for (int i = 0; tbl[i]; i++) {
                if (bare == tbl[i]) return true;
            }
            return false;
        };
        if (has(kString)) return "string";
        if (has(kVoidPtr)) return "*void";
        if (has(kVoid)) return "void";
        if (has(kFloat)) return "float";
        if (has(kSizeT)) return "size_t";
        return "int";
    }

    static bool isCppDeclType(const std::string& t) {
        return t.size() >= 4 && t.compare(0, 4, "cpp:") == 0;
    }
    static std::string cppNameFromDecl(const std::string& t) {
        return t.substr(4);
    }

    bool hasNexaFnNamed(const std::string& name) const {
        for (const FnOverloadSlot& sl : fnOverloadSlots_) {
            if (sl.name == name) return true;
        }
        return false;
    }

    std::string fnTypeFromFnAst(const AstNode& fn) const {
        std::vector<std::string> params;
        for (size_t i = 0; i < fn.paramNames.size(); i++) {
            params.push_back(canonicalParamType(fn, i));
        }
        return nexaMakeFnType(params, inferReturnNexaType(fn));
    }

    // A bare name is the file it was written in. prefix.name is named outright,
    // and an extern fn is a C symbol, so both are visible from every file —
    // unless it was written priv, in which case only that file sees it.
    bool sameFileScope(const std::string& name, const std::string& useFile) const {
        auto pit = privateDeclFile_.find(name);
        if (pit != privateDeclFile_.end()) {
            // Empty useFile: method signatures and other nested nodes are often
            // unstamped; treat as same-file. Cross-file uses carry a path.
            if (useFile.empty()) return true;
            return pit->second.empty() || pit->second == useFile;
        }
        if (useFile.empty() || name.find('.') != std::string::npos) return true;
        auto it = fileScopeFile_.find(name);
        if (it == fileScopeFile_.end() || it->second.empty()) return true;
        return it->second == useFile;
    }

    static std::string privateDeclMessage(const std::string& name) {
        size_t d = name.find('.');
        if (d != std::string::npos && d + 1 < name.size()) {
            return "'" + name.substr(d + 1) + "' is private to " + name.substr(0, d);
        }
        return "'" + name + "' is private to that file";
    }

    void noteStructPrivMembers(const AstNode& node) {
        structDefFile_[node.value] = node.srcFile;
        auto& priv = privateStructMembers_[node.value];
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            if (i < node.paramIsPrivate.size() && node.paramIsPrivate[i]) {
                priv.insert(node.paramNames[i]);
            }
        }
        for (const AstNode& meth : node.children) {
            if (meth.type == AstNode::Type::Function && meth.isPrivate) {
                priv.insert(meth.value);
            }
        }
        if (priv.empty()) privateStructMembers_.erase(node.value);
    }

    // A priv field or method is only for the file that wrote the struct.
    bool sameStructMemberScope(const std::string& structName, const std::string& member,
                               const std::string& useFile) const {
        auto pit = privateStructMembers_.find(structName);
        if (pit == privateStructMembers_.end() || !pit->second.count(member)) return true;
        auto fit = structDefFile_.find(structName);
        const std::string& defFile = (fit != structDefFile_.end()) ? fit->second : std::string();
        if (useFile.empty()) return defFile.empty();
        return defFile.empty() || defFile == useFile;
    }

    std::string privateStructMemberMessage(const std::string& structName, const std::string& member) const {
        size_t d = structName.find('.');
        if (d != std::string::npos && d + 1 < structName.size()) {
            return "'" + member + "' is private on " + structName.substr(d + 1);
        }
        return "'" + member + "' is private on " + structName;
    }

    void semCheckStructMemberPriv(const AstNode& at, const std::string& structName,
                                  const std::string& member) const {
        std::string use = at.srcFile;
        // AssnMember targets and some postfix nodes are not stamped; the
        // enclosing statement's file (semLoc_) is the file that wrote them.
        if (use.empty() && semLoc_) use = semLoc_->srcFile;
        if (sameStructMemberScope(structName, member, use)) return;
        // A method of this struct may always use its own priv fields and methods.
        const std::string selfT = lookupNexaDecl("self");
        if (isStructDeclType(selfT) && structNameFromDecl(selfT) == structName) return;
        semError(at, privateStructMemberMessage(structName, member));
    }

    std::string uniqueNamedFnType(const std::string& name, const std::string& useFile = "") const {
        int n = 0;
        size_t slot = 0;
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            if (fnOverloadSlots_[s].name != name) continue;
            if (!ast_[fnOverloadSlots_[s].astIndex].isExtern && !sameFileScope(name, useFile)) continue;
            n++;
            slot = s;
        }
        if (n != 1) return "";
        const AstNode& fn = ast_[fnOverloadSlots_[slot].astIndex];
        if (fnHasShapeParams(fn)) {
            throw std::runtime_error("'" + name +
                "' takes a shape, so the struct is chosen at the call; it cannot be passed as a value");
        }
        if (fnHasTypeParams(fn)) {
            throw std::runtime_error("'" + name +
                "' names a type, so the type is chosen at the call; it cannot be passed as a value");
        }
        return fnTypeFromFnAst(fn);
    }

    size_t uniqueNamedFnSlot(const std::string& name, const std::string& useFile = "") const {
        int n = 0;
        size_t slot = 0;
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            if (fnOverloadSlots_[s].name != name) continue;
            if (!ast_[fnOverloadSlots_[s].astIndex].isExtern && !sameFileScope(name, useFile)) continue;
            n++;
            slot = s;
        }
        if (n != 1) {
            throw std::runtime_error("Cannot use overloaded function '" + name + "' as a value");
        }
        if (fnHasShapeParams(ast_[fnOverloadSlots_[slot].astIndex])) {
            throw std::runtime_error("'" + name +
                "' takes a shape, so the struct is chosen at the call; it cannot be passed as a value");
        }
        if (fnHasTypeParams(ast_[fnOverloadSlots_[slot].astIndex])) {
            throw std::runtime_error("'" + name +
                "' names a type, so the type is chosen at the call; it cannot be passed as a value");
        }
        return slot;
    }

    std::string fnTypeFromLambdaAst(const AstNode& e) const {
        std::vector<std::string> params;
        for (size_t i = 0; i < e.paramNames.size(); i++) {
            params.push_back(i < e.paramTypes.size() && !e.paramTypes[i].empty() ? e.paramTypes[i] : "int");
        }
        std::string ret = e.fnReturnType;
        if (ret.empty()) {
            bool hasValRet = false, hasVoidRet = false;
            stmtsClassifyReturns(e.children, hasValRet, hasVoidRet);
            ret = hasValRet ? "int" : "void";
        }
        return nexaMakeFnType(params, ret);
    }

    bool isHeaderImportedCall(const std::string& name) const {
        return modules_.hasCppHeader() && !hasNexaFnNamed(name);
    }

    static bool isShapeType(const std::string& t) {
        return t.size() >= 6 && t.compare(0, 6, "shape:") == 0;
    }
    static std::string shapeNameFromDecl(const std::string& t) { return t.substr(6); }

    // A parameter may be a shape, or a pointer to one. Anything wrapped
    // further (a list, a map, a Result) is a value, and a shape is not one.
    bool isShapeFormal(const std::string& t) const {
        std::string u = t;
        if (isPointerType(u)) {
            u = pointerPointeeType(u);
            if (isPointerType(u)) return false;
        }
        return isShapeType(u);
    }
    std::string shapeFormalName(const std::string& formal) const {
        std::string u = isPointerType(formal) ? pointerPointeeType(formal) : formal;
        return isShapeType(u) ? shapeNameFromDecl(u) : formal;
    }
    std::string shapeMentioned(const std::string& t) const {
        size_t p = t.find("shape:");
        if (p == std::string::npos) return "";
        size_t b = p + 6, e = b;
        while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_' || t[e] == '.')) e++;
        return t.substr(b, e - b);
    }
    bool fnHasShapeParams(const AstNode& fn) const {
        if (shapes_.empty()) return false;
        for (const std::string& t : fn.paramTypes) {
            if (t.find("shape:") != std::string::npos) return true;
        }
        return false;
    }
    const ShapeSig* findShapeSig(const std::string& shape, const std::string& method) const {
        auto it = shapes_.find(shape);
        if (it == shapes_.end()) return nullptr;
        for (const ShapeSig& sig : it->second) {
            if (sig.name == method) return &sig;
        }
        return nullptr;
    }

    // Empty when the struct has every function the shape names, with the same
    // arguments and the same return. Otherwise a sentence that says what is missing.
    std::string structShapeFail(const std::string& structName, const std::string& shapeName) const {
        auto sh = shapes_.find(shapeName);
        if (sh == shapes_.end()) return "unknown shape '" + shapeName + "'";
        auto methods = structMethods_.find(structName);
        for (const ShapeSig& sig : sh->second) {
            const AstNode* m = nullptr;
            if (methods != structMethods_.end()) {
                auto mit = methods->second.find(sig.name);
                if (mit != methods->second.end()) m = mit->second;
            }
            if (!m || m->isPrivate) {
                return structName + " has no " + sig.name + "() for " + shapeName;
            }
            if (m->paramNames.size() != sig.paramTypes.size()) {
                return structName + "." + sig.name + "() does not match " + shapeName + "." + sig.name + "()";
            }
            for (size_t i = 0; i < sig.paramTypes.size(); i++) {
                std::string got = canonicalParamType(*m, i);
                if (got != sig.paramTypes[i]) {
                    return structName + "." + sig.name + "() takes " + got + ", " +
                           shapeName + "." + sig.name + "() takes " + sig.paramTypes[i];
                }
            }
            std::string ret = inferReturnNexaType(*m);
            if (ret != sig.ret) {
                return structName + "." + sig.name + "() returns " + ret + ", " +
                       shapeName + "." + sig.name + "() returns " + sig.ret;
            }
        }
        return "";
    }

    // True when a shape parameter accepts this argument. A failing struct sets
    // fail; a formal that is not a shape returns false and leaves fail alone.
    bool shapeArgMatches(const std::string& formal, const std::string& actual, std::string& fail) const {
        if (!isShapeFormal(formal)) return false;
        const bool fptr = isPointerType(formal);
        const bool aptr = isPointerType(actual);
        const std::string shape = shapeFormalName(formal);
        if (fptr != aptr) {
            std::string a = aptr ? pointerPointeeType(actual) : actual;
            if (isStructDeclType(a)) {
                const std::string sn = structNameFromDecl(a);
                fail = fptr ? (sn + " is a struct, and " + shape + " takes a pointer")
                            : (sn + " is a pointer, and " + shape + " takes the struct");
            }
            return false;
        }
        std::string a = aptr ? pointerPointeeType(actual) : actual;
        if (!isStructDeclType(a)) {
            if (!actual.empty()) fail = shape + " takes a struct, not " + actual;
            return false;
        }
        std::string why = structShapeFail(structNameFromDecl(a), shape);
        if (!why.empty()) {
            fail = why;
            return false;
        }
        return true;
    }

    size_t slotForAst(size_t astIdx) const {
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            if (fnOverloadSlots_[s].astIndex == astIdx) return s;
        }
        return static_cast<size_t>(-1);
    }
    const std::vector<ShapeSpec>* shapeSpecsForAst(size_t astIdx) const {
        size_t slot = slotForAst(astIdx);
        if (slot == static_cast<size_t>(-1)) return nullptr;
        auto it = shapeSpecs_.find(slot);
        if (it == shapeSpecs_.end() || it->second.empty()) return nullptr;
        return &it->second;
    }
    // The type as it was written, never the struct substituted for this copy.
    // A call inside a specialized function still names the shape on the callee.
    std::string writtenParamType(const AstNode& fn, size_t i) const {
        if (i >= fn.paramTypes.size() || fn.paramTypes[i].empty()) return "int";
        return fn.paramTypes[i];
    }
    std::vector<std::string> shapeSubstTypes(const AstNode& fn, const std::vector<std::string>& argT) const {
        std::vector<std::string> types;
        for (size_t i = 0; i < fn.paramNames.size(); i++) {
            std::string formal = writtenParamType(fn, i);
            if (isShapeFormal(formal) && i < argT.size()) types.push_back(argT[i]);
            else types.push_back(formal);
        }
        return types;
    }
    static std::string concreteTag(const std::string& t) {
        std::string u = t;
        std::string p;
        if (isPointerType(u)) {
            p = "p_";
            u = pointerPointeeType(u);
        }
        if (isStructDeclType(u)) return p + structNameFromDecl(u);
        return p + u;
    }
    static bool fnHasTypeParams(const AstNode& fn) { return !fn.typeParams.empty(); }
    static bool isTypeVar(const std::string& t) {
        return t.size() >= 8 && t.compare(0, 8, "typevar:") == 0;
    }
    static std::string typeVarName(const std::string& t) { return t.substr(8); }

    // A C++ name for a concrete type: list_int, Result_string, map_string_int.
    std::string typeFileTag(const std::string& t) const {
        if (nexaIsSliceType(t)) return "list_" + typeFileTag(nexaSliceElem(t));
        if (nexaIsResultType(t)) return "Result_" + typeFileTag(nexaResultInner(t));
        if (nexaIsMapType(t)) {
            std::string k, v;
            if (nexaSplitMapType(t, k, v)) return "map_" + typeFileTag(k) + "_" + typeFileTag(v);
        }
        if (isPointerType(t)) return "p_" + typeFileTag(pointerPointeeType(t));
        std::string s = isStructDeclType(t) ? structNameFromDecl(t) : (isEnumDeclType(t) ? enumNameFromDecl(t) : t);
        std::string o;
        for (char c : s) {
            unsigned char u = (unsigned char)c;
            o += (std::isalnum(u) || c == '_') ? c : '_';
        }
        return o.empty() ? std::string("t") : o;
    }

    static void substTypeStr(std::string& t, const std::map<std::string, std::string>& b) {
        if (t.find("typevar:") == std::string::npos) return;
        std::string out;
        for (size_t i = 0; i < t.size();) {
            if (t.compare(i, 8, "typevar:") == 0) {
                size_t k = i + 8;
                while (k < t.size() && (std::isalnum((unsigned char)t[k]) || t[k] == '_')) k++;
                std::string name = t.substr(i + 8, k - (i + 8));
                auto it = b.find(name);
                out += it == b.end() ? t.substr(i, k - i) : it->second;
                i = k;
            } else {
                out += t[i++];
            }
        }
        t = std::move(out);
    }
    static void substTypeTree(AstNode& n, const std::map<std::string, std::string>& b) {
        substTypeStr(n.declType, b);
        substTypeStr(n.fnReturnType, b);
        substTypeStr(n.receiverType, b);
        for (std::string& p : n.paramTypes) substTypeStr(p, b);
        for (AstNode& c : n.children) substTypeTree(c, b);
        for (AstNode& d : n.paramDefaults) substTypeTree(d, b);
    }

    // Bind each type name from the arguments. T in []T, map[K]V, Result[T], *T, or T itself.
    bool unifyType(const std::string& formal, const std::string& actual,
                   std::map<std::string, std::string>& b, std::string& fail) const {
        if (isTypeVar(formal)) {
            const std::string name = typeVarName(formal);
            auto it = b.find(name);
            if (it != b.end()) {
                if (it->second != actual) {
                    fail = name + " is " + it->second + " and " + actual;
                    return false;
                }
                return true;
            }
            if (actual.empty() || isTypeVar(actual)) {
                fail = name + " has no value to take its type from";
                return false;
            }
            b[name] = actual;
            return true;
        }
        if (formal.find("typevar:") == std::string::npos) {
            return formal == actual || typesMatchForOverload(formal, actual);
        }
        if (nexaIsSliceType(formal) && nexaIsSliceType(actual)) {
            return unifyType(nexaSliceElem(formal), nexaSliceElem(actual), b, fail);
        }
        if (isPointerType(formal) && isPointerType(actual)) {
            return unifyType(pointerPointeeType(formal), pointerPointeeType(actual), b, fail);
        }
        if (nexaIsResultType(formal) && nexaIsResultType(actual)) {
            return unifyType(nexaResultInner(formal), nexaResultInner(actual), b, fail);
        }
        if (nexaIsMapType(formal) && nexaIsMapType(actual)) {
            std::string fk, fv, ak, av;
            if (!nexaSplitMapType(formal, fk, fv) || !nexaSplitMapType(actual, ak, av)) {
                fail = formal + " and " + actual;
                return false;
            }
            return unifyType(fk, ak, b, fail) && unifyType(fv, av, b, fail);
        }
        if (nexaIsFnType(formal) && nexaIsFnType(actual)) {
            std::vector<std::string> fp, ap;
            std::string fr, ar;
            if (!nexaSplitFnType(formal, fp, fr) || !nexaSplitFnType(actual, ap, ar) || fp.size() != ap.size()) {
                fail = formal + " and " + actual;
                return false;
            }
            for (size_t i = 0; i < fp.size(); i++) {
                if (!unifyType(fp[i], ap[i], b, fail)) return false;
            }
            return unifyType(fr.empty() ? "int" : fr, ar.empty() ? "int" : ar, b, fail);
        }
        // struct Slot[T] against Slot[int], or enum Option[T] against Option[int].
        auto unifyApplied = [&](const char* tag, size_t tagLen) {
            if (formal.compare(0, tagLen, tag) != 0 || actual.compare(0, tagLen, tag) != 0) return false;
            if (formal.find('[') == std::string::npos || actual.find('[') == std::string::npos) return false;
            std::string fb, ab;
            std::vector<std::string> fa, aa;
            if (!splitAppliedStruct(formal.substr(tagLen), fb, fa) ||
                !splitAppliedStruct(actual.substr(tagLen), ab, aa) ||
                fb != ab || fa.size() != aa.size()) {
                return false;
            }
            for (size_t i = 0; i < fa.size(); i++) {
                if (!unifyType(fa[i], aa[i], b, fail)) return false;
            }
            return true;
        };
        if (unifyApplied("struct:", 7) || unifyApplied("enum:", 5)) return true;
        fail = formal + " and " + actual;
        return false;
    }
    bool unifyFn(const AstNode& fn, const std::vector<std::string>& argT,
                 std::map<std::string, std::string>& b, std::string& fail) const {
        const size_t chk = argT.size() < fn.paramNames.size() ? argT.size() : fn.paramNames.size();
        for (size_t i = 0; i < chk; i++) {
            if (!unifyType(writtenParamType(fn, i), argT[i], b, fail)) return false;
        }
        for (const std::string& name : fn.typeParams) {
            if (!b.count(name)) {
                fail = name + " has no value to take its type from";
                return false;
            }
        }
        // T: Drawable — the bound type must be a struct that has the shape's functions.
        for (size_t i = 0; i < fn.typeParams.size(); i++) {
            if (i >= fn.typeParamBounds.size() || fn.typeParamBounds[i].empty()) continue;
            const std::string& shape = fn.typeParamBounds[i];
            std::string actual = b[fn.typeParams[i]];
            if (isPointerType(actual)) actual = pointerPointeeType(actual);
            if (!isStructDeclType(actual)) {
                fail = fn.typeParams[i] + " is " + actual + ", and " + shape + " needs a struct";
                return false;
            }
            const std::string why = structShapeFail(structNameFromDecl(actual), shape);
            if (!why.empty()) {
                fail = why;
                return false;
            }
        }
        return true;
    }
    std::vector<std::string> appliedParamTypes(const AstNode& fn,
                                               const std::map<std::string, std::string>& b) const {
        std::vector<std::string> types;
        for (size_t i = 0; i < fn.paramNames.size(); i++) {
            std::string formal = writtenParamType(fn, i);
            substTypeStr(formal, b);
            types.push_back(std::move(formal));
        }
        return types;
    }

    std::string shapeSpecCppName(size_t slot, const AstNode& fn, const std::vector<std::string>& types,
                                 const std::map<std::string, std::string>& subst = {}) const {
        if (preserveNames_) {
            std::string n = cppSafeName(fn.value);
            if (!fn.typeParams.empty()) {
                for (const std::string& p : fn.typeParams) {
                    auto it = subst.find(p);
                    n += "__";
                    n += cppSafeName(it == subst.end() ? p : typeFileTag(it->second));
                }
            } else {
                for (size_t i = 0; i < types.size(); i++) {
                    std::string formal = (i < fn.paramTypes.size() && !fn.paramTypes[i].empty()) ? fn.paramTypes[i] : "int";
                    if (!isShapeFormal(formal)) continue;
                    n += "__";
                    n += cppSafeName(concreteTag(types[i]));
                }
            }
            return n;
        }
        size_t k = 0;
        auto it = shapeSpecs_.find(slot);
        if (it != shapeSpecs_.end()) k = it->second.size();
        return "__nexa_fn_" + std::to_string(slot) + "s" + std::to_string(k);
    }
    const ShapeSpec* findShapeSpec(size_t slot, const std::vector<std::string>& types) const {
        auto it = shapeSpecs_.find(slot);
        if (it == shapeSpecs_.end()) return nullptr;
        for (const ShapeSpec& sp : it->second) {
            if (sp.types == types) return &sp;
        }
        return nullptr;
    }

    void discoverFunction(const AstNode& fn) {
        for (const AstNode& d : fn.paramDefaults) discoverNode(d);
        nexaDeclStack_.push_back({});
        if (fn.type == AstNode::Type::MainFunction) {
            for (const std::string& p : fn.paramNames) semDeclare(p, "[]string");
        } else {
            for (size_t i = 0; i < fn.paramNames.size(); i++) semDeclare(fn.paramNames[i], canonicalParamType(fn, i));
            if (!fn.receiverType.empty()) semDeclare("self", fn.receiverType);
        }
        discoverStmts(fn.children);
        nexaDeclStack_.pop_back();
    }
    void discoverSpecialized(const AstNode& fn, const std::vector<std::string>& types) {
        nexaDeclStack_.push_back({});
        for (size_t i = 0; i < fn.paramNames.size() && i < types.size(); i++) semDeclare(fn.paramNames[i], types[i]);
        if (!fn.receiverType.empty()) semDeclare("self", fn.receiverType);
        discoverStmts(fn.children);
        nexaDeclStack_.pop_back();
    }
    void noteShapeCall(const AstNode& e) {
        bool any = false;
        for (const FnOverloadSlot& sl : fnOverloadSlots_) {
            const AstNode& cand = ast_[sl.astIndex];
            if (sl.name == e.value && (fnHasShapeParams(cand) || fnHasTypeParams(cand))) { any = true; break; }
        }
        if (!any) return;
        std::vector<std::string> argT;
        argT.reserve(e.children.size());
        for (const AstNode& a : e.children) argT.push_back(inferExprNexaType(a));
        size_t slot = 0;
        try {
            slot = resolveOverload(e.value, argT, e.srcFile);
        } catch (const std::runtime_error& ex) {
            semError(e, ex.what());
        }
        const AstNode& fn = ast_[fnOverloadSlots_[slot].astIndex];
        if (!fnHasShapeParams(fn) && !fnHasTypeParams(fn)) return;
        std::map<std::string, std::string> subst;
        std::vector<std::string> types;
        if (fnHasTypeParams(fn)) {
            std::string why;
            if (!unifyFn(fn, argT, subst, why)) semError(e, why);
            types = appliedParamTypes(fn, subst);
        } else {
            types = shapeSubstTypes(fn, argT);
        }
        std::string key = std::to_string(slot);
        for (const std::string& t : types) { key.push_back('\n'); key += t; }
        if (!shapeSpecSeen_.insert(key).second) return;
        shapeSpecs_[slot].push_back(ShapeSpec{types, shapeSpecCppName(slot, fn, types, subst), subst});
        for (const AstNode& d : fn.paramDefaults) discoverNode(d);
        discoverSpecialized(fn, types);
    }
    void noteMethodTypeCall(const AstNode& e) {
        if (e.children.empty()) return;
        std::string recvT = inferExprNexaType(e.children[0]);
        if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
        if (!isStructDeclType(recvT)) return;
        const std::string sn = structNameFromDecl(recvT);
        auto mit = structMethods_.find(sn);
        if (mit == structMethods_.end()) return;
        auto fit = mit->second.find(e.value);
        if (fit == mit->second.end() || !fit->second) return;
        const AstNode& meth = *fit->second;
        if (!fnHasTypeParams(meth)) return;
        std::vector<std::string> argT;
        for (size_t i = 1; i < e.children.size(); i++) argT.push_back(inferExprNexaType(e.children[i]));
        std::map<std::string, std::string> subst;
        std::string why;
        if (!unifyFn(meth, argT, subst, why)) semError(e, why);
        std::vector<std::string> types = appliedParamTypes(meth, subst);
        std::string key = sn;
        key.push_back('\n');
        key += meth.value;
        for (const auto& kv : subst) {
            key.push_back('\n');
            key += kv.first;
            key += "=";
            key += kv.second;
        }
        if (!methodTypeSpecSeen_.insert(key).second) return;
        std::string cppName;
        if (preserveNames_) {
            cppName = cppSafeName(sn) + "__" + cppSafeName(meth.value);
            for (const std::string& p : meth.typeParams) {
                auto it = subst.find(p);
                cppName += "__";
                cppName += cppSafeName(it == subst.end() ? p : typeFileTag(it->second));
            }
        } else {
            cppName = "__nexa_M" + std::to_string(methodTypeSpecs_.size());
        }
        methodTypeSpecs_.push_back(MethodTypeSpec{sn, &meth, types, std::move(cppName), subst});
        for (const AstNode& d : meth.paramDefaults) discoverNode(d);
        discoverSpecialized(meth, types);
    }
    void discoverShapes() {
        bool anyType = false;
        if (shapes_.empty()) {
            for (const AstNode& n : ast_) {
                if (fnHasTypeParams(n)) { anyType = true; break; }
                if (n.type == AstNode::Type::StructDef) {
                    for (const AstNode& m : n.children) {
                        if (m.type == AstNode::Type::Function && fnHasTypeParams(m)) {
                            anyType = true;
                            break;
                        }
                    }
                }
                if (anyType) break;
            }
            if (!anyType) {
                for (const AstNode& n : structInst_) {
                    for (const AstNode& m : n.children) {
                        if (m.type == AstNode::Type::Function && fnHasTypeParams(m)) {
                            anyType = true;
                            break;
                        }
                    }
                    if (anyType) break;
                }
            }
            if (!anyType && structInst_.empty()) return;
        }
        nexaDeclStack_.clear();
        nexaDeclStack_.push_back(globalNexaDecl_);
        for (const AstNode& node : ast_) {
            if (node.type == AstNode::Type::Variable) {
                for (const AstNode& c : node.children) discoverNode(c);
            } else if (node.type == AstNode::Type::Function && !node.isExtern &&
                       node.receiverType.empty() && !fnHasShapeParams(node) && !fnHasTypeParams(node)) {
                discoverFunction(node);
            } else if (node.type == AstNode::Type::MainFunction) {
                discoverFunction(node);
            } else if (node.type == AstNode::Type::StructDef) {
                if (!node.typeParams.empty()) continue;
                for (const AstNode& d : node.paramDefaults) discoverNode(d);
                for (const AstNode& m : node.children) {
                    if (m.type == AstNode::Type::Function && !fnHasShapeParams(m) && !fnHasTypeParams(m)) discoverFunction(m);
                }
            }
        }
        for (const AstNode& node : structInst_) {
            for (const AstNode& m : node.children) {
                if (m.type == AstNode::Type::Function) discoverFunction(m);
            }
        }
        nexaDeclStack_.clear();
        specAst_ = nullptr;
        specTypes_.clear();
    }

    void discoverStmts(const std::vector<AstNode>& stmts) {
        nexaDeclStack_.push_back({});
        for (const AstNode& s : stmts) discoverNode(s);
        nexaDeclStack_.pop_back();
    }
    void discoverNode(const AstNode& n) {
        if (n.type == AstNode::Type::Block || n.type == AstNode::Type::SwitchCase || n.type == AstNode::Type::MatchArm) {
            for (const AstNode& d : n.paramDefaults) discoverNode(d);  // a match arm's values and guard
            discoverStmts(n.children);
            return;
        }
        if (n.type == AstNode::Type::Variable) {
            for (const AstNode& c : n.children) discoverNode(c);
            semDeclare(n.value, nexaDeclFromVariableAst(n));
            return;
        }
        if (n.type == AstNode::Type::LetDestructure) {
            for (const AstNode& c : n.children) discoverNode(c);
            if (!n.children.empty()) {
                const std::string rhsT = inferExprNexaType(n.children[0]);
                if (isStructDeclType(rhsT)) {
                    auto fields = structFields_.find(structNameFromDecl(rhsT));
                    if (fields != structFields_.end()) {
                        for (const std::string& f : n.paramNames) {
                            auto it = fields->second.find(f);
                            if (it != fields->second.end()) semDeclare(f, it->second);
                        }
                    }
                }
            }
            return;
        }
        if (n.type == AstNode::Type::ExprLambda) {
            nexaDeclStack_.push_back({});
            for (size_t i = 0; i < n.paramNames.size(); i++) {
                semDeclare(n.paramNames[i], i < n.paramTypes.size() && !n.paramTypes[i].empty() ? n.paramTypes[i] : "int");
            }
            discoverStmts(n.children);
            nexaDeclStack_.pop_back();
            return;
        }
        if (n.type == AstNode::Type::For) {
            if (!n.children.empty()) discoverNode(n.children[0]);
            const bool range = forIsRange(n);
            if (range) discoverNode(n.children[2]);
            if (const AstNode* st = forRangeStep(n)) discoverNode(*st);
            std::string loopT = "int";
            if (range) { const std::string t = forRangeType(n); if (!t.empty()) loopT = t; }
            nexaDeclStack_.push_back({});
            if (!n.value.empty()) semDeclare(n.value, loopT);
            if (n.children.size() > 1) {
                if (n.children[1].type == AstNode::Type::Block) discoverStmts(n.children[1].children);
                else discoverNode(n.children[1]);
            }
            nexaDeclStack_.pop_back();
            return;
        }
        if (n.type == AstNode::Type::ForIn) {
            if (!n.children.empty()) discoverNode(n.children[0]);
            std::string collT = n.children.empty() ? std::string() : inferExprNexaType(n.children[0]);
            std::string keyT = "int";
            std::string valT = "int";
            if (nexaIsSliceType(collT)) keyT = nexaSliceElem(collT);
            else if (nexaIsMapType(collT)) nexaSplitMapType(collT, keyT, valT);
            else if (collT == "string") keyT = "string";
            nexaDeclStack_.push_back({});
            if (!n.value.empty()) semDeclare(n.value, keyT);
            if (!n.initValue.empty()) semDeclare(n.initValue, valT);
            if (n.children.size() > 1) {
                if (n.children[1].type == AstNode::Type::Block) discoverStmts(n.children[1].children);
                else discoverNode(n.children[1]);
            }
            nexaDeclStack_.pop_back();
            return;
        }
        if (n.type == AstNode::Type::TryCatch) {
            if (!n.children.empty()) {
                if (n.children[0].type == AstNode::Type::Block) discoverStmts(n.children[0].children);
                else discoverNode(n.children[0]);
            }
            nexaDeclStack_.push_back({});
            if (!n.value.empty()) semDeclare(n.value, "string");
            if (n.children.size() > 1) {
                if (n.children[1].type == AstNode::Type::Block) discoverStmts(n.children[1].children);
                else discoverNode(n.children[1]);
            }
            nexaDeclStack_.pop_back();
            return;
        }
        for (const AstNode& c : n.children) discoverNode(c);
        for (const AstNode& d : n.paramDefaults) discoverNode(d);
        if (n.type == AstNode::Type::FnCall && n.initValue != "." && n.initValue != "->") noteShapeCall(n);
        if (n.type == AstNode::Type::FnCall && (n.initValue == "." || n.initValue == "->")) noteMethodTypeCall(n);
    }

    // resolveOverload for the call `e`, its refusal said at the call's line: "'f' is in
    // another file" and "No matching overload" name no place of their own.
    size_t resolveOverloadAt(const AstNode& e, const std::vector<std::string>& argT) const {
        try {
            return resolveOverload(e.value, argT, e.srcFile);
        } catch (const std::runtime_error& ex) {
            const std::string what = ex.what();
            if (what.find(" at line ") != std::string::npos) throw;
            semError(e, what);
        }
    }

    size_t resolveOverload(const std::string& name,
                           const std::vector<std::string>& actualArgTypes,
                           const std::string& useFile = "") const {
        const size_t k = actualArgTypes.size();
        std::vector<size_t> compat;
        bool hidden = false;
        bool sawVisible = false;
        std::string shapeFail;
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            const FnOverloadSlot& sl = fnOverloadSlots_[s];
            if (sl.name != name) continue;
            if (!ast_[sl.astIndex].isExtern && !sameFileScope(name, useFile)) {
                hidden = true;
                continue;
            }
            sawVisible = true;
            const bool variadic = ast_[sl.astIndex].isVariadic;
            if (k < sl.minArgs) continue;
            if (!variadic && k > sl.paramTypes.size()) continue;
            if (fnHasTypeParams(ast_[sl.astIndex])) {
                std::map<std::string, std::string> binds;
                std::string why;
                if (!unifyFn(ast_[sl.astIndex], actualArgTypes, binds, why)) {
                    if (shapeFail.empty() && !why.empty()) shapeFail = why;
                    continue;
                }
                compat.push_back(s);
                continue;
            }
            bool ok = true;
            const size_t chk = k < sl.paramTypes.size() ? k : sl.paramTypes.size();
            for (size_t i = 0; i < chk; ++i) {
                if (typesMatchForOverload(sl.paramTypes[i], actualArgTypes[i])) continue;
                std::string why;
                if (shapeArgMatches(sl.paramTypes[i], actualArgTypes[i], why)) continue;
                if (!why.empty() && shapeFail.empty()) shapeFail = why;
                ok = false;
                break;
            }
            if (ok) compat.push_back(s);
        }
        if (compat.empty()) {
            if (!shapeFail.empty()) throw std::runtime_error(shapeFail);
            if (hidden && !sawVisible) {
                if (privateDeclFile_.count(name)) throw std::runtime_error(privateDeclMessage(name));
                throw std::runtime_error("'" + name + "' is in another file; call it by that file's name");
            }
            std::string msg = "No matching overload for '" + name + "'(";
            for (size_t i = 0; i < actualArgTypes.size(); ++i) {
                if (i) msg += ", ";
                msg += actualArgTypes[i];
            }
            msg += ")";
            // No function has this name at all: it may be a misspelling.
            if (!hasNexaFnNamed(name)) msg += nameSuggestion(name, useFile, false);
            if (!modules_.hasCppHeader()) {
                msg += "; include a C header (#include <foo.h>) or declare: extern fn " + name + "(...): type;";
            }
            throw std::runtime_error(msg);
        }
        // Prefer exact arity match (no defaults filled).
        std::vector<size_t> exactArity;
        for (size_t s : compat) {
            if (fnOverloadSlots_[s].paramTypes.size() == k) exactArity.push_back(s);
        }
        const std::vector<size_t>& pool = exactArity.empty() ? compat : exactArity;

        std::vector<size_t> exact;
        for (size_t s : pool) {
            const FnOverloadSlot& sl = fnOverloadSlots_[s];
            bool isExact = true;
            const size_t chk = k < sl.paramTypes.size() ? k : sl.paramTypes.size();
            for (size_t i = 0; i < chk; ++i) {
                if (sl.paramTypes[i] != actualArgTypes[i]) {
                    isExact = false;
                    break;
                }
            }
            if (isExact) exact.push_back(s);
        }
        if (exact.size() == 1) return exact[0];
        if (exact.size() > 1) {
            throw std::runtime_error("Ambiguous overload resolution for '" + name + "'");
        }
        if (pool.size() == 1) return pool[0];
        throw std::runtime_error("Ambiguous overload resolution for '" + name + "'");
    }

    size_t slotForZeroArgFunctionNamed(const std::string& name) const {
        std::vector<size_t> zs;
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            if (fnOverloadSlots_[s].name == name && fnOverloadSlots_[s].paramTypes.empty()) zs.push_back(s);
        }
        if (zs.empty()) {
            throw std::runtime_error("No zero-parameter function '" + name + "' for thread.spawn / init");
        }
        if (zs.size() > 1) {
            throw std::runtime_error("Multiple zero-parameter overloads of '" + name + "' are not allowed for thread.spawn");
        }
        return zs[0];
    }

    // A library function that can throw: its body is a function of the library's own
    // (name__nexa_in), which the library's Nexa calls and catches the errors of, and what
    // is exported under the name is a wrapper that calls it -- an error that comes out
    // there, to a caller that is not Nexa, ends the program with "Uncaught error", as an
    // uncaught C++ exception does.
    bool dllWrapsErrors(const AstNode& fn) const {
        return buildDll_ && ownErrors_ && fn.type == AstNode::Type::Function && fn.receiverType.empty() &&
               !fn.isExtern && !fnHasShapeParams(fn) && !fnHasTypeParams(fn) && mayThrowFns_.count(fn.value) > 0;
    }

    std::string cppFnNameForSlot(size_t slotIdx) const {
        const FnOverloadSlot& sl = fnOverloadSlots_.at(slotIdx);
        if (ast_[sl.astIndex].isExtern) return ast_[sl.astIndex].value;
        if (dllWrapsErrors(ast_[sl.astIndex])) return cppSafeName(ast_[sl.astIndex].value) + "__nexa_in";
        if (preserveNames_) return cppSafeName(ast_[sl.astIndex].value);
        return "__nexa_fn_" + std::to_string(slotIdx);
    }

    // A function where it is called or taken as a value. Under --preserve-names it is
    // ::name, so that a struct member, a local or a C library function of the same
    // name in scope cannot stand in for it.
    // A global where it is used: ::name under --preserve-names, as a function is, so a
    // struct method reads the global and not a field that happens to share its name.
    std::string globalUseName(const std::string& vname) const {
        return preserveNames_ ? "::" + vname : vname;
    }

    std::string cppFnUseName(size_t slotIdx) const {
        return (preserveNames_ ? "::" : "") + cppFnNameForSlot(slotIdx);
    }

    static bool isCppKeyword(const std::string& n) {
        static const std::set<std::string> kw = {
            "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool",
            "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class",
            "compl", "concept", "const", "consteval", "constexpr", "constinit", "const_cast",
            "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete",
            "do", "double", "dynamic_cast", "else", "enum", "explicit", "export", "extern",
            "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable",
            "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or",
            "or_eq", "private", "protected", "public", "register", "reinterpret_cast",
            "requires", "return", "short", "signed", "sizeof", "static", "static_assert",
            "static_cast", "struct", "switch", "template", "this", "thread_local", "throw",
            "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
            "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
            "NULL", "std", "errno", "stdin", "stdout", "stderr", "assert", "offsetof",
        };
        return kw.count(n) > 0;
    }

    // A name a Nexa program may use that C++ reserves (`fn double`, `let long`) gets
    // a trailing underscore under --preserve-names; other names are kept as written.
    static std::string cppSafeName(const std::string& n) {
        // An included file's name is prefix.name. The dot is the Nexa spelling;
        // C++ gets a double underscore so it cannot collide with prefix_name.
        if (n.find('.') != std::string::npos) {
            std::string s;
            s.reserve(n.size() + 4);
            for (char c : n) {
                if (c == '.') s += "__";
                else s += c;
            }
            return s;
        }
        return isCppKeyword(n) || isCLibraryName(n) ? n + "_" : n;
    }

    // Names the C library already gives a meaning at file scope (or that the generated
    // code calls). Under --preserve-names a Nexa function or global with one of them
    // clashed with it -- or quietly called it: fn atoi was libc's atoi.
    static bool isCLibraryName(const std::string& n) {
        static const std::set<std::string> names = {
            // stdio
            "printf", "fprintf", "sprintf", "snprintf", "vprintf", "vfprintf", "vsnprintf", "puts",
            "fputs", "fputc", "putc", "putchar", "fwrite", "fread", "fflush", "fopen", "fclose",
            "fgets", "fgetc", "getc", "getchar", "gets", "scanf", "sscanf", "fscanf", "fseek",
            "ftell", "rewind", "remove", "rename", "tmpfile", "tmpnam", "perror", "setvbuf", "feof",
            "ferror", "clearerr", "ungetc", "fileno", "popen", "pclose",
            // stdlib
            "abs", "labs", "llabs", "div", "ldiv", "atoi", "atol", "atoll", "atof", "strtol",
            "strtoul", "strtoll", "strtoull", "strtod", "strtof", "malloc", "calloc", "realloc",
            "free", "exit", "abort", "atexit", "getenv", "setenv", "unsetenv", "putenv", "system",
            "rand", "srand", "qsort", "bsearch", "environ",
            // string
            "strlen", "strcpy", "strncpy", "strcat", "strncat", "strcmp", "strncmp", "strchr",
            "strrchr", "strstr", "strtok", "memcpy", "memmove", "memset", "memcmp", "memchr",
            "strdup", "strerror", "index", "rindex",
            // math
            "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sinh", "cosh", "tanh", "exp",
            "exp2", "log", "log2", "log10", "pow", "sqrt", "cbrt", "ceil", "floor", "round",
            "trunc", "fmod", "fabs", "hypot", "fmin", "fmax", "lround", "j0", "j1", "jn", "y0",
            "y1", "yn", "erf", "erfc", "gamma", "lgamma", "tgamma", "nan",
            // time, ctype, signal, unistd
            "time", "clock", "difftime", "mktime", "localtime", "gmtime", "strftime", "asctime",
            "ctime", "timezone", "daylight", "tzname", "isalpha", "isdigit", "isalnum", "isspace",
            "isupper", "islower", "toupper", "tolower", "ispunct", "isxdigit", "isprint", "signal",
            "raise", "read", "write", "close", "open", "sleep", "usleep", "fork", "pipe", "dup",
            "access", "getpid", "select", "socket", "bind", "listen", "accept", "connect", "send",
            "recv",
        };
        return names.count(n) > 0;
    }

    // The C++ name of a new variable under --preserve-names: the name written, unless
    // C++ reserves it or it already means something where it is declared -- a
    // parameter, an outer local, a global, a function. Then it gets a number: x_2.
    // C++ rejects a parameter's shadow in the function body as a redefinition, reads
    // `let x = x + 1;` as the new x, and lets a local hide a function it then calls.
    std::string preservedVarName(const std::string& n, const std::map<std::string, std::string>& visible) const {
        const std::string base = cppSafeName(n);
        auto taken = [&](const std::string& c) {
            for (const auto& kv : visible) {
                if (kv.second == c) return true;
            }
            for (const auto& slot : fnOverloadSlots_) {
                if (cppSafeName(slot.name) == c) return true;
            }
            return structCppNames_.count(c) > 0 || enumCppNames_.count(c) > 0;
        };
        std::string c = base;
        for (int k = 2; taken(c); ++k) c = base + "_" + std::to_string(k);
        return c;
    }

    // Whether these statements add to, take from or replace the collection `root`:
    // xs.push/pop/insert/remove/clear, m.remove/clear, or `xs = ...`. A for-in over it
    // then walks a copy -- the elements as they were when the loop began -- since the
    // one it was walking can move or free the element it is on.
    static bool bodyReshapes(const std::vector<AstNode>& nodes, const std::string& root) {
        static const std::set<std::string> reshaping = {"push", "pop", "insert", "remove", "clear"};
        for (const AstNode& n : nodes) {
            if ((n.type == AstNode::Type::StrMethod || n.type == AstNode::Type::FnCall) &&
                (n.type == AstNode::Type::StrMethod || n.initValue == "." || n.initValue == "->") &&
                !n.children.empty() && reshaping.count(n.value) && exprRootVarName(n.children[0]) == root) {
                return true;
            }
            if (n.type == AstNode::Type::Assignment && n.value == root) return true;
            if (bodyReshapes(n.children, root)) return true;
        }
        return false;
    }

    // A print of several values in a program that can throw, where a value after the
    // first comes from a call: printed piece by piece, a throw there left the pieces
    // before it on the line. (Pointers keep the piecewise print; they have no text.)
    // A value after the first with a `?` in it is the same case in every program:
    // its error leaves the function (or ends main) from the middle of the line.
    // A print in a program with NexaC's own errors whose values after the first call
    // something, with no `?` (that keeps the line-first form): its values are computed
    // before any is printed, into temporaries, and then printed the ordinary way. As in
    // the line-first form a program that throws had with C++'s exceptions, nothing of
    // the line appears when one of them raises, and a call's own output comes before the
    // line; unlike it, no string is built. A literal or a name is printed where it stands.
    // io.println(f"a {n} b {s}") and io.println("a " + n + " b " + s): the pieces, each
    // as + spells it, go to __nexa_str_put, which copies them into a buffer on the stack
    // and writes the line with one fwrite. Building the line as a string made a temporary
    // for every +, inlined: ~800 bytes a print on Windows and ~1.6KB on Linux. As before,
    // every piece has its value before any of the line is written (a braced list is
    // evaluated in order, all of it, before the call), and the line is one write.
    // The pieces are the program's own nodes, not copies: what a node resolved to (the
    // Option a None is, enumLitApplied_) is kept by its address.
    bool printConcatPieces(const AstNode& p, const std::map<std::string, bool>& varIsString,
                           std::vector<const AstNode*>& pieces) const {
        pieces.clear();
        if (p.children.size() != 1) return false;
        const AstNode& a = p.children[0];
        if (a.type != AstNode::Type::ExprAdd || !exprIsString(a, varIsString) || foreignText(a)) return false;
        if (inferExprNexaType(a) != "string" || tryFoldStringLiteralChain(a, varIsString).has_value()) return false;
        collectConcatParts(a, varIsString, pieces);
        return pieces.size() >= 2;
    }

    bool printHoists(const AstNode& p) const {
        if (!ownErrors_ || p.children.size() < 2) return false;
        bool raises = false, tried = false;
        for (size_t i = 0; i < p.children.size(); i++) {
            const std::string t = inferExprNexaType(p.children[i]);
            if (isPointerType(t) || t == "null") return false;
            // A call that could raise or print holds back the arguments before it. A
            // string method does neither (s.upper(), s.replace(...)), so it does not.
            std::function<void(const AstNode&)> v = [&](const AstNode& n) {
                if (n.type == AstNode::Type::ExprTry) tried = true;
                if (i > 0 && (callMayRaise(n) || n.type == AstNode::Type::FnCall ||
                              n.type == AstNode::Type::ExprCall)) {
                    raises = true;
                }
                for (const AstNode& c : n.children) v(c);
            };
            v(p.children[i]);
        }
        return raises && !tried;
    }

    static bool printValueStays(const AstNode& a) {
        switch (a.type) {
            case AstNode::Type::ExprStringLiteral:
            case AstNode::Type::ExprIntLiteral:
            case AstNode::Type::ExprFloatLiteral:
            case AstNode::Type::ExprCharLiteral:
            case AstNode::Type::ExprBoolLiteral:
            case AstNode::Type::ExprVarRef:
            case AstNode::Type::ExprArrayLiteral:  // a braced list has no type of its own for auto
                return true;
            default:
                return false;
        }
    }

    bool printLineFirst(const AstNode& p) const {
        if (p.children.size() < 2) return false;
        bool call = false, tried = false;
        for (size_t i = 0; i < p.children.size(); i++) {
            const std::string t = inferExprNexaType(p.children[i]);
            if (isPointerType(t) || t == "null") return false;
            if (i == 0) continue;
            std::function<void(const AstNode&)> v = [&](const AstNode& n) {
                // With NexaC's own errors it is known which calls can throw; with C++'s,
                // any call might.
                if (ownErrors_) {
                    if (callMayRaise(n)) call = true;
                } else if (n.type == AstNode::Type::FnCall || n.type == AstNode::Type::ExprCall ||
                           n.type == AstNode::Type::StrMethod) {
                    call = true;
                }
                if (n.type == AstNode::Type::ExprTry) tried = true;
                for (const AstNode& c : n.children) v(c);
            };
            v(p.children[i]);
        }
        return tried || ((cppUsage_.exceptions || ownErrors_) && call);
    }

    // Whether any of these expressions reads the variable `name`.
    static bool exprUsesName(const std::vector<AstNode>& nodes, const std::string& name) {
        for (const AstNode& n : nodes) {
            if ((n.type == AstNode::Type::ExprVarRef || n.type == AstNode::Type::ExprArrayIndex) && n.value == name) return true;
            if (exprUsesName(n.children, name)) return true;
        }
        return false;
    }

    // The C++ name a variable was declared under (the name itself for one NexaC did
    // not declare, such as a C/C++ header's).
    static std::string cppVarName(const std::map<std::string, std::string>& varMap, const std::string& n) {
        auto it = varMap.find(n);
        return it != varMap.end() ? it->second : n;
    }

    std::string emitThreadJobFn(const AstNode& e,
            const std::map<std::string, std::string>& varMap,
            const std::map<std::string, bool>& varIsString,
            const std::map<std::string, bool>& varIsFloat,
            const std::map<std::string, bool>& varIsChar,
            const std::map<std::string, bool>& varIsBool) {
        if (e.children.empty()) {
            size_t z = slotForZeroArgFunctionNamed(e.value);
            if (!(ownErrors_ && mayThrowFns_.count(e.value))) return "&" + cppFnUseName(z);
            return "[]() /*__nexa_fnbody*/{ (void)" + cppFnUseName(z) + "(); /*__nexa_chk*/if (__builtin_expect(__nexa_err, 0)) "
                   "{ __nexa_uncaught(); std::_Exit(1); } }";
        }
        // The job is a function of its own for NexaC's errors: one nothing in it catches
        // ends the program, and none goes to a catch of the function that started it.
        struct JobErrScope {
            Transpiler& t;
            std::vector<std::string> catches;
            EmitFnRet ret;
            std::string tryRet, tryName, mainRet;
            bool inMain, onThread;
            explicit JobErrScope(Transpiler& tr)
                : t(tr), ret(tr.emitFnRet_), tryRet(tr.tryFnRet_), tryName(tr.tryFnName_), mainRet(tr.mainRetType_),
                  inMain(tr.tryInMain_), onThread(tr.errOnThread_) {
                catches.swap(t.errCatchLabels_);
                t.emitFnRet_ = EmitFnRet::VoidFn;
                t.tryFnRet_ = "void"; t.tryFnName_ = "a thread's job"; t.tryInMain_ = false;
                t.mainRetType_.clear();
                t.errOnThread_ = true;
            }
            ~JobErrScope() {
                catches.swap(t.errCatchLabels_);
                t.emitFnRet_ = ret;
                t.tryFnRet_ = tryRet; t.tryFnName_ = tryName; t.mainRetType_ = mainRet;
                t.tryInMain_ = inMain; t.errOnThread_ = onThread;
            }
        };
        std::optional<JobErrScope> jobErr;
        if (ownErrors_) jobErr.emplace(*this);
        const char* jobBody = ownErrors_ ? " /*__nexa_fnbody*/{" : " {";
        std::ostringstream body;
        int spawnVarIdx = 0;
        std::map<std::string, std::string> spawnVarMap = varMap;
        std::map<std::string, bool> spawnStr = varIsString;
        std::map<std::string, bool> spawnConst;
        std::map<std::string, bool> spawnFloat = varIsFloat;
        std::map<std::string, bool> spawnChar = varIsChar;
        std::map<std::string, bool> spawnBool = varIsBool;
        std::map<std::string, bool> spawnEnum;
        // thread.spawn(f(a, b)) / thread.run(w, f(a, b)): the arguments are worked out
        // here, when the job is started, and the job gets those values. Left inside the
        // job they were read whenever it ran: a global or a field changed since, a call
        // made late, `self` of a struct that no longer existed.
        if (e.children.size() == 1 && e.children[0].type == AstNode::Type::FnCall &&
            e.children[0].initValue.empty() && !e.children[0].children.empty()) {
            AstNode frozen = e.children[0];
            std::string captures;
            nexaDeclStack_.push_back({});
            for (size_t i = 0; i < frozen.children.size(); i++) {
                const AstNode& arg = e.children[0].children[i];
                const std::string t = inferExprNexaType(arg);
                std::string cpp = emitExpr(arg, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                if (t == "string") cpp = "std::string(" + cpp + ")";
                const std::string name = "__nexa_job_" + std::to_string(threadJobArgSeq_++);
                captures += ", " + name + " = " + cpp;
                frozen.children[i] = AstNode{AstNode::Type::ExprVarRef, name, {}};
                nexaDeclStack_.back()[name] = t;
                spawnVarMap[name] = name;
                spawnStr[name] = t == "string";
                spawnFloat[name] = nexaIsFloatType(t);
                spawnChar[name] = t == "char";
                spawnBool[name] = t == "bool";
            }
            std::vector<AstNode> stmts{frozen};
            emitBlockStatements(body, stmts, spawnVarMap, spawnVarIdx, spawnStr, spawnConst,
                spawnFloat, spawnChar, spawnBool, spawnEnum, "", false);
            nexaDeclStack_.pop_back();
            return "[=" + captures + "]() mutable" + jobBody + (lineDirectives_ ? "\n" : " ") + body.str() + "}";
        }
        emitBlockStatements(body, e.children, spawnVarMap, spawnVarIdx, spawnStr, spawnConst,
            spawnFloat, spawnChar, spawnBool, spawnEnum, "", false);
        // Arguments are copied into the job, but &x in one is the caller's x, not the
        // copy's: a variable whose address the job takes is captured by reference.
        // (A global is not captured at all; only locals and parameters are listed.)
        std::set<std::string> byRef;
        std::function<void(const AstNode&)> addrs = [&](const AstNode& n) {
            if (n.type == AstNode::Type::ExprAddrOf && !n.children.empty()) {
                auto it = varMap.find(exprRootVarName(n.children[0]));
                if (it != varMap.end() && !globalCppNames_.count(it->second)) {
                    byRef.insert(it->second);
                }
            }
        };
        for (const AstNode& c : e.children) walkAstNode(c, addrs);
        std::string capture = "[=";
        for (const std::string& v : byRef) capture += ", &" + v;
        capture += "]";
        // This lambda is spliced into the middle of an expression, so the body's first statement
        // would otherwise start on the same line as the `{`. A `#line` marker there could not be
        // rewritten (directives must start a line), so debug builds break the line first.
        return capture + "()" + jobBody + (lineDirectives_ ? "\n" : " ") + body.str() + "}";
    }

    std::string cppFnNameForAstIndex(size_t astIndex) const {
        for (size_t s = 0; s < fnOverloadSlots_.size(); ++s) {
            if (fnOverloadSlots_[s].astIndex == astIndex) return cppFnNameForSlot(s);
        }
        throw std::runtime_error("Internal: no overload slot for function at AST index");
    }

    std::string lookupNexaDecl(const std::string& name) const {
        for (auto it = nexaDeclStack_.rbegin(); it != nexaDeclStack_.rend(); ++it) {
            auto j = it->find(name);
            if (j != it->end()) return j->second;
        }
        return "";
    }

    // What a Nexa integer type can hold, as the two numbers a slice literal has to fit inside:
    // the largest value, and the magnitude of the most negative one (0 for an unsigned type).
    // Nexa's integer types *are* the C++ types, so the widths follow the target's data model --
    // `long` is 32-bit on LLP64 Windows and on wasm32, 64-bit on the LP64 Unixes, and `size_t`
    // is 64-bit everywhere but wasm32. `valid` is false for anything that is not one of them.
    struct NexaIntRange {
        bool valid = false;
        unsigned long long maxValue = 0;
        unsigned long long maxNegMagnitude = 0;
    };

    NexaIntRange nexaIntTypeRange(const std::string& t) const {
        // Nexa's long, unsigned long and size_t are 64-bit everywhere (long long,
        // unsigned long long, and size_t as unsigned long long on a 32-bit target).
        const bool sizeT64 = true;
        const unsigned long long i32Max = 2147483647ULL;
        const unsigned long long u32Max = 4294967295ULL;
        const unsigned long long i64Max = 9223372036854775807ULL;
        const unsigned long long u64Max = 18446744073709551615ULL;
        NexaIntRange r;
        r.valid = true;
        if (t == "short")               { r.maxValue = 32767ULL;   r.maxNegMagnitude = 32768ULL; }
        else if (t == "unsigned short") { r.maxValue = 65535ULL; }
        else if (t == "int")            { r.maxValue = i32Max;     r.maxNegMagnitude = i32Max + 1; }
        else if (t == "unsigned int")   { r.maxValue = u32Max; }
        else if (t == "long")           { r.maxValue = i64Max;     r.maxNegMagnitude = i64Max + 1; }
        else if (t == "unsigned long")  { r.maxValue = u64Max; }
        else if (t == "size_t")         { r.maxValue = sizeT64 ? u64Max : u32Max; }
        else r.valid = false;
        return r;
    }

    // What one slice literal's elements need from their common type. `maxAt`/`negAt` name the
    // element that set each bound, so a refusal can point at real .nxa source rather than at
    // the generated C++. `usable` is false when the list is not all integers, in which case
    // nothing here is meaningful and the caller keeps its old answer.
    struct SliceLiteralNeed {
        bool usable = false;
        unsigned long long maxValue = 0;
        unsigned long long maxNegMagnitude = 0;
        const AstNode* maxAt = nullptr;
        const AstNode* negAt = nullptr;
    };

    // Noun phrase for one slice element, for use inside a diagnostic.
    std::string sliceElemDesc(const AstNode* e) const {
        if (!e) return "an element";
        if (e->type == AstNode::Type::ExprIntLiteral) return "the element " + e->value;
        std::string t = inferExprNexaType(*e);
        if (t.size() >= 9 && t.compare(0, 9, "arrayelt:") == 0) t = t.substr(9);
        return "the '" + t + "' element";
    }

    // The element type a slice literal needs so that every element keeps its value.
    //
    // Only the first element used to decide this, so `[2147483648, 1]` became a
    // std::vector<int> holding a number no int can represent. List-initialization refuses to
    // narrow, so the user got a clang error about machine-written C++ for a literal
    // SYNTAX/Core.txt calls legal. The type now has to hold *every* element: an integer
    // literal contributes its own value, and any other element contributes the full range of
    // its type (an `int` variable can hold a negative, so it forces a signed common type).
    //
    // The first element's type is still the answer whenever it already fits, so every slice
    // literal that compiled before is emitted exactly as it was. Otherwise the type climbs the
    // int -> long -> unsigned long -> size_t ladder to the first rung that holds the whole
    // list. It stays signed as long as it can because that is what the rest of NexaC does with
    // a wide literal -- emitIntLiteral only reaches for an unsigned type past i64 max -- so
    // `[2147483648][0] - 1` means what the bare literal would mean. A target whose `long` is
    // 32-bit lands on a different rung: Nexa's integer types are the C++ ones, and those are
    // not the same width everywhere. The value is held either way.
    //
    // When no rung holds it -- a list mixing a negative with a value above i64 max, or, on a
    // target whose `long` is 32-bit, anything that needs 64 bits and a sign -- `failing` is set
    // to the element to blame and `why` to the reason. checkSemantics turns that into a
    // [Nexa] Error naming the .nxa line, so codegen never emits the impossible vector.
    // A map literal's type: the one it was written for (a let's type, a parameter,
    // a return), else its keys' and values' own. Values that are all numbers, one
    // of them a float, make a float map, as [1, 2.5] makes a float list. "" when
    // there is nothing to go on: {} alone.
    std::string mapLiteralNexaType(const AstNode& e) const {
        const std::string want = emptySliceTypeOf(e);
        if (nexaIsMapType(want)) return want;
        if (e.children.size() < 2) return std::string();
        auto plain = [&](const AstNode& c) {
            std::string t = inferExprNexaType(c);
            if (t.size() >= 9 && t.compare(0, 9, "arrayelt:") == 0) t = t.substr(9);
            return t;
        };
        std::string k = plain(e.children[0]), v = plain(e.children[1]);
        if (nexaIsNumericIntType(v)) {
            for (size_t i = 3; i < e.children.size(); i += 2) {
                const std::string t = plain(e.children[i]);
                if (nexaIsFloatType(t)) { v = t; break; }
                if (!nexaIsNumericIntType(t)) break;
            }
        }
        return "map[" + k + "]" + v;
    }

    std::string arrayLiteralElemNexaType(const AstNode& arr, const AstNode** failing = nullptr,
                                         std::string* why = nullptr) const {
        if (failing) *failing = nullptr;
        if (arr.children.empty()) return "int";
        std::string elemT = inferExprNexaType(arr.children[0]);
        if (elemT.size() >= 9 && elemT.compare(0, 9, "arrayelt:") == 0) elemT = elemT.substr(9);
        // Numbers written for a list of floats -- let xs: []float32 = [1.5, 2] -- take the
        // list's element type, as each would if assigned one at a time.
        if (nexaIsFloatType(elemT) || nexaIsNumericIntType(elemT)) {
            const std::string want = emptySliceTypeOf(arr);
            if (nexaIsSliceType(want) && nexaIsFloatType(nexaSliceElem(want))) {
                bool numbers = true;
                for (const AstNode& c : arr.children) {
                    const std::string t = inferExprNexaType(c);
                    if (!nexaIsFloatType(t) && !nexaIsNumericIntType(t)) { numbers = false; break; }
                }
                if (numbers) return nexaSliceElem(want);
            }
        }
        // Results: err("x") converts to any Result[T] and so types as Result[void]. The
        // literal is what it was written for, else what its first ok(...) holds.
        if (nexaIsResultType(elemT)) {
            const std::string want = emptySliceTypeOf(arr);
            if (nexaIsSliceType(want) && nexaIsResultType(nexaSliceElem(want))) return nexaSliceElem(want);
            for (const AstNode& c : arr.children) {
                const std::string t = inferExprNexaType(c);
                if (nexaIsResultType(t) && t != "Result[void]") return t;
            }
            return elemT;
        }
        // Strings, floats, chars, bools, structs, nested slices: not this function's business.
        if (!nexaIsNumericIntType(elemT)) return elemT;

        SliceLiteralNeed need;
        need.usable = true;
        for (const AstNode& c : arr.children) {
            unsigned long long maxV = 0;
            unsigned long long negV = 0;
            if (c.type == AstNode::Type::ExprIntLiteral) {
                const IntLiteralText lit = parseIntLiteralText(c.value);
                if (!lit.valid) { need.usable = false; break; }
                if (lit.negative) negV = lit.magnitude;
                else maxV = lit.magnitude;
            } else {
                std::string t = inferExprNexaType(c);
                if (t.size() >= 9 && t.compare(0, 9, "arrayelt:") == 0) t = t.substr(9);
                const NexaIntRange r = nexaIntTypeRange(t);
                if (!nexaIsNumericIntType(t) || !r.valid) { need.usable = false; break; }
                maxV = r.maxValue;
                negV = r.maxNegMagnitude;
            }
            if (!need.maxAt || maxV > need.maxValue) { need.maxValue = maxV; need.maxAt = &c; }
            if (negV > need.maxNegMagnitude) { need.maxNegMagnitude = negV; need.negAt = &c; }
        }
        if (!need.usable) return elemT;

        auto holds = [&](const std::string& t) {
            const NexaIntRange r = nexaIntTypeRange(t);
            return r.valid && need.maxValue <= r.maxValue && need.maxNegMagnitude <= r.maxNegMagnitude;
        };
        if (holds(elemT)) return elemT;
        static const char* const ladder[] = {"int", "long", "unsigned long", "size_t"};
        for (const char* t : ladder) {
            if (holds(t)) return t;
        }

        if (failing) {
            const NexaIntRange longR = nexaIntTypeRange("long");
            if (need.maxNegMagnitude > longR.maxNegMagnitude) {
                *failing = need.negAt;
                if (why) *why = "Slice literal: " + sliceElemDesc(need.negAt) +
                                " does not fit any integer type";
            } else if (need.negAt) {
                *failing = need.maxAt;
                if (why) *why = "Slice literal: no integer type holds both " +
                                sliceElemDesc(need.negAt) + " and " + sliceElemDesc(need.maxAt);
            } else {
                *failing = need.maxAt;
                if (why) *why = "Slice literal: " + sliceElemDesc(need.maxAt) +
                                " does not fit any integer type";
            }
        }
        // Unreachable in a build that ran checkSemantics; the widest rung keeps codegen honest
        // for any caller that did not.
        return nexaIntTypeRange("size_t").maxValue >= nexaIntTypeRange("unsigned long").maxValue
            ? "size_t" : "unsigned long";
    }

    std::string nexaDeclFromVariableAst(const AstNode& v) const {
        if (v.initUninitialized) {
            if (!v.declType.empty()) return v.declType;
            return "int";
        }
        if (!v.declType.empty()) return v.declType;
        if (v.initFromReadln || v.initFromFileRead) return "string";
        if (v.initFromDllLoad) return "int";
        if (v.initFromArray) {
            if (!v.children.empty() && v.children[0].type == AstNode::Type::StrMethod &&
                (v.children[0].value == "split" || v.children[0].value == "tokens")) {
                return "[]string";
            }
            if (!v.children.empty() && v.children[0].type == AstNode::Type::FileCall &&
                fileCallGivesStrings(v.children[0].value)) {
                return "[]string";
            }
            if (!v.children.empty() && v.children[0].type == AstNode::Type::OsInfo && v.children[0].value == "environ") {
                return "[]string";
            }
            if (!v.children.empty() && v.children[0].type == AstNode::Type::ExprArrayLiteral) {
                const AstNode& arr = v.children[0];
                if (arr.children.empty()) return "[]int";
                // a literal of slices is a slice of them: [["a"], ["b"]] is [][]string
                return "[]" + arrayLiteralElemNexaType(arr);
            }
            return "[]int";
        }
        if (!v.children.empty()) return inferExprNexaType(v.children[0]);
        if (v.initIsBool) return "bool";
        if (v.initIsFloat) return "float";
        if (v.initIsChar) return "char";
        if (!v.initValue.empty()) return "string";
        return "int";
    }

    std::string inferExprNexaType(const AstNode& e) const {
        switch (e.type) {
            case AstNode::Type::ExprIntLiteral: {
                // A literal an int cannot hold is a long, as C++ types it: `let n =
                // 5000000000` was an int and printed 705032704. Hex and octal up to 32 bits
                // stay int (the bit pattern of an unsigned int, see nexaIntTypeRange).
                const IntLiteralText lit = parseIntLiteralText(e.value);
                if (lit.valid) {
                    const unsigned long long cap = lit.base == 10 ? (lit.negative ? 2147483648ULL : 2147483647ULL)
                                                                  : 0xFFFFFFFFULL;
                    if (lit.magnitude > cap) return "long";
                }
                return "int";
            }
            case AstNode::Type::ExprFloatLiteral: return "float";
            case AstNode::Type::ExprCharLiteral: return "char";
            case AstNode::Type::ExprBoolLiteral: return "bool";
            case AstNode::Type::ExprStringLiteral: return "string";
            case AstNode::Type::ExprVarRef: {
                std::string t = lookupNexaDecl(e.value);
                if (!t.empty()) return t;
                std::string fnT = uniqueNamedFnType(e.value, e.srcFile);
                if (!fnT.empty()) return fnT;
                auto enIt = enumCppNames_.find(e.value);
                if (enIt != enumCppNames_.end()) return "enum:" + e.value;
                return "int";
            }
            case AstNode::Type::ExprStructLit: {
                if (!structLitApplied_.empty()) {
                    auto it = structLitApplied_.find(&e);
                    if (it != structLitApplied_.end()) return "struct:" + it->second;
                }
                return std::string("struct:") + e.value;
            }
            case AstNode::Type::ExprEnumLit:
                return std::string("enum:") + enumLitUseName(e);
            case AstNode::Type::ExprLambda:
                return fnTypeFromLambdaAst(e);
            case AstNode::Type::ExprCall: {
                if (e.children.empty()) return "int";
                std::string ct = inferExprNexaType(e.children[0]);
                if (nexaIsFnType(ct)) {
                    std::vector<std::string> params;
                    std::string ret;
                    if (nexaSplitFnType(ct, params, ret)) return ret;
                }
                return "int";
            }
            case AstNode::Type::ExprMember:
                if (!e.children.empty()) {
                    std::string ft = fieldTypeOfMemberExpr(e);
                    if (!ft.empty()) return ft;
                    // Colour.Red names a type and one of its variants, not a
                    // variable and a field, so there is no field type to find.
                    // It is still an enum, the same as a variable holding it:
                    // reporting int here said gfx.clear(Colour.Red, 0, 0) was
                    // fine and left clang to mention __nexa_E0.
                    if (e.children[0].type == AstNode::Type::ExprVarRef &&
                        lookupNexaDecl(e.children[0].value).empty()) {
                        const std::string applied = enumMemberUseName(e);
                        if (!applied.empty()) return "enum:" + applied;
                        if (enumCppNames_.count(e.children[0].value)) {
                            return "enum:" + e.children[0].value;
                        }
                    }
                }
                return "int";
            case AstNode::Type::FnCall: {
                if (e.initValue == "." || e.initValue == "->") {
                    if (!e.children.empty()) {
                        std::string recvT = inferExprNexaType(e.children[0]);
                        if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
                        if (nexaIsResultType(recvT)) {
                            if (e.value == "ok") return "bool";
                            if (e.value == "error") return "string";
                            if (e.value == "value") return nexaResultInner(recvT);
                        }
                        {
                            const std::string oen = optionEnumOf(recvT);
                            if (!oen.empty()) {
                                if (e.value == "is_some" || e.value == "is_none") return "bool";
                                if (e.value == "value") return optionInner(oen);
                                if (e.value == "or") {
                                    // Some(1).or(2.5) is a float, as an int arm and a float arm are.
                                    const std::string fb = e.children.size() > 1 ? inferExprNexaType(e.children[1]) : std::string();
                                    const std::string j = fb.empty() ? std::string() : matchJoinTypes(optionInner(oen), fb);
                                    return j.empty() ? optionInner(oen) : j;
                                }
                            }
                        }
                        if (recvT == "json") {
                            if (e.value == "ok" || e.value == "is_null" || e.value == "is_bool" ||
                                e.value == "is_number" || e.value == "is_string" || e.value == "is_array" ||
                                e.value == "is_object" || e.value == "is_error" || e.value == "has" ||
                                e.value == "as_bool") {
                                return "bool";
                            }
                            if (e.value == "as_int" || e.value == "len") return "int";
                            if (e.value == "as_float") return "float";
                            if (e.value == "as_string" || e.value == "kind") return "string";
                            if (e.value == "keys") return "[]string";
                            if (e.value == "get") return "json";
                            if (e.value == "set" || e.value == "push" || e.value == "remove") return "void";
                        }
                        if (nexaIsSliceType(recvT)) {
                            if (e.value == "pop" || e.value == "min" || e.value == "max" ||
                                e.value == "sum") {
                                return nexaSliceElem(recvT);
                            }
                            if ((e.value == "first" || e.value == "last" || e.value == "find") &&
                                genericEnums_.count("Option")) {
                                return "enum:Option[" + nexaSliceElem(recvT) + "]";
                            }
                            if (e.value == "any" || e.value == "all") return "bool";
                            if (e.value == "filter") return recvT;
                            if (e.value == "map" && e.children.size() == 2) {
                                std::vector<std::string> pts;
                                std::string ret;
                                if (nexaSplitFnType(inferExprNexaType(e.children[1]), pts, ret) && ret != "void") {
                                    return "[]" + ret;
                                }
                            }
                            if (e.value == "has") return "bool";
                            if (e.value == "join") return "string";
                            if (e.value == "push" || e.value == "clear" || e.value == "insert" ||
                                e.value == "sort" || e.value == "sort_desc" || e.value == "sort_by" || e.value == "reverse" ||
                                e.value == "remove") {
                                return "void";
                            }
                        }
                        if (nexaIsMapType(recvT)) {
                            if (e.value == "has") return "bool";
                            if (e.value == "get" && genericEnums_.count("Option")) {
                                std::string k, v;
                                if (nexaSplitMapType(recvT, k, v)) return "enum:Option[" + v + "]";
                            }
                            if (e.value == "remove" || e.value == "clear") return "void";
                            if (e.value == "keys") {
                                std::string k, v;
                                if (nexaSplitMapType(recvT, k, v)) return "[]" + k;
                            }
                            if (e.value == "values") {
                                std::string k, v;
                                if (nexaSplitMapType(recvT, k, v)) return "[]" + v;
                            }
                        }
                        if (isTypeVar(recvT)) {
                            auto bit = semTypeParamBound_.find(typeVarName(recvT));
                            if (bit != semTypeParamBound_.end()) recvT = "shape:" + bit->second;
                        }
                        if (isShapeType(recvT)) {
                            const ShapeSig* sig = findShapeSig(shapeNameFromDecl(recvT), e.value);
                            if (sig) return sig->ret;
                        }
                        if (isStructDeclType(recvT)) {
                            std::string sn = structNameFromDecl(recvT);
                            auto sit = structMethods_.find(sn);
                            if (sit != structMethods_.end()) {
                                auto mit = sit->second.find(e.value);
                                if (mit != sit->second.end() && mit->second) {
                                    const AstNode& meth = *mit->second;
                                    if (fnHasTypeParams(meth)) {
                                        std::vector<std::string> argT;
                                        for (size_t i = 1; i < e.children.size(); i++) {
                                            argT.push_back(inferExprNexaType(e.children[i]));
                                        }
                                        std::map<std::string, std::string> subst;
                                        std::string why;
                                        if (unifyFn(meth, argT, subst, why)) {
                                            std::string ret = meth.fnReturnType;
                                            if (ret.empty()) ret = inferReturnNexaType(meth);
                                            substTypeStr(ret, subst);
                                            if (!ret.empty() && ret.find("typevar:") == std::string::npos) {
                                                return ret;
                                            }
                                        }
                                    }
                                    return inferReturnNexaType(meth);
                                }
                            }
                            // c.run(x) with run a field holding a closure: what the closure returns
                            auto fit = structFields_.find(sn);
                            if (fit != structFields_.end()) {
                                auto ft = fit->second.find(e.value);
                                std::vector<std::string> params;
                                std::string ret;
                                if (ft != fit->second.end() && nexaIsFnType(ft->second) &&
                                    nexaSplitFnType(ft->second, params, ret)) {
                                    return ret;
                                }
                            }
                        }
                    }
                    return libcHeaderReturnHint(e.value);
                }
                if (isHeaderImportedCall(e.value)) {
                    return libcHeaderReturnHint(e.value);
                }
                std::string varT = lookupNexaDecl(e.value);
                if (nexaIsFnType(varT)) {
                    std::vector<std::string> params;
                    std::string ret;
                    if (nexaSplitFnType(varT, params, ret)) return ret;
                }
                std::vector<std::string> argT;
                argT.reserve(e.children.size());
                for (const AstNode& a : e.children) argT.push_back(inferExprNexaType(a));
                size_t slot = resolveOverloadAt(e, argT);
                const AstNode& called = ast_[fnOverloadSlots_[slot].astIndex];
                std::string ret = inferReturnNexaType(called);
                if (fnHasTypeParams(called)) {
                    std::map<std::string, std::string> binds;
                    std::string why;
                    if (!unifyFn(called, argT, binds, why)) throw std::runtime_error(why);
                    substTypeStr(ret, binds);
                }
                return ret;
            }
            // Integer operands keep their width through an operation: `long + 1` is a long,
            // not an int. Collapsing it to "int" made every consumer of the inferred type
            // wrong at once - printf picked "%d" for a 64-bit argument, and `let y = big + 1`
            // declared an int and truncated the sum.
            case AstNode::Type::ExprAdd:
                if (e.children.size() >= 2) {
                    std::string t0 = inferExprNexaType(e.children[0]);
                    std::string t1 = inferExprNexaType(e.children[1]);
                    if (t0 == "string" || t1 == "string") return "string";
                    { const std::string fm = nexaFloatMix(t0, t1); if (!fm.empty()) return fm; }
                    return nexaArithIntResultType(t0, t1);
                }
                if (e.children.size() >= 1) {
                    std::string t0 = inferExprNexaType(e.children[0]);
                    return nexaIsFloatType(t0) ? t0 : nexaArithIntResultType(t0, t0);
                }
                return "int";
            case AstNode::Type::ExprSub:
            case AstNode::Type::ExprMul:
            case AstNode::Type::ExprDiv:
            case AstNode::Type::ExprMod:
            case AstNode::Type::ExprBitAnd:
            case AstNode::Type::ExprBitOr:
            case AstNode::Type::ExprBitXor:
            case AstNode::Type::ExprBitNot:
                if (e.children.size() >= 1) {
                    std::string t0 = inferExprNexaType(e.children[0]);
                    if (e.children.size() >= 2) {
                        std::string t1 = inferExprNexaType(e.children[1]);
                        { const std::string fm = nexaFloatMix(t0, t1); if (!fm.empty()) return fm; }
                        return nexaArithIntResultType(t0, t1);
                    }
                    return nexaIsFloatType(t0) ? t0 : nexaArithIntResultType(t0, t0);
                }
                return "int";
            case AstNode::Type::ExprShl:
            case AstNode::Type::ExprShr:
                // A shift is not subject to the usual arithmetic conversions: its type is the
                // promoted left operand alone, so `1 << wide` is still an int.
                if (e.children.size() >= 1) {
                    std::string t0 = inferExprNexaType(e.children[0]);
                    return nexaIsFloatType(t0) ? t0 : nexaArithIntResultType(t0, t0);
                }
                return "int";
            case AstNode::Type::ExprLen: return "int";
            case AstNode::Type::ExprBits:
                if (e.value == "from_bits32") return "float32";
                if (e.value == "from_bits64") return "float";
                return (!e.children.empty() && inferExprNexaType(e.children[0]) == "float32") ? "unsigned int" : "unsigned long";
            case AstNode::Type::ExprTrim: return "string";
            case AstNode::Type::ExprArrayLiteral: {
                if (!e.children.empty()) {
                    return "[]" + arrayLiteralElemNexaType(e);
                }
                const std::string want = emptySliceTypeOf(e);
                return want.empty() ? std::string("[]int") : want;
            }
            case AstNode::Type::ExprMapLiteral:
                return mapLiteralNexaType(e);
            case AstNode::Type::ExprArrayIndex: {
                if (e.children.size() < 2) {
                    std::string baseT = lookupNexaDecl(e.value);
                    return nexaIndexResultType(baseT);
                }
                return nexaIndexResultType(inferExprNexaType(e.children[0]));
            }
            case AstNode::Type::ExprSlice: {
                std::string baseT = e.children.empty() ? lookupNexaDecl(e.value) : inferExprNexaType(e.children[0]);
                if (baseT == "string") return "string";
                if (nexaIsSliceType(baseT)) return baseT;
                return "[]int";
            }
            case AstNode::Type::ExprNew:
                return std::string("*") + (e.value.empty() ? "int" : e.value);
            case AstNode::Type::ExprNull:
                return "null";
            case AstNode::Type::ExprAddrOf: {
                if (e.children.empty()) return "*int";
                return std::string("*") + inferExprNexaType(e.children[0]);
            }
            case AstNode::Type::ExprDeref: {
                if (e.children.empty()) return "int";
                std::string pt = inferExprNexaType(e.children[0]);
                if (isPointerType(pt)) return pointerPointeeType(pt);
                return "int";
            }
            case AstNode::Type::ExprCast:
                return e.value.empty() ? "int" : e.value;
            case AstNode::Type::ExprSizeof:
                return "int";
            case AstNode::Type::IoToInt:
                if (e.value == "to_float") return "float";
                if (e.value == "parse_int") return nexaMakeResultType("int");
                if (e.value == "parse_long") return nexaMakeResultType("long");
                if (e.value == "parse_float") return nexaMakeResultType("float");
                return "int";
            case AstNode::Type::IoEof: return "bool";
            case AstNode::Type::RandomInt: return "int";
            case AstNode::Type::RandomCall:
                if (e.value == "float") return "float";
                if (e.value == "bool" || e.value == "chance") return "bool";
                return "int";
            case AstNode::Type::MathCall:
                // math.* operates in the floating-point domain and always yields float (double).
                // For an integer result, assign to an int (e.g. let n: int = math.floor(x);).
                return "float";
            case AstNode::Type::PhysicsCall:
                if (e.value == "ray_sphere" || e.value == "ray_box" || e.value == "ray_capsule" || e.value == "ray_mesh" ||
                    e.value == "hx" || e.value == "hy" || e.value == "hz" ||
                    e.value == "nx" || e.value == "ny" || e.value == "nz" ||
                    e.value == "x" || e.value == "y" || e.value == "z" ||
                    e.value == "vx" || e.value == "vy" || e.value == "vz" ||
                    e.value == "x1" || e.value == "y1" || e.value == "z1" ||
                    e.value == "x2" || e.value == "y2" || e.value == "z2" ||
                    e.value == "squash" || e.value == "snx" || e.value == "sny" || e.value == "snz" ||
                    e.value == "cx" || e.value == "cy" || e.value == "cz") return "float";
                return "int";
            case AstNode::Type::CryptoCall:
                return "string";
            case AstNode::Type::TermCall:
                if (e.value == "color" || e.value == "bg" || e.value == "bold" || e.value == "dim" ||
                    e.value == "italic" || e.value == "underline" || e.value == "reverse" || e.value == "getkey")
                    return "string";
                return "int";
            case AstNode::Type::HttpCall:
                if (e.value == "request") return nexaMakeResultType("struct:HttpResponse");
                if (e.value == "localhost") return nexaMakeResultType("struct:HttpServer");
                if (e.value == "accept") return nexaMakeResultType("struct:HttpRequest");
                if (httpVerbReturnsInt(e.value)) return "int";
                return nexaMakeResultType("string");
            case AstNode::Type::TcpCall:
                // A handle, a byte count or a 1/0 -- all int; only the bytes
                // tcp.recv read are a string.
                return e.value == "recv" ? "string" : "int";
            case AstNode::Type::UpnpCall:
                return e.value == "external_ip" ? "string" : "int";
            case AstNode::Type::UdpCall:
                // The same, plus udp.sender: an address is text, the port
                // beside it is not.
                return (e.value == "recv" || e.value == "sender") ? "string" : "int";
            case AstNode::Type::ResultMake:
                if (e.value == "err") return nexaMakeResultType("void");
                if (e.children.empty()) return nexaMakeResultType("void");
                return nexaMakeResultType(inferExprNexaType(e.children[0]));
            case AstNode::Type::JsonCall:
                if (e.value == "stringify") return "string";
                return "json";
            case AstNode::Type::Gfx3dCall:
                // backend() is the only one that answers with text; the rest
                // are 1/0 or a size, and the draws are statements.
                if (e.value == "backend" || e.value == "typed" ||
                    e.value == "shader_error") return "string";
                // An axis reads -1.0 .. 1.0, and the ground a height: the
                // gfx3d calls that are not whole.
                if (e.value == "pad_axis" || e.value == "ground" || e.value == "clip_length") return "float";
                return "int";  // ambient reads back a level; the rest are 1/0 or a size
            case AstNode::Type::UiCall: {
                const std::string& m = e.value;
                if (m == "textbox") return "string";
                if (m == "theme" || m == "style") return e.children.empty() ? "string" : "void";
                if (m == "button" || m == "checkbox" || m == "toggle") return "bool";
                if (m == "open" || m == "text" || m == "heading" || m == "caption" || m == "text_width" ||
                    m == "text_height" || m == "radio" || m == "slider" || m == "dropdown" || m == "tabs" ||
                    m == "list" || m == "table" || m == "menu" || m == "dialog") return "int";
                return "void";
            }
            case AstNode::Type::GfxCall:
                if (e.value == "title") return e.children.empty() ? "string" : "int";
                if (e.value == "drop" || e.value == "opendialog" || e.value == "openfile"
                    || e.value == "typed") return "string";
                if (e.value == "pad_axis") return "float";
                if (e.value == "closed" || e.value == "key" || e.value == "pressed"
                    || e.value == "pads" || e.value == "pad" || e.value == "pad_pressed"
                    || e.value == "rumble"
                    || e.value == "released" || e.value == "wheel" || e.value == "wheel_x"
                    || e.value == "open" || e.value == "resize"
                    || e.value == "mouse_x" || e.value == "mouse_y" || e.value == "mouse"
                    || e.value == "width" || e.value == "height" || e.value == "scale"
                    || e.value == "text_size" || e.value == "text" || e.value == "text_width"
                    || e.value == "text_height" || e.value == "get"
                    || e.value == "image" || e.value == "decode" || e.value == "image_w"
                    || e.value == "image_h" || e.value == "blit" || e.value == "blit_rot"
                    || e.value == "upload"
                    || e.value == "icon" || e.value == "cursor"
                    || e.value == "alpha" || e.value == "save"
                    || e.value == "sound" || e.value == "play" || e.value == "loop"
                    || e.value == "stop" || e.value == "volume"
                    || e.value == "audio" || e.value == "sample"
                    || e.value == "audio_queued" || e.value == "audio_flush"
                    || e.value == "fullscreen" || e.value == "borderless"
                    || e.value == "ontop" || e.value == "transparent" || e.value == "threads"
                    || e.value == "poly" || e.value == "fill_poly"
                    || e.value == "smooth") return "int";
                // What is left is the void set the parser refuses in value
                // position: the drawing calls plus poll, present, close and
                // maxfps. Anything value-returning must be named above, or
                // passing it to a function reports its type as void.
                return "void";
            case AstNode::Type::StrMethod:
                if (strMethodReturnsString(e.value)) return "string";
                if (strMethodReturnsBool(e.value)) return "bool";
                if (e.value == "split" || e.value == "tokens") return "[]string";
                return "int";  // len, index_of
            case AstNode::Type::OsGetProcessId: return "int";
            case AstNode::Type::OsSpawn: return "int";
            case AstNode::Type::OsWait: return "int";
            case AstNode::Type::OsKill: return "int";
            case AstNode::Type::OsInjectDll:
            case AstNode::Type::OsInject: return "int";
            case AstNode::Type::DllLoad: return "int";
            case AstNode::Type::OsAllocConsole: return "int";
            case AstNode::Type::OsCpuCount: return "int";
            case AstNode::Type::OsChdir: return "int";
            case AstNode::Type::OsGetVolume: return "int";
            case AstNode::Type::OsPlay: return "int";
            case AstNode::Type::OsSave: return "int";
            case AstNode::Type::OsGetBrightness: return "int";
            case AstNode::Type::OsHostname:
            case AstNode::Type::OsLocalIp:
            case AstNode::Type::OsUsername:
            case AstNode::Type::OsHome:
            case AstNode::Type::OsPlatform:
            case AstNode::Type::OsExeDir:
            case AstNode::Type::OsExecutable:
            case AstNode::Type::OsTempDir:
            case AstNode::Type::OsArch:
            case AstNode::Type::OsWhich:
            case AstNode::Type::OsCwd:
            case AstNode::Type::OsGetenv:
            case AstNode::Type::OsExec:
            case AstNode::Type::OsLoad:
                return "string";
            case AstNode::Type::OsInfo: {
                const std::string& m = e.value;
                if (m == "total_mem" || m == "avail_mem") return "size_t";
                if (m == "page_size" || m == "uptime" || m == "isatty") return "int";
                if (m == "environ") return "[]string";
                return "string";
            }
            case AstNode::Type::TimeSeconds:
            case AstNode::Type::TimeMilliseconds:
                return "int";
            case AstNode::Type::TimeNowMs:
                return "float";
            case AstNode::Type::TimeCall:
                if (e.value == "unix" || e.value == "unix_ms") return "long";
                if (e.value == "format" || e.value == "format_utc") return "string";
                return "int";
            case AstNode::Type::IoReadln:
                return "string";
            case AstNode::Type::OsClipGet:
                return "string";
            case AstNode::Type::FileRead:
            case AstNode::Type::IoGetline:
                return "string";
            case AstNode::Type::FileCall:
                if (fileCallGivesStrings(e.value)) return "[]string";
                if (e.value == "cwd" || e.value == "abspath" || e.value == "join" ||
                    e.value == "dirname" || e.value == "basename" || e.value == "extension" ||
                    e.value == "stem") {
                    return "string";
                }
                // A size past 2GB and a time past 2038 are both more than an int holds.
                if (e.value == "size" || e.value == "modified") return "long";
                return "int";
            // Comparisons and the logical operators yield bool, not int — overload
            // resolution needs this to match `fn f(x: bool)` against `f(a == b)`.
            case AstNode::Type::CondNot:
            case AstNode::Type::CondIn:
            case AstNode::Type::CondEq:
            case AstNode::Type::CondNe:
            case AstNode::Type::CondLt:
            case AstNode::Type::CondGt:
            case AstNode::Type::CondLe:
            case AstNode::Type::CondGe:
            case AstNode::Type::CondAnd:
            case AstNode::Type::CondOr:
                return "bool";
            case AstNode::Type::ExprTry: {
                if (e.children.empty()) return std::string();
                const std::string rt = inferExprNexaType(e.children[0]);
                const std::string oen = nexaIsResultType(rt) ? std::string() : optionEnumOf(rt);
                return oen.empty() ? nexaResultInner(rt) : optionInner(oen);
            }
            case AstNode::Type::ExprMatch: {
                const MatchScrut ms = matchScrut(e);
                std::string joined;
                for (size_t i = 1; i < e.children.size(); i++) {
                    const std::string t = inferMatchArmType(ms, e.children[i]);
                    if (t.empty()) continue;
                    joined = joined.empty() ? t : matchJoinTypes(joined, t);
                }
                return joined.empty() ? std::string("int") : joined;
            }
            case AstNode::Type::ExprTernary:
                if (e.children.size() >= 3) {
                    std::string t1 = inferExprNexaType(e.children[1]);
                    std::string t2 = inferExprNexaType(e.children[2]);
                    if (t1 == "string" || t2 == "string") return "string";
                    { const std::string fm = nexaFloatMix(t1, t2); if (!fm.empty()) return fm; }
                    if (t1 == "bool" && t2 == "bool") return "bool";
                    return t1;
                }
                return "int";
            default:
                return "int";
        }
    }

    std::string emitCCallArg(const AstNode& a,
                             const std::map<std::string, std::string>& varMap,
                             const std::map<std::string, bool>* varIsString,
                             const std::map<std::string, bool>* varIsFloat,
                             const std::map<std::string, bool>* varIsChar,
                             const std::map<std::string, bool>* varIsBool) {
        std::string arg = emitExpr(a, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        // A []string variable is flagged as string too; it goes over as the vector it is.
        if (varIsString && exprIsString(a, *varIsString) && a.type != AstNode::Type::ExprStringLiteral &&
            !nexaIsSliceType(inferExprNexaType(a))) {
            arg += ".c_str()";
        }
        return arg;
    }

    std::string emitHeaderImportedCall(const AstNode& e,
                                       const std::map<std::string, std::string>& varMap,
                                       const std::map<std::string, bool>* varIsString,
                                       const std::map<std::string, bool>* varIsFloat,
                                       const std::map<std::string, bool>* varIsChar,
                                       const std::map<std::string, bool>* varIsBool) {
        std::string s = e.value + "(";
        for (size_t i = 0; i < e.children.size(); i++) {
            if (i > 0) s += ", ";
            s += emitCCallArg(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        s += ")";
        if (libcHeaderReturnHint(e.value) == "string") {
            s = "__nexa_cstr(" + s + ")";
        }
        return s;
    }

    // Whether working out `n` can raise one of NexaC's own errors: a call in it that can,
    // not counting the bodies of function literals.
    bool exprMayRaise(const AstNode& n) const {
        if (n.type == AstNode::Type::ExprLambda) return false;
        if (callMayRaise(n)) return true;
        for (const AstNode& c : n.children) if (exprMayRaise(c)) return true;
        return false;
    }

    // xs.sum(), xs.join(sep), xs.insert(i, x), m.get(k)...: the helper NexaC writes for a
    // list or map method is a lambda of its own, where a test of the flag would leave the
    // lambda and not the function. So when the receiver or an argument can raise one of
    // NexaC's own errors, each is worked out first, in order, into a name in a statement
    // expression -- a block of the function -- and the method is called on the names.
    // Literals and plain names have nothing to do first and stay; so do function literals.
    std::optional<std::string> hoistedMethodCall(const AstNode& e,
                                                 const std::map<std::string, std::string>& varMap,
                                                 const std::map<std::string, bool>* varIsString,
                                                 const std::map<std::string, bool>* varIsFloat,
                                                 const std::map<std::string, bool>* varIsChar,
                                                 const std::map<std::string, bool>* varIsBool) {
        bool any = false;
        for (const AstNode& c : e.children) any = any || exprMayRaise(c);
        if (!any) return std::nullopt;
        auto stays = [](const AstNode& c) {
            switch (c.type) {
                case AstNode::Type::ExprLambda: case AstNode::Type::ExprVarRef:
                case AstNode::Type::ExprIntLiteral: case AstNode::Type::ExprFloatLiteral:
                case AstNode::Type::ExprCharLiteral: case AstNode::Type::ExprBoolLiteral:
                case AstNode::Type::ExprStringLiteral:
                    return true;
                default:
                    return false;
            }
        };
        std::map<std::string, std::string> vm = varMap;
        std::map<std::string, bool> isStr, isFloat, isChar, isBool;
        if (varIsString) isStr = *varIsString;
        if (varIsFloat) isFloat = *varIsFloat;
        if (varIsChar) isChar = *varIsChar;
        if (varIsBool) isBool = *varIsBool;
        std::string pre = "({ ";
        std::map<std::string, std::string> decls;
        AstNode& m = const_cast<AstNode&>(e);
        std::vector<std::pair<size_t, AstNode>> saved;
        for (size_t i = 0; i < m.children.size(); i++) {
            AstNode& c = m.children[i];
            if (stays(c)) continue;
            const std::string t = inferExprNexaType(c);
            const std::string name = "__nexa_h" + std::to_string(errCounter_++);
            pre += "auto&& " + name + " = " + emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + "; ";
            vm[name] = name;
            isStr[name] = t == "string";
            isFloat[name] = nexaIsFloatType(t);
            isChar[name] = t == "char";
            isBool[name] = t == "bool";
            decls[name] = t;
            AstNode ref{AstNode::Type::ExprVarRef, name};
            ref.line = c.line;
            ref.srcFile = c.srcFile;
            saved.push_back({i, std::move(c)});
            c = std::move(ref);
        }
        nexaDeclStack_.push_back(std::move(decls));
        std::string call;
        try {
            call = emitFnCallCpp(e, vm, &isStr, &isFloat, &isChar, &isBool);
        } catch (...) {
            nexaDeclStack_.pop_back();
            for (auto& [i, n] : saved) m.children[i] = std::move(n);
            throw;
        }
        nexaDeclStack_.pop_back();
        for (auto& [i, n] : saved) m.children[i] = std::move(n);
        return pre + call + "; })";
    }

    // The defaults of the parameters a method call leaves out, each with a ", " before it
    // unless it is the first argument written. As for a function, a default is written out
    // at the call, in the caller's names. e.children[0] is the receiver.
    std::string methodDefaultArgs(const AstNode& meth, const AstNode& e, bool afterArg,
                                  const std::map<std::string, std::string>& varMap,
                                  const std::map<std::string, bool>* varIsString,
                                  const std::map<std::string, bool>* varIsFloat,
                                  const std::map<std::string, bool>* varIsChar,
                                  const std::map<std::string, bool>* varIsBool) {
        std::string s;
        for (size_t i = e.children.size() - 1; i < meth.paramNames.size(); i++) {
            if (i >= meth.paramHasDefault.size() || !meth.paramHasDefault[i] || i >= meth.paramDefaults.size()) {
                throw std::runtime_error("Internal: missing default for parameter in call to '" + e.value + "'");
            }
            if (afterArg) s += ", ";
            afterArg = true;
            s += emitExpr(meth.paramDefaults[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        return s;
    }

    std::string emitFnCallCpp(const AstNode& e,
                              const std::map<std::string, std::string>& varMap,
                              const std::map<std::string, bool>* varIsString,
                              const std::map<std::string, bool>* varIsFloat,
                              const std::map<std::string, bool>* varIsChar,
                              const std::map<std::string, bool>* varIsBool) {
        if (e.initValue == "." || e.initValue == "->") {
            if (e.children.empty()) {
                throw std::runtime_error("Internal: method call missing receiver");
            }
            std::string recvT = inferExprNexaType(e.children[0]);
            std::string recvBare = recvT;
            if (isPointerType(recvBare)) recvBare = pointerPointeeType(recvBare);
            if (ownErrors_ && e.value != "push" && (nexaIsSliceType(recvBare) || nexaIsMapType(recvBare))) {
                if (auto h = hoistedMethodCall(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool)) return *h;
            }
            std::string recv = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            // Through a pointer, out.push(x) calls the method on what it points at,
            // as p.method() does for a struct.
            if (isPointerType(recvT) && (nexaIsSliceType(recvBare) || nexaIsMapType(recvBare) || recvBare == "json" ||
                                         nexaIsResultType(recvBare) || recvBare == "string")) {
                recv = "(*" + recv + ")";
            }
            if (nexaIsResultType(recvBare)) {
                if (e.value == "ok" || e.value == "value" || e.value == "error") {
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    if (e.value == "value" && ownErrors_) {
                        // r.value() on an error is an error a catch takes, as it was with C++'s
                        // exceptions: the flag is set and the error goes where a throw's would.
                        if (emitAtFileScope_) { ownErrorsReject_ = true; return recv + ".value()"; }
                        const std::string fail = "{ __nexa_raise_result(__r.error()); /*__nexa_chk*/" + errPropagate() + " }";
                        if (nexaResultInner(recvBare) == "void") {
                            return "({ auto&& __r = " + recv + "; if (!__r.ok()) " + fail + " (void)0; })";
                        }
                        // A variable's value is read in place, as value() & returned it; a
                        // temporary's is moved out, as value() && did.
                        if (exprIsPlainPlace(e.children[0])) {
                            return "(*({ auto& __r = " + recv + "; if (!__r.ok()) " + fail + " &__r._value; }))";
                        }
                        return "({ auto __r = " + recv + "; if (!__r.ok()) " + fail + " std::move(__r._value); })";
                    }
                    return recv + "." + e.value + "()";
                }
                throw std::runtime_error("Unknown Result method '." + e.value + "()' (use .ok, .value, .error)");
            }
            if (const std::string oen = optionEnumOf(recvBare); !oen.empty()) {
                // o.is_some(), o.is_none(), o.value(), o.or(fallback): the tag and the field,
                // read in place. A plain name is read where it is; anything else is held once.
                if (isPointerType(recvT)) recv = "(*" + recv + ")";
                const std::string tag = std::to_string(enumVariantIndex(oen, "Some"));
                const std::string fld = enumFieldCpp(oen, "Some", "value");
                const std::string inner = optionInner(oen);
                const bool plain = exprIsPlainPlace(e.children[0]);
                auto held = [&](const std::string& body) {
                    if (emitAtFileScope_) return "[]() { auto&& __o = " + recv + "; return " + body + "; }()";
                    return "({ auto&& __o = " + recv + "; " + body + "; })";
                };
                if (e.value == "is_some" || e.value == "is_none") {
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    return "(" + recv + ".__tag " + (e.value == "is_some" ? "==" : "!=") + " " + tag + ")";
                }
                if (e.value == "value" && ownErrors_) {
                    if (e.children.size() != 1) throw std::runtime_error("value expects no arguments");
                    if (emitAtFileScope_) ownErrorsReject_ = true;
                    const std::string fail = "{ __nexa_raise_none(); /*__nexa_chk*/" + errPropagate() + " }";
                    if (plain) {
                        return "(*({ auto& __o = " + recv + "; if (__o.__tag != " + tag + ") " + fail + " &__o." + fld + "; }))";
                    }
                    return "({ auto __o = " + recv + "; if (__o.__tag != " + tag + ") " + fail + " std::move(__o." + fld + "); })";
                }
                if (e.value == "value") {
                    if (e.children.size() != 1) throw std::runtime_error("value expects no arguments");
                    needNoneFail_ = true;
                    if (plain) return "(" + recv + ".__tag == " + tag + " ? " + recv + "." + fld + " : (__nexa_none_fail(), " + recv + "." + fld + "))";
                    if (emitAtFileScope_) return "[]() { auto&& __o = " + recv + "; if (__o.__tag != " + tag + ") __nexa_none_fail(); return __o." + fld + "; }()";
                    return "({ auto&& __o = " + recv + "; if (__o.__tag != " + tag + ") __nexa_none_fail(); __o." + fld + "; })";
                }
                if (e.value == "or") {
                    if (e.children.size() != 2) throw std::runtime_error("or takes one value: o.or(fallback)");
                    // o.or([]): the empty list takes the Option's own list type.
                    const bool emptyList = e.children[1].type == AstNode::Type::ExprArrayLiteral &&
                                           e.children[1].children.empty() && nexaIsSliceType(inner);
                    const std::string ft = emptyList ? inner : inferExprNexaType(e.children[1]);
                    if (matchJoinTypes(inner, ft).empty()) {
                        throw std::runtime_error("or(...) is the value when the Option is None, so it is " +
                            withArticle(nexaTypeForMessage(inner)) + ", as the Option holds; this is " +
                            withArticle(nexaTypeForMessage(ft)) + (e.line ? " at line " + std::to_string(e.line) : std::string()));
                    }
                    std::string fb = emptyList ? nexaTypeToCpp(inner) + "{}" :
                        emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    if (inner == "string" && e.children[1].type == AstNode::Type::ExprStringLiteral) fb = "std::string(" + fb + ")";
                    if (plain) return "(" + recv + ".__tag == " + tag + " ? " + recv + "." + fld + " : (" + fb + "))";
                    return held("__o.__tag == " + tag + " ? __o." + fld + " : (" + fb + ")");
                }
                throw std::runtime_error("Unknown Option method '." + e.value + "()' (use .is_some, .is_none, .value, .or)" +
                    (e.line ? " at line " + std::to_string(e.line) : std::string()));
            }
            if (recvBare == "json") {
                auto arg = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                auto asJson = [&](size_t i) {
                    std::string s = arg(i);
                    if (inferExprNexaType(e.children[i]) == "json") return s;
                    return std::string("__nexa_json_from(") + s + ")";
                };
                if (e.value == "kind") {
                    if (e.children.size() != 1) throw std::runtime_error("kind expects no arguments");
                    return recv + ".kind_name()";
                }
                if (e.value == "ok" || e.value == "is_null" || e.value == "is_bool" ||
                    e.value == "is_number" || e.value == "is_string" || e.value == "is_array" ||
                    e.value == "is_object" || e.value == "is_error" || e.value == "as_bool" ||
                    e.value == "as_int" || e.value == "as_float" || e.value == "as_string" ||
                    e.value == "len" || e.value == "keys") {
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    return recv + "." + e.value + "()";
                }
                if (e.value == "has" || e.value == "remove") {
                    if (e.children.size() != 2) throw std::runtime_error(e.value + " expects one argument");
                    return recv + "." + e.value + "(" + arg(1) + ")";
                }
                if (e.value == "get") {
                    if (e.children.size() != 2) throw std::runtime_error("get expects one argument");
                    std::string at = inferExprNexaType(e.children[1]);
                    if (at == "string") return recv + ".get(" + arg(1) + ")";
                    return recv + ".get_at(" + arg(1) + ")";
                }
                if (e.value == "set") {
                    if (e.children.size() != 3) throw std::runtime_error("set expects two arguments");
                    return recv + ".set(" + arg(1) + ", " + asJson(2) + ")";
                }
                if (e.value == "push") {
                    if (e.children.size() != 2) throw std::runtime_error("push expects one argument");
                    return recv + ".push(" + asJson(1) + ")";
                }
                throw std::runtime_error("Unknown Json method '." + e.value + "()'");
            }
            if (nexaIsSliceType(recvBare)) {
                if (e.value == "first" || e.value == "last") {
                    // xs.first() / xs.last(): Some(the element), or None when xs is empty.
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    return emitOptionMake(inferExprNexaType(e), "const auto& __v = " + recv + ";", "!__v.empty()",
                                          e.value == "first" ? "__v.front()" : "__v.back()", "xs." + e.value + "()");
                }
                if (e.value == "find" || e.value == "any" || e.value == "all" || e.value == "filter" ||
                    e.value == "map") {
                    // xs.find(f): Some(the first element f says yes to), or None. any / all: does
                    // f say yes to one / to every one. filter: those it says yes to. map: f of each.
                    const std::string ret = sliceFnArgRet(e, nexaSliceElem(recvBare));
                    bareLambda_ = e.children[1].type == AstNode::Type::ExprLambda;
                    // A function value that can throw is guarded as a literal is (ownErrGuard).
                    const bool valueRaises = ownErrors_ && fnValuesThrow_ && valueCalls_.count(&e) > 0;
                    std::string f = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    bareLambda_ = false;
                    if (valueRaises) f = ownErrGuard(f);
                    const std::string setup = "const auto& __v = " + recv + "; auto&& __f = " + f + "; size_t __i = 0;";
                    const std::string loop = " for (; __i < __v.size(); __i++)";
                    // A literal that can throw: the call is followed by the test of the
                    // flag, as a call to a function that can throw is.
                    const bool raises = valueRaises || (ownErrors_ && ownErrLambdas_.count(&e.children[1]) > 0);
                    auto done = [&](const std::string& r) { return raises ? errChecked(r, false) : r; };
                    if (e.value == "find") {
                        return done(emitOptionMake(inferExprNexaType(e), setup + loop + " { if (__f(__v[__i])) break; }",
                                                   "__i < __v.size()", "__v[__i]", "xs.find(f)"));
                    }
                    const std::string open = emitAtFileScope_ ? "([]() { " : "([&]() { ";
                    if (e.value == "any") return done(open + setup + loop + " { if (__f(__v[__i])) return true; } return false; })()");
                    if (e.value == "all") return done(open + setup + loop + " { if (!__f(__v[__i])) return false; } return true; })()");
                    if (e.value == "filter") {
                        // Made at the input's size, filled from the front and cut to what
                        // was kept: one allocation, and no push_back growth path per type.
                        // A compacting loop is not vectorized, so no __NEXA_NOVEC.
                        return done(open + setup + " " + nexaTypeToCpp(recvBare) + " __r(__v.size()); size_t __k = 0;" + loop +
                            " { if (__f(__v[__i])) __r[__k++] = __v[__i]; } __r.erase(__r.begin() + __k, __r.end()); return __r; })()");
                    }
                    // One result per element: made at its size and filled in, with no
                    // capacity test per element as push_back has.
                    // Not vectorized: as fast here (the literal is the work), ~100 bytes less a use.
                    strHelpers_.insert("novec");
                    return done(open + setup + " " + nexaTypeToCpp("[]" + ret) + " __r(__v.size()); __NEXA_NOVEC" + loop +
                        " __r[__i] = __f(__v[__i]); return __r; })()");
                }
                if (e.value == "push") {
                    if (e.children.size() != 2) throw std::runtime_error("push expects one argument");
                    const std::string arg = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    // Its last use (markPushMoves): moved in, not copied.
                    if (pushMoves_.count(&e.children[1])) return recv + ".push_back(std::move(" + arg + "))";
                    return recv + ".push_back(" + arg + ")";
                }
                if (e.value == "pop") {
                    if (e.children.size() != 1) throw std::runtime_error("pop expects no arguments");
                    std::string et = nexaTypeToCpp(nexaSliceElem(recvBare));
                    // A normal build leaves an empty pop unchecked. --debug stops
                    // before back(), the way a bad index stops.
                    std::string guard = lineDirectives_ ? " if (__nexa_v.empty()) __nexa_empty_fail(\"pop\");" : "";
                    return lamOpen() + " auto& __nexa_v = " + recv + ";" + guard + " " + et +
                        " __nexa_x = __nexa_v.back(); __nexa_v.pop_back(); return __nexa_x; })()";
                }
                if (e.value == "clear") {
                    if (e.children.size() != 1) throw std::runtime_error("clear expects no arguments");
                    return recv + ".clear()";
                }
                if (e.value == "insert") {
                    if (e.children.size() != 3) throw std::runtime_error("insert expects two arguments");
                    std::string idx = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string val = emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return lamOpen() + " auto& __nexa_v = " + recv + "; int __nexa_i = " + idx +
                        "; int __nexa_n = (int)__nexa_v.size(); if (__nexa_i < 0) __nexa_i = 0; if (__nexa_i > __nexa_n) __nexa_i = __nexa_n; __nexa_v.insert(__nexa_v.begin() + __nexa_i, " +
                        val + "); })()";
                }
                if (e.value == "has") {
                    if (e.children.size() != 2) throw std::runtime_error("has expects one argument");
                    std::string val = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return lamOpen() + " const auto& __nexa_v = " + recv + "; const auto& __nexa_x = " + val +
                        "; for (const auto& __nexa_e : __nexa_v) { if (__nexa_e == __nexa_x) return true; } return false; })()";
                }
                if (e.value == "remove") {
                    if (e.children.size() != 2) throw std::runtime_error("remove expects one argument");
                    // Unlike insert, which clamps, this is the pop rule: an index outside
                    // [0, len) is undefined behaviour, not a silent no-op. --debug stops.
                    std::string idx = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string guard = lineDirectives_
                        ? " if (__nexa_v.empty()) __nexa_empty_fail(\"remove\");"
                          " if ((unsigned long long)(long long)__nexa_i >= __nexa_v.size())"
                          " __nexa_remove_fail((long long)__nexa_i, __nexa_v.size());"
                        : "";
                    return lamOpen() + " auto& __nexa_v = " + recv + "; int __nexa_i = " + idx + ";" +
                        guard + " __nexa_v.erase(__nexa_v.begin() + __nexa_i); })()";
                }
                if (e.value == "reverse") {
                    if (e.children.size() != 1) throw std::runtime_error("reverse expects no arguments");
                    return lamOpen() + " auto& __nexa_v = " + recv +
                        "; size_t __nexa_n = __nexa_v.size(); for (size_t __nexa_i = 0; __nexa_i + __nexa_i + 1 < __nexa_n; __nexa_i++) { auto __nexa_t = __nexa_v[__nexa_i]; __nexa_v[__nexa_i] = __nexa_v[__nexa_n - 1 - __nexa_i]; __nexa_v[__nexa_n - 1 - __nexa_i] = __nexa_t; } })()";
                }
                if (e.value == "sort" || e.value == "sort_desc") {
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    needSort_ = true;
                    return std::string("__nexa_sort<") + (e.value == "sort_desc" ? "true" : "false") + ">(" + recv + ")";
                }
                if (e.value == "sort_by") {
                    sortByArgCheck(e, nexaSliceElem(recvBare));
                    bareLambda_ = e.children[1].type == AstNode::Type::ExprLambda;
                    const bool valueRaises = ownErrors_ && fnValuesThrow_ && valueCalls_.count(&e) > 0;
                    std::string f = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    bareLambda_ = false;
                    if (valueRaises) f = ownErrGuard(f);
                    const std::string sorted = emitSliceSortBy(recv, f, nexaTypeToCpp(nexaSliceElem(recvBare)), lamOpen());
                    if (valueRaises || (ownErrors_ && ownErrLambdas_.count(&e.children[1]))) return errChecked(sorted, true);
                    return sorted;
                }
                if (e.value == "join") {
                    if (e.children.size() != 2) throw std::runtime_error("join expects one argument");
                    std::string sep = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return lamOpen() + " const auto& __nexa_v = " + recv + "; std::string __nexa_s = " + sep +
                        "; std::string __nexa_o; for (size_t __nexa_i = 0; __nexa_i < __nexa_v.size(); __nexa_i++) { if (__nexa_i) __nexa_o += __nexa_s; __nexa_o += __nexa_v[__nexa_i]; } return __nexa_o; })()";
                }
                if (e.value == "min" || e.value == "max") {
                    if (e.children.size() != 1) throw std::runtime_error(e.value + " expects no arguments");
                    // Seeding from [0] is the pop rule again: an empty slice has no
                    // minimum, so asking for one is undefined behaviour. --debug stops.
                    std::string op = e.value == "min" ? " < " : " > ";
                    std::string guard = lineDirectives_
                        ? " if (__nexa_v.empty()) __nexa_empty_fail(\"" + e.value + "\");"
                        : "";
                    return lamOpen() + " const auto& __nexa_v = " + recv + ";" + guard +
                        " auto __nexa_m = __nexa_v[0]; for (size_t __nexa_i = 1; __nexa_i < __nexa_v.size(); __nexa_i++) { if (__nexa_v[__nexa_i]" + op +
                        "__nexa_m) __nexa_m = __nexa_v[__nexa_i]; } return __nexa_m; })()";
                }
                if (e.value == "sum") {
                    if (e.children.size() != 1) throw std::runtime_error("sum expects no arguments");
                    // The accumulator is the element type, not auto, so summing []i8
                    // wraps at 8 bits exactly as `a + b` on two i8 values would.
                    std::string et = nexaTypeToCpp(nexaSliceElem(recvBare));
                    return lamOpen() + " const auto& __nexa_v = " + recv + "; " + et +
                        " __nexa_s = 0; for (const auto& __nexa_e : __nexa_v) __nexa_s += __nexa_e; return __nexa_s; })()";
                }
            }
            if (nexaIsMapType(recvBare)) {
                if (e.value == "get") {
                    // m.get(k): Some(the value), or None when k is not a key. Unlike m[k], a
                    // missing key is not added.
                    if (e.children.size() != 2) throw std::runtime_error("get expects one argument: m.get(key)");
                    const std::string key = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return emitOptionMake(inferExprNexaType(e), "const auto& __m = " + recv + "; auto __it = __m.find(" +
                                          key + ");", "__it != __m.end()", "__it->second", "m.get(key)");
                }
                if (e.value == "has") {
                    if (e.children.size() != 2) throw std::runtime_error("has expects one argument");
                    return "((" + recv + ").find(" +
                        emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) +
                        ") != (" + recv + ").end())";
                }
                if (e.value == "remove") {
                    if (e.children.size() != 2) throw std::runtime_error("remove expects one argument");
                    return recv + ".erase(" +
                        emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                }
                if (e.value == "clear") {
                    if (e.children.size() != 1) throw std::runtime_error("clear expects no arguments");
                    return recv + ".clear()";
                }
                if (e.value == "keys") {
                    if (e.children.size() != 1) throw std::runtime_error("keys expects no arguments");
                    std::string k, v;
                    if (!nexaSplitMapType(recvBare, k, v)) throw std::runtime_error("Invalid map type");
                    return lamOpen() + " const auto& __nexa_m = " + recv + "; std::vector<" + nexaTypeToCpp(k) +
                        "> __nexa_ks; __nexa_ks.reserve(__nexa_m.size()); for (const auto& __nexa_kv : __nexa_m) __nexa_ks.push_back(__nexa_kv.first); return __nexa_ks; })()";
                }
                if (e.value == "values") {
                    if (e.children.size() != 1) throw std::runtime_error("values expects no arguments");
                    std::string k, v;
                    if (!nexaSplitMapType(recvBare, k, v)) throw std::runtime_error("Invalid map type");
                    return lamOpen() + " const auto& __nexa_m = " + recv + "; std::vector<" + nexaTypeToCpp(v) +
                        "> __nexa_vs; __nexa_vs.reserve(__nexa_m.size()); for (const auto& __nexa_kv : __nexa_m) __nexa_vs.push_back(__nexa_kv.second); return __nexa_vs; })()";
                }
            }
            if (isStructDeclType(recvBare)) {
                std::string sn = structNameFromDecl(recvBare);
                auto sit = structMethods_.find(sn);
                if (sit != structMethods_.end() && sit->second.count(e.value)) {
                    const AstNode* meth = sit->second.at(e.value);
                    if (meth && fnHasTypeParams(*meth)) {
                        std::vector<std::string> argT;
                        for (size_t i = 1; i < e.children.size(); i++) {
                            argT.push_back(inferExprNexaType(e.children[i]));
                        }
                        std::map<std::string, std::string> subst;
                        std::string why;
                        if (!unifyFn(*meth, argT, subst, why)) throw std::runtime_error(why);
                        std::vector<std::string> types = appliedParamTypes(*meth, subst);
                        const MethodTypeSpec* sp = nullptr;
                        for (const MethodTypeSpec& m : methodTypeSpecs_) {
                            if (m.structName != sn || m.method != meth) continue;
                            if (m.types == types) { sp = &m; break; }
                        }
                        if (!sp) {
                            throw std::runtime_error("'" + sn + "." + e.value +
                                "' has no compiled form for this type");
                        }
                        std::string selfArg = isPointerType(recvT) ? ("*" + recv) : recv;
                        std::string s = sp->cppName + "(" + selfArg;
                        for (size_t i = 1; i < e.children.size(); i++) {
                            s += ", ";
                            s += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                        }
                        s += methodDefaultArgs(*meth, e, true, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                        s += ")";
                        if (ownErrors_ && mayThrowMethods_.count(e.value)) s = errChecked(s, fnIsVoid(*meth));
                        return s;
                    }
                    // g.log(m) and g->log(m) with g a *Game: the method of what it points at
                    std::string s = recv + (isPointerType(recvT) ? "->" : ".") + e.value + "(";
                    for (size_t i = 1; i < e.children.size(); i++) {
                        if (i > 1) s += ", ";
                        s += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    }
                    if (meth) s += methodDefaultArgs(*meth, e, e.children.size() > 1, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    s += ")";
                    if (ownErrors_ && mayThrowMethods_.count(e.value)) {
                        if (meth) s = errChecked(s, fnIsVoid(*meth));
                        else ownErrorsReject_ = true;
                    }
                    return s;
                }
            }
            // A method of a receiver whose type is not known here: if a method by this name
            // can throw, whether it returns a value is not known either, so the program is
            // built with C++'s exceptions instead.
            if (ownErrors_ && mayThrowMethods_.count(e.value)) ownErrorsReject_ = true;
            std::string s = recv;
            s += e.initValue;
            s += e.value;
            s += "(";
            for (size_t i = 1; i < e.children.size(); i++) {
                if (i > 1) s += ", ";
                s += emitCCallArg(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            }
            s += ")";
            // A list, a map or a struct this program wrote, asked for a method it does not
            // have: say so here instead of letting clang. A C/C++ header or inline C++ can
            // name types and methods Nexa cannot see, so then this has no opinion.
            if (!modules_.hasCppHeader() && semNameChecks_) {
                std::string on;
                NexaSuggest near(e.value);
                if (nexaIsSliceType(recvBare)) {
                    on = " on a " + semTypeLabel(recvBare);
                    near.considerList("push, pop, insert, remove, clear, has, contains, count, index_of, "
                                      "last_index_of, first, last, find, any, all, filter, map, reverse, sort, "
                                      "sort_desc, sort_by, join, min, max, sum");
                } else if (nexaIsMapType(recvBare)) {
                    on = " on a " + semTypeLabel(recvBare);
                    near.considerList("get, has, remove, clear, keys, values");
                } else if (isStructDeclType(recvBare)) {
                    const std::string full = structNameFromDecl(recvBare);
                    const std::string base = nexaTypeAppBase(full);
                    // Slot[int] may be listed as itself or as Slot; either one having
                    // the name is enough. A field holding a function is called the same
                    // way as a method: p.on_click(x).
                    bool known = false, has = false;
                    for (const std::string& sn : {full, base}) {
                        auto fit = structFields_.find(sn);
                        if (fit != structFields_.end()) {
                            known = true;
                            if (fit->second.count(e.value)) has = true;
                        }
                        auto mit = structMethods_.find(sn);
                        if (mit != structMethods_.end() && mit->second.count(e.value)) has = true;
                    }
                    if (known && !has) {
                        on = " on struct " + base;
                        for (const std::string& sn : {full, base}) {
                            auto mit = structMethods_.find(sn);
                            if (mit == structMethods_.end()) continue;
                            for (const auto& kv : mit->second) {
                                if (sameStructMemberScope(sn, kv.first, e.srcFile)) near.consider(kv.first);
                            }
                        }
                    }
                }
                if (!on.empty()) {
                    const size_t at = e.line ? e.line : e.children[0].line;
                    // The names other languages give the same thing.
                    std::string pick = near.pick(), tail;
                    if (!isStructDeclType(recvBare)) {
                        if (e.value == "length" || e.value == "lenght" || e.value == "size" || e.value == "len") {
                            pick.clear();
                            tail = std::string("; the length of a ") + (nexaIsMapType(recvBare) ? "map is len(m)" : "list is len(xs)");
                        }
                        if (nexaIsSliceType(recvBare) && (e.value == "append" || e.value == "push_back" ||
                                                          e.value == "add")) {
                            pick = "push";
                        }
                    }
                    throw std::runtime_error("Unknown method '." + e.value + "()'" +
                                             (!pick.empty() ? " (did you mean '." + pick + "()'?)" : std::string()) +
                                             on + tail + (at ? " at line " + std::to_string(at) : std::string()));
                }
            }
            if (!modules_.hasCppHeader() && !isStructDeclType(recvBare) && !nexaIsSliceType(recvBare) &&
                !nexaIsMapType(recvBare)) {
                const size_t at = e.line ? e.line : e.children[0].line;
                std::string what = recvBare.empty() ? std::string() : " on a " + semTypeLabel(recvBare);
                std::string hint;
                if (e.value == "to_int") hint = "; to read a number from text, use io.to_int(s)";
                if (recvBare == "string" && (e.value == "length" || e.value == "lenght" || e.value == "size")) {
                    hint = " (did you mean '.len()'?)";
                }
                std::string near;
                if (hint.empty() && recvBare == "string") {
                    NexaSuggest s(e.value, ".");
                    s.considerList("upper, lower, trim, len, contains, starts_with, ends_with, index_of, "
                                   "last_index_of, count, repeat, split, tokens, replace, substring");
                    if (s.found()) near = " (did you mean '." + s.pick() + "()'?)";
                }
                throw std::runtime_error("Unknown method '." + e.value + "()'" + near + what + hint +
                                         (at ? " at line " + std::to_string(at) : std::string()));
            }
            // c.run(x) with run a field holding a function: a call through a value.
            if (ownErrors_ && fnValuesThrow_) {
                std::string fieldT;
                if (isStructDeclType(recvBare)) {
                    const std::string full = structNameFromDecl(recvBare);
                    for (const std::string& sn : {full, nexaTypeAppBase(full)}) {
                        auto fit = structFields_.find(sn);
                        if (fit == structFields_.end()) continue;
                        auto ft = fit->second.find(e.value);
                        if (ft != fit->second.end() && nexaIsFnType(ft->second)) { fieldT = ft->second; break; }
                    }
                }
                if (!fieldT.empty()) return valueCallChecked(e, s, fieldT);
                if (valueCalls_.count(&e)) ownErrorsReject_ = true;  // counted, but not seen to be one
            }
            return s;
        }
        if (isHeaderImportedCall(e.value)) {
            return emitHeaderImportedCall(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        std::string calleeDecl = lookupNexaDecl(e.value);
        if (nexaIsFnType(calleeDecl)) {
            auto it = varMap.find(e.value);
            std::string recv = (it != varMap.end()) ? it->second : e.value;
            std::string s = recv + "(";
            for (size_t i = 0; i < e.children.size(); i++) {
                if (i) s += ", ";
                s += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            }
            s += ")";
            return valueCallChecked(e, s, calleeDecl);
        }
        std::vector<std::string> argT;
        argT.reserve(e.children.size());
        for (const AstNode& a : e.children) argT.push_back(inferExprNexaType(a));
        size_t slot = resolveOverloadAt(e, argT);
        const FnOverloadSlot& sl = fnOverloadSlots_[slot];
        const AstNode& fn = ast_[sl.astIndex];
        std::string name = cppFnUseName(slot);
        if (fnHasShapeParams(fn) || fnHasTypeParams(fn)) {
            std::vector<std::string> specTypes;
            if (fnHasTypeParams(fn)) {
                std::map<std::string, std::string> binds;
                std::string why;
                if (!unifyFn(fn, argT, binds, why)) throw std::runtime_error(why);
                specTypes = appliedParamTypes(fn, binds);
            } else {
                specTypes = shapeSubstTypes(fn, argT);
            }
            const ShapeSpec* sp = findShapeSpec(slot, specTypes);
            if (!sp) {
                std::string msg = "'" + e.value + "' has no compiled form for this struct";
                if (!e.srcFile.empty()) msg = e.srcFile + ": " + msg;
                if (e.line != 0) msg += " at line " + std::to_string(e.line);
                throw std::runtime_error(msg);
            }
            name = (preserveNames_ ? "::" : "") + sp->cppName;
        }
        std::string s = name + "(";
        size_t emitCount = fn.paramNames.size();
        if (fn.isVariadic && e.children.size() > emitCount) emitCount = e.children.size();
        for (size_t i = 0; i < emitCount; i++) {
            if (i > 0) s += ", ";
            if (i < e.children.size()) {
                std::string arg = emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (fn.isExtern && varIsString) {
                    bool wantCStr = false;
                    if (i < fn.paramTypes.size()) {
                        const std::string& pt = fn.paramTypes[i];
                        wantCStr = isPointerType(pt) && pointerPointeeType(pt) == "char";
                    } else if (fn.isVariadic) {
                        wantCStr = exprIsString(e.children[i], *varIsString);
                    }
                    if (wantCStr && exprIsString(e.children[i], *varIsString) &&
                        e.children[i].type != AstNode::Type::ExprStringLiteral) {
                        arg += ".c_str()";
                    }
                } else if (buildDll_ && varIsString && i < fn.paramNames.size() &&
                           canonicalParamType(fn, i) == "string" &&
                           e.children[i].type != AstNode::Type::ExprStringLiteral &&
                           exprIsString(e.children[i], *varIsString)) {
                    // In a library every string parameter is a const char*, the form
                    // dll.call hands over, so a call from inside it passes one too.
                    // The callee copies it into its own string first thing.
                    arg = "(" + arg + ").c_str()";
                }
                s += arg;
            } else {
                if (i >= fn.paramHasDefault.size() || !fn.paramHasDefault[i] || i >= fn.paramDefaults.size()) {
                    throw std::runtime_error("Internal: missing default for parameter in call to '" + e.value + "'");
                }
                s += emitExpr(fn.paramDefaults[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            }
        }
        s += ")";
        if (ownErrors_ && mayThrowFns_.count(e.value)) s = errChecked(s, fnIsVoid(fn));
        return s;
    }

    void buildFnOverloadTableAndInitGlobalNexaDecl() {
        fnOverloadSlots_.clear();
        globalNexaDecl_.clear();
        fileScopeFile_.clear();
        // "Every executable must have exactly one fn main()" (SYNTAX/Core.txt). Without
        // this the only complaint came from clang++, as a C++ redefinition error.
        size_t mainCount = 0;
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::MainFunction) mainCount++;
        }
        if (mainCount > 1) {
            throw std::runtime_error("Duplicate fn main(): a program must define exactly one");
        }
        for (size_t ai = 0; ai < ast_.size(); ++ai) {
            const AstNode& n = ast_[ai];
            if (n.type != AstNode::Type::Function) continue;
            FnOverloadSlot slot;
            slot.astIndex = ai;
            slot.name = n.value;
            slot.minArgs = fnMinArgs(n);
            for (size_t i = 0; i < n.paramNames.size(); i++) {
                slot.paramTypes.push_back(canonicalParamType(n, i));
            }
            for (const FnOverloadSlot& ex : fnOverloadSlots_) {
                if (ex.name == slot.name && ex.paramTypes == slot.paramTypes) {
                    throw std::runtime_error("Duplicate function overload '" + slot.name + "'");
                }
            }
            if (!n.isExtern && n.value.find('.') == std::string::npos) fileScopeFile_[n.value] = n.srcFile;
            fnOverloadSlots_.push_back(std::move(slot));
        }
        nexaDeclStack_.clear();
        nexaDeclStack_.push_back({});
        for (const AstNode& node : ast_) {
            if (node.type != AstNode::Type::Variable) continue;
            std::string t = nexaDeclFromVariableAst(node);
            nexaDeclStack_.back()[node.value] = t;
            globalNexaDecl_[node.value] = t;
            if (node.value.find('.') == std::string::npos) fileScopeFile_[node.value] = node.srcFile;
        }
        nexaDeclStack_.clear();
    }

    // =====================================================================
    // Semantic checks
    //
    // A read-only walk over the AST, run after the struct/enum/function tables
    // are built and before any code is emitted. Its job is to turn mistakes that
    // used to reach clang++ (or silently produce invalid C++) into Nexa errors
    // that name a file and a line:
    //
    //   1. use of an undefined name
    //   2. two `let`s of the same name in one scope
    //   3. an initializer whose type is clearly incompatible with `let x: T`
    //   4. a field that the struct does not have
    //   5. `break` / `continue` outside a loop or switch
    //
    // Scoping model: the walk reuses nexaDeclStack_ (name -> Nexa type) so that
    // inferExprNexaType/lookupNexaDecl work unchanged. Scope 0 holds globals; a
    // function pushes one scope for its parameters and the body pushes another,
    // so a local may shadow a parameter or a global but not a sibling `let`.
    // nexaDeclStack_ is left empty afterwards, which is the state emission expects.
    //
    // Where the checker cannot be sure, it stays quiet. Deliberate blind spots:
    //  - undefined-name checking is skipped entirely for programs that do C/C++
    //    interop (a user header or inline_cpp can introduce names Nexa never sees);
    //  - type mismatches are only reported between categories that are definite
    //    from the syntax alone, so implicit numeric conversions still compile.
    // =====================================================================

    // =====================================================================
    // EMPTY SLICE LITERALS
    // =====================================================================
    // `[]` has no element to infer an element type from, so on its own it types
    // as []int. That made the obvious way to start an empty list wrong for every
    // element type but int: `let names: []string = [];` emitted
    // `std::vector<std::string> x = std::vector<int>{}` and handed the user a
    // C++ error about a program they wrote correctly.
    //
    // The element type is always written down at the use site - the variable's
    // declared type, the struct field, the parameter, the return type - so this
    // walk runs once, before checkSemantics, and records it per literal, keyed by
    // node address. ast_ is const for the whole of transpile(), so the addresses
    // are stable; paramByRef_ keys the same way. Recording it before the checks
    // means overload resolution and inferExprNexaType see the real type too, not
    // just codegen.
    //
    // Variable types come from one flat map per function rather than a scope
    // stack: the walk only ever asks "what type was this name declared with",
    // and a name declared twice with two different types is marked unknown
    // instead of guessed. A literal the walk cannot place is absent from the map
    // and keeps the historical []int, so this only ever turns a broken program
    // into a working one.

    std::map<const AstNode*, std::string> emptySliceType_;
    std::map<std::string, std::string> stampVarTypes_;  // name -> declared type; "" = ambiguous

    // The slice type an empty `[]` was written for, or "" when it had no context.
    std::string emptySliceTypeOf(const AstNode& e) const {
        auto it = emptySliceType_.find(&e);
        return it == emptySliceType_.end() ? std::string() : it->second;
    }

    // Its element type, for codegen. An unplaced literal keeps the historical int.
    std::string emptySliceElemNexaType(const AstNode& e) const {
        const std::string want = emptySliceTypeOf(e);
        return nexaIsSliceType(want) ? nexaSliceElem(want) : std::string("int");
    }

    void stampEmptySliceLiterals() {
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Variable) {
                stampVarTypes_ = globalNexaDecl_;
                for (const AstNode& c : n.children) stampNode(c, n.declType, "");
            } else if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                stampFunction(n);
            } else if (n.type == AstNode::Type::StructDef) {
                for (const AstNode& m : n.children) {
                    if (m.type == AstNode::Type::Function) stampFunction(m);
                }
            }
        }
        stampVarTypes_.clear();
    }

    void stampFunction(const AstNode& fn) {
        if (fn.isExtern) return;
        stampVarTypes_ = globalNexaDecl_;
        if (fn.type == AstNode::Type::MainFunction) {
            for (const std::string& p : fn.paramNames) stampVarTypes_[p] = "[]string";
        } else {
            for (size_t i = 0; i < fn.paramNames.size(); i++) {
                stampVarTypes_[fn.paramNames[i]] = canonicalParamType(fn, i);
            }
        }
        if (!fn.receiverType.empty()) stampVarTypes_["self"] = fn.receiverType;
        stampCollectLocals(fn.children);
        const std::string ret = inferReturnNexaType(fn);
        // A default is substituted at the call site, so it is typed by its own parameter.
        for (size_t i = 0; i < fn.paramDefaults.size(); i++) {
            stampNode(fn.paramDefaults[i], canonicalParamType(fn, i), ret);
        }
        for (const AstNode& c : fn.children) stampNode(c, "", ret);
    }

    // Records every `let` in the body. A second `let` of the same name with a
    // different type, or a for-in binding reusing a name, makes it unknown rather
    // than wrong - the flat map has no way to tell the two scopes apart.
    void stampCollectLocals(const std::vector<AstNode>& body) {
        for (const AstNode& s : body) {
            if (s.type == AstNode::Type::Variable) {
                auto it = stampVarTypes_.find(s.value);
                if (it == stampVarTypes_.end()) stampVarTypes_[s.value] = s.declType;
                else if (it->second != s.declType) it->second = "";
            } else if (s.type == AstNode::Type::ForIn) {
                if (!s.value.empty()) stampVarTypes_[s.value] = "";
                if (!s.initValue.empty()) stampVarTypes_[s.initValue] = "";
            }
            stampCollectLocals(s.children);
        }
    }

    std::string stampTypeOfName(const std::string& name) const {
        auto it = stampVarTypes_.find(name);
        return it == stampVarTypes_.end() ? std::string() : it->second;
    }

    // Nexa type of a plain lvalue chain (a name, a field of one, an index of one),
    // resolved from stampVarTypes_ alone. "" means the walk cannot place it.
    std::string stampChainType(const AstNode& e) const {
        switch (e.type) {
            case AstNode::Type::ExprVarRef:
                return stampTypeOfName(e.value);
            case AstNode::Type::ExprDeref: {
                if (e.children.empty()) return std::string();
                const std::string base = stampChainType(e.children[0]);
                return isPointerType(base) ? pointerPointeeType(base) : std::string();
            }
            case AstNode::Type::ExprMember: {
                if (e.children.empty()) return std::string();
                std::string base = stampChainType(e.children[0]);
                if (isPointerType(base)) base = pointerPointeeType(base);
                if (!isStructDeclType(base)) return std::string();
                auto sit = structFields_.find(structNameFromDecl(base));
                if (sit == structFields_.end()) return std::string();
                auto fit = sit->second.find(e.value);
                return fit == sit->second.end() ? std::string() : fit->second;
            }
            case AstNode::Type::ExprArrayIndex: {
                const std::string base = e.children.size() >= 2 ? stampChainType(e.children[0])
                                                                : stampTypeOfName(e.value);
                return base.empty() ? base : nexaIndexResultType(base);
            }
            default:
                return std::string();
        }
    }

    // Declared type of parameter `i` of `name`, when every function with that
    // name agrees on it. Overloads that disagree leave the argument unplaced.
    std::string stampParamType(const std::string& name, size_t i) const {
        std::string found;
        bool any = false;
        for (const FnOverloadSlot& sl : fnOverloadSlots_) {
            if (sl.name != name || i >= sl.paramTypes.size()) continue;
            if (!any) { found = sl.paramTypes[i]; any = true; }
            else if (found != sl.paramTypes[i]) return std::string();
        }
        return any ? found : std::string();
    }

    // Walks one node. `want` is the Nexa type this position is declared to hold
    // ("" when unknown); `fnRet` is the enclosing function's return type.
    void stampNode(const AstNode& n, const std::string& want, const std::string& fnRet) {
        switch (n.type) {
            case AstNode::Type::ExprMapLiteral: {
                std::string k, v;
                const bool typed = nexaIsMapType(want) && nexaSplitMapType(want, k, v);
                if (typed) emptySliceType_[&n] = want;
                for (size_t i = 0; i < n.children.size(); i++) {
                    stampNode(n.children[i], typed ? (i % 2 == 0 ? k : v) : std::string(), fnRet);
                }
                return;
            }
            case AstNode::Type::ExprArrayLiteral: {
                if (n.children.empty()) {
                    if (nexaIsSliceType(want)) emptySliceType_[&n] = want;
                    return;
                }
                const std::string elem = nexaIsSliceType(want) ? nexaSliceElem(want) : std::string();
                // [err("x"), ok(7)] written for a []Result[int]: err() alone says no T.
                // [1.5, 2] written for a []float32: the numbers alone say float.
                if (nexaIsResultType(elem) || elem == "float32") emptySliceType_[&n] = want;
                for (const AstNode& c : n.children) stampNode(c, elem, fnRet);
                return;
            }
            case AstNode::Type::ExprStructLit: {
                std::string litName = n.value;
                if (!structLitApplied_.empty()) {
                    auto it = structLitApplied_.find(&n);
                    if (it != structLitApplied_.end()) litName = it->second;
                }
                auto sit = structFields_.find(litName);
                for (size_t i = 0; i < n.children.size(); i++) {
                    std::string field;
                    if (i < n.paramNames.size() && sit != structFields_.end()) {
                        auto fit = sit->second.find(n.paramNames[i]);
                        if (fit != sit->second.end()) field = fit->second;
                    }
                    stampNode(n.children[i], field, fnRet);
                }
                return;
            }
            case AstNode::Type::FnCall: {
                if (n.initValue == "." || n.initValue == "->") {
                    if (n.children.empty()) return;
                    stampNode(n.children[0], "", fnRet);
                    std::string recv = stampChainType(n.children[0]);
                    if (isPointerType(recv)) recv = pointerPointeeType(recv);
                    for (size_t i = 1; i < n.children.size(); i++) {
                        stampNode(n.children[i], stampMethodArgType(recv, n.value, i), fnRet);
                    }
                    return;
                }
                for (size_t i = 0; i < n.children.size(); i++) {
                    stampNode(n.children[i], stampParamType(n.value, i), fnRet);
                }
                return;
            }
            case AstNode::Type::ExprCall: {
                if (n.children.empty()) return;
                stampNode(n.children[0], "", fnRet);
                std::vector<std::string> params;
                std::string ret;
                const bool known = nexaSplitFnType(stampChainType(n.children[0]), params, ret);
                for (size_t i = 1; i < n.children.size(); i++) {
                    const size_t p = i - 1;
                    stampNode(n.children[i], known && p < params.size() ? params[p] : std::string(), fnRet);
                }
                return;
            }
            case AstNode::Type::ExprMatch: {
                if (n.children.empty()) break;
                stampNode(n.children[0], "", fnRet);
                for (size_t i = 1; i < n.children.size(); i++) {
                    for (const AstNode& v : n.children[i].children) stampNode(v, want, fnRet);
                    if (const AstNode* g = matchArmGuard(n.children[i])) stampNode(*g, "", fnRet);
                }
                return;
            }
            case AstNode::Type::ExprTernary: {
                if (n.children.size() != 3) break;
                stampNode(n.children[0], "", fnRet);
                stampNode(n.children[1], want, fnRet);
                stampNode(n.children[2], want, fnRet);
                return;
            }
            case AstNode::Type::ExprLambda: {
                const std::string lambdaRet = inferReturnNexaType(n);
                for (const AstNode& c : n.children) stampNode(c, "", lambdaRet);
                return;
            }
            case AstNode::Type::Variable:
                for (const AstNode& c : n.children) stampNode(c, n.declType, fnRet);
                return;
            case AstNode::Type::Return:
                for (const AstNode& c : n.children) stampNode(c, fnRet, fnRet);
                return;
            case AstNode::Type::Assignment:
                for (const AstNode& c : n.children) stampNode(c, stampTypeOfName(n.value), fnRet);
                return;
            case AstNode::Type::AssnIndex: {
                if (n.children.empty()) return;
                std::string t = stampTypeOfName(n.value);
                for (size_t i = 0; i + 1 < n.children.size(); i++) {
                    stampNode(n.children[i], "", fnRet);
                    if (!t.empty()) t = nexaIndexResultType(t);
                }
                // A compound form (`xs[i] += e`) is arithmetic, never a fresh slice.
                const bool plain = n.initValue.empty() || n.initValue == "=";
                stampNode(n.children.back(), plain ? t : std::string(), fnRet);
                return;
            }
            case AstNode::Type::AssnMember: {
                if (n.children.size() < 2) break;
                stampNode(n.children[0], "", fnRet);
                stampNode(n.children[1], n.value == "=" ? stampChainType(n.children[0]) : std::string(), fnRet);
                return;
            }
            case AstNode::Type::AssnDeref: {
                if (n.children.size() < 2) break;
                stampNode(n.children[0], "", fnRet);
                const std::string ptr = stampChainType(n.children[0]);
                const bool plain = n.value == "=";
                stampNode(n.children[1],
                          (plain && isPointerType(ptr)) ? pointerPointeeType(ptr) : std::string(), fnRet);
                return;
            }
            default:
                break;
        }
        for (const AstNode& c : n.children) stampNode(c, "", fnRet);
    }

    // Declared type of argument `argIdx` (1-based past the receiver) of a builtin
    // or user method called on a receiver of type `recv`.
    std::string stampMethodArgType(const std::string& recv, const std::string& method, size_t argIdx) const {
        if (recv.empty()) return std::string();
        if (nexaIsSliceType(recv)) {
            const std::string elem = nexaSliceElem(recv);
            if (argIdx == 1 && (method == "push" || method == "has" || method == "contains" ||
                                method == "index_of" || method == "last_index_of" || method == "count")) {
                return elem;
            }
            if (argIdx == 2 && method == "index_of") return "int";
            if (argIdx == 2 && method == "insert") return elem;
            if (argIdx == 1 && method == "join") return "string";
            if (argIdx == 1 && method == "remove") return "int";
            return std::string();
        }
        if (nexaIsMapType(recv)) {
            std::string k, v;
            if (!nexaSplitMapType(recv, k, v)) return std::string();
            if (argIdx == 1 && (method == "has" || method == "remove")) return k;
            return std::string();
        }
        if (isStructDeclType(recv)) {
            const size_t p0 = argIdx - 1;
            auto mit = structMethods_.find(structNameFromDecl(recv));
            auto fit = mit == structMethods_.end() ? decltype(mit->second.find(method))() : mit->second.find(method);
            if (mit == structMethods_.end() || fit == mit->second.end() || fit->second == nullptr) {
                // c.run([]) with run a field holding a closure: its parameter's type
                auto sf = structFields_.find(structNameFromDecl(recv));
                if (sf == structFields_.end()) return std::string();
                auto ft = sf->second.find(method);
                std::vector<std::string> params;
                std::string ret;
                if (ft == sf->second.end() || !nexaSplitFnType(ft->second, params, ret)) return std::string();
                return p0 < params.size() ? params[p0] : std::string();
            }
            const AstNode& fn = *fit->second;
            const size_t p = argIdx - 1;
            return p < fn.paramNames.size() ? canonicalParamType(fn, p) : std::string();
        }
        return std::string();
    }

    // Names of Nexa types mentioned in a type string (struct:, enum:, shape:).
    static void collectTaggedTypeNames(const std::string& t, std::vector<std::string>& out) {
        auto scan = [&](const char* tag, size_t tagLen) {
            for (size_t p = t.find(tag); p != std::string::npos; p = t.find(tag, p + 1)) {
                size_t b = p + tagLen, e = b;
                while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_' || t[e] == '.')) e++;
                if (b < e && !(e < t.size() && t[e] == ':')) out.push_back(t.substr(b, e - b));
            }
        };
        scan("struct:", 7);
        scan("enum:", 5);
        scan("shape:", 6);
    }

    // A public declaration cannot name a priv type: that would open the private
    // name through the public one. A priv field or priv method may still use it.
    void semCheckPrivInPublic() {
        if (privateDeclFile_.empty()) return;
        auto refuse = [&](const AstNode& at, const std::string& typeName, const std::string& where) {
            size_t d = typeName.find('.');
            const std::string shown = (d != std::string::npos && d + 1 < typeName.size())
                ? typeName.substr(d + 1) : typeName;
            semError(at, "'" + shown + "' is private, so it cannot appear in public " + where);
        };
        auto checkType = [&](const std::string& t, const AstNode& at, const std::string& where) {
            if (t.empty()) return;
            std::vector<std::string> names;
            collectTaggedTypeNames(t, names);
            for (const std::string& name : names) {
                if (privateDeclFile_.count(name)) refuse(at, name, where);
            }
        };
        auto checkFnSig = [&](const AstNode& fn, const std::string& where) {
            for (const std::string& pt : fn.paramTypes) checkType(pt, fn, where);
            checkType(fn.fnReturnType, fn, where);
            for (const std::string& b : fn.typeParamBounds) {
                if (!b.empty() && privateDeclFile_.count(b)) refuse(fn, b, where);
            }
        };
        for (const AstNode& n : ast_) {
            if (n.isPrivate) continue;
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                if (!n.receiverType.empty()) continue; // methods checked with their struct
                checkFnSig(n, "'" + n.value + "'");
            } else if (n.type == AstNode::Type::StructDef) {
                for (size_t i = 0; i < n.paramNames.size(); i++) {
                    if (i < n.paramIsPrivate.size() && n.paramIsPrivate[i]) continue;
                    if (i < n.paramTypes.size()) {
                        checkType(n.paramTypes[i], n, "field '" + n.paramNames[i] + "' of " + n.value);
                    }
                }
                for (const AstNode& m : n.children) {
                    if (m.type != AstNode::Type::Function || m.isPrivate) continue;
                    checkFnSig(m, "'" + n.value + "." + m.value + "'");
                }
            } else if (n.type == AstNode::Type::EnumDef) {
                for (const AstNode& v : n.children) {
                    if (v.type != AstNode::Type::EnumVariant) continue;
                    for (const std::string& pt : v.paramTypes) {
                        checkType(pt, n, "variant " + n.value + "." + v.value);
                    }
                }
            } else if (n.type == AstNode::Type::TypeAlias) {
                checkType(n.declType, n, "type " + n.value);
            } else if (n.type == AstNode::Type::ShapeDef) {
                for (const AstNode& m : n.children) {
                    if (m.type != AstNode::Type::Function) continue;
                    checkFnSig(m, "shape " + n.value);
                }
            } else if (n.type == AstNode::Type::Variable) {
                checkType(n.declType, n, "'" + n.value + "'");
            }
        }
    }

    // A type name that is no struct, enum or built-in type. The parser reads any
    // unknown name as a struct -- a C/C++ header's types are written that way --
    // so only a program with no header or inline C++ (see semNameChecks_) can
    // be told the name means nothing. Common names from other languages get the
    // one Nexa uses.
    void semCheckTypeNames() {
        // std/http's types are structs the runtime declares
        std::set<std::string> structs = {"HttpRequest", "HttpResponse", "HttpServer"};
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::StructDef) structs.insert(n.value);
        }
        static const std::map<std::string, std::string> nexaName = {
            {"i8", "char"}, {"i16", "short"}, {"i32", "int"}, {"i64", "long"}, {"int32", "int"}, {"int64", "long"},
            {"u8", "unsigned char"}, {"u16", "unsigned short"}, {"u32", "unsigned int"}, {"u64", "unsigned long"},
            {"uint", "unsigned int"}, {"uint32", "unsigned int"}, {"uint64", "unsigned long"}, {"byte", "unsigned char"},
            {"usize", "size_t"}, {"isize", "long"}, {"f32", "float32"}, {"f64", "float"}, {"double", "float"},
            {"str", "string"}, {"String", "string"}, {"boolean", "bool"}, {"Bool", "bool"}, {"Int", "int"},
        };
        auto check = [&](const std::string& t, const AstNode& at) {
            auto scan = [&](const char* tag, size_t tagLen, bool requireKnownStruct) {
                for (size_t p = t.find(tag); p != std::string::npos; p = t.find(tag, p + 1)) {
                    size_t b = p + tagLen, e = b;
                    while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_' || t[e] == '.')) e++;
                    const std::string name = t.substr(b, e - b);
                    if (name.empty() || (e < t.size() && t[e] == ':')) continue;
                    if (privateDeclFile_.count(name) && !sameFileScope(name, at.srcFile)) {
                        semError(at, privateDeclMessage(name));
                    }
                    if (!requireKnownStruct) continue;
                    if (structs.count(name)) continue;
                    auto it = nexaName.find(name);
                    std::string near;
                    if (it == nexaName.end()) {
                        NexaSuggest s(name);
                        for (const std::string& c : structs) s.consider(c);
                        for (const auto& kv : enumCppNames_) s.consider(kv.first);
                        for (const auto& kv : genericEnums_) s.consider(kv.first);
                        for (const auto& kv : genericStructs_) s.consider(kv.first);
                        for (const auto& kv : shapes_) s.consider(kv.first);
                        s.considerList("int, long, short, char, bool, float, float32, float64, string, void, size_t");
                        near = s.text();
                    }
                    semError(at, "unknown type '" + name + "'" + near +
                                     (it != nexaName.end() ? "; Nexa calls it " + it->second
                                                           : ": no struct, enum or built-in type has that name"));
                }
            };
            scan("struct:", 7, true);
            scan("enum:", 5, false);
            scan("shape:", 6, false);
        };
        std::function<void(const AstNode&)> visit = [&](const AstNode& n) {
            if (n.type == AstNode::Type::Variable) check(n.declType, n);
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                for (const std::string& pt : n.paramTypes) check(pt, n);
                check(n.fnReturnType, n);
            }
            if (n.type == AstNode::Type::ExprStructLit || n.type == AstNode::Type::ExprEnumLit) {
                const std::string base = nexaTypeAppBase(n.value);
                if (privateDeclFile_.count(base) && !sameFileScope(base, n.srcFile)) {
                    semError(n, privateDeclMessage(base));
                }
                if (privateDeclFile_.count(n.value) && !sameFileScope(n.value, n.srcFile)) {
                    semError(n, privateDeclMessage(n.value));
                }
            }
            for (const AstNode& c : n.children) visit(c);
        };
        for (const AstNode& n : ast_) visit(n);
    }

    // A shape names functions. It can be a parameter, and nothing else: not a
    // field, not a let, not a return, not a list of them.
    void semCheckShapePlaces() {
        if (shapes_.empty()) return;
        auto ban = [&](const std::string& t, const AstNode& at) {
            const std::string name = shapeMentioned(t);
            if (!name.empty()) semError(at, name + " names functions, so it is not a value you can store");
        };
        std::function<void(const AstNode&)> visit = [&](const AstNode& n) {
            if (n.type == AstNode::Type::Variable) ban(n.declType, n);
            if (n.type == AstNode::Type::StructDef) {
                for (const std::string& ft : n.paramTypes) ban(ft, n);
            }
            if (n.type == AstNode::Type::Function && !n.receiverType.empty()) {
                for (const std::string& pt : n.paramTypes) {
                    const std::string name = shapeMentioned(pt);
                    if (!name.empty()) {
                        semError(n, "a method takes one struct; write a function to take " + name);
                    }
                }
                ban(n.fnReturnType, n);
            }
            if (n.type == AstNode::Type::Function && n.receiverType.empty()) {
                ban(n.fnReturnType, n);
                for (size_t i = 0; i < n.paramTypes.size(); i++) {
                    const std::string& pt = n.paramTypes[i];
                    if (shapeMentioned(pt).empty()) continue;
                    if (!isShapeFormal(pt)) ban(pt, n);
                    if (i < n.paramHasDefault.size() && n.paramHasDefault[i]) {
                        semError(n, "a shape parameter has no default; the struct is chosen at the call");
                    }
                }
            }
            if (n.type == AstNode::Type::ShapeDef) {
                for (const AstNode& m : n.children) {
                    for (const std::string& pt : m.paramTypes) {
                        if (!shapeMentioned(pt).empty()) semError(m, "a shape's functions take concrete types");
                    }
                    if (!shapeMentioned(m.fnReturnType).empty()) semError(m, "a shape's functions return concrete types");
                }
            }
            for (const AstNode& c : n.children) visit(c);
        };
        for (const AstNode& n : ast_) visit(n);
    }

    static std::string genericTypeSpell(const AstNode& tmpl) {
        std::string s = tmpl.value + "[";
        for (size_t i = 0; i < tmpl.typeParams.size(); i++) {
            if (i) s += ", ";
            s += tmpl.typeParams[i];
        }
        s += "]";
        return s;
    }
    static std::string genericStructSpell(const AstNode& tmpl) { return genericTypeSpell(tmpl); }

    static bool splitAppliedStruct(const std::string& applied, std::string& base,
                                   std::vector<std::string>& args) {
        size_t br = applied.find('[');
        if (br == std::string::npos || applied.empty() || applied.back() != ']') return false;
        base = applied.substr(0, br);
        args.clear();
        int depth = 0;
        size_t start = br + 1;
        for (size_t i = br + 1; i < applied.size(); i++) {
            char c = applied[i];
            if (c == '[') depth++;
            else if (c == ']') {
                if (depth == 0) {
                    if (i > start) args.push_back(applied.substr(start, i - start));
                    return !base.empty() && !args.empty();
                }
                depth--;
            } else if (c == ',' && depth == 0) {
                args.push_back(applied.substr(start, i - start));
                start = i + 1;
            }
        }
        return false;
    }

    // Slot { value: 3 } binds T from the fields. Slot[int] { ... } is already bound.
    std::string inferStructLitApp(const AstNode& lit, const std::map<std::string, std::string>& subst,
                                  std::string& fail) const {
        fail.clear();
        const std::string& written = lit.value;
        size_t br = written.find('[');
        if (br != std::string::npos) {
            std::string t = "struct:" + written;
            if (!subst.empty()) substTypeStr(t, subst);
            if (t.find("typevar:") != std::string::npos) {
                size_t p = t.find("typevar:");
                size_t b = p + 8, e = b;
                while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_')) e++;
                fail = t.substr(b, e - b) + " has no value to take its type from";
                return "";
            }
            return t.substr(7);
        }
        auto git = genericStructs_.find(written);
        if (git == genericStructs_.end()) return written;
        const AstNode& tmpl = *git->second;
        std::map<std::string, std::string> binds;
        for (size_t i = 0; i < lit.paramNames.size(); i++) {
            std::string formal;
            for (size_t f = 0; f < tmpl.paramNames.size(); f++) {
                if (tmpl.paramNames[f] != lit.paramNames[i]) continue;
                formal = (f < tmpl.paramTypes.size() && !tmpl.paramTypes[f].empty()) ? tmpl.paramTypes[f] : "int";
                break;
            }
            if (formal.empty() || formal.find("typevar:") == std::string::npos) continue;
            std::string actual = (i < lit.children.size()) ? inferExprNexaType(lit.children[i]) : std::string("int");
            if (!subst.empty()) substTypeStr(actual, subst);
            if (!unifyType(formal, actual, binds, fail)) {
                if (fail.empty()) fail = lit.paramNames[i] + " is " + formal + " and " + actual;
                return "";
            }
        }
        for (const std::string& p : tmpl.typeParams) {
            if (!binds.count(p)) {
                fail = p + " has no value to take its type from";
                return "";
            }
        }
        std::string app = written + "[";
        for (size_t i = 0; i < tmpl.typeParams.size(); i++) {
            if (i) app += ",";
            app += binds[tmpl.typeParams[i]];
        }
        app += "]";
        return app;
    }

    std::string structLitUseName(const AstNode& e) const {
        if (!structLitApplied_.empty()) {
            auto it = structLitApplied_.find(&e);
            if (it != structLitApplied_.end()) return it->second;
        }
        if (!genericStructs_.empty() && e.value.find('[') == std::string::npos &&
            genericStructs_.count(e.value)) {
            std::string why;
            std::string app = inferStructLitApp(e, {}, why);
            if (app.empty()) throw std::runtime_error(why.empty() ? std::string("Unknown struct type: ") + e.value : why);
            return app;
        }
        return e.value;
    }

    // Slot { value: 3 } for enums: Option.Some { value: 4 } binds T from fields.
    std::string inferEnumLitApp(const AstNode& lit, const std::map<std::string, std::string>& subst,
                                std::string& fail) const {
        fail.clear();
        const std::string& written = lit.value;
        size_t br = written.find('[');
        if (br != std::string::npos) {
            std::string t = "enum:" + written;
            if (!subst.empty()) substTypeStr(t, subst);
            if (t.find("typevar:") != std::string::npos) {
                size_t p = t.find("typevar:");
                size_t b = p + 8, e = b;
                while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_')) e++;
                fail = t.substr(b, e - b) + " has no value to take its type from";
                return "";
            }
            return t.substr(5);
        }
        auto git = genericEnums_.find(written);
        if (git == genericEnums_.end()) return written;
        const AstNode& tmpl = *git->second;
        const AstNode* varNode = nullptr;
        for (const AstNode& c : tmpl.children) {
            if (c.type == AstNode::Type::EnumVariant && c.value == lit.initValue) { varNode = &c; break; }
        }
        std::map<std::string, std::string> binds;
        if (varNode) {
            for (size_t i = 0; i < lit.paramNames.size(); i++) {
                std::string formal;
                for (size_t f = 0; f < varNode->paramNames.size(); f++) {
                    if (varNode->paramNames[f] != lit.paramNames[i]) continue;
                    formal = (f < varNode->paramTypes.size() && !varNode->paramTypes[f].empty())
                                 ? varNode->paramTypes[f] : "int";
                    break;
                }
                if (formal.empty() || formal.find("typevar:") == std::string::npos) continue;
                std::string actual = (i < lit.children.size()) ? inferExprNexaType(lit.children[i]) : std::string("int");
                if (!subst.empty()) substTypeStr(actual, subst);
                if (!unifyType(formal, actual, binds, fail)) {
                    if (fail.empty()) fail = lit.paramNames[i] + " is " + formal + " and " + actual;
                    return "";
                }
            }
        }
        for (const std::string& p : tmpl.typeParams) {
            if (!binds.count(p)) {
                fail = p + " has no value to take its type from";
                return "";
            }
        }
        std::string app = written + "[";
        for (size_t i = 0; i < tmpl.typeParams.size(); i++) {
            if (i) app += ",";
            app += binds[tmpl.typeParams[i]];
        }
        app += "]";
        return app;
    }

    std::string enumLitUseName(const AstNode& e) const {
        if (!enumLitApplied_.empty()) {
            auto it = enumLitApplied_.find(&e);
            if (it != enumLitApplied_.end()) return it->second;
        }
        if (!genericEnums_.empty() && e.value.find('[') == std::string::npos &&
            genericEnums_.count(e.value)) {
            std::string why;
            std::string app = inferEnumLitApp(e, {}, why);
            if (app.empty()) throw std::runtime_error(why.empty() ? std::string("Unknown enum type: ") + e.value : why);
            return app;
        }
        return e.value;
    }

    std::string enumMemberUseName(const AstNode& e) const {
        if (e.children.empty() || e.children[0].type != AstNode::Type::ExprVarRef) return "";
        if (!enumMemberApplied_.empty()) {
            auto it = enumMemberApplied_.find(&e);
            if (it != enumMemberApplied_.end()) return it->second;
        }
        const std::string& base = e.children[0].value;
        if (enumCppNames_.count(base)) return base;
        return "";
    }

    // Turn every Slot[int] / Option[int] the program actually uses into a type.
    // Slot[T] / Option[T] themselves are not emitted. A program that never writes
    // [T] on a struct or enum never calls this.
    void materializeGenericStructs() {
        struct Pending {
            const AstNode* call;
            std::vector<std::string> argT;
        };
        std::vector<Pending> pending;
        std::set<std::string> building;
        std::set<std::string> buildingEnum;
        const AstNode* at = nullptr;

        std::function<void(const std::string&)> ensureApp;
        std::function<void(const std::string&)> ensureEnumApp;
        std::function<void(const std::string&)> noteType;
        std::function<void(const AstNode&, const std::map<std::string, std::string>&, const std::string&)> scanAny;

        noteType = [&](const std::string& t) {
            for (size_t i = 0; i < t.size();) {
                size_t prefix = 0;
                bool isStruct = false, isEnum = false;
                if (t.compare(i, 7, "struct:") == 0) { prefix = 7; isStruct = true; }
                else if (t.compare(i, 5, "enum:") == 0) { prefix = 5; isEnum = true; }
                else { ++i; continue; }
                size_t b = i + prefix, e = b;
                while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_' || t[e] == '.')) e++;
                const std::string base = t.substr(b, e - b);
                if (e < t.size() && t[e] == '[') {
                    int depth = 0;
                    size_t a = e;
                    do {
                        if (t[a] == '[') depth++;
                        else if (t[a] == ']') depth--;
                        a++;
                    } while (depth > 0 && a < t.size());
                    std::string applied = t.substr(b, a - b);
                    if (applied.find("typevar:") == std::string::npos) {
                        if (isStruct) ensureApp(applied);
                        if (isEnum) ensureEnumApp(applied);
                    }
                    i = a;
                    continue;
                }
                if (isStruct) {
                    auto git = genericStructs_.find(base);
                    if (git != genericStructs_.end()) {
                        const AstNode& where = at ? *at : *git->second;
                        semError(where, base + " names a type; write " + genericTypeSpell(*git->second));
                    }
                }
                if (isEnum) {
                    auto git = genericEnums_.find(base);
                    if (git != genericEnums_.end()) {
                        const AstNode& where = at ? *at : *git->second;
                        semError(where, base + " names a type; write " + genericTypeSpell(*git->second));
                    }
                }
                i = e;
            }
        };
        auto noteTypeSub = [&](std::string t, const std::map<std::string, std::string>& subst) {
            if (!subst.empty() && t.find("typevar:") != std::string::npos) substTypeStr(t, subst);
            noteType(t);
        };
        ensureApp = [&](const std::string& applied) {
            if (structCppNames_.count(applied) || !building.insert(applied).second) return;
            std::string base;
            std::vector<std::string> args;
            if (!splitAppliedStruct(applied, base, args)) {
                throw std::runtime_error("Unknown struct type: " + applied);
            }
            auto git = genericStructs_.find(base);
            if (git == genericStructs_.end()) {
                if (!at) throw std::runtime_error(base + " does not name a type");
                semError(*at, base + " does not name a type");
            }
            const AstNode& tmpl = *git->second;
            if (args.size() != tmpl.typeParams.size()) {
                if (!at) {
                    throw std::runtime_error(base + " names " + std::to_string(tmpl.typeParams.size()) +
                                              (tmpl.typeParams.size() == 1 ? " type" : " types"));
                }
                semError(*at, base + " names " + std::to_string(tmpl.typeParams.size()) +
                                  (tmpl.typeParams.size() == 1 ? " type" : " types"));
            }
            for (const std::string& a : args) {
                if (a.find("typevar:") != std::string::npos) {
                    building.erase(applied);
                    return;
                }
            }
            std::map<std::string, std::string> subst;
            for (size_t i = 0; i < tmpl.typeParams.size(); i++) subst[tmpl.typeParams[i]] = args[i];
            AstNode copy = tmpl;
            substTypeTree(copy, subst);
            copy.value = applied;
            copy.typeParams.clear();
            for (AstNode& m : copy.children) {
                if (m.type == AstNode::Type::Function) m.receiverType = "struct:" + applied;
            }
            structInst_.push_back(std::move(copy));
            AstNode& node = structInst_.back();
            for (size_t i = 0; i < node.paramNames.size(); i++) {
                structFields_[applied][node.paramNames[i]] =
                    (i < node.paramTypes.size() && !node.paramTypes[i].empty()) ? node.paramTypes[i] : "int";
                if (i < node.paramHasDefault.size() && node.paramHasDefault[i]) {
                    structFieldDefaults_[applied][node.paramNames[i]] = &node.paramDefaults[i];
                }
            }
            structFieldOrder_[applied] = node.paramNames;
            noteStructPrivMembers(node);
            for (AstNode& m : node.children) {
                if (m.type == AstNode::Type::Function) structMethods_[applied][m.value] = &m;
            }
            structCppNames_[applied] = preserveNames_
                ? cppSafeName(typeFileTag("struct:" + applied))
                : ("__nexa_S" + std::to_string(structId_++));
            for (const std::string& ft : node.paramTypes) noteType(ft);
            for (const AstNode& m : node.children) {
                if (m.type != AstNode::Type::Function) continue;
                for (const std::string& pt : m.paramTypes) noteType(pt);
                noteType(m.fnReturnType);
                scanAny(m, {}, "");
            }
        };
        ensureEnumApp = [&](const std::string& applied) {
            if (enumCppNames_.count(applied) || !buildingEnum.insert(applied).second) return;
            std::string base;
            std::vector<std::string> args;
            if (!splitAppliedStruct(applied, base, args)) {
                throw std::runtime_error("Unknown enum type: " + applied);
            }
            auto git = genericEnums_.find(base);
            if (git == genericEnums_.end()) {
                if (!at) throw std::runtime_error(base + " does not name a type");
                semError(*at, base + " does not name a type");
            }
            const AstNode& tmpl = *git->second;
            if (args.size() != tmpl.typeParams.size()) {
                if (!at) {
                    throw std::runtime_error(base + " names " + std::to_string(tmpl.typeParams.size()) +
                                              (tmpl.typeParams.size() == 1 ? " type" : " types"));
                }
                semError(*at, base + " names " + std::to_string(tmpl.typeParams.size()) +
                                  (tmpl.typeParams.size() == 1 ? " type" : " types"));
            }
            for (const std::string& a : args) {
                if (a.find("typevar:") != std::string::npos) {
                    buildingEnum.erase(applied);
                    return;
                }
            }
            std::map<std::string, std::string> subst;
            for (size_t i = 0; i < tmpl.typeParams.size(); i++) subst[tmpl.typeParams[i]] = args[i];
            AstNode copy = tmpl;
            substTypeTree(copy, subst);
            copy.value = applied;
            copy.typeParams.clear();
            enumInst_.push_back(std::move(copy));
            AstNode& node = enumInst_.back();
            for (const std::string& v : node.paramNames) enumVariants_[applied].insert(v);
            enumOrder_[applied] = node.paramNames;
            for (const AstNode& var : node.children) {
                if (var.type != AstNode::Type::EnumVariant || var.paramNames.empty()) continue;
                auto& fields = enumPayload_[applied][var.value];
                for (size_t i = 0; i < var.paramNames.size(); i++) {
                    std::string ty = (i < var.paramTypes.size() && !var.paramTypes[i].empty()) ? var.paramTypes[i] : "int";
                    fields.push_back(EnumField{var.paramNames[i], std::move(ty)});
                }
            }
            enumFirstVariant_[applied] = node.paramNames[0];
            enumCppNames_[applied] = preserveNames_
                ? cppSafeName(typeFileTag("enum:" + applied))
                : ("__nexa_E" + std::to_string(enumId_++));
            for (const AstNode& var : node.children) {
                if (var.type != AstNode::Type::EnumVariant) continue;
                for (const std::string& ft : var.paramTypes) noteType(ft);
            }
        };
        auto namedTypeParam = [&](const std::string& name) {
            for (const AstNode& n : ast_) {
                if (n.type == AstNode::Type::Function && n.value == name && fnHasTypeParams(n)) return true;
            }
            return false;
        };
        scanAny = [&](const AstNode& n, const std::map<std::string, std::string>& subst, const std::string& want) {
            const AstNode* saved = at;
            at = &n;
            if (n.type == AstNode::Type::Function && fnHasTypeParams(n) && subst.empty()) {
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::StructDef && !n.typeParams.empty() && subst.empty()) {
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::EnumDef && !n.typeParams.empty() && subst.empty()) {
                at = saved;
                return;
            }
            // The alias was expanded at parse time. The node is only a name.
            if (n.type == AstNode::Type::TypeAlias) {
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                nexaDeclStack_.push_back({});
                if (n.type == AstNode::Type::MainFunction) {
                    for (const std::string& p : n.paramNames) {
                        if (!nexaDeclStack_.empty()) nexaDeclStack_.back()[p] = "[]string";
                    }
                } else {
                    for (size_t i = 0; i < n.paramNames.size(); i++) {
                        std::string t = canonicalParamType(n, i);
                        if (!subst.empty()) substTypeStr(t, subst);
                        noteType(t);
                        if (!nexaDeclStack_.empty()) nexaDeclStack_.back()[n.paramNames[i]] = t;
                    }
                    if (!n.receiverType.empty()) {
                        std::string r = n.receiverType;
                        if (!subst.empty()) substTypeStr(r, subst);
                        noteType(r);
                        if (!nexaDeclStack_.empty()) nexaDeclStack_.back()["self"] = r;
                    }
                    noteTypeSub(n.fnReturnType, subst);
                }
                std::string retWant = n.fnReturnType;
                if (!subst.empty() && retWant.find("typevar:") != std::string::npos) substTypeStr(retWant, subst);
                for (const AstNode& c : n.children) scanAny(c, subst, retWant);
                nexaDeclStack_.pop_back();
                at = saved;
                return;
            }
            // The loop's names and a match arm's names have their types here too, so
            // Some(it) in for (it in items) is an Option of an Item, not of an int.
            if (n.type == AstNode::Type::ForIn) {
                if (!n.children.empty()) scanAny(n.children[0], subst, "");
                std::string collT = n.children.empty() ? std::string() : inferExprNexaType(n.children[0]);
                if (!subst.empty() && collT.find("typevar:") != std::string::npos) substTypeStr(collT, subst);
                std::string keyT = "int", valT = "int";
                if (nexaIsSliceType(collT)) keyT = nexaSliceElem(collT);
                else if (nexaIsMapType(collT)) nexaSplitMapType(collT, keyT, valT);
                else if (collT == "string") keyT = "string";
                nexaDeclStack_.push_back({});
                nexaDeclStack_.back()[n.value] = keyT;
                if (!n.initValue.empty()) nexaDeclStack_.back()[n.initValue] = valT;
                for (size_t i = 1; i < n.children.size(); i++) scanAny(n.children[i], subst, want);
                nexaDeclStack_.pop_back();
                at = saved;
                return;
            }
            if ((n.type == AstNode::Type::MatchExpr || n.type == AstNode::Type::ExprMatch) && !n.children.empty()) {
                scanAny(n.children[0], subst, "");
                const MatchScrut ms = matchScrut(n);
                for (size_t i = 1; i < n.children.size(); i++) {
                    const AstNode& arm = n.children[i];
                    openMatchArm(ms, arm);
                    for (const AstNode& d : arm.paramDefaults) scanAny(d, subst, "");
                    for (const AstNode& c : arm.children) scanAny(c, subst, want);
                    closeMatchArm(ms, arm);
                }
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::Block || n.type == AstNode::Type::SwitchCase || n.type == AstNode::Type::MatchArm) {
                nexaDeclStack_.push_back({});
                for (const AstNode& d : n.paramDefaults) scanAny(d, subst, "");  // a match arm's values and guard
                for (const AstNode& c : n.children) scanAny(c, subst, want);
                nexaDeclStack_.pop_back();
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::Variable) {
                std::string t = n.declType;
                if (!subst.empty() && t.find("typevar:") != std::string::npos) substTypeStr(t, subst);
                for (const AstNode& c : n.children) scanAny(c, subst, t);
                if (t.empty()) t = n.children.empty() ? std::string("int") : inferExprNexaType(n.children[0]);
                noteType(t);
                if (!nexaDeclStack_.empty()) nexaDeclStack_.back()[n.value] = t.empty() ? std::string("int") : t;
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::ExprStructLit) {
                for (const AstNode& c : n.children) scanAny(c, subst, "");
                std::string why;
                std::string app = inferStructLitApp(n, subst, why);
                if (app.empty()) semError(n, why.empty() ? "Unknown struct type: " + n.value : why);
                if (subst.empty() && app.find('[') != std::string::npos) structLitApplied_[&n] = app;
                if (app.find('[') != std::string::npos && app.find("typevar:") == std::string::npos) ensureApp(app);
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::ExprEnumLit) {
                for (const AstNode& c : n.children) scanAny(c, subst, "");
                std::string why;
                std::string app = inferEnumLitApp(n, subst, why);
                if (app.empty()) semError(n, why.empty() ? "Unknown enum type: " + n.value : why);
                if (subst.empty() && app.find('[') != std::string::npos) enumLitApplied_[&n] = app;
                if (app.find('[') != std::string::npos && app.find("typevar:") == std::string::npos) ensureEnumApp(app);
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::ExprMember && !n.children.empty() &&
                n.children[0].type == AstNode::Type::ExprVarRef) {
                scanAny(n.children[0], subst, "");
                const std::string& base = n.children[0].value;
                if (base.find('[') != std::string::npos) {
                    // Option[int].None
                    if (base.find("typevar:") == std::string::npos &&
                        (genericEnums_.count(nexaTypeAppBase(base)) || enumCppNames_.count(base))) {
                        ensureEnumApp(base);
                        if (subst.empty()) enumMemberApplied_[&n] = base;
                    }
                } else if (genericEnums_.count(base)) {
                    // Option.None beside let a: Option[int]
                    std::string w = want;
                    if (!subst.empty() && w.find("typevar:") != std::string::npos) substTypeStr(w, subst);
                    if (isEnumDeclType(w)) {
                        const std::string en = enumNameFromDecl(w);
                        if (nexaTypeAppBase(en) == base && en.find('[') != std::string::npos &&
                            en.find("typevar:") == std::string::npos) {
                            ensureEnumApp(en);
                            if (subst.empty()) enumMemberApplied_[&n] = en;
                        }
                    }
                }
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::FnCall && n.initValue == "." && !n.children.empty() &&
                (n.value == "get" || n.value == "first" || n.value == "last" || n.value == "find") &&
                [&]() {
                    std::string rt = inferExprNexaType(n.children[0]);
                    if (isPointerType(rt)) rt = pointerPointeeType(rt);
                    return n.value == "get" ? nexaIsMapType(rt) : nexaIsSliceType(rt);
                }()) {
                // m.get(k) / xs.first() / xs.last(): the Option they answer is a type to make.
                for (const AstNode& c : n.children) scanAny(c, subst, "");
                std::string t = inferExprNexaType(n);
                if (!subst.empty() && t.find("typevar:") != std::string::npos) substTypeStr(t, subst);
                if (isEnumDeclType(t) && t.find("typevar:") == std::string::npos &&
                    nexaTypeAppBase(enumNameFromDecl(t)) == "Option") {
                    ensureEnumApp(enumNameFromDecl(t));
                }
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::FnCall && n.initValue != "." && n.initValue != "->") {
                for (size_t i = 0; i < n.children.size(); i++) {
                    std::string formal = stampParamType(n.value, i);
                    if (!subst.empty() && formal.find("typevar:") != std::string::npos) substTypeStr(formal, subst);
                    scanAny(n.children[i], subst, formal);
                }
                if (namedTypeParam(n.value)) {
                    Pending p;
                    p.call = &n;
                    for (const AstNode& c : n.children) {
                        std::string t = inferExprNexaType(c);
                        if (!subst.empty() && t.find("typevar:") != std::string::npos) substTypeStr(t, subst);
                        p.argT.push_back(std::move(t));
                    }
                    pending.push_back(std::move(p));
                }
                at = saved;
                return;
            }
            if (n.type == AstNode::Type::Return) {
                for (const AstNode& c : n.children) scanAny(c, subst, want);
                at = saved;
                return;
            }
            noteTypeSub(n.declType, subst);
            noteTypeSub(n.fnReturnType, subst);
            noteTypeSub(n.receiverType, subst);
            for (const std::string& pt : n.paramTypes) noteTypeSub(pt, subst);
            for (const AstNode& c : n.children) scanAny(c, subst, want);
            for (const AstNode& d : n.paramDefaults) scanAny(d, subst, "");
            at = saved;
        };

        // Overloads are known before the walk so a call's parameter type can
        // fill Option.None (show(Option.None) when show takes Option[int]).
        buildFnOverloadTableAndInitGlobalNexaDecl();
        nexaDeclStack_.clear();
        nexaDeclStack_.push_back(globalNexaDecl_);
        for (const AstNode& n : ast_) scanAny(n, {}, "");
        nexaDeclStack_.clear();
        nexaDeclStack_.push_back(globalNexaDecl_);

        std::set<std::pair<const AstNode*, std::string>> seenCall;
        std::map<const AstNode*, std::set<std::string>> seenSpec;
        for (size_t pi = 0; pi < pending.size(); pi++) {
            const Pending& p = pending[pi];
            std::string joined;
            for (const std::string& t : p.argT) { joined += t; joined.push_back('\n'); }
            if (!seenCall.insert({p.call, joined}).second) continue;
            size_t slot = 0;
            try {
                slot = resolveOverload(p.call->value, p.argT, p.call->srcFile);
            } catch (const std::runtime_error& ex) {
                semError(*p.call, ex.what());
            }
            const AstNode& fn = ast_[fnOverloadSlots_[slot].astIndex];
            if (!fnHasTypeParams(fn)) continue;
            std::map<std::string, std::string> subst;
            std::string why;
            if (!unifyFn(fn, p.argT, subst, why)) semError(*p.call, why);
            std::string sk;
            for (const auto& kv : subst) sk += kv.first + "=" + kv.second + "\n";
            if (!seenSpec[ &fn ].insert(sk).second) continue;
            at = p.call;
            for (size_t i = 0; i < fn.paramNames.size(); i++) noteTypeSub(canonicalParamType(fn, i), subst);
            noteTypeSub(fn.fnReturnType, subst);
            scanAny(fn, subst, "");
        }
        nexaDeclStack_.clear();
        at = nullptr;
    }

    // A type name is chosen by the arguments. It has no default, and it is
    // not also a shape. A program that names no type never enters here.
    void semCheckTypeParams() {
        bool any = false;
        for (const AstNode& n : ast_) {
            if (fnHasTypeParams(n)) { any = true; break; }
        }
        if (!any) return;
        for (const AstNode& n : ast_) {
            if (!fnHasTypeParams(n)) continue;
            if (fnHasShapeParams(n)) {
                semError(n, "'" + n.value + "' names a type and a shape");
            }
            for (size_t i = 0; i < n.paramTypes.size(); i++) {
                if (n.paramTypes[i].find("typevar:") == std::string::npos) continue;
                if (i < n.paramHasDefault.size() && n.paramHasDefault[i]) {
                    semError(n, "a type parameter has no default; the type is chosen at the call");
                }
            }
        }
    }

    void checkSemantics() {
        semNameChecks_ = !modules_.hasInlineCpp();
        if (semNameChecks_) {
            for (const AstNode& n : ast_) {
                if (n.type == AstNode::Type::CppHeaderInclude || n.type == AstNode::Type::InlineCpp) {
                    semNameChecks_ = false;
                    break;
                }
            }
        }
        semLoc_ = nullptr;
        semLoopDepth_ = 0;
        semSwitchDepth_ = 0;
        if (semNameChecks_) semCheckTypeNames();
        semCheckShapePlaces();
        semCheckPrivInPublic();
        semLooseNames_.clear();
        for (const AstNode& n : ast_) semNoteLooseNames(n);

        std::set<std::string> seenGlobals;
        for (const AstNode& n : ast_) {
            if (n.type != AstNode::Type::Variable) continue;
            if (!seenGlobals.insert(n.value).second) {
                semError(n, "Redeclaration of '" + n.value + "' in the same scope");
            }
        }

        nexaDeclStack_.clear();
        nexaDeclStack_.push_back(globalNexaDecl_);
        for (const AstNode& n : ast_) {
            if (n.type != AstNode::Type::Variable) continue;
            semNoteLoc(n);
            for (const AstNode& c : n.children) semExpr(c);
            if (n.declType.empty() && !n.children.empty() && n.children.back().type == AstNode::Type::FnCall &&
                n.children.back().value == "map" && n.children.back().children.size() == 2 &&
                n.children.back().children[1].type == AstNode::Type::ExprLambda) {
                // let up = names.map(fn (s) { ... }): typed before the literal was filled in.
                const std::string t = inferExprNexaType(n.children.back());
                globalNexaDecl_[n.value] = t;
                nexaDeclStack_.front()[n.value] = t;
            }
            semCheckVariableInit(n);
        }
        for (const AstNode& n : ast_) {
            if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction) {
                semFunction(n);
            } else if (n.type == AstNode::Type::StructDef) {
                if (!n.typeParams.empty()) continue;
                for (const AstNode& m : n.children) {
                    if (m.type == AstNode::Type::Function) semFunction(m);
                }
            }
        }
        for (const AstNode& n : structInst_) {
            for (const AstNode& m : n.children) {
                if (m.type == AstNode::Type::Function) semFunction(m);
            }
        }
        nexaDeclStack_.clear();
        semLoc_ = nullptr;
    }

    mutable const AstNode* semLoc_ = nullptr;  // nearest node that carries a source location
    // While semFunction runs: type param name -> shape bound (T: Drawable).
    mutable std::map<std::string, std::string> semTypeParamBound_;
    int semLoopDepth_ = 0;
    int semSwitchDepth_ = 0;
    bool semNameChecks_ = true;

    void semNoteLoc(const AstNode& n) const {
        if (n.line != 0) semLoc_ = &n;
    }

    [[noreturn]] void semError(const AstNode& at, const std::string& msg) const {
        const AstNode* loc = (at.line != 0) ? &at : semLoc_;
        std::string full;
        if (loc && !loc->srcFile.empty()) full += loc->srcFile + ": ";
        full += msg;
        if (loc && loc->line != 0) full += " at line " + std::to_string(loc->line);
        throw std::runtime_error(full);
    }

    void semDeclare(const std::string& name, const std::string& type) {
        if (name.empty() || nexaDeclStack_.empty()) return;
        nexaDeclStack_.back()[name] = type.empty() ? std::string("int") : type;
    }

    void semFunction(const AstNode& fn) {
        if (fn.isExtern) return;
        nexaDeclStack_.push_back({});
        auto savedBounds = semTypeParamBound_;
        semTypeParamBound_.clear();
        for (size_t i = 0; i < fn.typeParams.size(); i++) {
            if (i < fn.typeParamBounds.size() && !fn.typeParamBounds[i].empty()) {
                semTypeParamBound_[fn.typeParams[i]] = fn.typeParamBounds[i];
            }
        }
        if (fn.type == AstNode::Type::MainFunction) {
            // fn main(argv) receives the command line as []string.
            for (const std::string& p : fn.paramNames) semDeclare(p, "[]string");
        } else {
            for (size_t i = 0; i < fn.paramNames.size(); i++) {
                semDeclare(fn.paramNames[i], canonicalParamType(fn, i));
            }
        }
        if (!fn.receiverType.empty()) semDeclare("self", fn.receiverType);
        for (const AstNode& d : fn.paramDefaults) semExpr(d);
        for (size_t i = 0; i < fn.paramDefaults.size() && i < fn.paramNames.size(); i++) {
            if (i < fn.paramHasDefault.size() && fn.paramHasDefault[i] && fn.type != AstNode::Type::MainFunction) {
                semCheckIntLiteralFits(fn.paramDefaults[i], canonicalParamType(fn, i), "the default of '" + fn.paramNames[i] + "'");
            }
        }
        const std::string savedRet = semFnRet_;
        semFnRet_ = (fn.type == AstNode::Type::MainFunction || fnHasTypeParams(fn)) ? std::string() : fn.fnReturnType;

        const int savedLoop = semLoopDepth_;
        const int savedSwitch = semSwitchDepth_;
        semLoopDepth_ = 0;
        semSwitchDepth_ = 0;
        semBlock(fn.children);
        semLoopDepth_ = savedLoop;
        semSwitchDepth_ = savedSwitch;
        semFnRet_ = savedRet;
        nexaDeclStack_.pop_back();
        semTypeParamBound_ = std::move(savedBounds);
    }
    std::string semFnRet_;  // the return type of the function being checked, for its returns

    // A type NexaC defines, as opposed to one a C/C++ header or inline_cpp brings in.
    bool semIsNexaType(const std::string& t) const {
        if (t.empty()) return false;
        if (isPointerType(t)) return semIsNexaType(pointerPointeeType(t));
        return nexaIsNumericIntType(t) || nexaIsFloatType(t) || t == "double" || t == "bool" || t == "char" ||
               t == "string" || t == "void" || t == "json" ||
               (isStructDeclType(t) && structCppNames_.count(structNameFromDecl(t))) ||
               t.rfind("enum:", 0) == 0 || t.rfind("fn(", 0) == 0 || nexaIsSliceType(t) ||
               nexaIsMapType(t) || nexaIsResultType(t);
    }

    // Whether NexaC can be wrong about this expression's type: it reaches something
    // it cannot see into -- a C/C++ header's function, variable or type, a method on
    // a C++ object, inline C++ -- whose type it only guesses (as int).
    bool semMaybeForeign(const AstNode& e) const {
        switch (e.type) {
            case AstNode::Type::InlineCpp:
                return true;
            case AstNode::Type::ExprVarRef: {
                const std::string decl = lookupNexaDecl(e.value);
                if (!decl.empty()) return !semIsNexaType(decl);
                if (enumCppNames_.count(e.value)) return false;
                for (const auto& slot : fnOverloadSlots_) {
                    if (slot.name == e.value) return false;
                }
                return true;
            }
            case AstNode::Type::FnCall: {
                if (e.initValue.empty()) {
                    bool nexaFn = e.value.find("::") == std::string::npos &&
                                  !lookupNexaDecl(e.value).empty();
                    for (const auto& slot : fnOverloadSlots_) {
                        if (slot.name == e.value) nexaFn = true;
                    }
                    if (!nexaFn) return true;
                } else if (e.initValue == "." || e.initValue == "->") {
                    if (e.children.empty()) return true;
                    if (!semIsNexaType(inferExprNexaType(e.children[0]))) return true;
                }
                break;
            }
            default:
                break;
        }
        for (const AstNode& c : e.children) {
            if (semMaybeForeign(c)) return true;
        }
        return false;
    }

    // inline_asm!: every operand a variable in scope that a register can hold, and every
    // {name} in the text one of the operands. Each operand's type is kept with its kind
    // (paramTypes "out:int") for the emitter, which picks its register class from it.
    std::string semAsmDialect_;
    void semCheckInlineAsm(const AstNode& s) {
        AstNode& n = const_cast<AstNode&>(s);
        if (!semAsmDialect_.empty() && semAsmDialect_ != n.declType) {
            semError(s, "this program writes inline_asm! in both Intel and AT&T syntax; a C++ file is read in "
                        "one, so write every block in the same one");
        }
        semAsmDialect_ = n.declType;
        for (size_t i = 0; i < n.paramNames.size(); ++i) {
            const std::string& name = n.paramNames[i];
            std::string kind = n.paramTypes[i];
            const size_t colon = kind.find(':');
            if (colon != std::string::npos) kind.resize(colon);
            std::string t = lookupNexaDecl(name);
            if (t.empty()) {
                semError(s, "inline_asm! names '" + name + "', which is not a variable here" +
                                nameSuggestion(name, s.srcFile, true));
            }
            std::string reg, ref;
            if (!asmOperandClass(t, reg, ref)) {
                semError(s, "inline_asm! operand '" + name + "' is a " + semTypeLabel(t) +
                                "; a register holds a number, a char, a bool or a pointer (pass &" + name +
                                " or a pointer to its data)");
            }
            n.paramTypes[i] = kind + ":" + (isPointerType(t) ? std::string("long") : t);
        }
        for (const std::string& w : asmBraceNames(n.value)) {
            bool operand = false;
            for (const std::string& p : n.paramNames) operand = operand || p == w;
            if (!operand && !lookupNexaDecl(w).empty()) {
                semError(s, "inline_asm! writes {" + w + "}, but " + w + " is not one of its operands: add in " +
                                w + ", out " + w + " or inout " + w);
            }
        }
    }

    void semBlock(const std::vector<AstNode>& stmts) {
        nexaDeclStack_.push_back({});
        for (const AstNode& s : stmts) semStmt(s);
        nexaDeclStack_.pop_back();
    }

    void semStmt(const AstNode& s) {
        semNoteLoc(s);
        switch (s.type) {
            case AstNode::Type::Variable: {
                if (!nexaDeclStack_.empty() && nexaDeclStack_.back().count(s.value)) {
                    semError(s, "Redeclaration of '" + s.value + "' in the same scope");
                }
                // The initializer is checked before the name is bound, so
                // `let x = x;` reports the outer x (or an undefined name).
                const bool initWasStrMethod =
                    !s.children.empty() && s.children.back().type == AstNode::Type::StrMethod;
                for (const AstNode& c : s.children) semExpr(c);
                if (initWasStrMethod && s.children.back().type == AstNode::Type::FnCall) {
                    semRetypeLetFromMethod(s);
                } else if (s.declType.empty() && !s.children.empty() &&
                           (s.typeFromFields || s.children.back().type == AstNode::Type::ExprEnumLit)) {
                    semTypeLetFromFields(s);
                }
                semCheckVariableInit(s);
                if (!s.declType.empty() && !s.isFixedArray && s.children.size() == 1) {
                    semCheckIntLiteralFits(s.children[0], s.declType, "'" + s.value + "'");
                }
                semDeclare(s.value, nexaDeclFromVariableAst(s));
                break;
            }
            case AstNode::Type::LetDestructure: {
                if (s.children.empty()) semError(s, "Expected a value after '='");
                for (const AstNode& c : s.children) semExpr(c);
                const std::string rhsT = inferExprNexaType(s.children[0]);
                std::string sn = s.value;
                size_t br = sn.find('[');
                if (br != std::string::npos) sn = sn.substr(0, br);
                if (!isStructDeclType(rhsT) || structNameFromDecl(rhsT) != sn) {
                    if (isStructDeclType(rhsT)) {
                        semError(s, "this is a " + structNameFromDecl(rhsT) + ", not a " + sn);
                    }
                    semError(s, "let " + sn + " { ... } expects a " + sn);
                }
                const std::string applied = structNameFromDecl(rhsT);
                auto fields = structFields_.find(applied);
                if (fields == structFields_.end()) {
                    semError(s, "Unknown struct type: " + applied);
                }
                for (const std::string& f : s.paramNames) {
                    if (!fields->second.count(f)) {
                        semError(s, "Struct '" + applied + "' has no field '" + f + "'");
                    }
                    semCheckStructMemberPriv(s, applied, f);
                    if (!nexaDeclStack_.empty() && nexaDeclStack_.back().count(f)) {
                        semError(s, "Redeclaration of '" + f + "' in the same scope");
                    }
                    semDeclare(f, fields->second.at(f));
                }
                break;
            }
            case AstNode::Type::Block:
                semBlock(s.children);
                break;
            case AstNode::Type::IfElse: {
                if (!s.children.empty()) semExpr(s.children[0]);
                if (s.children.size() > 1) semBlock(s.children[1].children);
                if (s.children.size() > 2) {
                    const AstNode& tail = s.children[2];
                    if (tail.type == AstNode::Type::IfElse) semStmt(tail);
                    else semBlock(tail.children);
                }
                break;
            }
            case AstNode::Type::While: {
                if (!s.children.empty()) semExpr(s.children[0]);
                semLoopDepth_++;
                if (s.children.size() > 1) semBlock(s.children[1].children);
                semLoopDepth_--;
                break;
            }
            case AstNode::Type::For: {
                if (!s.children.empty()) semExpr(s.children[0]);
                std::string loopT = "int";
                if (forIsRange(s)) {
                    semExpr(s.children[2]);
                    std::string why;
                    loopT = forRangeType(s, &why);
                    if (loopT.empty()) semError(s.children[0], why);
                    if (const AstNode* step = forRangeStep(s)) {
                        semExpr(*step);
                        const std::string tst = inferExprNexaType(*step);
                        long long sv = 0;
                        if (!nexaIsIntegerType(tst) || tst == "char" || tst == "unsigned char" || tst == "bool") {
                            semError(*step, "a range loop's step is an int, how far each turn moves, and this is " +
                                withArticle(nexaTypeForMessage(tst)));
                        } else if (forStepLiteral(*step, sv) && sv == 0) {
                            semError(*step, "a range loop's step cannot be 0: the loop would never move. "
                                "Count up with a step above 0 and down with one below (10..1 step -1)");
                        }
                    }
                    const AstNode& st = s.children[0];
                    if ((loopT == "size_t" || loopT.rfind("unsigned", 0) == 0) && exprIsIntLiteral(st) &&
                        (st.type == AstNode::Type::ExprSub || (!st.value.empty() && st.value[0] == '-'))) {
                        semError(s.children[0], "this range loop counts in " + nexaTypeForMessage(loopT) +
                            ", which is never below 0, so it cannot start at a negative number");
                    }
                }
                nexaDeclStack_.push_back({});
                semDeclare(s.value, loopT);
                semLoopDepth_++;
                if (s.children.size() > 1) semBlock(s.children[1].children);
                semLoopDepth_--;
                nexaDeclStack_.pop_back();
                break;
            }
            case AstNode::Type::ForIn: {
                if (!s.children.empty()) semExpr(s.children[0]);
                std::string collT = s.children.empty() ? std::string() : inferExprNexaType(s.children[0]);
                std::string keyT = "int";
                std::string valT = "int";
                if (nexaIsSliceType(collT)) {
                    keyT = nexaSliceElem(collT);
                } else if (nexaIsMapType(collT)) {
                    nexaSplitMapType(collT, keyT, valT);
                } else if (collT == "string") {
                    keyT = "string";
                }
                nexaDeclStack_.push_back({});
                semDeclare(s.value, keyT);
                if (!s.initValue.empty()) semDeclare(s.initValue, valT);
                semLoopDepth_++;
                if (s.children.size() > 1) semBlock(s.children[1].children);
                semLoopDepth_--;
                nexaDeclStack_.pop_back();
                break;
            }
            case AstNode::Type::Switch: {
                if (!s.children.empty()) semExpr(s.children[0]);
                semSwitchDepth_++;
                {
                    std::string scrut;
                    std::string scrutEn;
                    if (!s.children.empty()) {
                        std::string t = inferExprNexaType(s.children[0]);
                        if (s.children[0].type == AstNode::Type::ExprVarRef) {
                            scrut = s.children[0].value;
                            const std::string d = lookupNexaDecl(scrut);
                            if (!d.empty()) t = d;
                        }
                        if (isEnumDeclType(t) && enumHasPayload(enumNameFromDecl(t))) scrutEn = enumNameFromDecl(t);
                    }
                    for (size_t i = 1; i < s.children.size(); i++) {
                        if (s.children[i].type != AstNode::Type::SwitchCase) continue;
                        const AstNode& c = s.children[i];
                        const bool bind = c.caseIsEnum && !scrutEn.empty() &&
                            (c.value == scrutEn || nexaTypeAppBase(c.value) == nexaTypeAppBase(scrutEn));
                        nexaDeclStack_.push_back({});
                        if (bind) {
                            payloadSem_.push_back(PayloadFrame{scrut, "", scrutEn, c.initValue});
                            for (const EnumField& f : enumPayloadFields(scrutEn, c.initValue)) semDeclare(f.name, f.type);
                        }
                        for (const AstNode& st : c.children) semStmt(st);
                        if (bind) payloadSem_.pop_back();
                        nexaDeclStack_.pop_back();
                    }
                }
                semSwitchDepth_--;
                break;
            }
            case AstNode::Type::MatchExpr: {
                if (!s.children.empty()) semExpr(s.children[0]);
                const MatchScrut ms = matchScrut(s);
                semCheckMatchArms(s, ms);
                for (size_t i = 1; i < s.children.size(); i++) {
                    if (s.children[i].type != AstNode::Type::MatchArm) continue;
                    const AstNode& arm = s.children[i];
                    // In an arm the scrutinee is that variant: s.radius reads, as in a case.
                    openMatchArm(ms, arm);
                    semMatchGuard(arm);
                    for (const AstNode& st : arm.children) semStmt(st);
                    closeMatchArm(ms, arm);
                }
                break;
            }
            case AstNode::Type::TryCatch: {
                if (!s.children.empty()) semBlock(s.children[0].children);
                nexaDeclStack_.push_back({});
                if (!s.value.empty()) semDeclare(s.value, "string");  // catch binds the message
                if (s.children.size() > 1) semBlock(s.children[1].children);
                nexaDeclStack_.pop_back();
                break;
            }
            case AstNode::Type::Break:
                if (semLoopDepth_ == 0 && semSwitchDepth_ == 0) {
                    semError(s, "'break' outside of a loop or switch");
                }
                break;
            case AstNode::Type::Continue:
                if (semLoopDepth_ == 0) {
                    semError(s, "'continue' outside of a loop");
                }
                break;
            case AstNode::Type::Label:
            case AstNode::Type::Goto:
            case AstNode::Type::InlineCpp:
                break;
            case AstNode::Type::InlineAsm:
                semCheckInlineAsm(s);
                break;
            // Assignment forms name their target in `value` rather than through an
            // ExprVarRef child, so the target has to be checked explicitly.
            case AstNode::Type::Assignment:
            case AstNode::Type::AssnAdd:
            case AstNode::Type::AssnSub:
            case AstNode::Type::AssnMul:
            case AstNode::Type::AssnDiv:
            case AstNode::Type::AssnMod:
            case AstNode::Type::AssnBitAnd:
            case AstNode::Type::AssnBitOr:
            case AstNode::Type::AssnBitXor:
            case AstNode::Type::AssnShl:
            case AstNode::Type::AssnShr:
            case AstNode::Type::AssnIndex:
            case AstNode::Type::IncPost:
            case AstNode::Type::DecPost:
                semCheckNameUse(s, s.value);
                for (const AstNode& c : s.children) semExpr(c);
                if (s.type == AstNode::Type::Assignment && s.children.size() == 1) {
                    semCheckIntLiteralFits(s.children[0], lookupNexaDecl(s.value), "'" + s.value + "'");
                    semCheckAssignValue(s);
                }
                break;
            case AstNode::Type::IoPrint:
            case AstNode::Type::IoPrintln:
                // Slices and maps print as [1, 2] and {"a": 1}; a struct has no
                // form of its own to print in.
                for (const AstNode& c : s.children) {
                    semExpr(c);
                    const std::string why = semNoPrintedForm(inferExprNexaType(c));
                    if (!why.empty()) semError(c, why);
                }
                break;
            // What a catch receives is the thrown string; anything else arrives as "".
            // "int" is also what an expression NexaC cannot see into infers as (a
            // call into a C/C++ header), so such an expression is let through.
            case AstNode::Type::Throw: {
                for (const AstNode& c : s.children) semExpr(c);
                if (s.children.empty()) break;
                const std::string t = inferExprNexaType(s.children[0]);
                if (t.empty() || t == "string" || semMaybeForeign(s.children[0])) break;
                std::string shown = t;
                if (isStructDeclType(t)) shown = structNameFromDecl(t);
                else if (t.rfind("enum:", 0) == 0) shown = "enum " + t.substr(5);
                semError(s, "throw takes a string, and this is " + shown +
                            " -- a catch would receive \"\". Throw text instead: throw \"...\" + value;");
                break;
            }
            default:
                semExpr(s);
                if (s.type == AstNode::Type::Return && semLambdaRets_.empty() && s.children.size() == 1) {
                    semCheckIntLiteralFits(s.children[0], semFnRet_, "the return value");
                }
                if (s.type == AstNode::Type::Return && !semLambdaRets_.empty() && semLambdaRets_.back()) {
                    semLambdaRets_.back()->push_back(s.children.empty() ? std::string("void")
                                                                        : inferExprNexaType(s.children[0]));
                }
                break;
        }
    }

    // A `.name(...)` the parser read as a string method, by its name alone. On a
    // struct that has a method of that name it is that method: the node becomes the
    // ordinary method call it would have been under any other name. The tree is the
    // parser's, owned by the caller, and not a const object; only its kind changes,
    // so every fact already keyed by this node or its children still applies.
    void semResolveStrMethod(const AstNode& e) {
        if (e.children.empty()) return;
        std::string recv = inferExprNexaType(e.children[0]);
        if (isPointerType(recv)) recv = pointerPointeeType(recv);
        if (isTypeVar(recv)) {
            auto bit = semTypeParamBound_.find(typeVarName(recv));
            if (bit != semTypeParamBound_.end()) recv = "shape:" + bit->second;
        }
        if (!shapes_.empty() && isShapeType(recv)) {
            AstNode& n = const_cast<AstNode&>(e);
            n.type = AstNode::Type::FnCall;
            n.initValue = ".";
            return;
        }
        if (!isStructDeclType(recv)) return;
        auto mit = structMethods_.find(structNameFromDecl(recv));
        if (mit == structMethods_.end() || mit->second.find(e.value) == mit->second.end()) return;
        AstNode& n = const_cast<AstNode&>(e);
        n.type = AstNode::Type::FnCall;
        n.initValue = ".";
    }

    // `let x = t.split(1, 2)` where t's struct has a split of its own. The parser
    // typed the let from the string method's result ([]string for split, bool for
    // contains, ...) before anything knew t was a struct; the method's declared
    // return type is the truth, applied the way an explicit `let x: T` is.
    void semRetypeLetFromMethod(const AstNode& v) {
        if (!v.declType.empty() &&
            !(v.declType == "[]string" && (v.children.back().value == "split" || v.children.back().value == "tokens"))) {
            return;
        }
        const std::string t = inferExprNexaType(v.children.back());
        if (t.empty()) return;
        AstNode& n = const_cast<AstNode&>(v);
        n.declType = t;
        const bool structOrEnum = isStructDeclType(t) || isEnumDeclType(t);
        n.initIsInt = !structOrEnum && nexaIsNumericIntType(t);
        n.initIsBool = (t == "bool");
        n.initIsFloat = nexaIsFloatType(t);
        n.initIsChar = (t == "char");
        n.initFromArray = nexaIsSliceType(t);
    }

    // `let n = p.x * 2` with no type written. Every field read in the value must
    // be one the struct declarations name (or an enum's variant, Colour.Red);
    // then the value's type is known, and the variable gets it the way an
    // explicit `let n: T` would. A field of a C/C++ header type is not known to
    // Nexa, and that still needs the type written.
    void semTypeLetFromFields(const AstNode& v) {
        const AstNode& init = v.children.back();
        bool known = true;
        std::function<void(const AstNode&)> visit = [&](const AstNode& e) {
            if (!known) return;
            // A lambda's type is its signature; the fields its body reads belong to
            // its own parameters, not to anything in scope here.
            if (e.type == AstNode::Type::ExprLambda) return;
            if (e.type == AstNode::Type::ExprMember) {
                // Colour.Red, and Option.None (what a bare None is): a generic enum's
                // variant has its type from where it stands, not a field to look up.
                const bool enumVariant = !e.children.empty() && e.children[0].type == AstNode::Type::ExprVarRef &&
                                         lookupNexaDecl(e.children[0].value).empty() &&
                                         (enumCppNames_.count(e.children[0].value) ||
                                          genericEnums_.count(e.children[0].value));
                if (!enumVariant && fieldTypeOfMemberExpr(e).empty()) known = false;
            }
            for (const AstNode& ch : e.children) visit(ch);
        };
        visit(init);
        if (init.type == AstNode::Type::ExprMember && !init.children.empty() &&
            init.children[0].type == AstNode::Type::ExprVarRef && genericEnums_.count(init.children[0].value)) {
            known = false;  // let x = None: said below, before anything tries to type it
        }
        const std::string t = known ? inferExprNexaType(init) : std::string();
        if (t.empty() || t == "void" || t == "null") {
            if (init.type == AstNode::Type::ExprMember && !init.children.empty() &&
                init.children[0].type == AstNode::Type::ExprVarRef && genericEnums_.count(init.children[0].value)) {
                // let x = None: an Option of what? Nothing beside it says.
                const std::string& en = init.children[0].value;
                semError(v, "'" + v.value + "' is " + (std::string("aeiou").find((char)std::tolower((unsigned char)en[0])) != std::string::npos ? "an " : "a ") +
                                en + ", and nothing says of what; write its type, as in let " + v.value + ": " + en + "[int] = ...");
            }
            semError(v, "can't tell the type of '" + v.value + "' from the fields it reads; write it: let " + v.value +
                            ": T = ...");
        }
        AstNode& n = const_cast<AstNode&>(v);
        n.declType = t;
        const bool structOrEnum = isStructDeclType(t) || isEnumDeclType(t);
        n.initIsInt = !structOrEnum && nexaIsNumericIntType(t);
        n.initIsBool = (t == "bool");
        n.initIsFloat = nexaIsFloatType(t);
        n.initIsChar = (t == "char");
        n.initFromArray = nexaIsSliceType(t);
    }

    // How many arguments each string/slice method takes, and how to write it.
    void semCheckStrMethodArity(const AstNode& e) {
        struct Shape { size_t min, max; const char* sig; };
        static const std::map<std::string, Shape> shapes = {
            {"upper", {0, 0, "s.upper()"}}, {"lower", {0, 0, "s.lower()"}},
            {"trim", {0, 0, "s.trim()"}}, {"len", {0, 0, "s.len()"}},
            {"contains", {1, 1, "s.contains(sub)"}}, {"starts_with", {1, 1, "s.starts_with(prefix)"}},
            {"ends_with", {1, 1, "s.ends_with(suffix)"}},
            {"index_of", {1, 2, "s.index_of(sub[, from])"}},
            {"last_index_of", {1, 1, "s.last_index_of(sub)"}}, {"count", {1, 1, "s.count(sub)"}},
            {"repeat", {1, 1, "s.repeat(n)"}}, {"split", {1, 1, "s.split(sep)"}},
            {"tokens", {0, 1, "s.tokens([delims])"}},
            {"replace", {2, 2, "s.replace(from, to)"}}, {"substring", {2, 2, "s.substring(start, n)"}},
        };
        auto it = shapes.find(e.value);
        if (it == shapes.end()) return;
        // Text methods on a number or a bool: say so, rather than leave it to the
        // C++ compiler. Inference falls back to int for what it cannot type, so an
        // int is believed only from a declared variable or a literal; float and
        // bool are never the fallback.
        if (!e.children.empty()) {
            const AstNode& r = e.children[0];
            const std::string t = inferExprNexaType(r);
            const bool sure = nexaIsFloatType(t) || t == "bool" ||
                (nexaIsNumericIntType(t) && (r.type == AstNode::Type::ExprIntLiteral ||
                                              (r.type == AstNode::Type::ExprVarRef && !lookupNexaDecl(r.value).empty())));
            if (sure) {
                // "x in y" became y.contains(x); say "in" back to whoever
                // wrote "in", and name the call to whoever wrote the call.
                if (e.declType == "__from_in") {
                    semError(e, "'in' looks inside text, a slice or a map, and " +
                                std::string(t == "bool" ? "a bool" : "a number") +
                                " holds nothing to look in. To test one value against several, write "
                                "x in [a, b, c]");
                }
                const std::string sig = it->second.sig;
                semError(e, sig + " works on text (or a slice), not on " + (t == "bool" ? "a bool" : "a number") +
                            "; turn it into text first: (\"\" + n)" + sig.substr(1));
            }
        }
        const size_t got = e.children.empty() ? 0 : e.children.size() - 1;
        if (got < it->second.min || got > it->second.max) {
            semError(e, std::string(it->second.sig) + " takes " +
                        (it->second.min == it->second.max ? std::to_string(it->second.min)
                                                          : std::to_string(it->second.min) + " or " +
                                                                std::to_string(it->second.max)) +
                        (it->second.max == 1 && it->second.min == 1 ? " argument" : " arguments") +
                        ", not " + std::to_string(got));
        }
        // split's separator and tokens' delimiters are text; a number there would
        // otherwise reach the C++ compiler as a lambda it cannot call.
        if ((e.value == "split" || e.value == "tokens") && got == 1 && !nexaIsSliceType(inferExprNexaType(e.children[0]))) {
            const AstNode& a = e.children[1];
            const std::string t = inferExprNexaType(a);
            const bool sure = nexaIsFloatType(t) || t == "bool" || t == "char" ||
                (nexaIsNumericIntType(t) && (a.type == AstNode::Type::ExprIntLiteral ||
                                              (a.type == AstNode::Type::ExprVarRef && !lookupNexaDecl(a.value).empty())));
            if (sure) {
                semError(e, std::string(it->second.sig) + (e.value == "split" ? " takes the separator as text"
                                                                               : " takes the delimiter characters as text") +
                            ", not " + (t == "bool" ? "a bool" : t == "char" ? "a char" : "a number") +
                            (e.value == "split" ? ": s.split(\",\")" : ": s.tokens(\" ,;\")"));
            }
        }
    }

    // xs.find / any / all / filter / map given a function literal: a parameter written with
    // no type is an element of xs, and a return type not written is what it returns. The
    // tree is the parser's (see semResolveStrMethod); this runs before anything reads the
    // literal's type, and it runs once.
    void semFillSliceFnLambda(const AstNode& e) {
        if (e.children.size() != 2 || e.children[1].type != AstNode::Type::ExprLambda) return;
        const bool two = e.value == "sort_by";
        if (!two && e.value != "find" && e.value != "any" && e.value != "all" && e.value != "filter" && e.value != "map") return;
        std::string rt = inferExprNexaType(e.children[0]);
        if (isPointerType(rt)) rt = pointerPointeeType(rt);
        if (!nexaIsSliceType(rt)) return;
        AstNode& lam = const_cast<AstNode&>(e.children[1]);
        if (lam.paramNames.size() == (two ? 2u : 1u) && lam.paramTypes.size() == lam.paramNames.size()) {
            for (size_t i = 0; i < lam.paramNames.size(); i++) {
                if (lam.lambdaUntyped & (1u << i)) lam.paramTypes[i] = nexaSliceElem(rt);
            }
            lam.lambdaUntyped = 0;
        }
        if (lam.fnReturnType.empty()) lam.lambdaInferRet = true;
    }
    // The types the returns of each function literal being checked give, innermost last;
    // nullptr for a literal whose return type is written or not to be worked out.
    std::vector<std::vector<std::string>*> semLambdaRets_;

    void semExpr(const AstNode& e) {
        semNoteLoc(e);
        if (e.type == AstNode::Type::FnCall && e.initValue == "." && !e.children.empty()) semFillSliceFnLambda(e);
        if (e.type == AstNode::Type::StrMethod) {
            semResolveStrMethod(e);
            if (e.type == AstNode::Type::StrMethod) semCheckStrMethodArity(e);
            // xs.len() on a list or a map: .len() is the string's, and what the C++
            // compiler said about a std::vector handed to it was nobody's idea of help.
            if (e.type == AstNode::Type::StrMethod && e.value == "len" && !e.children.empty()) {
                const std::string recv = inferExprNexaType(e.children[0]);
                if (nexaIsSliceType(recv) || nexaIsMapType(recv)) {
                    const std::string name = e.children[0].type == AstNode::Type::ExprVarRef ? e.children[0].value : "xs";
                    semError(e, ".len() is a string method; the length of a " +
                                    std::string(nexaIsMapType(recv) ? "map" : "list") + " is len(" + name +
                                    "), not " + name + ".len()");
                }
            }
            if (e.type == AstNode::Type::StrMethod && e.value == "__fmt") semCheckFmt(e);
        }
        // &flags[i] on a []bool: the bools in a slice are packed into bits, and a
        // bit has no address to point at.
        if (e.type == AstNode::Type::ExprAddrOf && !e.children.empty() &&
            e.children[0].type == AstNode::Type::ExprArrayIndex) {
            const AstNode& ix = e.children[0];
            const std::string base = ix.children.size() < 2 ? lookupNexaDecl(ix.value) : inferExprNexaType(ix.children[0]);
            if (base == "[]bool") {
                semError(e, "you can't take the address of one element of a []bool: a slice keeps its bools "
                            "packed together, so one has no address of its own; pass the slice and the index "
                            "instead, or keep the flags in a []int");
            }
        }
        switch (e.type) {
            case AstNode::Type::ExprVarRef:
                semCheckNameUse(e, e.value);
                break;
            case AstNode::Type::ExprMember:
                semCheckMemberAccess(e);
                break;
            case AstNode::Type::ExprLambda: {
                nexaDeclStack_.push_back({});
                for (size_t i = 0; i < e.paramNames.size(); i++) {
                    semDeclare(e.paramNames[i], i < e.paramTypes.size() ? e.paramTypes[i] : std::string("int"));
                }
                const int savedLoop = semLoopDepth_;
                const int savedSwitch = semSwitchDepth_;
                semLoopDepth_ = 0;
                semSwitchDepth_ = 0;
                std::vector<std::string> rets;
                const bool inferRet = e.lambdaInferRet && e.fnReturnType.empty();
                semLambdaRets_.push_back(inferRet ? &rets : nullptr);
                // The body is a scope inside the parameters', as a named fn's is: a let
                // there may shadow a parameter.
                semBlock(e.children);
                semLambdaRets_.pop_back();
                semLoopDepth_ = savedLoop;
                semSwitchDepth_ = savedSwitch;
                nexaDeclStack_.pop_back();
                if (inferRet && !rets.empty()) {
                    // Every return gives a value and they share a type: that is the type.
                    // Otherwise the literal keeps the int rule, and says so where it is wrong.
                    std::string t = rets[0];
                    for (size_t i = 1; i < rets.size() && !t.empty(); i++) t = matchJoinTypes(t, rets[i]);
                    if (!t.empty() && t != "void") const_cast<AstNode&>(e).fnReturnType = t;
                }
                break;
            }
            case AstNode::Type::Block:
                semBlock(e.children);
                break;
            case AstNode::Type::InlineCpp:
                break;
            case AstNode::Type::ExprMatch: {
                if (e.children.empty()) break;
                semExpr(e.children[0]);
                const MatchScrut ms = matchScrut(e);
                semCheckMatchArms(e, ms);
                std::string first;
                size_t firstArm = 0;
                for (size_t i = 1; i < e.children.size(); i++) {
                    const AstNode& arm = e.children[i];
                    if (arm.children.empty()) continue;
                    openMatchArm(ms, arm);
                    semMatchGuard(arm);
                    semExpr(arm.children[0]);
                    const std::string t = inferExprNexaType(arm.children[0]);
                    closeMatchArm(ms, arm);
                    if (first.empty()) { first = t; firstArm = i; continue; }
                    if (matchJoinTypes(first, t).empty()) {
                        semError(arm.children[0], "every arm of a match gives the same type of value: the " +
                            matchArmLabel(e.children[firstArm]) + " arm gives " + nexaTypeForMessage(first) +
                            ", and the " + matchArmLabel(arm) + " arm gives " + nexaTypeForMessage(t));
                    }
                }
                break;
            }
            case AstNode::Type::ExprArrayLiteral:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckSliceLiteralWidth(e);
                break;
            case AstNode::Type::ExprMapLiteral:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckMapLiteral(e);
                break;
            case AstNode::Type::GfxCall:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckGfxPoly(e);
                semCheckBuiltinArgTypes(e);
                break;
            case AstNode::Type::Gfx3dCall:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckBuiltinArgTypes(e);
                break;
            case AstNode::Type::FnCall:
            case AstNode::Type::ExprCall:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckSliceAlgo(e);
                semCheckCallLiterals(e);
                if ((e.initValue == "." || e.initValue == "->") && !e.children.empty()) {
                    std::string recvT = inferExprNexaType(e.children[0]);
                    if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
                    if (isStructDeclType(recvT)) {
                        semCheckStructMemberPriv(e, structNameFromDecl(recvT), e.value);
                    }
                    // T: Drawable — inside the template, T is still a type name; its
                    // methods are the shape's until a call picks the struct.
                    if (isTypeVar(recvT) && e.type == AstNode::Type::FnCall) {
                        auto bit = semTypeParamBound_.find(typeVarName(recvT));
                        if (bit != semTypeParamBound_.end()) {
                            recvT = "shape:" + bit->second;
                        }
                    }
                    if (!shapes_.empty() && e.type == AstNode::Type::FnCall && isShapeType(recvT)) {
                        const std::string shape = shapeNameFromDecl(recvT);
                        const ShapeSig* sig = findShapeSig(shape, e.value);
                        if (!sig) semError(e, shape + " has no " + e.value + "()");
                        if (e.children.size() - 1 != sig->paramTypes.size()) {
                            semError(e, shape + "." + e.value + "() takes " +
                                            std::to_string(sig->paramTypes.size()) + " arguments");
                        }
                        for (size_t i = 0; i < sig->paramTypes.size(); i++) {
                            const std::string got = inferExprNexaType(e.children[i + 1]);
                            if (!got.empty() && got != sig->paramTypes[i] &&
                                !typesMatchForOverload(sig->paramTypes[i], got)) {
                                semError(e, shape + "." + e.value + "() takes " + sig->paramTypes[i] +
                                                ", and this is " + got);
                            }
                        }
                    }
                }
                break;
            case AstNode::Type::ExprStructLit: {
                for (const AstNode& c : e.children) semExpr(c);
                // Slot { value: v } inside fn make[T] still has T unbound; skip
                // the priv-field check until a call picks the type.
                std::string litName = e.value;
                if (genericStructs_.count(e.value) && e.value.find('[') == std::string::npos) {
                    std::string why;
                    std::string app = inferStructLitApp(e, {}, why);
                    if (app.empty()) break;
                    litName = app;
                } else if (!structLitApplied_.empty() || e.value.find('[') != std::string::npos) {
                    litName = structLitUseName(e);
                }
                for (const std::string& f : e.paramNames) {
                    semCheckStructMemberPriv(e, litName, f);
                }
                break;
            }
            case AstNode::Type::ExprAdd:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckConcatOperands(e);
                break;
            default:
                for (const AstNode& c : e.children) semExpr(c);
                semCheckBuiltinArgTypes(e);
                break;
        }
    }

    // `"total: " + p` -- or f"{p}", which is the same + -- where p is a struct, a slice,
    // a map or a Result: there is no text for it, and + used to hand it to C++ as a
    // to_string() call with no overload to pick.
    void semCheckConcatOperands(const AstNode& e) {
        if (e.children.size() != 2) return;
        const std::string a = inferExprNexaType(e.children[0]);
        const std::string b = inferExprNexaType(e.children[1]);
        if (a != "string" && b != "string") return;
        for (size_t i = 0; i < 2; i++) {
            const std::string& t = i ? b : a;
            if (isStructDeclType(t)) {
                semError(e.children[i], "a " + structNameFromDecl(t) +
                                            " struct has no text form to join to a string -- use its fields");
            }
            if (nexaIsResultType(t)) {
                semError(e.children[i], "a Result has no text form to join to a string -- use r.value() or r.error()");
            }
            if (t.rfind("enum:", 0) == 0) {
                const std::string why = semNoPrintedForm(t);
                if (!why.empty()) semError(e.children[i], why);
            }
            if (nexaIsSliceType(t) || nexaIsMapType(t) || nexaIsFnType(t)) {
                semError(e.children[i], "a " + t + " has no text form to join to a string -- use its elements" +
                                            std::string(t == "[]string" ? ", or .join(\", \")" : ""));
            }
        }
    }

    // A slice literal whose elements share no integer type is refused here, by line, instead of
    // reaching clang as a narrowing error about generated C++ the user never wrote.
    void semCheckSliceLiteralWidth(const AstNode& e) const {
        const AstNode* bad = nullptr;
        std::string why;
        arrayLiteralElemNexaType(e, &bad, &why);
        if (bad) semError(*bad, why);
    }

    // gfx.poly / gfx.fill_poly are the only gfx calls that take a slice, and the
    // runtime takes the points through a template so any vector of integers
    // works. That makes []string the user's problem to hear about here, by line,
    // rather than as a page of C++ template errors about generated code.
    void semCheckGfxPoly(const AstNode& e) const {
        if (e.value != "poly" && e.value != "fill_poly" && e.value != "smooth") return;
        if (e.children.size() < 2) return;
        for (int i = 0; i < 2; i++) {
            std::string t = inferExprNexaType(e.children[(size_t)i]);
            if (nexaIsSliceType(t) && nexaIsNumericIntType(nexaSliceElem(t))) continue;
            semError(e, "gfx." + e.value + "(xs, ys, r, g, b) expects []int point lists, but " +
                std::string(i == 0 ? "xs" : "ys") + " is '" + (t.empty() ? std::string("unknown") : t) + "'");
        }
    }

    // ---- module builtin argument types ------------------------------------
    //
    // BOB-53 refused a void module builtin in value position because the
    // runtime signature said void. The argument types in those same
    // signatures were still nobody's business at Nexa level, so
    // `gfx.open(100, 100, "t")` transpiled and clang was left to explain it:
    // an error about __nexa_gfx_open(const std::string&, int, int, int),
    // generated code the user never wrote.
    //
    // So: one table per namespace, one row per builtin, each row read straight
    // off the runtime signature. A letter per parameter says what the
    // generated call hands it to.
    //
    //   n  a number         an int or double parameter
    //   t  text             const std::string&, reached with no conversion
    //   x  text or a number the transpiler converts on the way in (os.* and
    //                       file.write's content through std::to_string) or
    //                       the call picks its runtime entry point by which
    //                       one it got (gfx.blit's src, gfx.icon's)
    //   h  header lines     []string
    //   s  a server         the struct http.localhost() hands back
    //   r  a request        the struct http.accept() hands back
    //   .  unchecked        checked elsewhere (gfx.poly's point lists), or the
    //                       parameter really does take anything
    //
    // Coarse on purpose. A number is a number whatever its width, and a float
    // where an int is wanted narrows the way C narrows -- a conversion the
    // language allows, so not this check's business. What is caught is the
    // categorical slip: text for a number, a number for text, and any
    // aggregate (slice, map, struct, enum, Result, json, pointer) where a
    // scalar is wanted.
    //
    // Parameter names are read out of the `call` text rather than listed
    // twice, so a row can only ever disagree with itself in count. Where the
    // names change with the argument count (gfx.blit) there is a row per
    // form, narrowest first, and the first row that can hold the call wins.
    struct BuiltinArgRow {
        const char* method;  // "" for the last row of a table
        const char* call;    // shown to the user; the parameter names live here
        const char* kinds;   // a letter per parameter; a trailing '*' repeats the last
    };

    // std/gfx. Zero-argument builtins (close, poll, present, closed, width,
    // height, scale, wheel, wheel_x, typed, mouse_x, mouse_y, drop,
    // audio_queued, audio_flush) need no row.
    // std/ui. Text parameters are 'x': a number is written out as "..." + n
    // would write it, so ui.text(x, y, score) needs no conversion.
    static const BuiltinArgRow* uiArgRows() {
        static const BuiltinArgRow rows[] = {
            {"open",        "ui.open(title, w, h)",                        "xnn"},
            {"theme",       "ui.theme(name)",                              "t"},
            {"style",       "ui.style(name)",                              "t"},
            {"accent",      "ui.accent(r, g, b)",                          "nnn"},
            {"rounding",    "ui.rounding(px)",                             "n"},
            {"font_size",   "ui.font_size(px)",                            "n"},
            {"text",        "ui.text(x, y, s, size, r, g, b)",             "nnxnnnn"},
            {"heading",     "ui.heading(x, y, s, size)",                   "nnxn"},
            {"caption",     "ui.caption(x, y, s)",                         "nnx"},
            {"text_width",  "ui.text_width(s, size)",                      "xn"},
            {"text_height", "ui.text_height(size)",                        "n"},
            {"panel",       "ui.panel(x, y, w, h, title)",                 "nnnnx"},
            {"separator",   "ui.separator(x, y, w)",                       "nnn"},
            {"button",      "ui.button(x, y, w, h, label, kind)",          "nnnnxt"},
            {"checkbox",    "ui.checkbox(x, y, label, checked)",           "nnxn"},
            {"toggle",      "ui.toggle(x, y, label, on)",                  "nnxn"},
            {"radio",       "ui.radio(x, y, label, current, value)",       "nnxnn"},
            {"slider",      "ui.slider(x, y, w, value, min, max)",         "nnnnnn"},
            {"progress",    "ui.progress(x, y, w, fraction)",              "nnnn"},
            {"textbox",     "ui.textbox(x, y, w, text, placeholder)",      "nnnxx"},
            {"dropdown",    "ui.dropdown(x, y, w, items, selected)",       "nnnln"},
            {"tabs",        "ui.tabs(x, y, w, labels, selected)",          "nnnln"},
            {"list",        "ui.list(x, y, w, h, items, selected)",        "nnnnln"},
            {"table",       "ui.table(x, y, w, h, headers, rows, selected)", "nnnnlLn"},
            {"menubar",     "ui.menubar(x, y, w)",                         "nnn"},
            {"menu",        "ui.menu(x, y, label, items)",                 "nnxl"},
            {"dialog",      "ui.dialog(title, message, buttons)",          "xxl"},
            {"tooltip",     "ui.tooltip(text)",                            "x"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/gfx3d. Zero-argument builtins (close, poll, present, closed, width,
    // height, backend) need no row.
    static const BuiltinArgRow* gfx3dArgRows() {
        static const BuiltinArgRow rows[] = {
            {"open",        "gfx3d.open(title, w, h)",                                "tnn"},
            {"clear",       "gfx3d.clear(r, g, b)",                                   "nnn"},
            {"camera",      "gfx3d.camera(ex, ey, ez, tx, ty, tz)",                   "nnnnnn"},
            {"perspective", "gfx3d.perspective(fov, near, far)",                      "nnn"},
            {"tri",         "gfx3d.tri(x1, y1, z1, x2, y2, z2, x3, y3, z3, r, g, b)", "nnnnnnnnnnnn"},
            {"cube",        "gfx3d.cube(x, y, z, size, r, g, b)",                     "nnnnnnn"},
            {"sphere",      "gfx3d.sphere(x, y, z, radius, r, g, b)",                 "nnnnnnn"},
            {"ellipsoid",   "gfx3d.ellipsoid(x, y, z, nx, ny, nz, radius, squash, r, g, b)", "nnnnnnnnnnn"},
            {"box",         "gfx3d.box(x, y, z, w, h, d, r, g, b)",                   "nnnnnnnnn"},
            {"line3",       "gfx3d.line3(x1, y1, z1, x2, y2, z2, r, g, b)",           "nnnnnnnnn"},
            {"grid",        "gfx3d.grid(size, step, r, g, b)",                        "nnnnn"},
            {"translate",   "gfx3d.translate(x, y, z)",                               "nnn"},
            {"rotate",      "gfx3d.rotate(rx, ry, rz)",                               "nnn"},
            {"scale",       "gfx3d.scale(s)",                                         "n"},
            {"ambient",     "gfx3d.ambient([level])",                                 "n"},
            {"light",       "gfx3d.light(x, y, z[, r, g, b])",                        "nnnnnn"},
            {"fog",         "gfx3d.fog([r, g, b, start, end])",                       "nnnnn"},
            {"mirror",      "gfx3d.mirror([x, y, z, nx, ny, nz, w, h])",              "nnnnnnnn"},
            {"shadow",      "gfx3d.shadow()",                                         ""},
            {"lamp",        "gfx3d.lamp([x, y, z, reach, r, g, b])",                  "nnnnnnn"},
            {"glint",       "gfx3d.glint([level])",                                   "n"},
            {"bloom",       "gfx3d.bloom([level])",                                   "n"},
            {"rays",        "gfx3d.rays([level])",                                    "n"},
            {"exposure",    "gfx3d.exposure(level)",                                  "n"},
            {"grade",       "gfx3d.grade([saturation, warmth])",                      "nn"},
            {"vignette",    "gfx3d.vignette([level])",                                "n"},
            {"capsule",     "gfx3d.capsule(x1, y1, z1, x2, y2, z2, radius, r, g, b)", "nnnnnnnnnn"},
            {"cylinder",    "gfx3d.cylinder(x1, y1, z1, x2, y2, z2, radius, r, g, b)","nnnnnnnnnn"},
            {"cone",        "gfx3d.cone(x1, y1, z1, x2, y2, z2, radius, r, g, b)",    "nnnnnnnnnn"},
            {"maxfps",      "gfx3d.maxfps(fps)",                                      "n"},
            {"vsync",       "gfx3d.vsync([on])",                                      "n"},
            {"antialias",   "gfx3d.antialias(on)",                                    "n"},
            {"renderer",    "gfx3d.renderer(name)",                                   "t"},
            {"key",         "gfx3d.key(name)",                                        "t"},
            {"pressed",     "gfx3d.pressed(name)",                                    "t"},
            {"released",    "gfx3d.released(name)",                                   "t"},
            {"mouse",       "gfx3d.mouse(button)",                                    "t"},
            {"cursor",      "gfx3d.cursor(on)",                                       "n"},
            {"mouse_lock",  "gfx3d.mouse_lock(on)",                                   "n"},
            // Gamepads, spelled as std/gfx spells them: it is the same reader.
            {"pad",         "gfx3d.pad(index, button)",                               "nt"},
            {"pad_pressed", "gfx3d.pad_pressed(index, button)",                       "nt"},
            {"pad_axis",    "gfx3d.pad_axis(index, axis)",                            "nt"},
            {"rumble",      "gfx3d.rumble(index, strength[, high])",                  "nnn"},
            {"model",       "gfx3d.model(path)",                                      "t"},
            {"save",        "gfx3d.save(path)",                                       "t"},
            {"gltf",        "gfx3d.gltf(path)",                                       "t"},
            {"model_texture", "gfx3d.model_texture(id)",                              "n"},
            {"clips",       "gfx3d.clips(id)",                                        "n"},
            {"clip",        "gfx3d.clip(id, name)",                                   "nt"},
            {"clip_length", "gfx3d.clip_length(id, clip)",                            "nn"},
            {"pose",        "gfx3d.pose(id, clip, t[, clip2, t2, w])",                "nnnnnn"},
            {"model_tris",  "gfx3d.model_tris(id)",                                   "n"},
            {"draw",        "gfx3d.draw(id, x, y, z, scale, r, g, b)",                "nnnnnnnn"},
            {"texture",     "gfx3d.texture(path)",                                    "t"},
            {"use",         "gfx3d.use(texture[, size])",                             "nn"},
            {"relief",      "gfx3d.relief(height[, depth])",                          "nn"},
            {"merge",       "gfx3d.merge()",                                          ""},
            {"merged",      "gfx3d.merged()",                                         ""},
            {"terrain",     "gfx3d.terrain(height, x, y, z, w, d, rise)",             "nnnnnnn"},
            {"ground",      "gfx3d.ground(x, z)",                                     "nn"},
            {"threads",     "gfx3d.threads([on])",                                    "n"},
            {"weather",     "gfx3d.weather(kind[, amount])",                          "tn"},
            {"wind",        "gfx3d.wind(x, z)",                                       "nn"},
            {"shader",      "gfx3d.shader(vertex_path, fragment_path)",               "tt"},
            {"use_shader",  "gfx3d.use_shader(shader)",                               "n"},
            {"shader_set",  "gfx3d.shader_set(shader, name, value)",                  "ntn"},
            // Sound, spelled as std/gfx spells it because it is the same call.
            {"audio",       "gfx3d.audio([rate])",                                    "n"},
            {"sample",      "gfx3d.sample(s)",                                        "n"},
            {"sound",       "gfx3d.sound(path)",                                      "t"},
            {"play",        "gfx3d.play(sound[, volume])",                            "nn"},
            {"loop",        "gfx3d.loop(sound[, volume])",                            "nn"},
            {"stop",        "gfx3d.stop([voice])",                                    "n"},
            {"volume",      "gfx3d.volume([v])",                                      "n"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    static const BuiltinArgRow* gfxArgRows() {
        static const BuiltinArgRow rows[] = {
            {"open",            "gfx.open(title, w, h[, scale])",                  "tnnn"},
            {"resize",          "gfx.resize(w, h[, scale])",                       "nnn"},
            {"maxfps",          "gfx.maxfps(fps)",                                 "n"},
            {"key",             "gfx.key(name)",                                   "t"},
            {"pressed",         "gfx.pressed(name)",                               "t"},
            {"released",        "gfx.released(name)",                              "t"},
            {"mouse",           "gfx.mouse(name)",                                 "t"},
            {"pad",             "gfx.pad(index, button)",                          "nt"},
            {"pad_pressed",     "gfx.pad_pressed(index, button)",                  "nt"},
            {"pad_axis",        "gfx.pad_axis(index, axis)",                       "nt"},
            {"rumble",          "gfx.rumble(index, strength[, high])",             "nnn"},
            {"clear",           "gfx.clear(r, g, b)",                              "nnn"},
            {"plot",            "gfx.plot(x, y, r, g, b)",                         "nnnnn"},
            {"get",             "gfx.get(x, y)",                                   "nn"},
            {"fill",            "gfx.fill(x, y, w, h, r, g, b)",                   "nnnnnnn"},
            {"rect",            "gfx.rect(x, y, w, h, r, g, b)",                   "nnnnnnn"},
            {"line",            "gfx.line(x1, y1, x2, y2, r, g, b[, t])",          "nnnnnnnn"},
            {"circle",          "gfx.circle(cx, cy, rad, r, g, b)",                "nnnnnn"},
            {"fill_circle",     "gfx.fill_circle(cx, cy, rad, r, g, b)",           "nnnnnn"},
            {"ellipse",         "gfx.ellipse(cx, cy, rx, ry, r, g, b)",            "nnnnnnn"},
            {"fill_ellipse",    "gfx.fill_ellipse(cx, cy, rx, ry, r, g, b)",       "nnnnnnn"},
            {"arc",             "gfx.arc(cx, cy, rad, a0, a1, r, g, b)",           "nnnnnnnn"},
            {"pie",             "gfx.pie(cx, cy, rad, a0, a1, r, g, b)",           "nnnnnnnn"},
            {"round_rect",      "gfx.round_rect(x, y, w, h, rad, r, g, b)",        "nnnnnnnn"},
            {"fill_round_rect", "gfx.fill_round_rect(x, y, w, h, rad, r, g, b)",   "nnnnnnnn"},
            {"tri",             "gfx.tri(x1, y1, x2, y2, x3, y3, r, g, b)",        "nnnnnnnnn"},
            {"fill_tri",        "gfx.fill_tri(x1, y1, x2, y2, x3, y3, r, g, b)",   "nnnnnnnnn"},
            // The point lists go through a template; semCheckGfxPoly has them.
            {"poly",            "gfx.poly(xs, ys, r, g, b)",                       "..nnn"},
            {"fill_poly",       "gfx.fill_poly(xs, ys, r, g, b)",                  "..nnn"},
            {"smooth",          "gfx.smooth(xs, ys, r, g, b[, close])",            "..nnnn"},
            {"text",            "gfx.text(x, y, s, r, g, b[, scale])",             "nntnnnn"},
            {"text_size",       "gfx.text_size([n])",                              "n"},
            {"text_width",      "gfx.text_width(s[, scale])",                      "tn"},
            {"text_height",     "gfx.text_height(s[, scale])",                     "tn"},
            {"title",           "gfx.title([s])",                                  "t"},
            {"opendialog",      "gfx.opendialog([filter])",                        "t"},
            {"image",           "gfx.image(path)",                                 "t"},
            {"decode",          "gfx.decode(bytes)",                               "t"},
            {"image_w",         "gfx.image_w(id)",                                 "n"},
            {"image_h",         "gfx.image_h(id)",                                 "n"},
            {"upload",          "gfx.upload(w, h, pixels[, into])",                "nn.n"},
            {"save",            "gfx.save(path)",                                  "t"},
            {"icon",            "gfx.icon(src)",                                   "x"},
            {"cursor",          "gfx.cursor([on])",                                "n"},
            {"alpha",           "gfx.alpha([a])",                                  "n"},
            {"fullscreen",      "gfx.fullscreen([on])",                            "n"},
            {"borderless",      "gfx.borderless([on])",                            "n"},
            {"ontop",           "gfx.ontop([on])",                                 "n"},
            {"threads",         "gfx.threads([on])",                               "n"},
            {"transparent",     "gfx.transparent([on])",                           "n"},
            {"audio",           "gfx.audio([rate])",                               "n"},
            {"sample",          "gfx.sample(s)",                                   "n"},
            {"sound",           "gfx.sound(path)",                                 "t"},
            {"play",            "gfx.play(sound[, volume])",                       "nn"},
            {"loop",            "gfx.loop(sound[, volume])",                       "nn"},
            {"stop",            "gfx.stop([voice])",                               "n"},
            {"volume",          "gfx.volume([v])",                                 "n"},
            // gfx.blit names its own arguments differently in each form, so
            // the three-and-five form comes first and the source-rect form
            // catches the calls it cannot hold.
            {"blit",            "gfx.blit(x, y, src[, w, h])",                     "nnxnn"},
            {"blit",            "gfx.blit(x, y, src, sx, sy, sw, sh[, dw, dh])",   "nnxnnnnnn"},
            {"blit_rot",        "gfx.blit_rot(x, y, src, angle[, w, h])",          "nnxnnn"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/math. Every parameter is cast to double on the way in, which is why
    // math.sqrt("9") lands as a static_cast on a std::string.
    static const BuiltinArgRow* mathArgRows() {
        static const BuiltinArgRow rows[] = {
            {"abs",   "math.abs(x)",          "n"},
            {"sqrt",  "math.sqrt(x)",         "n"},
            {"floor", "math.floor(x)",        "n"},
            {"ceil",  "math.ceil(x)",         "n"},
            {"round", "math.round(x)",        "n"},
            {"sin",   "math.sin(x)",          "n"},
            {"cos",   "math.cos(x)",          "n"},
            {"tan",   "math.tan(x)",          "n"},
            {"log",   "math.log(x)",          "n"},
            {"log10", "math.log10(x)",        "n"},
            {"exp",   "math.exp(x)",          "n"},
            {"min",   "math.min(a, b)",       "nn"},
            {"max",   "math.max(a, b)",       "nn"},
            {"pow",   "math.pow(base, exp)",  "nn"},
            {"asin",  "math.asin(x)",         "n"},
            {"acos",  "math.acos(x)",         "n"},
            {"atan",  "math.atan(x)",         "n"},
            {"sinh",  "math.sinh(x)",         "n"},
            {"cosh",  "math.cosh(x)",         "n"},
            {"tanh",  "math.tanh(x)",         "n"},
            {"log2",  "math.log2(x)",         "n"},
            {"cbrt",  "math.cbrt(x)",         "n"},
            {"trunc", "math.trunc(x)",        "n"},
            {"sign",  "math.sign(x)",         "n"},
            {"deg",   "math.deg(radians)",    "n"},
            {"rad",   "math.rad(degrees)",    "n"},
            {"atan2", "math.atan2(y, x)",     "nn"},
            {"hypot", "math.hypot(a, b)",     "nn"},
            {"mod",   "math.mod(a, b)",       "nn"},
            {"clamp", "math.clamp(x, low, high)", "nnn"},
            {"lerp",  "math.lerp(a, b, t)",   "nnn"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/physics. Every number is a double on the way in; a body id is an int.
    static const BuiltinArgRow* physicsArgRows() {
        static const BuiltinArgRow rows[] = {
            {"overlap_spheres", "physics.overlap_spheres(x1, y1, z1, r1, x2, y2, z2, r2)", "nnnnnnnn"},
            {"overlap_boxes", "physics.overlap_boxes(x1, y1, z1, w1, h1, d1, x2, y2, z2, w2, h2, d2)", "nnnnnnnnnnnn"},
            {"overlap_sphere_box", "physics.overlap_sphere_box(sx, sy, sz, r, x, y, z, w, h, d)", "nnnnnnnnnn"},
            {"overlap_sphere_capsule", "physics.overlap_sphere_capsule(sx, sy, sz, r, x1, y1, z1, x2, y2, z2, cr)", "nnnnnnnnnnn"},
            {"ray_sphere", "physics.ray_sphere(ox, oy, oz, dx, dy, dz, cx, cy, cz, r)", "nnnnnnnnnn"},
            {"ray_box", "physics.ray_box(ox, oy, oz, dx, dy, dz, cx, cy, cz, w, h, d)", "nnnnnnnnnnnn"},
            {"ray_capsule", "physics.ray_capsule(ox, oy, oz, dx, dy, dz, x1, y1, z1, x2, y2, z2, r)", "nnnnnnnnnnnnn"},
            {"hx", "physics.hx()", ""},
            {"hy", "physics.hy()", ""},
            {"hz", "physics.hz()", ""},
            {"nx", "physics.nx()", ""},
            {"ny", "physics.ny()", ""},
            {"nz", "physics.nz()", ""},
            {"sphere", "physics.sphere(x, y, z, radius)", "nnnn"},
            {"box", "physics.box(x, y, z, w, h, d)", "nnnnnn"},
            {"capsule", "physics.capsule(x1, y1, z1, x2, y2, z2, radius)", "nnnnnnn"},
            {"mesh", "physics.mesh(model, x, y, z, scale)", "nnnnn"},
            {"ray_mesh", "physics.ray_mesh(ox, oy, oz, dx, dy, dz, model, x, y, z, scale)", "nnnnnnnnnnn"},
            {"squishy", "physics.squishy(amount)", "n"},
            {"soft", "physics.soft(id, amount)", "nn"},
            {"squash", "physics.squash(id)", "n"},
            {"snx", "physics.snx(id)", "n"},
            {"sny", "physics.sny(id)", "n"},
            {"snz", "physics.snz(id)", "n"},
            {"mass", "physics.mass(id, mass)", "nn"},
            {"bounce", "physics.bounce(id, restitution)", "nn"},
            {"velocity", "physics.velocity(id, vx, vy, vz)", "nnnn"},
            {"set", "physics.set(id, x, y, z)", "nnnn"},
            {"remove", "physics.remove(id)", "n"},
            {"gravity", "physics.gravity(x, y, z)", "nnn"},
            {"step", "physics.step(dt)", "n"},
            {"x", "physics.x(id)", "n"},
            {"y", "physics.y(id)", "n"},
            {"z", "physics.z(id)", "n"},
            {"vx", "physics.vx(id)", "n"},
            {"vy", "physics.vy(id)", "n"},
            {"vz", "physics.vz(id)", "n"},
            {"x1", "physics.x1(id)", "n"},
            {"y1", "physics.y1(id)", "n"},
            {"z1", "physics.z1(id)", "n"},
            {"x2", "physics.x2(id)", "n"},
            {"y2", "physics.y2(id)", "n"},
            {"z2", "physics.z2(id)", "n"},
            {"cloth", "physics.cloth(x, y, z, width, height, cols, rows, face)", "nnnnnnnn"},
            {"pin", "physics.pin(id, col, row)", "nnn"},
            {"unpin", "physics.unpin(id, col, row)", "nnn"},
            {"wind", "physics.wind(x, y, z)", "nnn"},
            {"cx", "physics.cx(id, col, row)", "nnn"},
            {"cy", "physics.cy(id, col, row)", "nnn"},
            {"cz", "physics.cz(id, col, row)", "nnn"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/term.
    static const BuiltinArgRow* termArgRows() {
        static const BuiltinArgRow rows[] = {
            {"color",     "term.color(text, name)", "tt"},
            {"bg",        "term.bg(text, name)",    "tt"},
            {"bold",      "term.bold(text)",        "t"},
            {"dim",       "term.dim(text)",         "t"},
            {"italic",    "term.italic(text)",      "t"},
            {"underline", "term.underline(text)",   "t"},
            {"reverse",   "term.reverse(text)",     "t"},
            {"move",      "term.move(col, row)",    "nn"},
            {"cursor",    "term.cursor(show)",      "n"},
            {"alt_screen","term.alt_screen(on)",    "n"},
            {"raw",       "term.raw(on)",           "n"},
            {"progress",  "term.progress(done, total)", "nnn"},
            {"spinner",   "term.spinner(tick)",        "nt"},
            {"set_c_iflag", "term.set_c_iflag(flags)", "n"},
            {"set_c_oflag", "term.set_c_oflag(flags)", "n"},
            {"set_c_cflag", "term.set_c_cflag(flags)", "n"},
            {"set_c_lflag", "term.set_c_lflag(flags)", "n"},
            {"c_cc",        "term.c_cc(index)",        "n"},
            {"set_c_cc",    "term.set_c_cc(index, value)", "nn"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/random's value calls. random.int and random.seed have rows of their
    // own, by node type, in builtinArgRowFor.
    static const BuiltinArgRow* randomArgRows() {
        static const BuiltinArgRow rows[] = {
            {"float",  "random.float(min, max)", "nn"},
            {"chance", "random.chance(p)",       "n"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/crypto. The data parameters go through emitConcatOperand, which
    // stringifies a number, so they are 'x'; crypto.random_bytes takes a count
    // and crypto.xor's keys are a vector<int> unless there is exactly one and
    // it is text, which is why xor has a row per form.
    static const BuiltinArgRow* cryptoArgRows() {
        static const BuiltinArgRow rows[] = {
            {"sha256",        "crypto.sha256(data)",            "x"},
            {"sha1",          "crypto.sha1(data)",              "x"},
            {"hex_encode",    "crypto.hex_encode(data)",        "x"},
            {"hex_decode",    "crypto.hex_decode(hex)",         "x"},
            {"base64_encode", "crypto.base64_encode(data)",     "x"},
            {"base64_decode", "crypto.base64_decode(b64)",      "x"},
            {"hmac_sha256",   "crypto.hmac_sha256(key, data)",  "xx"},
            {"random_bytes",  "crypto.random_bytes(n)",         "n"},
            {"xor",           "crypto.xor(data, key)",          "tx"},
            {"xor",           "crypto.xor(data, key...)",       "tn*"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/network, the http half. The server and request parameters are the
    // structs http.localhost() and http.accept() hand back, not handles, so a
    // number there is as wrong as text.
    static const BuiltinArgRow* httpArgRows() {
        static const BuiltinArgRow rows[] = {
            {"request",   "http.request(method, url, body[, headers])",   "ttth"},
            {"get",       "http.get(url[, headers])",                     "th"},
            {"delete",    "http.delete(url[, headers])",                  "th"},
            {"post",      "http.post(url, body[, headers])",              "tth"},
            {"put",       "http.put(url, body[, headers])",               "tth"},
            {"patch",     "http.patch(url, body[, headers])",             "tth"},
            {"localhost", "http.localhost([port])",                       "n"},
            {"accept",    "http.accept(server)",                          "s"},
            {"close",     "http.close(server)",                           "s"},
            {"reply",     "http.reply(request, status, body[, headers])",  "rnth"},
            {"raw",       "http.raw(request, bytes)",                      "rt"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/network, the tcp half: an int handle everywhere, bytes as text.
    static const BuiltinArgRow* tcpArgRows() {
        static const BuiltinArgRow rows[] = {
            {"connect", "tcp.connect(host, port[, ms])", "tnn"},
            {"timeout", "tcp.timeout(handle, ms)",   "nn"},
            {"listen",  "tcp.listen(port)",          "n"},
            {"accept",  "tcp.accept(listener)",      "n"},
            {"send",    "tcp.send(handle, data)",    "nt"},
            {"recv",    "tcp.recv(handle[, max])",   "nn"},
            {"port",    "tcp.port(handle)",          "n"},
            {"close",   "tcp.close(handle)",         "n"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/network, the router: upnp.*
    static const BuiltinArgRow* upnpArgRows() {
        static const BuiltinArgRow rows[] = {
            {"forward", "upnp.forward(port[, protocol])", "nt"},
            {"remove",  "upnp.remove(port[, protocol])",  "nt"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/network, the udp half.
    static const BuiltinArgRow* udpArgRows() {
        static const BuiltinArgRow rows[] = {
            {"open",        "udp.open(port)",                     "n"},
            {"port",        "udp.port(handle)",                   "n"},
            {"send",        "udp.send(handle, host, port, data)", "ntnt"},
            {"recv",        "udp.recv(handle[, max])",            "nn"},
            {"sender",      "udp.sender(handle)",                 "n"},
            {"sender_port", "udp.sender_port(handle)",            "n"},
            {"close",       "udp.close(handle)",                  "n"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // std/file, the FileCall half. Every path becomes a `const char*` through
    // .c_str(), so a number there is a member call on an int.
    static const BuiltinArgRow* fileArgRows() {
        static const BuiltinArgRow rows[] = {
            {"remove",     "file.remove(path)",      "t"},
            {"remove_all", "file.remove_all(path)",  "t"},
            {"list",       "file.list(path)",        "t"},
            {"isdir",      "file.isdir(path)",       "t"},
            {"isfile",     "file.isfile(path)",      "t"},
            {"size",       "file.size(path)",        "t"},
            {"chdir",      "file.chdir(path)",       "t"},
            {"abspath",    "file.abspath(path)",     "t"},
            {"dirname",    "file.dirname(path)",     "t"},
            {"basename",   "file.basename(path)",    "t"},
            {"extension",  "file.extension(path)",   "t"},
            {"stem",       "file.stem(path)",        "t"},
            {"modified",   "file.modified(path)",    "t"},
            {"lines",      "file.lines(path)",       "t"},
            {"walk",       "file.walk(path)",        "t"},
            {"rename",     "file.rename(from, to)",  "tt"},
            {"copy",       "file.copy(from, to)",    "tt"},
            {"join",       "file.join(a, b)",        "tt"},
            {"write_at",   "file.write_at(path, data, offset)", "ttn"},
            {"", nullptr, nullptr},
        };
        return rows;
    }

    // The builtins that are their own AST node rather than a method name on a
    // namespace node: the whole of os.*, file's original five, time.sleep and
    // random.*. os.* text parameters are 'x' and not 't' because the
    // transpiler runs a non-string through std::to_string on the way in --
    // os.open(8080) is a conversion the language does allow. What it cannot
    // stringify is a slice or a struct. os.getprocessid(name) is the one
    // exception: that argument is passed straight through.
    static const BuiltinArgRow* nodeArgRow(AstNode::Type t, const std::string& tag) {
        static const BuiltinArgRow setVolume     = {"", "os.set_volume(v)",             "n"};
        static const BuiltinArgRow setBrightness = {"", "os.set_brightness(v)",         "n"};
        static const BuiltinArgRow clipSet       = {"", "os.clip_set(s)",               "x"};
        static const BuiltinArgRow osType        = {"", "os.type(s)",                   "x"};
        static const BuiltinArgRow notify        = {"", "os.notify(title, message)",    "xx"};
        static const BuiltinArgRow osOpen        = {"", "os.open(target)",              "x"};
        static const BuiltinArgRow load          = {"", "os.load(path)",                "x"};
        static const BuiltinArgRow save          = {"", "os.save(path, data)",          "xx"};
        static const BuiltinArgRow play          = {"", "os.play(path)",                "x"};
        static const BuiltinArgRow spawn         = {"", "os.spawn(prog[, arg...])",     "x*"};
        static const BuiltinArgRow spawnAt       = {"", "os.spawn_at(cwd, prog[, arg...])", "xx*"};
        static const BuiltinArgRow wait          = {"", "os.wait(pid)",                 "n"};
        static const BuiltinArgRow kill          = {"", "os.kill(pid)",                 "n"};
        static const BuiltinArgRow injectDll     = {"", "os.inject_dll(pid, path)",     "nx"};
        static const BuiltinArgRow inject        = {"", "os.inject(process, dll)",      "xx"};
        static const BuiltinArgRow which         = {"", "os.which(name)",               "x"};
        static const BuiltinArgRow unsetenv      = {"", "os.unsetenv(name)",            "x"};
        static const BuiltinArgRow chdir         = {"", "os.chdir(path)",               "x"};
        static const BuiltinArgRow messagebox    = {"", "os.messagebox(text, title)",   "xx"};
        static const BuiltinArgRow exitRow       = {"", "os.exit(code)",                "n"};
        static const BuiltinArgRow setenv        = {"", "os.setenv(name, value)",       "xx"};
        static const BuiltinArgRow system        = {"", "os.system(command)",           "x"};
        static const BuiltinArgRow pid           = {"", "os.getprocessid([name])",      "t"};
        static const BuiltinArgRow fileRead      = {"", "file.read(path)",              "t"};
        static const BuiltinArgRow fileWrite     = {"", "file.write(path, content)",    "tx"};
        static const BuiltinArgRow fileAppend    = {"", "file.append(path, content)",   "tx"};
        static const BuiltinArgRow fileExists    = {"", "file.exists(path)",            "t"};
        static const BuiltinArgRow fileMkdir     = {"", "file.mkdir(path)",             "t"};
        static const BuiltinArgRow sleepRow      = {"", "time.sleep(ms)",               "n"};
        static const BuiltinArgRow randomInt     = {"", "random.int(min, max)",         "nn"};
        static const BuiltinArgRow randomSeed    = {"", "random.seed(n)",               "n"};
        switch (t) {
            case AstNode::Type::OsSetVolume:     return &setVolume;
            case AstNode::Type::OsSetBrightness: return &setBrightness;
            case AstNode::Type::OsClipSet:       return &clipSet;
            case AstNode::Type::OsType:          return &osType;
            case AstNode::Type::OsNotify:        return &notify;
            case AstNode::Type::OsOpen:          return &osOpen;
            case AstNode::Type::OsLoad:          return &load;
            case AstNode::Type::OsSave:          return &save;
            case AstNode::Type::OsPlay:          return &play;
            case AstNode::Type::OsSpawn:         return tag == "at" ? &spawnAt : &spawn;
            case AstNode::Type::OsWait:          return &wait;
            case AstNode::Type::OsKill:          return &kill;
            case AstNode::Type::OsInjectDll:     return &injectDll;
            case AstNode::Type::OsInject:        return &inject;
            case AstNode::Type::OsWhich:         return &which;
            case AstNode::Type::OsUnsetenv:      return &unsetenv;
            case AstNode::Type::OsChdir:         return &chdir;
            case AstNode::Type::OsMessageBox:    return &messagebox;
            case AstNode::Type::OsExit:          return &exitRow;
            case AstNode::Type::OsSetenv:        return &setenv;
            // os.system in statement position and in value position are two
            // node types for one builtin, so they share the one row.
            case AstNode::Type::OsSystem:
            case AstNode::Type::OsExec:          return &system;
            case AstNode::Type::OsGetProcessId:  return &pid;
            case AstNode::Type::FileRead:        return &fileRead;
            case AstNode::Type::FileWrite:       return &fileWrite;
            case AstNode::Type::FileAppend:      return &fileAppend;
            case AstNode::Type::FileExists:      return &fileExists;
            case AstNode::Type::FileMkdir:       return &fileMkdir;
            case AstNode::Type::TimeSleep:       return &sleepRow;
            case AstNode::Type::RandomInt:       return &randomInt;
            case AstNode::Type::RandomSeed:      return &randomSeed;
            default: return nullptr;
        }
    }

    // The number of parameters a row names, and whether it takes more of the
    // last one. A trailing '*' is the repeat: os.spawn(prog[, arg...]).
    static size_t builtinRowArity(const char* kinds, bool* variadic) {
        std::string k(kinds ? kinds : "");
        const bool rep = !k.empty() && k.back() == '*';
        if (variadic) *variadic = rep;
        return rep ? k.size() - 1 : k.size();
    }

    // The first row for `method` that can hold `argc` arguments, or the first
    // row for it at all if none can (the parser's arity rules run earlier, so
    // that means a form this table does not know).
    static const BuiltinArgRow* findBuiltinArgRow(const BuiltinArgRow* rows,
                                                  const std::string& method, size_t argc) {
        const BuiltinArgRow* first = nullptr;
        for (const BuiltinArgRow* r = rows; r->call; ++r) {
            if (method != r->method) continue;
            if (!first) first = r;
            bool variadic = false;
            const size_t arity = builtinRowArity(r->kinds, &variadic);
            if (variadic || argc <= arity) return r;
        }
        return first;
    }

    // The parameter names, read out of the signature text so a row cannot
    // name one thing and check another. "gfx.blit(x, y, src[, w, h])" gives
    // x, y, src, w, h.
    static std::vector<std::string> builtinParamNames(const char* call) {
        std::vector<std::string> names;
        std::string s(call ? call : "");
        const size_t open = s.find('(');
        if (open == std::string::npos) return names;
        std::string cur;
        for (size_t i = open + 1; i < s.size(); i++) {
            const char c = s[i];
            if (c == ',' || c == ')') {
                if (!cur.empty()) names.push_back(cur);
                cur.clear();
                if (c == ')') break;
                continue;
            }
            if (c == ' ' || c == '[' || c == ']' || c == '.') continue;
            cur += c;
        }
        if (!cur.empty()) names.push_back(cur);
        return names;
    }

    static char builtinArgKind(const char* kinds, size_t i) {
        bool variadic = false;
        const size_t arity = builtinRowArity(kinds, &variadic);
        if (arity == 0) return '.';
        if (i < arity) return kinds[i];
        return variadic ? kinds[arity - 1] : '.';
    }

    // Anything that reaches an int or double parameter on its own. char and
    // bool are in because C++ promotes them; float is in because narrowing to
    // an int is a conversion the language allows, the same as C's.
    static bool semArgIsNumber(const std::string& t) {
        return nexaIsNumericIntType(t) || nexaIsFloatType(t) || t == "char" || t == "bool";
    }

    static bool semArgKindAccepts(char kind, const std::string& t) {
        switch (kind) {
            case 'n': return semArgIsNumber(t);
            case 't': return t == "string";
            case 'x': return t == "string" || semArgIsNumber(t);
            case 'h': return t == "[]string";
            case 'l': return t == "[]string";
            case 'L': return t == "[][]string";
            case 's': return t == "struct:HttpServer";
            case 'r': return t == "struct:HttpRequest";
            default: return true;
        }
    }

    static const char* semArgKindWants(char kind) {
        switch (kind) {
            case 'n': return "a number";
            case 't': return "text";
            case 'x': return "text or a number";
            case 'h': return "a []string of header lines";
            case 'l': return "a []string of items";
            case 'L': return "a [][]string of rows";
            case 's': return "an http.localhost() server";
            case 'r': return "an http.accept() request";
            default: return nullptr;
        }
    }

    // struct:/enum: keep a struct name apart from a plain type inside the
    // transpiler; the user wrote HttpServer, not struct:HttpServer. Stripped
    // wherever they appear, since a tag can be nested: a Result of a struct
    // comes through as Result[struct:HttpServer].
    static std::string semTypeWithoutTags(const std::string& t) {
        std::string out = t;
        for (const char* tag : {"struct:", "enum:"}) {
            const std::string s(tag);
            for (size_t at = out.find(s); at != std::string::npos; at = out.find(s, at)) {
                out.erase(at, s.size());
            }
        }
        return out;
    }

    // What the user wrote, in the words they wrote it in. The two categories
    // they think in get the words; anything else is named by its own type.
    static std::string semArgGot(const std::string& t) {
        if (t == "string") return "text";
        if (semArgIsNumber(t)) return "a number";
        if (t == "void") return "nothing";
        return "'" + semTypeWithoutTags(t) + "'";
    }

    void semCheckBuiltinArgRow(const AstNode& e, const BuiltinArgRow* row) const {
        if (!row) return;
        const std::vector<std::string> names = builtinParamNames(row->call);
        bool variadic = false;
        builtinRowArity(row->kinds, &variadic);
        for (size_t i = 0; i < e.children.size(); i++) {
            const char kind = builtinArgKind(row->kinds, i);
            const char* wants = semArgKindWants(kind);
            if (!wants) continue;
            const std::string t = inferExprNexaType(e.children[i]);
            if (t.empty() || semArgKindAccepts(kind, t)) continue;
            // The trailing name repeats with its letter: the third key of
            // crypto.xor(data, key...) is still a key.
            std::string name = "argument " + std::to_string(i + 1);
            if (i < names.size()) name = names[i];
            else if (variadic && !names.empty()) name = names.back();
            semError(e, std::string(row->call) + " expects " + wants + " for " + name +
                ", but got " + semArgGot(t));
        }
    }

    // Reached for every node in the walk; the namespaces with known
    // signatures answer, everything else falls straight through.
    //
    // Only run when Nexa can see every type in the program. With inline C++ or
    // a C++ header in play a name can be declared somewhere this walk cannot
    // read, and inferExprNexaType answers "int" for a name it does not know --
    // which would read as a number handed to a text parameter. That is the
    // same condition, for the same reason, as the undefined-name check.
    void semCheckBuiltinArgTypes(const AstNode& e) const {
        if (!semNameChecks_) return;
        switch (e.type) {
            case AstNode::Type::GfxCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(gfxArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::Gfx3dCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(gfx3dArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::UiCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(uiArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::MathCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(mathArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::PhysicsCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(physicsArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::RandomCall:
                if (e.value == "float" || e.value == "chance") {
                    semCheckBuiltinArgRow(e, findBuiltinArgRow(randomArgRows(), e.value, e.children.size()));
                }
                break;
            case AstNode::Type::HttpCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(httpArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::TcpCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(tcpArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::UpnpCall:
                if (e.value != "external_ip") {
                    semCheckBuiltinArgRow(e, findBuiltinArgRow(upnpArgRows(), e.value, e.children.size()));
                }
                break;
            case AstNode::Type::UdpCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(udpArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::FileCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(fileArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::CryptoCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(cryptoArgRows(), e.value, e.children.size()));
                break;
            case AstNode::Type::TermCall:
                semCheckBuiltinArgRow(e, findBuiltinArgRow(termArgRows(), e.value, e.children.size()));
                break;
            default:
                semCheckBuiltinArgRow(e, nodeArgRow(e.type, e.value));
                break;
        }
    }

    // Element types the slice algorithms are documented to work on
    // (SYNTAX/Core.txt, SLICE ALGORITHMS). Ordering needs `<`, summing needs
    // `+=` and a zero; a struct, a map, a nested slice or a Result has none of
    // those, and is caught here rather than inside the emitted lambda.
    //
    // Some rejected types would in fact compile -- a scoped enum compares, and
    // std::vector compares lexicographically, so []Color and [][]int would both
    // build. They are still refused: the set the compiler accepts and the set
    // SYNTAX/ promises are the same set, and widening it later is additive.
    static bool sliceElemIsOrderable(const std::string& elem) {
        return nexaIsNumericIntType(elem) || nexaIsFloatType(elem) || elem == "string" ||
               elem == "char" || elem == "bool";
    }

    static bool sliceElemIsSummable(const std::string& elem) {
        return nexaIsNumericIntType(elem) || nexaIsFloatType(elem);
    }

    // Can the receiver of an in-place method be written back to? A variable, a
    // field, an element and a pointee all name storage that outlives the call;
    // a slice copy (xs[1:4]), a split, or a function's return value is a
    // temporary, and sorting one sorts something nothing else can see.
    //
    // This is what makes xs[1:4].sort() worth refusing rather than emitting: it
    // reads like "sort that range of xs", and there is no way to make it mean
    // that -- xs[1:4] is a copy by the time any method sees it.
    static bool exprIsStorableReceiver(const AstNode& e) {
        switch (e.type) {
            case AstNode::Type::ExprVarRef:
            case AstNode::Type::ExprDeref:
                return true;
            case AstNode::Type::ExprMember:
            case AstNode::Type::ExprArrayIndex:
                return !e.children.empty() && exprIsStorableReceiver(e.children[0]);
            default:
                return false;
        }
    }

    // A Nexa type as the user wrote it. The tables carry a struct as
    // 'struct:Point' and an enum as 'enum:Color' to keep them apart from a
    // plain name, but a diagnostic quoting '[]struct:Point' is quoting a
    // spelling that appears nowhere in the program.
    static std::string nexaTypeForMessage(const std::string& t) {
        std::string s = t;
        for (const char* tag : {"struct:", "enum:"}) {
            const size_t n = std::string(tag).size();
            size_t p;
            while ((p = s.find(tag)) != std::string::npos) s.erase(p, n);
        }
        return s;
    }

    // sort / sort_desc / reverse / remove / join / min / max / sum on a slice
    // whose elements cannot take the operation. Without this the user's reward
    // for pts.sort() on a []Point is a page of clang errors pointing into
    // generated code they never wrote -- the same reasoning as semCheckGfxPoly.
    void semCheckSliceAlgo(const AstNode& e) const {
        if (e.initValue != "." || e.children.empty()) return;
        const std::string& m = e.value;
        // The in-place ones added with the algorithms. push/pop/insert/clear
        // are deliberately not here: pop and insert on a temporary already
        // fail, and push and clear already compile to a discarded no-op, so
        // either way that is established behaviour and not this check's to
        // change.
        const bool inPlace = (m == "sort" || m == "sort_desc" || m == "sort_by" || m == "reverse" ||
                              m == "remove");
        if (!inPlace && m != "min" && m != "max" && m != "sum" && m != "join") {
            return;
        }
        std::string recvT = inferExprNexaType(e.children[0]);
        if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
        // Only a known slice reaches the slice emit at all; anything else is a
        // user's own method that happens to share the name, or a receiver whose
        // type inference did not reach, and neither is ours to complain about.
        if (!nexaIsSliceType(recvT)) return;
        const std::string elem = nexaSliceElem(recvT);
        const std::string who = exprRootVarName(e.children[0]);
        const std::string subject = who.empty() ? std::string("the receiver") : who;
        const std::string shown = nexaTypeForMessage(recvT);
        if (inPlace && !exprIsStorableReceiver(e.children[0])) {
            semError(e, "." + m + "() changes the slice in place, so it needs a slice "
                "you can name -- a variable, a field or an element. A slice copy like "
                "xs[1:4], a split, or a function's return value is a temporary, and "
                "reordering one changes nothing");
        }
        // reverse and remove move elements without looking at them, and sort_by
        // compares with the function it is given, so any element type will do;
        // the rest need `<` or `+=`.
        if (m == "reverse" || m == "remove" || m == "sort_by") return;
        if (m == "join") {
            if (elem == "string") return;
            semError(e, ".join(sep) expects []string, but " + subject + " is '" + shown + "'");
        }
        if (m == "sum") {
            if (sliceElemIsSummable(elem)) return;
            semError(e, ".sum() expects []int or []float, but " + subject +
                " is '" + shown + "'");
        }
        if (sliceElemIsOrderable(elem)) return;
        semError(e, "." + m + "() expects []int, []float or []string, but " + subject +
            " is '" + shown + "'");
    }

    void semCheckNameUse(const AstNode& at, const std::string& name) {
        if (!semNameChecks_ || name.empty()) return;
        if (!sameFileScope(name, at.srcFile)) {
            if (privateDeclFile_.count(name)) {
                semError(at, privateDeclMessage(name));
            }
            bool local = false;
            for (size_t i = 1; i < nexaDeclStack_.size(); ++i) {
                if (nexaDeclStack_[i].count(name)) { local = true; break; }
            }
            if (!local) {
                semError(at, "'" + name + "' is in another file; use that file's name");
            }
        }
        if (!lookupNexaDecl(name).empty()) return;
        if (name == "self" || name == "null" || name == "true" || name == "false") return;
        if (hasNexaFnNamed(name)) return;          // a function used as a value
        if (enumCppNames_.count(name)) return;     // bare enum type name
        if (genericEnums_.count(nexaTypeAppBase(name))) return;
        if (structCppNames_.count(name)) return;   // bare struct type name
        if (genericStructs_.count(nexaTypeAppBase(name))) return;
        semError(at, "Undefined variable '" + name + "'" + nameSuggestion(name, at.srcFile, true));
    }

    // " (did you mean 'Green'?)" for a variant enum `en` does not have, or "".
    std::string variantSuggestion(const std::string& en, const std::string& v) const {
        NexaSuggest near(v);
        auto it = enumVariants_.find(en);
        if (it != enumVariants_.end()) {
            for (const std::string& c : it->second) near.consider(c);
        }
        return near.text();
    }

    // " (did you mean 'count'?)" for a name nothing declares, from the names in
    // scope, the functions and (for a value) the type names. Only built while
    // an error message is.
    std::string nameSuggestion(const std::string& name, const std::string& file, bool values) const {
        NexaSuggest near(name);
        auto ok = [&](const std::string& c) {
            if (c.find('.') != std::string::npos || !sameFileScope(c, file)) return;
            near.consider(c);
        };
        for (size_t i = nexaDeclStack_.size(); i-- > 0;) {
            for (const auto& kv : nexaDeclStack_[i]) ok(kv.first);
        }
        for (const FnOverloadSlot& sl : fnOverloadSlots_) ok(sl.name);
        if (values) {
            for (const auto& kv : enumCppNames_) ok(kv.first);
            for (const auto& kv : structCppNames_) ok(kv.first);
        }
        return near.text();
    }

    void semCheckMemberAccess(const AstNode& e) {
        if (e.children.empty()) return;
        const AstNode& base = e.children[0];
        if (base.type == AstNode::Type::ExprVarRef && lookupNexaDecl(base.value).empty()) {
            std::string ename = base.value;
            const std::string applied = enumMemberUseName(e);
            if (!applied.empty()) ename = applied;
            auto ev = enumVariants_.find(ename);
            if (ev == enumVariants_.end() && genericEnums_.count(nexaTypeAppBase(base.value))) {
                const AstNode& tmpl = *genericEnums_[nexaTypeAppBase(base.value)];
                bool known = false;
                for (const std::string& v : tmpl.paramNames) if (v == e.value) known = true;
                if (!known) {
                    NexaSuggest near(e.value);
                    for (const std::string& v : tmpl.paramNames) near.consider(v);
                    semError(e, "Unknown enum variant '" + e.value + "'" + near.text() + " for '" + base.value + "'");
                }
                for (const AstNode& c : tmpl.children) {
                    if (c.type == AstNode::Type::EnumVariant && c.value == e.value && !c.paramNames.empty()) {
                        semError(e, e.value + " has fields; write " + base.value + "." + e.value + " { ... }");
                    }
                }
                // Option.None with no type beside it is refused when the type is needed.
                return;
            }
            if (ev != enumVariants_.end()) {
                if (!ev->second.count(e.value)) {
                    NexaSuggest near(e.value);
                    for (const std::string& v : ev->second) near.consider(v);
                    semError(e, "Unknown enum variant '" + e.value + "'" + near.text() + " for '" + ename + "'");
                }
                if (!enumPayloadFields(ename, e.value).empty()) {
                    semError(e, e.value + " has fields; write " + ename + "." + e.value + " { ... }");
                }
                return;  // Enum.Variant: the base names a type, not a variable
            }
        }
        semExpr(base);
        std::string baseT = inferExprNexaType(base);
        if (isPointerType(baseT)) baseT = pointerPointeeType(baseT);
        if (isTypeVar(baseT)) {
            auto bit = semTypeParamBound_.find(typeVarName(baseT));
            if (bit != semTypeParamBound_.end()) baseT = "shape:" + bit->second;
        }
        if (isShapeType(baseT)) {
            semError(e, shapeNameFromDecl(baseT) + " names functions, so it has no field '" + e.value + "'");
        }
        if (isEnumDeclType(baseT) && enumHasPayload(enumNameFromDecl(baseT))) {
            const std::string en = enumNameFromDecl(baseT);
            if (base.type == AstNode::Type::ExprVarRef && !payloadSem_.empty() &&
                payloadSem_.back().nexaVar == base.value && payloadSem_.back().en == en) {
                for (const EnumField& f : enumPayloadFields(en, payloadSem_.back().variant)) {
                    if (f.name == e.value) return;
                }
                NexaSuggest near(e.value);
                for (const EnumField& f : enumPayloadFields(en, payloadSem_.back().variant)) near.consider(f.name);
                semError(e, payloadSem_.back().variant + " has no field '" + e.value + "'" + near.text());
            }
            std::string where;
            auto it = enumPayload_.find(en);
            if (it != enumPayload_.end()) {
                for (const auto& vf : it->second) {
                    for (const EnumField& f : vf.second) {
                        if (f.name == e.value) { where = en + "." + vf.first; break; }
                    }
                    if (!where.empty()) break;
                }
            }
            if (where.empty()) {
                NexaSuggest near(e.value);
                if (it != enumPayload_.end()) {
                    for (const auto& vf : it->second) {
                        for (const EnumField& f : vf.second) near.consider(f.name);
                    }
                }
                semError(e, en + " has no field '" + e.value + "'" + near.text());
            }
            semError(e, e.value + " is there in case " + where);
        }
        if (!isStructDeclType(baseT)) return;  // not a known Nexa struct: no opinion
        const std::string sname = structNameFromDecl(baseT);
        auto fields = structFields_.find(sname);
        if (fields == structFields_.end()) return;
        if (fields->second.count(e.value)) {
            semCheckStructMemberPriv(e, sname, e.value);
            return;
        }
        auto methods = structMethods_.find(sname);
        if (methods != structMethods_.end() && methods->second.count(e.value)) {
            semCheckStructMemberPriv(e, sname, e.value);
            return;
        }
        // Only members this code may use: a priv one from another file is no help.
        NexaSuggest near(e.value);
        const std::string use = (e.srcFile.empty() && semLoc_) ? semLoc_->srcFile : e.srcFile;
        const std::string selfT = lookupNexaDecl("self");
        const bool inside = isStructDeclType(selfT) && structNameFromDecl(selfT) == sname;
        auto offer = [&](const std::string& m) {
            if (inside || sameStructMemberScope(sname, m, use)) near.consider(m);
        };
        for (const auto& kv : fields->second) offer(kv.first);
        if (methods != structMethods_.end()) {
            for (const auto& kv : methods->second) offer(kv.first);
        }
        semError(e, "Struct '" + sname + "' has no field '" + e.value + "'" + near.text());
    }

    // An integer literal written where a declared integer type takes it -- a typed let, an
    // assignment, an argument, a return, a struct field -- that the type cannot hold. It
    // used to wrap without a word (let b: short = 70000 was 4464). A hex or octal literal that fits
    // the unsigned type of the same width is a bit pattern (0xFFFFFFFF in an int) and stays.
    void semCheckIntLiteralFits(const AstNode& e, std::string t, const std::string& place) {
        if (e.type != AstNode::Type::ExprIntLiteral || t.empty()) return;
        const NexaIntRange r = nexaIntTypeRange(t);
        if (!r.valid) return;
        const IntLiteralText lit = parseIntLiteralText(e.value);
        if (!lit.valid) return;
        const bool fits = lit.negative ? lit.magnitude <= r.maxNegMagnitude : lit.magnitude <= r.maxValue;
        if (fits) return;
        if (!lit.negative && lit.base != 10 && r.maxNegMagnitude != 0 && lit.magnitude <= r.maxValue * 2 + 1) return;
        std::string range = (r.maxNegMagnitude ? "-" + std::to_string(r.maxNegMagnitude) : std::string("0")) +
                            " to " + std::to_string(r.maxValue);
        const std::string what = t;
        const char* art = (what[0] == 'i' || what[0] == 'u') ? "an " : "a ";
        semError(e, e.value + " does not fit " + place + ", " + art + what + " (" + range + ")");
    }

    // f(70000) with f's parameter a short: the literal arguments of a call to the one
    // function of that name, or to a struct's method. An overloaded name is chosen by its
    // arguments' types, and a generic one takes the literal's, so both are left alone.
    void semCheckCallLiterals(const AstNode& e) {
        const AstNode* fn = nullptr;
        size_t first = 0;  // e.children index of the first argument
        if ((e.initValue == "." || e.initValue == "->") && !e.children.empty()) {
            std::string recvT = inferExprNexaType(e.children[0]);
            if (isPointerType(recvT)) recvT = pointerPointeeType(recvT);
            if (!isStructDeclType(recvT)) return;
            auto mit = structMethods_.find(structNameFromDecl(recvT));
            if (mit == structMethods_.end()) return;
            auto fit = mit->second.find(e.value);
            if (fit == mit->second.end() || !fit->second) return;
            fn = fit->second;
            first = 1;
        } else if (e.initValue.empty()) {
            size_t n = 0;
            for (const FnOverloadSlot& sl : fnOverloadSlots_) {
                if (sl.name != e.value) continue;
                n++;
                fn = &ast_[sl.astIndex];
            }
            if (n != 1) return;
        }
        if (!fn || fnHasTypeParams(*fn) || fn->isVariadic) return;
        for (size_t i = first; i < e.children.size(); i++) {
            const size_t p = i - first;
            if (p >= fn->paramNames.size()) break;
            semCheckIntLiteralFits(e.children[i], canonicalParamType(*fn, p), "'" + fn->paramNames[p] + "' of " + e.value);
        }
    }

    // Why a value of type t cannot be printed, or "" when it can. Slices and maps print as
    // [1, 2] and {"a": 1}, a plain enum as its case; a struct, a Result, an Option or an
    // enum with fields has no form of its own, nor a list or map holding one. Said here:
    // what reached clang instead was a C++ error about the printing code.
    std::string semNoPrintedForm(const std::string& t) const {
        if (t.empty()) return std::string();
        if (isStructDeclType(t)) return "a " + structNameFromDecl(t) + " struct has no printed form -- print its fields";
        if (nexaIsResultType(t)) return "a Result has no printed form -- print r.value() or r.error() (r.ok() says which)";
        if (t.rfind("enum:", 0) == 0) {
            const std::string en = t.substr(5);
            if (en.rfind("Option[", 0) == 0 || en == "Option") {
                return "an Option has no printed form -- print o.value() or o.or(fallback) (o.is_some() says which), or match it";
            }
            auto it = enumPayload_.find(en);
            if (it != enumPayload_.end() && !it->second.empty()) {
                return "enum " + en + " has cases with fields, so it has no printed form -- match it and print the fields";
            }
            return std::string();
        }
        if (nexaIsSliceType(t)) return semNoPrintedForm(nexaSliceElem(t));
        if (nexaIsMapType(t)) {
            std::string k, v;
            if (!nexaSplitMapType(t, k, v)) return std::string();
            std::string why = semNoPrintedForm(k);
            return why.empty() ? semNoPrintedForm(v) : why;
        }
        return std::string();
    }

    // Coarse type category used only for the "clearly incompatible" initializer check.
    // "" means "cannot tell from the syntax", which suppresses the diagnosis.
    static std::string semCategoryOfType(const std::string& t) {
        if (t == "string") return "string";
        if (nexaIsFloatType(t)) return "float";
        if (t == "bool") return "bool";
        if (t == "char") return "char";
        if (nexaIsNumericIntType(t)) return "int";
        if (nexaIsSliceType(t)) return "slice";
        if (isStructDeclType(t)) return "struct";
        return "";
    }

    static bool semIsScalarCat(const std::string& c) {
        return c == "int" || c == "float" || c == "char" || c == "bool";
    }

    // Every key and every value of a map literal fits the map's key and value
    // type: the one it was written for, else its first pair's.
    void semCheckMapLiteral(const AstNode& e) {
        const std::string t = mapLiteralNexaType(e);
        std::string k, v;
        if (!nexaIsMapType(t) || !nexaSplitMapType(t, k, v)) {
            semError(e, "an empty map literal {} needs a type: write it where one is named, "
                        "as in let m: map[string]int = {};");
            return;
        }
        for (size_t i = 0; i < e.children.size(); i++) {
            const bool key = i % 2 == 0;
            const std::string want = key ? k : v;
            const std::string wc = semCategoryOfType(want), gc = semCategoryOfExpr(e.children[i]);
            if (wc.empty() || gc.empty() || wc == gc || (semIsScalarCat(wc) && semIsScalarCat(gc))) continue;
            semError(e.children[i], std::string("this ") + nexaTypeForMessage(t) + " holds " +
                nexaTypeForMessage(want) + (key ? " keys" : " values") + ", and this " +
                (key ? "key" : "value") + " is " + (gc == "slice" ? std::string("a list") : withArticle(gc)));
        }
    }

    std::string semCategoryOfExpr(const AstNode& e) const {
        switch (e.type) {
            case AstNode::Type::ExprStringLiteral: return "string";
            case AstNode::Type::ExprIntLiteral: return "int";
            case AstNode::Type::ExprFloatLiteral: return "float";
            case AstNode::Type::ExprCharLiteral: return "char";
            case AstNode::Type::ExprBoolLiteral: return "bool";
            case AstNode::Type::ExprArrayLiteral: return "slice";
            case AstNode::Type::ExprStructLit: return "struct";
            case AstNode::Type::ExprVarRef: return semCategoryOfType(lookupNexaDecl(e.value));
            case AstNode::Type::ExprAdd: {
                if (e.children.size() != 2) return "";
                const std::string a = semCategoryOfExpr(e.children[0]);
                const std::string b = semCategoryOfExpr(e.children[1]);
                if (a == "string" || b == "string") return "string";  // concatenation
                return "";
            }
            default: {
                // What the transpiler infers for anything else (lines[0], a call, a
                // method). "int" is also its guess when it cannot see in, so only a
                // string or a struct answer is taken as definite.
                if (semMaybeForeign(e)) return "";
                const std::string t = inferExprNexaType(e);
                if (t == "string") return "string";
                if (isStructDeclType(t)) return "struct";
                return "";
            }
        }
    }

    // `let x: T = init` where T and init have definite, incompatible categories.
    // Numeric widening/narrowing (int <-> float <-> char <-> bool) is left alone:
    // those are the implicit conversions Nexa already supports.
    void semCheckVariableInit(const AstNode& v) {
        if (v.declType.empty() || v.initUninitialized || v.isFixedArray) return;
        const std::string declCat = semCategoryOfType(v.declType);
        if (declCat.empty()) return;

        std::string initCat;
        if (!v.children.empty()) {
            initCat = semCategoryOfExpr(v.children[0]);
        } else if (v.initFromReadln || v.initFromFileRead) {
            initCat = "string";
        } else if (v.initFromDllLoad) {
            return;
        }
        if (!semCatsClash(declCat, initCat)) return;
        semError(v, "Type mismatch: '" + v.value + "' is declared " + semTypeLabel(v.declType) +
                    " but the initializer is " + semCatLabel(initCat) + semConvertHint(declCat, initCat));
    }

    // A number read from text is the usual case: say how to turn it into one.
    static std::string semConvertHint(const std::string& want, const std::string& got) {
        if (got != "string") return "";
        if (want == "int") return "; convert it with io.to_int(...) or io.parse_int(...)";
        if (want == "float") return "; convert it with io.to_float(...) or io.parse_float(...)";
        return "";
    }

    // `let x;` with no type takes what it is given (it is a string in C++, the
    // checker's record says int): such names, at any depth, are not checked.
    std::set<std::string> semLooseNames_;
    void semNoteLooseNames(const AstNode& n) {
        if (n.type == AstNode::Type::Variable && n.initUninitialized && n.declType.empty()) {
            semLooseNames_.insert(n.value);
        }
        for (const AstNode& c : n.children) semNoteLooseNames(c);
    }

    static bool semCatsClash(const std::string& want, const std::string& got) {
        if (want.empty() || got.empty() || want == got) return false;
        return !(semIsScalarCat(want) && semIsScalarCat(got));  // implicit numeric conversion
    }

    // `x = value` where x's type and the value's are clearly incompatible, as for a
    // `let`: name = lines[0] into an int would otherwise reach clang as C++ errors.
    void semCheckAssignValue(const AstNode& s) {
        if (s.children.size() != 1 || semLooseNames_.count(s.value)) return;
        const std::string t = lookupNexaDecl(s.value);
        const std::string want = semCategoryOfType(t);
        const std::string got = semCategoryOfExpr(s.children[0]);
        if (!semCatsClash(want, got)) return;
        semError(s, "Type mismatch: '" + s.value + "' is " + semTypeLabel(t) +
                    " and cannot be assigned " + semCatLabel(got) + semConvertHint(want, got));
    }

    static std::string semTypeLabel(const std::string& t) {
        if (isStructDeclType(t)) return "struct " + structNameFromDecl(t);
        return "'" + t + "'";
    }

    static std::string semCatLabel(const std::string& c) {
        if (c == "slice") return "an array";
        if (c == "struct") return "a struct value";
        if (c == "int") return "an integer";
        return "a " + c;
    }

    static bool isStructDeclType(const std::string& declType) {
        return declType.size() >= 7 && declType.compare(0, 7, "struct:") == 0;
    }
    static bool isEnumDeclType(const std::string& declType) {
        return declType.size() >= 5 && declType.compare(0, 5, "enum:") == 0;
    }
    static bool isPointerType(const std::string& t) {
        return !t.empty() && t[0] == '*';
    }
    static std::string pointerPointeeType(const std::string& t) {
        if (!isPointerType(t)) return t;
        return t.substr(1);
    }
    static std::string structNameFromDecl(const std::string& declType) {
        return declType.substr(7);
    }
    static std::string enumNameFromDecl(const std::string& declType) {
        return declType.substr(5);
    }
    std::string nexaIndexResultType(const std::string& baseT) const {
        if (isPointerType(baseT)) return pointerPointeeType(baseT);
        if (nexaIsSliceType(baseT)) return nexaSliceElem(baseT);
        if (nexaIsMapType(baseT)) {
            std::string k, v;
            if (nexaSplitMapType(baseT, k, v)) return v;
        }
        if (baseT == "json") return "json";
        if (baseT == "string") return "char";
        if (isStructDeclType(baseT)) return baseT;
        if (nexaIsIntegerType(baseT) || baseT == "bool" || nexaIsFloatType(baseT)) return baseT;
        return "int";
    }
    bool enumHasPayload(const std::string& en) const {
        auto it = enumPayload_.find(en);
        return it != enumPayload_.end() && !it->second.empty();
    }
    std::vector<EnumField> enumPayloadFields(const std::string& en, const std::string& variant) const {
        auto it = enumPayload_.find(en);
        if (it == enumPayload_.end()) return {};
        auto v = it->second.find(variant);
        if (v == it->second.end()) return {};
        return v->second;
    }
    int enumVariantIndex(const std::string& en, const std::string& variant) const {
        auto it = enumOrder_.find(en);
        if (it == enumOrder_.end()) return 0;
        for (size_t i = 0; i < it->second.size(); i++) if (it->second[i] == variant) return (int)i;
        return 0;
    }
    std::string enumFieldCpp(const std::string& en, const std::string& variant, const std::string& field) const {
        return "__f" + std::to_string(enumVariantIndex(en, variant)) + "_" + field;
    }
    // A pointer does not. A slice, a map or a Result does: the enum would contain itself.
    bool typeContainsEnumValue(const std::string& t, const std::string& en) const {
        if (t.empty() || isPointerType(t)) return false;
        if (isEnumDeclType(t)) return enumNameFromDecl(t) == en;
        if (nexaIsSliceType(t)) return typeContainsEnumValue(nexaSliceElem(t), en);
        if (nexaIsResultType(t)) return typeContainsEnumValue(nexaResultInner(t), en);
        if (nexaIsMapType(t)) {
            std::string k, v;
            return nexaSplitMapType(t, k, v) && (typeContainsEnumValue(k, en) || typeContainsEnumValue(v, en));
        }
        return false;
    }
    std::string emitPayloadCtor(const std::string& en, const std::string& variant,
                                const std::vector<std::pair<std::string, std::string>>& assigns) const {
        const std::string cpp = enumCppNames_.at(en);
        // Some(half(x)): a value that can throw is worked out before the helper (ownHoist).
        std::vector<std::string> vals;
        for (const auto& a : assigns) vals.push_back(a.second);
        std::string hoist;
        if (ownErrors_) {
            bool any = false;
            for (const std::string& v : vals) any = any || v.find("/*__nexa_chk*/") != std::string::npos;
            if (any) {
                hoist = "({ ";
                for (std::string& v : vals) {
                    const std::string name = "__nexa_h" + std::to_string(errCounter_++);
                    hoist += "auto&& " + name + " = " + v + "; ";
                    v = name;
                }
            }
        }
        std::string s = lamOpen() + " " + cpp + " __n = {}; __n.__tag = " +
            std::to_string(enumVariantIndex(en, variant)) + ";";
        for (size_t i = 0; i < assigns.size(); i++) {
            s += " __n." + enumFieldCpp(en, variant, assigns[i].first) + " = " + vals[i] + ";";
        }
        s += " return __n; })()";
        return hoist.empty() ? s : hoist + s + "; })";
    }
    std::string enumPrintfCast(const std::string& ntype, const std::string& expr) const {
        if (isEnumDeclType(ntype) && enumHasPayload(enumNameFromDecl(ntype)))
            return "static_cast<int>((" + expr + ").__tag)";
        return "static_cast<int>(" + expr + ")";
    }
    bool enumExprIsPayload(const AstNode& e) const {
        if (e.type == AstNode::Type::ExprEnumLit) return enumHasPayload(enumLitUseName(e));
        if (e.type == AstNode::Type::ExprVarRef) {
            const std::string t = lookupNexaDecl(e.value);
            return isEnumDeclType(t) && enumHasPayload(enumNameFromDecl(t));
        }
        if (e.type == AstNode::Type::ExprMember && !e.children.empty() &&
            e.children[0].type == AstNode::Type::ExprVarRef &&
            lookupNexaDecl(e.children[0].value).empty()) {
            const std::string applied = enumMemberUseName(e);
            return enumHasPayload(applied.empty() ? e.children[0].value : applied);
        }
        return false;
    }

    std::string nexaTypeToCpp(const std::string& t) const {
        if (t.find("typevar:") != std::string::npos) {
            size_t p = t.find("typevar:");
            size_t b = p + 8, e = b;
            while (e < t.size() && (std::isalnum((unsigned char)t[e]) || t[e] == '_')) e++;
            throw std::runtime_error(t.substr(b, e - b) + " has no value to take its type from");
        }
        if (isShapeType(t) || (isPointerType(t) && isShapeType(pointerPointeeType(t)))) {
            const std::string n = isShapeType(t) ? shapeNameFromDecl(t) : shapeNameFromDecl(pointerPointeeType(t));
            throw std::runtime_error(n + " names functions, so it is not a value you can store");
        }
        if (isPointerType(t)) {
            return nexaTypeToCpp(pointerPointeeType(t)) + "*";
        }
        if (t == "int") return "int";
        if (t == "string") return "std::string";
        if (t == "bool") return "bool";
        if (t == "float") return "double";
        if (t == "float32") return "float";
        if (t == "char") return "char";
        if (t == "unsigned char") return "unsigned char";
        if (t == "unsigned int") return "unsigned int";
        if (t == "short") return "short";
        if (t == "unsigned short") return "unsigned short";
        // 64-bit on every platform: C++ long is 32-bit on Windows and wasm.
        if (t == "long") return "long long";
        if (t == "unsigned long") return "unsigned long long";
        if (t == "size_t") return sizeTCpp();
        if (t == "void") return "void";
        if (t == "null") return "std::nullptr_t";
        if (t == "json") {
            if (!modules_.hasJson()) {
                throw std::runtime_error("Json requires #include <std/json>");
            }
            return "__nexa_json";
        }
        if (nexaIsResultType(t)) {
            return "__nexa_result<" + nexaTypeToCpp(nexaResultInner(t)) + ">";
        }
        if (nexaIsSliceType(t)) {
            return "std::vector<" + nexaTypeToCpp(nexaSliceElem(t)) + ">";
        }
        if (nexaIsMapType(t)) {
            std::string k, v;
            if (!nexaSplitMapType(t, k, v)) throw std::runtime_error("Invalid map type: " + t);
            return "std::map<" + nexaTypeToCpp(k) + ", " + nexaTypeToCpp(v) + ">";
        }
        if (nexaIsFnType(t)) {
            std::vector<std::string> params;
            std::string ret;
            if (!nexaSplitFnType(t, params, ret)) throw std::runtime_error("Invalid fn type: " + t);
            std::string s = "std::function<" + nexaTypeToCpp(ret) + "(";
            for (size_t i = 0; i < params.size(); i++) {
                if (i) s += ", ";
                s += nexaTypeToCpp(params[i]);
            }
            s += ")>";
            return s;
        }
        if (isCppDeclType(t)) return cppNameFromDecl(t);
        if (t.size() >= 7 && t.compare(0, 7, "struct:") == 0) {
            std::string n = t.substr(7);
            auto it = structCppNames_.find(n);
            if (it != structCppNames_.end()) return it->second;
            auto git = genericStructs_.find(n);
            if (git != genericStructs_.end()) {
                throw std::runtime_error(n + " names a type; write " + genericTypeSpell(*git->second));
            }
            if (modules_.hasCppHeader()) return n;
            throw std::runtime_error("Unknown struct type: " + n);
        }
        if (t.size() >= 5 && t.compare(0, 5, "enum:") == 0) {
            std::string n = t.substr(5);
            auto it = enumCppNames_.find(n);
            if (it != enumCppNames_.end()) return it->second;
            auto git = genericEnums_.find(nexaTypeAppBase(n));
            if (git != genericEnums_.end() && n.find('[') == std::string::npos) {
                throw std::runtime_error(n + " names a type; write " + genericTypeSpell(*git->second));
            }
            throw std::runtime_error("Unknown enum type: " + n);
        }
        throw std::runtime_error("Unknown type: " + t);
    }
    // C ABI types for values passed through dll.call / exported DLL functions.
    // std::string cannot cross a statically-linked exe into a shared library.
    std::string dllExportParamCpp(const std::string& t) const {
        if (t == "string") return "const char*";
        return nexaTypeToCpp(t.empty() ? "int" : t);
    }
    std::string nexaTypeToCppExtern(const std::string& t) const {
        if (isPointerType(t)) {
            std::string pt = pointerPointeeType(t);
            if (pt == "char") return "const char*";
            if (pt == "void") return "void*";
            return nexaTypeToCppExtern(pt) + "*";
        }
        if (t == "string") return "const char*";
        if (t == "void") return "void";
        return nexaTypeToCpp(t);
    }
    void emitExternDecl(std::ostream& out, const AstNode& node) const {
        std::string retCpp = node.fnReturnType == "void" ? "void" : nexaTypeToCppExtern(node.fnReturnType);
        out << "extern \"C\" " << retCpp << " " << node.value << "(";
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            if (i > 0) out << ", ";
            std::string ptype = "int";
            if (i < node.paramTypes.size() && !node.paramTypes[i].empty()) {
                ptype = nexaTypeToCppExtern(canonicalParamType(node, i));
            }
            out << ptype << " " << node.paramNames[i];
        }
        if (node.isVariadic) {
            if (!node.paramNames.empty()) out << ", ";
            out << "...";
        }
        out << ");\n";
    }

    bool exprIsEnumLike(const AstNode& e, const std::map<std::string, std::string>& varMap,
                        const std::map<std::string, bool>& varIsEnum) const {
        if (e.type == AstNode::Type::ExprVarRef) {
            auto it = varIsEnum.find(e.value);
            return it != varIsEnum.end() && it->second;
        }
        if (e.type == AstNode::Type::ExprMember && !e.children.empty() && e.children[0].type == AstNode::Type::ExprVarRef) {
            const std::string& base = e.children[0].value;
            if (varMap.find(base) != varMap.end()) return false;
            auto en = enumCppNames_.find(base);
            if (en == enumCppNames_.end()) return false;
            auto ev = enumVariants_.find(base);
            if (ev == enumVariants_.end()) return false;
            return ev->second.count(e.value) != 0;
        }
        return false;
    }

    std::string wrapExprForPrintf(const AstNode& e, const std::string& expr,
                                  const std::map<std::string, std::string>& varMap,
                                  const std::map<std::string, bool>& varIsEnum) const {
        if (exprIsEnumLike(e, varMap, varIsEnum)) {
            if (enumExprIsPayload(e)) return "(" + expr + ").__tag";
            return "static_cast<int>(" + expr + ")";
        }
        return expr;
    }

    // io.println of a slice or map: [1, 2, 3], ["a", "b"], {"k": 1}, nested as
    // deep as the value is. Text inside is quoted, so ["a b"] is one element.
    mutable bool needShow_ = false;

    // A literal's value in decimal, as printf would print it; false when it does not have one
    // printf would agree with (a negative past long long, which C++ wraps).
    static bool intLiteralDecimal(const IntLiteralText& lit, std::string& digits) {
        if (!lit.valid) return false;
        if (lit.negative && lit.magnitude > 9223372036854775808ULL) return false;
        digits = std::to_string(lit.magnitude);
        if (lit.negative && lit.magnitude != 0) digits = "-" + digits;
        return true;
    }
    static constexpr const char* kForeignTextRuntime = R"NEXA_TEXT(#include <cstdio>
#include <string>
#include <type_traits>
[[maybe_unused]] static std::string __nexa_text(const std::string& __s) { return __s; }
[[maybe_unused]] static std::string __nexa_text(const char* __s) { return __s ? std::string(__s) : std::string(); }
[[maybe_unused]] static std::string __nexa_text(char* __s) { return __s ? std::string(__s) : std::string(); }
[[maybe_unused]] static std::string __nexa_text(char __c) { return std::string(1, __c); }
[[maybe_unused]] static std::string __nexa_text(bool __b) { return __b ? "true" : "false"; }
template <class __T>
static typename std::enable_if<std::is_floating_point<__T>::value, std::string>::type __nexa_text(const __T& __v) {
    char __b[32];
    std::snprintf(__b, sizeof(__b), "%g", (double)__v);
    return __b;
}
template <class __T>
static typename std::enable_if<std::is_enum<__T>::value, std::string>::type __nexa_text(const __T& __v) {
    return std::to_string((long long)__v);
}
template <class __T>
static typename std::enable_if<std::is_integral<__T>::value, std::string>::type __nexa_text(const __T& __v) {
    return std::to_string(__v);
}

)NEXA_TEXT";

    // Whether this value's text has to come from its C++ type: a program with a C/C++
    // header or inline C++, and an expression that reaches into it, typed int by guess.
    bool foreignText(const AstNode& e) const {
        if (!hasForeignCode_) return false;
        const std::string t = inferExprNexaType(e);
        return (t.empty() || t == "int") && semMaybeForeign(e);
    }

    // A --debug build checks every slice and string index and stops at a bad one,
    // naming it; a release build indexes unchecked. The check measured free on most
    // code but 5-8x slower on a nested 2D loop, which it keeps from vectorizing
    // (Tests/bench, "grid"). A map, a pointer or anything else passes through.
    static constexpr const char* kIndexCheckRuntime = R"NEXA_IX(#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
[[noreturn]] __attribute__((noinline, cold)) static void __nexa_index_fail(long long __i, unsigned long long __n) {
    std::fflush(stdout);
    std::fprintf(stderr, "index %lld out of range (len %llu)\n", __i, __n);
    std::abort();
}
[[noreturn]] __attribute__((noinline, cold)) static void __nexa_empty_fail(const char* __op) {
    std::fflush(stdout);
    std::fprintf(stderr, "%s on an empty slice\n", __op);
    std::abort();
}
[[noreturn]] __attribute__((noinline, cold)) static void __nexa_remove_fail(long long __i, unsigned long long __n) {
    std::fflush(stdout);
    std::fprintf(stderr, "remove: index %lld out of range (len %llu)\n", __i, __n);
    std::abort();
}
template <class __C, class __I> inline decltype(auto) __nexa_ix(__C&& __c, __I __i) {
    return std::forward<__C>(__c)[__i];
}
template <class __T, class __A, class __I> inline decltype(auto) __nexa_ix(std::vector<__T, __A>& __v, __I __i) {
    if ((unsigned long long)(long long)__i >= __v.size()) __nexa_index_fail((long long)__i, __v.size());
    return __v[(size_t)__i];
}
template <class __T, class __A, class __I> inline decltype(auto) __nexa_ix(const std::vector<__T, __A>& __v, __I __i) {
    if ((unsigned long long)(long long)__i >= __v.size()) __nexa_index_fail((long long)__i, __v.size());
    return __v[(size_t)__i];
}
template <class __I> inline char& __nexa_ix(std::string& __s, __I __i) {
    if ((unsigned long long)(long long)__i >= __s.size()) __nexa_index_fail((long long)__i, __s.size());
    return __s[(size_t)__i];
}
template <class __I> inline const char& __nexa_ix(const std::string& __s, __I __i) {
    if ((unsigned long long)(long long)__i >= __s.size()) __nexa_index_fail((long long)__i, __s.size());
    return __s[(size_t)__i];
}
)NEXA_IX";

    // `base[index]`, checked in a --debug build.
    std::string indexCpp(const std::string& base, const std::string& index) const {
        if (lineDirectives_) return "__nexa_ix(" + base + ", " + index + ")";
        return base + "[" + index + "]";
    }

    static constexpr const char* kShowMarker = "// [nexa:show]";
    // Option.value() on None: an exception a try/catch can catch when the program has
    // one; otherwise say so and stop, as Result.value() on an error does.
    // xs.sort() / xs.sort_desc(), in place: an introsort, one copy per element type.
    //
    // Not std::sort, because <algorithm> is not one of the headers a Nexa program pulls
    // in, and a slice sort is not worth making it one -- the whole point of the emit is
    // that a program includes only what it reaches. Quicksort without recursion: the
    // larger side of each split waits on a fixed stack and the loop goes on with the
    // smaller, so the stack never holds more than log2(n) + 1 ranges. Median-of-three
    // picks the pivot; the partition stops on keys equal to it from both sides, so a
    // slice of few distinct values ([]bool) still splits evenly. Ranges of 24 or fewer
    // are insertion-sorted. A range split more than 2*log2(n) deep is heapsorted, so no
    // input is quadratic. Nothing is allocated; elements are moved, never copied.
    //
    // __D sorts down. Unstable, which is unobservable: a slice of int / float / string /
    // char / bool holds nothing beside the key. Temporaries are value_type, not auto, so
    // a []bool's bit proxies are read as values -- the heapsort this replaced swapped
    // through `auto`, which swapped two references, and sorted [true, false] wrong.
    // A function, not a lambda at each call: a program with several sorts of one
    // element type carries the code once.
    mutable bool needSort_ = false;
    static constexpr const char* kSortMarker = "// [nexa:sort]\n";
    static constexpr const char* kStrMarker = "// [nexa:str]\n";
    // The string methods, each one function in the program, written once if a call
    // reached it. They were a lambda at every call, which the compiler could not
    // share: s.split cost ~1KB a use, s.replace ~600 bytes, s.trim ~500.
    mutable std::set<std::string> strHelpers_;
    std::string useStr(const char* name) const {
        strHelpers_.insert(name);
        return std::string("__nexa_str_") + name;
    }
    static std::string strHelperDef(const std::string& h) {
        // noinline: inlined, each call was a copy again. Every one of these builds or
        // searches a string, which costs far more than the call.
        const char* pre = "[[maybe_unused]] __attribute__((noinline)) static ";
        std::string b;
        if (h == "upper" || h == "lower") {
            // Two of each that change a copy: a temporary is worked on in place, and a
            // variable is copied inside, once, not at every call.
            b = std::string("#include <cctype>\n") + pre + "std::string __nexa_str_" + h +
                "(std::string&& __s) { for (char& __c : __s) __c = (char)std::to" + h +
                "((unsigned char)__c); return std::move(__s); }\n" + pre + "std::string __nexa_str_" + h +
                "(const std::string& __s) { return __nexa_str_" + h + "(std::string(__s)); }\n";
        } else if (h == "trim") {
            b = std::string(pre) + "std::string __nexa_str_trim(const std::string& __s) { size_t __a = __s.find_first_not_of(\" \\t\\n\\r\\f\\v\"); "
                "if (__a == std::string::npos) return std::string(); size_t __b = __s.find_last_not_of(\" \\t\\n\\r\\f\\v\"); return __s.substr(__a, __b - __a + 1); }\n";
        } else if (h == "index_of") {
            b = std::string(pre) + "int __nexa_str_index_of(const std::string& __s, const std::string& __p) { size_t __n = __s.find(__p); return __n == std::string::npos ? -1 : (int)__n; }\n";
        } else if (h == "index_of_from") {
            b = std::string(pre) + "int __nexa_str_index_of_from(const std::string& __s, const std::string& __p, int __f) { if (__f < 0) __f = 0; if ((size_t)__f > __s.size()) return -1; "
                "size_t __n = __s.find(__p, (size_t)__f); return __n == std::string::npos ? -1 : (int)__n; }\n";
        } else if (h == "last_index_of") {
            b = std::string(pre) + "int __nexa_str_last_index_of(const std::string& __s, const std::string& __p) { size_t __n = __s.rfind(__p); return __n == std::string::npos ? -1 : (int)__n; }\n";
        } else if (h == "count") {
            b = std::string(pre) + "int __nexa_str_count(const std::string& __s, const std::string& __p) { if (__p.empty()) return 0; int __c = 0; size_t __i = 0; "
                "while ((__i = __s.find(__p, __i)) != std::string::npos) { __c++; __i += __p.size(); } return __c; }\n";
        } else if (h == "repeat") {
            b = std::string(pre) + "std::string __nexa_str_repeat(const std::string& __s, int __n) { std::string __o; if (__n > 0) __o.reserve(__s.size() * (size_t)__n); "
                "for (int __i = 0; __i < __n; __i++) __o += __s; return __o; }\n";
        } else if (h == "replace") {
            b = std::string(pre) + "std::string __nexa_str_replace(std::string&& __s, const std::string& __f, const std::string& __t) { if (__f.empty()) return std::move(__s); size_t __p = 0; "
                "while ((__p = __s.find(__f, __p)) != std::string::npos) { __s.replace(__p, __f.size(), __t); __p += __t.size(); } return std::move(__s); }\n" +
                pre + "std::string __nexa_str_replace(const std::string& __s, const std::string& __f, const std::string& __t) { return __nexa_str_replace(std::string(__s), __f, __t); }\n";
        } else if (h == "substring") {
            b = std::string(pre) + "std::string __nexa_str_substring(const std::string& __s, int __a, int __n) { if (__a < 0) __a = 0; if ((size_t)__a >= __s.size()) return std::string(); "
                "return __s.substr((size_t)__a, __n < 0 ? std::string::npos : (size_t)__n); }\n";
        } else if (h == "split") {
            b = std::string("#include <vector>\n") + pre + "std::vector<std::string> __nexa_str_split(const std::string& __s, const std::string& __sep) { std::vector<std::string> __out; "
                "if (__sep.empty()) { __out.push_back(std::string(__s)); return __out; } size_t __p = 0, __q; "
                "while ((__q = __s.find(__sep, __p)) != std::string::npos) { __out.push_back(__s.substr(__p, __q - __p)); __p = __q + __sep.size(); } "
                "__out.push_back(__s.substr(__p)); return __out; }\n";
        } else if (h == "cat") {
            // The pieces sized, one allocation, each copied in (__nexa_sv: see the marker).
            b = std::string(pre) +
                "std::string __nexa_str_cat(std::initializer_list<__nexa_sv> __l) { size_t __n = 0; for (const __nexa_sv& __p : __l) __n += __p.n; "
                "std::string __o; __o.reserve(__n); for (const __nexa_sv& __p : __l) __o.append(__p.d(), __p.n); return __o; }\n";
        } else if (h == "novec") {
            // The loop after it is not vectorized (clang only; nothing elsewhere).
            b = "#if defined(__clang__)\n#define __NEXA_NOVEC _Pragma(\"clang loop vectorize(disable)\")\n#else\n#define __NEXA_NOVEC\n#endif\n";
        } else if (h == "put") {
            // A line of pieces: into a buffer on the stack, out in one fwrite. A line too
            // long for it goes out piece by piece, every value already in hand.
            b = std::string("#include <cstdio>\n") + pre +
                "void __nexa_str_put(FILE* __f, bool __nl, std::initializer_list<__nexa_sv> __l) { char __b[512]; size_t __n = 0; "
                "for (const __nexa_sv& __p : __l) { if (__p.n > sizeof(__b) - 1 - __n) { "
                "for (const __nexa_sv& __q : __l) fwrite(__q.d(), 1, __q.n, __f); if (__nl) fputc('\\n', __f); return; } "
                "__builtin_memcpy(__b + __n, __p.d(), __p.n); __n += __p.n; } "
                "if (__nl) __b[__n++] = '\\n'; fwrite(__b, 1, __n, __f); }\n";
        } else if (h == "slice") {
            // xs[a:b] and s[a:b]: what it gives, __R, is named by the call, as the lambda did.
            b = "template <class __R, class __V> __attribute__((noinline)) static __R __nexa_str_slice(const __V& __s, int __a, int __b) { "
                "int __n = (int)__s.size(); if (__a < 0) __a = __n + __a; if (__b < 0) __b = __n + __b; if (__a < 0) __a = 0; if (__b < 0) __b = 0; "
                "if (__a > __n) __a = __n; if (__b > __n) __b = __n; if (__b < __a) __b = __a; return __R(__s.begin() + __a, __s.begin() + __b); }\n";
        } else if (h == "tokens") {
            b = std::string("#include <vector>\n") + pre + "std::vector<std::string> __nexa_str_tokens(const std::string& __s, const std::string& __d) { bool __t[256] = {}; "
                "for (char __c : __d) __t[(unsigned char)__c] = true; std::vector<std::string> __out; size_t __n = __s.size(), __i = 0; while (__i < __n) { "
                "while (__i < __n && __t[(unsigned char)__s[__i]]) __i++; size_t __b = __i; while (__i < __n && !__t[(unsigned char)__s[__i]]) __i++; "
                "if (__i > __b) __out.push_back(std::string(__s.data() + __b, __i - __b)); } return __out; }\n";
        }
        return b;
    }
    static constexpr const char* kSortRuntime = R"NEXA_SORT(template <bool __D, class __C> static void __nexa_sort(__C& __v) {
    typedef typename __C::value_type __T;
    const size_t __n = __v.size();
    if (__n < 2) return;
    auto __lt = [](const __T& __a, const __T& __b) { return __D ? __b < __a : __a < __b; };
    auto __sw = [&](size_t __a, size_t __b) { __T __t = std::move(__v[__a]); __v[__a] = std::move(__v[__b]); __v[__b] = std::move(__t); };
    size_t __st[3 * 66];
    size_t __d = 0;
    for (size_t __k = __n; __k > 1; __k >>= 1) __d += 2;
    __st[0] = 0; __st[1] = __n; __st[2] = __d;
    int __sp = 3;
    while (__sp > 0) {
        __sp -= 3;
        size_t __lo = __st[__sp], __hi = __st[__sp + 1];
        __d = __st[__sp + 2];
        while (__hi - __lo > 24) {
            if (__d == 0) {
                const size_t __m = __hi - __lo;
                auto __sift = [&](size_t __r, size_t __e) {
                    while (true) {
                        size_t __c = __r * 2 + 1;
                        if (__c >= __e) break;
                        if (__c + 1 < __e && __lt(__v[__lo + __c], __v[__lo + __c + 1])) __c++;
                        if (!__lt(__v[__lo + __r], __v[__lo + __c])) break;
                        __sw(__lo + __r, __lo + __c);
                        __r = __c;
                    }
                };
                for (size_t __i = __m / 2; __i-- > 0;) __sift(__i, __m);
                for (size_t __i = __m; __i-- > 1;) { __sw(__lo, __lo + __i); __sift(0, __i); }
                __lo = __hi;
                break;
            }
            __d--;
            const size_t __mid = __lo + (__hi - __lo) / 2;
            if (__lt(__v[__mid], __v[__lo])) __sw(__mid, __lo);
            if (__lt(__v[__hi - 1], __v[__mid])) {
                __sw(__hi - 1, __mid);
                if (__lt(__v[__mid], __v[__lo])) __sw(__mid, __lo);
            }
            __sw(__lo, __mid);
            size_t __i = __lo, __j = __hi;
            while (true) {
                while (__lt(__v[++__i], __v[__lo])) if (__i == __hi - 1) break;
                while (__lt(__v[__lo], __v[--__j])) {}
                if (__i >= __j) break;
                __sw(__i, __j);
            }
            __sw(__lo, __j);
            if (__j - __lo < __hi - __j - 1) {
                __st[__sp] = __j + 1; __st[__sp + 1] = __hi; __st[__sp + 2] = __d; __sp += 3;
                __hi = __j;
            } else {
                __st[__sp] = __lo; __st[__sp + 1] = __j; __st[__sp + 2] = __d; __sp += 3;
                __lo = __j + 1;
            }
        }
        for (size_t __i = __lo + 1; __i < __hi; __i++) {
            __T __x = std::move(__v[__i]);
            size_t __j = __i;
            for (; __j > __lo && __lt(__x, __v[__j - 1]); __j--) __v[__j] = std::move(__v[__j - 1]);
            __v[__j] = std::move(__x);
        }
    }
}

)NEXA_SORT";
    mutable bool needNoneFail_ = false;
    static constexpr const char* kNoneMarker = "// [nexa:none]";
    static constexpr const char* kFunctionalMarker = "// [nexa:functional]\n";
    static constexpr const char* kNoneRuntime = R"NEXA_NONE(#include <cstdio>
#include <cstdlib>
#include <stdexcept>
[[noreturn]] static void __nexa_none_fail() {
#if defined(__cpp_exceptions)
    throw std::runtime_error("Option.value() on None");
#else
    std::fflush(stdout);
    std::fputs("Option.value() on None\n", stderr);
    std::abort();
#endif
}
)NEXA_NONE";
    static constexpr const char* kShowRuntime = R"NEXA_SHOW(#include <cstdio>
#include <map>
#include <string>
#include <type_traits>
#include <vector>
static std::string __nexa_show(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o + "\"";
}
static std::string __nexa_show(bool b) { return b ? "true" : "false"; }
static std::string __nexa_show(char c) { return std::string("'") + c + "'"; }
static std::string __nexa_show(double d) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%g", d);
    return buf;
}
template <class T> static std::string __nexa_show(const std::vector<T>& v);
template <class K, class V> static std::string __nexa_show(const std::map<K, V>& m);
template <class T>
static typename std::enable_if<std::is_integral<T>::value, std::string>::type __nexa_show(T v) {
    return std::to_string(v);
}
template <class T>
static std::string __nexa_show(const std::vector<T>& v) {
    std::string o = "[";
    for (size_t i = 0; i < v.size(); i++) {
        if (i) o += ", ";
        o += __nexa_show((T)v[i]);
    }
    return o + "]";
}
template <class K, class V>
static std::string __nexa_show(const std::map<K, V>& m) {
    std::string o = "{";
    bool first = true;
    for (const auto& kv : m) {
        if (!first) o += ", ";
        first = false;
        o += __nexa_show(kv.first) + ": " + __nexa_show(kv.second);
    }
    return o + "}";
}
)NEXA_SHOW";

    // An argument a line of them can print through one printf with the others: a literal
    // (kind 1, text) or a number or char from variables and arithmetic (kind 2, a
    // conversion). 0 for anything else, which prints by itself as before: a string that is
    // not a literal (it can hold a \0, where %s would stop), a value with a printer of its
    // own, or anything that calls something or can stop the program -- what a call prints,
    // and an index error, have to come after the arguments before it.
    static bool printPure(const AstNode& n) {
        switch (n.type) {
            case AstNode::Type::ExprIntLiteral:
            case AstNode::Type::ExprFloatLiteral:
            case AstNode::Type::ExprCharLiteral:
            case AstNode::Type::ExprBoolLiteral:
            case AstNode::Type::ExprVarRef:
            case AstNode::Type::ExprAdd:
            case AstNode::Type::ExprSub:
            case AstNode::Type::ExprMul:
            case AstNode::Type::ExprBitAnd:
            case AstNode::Type::ExprBitOr:
            case AstNode::Type::ExprBitXor:
            case AstNode::Type::ExprShl:
            case AstNode::Type::ExprShr:
            case AstNode::Type::ExprBitNot:
            case AstNode::Type::ExprCast:
            case AstNode::Type::ExprMember:
            case AstNode::Type::ExprLen:
            case AstNode::Type::ExprTernary:
                break;
            default:
                return false;
        }
        for (const AstNode& c : n.children) {
            if (!printPure(c)) return false;
        }
        return true;
    }

    int printfPieceKind(const AstNode& arg, const std::map<std::string, std::string>& varMap,
                        const std::map<std::string, bool>& varIsEnum) const {
        if (arg.type == AstNode::Type::ExprStringLiteral) return arg.value.find('\0') == std::string::npos ? 1 : 0;
        if (arg.type == AstNode::Type::ExprBoolLiteral) return 1;
        if (arg.type == AstNode::Type::ExprIntLiteral) {
            std::string d;
            return intLiteralDecimal(parseIntLiteralText(arg.value), d) ? 1 : 0;
        }
        if (!printPure(arg) || foreignText(arg) || exprIsEnumLike(arg, varMap, varIsEnum)) return 0;
        const std::string t = inferExprNexaType(arg);
        // Not a bool: it prints through fputs, and printing it through printf could bring
        // printf into a program that had none (+184 bytes on Windows).
        if (nexaIsFloatType(t) || t == "char" || nexaIsNumericIntType(t)) return 2;
        return 0;
    }

    // printf's conversion for an integer of a known Nexa type, and the value cast to match it.
    static void intPrintfConv(const std::string& ntype, const std::string& expr, std::string& fmt, std::string& arg) {
        fmt = "%d";
        arg = expr;
        if (ntype == "unsigned int") {
            fmt = "%u";
        } else if (ntype == "unsigned short" || ntype == "unsigned char") {
            fmt = "%u";
            arg = "static_cast<unsigned int>(" + expr + ")";
        } else if (ntype == "unsigned long" || ntype == "size_t") {
            fmt = "%llu";
            arg = "static_cast<unsigned long long>(" + expr + ")";
        } else if (ntype == "long") {
            fmt = "%lld";
            arg = "static_cast<long long>(" + expr + ")";
        } else if (ntype == "short") {
            arg = "static_cast<int>(" + expr + ")";
        }
    }

    // The arguments of io.print/println/eprint/eprintln. A run of two or more that printf can
    // take together goes out in one call -- io.println("x: ", x, " y: ", y) is one printf, not
    // four calls, each with its own lock on the stream: 1.1-1.7x faster and 20-70 bytes
    // smaller a line. The rest print one at a time, in order, as before.
    void emitIoPrintArgs(std::ostringstream& out, const std::string& indent, const std::vector<AstNode>& args,
                         std::map<std::string, std::string>& varMap,
                         std::map<std::string, bool>& varIsString,
                         std::map<std::string, bool>& varIsFloat,
                         std::map<std::string, bool>& varIsChar,
                         std::map<std::string, bool>& varIsBool,
                         const std::map<std::string, bool>& varIsEnum,
                         bool newline, const std::string& stream) {
        size_t i = 0;
        while (i < args.size()) {
            size_t j = i;
            while (j < args.size() && printfPieceKind(args[j], varMap, varIsEnum) != 0) j++;
            if (j - i < 2) {
                emitIoPrintArg(out, indent, args[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool, varIsEnum,
                               newline && i + 1 == args.size(), stream);
                i++;
                continue;
            }
            // Text and conversions in order; neighbouring text joined before it is escaped,
            // so a \x escape is never followed by a hex digit from the next piece.
            std::vector<std::pair<bool, std::string>> parts;  // (conversion?, text or conversion)
            std::vector<std::string> vals;
            auto addText = [&](const std::string& t) {
                if (!parts.empty() && !parts.back().first) parts.back().second += t;
                else parts.push_back({false, t});
            };
            for (size_t k = i; k < j; k++) {
                const AstNode& a = args[k];
                if (a.type == AstNode::Type::ExprStringLiteral) { addText(a.value); continue; }
                if (a.type == AstNode::Type::ExprBoolLiteral) { addText(a.value == "true" ? "true" : "false"); continue; }
                if (a.type == AstNode::Type::ExprIntLiteral) {
                    std::string d;
                    intLiteralDecimal(parseIntLiteralText(a.value), d);
                    addText(d);
                    continue;
                }
                const std::string t = inferExprNexaType(a);
                const std::string e = emitExpr(a, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                if (nexaIsFloatType(t)) {
                    parts.push_back({true, "%g"});
                    vals.push_back(e);
                } else if (t == "char") {
                    parts.push_back({true, "%c"});
                    vals.push_back(e);
                } else {
                    std::string fmt, v;
                    intPrintfConv(t, e, fmt, v);
                    parts.push_back({true, fmt});
                    vals.push_back(v);
                }
            }
            const bool nl = newline && j == args.size();
            // All text: through the function its first piece printed through before -- printf
            // for a number, fputs otherwise, never puts -- so the program imports nothing new
            // (one more import is ~80 bytes on Linux).
            const bool viaPrintf = !vals.empty() || args[i].type == AstNode::Type::ExprIntLiteral;
            std::string fmt;
            for (const auto& pt : parts) {
                if (pt.first) { fmt += pt.second; continue; }
                std::string raw = pt.second;
                if (viaPrintf) {
                    std::string d;
                    for (char c : raw) { d += c; if (c == '%') d += '%'; }
                    raw = d;
                }
                fmt += escapeString(raw);
            }
            const bool so = stream == "stdout";
            if (!viaPrintf) {
                out << indent << "fputs(\"" << fmt << (nl ? "\\n" : "") << "\", " << stream << ");\n";
            } else {
                out << indent << (so ? std::string("printf(") : "fprintf(" + stream + ", ") << "\"" << fmt
                    << (nl ? "\\n" : "") << "\"";
                for (const std::string& v : vals) out << ", " << v;
                out << ");\n";
            }
            i = j;
        }
    }

    void emitIoPrintArg(std::ostringstream& out, const std::string& indent, const AstNode& arg,
                        std::map<std::string, std::string>& varMap,
                        std::map<std::string, bool>& varIsString,
                        std::map<std::string, bool>& varIsFloat,
                        std::map<std::string, bool>& varIsChar,
                        std::map<std::string, bool>& varIsBool,
                        const std::map<std::string, bool>& varIsEnum,
                        bool newline, const std::string& stream = "stdout") {
        // io.eprint / io.eprintln come through here too, with stream "stderr":
        // the same calls, each pointed at the other stream.
        const bool so = (stream == "stdout");
        const std::string pf = so ? "printf(" : "fprintf(" + stream + ", ";
        if (arg.type == AstNode::Type::ExprStringLiteral) {
            if (newline && so) {
                out << indent << "puts(\"" << escapeString(arg.value) << "\");\n";
            } else {
                out << indent << "fputs(\"" << escapeString(arg.value) << (newline ? "\\n" : "") << "\", " << stream << ");\n";
            }
            return;
        }
        if (arg.type == AstNode::Type::ExprIntLiteral) {
            // The format has to follow the literal's own width, not `int`: printing a
            // literal that does not fit an int through "%d" reads the wrong number of
            // bytes off the varargs list, and io.println(9999999999) printed 1410065407.
            emitIntLiteralPrintf(out, indent, arg.value, newline, stream);
            return;
        }
        if (arg.type == AstNode::Type::ExprBoolLiteral) {
            out << indent << "fputs(\"" << (arg.value == "true" ? "true" : "false")
                << (newline ? "\\n" : "") << "\", " << stream << ");\n";
            return;
        }
        std::string ntype = inferExprNexaType(arg);
        if (nexaIsSliceType(ntype) || nexaIsMapType(ntype)) {
            needShow_ = true;
            out << indent << "fputs(__nexa_show(" << emitExpr(arg, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool)
                << ").c_str(), " << stream << ");\n";
            if (newline) out << indent << "fputc('\\n', " << stream << ");\n";
            return;
        }
        const bool foreign = foreignText(arg);
        bool exprIsStr = (ntype == "string") || foreign;
        bool exprIsF = nexaIsFloatType(ntype);
        bool exprIsC = (ntype == "char");
        bool exprIsBoolT = (ntype == "bool");
        bool exprIsPtr = isPointerType(ntype) || ntype == "null";
        bool isNexaEnum = !ntype.empty() && ntype.size() >= 5 && ntype.compare(0, 5, "enum:") == 0;
        std::string expr = emitExpr(arg, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
        if (foreign) expr = "__nexa_text(" + expr + ")";
        else expr = wrapExprForPrintf(arg, expr, varMap, varIsEnum);
        if (exprIsStr) {
            if (!expr.empty() && expr[0] == '"') {
                if (so) out << indent << (newline ? "puts(" : "fputs(") << expr << (newline ? ");\n" : ", stdout);\n");
                else out << indent << "fputs(" << expr << ", " << stream << ");"
                         << (newline ? " fputc('\\n', " + stream + ");" : std::string()) << "\n";
            } else {
                // All of it, by length: "a\0b" is three characters, and %s stopped at the \0.
                // A variable is read in place; anything else is held by value, since it
                // can be a piece of a temporary (s.split(",")[1]).
                const bool inPlace = arg.type == AstNode::Type::ExprVarRef && !foreign;
                out << indent << "{ const std::string" << (inPlace ? "& " : " ") << "__nexa_s = " << expr
                    << "; fwrite(__nexa_s.data(), 1, __nexa_s.size(), " << stream << ");"
                    << (newline ? " fputc('\\n', " + stream + ");" : std::string()) << " }\n";
            }
        } else if (exprIsF) {
            out << indent << pf << "\"%g" << (newline ? "\\n" : "") << "\", " << expr << ");\n";
        } else if (exprIsC) {
            out << indent << pf << "\"%c" << (newline ? "\\n" : "") << "\", " << expr << ");\n";
        } else if (exprIsBoolT) {
            // true/false, as "..." + b and f"{b}" spell it. The ternary also reads a
            // std::vector<bool> element through its proxy reference, which varargs
            // could not -- io.println(flags[0]) once printed garbage that way.
            const char* nl = newline ? "\\n" : "";
            out << indent << "fputs((" << expr << ") ? \"true" << nl << "\" : \"false" << nl
                << "\", " << stream << ");\n";
        } else if (exprIsPtr) {
            out << indent << pf << "\"%p" << (newline ? "\\n" : "") << "\", (void*)(" << expr << "));\n";
        } else if (ntype == "json") {
            out << indent << pf << "\"%s" << (newline ? "\\n" : "") << "\", (" << expr << ").stringify().c_str());\n";
        } else if (nexaIsNumericIntType(ntype)) {
            emitIntegerPrintf(out, indent, ntype, expr, newline, stream);
        } else {
            std::string carg = isNexaEnum ? enumPrintfCast(ntype, expr) : expr;
            out << indent << pf << "\"%d" << (newline ? "\\n" : "") << "\", " << carg << ");\n";
        }
    }

    // printf for a literal argument, where the C++ type comes from the literal's own
    // magnitude rather than from a declared Nexa type. Anything that fits an int keeps
    // "%d" so the common case emits exactly what it did before; wider literals are cast
    // to a fixed width so the conversion matches on every target, not just LP64.
    void emitIntLiteralPrintf(std::ostringstream& out, const std::string& indent,
                              const std::string& text, bool newline,
                              const std::string& stream = "stdout") const {
        const IntLiteralText lit = parseIntLiteralText(text);
        const unsigned long long intMax = 2147483647ULL;
        // C++ types the digits before it applies the sign, so `-2147483648` is a
        // negated `long`, not an int. The magnitude alone decides the width.
        const bool fitsInt = lit.valid && lit.magnitude <= intMax;
        std::string fmt = "%d";
        std::string arg = emitIntLiteral(text);
        if (!fitsInt) {
            if (lit.valid && !lit.negative && lit.magnitude > 9223372036854775807ULL) {
                fmt = "%llu";
                arg = "static_cast<unsigned long long>(" + arg + ")";
            } else {
                fmt = "%lld";
                arg = "static_cast<long long>(" + arg + ")";
            }
        }
        out << indent << (stream == "stdout" ? std::string("printf(") : "fprintf(" + stream + ", ")
            << "\"" << fmt << (newline ? "\\n" : "") << "\", " << arg << ");\n";
    }

    // printf for an integer argument whose Nexa type is known. Anything wider than an int is
    // cast to a fixed width that the conversion specifier names exactly, rather than printed
    // through "%ld"/"%zu": printf reads the argument back off the varargs list, where a
    // width mismatch is undefined behaviour and not a conversion, and the width of `long`
    // and `size_t` depends on the target. `long long` covers every one of them on every
    // target, and widening to it preserves the value. Same choice as emitIntLiteralPrintf.
    //
    // int-width types stay uncast so the common case emits what it always did, and so that
    // a future inference bug there still shows up as a -Wformat warning rather than silently
    // truncating behind a cast.
    void emitIntegerPrintf(std::ostringstream& out, const std::string& indent,
                           const std::string& ntype, const std::string& expr, bool newline,
                           const std::string& stream = "stdout") const {
        // printf, not digits of our own: printf is in the C library the program already loads,
        // and a helper of our own (~1.7x faster on Windows) made programs with fewer than about
        // a dozen integer prints bigger -- on Linux by ~200 bytes once anything else used printf.
        std::string fmt, arg;
        intPrintfConv(ntype, expr, fmt, arg);
        out << indent << (stream == "stdout" ? std::string("printf(") : "fprintf(" + stream + ", ") << "\"" << fmt;
        if (newline) out << "\\n";
        out << "\", " << arg << ");\n";
    }

    std::string emitOsStringArg(const AstNode& e,
                                const std::map<std::string, std::string>& varMap,
                                const std::map<std::string, bool>* varIsString,
                                const std::map<std::string, bool>* varIsFloat,
                                const std::map<std::string, bool>* varIsChar,
                                const std::map<std::string, bool>* varIsBool) {
        std::string v = emitExpr(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        if (exprIsString(e, *varIsString)) return "std::string(" + v + ")";
        // Anything else becomes text the way "..." + value makes it: 1.5 not
        // 1.500000, true not 1.
        return emitConcatOperand(e, varMap, *varIsString, *varIsFloat, *varIsChar, *varIsBool);
    }

    std::string emitOsSpawnCall(const AstNode& e,
                                const std::map<std::string, std::string>& varMap,
                                const std::map<std::string, bool>* varIsString,
                                const std::map<std::string, bool>* varIsFloat,
                                const std::map<std::string, bool>* varIsChar,
                                const std::map<std::string, bool>* varIsBool) {
        const bool at = e.value == "at";
        const bool wait = e.value == "wait";
        const size_t start = at ? 1 : 0;
        std::string cwd = "std::string()";
        if (at && !e.children.empty()) {
            cwd = emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        std::string s = "__nexa_os_spawn(std::vector<std::string>{";
        for (size_t i = start; i < e.children.size(); ++i) {
            if (i > start) s += ", ";
            s += emitOsStringArg(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        s += "}, " + cwd + ", " + (wait ? "1" : "0") + ")";
        return s;
    }

    void varStructPush() const { varStructScopes_.emplace_back(); }
    void varStructPop() const {
        if (!varStructScopes_.empty()) varStructScopes_.pop_back();
    }
    void varStructDeclare(const std::string& nexaVar, const std::string& nexaStructName) const {
        if (!varStructScopes_.empty()) varStructScopes_.back()[nexaVar] = nexaStructName;
    }
    std::string varStructLookup(const std::string& nexaVar) const {
        for (auto it = varStructScopes_.rbegin(); it != varStructScopes_.rend(); ++it) {
            auto j = it->find(nexaVar);
            if (j != it->end()) return j->second;
        }
        return "";
    }
    std::string structTypeOfExprValue(const AstNode& e) const {
        if (e.type == AstNode::Type::ExprVarRef) {
            std::string s = varStructLookup(e.value);
            if (!s.empty()) return s;
            // varStructScopes_ is filled as codegen walks, so during
            // checkSemantics it is empty and only the declaration stack knows
            // a local's type. Without this, `s.xs` on a struct field inferred
            // as int, and semCheckGfxPoly reported gfx.poly(s.xs, ...) as
            // being handed an int -- a wrong answer about a correct program.
            std::string t = lookupNexaDecl(e.value);
            if (isPointerType(t)) t = pointerPointeeType(t);
            return isStructDeclType(t) ? structNameFromDecl(t) : std::string();
        }
        if (e.type == AstNode::Type::ExprStructLit) return structLitUseName(e);
        if (e.type == AstNode::Type::ExprArrayIndex) {
            std::string t = inferExprNexaType(e);
            if (isPointerType(t)) {
                std::string pt = pointerPointeeType(t);
                if (isStructDeclType(pt)) return structNameFromDecl(pt);
            }
            if (isStructDeclType(t)) return structNameFromDecl(t);
            return "";
        }
        if (e.type == AstNode::Type::ExprMember && !e.children.empty()) {
            std::string ft = fieldTypeOfMemberExpr(e);
            if (ft.size() >= 7 && ft.compare(0, 7, "struct:") == 0) return ft.substr(7);
            return "";
        }
        // Anything else that is known to yield a struct -- a call returning
        // one, r.value() on a Result[struct] -- so that .field on it reads the
        // field's type instead of falling back to int.
        std::string t = inferExprNexaType(e);
        if (isPointerType(t)) t = pointerPointeeType(t);
        if (isStructDeclType(t)) return structNameFromDecl(t);
        return "";
    }
    std::string fieldTypeOfMemberExpr(const AstNode& e) const {
        if (e.type != AstNode::Type::ExprMember || e.children.empty()) return "";
        if (e.children[0].type == AstNode::Type::ExprVarRef && !payloadSem_.empty() &&
            payloadSem_.back().nexaVar == e.children[0].value) {
            for (const EnumField& f : enumPayloadFields(payloadSem_.back().en, payloadSem_.back().variant)) {
                if (f.name == e.value) return f.type;
            }
        }
        std::string st;
        if (e.isArrowMember) {
            std::string baseT = inferExprNexaType(e.children[0]);
            if (!isPointerType(baseT)) return "";
            std::string pt = pointerPointeeType(baseT);
            if (!isStructDeclType(pt)) return "";
            st = structNameFromDecl(pt);
        } else {
            st = structTypeOfExprValue(e.children[0]);
        }
        if (st.empty()) return "";
        auto sit = structFields_.find(st);
        if (sit == structFields_.end()) return "";
        auto fit = sit->second.find(e.value);
        if (fit == sit->second.end()) return "";
        return fit->second;
    }

    // The half of std/http that listens rather than calls out. These are the
    // verbs whose runtime lives in the server block, and the ones that hand
    // back a plain int rather than a Result.
    static bool httpVerbIsServer(const std::string& m) {
        return m == "localhost" || m == "accept" || m == "reply" || m == "raw" || m == "close";
    }
    static bool httpVerbReturnsInt(const std::string& m) {
        return m == "reply" || m == "raw" || m == "close";
    }

    // Core string-method return-type classification (value.method(...)).
    static bool strMethodReturnsString(const std::string& m) {
        return m == "upper" || m == "lower" || m == "trim" || m == "replace" ||
               m == "substring" || m == "repeat" || m == "__fmt";
    }

    // An f-string's {value:spec}, after the ':' --  [[fill]align][+][0][width][,][.digits][type]
    struct FmtSpec {
        std::string fill;  // one character (UTF-8 allowed); only written before an align
        char align = 0;    // < > ^
        char sign = 0;     // + shows a sign on positive numbers too
        bool zero = false; // 0 pads numbers with zeros after the sign
        int width = 0;
        bool comma = false;
        int prec = -1;     // digits after the point, or how many characters of text
        char type = 0;     // x X o b (integers), e f % (floats)
    };

    // Reads a spec; returns what is wrong with it, or "".
    static std::string parseFmtSpec(const std::string& s, FmtSpec& f) {
        auto isAlign = [](char c) { return c == '<' || c == '>' || c == '^'; };
        auto isDig = [](char c) { return c >= '0' && c <= '9'; };
        size_t i = 0;
        size_t lead = 1;
        if (!s.empty()) {
            const unsigned char c0 = static_cast<unsigned char>(s[0]);
            lead = c0 >= 0xF0 ? 4 : c0 >= 0xE0 ? 3 : c0 >= 0xC0 ? 2 : 1;
        }
        if (s.size() > lead && isAlign(s[lead])) {
            f.fill = s.substr(0, lead);
            f.align = s[lead];
            i = lead + 1;
        } else if (!s.empty() && isAlign(s[0])) {
            f.align = s[0];
            i = 1;
        }
        if (i < s.size() && s[i] == '+') { f.sign = '+'; i++; }
        if (i < s.size() && s[i] == '0') { f.zero = true; i++; }
        const size_t w0 = i;
        while (i < s.size() && isDig(s[i])) i++;
        if (i > w0) {
            if (i - w0 > 4) return "a width of at most 9999";
            f.width = std::stoi(s.substr(w0, i - w0));
        }
        if (i < s.size() && s[i] == ',') { f.comma = true; i++; }
        if (i < s.size() && s[i] == '.') {
            const size_t p0 = ++i;
            while (i < s.size() && isDig(s[i])) i++;
            if (i == p0) return "'.' needs a number after it, like .2";
            if (i - p0 > 3 || std::stoi(s.substr(p0, i - p0)) > 100) return "at most 100 digits after '.'";
            f.prec = std::stoi(s.substr(p0, i - p0));
        }
        if (i < s.size() && std::string("xXobef%").find(s[i]) != std::string::npos) f.type = s[i++];
        if (i != s.size()) return "'" + s.substr(i, 1) + "' is not part of a format here";
        return "";
    }

    // How a value of Nexa type t is formatted: "text", "int", "uint", "float", or "" (not at all).
    static std::string fmtKind(const std::string& t) {
        if (t == "string" || t == "char" || t == "bool") return "text";
        if (nexaIsFloatType(t)) return "float";
        if (t == "unsigned int" || t == "unsigned short" || t == "unsigned long" ||
            t == "unsigned char" || t == "size_t") return "uint";
        if (nexaIsNumericIntType(t)) return "int";
        return "";
    }

    void semCheckFmt(const AstNode& e) {
        if (e.children.size() != 2 || e.children[1].type != AstNode::Type::ExprStringLiteral) return;
        const std::string& spec = e.children[1].value;
        const std::string what = "f-string format \":" + spec + "\"";
        FmtSpec f;
        const std::string bad = parseFmtSpec(spec, f);
        if (!bad.empty()) {
            semError(e, what + ": " + bad +
                        " -- a format is [[fill]align][+][0][width][,][.digits][type], see SYNTAX/Core.txt (F-STRINGS)");
        }
        std::string t = inferExprNexaType(e.children[0]);
        const std::string kind = fmtKind(t);
        if (isStructDeclType(t)) t = structNameFromDecl(t);
        if (kind.empty()) {
            semError(e, what + " is for numbers, strings, chars and bools, not " + (t.empty() ? "this value" : t));
        }
        std::string wrong;
        if (kind == "text") {
            if (f.sign) wrong = "'+' is for numbers";
            else if (f.zero) wrong = "'0' pads numbers -- pad text with a fill and align, like {s:0>5}";
            else if (f.comma) wrong = "',' groups the digits of numbers";
            else if (f.type) wrong = std::string("'") + f.type + "' is for numbers";
        } else if (kind == "int" || kind == "uint") {
            if (f.prec >= 0) wrong = "'." + std::to_string(f.prec) + "' is for floats and text -- (float)n formats an int as a float";
            else if (f.type == 'e' || f.type == 'f' || f.type == '%') wrong = std::string("'") + f.type + "' is for floats -- (float)n formats an int as a float";
            else if (f.comma && f.type) wrong = "',' groups decimal digits, not hex, octal or binary";
        } else if (kind == "float") {
            if (f.type == 'x' || f.type == 'X' || f.type == 'o' || f.type == 'b') {
                wrong = std::string("'") + f.type + "' is for integers -- (int)x formats a float as one";
            }
        }
        const bool vowel = !t.empty() && std::string("aeiou").find(t[0]) != std::string::npos;
        if (!wrong.empty()) semError(e, what + (vowel ? " on an " : " on a ") + t + ": " + wrong);
    }

    // The call that formats an f-string's {value:spec}; R is the emitted value.
    std::string emitFmtCall(const AstNode& e, const std::string& R) {
        FmtSpec f;
        parseFmtSpec(e.children[1].value, f);
        const std::string t = inferExprNexaType(e.children[0]);
        const std::string kind = fmtKind(t);
        char align = f.align;
        std::string fill = f.fill.empty() ? std::string(" ") : f.fill;
        if (f.zero) {
            if (!align) { align = '='; fill = "0"; }
            else if (f.fill.empty()) fill = "0";
        }
        if (!align) align = kind == "text" ? '<' : '>';
        auto ch = [](char c) { return c ? std::string("'") + c + "'" : std::string("0"); };
        const std::string pad = emitCppStringValue(fill) + ", " + ch(align);
        const std::string w = std::to_string(f.width);
        const std::string sign = ch(f.sign);
        const std::string comma = f.comma ? "true" : "false";
        if (kind == "text") {
            std::string v;
            if (t == "char") v = "std::string(1, static_cast<char>(" + R + "))";
            else if (t == "bool") v = "std::string((" + R + ") ? \"true\" : \"false\")";
            else v = "std::string(" + R + ")";
            return "__nexa_fmt_s(" + v + ", " + pad + ", " + w + ", " + std::to_string(f.prec) + ")";
        }
        if (kind == "float") {
            return "__nexa_fmt_f(static_cast<double>(" + R + "), " + pad + ", " + sign + ", " + w + ", " + comma +
                   ", " + std::to_string(f.prec) + ", " + ch(f.type) + ")";
        }
        if (kind == "uint") {
            return "__nexa_fmt_u(static_cast<unsigned long long>(" + R + "), false, " + pad + ", " + sign + ", " + w +
                   ", " + comma + ", " + ch(f.type) + ")";
        }
        return "__nexa_fmt_i(static_cast<long long>(" + R + "), " + pad + ", " + sign + ", " + w + ", " + comma +
               ", " + ch(f.type) + ")";
    }
    static bool strMethodReturnsBool(const std::string& m) {
        return m == "contains" || m == "starts_with" || m == "ends_with";
    }

    static bool termCallIsString(const std::string& m) {
        return m == "color" || m == "bg" || m == "bold" || m == "dim" || m == "italic" ||
               m == "underline" || m == "reverse" || m == "getkey";
    }

    static bool exprProducesString(const AstNode& e) {
        if (e.type == AstNode::Type::OsInfo) {
            const std::string& m = e.value;
            return m == "shell" || m == "newline" || m == "path_sep" || m == "lang"
                || m == "config_dir" || m == "cache_dir" || m == "desktop" || m == "endian";
        }
        if (e.type == AstNode::Type::OsGetenv || e.type == AstNode::Type::OsExec || e.type == AstNode::Type::OsPlatform || e.type == AstNode::Type::OsExeDir || e.type == AstNode::Type::OsExecutable || e.type == AstNode::Type::OsTempDir || e.type == AstNode::Type::OsArch || e.type == AstNode::Type::OsWhich || e.type == AstNode::Type::OsCwd || e.type == AstNode::Type::OsHostname || e.type == AstNode::Type::OsLocalIp || e.type == AstNode::Type::OsUsername || e.type == AstNode::Type::OsHome || e.type == AstNode::Type::OsGrepKeys || e.type == AstNode::Type::OsClipGet || e.type == AstNode::Type::OsLoad || e.type == AstNode::Type::ExprStringLiteral || e.type == AstNode::Type::IoGetline || e.type == AstNode::Type::IoReadln || e.type == AstNode::Type::FileRead || e.type == AstNode::Type::ExprTrim || e.type == AstNode::Type::CryptoCall) return true;
        // http.reply/raw/close hand back a 1/0 int, so they concatenate as a
        // number; every other http.* call yields a Result.
        if (e.type == AstNode::Type::HttpCall) return !httpVerbReturnsInt(e.value);
        // tcp.recv hands back the bytes it read; every other tcp.* call is an int.
        if (e.type == AstNode::Type::TcpCall) return e.value == "recv";
        // udp.recv the same, and udp.sender is the address the bytes came from.
        if (e.type == AstNode::Type::UdpCall) return e.value == "recv" || e.value == "sender";
        if (e.type == AstNode::Type::JsonCall && e.value == "stringify") return true;
        if (e.type == AstNode::Type::TermCall) return termCallIsString(e.value);
        // gfx3d.backend() is the one call in the module that answers with
        // text, so it is the one that concatenates instead of being counted.
        if (e.type == AstNode::Type::Gfx3dCall) {
            return e.value == "backend" || e.value == "typed" || e.value == "shader_error";
        }
        if (e.type == AstNode::Type::UiCall) {
            return e.value == "textbox" || ((e.value == "theme" || e.value == "style") && e.children.empty());
        }
        if (e.type == AstNode::Type::ExprCast && e.value == "string") return true;
        if (e.type == AstNode::Type::FileCall) {
            const std::string& m = e.value;
            return m == "cwd" || m == "abspath" || m == "join" || m == "dirname" || m == "basename" || m == "extension" || m == "stem";
        }
        if (e.type == AstNode::Type::StrMethod) return strMethodReturnsString(e.value);
        if (e.type == AstNode::Type::ExprAdd && e.children.size() >= 2) {
            return exprProducesString(e.children[0]) || exprProducesString(e.children[1]);
        }
        if (e.type == AstNode::Type::ExprTernary && e.children.size() >= 3) {
            return exprProducesString(e.children[1]) || exprProducesString(e.children[2]);
        }
        if (e.type == AstNode::Type::ExprMatch) {
            for (size_t i = 1; i < e.children.size(); i++) {
                if (!e.children[i].children.empty() && exprProducesString(e.children[i].children[0])) return true;
            }
        }
        return false;
    }

    // The file.* calls that hand back a []string.
    static bool fileCallGivesStrings(const std::string& m) {
        return m == "list" || m == "lines" || m == "walk";
    }

    // Whether an array-valued initializer expression yields std::vector<std::string>.
    bool arrayInitProducesString(const AstNode& initExpr, const std::map<std::string, bool>& varIsString) const {
        if (initExpr.type == AstNode::Type::StrMethod && (initExpr.value == "split" || initExpr.value == "tokens")) {
            return true;
        }
        if (initExpr.type == AstNode::Type::FileCall && fileCallGivesStrings(initExpr.value)) return true;
        if (initExpr.type == AstNode::Type::OsInfo && initExpr.value == "environ") return true;
        return arrayLiteralProducesString(initExpr, varIsString);
    }

    bool forInElementIsString(const AstNode& coll) const {
        std::string t = inferExprNexaType(coll);
        if (t == "[]string") return true;
        if (t == "arrayelt:string") return true;
        if (coll.type == AstNode::Type::ExprVarRef) {
            std::string d = lookupNexaDecl(coll.value);
            if (d == "[]string") return true;
        }
        if (coll.type == AstNode::Type::StrMethod && (coll.value == "split" || coll.value == "tokens")) return true;
        if (coll.type == AstNode::Type::FileCall && fileCallGivesStrings(coll.value)) return true;
        if (coll.type == AstNode::Type::OsInfo && coll.value == "environ") return true;
        if (coll.type == AstNode::Type::ExprArrayLiteral) {
            std::map<std::string, bool> empty;
            return arrayLiteralProducesString(coll, empty);
        }
        return false;
    }

    bool arrayLiteralProducesString(const AstNode& arrNode, const std::map<std::string, bool>& varIsString) const {
        if (arrNode.type != AstNode::Type::ExprArrayLiteral) return false;
        for (const auto& c : arrNode.children) {
            if (c.type == AstNode::Type::ExprStringLiteral) return true;
            if (exprProducesString(c)) return true;
            if (exprIsString(c, varIsString)) return true;
        }
        return false;
    }

    bool exprIsString(const AstNode& e, const std::map<std::string, bool>& varIsString) const {
        if (e.type == AstNode::Type::ExprMember && !e.children.empty()) {
            std::string ft = fieldTypeOfMemberExpr(e);
            return ft == "string";
        }
        if (e.type == AstNode::Type::ExprVarRef) {
            auto it = varIsString.find(e.value);
            return it != varIsString.end() && it->second;
        }
        if (e.type == AstNode::Type::ExprArrayIndex || e.type == AstNode::Type::ExprSlice) {
            return inferExprNexaType(e) == "string";
        }
        if (e.type == AstNode::Type::ExprCast) return e.value == "string";
        if (e.type == AstNode::Type::OsInfo) {
            const std::string& m = e.value;
            return m == "shell" || m == "newline" || m == "path_sep" || m == "lang"
                || m == "config_dir" || m == "cache_dir" || m == "desktop" || m == "endian";
        }
        if (e.type == AstNode::Type::OsGetenv || e.type == AstNode::Type::OsExec || e.type == AstNode::Type::OsPlatform || e.type == AstNode::Type::OsExeDir || e.type == AstNode::Type::OsExecutable || e.type == AstNode::Type::OsTempDir || e.type == AstNode::Type::OsArch || e.type == AstNode::Type::OsWhich || e.type == AstNode::Type::OsCwd || e.type == AstNode::Type::OsHostname || e.type == AstNode::Type::OsLocalIp || e.type == AstNode::Type::OsUsername || e.type == AstNode::Type::OsHome || e.type == AstNode::Type::OsGrepKeys || e.type == AstNode::Type::OsClipGet || e.type == AstNode::Type::OsLoad || e.type == AstNode::Type::ExprStringLiteral || e.type == AstNode::Type::FileRead || e.type == AstNode::Type::IoReadln || e.type == AstNode::Type::IoGetline || e.type == AstNode::Type::ExprTrim || e.type == AstNode::Type::CryptoCall) return true;
        // http.reply/raw/close hand back a 1/0 int, so they concatenate as a
        // number; every other http.* call yields a Result.
        if (e.type == AstNode::Type::HttpCall) return !httpVerbReturnsInt(e.value);
        // tcp.recv hands back the bytes it read; every other tcp.* call is an int.
        if (e.type == AstNode::Type::TcpCall) return e.value == "recv";
        // udp.recv the same, and udp.sender is the address the bytes came from.
        if (e.type == AstNode::Type::UdpCall) return e.value == "recv" || e.value == "sender";
        if (e.type == AstNode::Type::JsonCall && e.value == "stringify") return true;
        if (e.type == AstNode::Type::TermCall) return termCallIsString(e.value);
        if (e.type == AstNode::Type::FileCall) {
            const std::string& m = e.value;
            return m == "cwd" || m == "abspath" || m == "join" || m == "dirname" || m == "basename" || m == "extension" || m == "stem";
        }
        if (e.type == AstNode::Type::StrMethod) return strMethodReturnsString(e.value);
        if (e.type == AstNode::Type::FnCall) {
            return inferExprNexaType(e) == "string";
        }
        if (e.type == AstNode::Type::ExprAdd && e.children.size() >= 2) {
            return exprIsString(e.children[0], varIsString) || exprIsString(e.children[1], varIsString);
        }
        if (e.type == AstNode::Type::ExprTernary && e.children.size() >= 3) {
            return exprIsString(e.children[1], varIsString) || exprIsString(e.children[2], varIsString);
        }
        if (e.type == AstNode::Type::ExprMatch) return inferExprNexaType(e) == "string";
        // Any other call the type rules know returns text -- "x" + time.format(...)
        // -- is joined as text, never handed to std::to_string.
        if (e.type == AstNode::Type::ExprIntLiteral || e.type == AstNode::Type::ExprFloatLiteral ||
            e.type == AstNode::Type::ExprCharLiteral || e.type == AstNode::Type::ExprBoolLiteral) {
            return false;
        }
        try {
            return inferExprNexaType(e) == "string";
        } catch (...) {
            return false;
        }
    }

    bool exprIsFloat(const AstNode& e, const std::map<std::string, bool>& varIsFloat) const {
        if (e.type == AstNode::Type::ExprCast) return nexaIsFloatType(e.value);
        if (e.type == AstNode::Type::ExprMatch) return nexaIsFloatType(inferExprNexaType(e));
        if (e.type == AstNode::Type::ExprMember && !e.children.empty()) {
            std::string ft = fieldTypeOfMemberExpr(e);
            return nexaIsFloatType(ft);
        }
        if (e.type == AstNode::Type::ExprBits) return e.value != "bits";
        if (e.type == AstNode::Type::ExprFloatLiteral) return true;
        if (e.type == AstNode::Type::TimeNowMs) return true;
        if (e.type == AstNode::Type::MathCall) return true;
        if (e.type == AstNode::Type::PhysicsCall) {
            const std::string& m = e.value;
            return m == "ray_sphere" || m == "ray_box" || m == "ray_capsule" || m == "ray_mesh" ||
                   m == "hx" || m == "hy" || m == "hz" || m == "nx" || m == "ny" || m == "nz" ||
                   m == "x" || m == "y" || m == "z" || m == "vx" || m == "vy" || m == "vz" ||
                   m == "x1" || m == "y1" || m == "z1" || m == "x2" || m == "y2" || m == "z2" ||
                   m == "squash" || m == "snx" || m == "sny" || m == "snz" ||
                   m == "cx" || m == "cy" || m == "cz";
        }
        if (e.type == AstNode::Type::RandomCall) return e.value == "float";
        if (e.type == AstNode::Type::GfxCall) return e.value == "pad_axis";
        if (e.type == AstNode::Type::Gfx3dCall) return e.value == "pad_axis" || e.value == "ground" || e.value == "clip_length";
        if (e.type == AstNode::Type::ExprVarRef) {
            auto it = varIsFloat.find(e.value);
            return it != varIsFloat.end() && it->second;
        }
        if (e.type == AstNode::Type::ExprAdd || e.type == AstNode::Type::ExprSub || e.type == AstNode::Type::ExprMul ||
            e.type == AstNode::Type::ExprDiv || e.type == AstNode::Type::ExprMod ||
            e.type == AstNode::Type::ExprBitAnd || e.type == AstNode::Type::ExprBitOr || e.type == AstNode::Type::ExprBitXor ||
            e.type == AstNode::Type::ExprShl || e.type == AstNode::Type::ExprShr) {
            if (e.children.size() >= 2)
                return exprIsFloat(e.children[0], varIsFloat) || exprIsFloat(e.children[1], varIsFloat);
        }
        if (e.type == AstNode::Type::ExprBitNot && e.children.size() >= 1) {
            return exprIsFloat(e.children[0], varIsFloat);
        }
        return false;
    }

    bool exprIsChar(const AstNode& e, const std::map<std::string, bool>& varIsChar) const {
        if (e.type == AstNode::Type::ExprCast) return e.value == "char" || e.value == "unsigned char";
        if (e.type == AstNode::Type::ExprMember && !e.children.empty()) {
            std::string ft = fieldTypeOfMemberExpr(e);
            return ft == "char";
        }
        if (e.type == AstNode::Type::ExprCharLiteral) return true;
        if (e.type == AstNode::Type::ExprArrayIndex) {
            return inferExprNexaType(e) == "char";
        }
        if (e.type == AstNode::Type::ExprVarRef) {
            auto it = varIsChar.find(e.value);
            return it != varIsChar.end() && it->second;
        }
        // on ? ';' : c is a char when both arms are, so s += it appends the
        // character rather than its code ("59").
        if (e.type == AstNode::Type::ExprTernary && e.children.size() >= 3) {
            return exprIsChar(e.children[1], varIsChar) && exprIsChar(e.children[2], varIsChar);
        }
        return false;
    }

    bool exprIsBool(const AstNode& e, const std::map<std::string, bool>& varIsBool) const {
        if (e.type == AstNode::Type::ExprCast) return e.value == "bool";
        if (e.type == AstNode::Type::ExprBoolLiteral) return true;
        if (e.type == AstNode::Type::ExprVarRef) {
            auto it = varIsBool.find(e.value);
            return it != varIsBool.end() && it->second;
        }
        if (e.type == AstNode::Type::ExprMember && !e.children.empty()) {
            return fieldTypeOfMemberExpr(e) == "bool";
        }
        if (e.type == AstNode::Type::StrMethod) return strMethodReturnsBool(e.value);
        if (e.type == AstNode::Type::ExprIntLiteral || e.type == AstNode::Type::ExprFloatLiteral ||
            e.type == AstNode::Type::ExprStringLiteral || e.type == AstNode::Type::ExprCharLiteral) {
            return false;
        }
        // Anything else that is a bool by type -- a comparison, !x, a && b, a call
        // to a fn returning bool, flags[i] -- so "..." + (a < b) says true, as
        // "..." + ok already did, rather than 1.
        try {
            return inferExprNexaType(e) == "bool";
        } catch (...) {
            return false;
        }
    }

    // A function with no return type that returns a value is an int function.
    // Returning anything else from one used to reach the C++ compiler as a
    // conversion it refused -- or, for a float, one it made silently, dropping
    // the fraction. Said here instead, with the one-word fix.
    void checkInferredIntReturn(const AstNode& ret) const {
        if (inferredIntFn_.empty() || ret.children.empty()) return;
        const std::string t = inferExprNexaType(ret.children[0]);
        if (t.empty() || nexaIsNumericIntType(t) || t == "bool" || t == "char") return;
        const bool literal = inferredIntFn_ == "a function literal";
        std::string msg = (literal ? std::string("a function literal") : "function '" + inferredIntFn_ + "'") +
            " returns " + ((t == "float" || t == "string") ? "a " + t : t) +
            ", but a function with no return type returns int; declare it: " +
            (literal ? std::string("fn (...): ") : "fn " + inferredIntFn_ + "(...): ") + t;
        if (ret.line) msg += " at line " + std::to_string(ret.line);
        throw std::runtime_error(msg);
    }

    static void astClassifyReturns(const AstNode& n, bool& hasValueReturn, bool& hasVoidReturn) {
        if (n.type == AstNode::Type::Return) {
            if (n.children.empty()) hasVoidReturn = true;
            else hasValueReturn = true;
            return;
        }
        // A closure's returns are its own, not the enclosing function's.
        if (n.type == AstNode::Type::ExprLambda) return;
        for (const AstNode& c : n.children) astClassifyReturns(c, hasValueReturn, hasVoidReturn);
    }
    // Whether a `?` is among these statements, a closure's own aside.
    static bool stmtsHaveTry(const std::vector<AstNode>& stmts) {
        for (const AstNode& s : stmts) {
            if (s.type == AstNode::Type::ExprLambda) continue;
            if (s.type == AstNode::Type::ExprTry || stmtsHaveTry(s.children)) return true;
        }
        return false;
    }
    // main says what it returns, so a `return` of another type is an error here
    // and not a conversion C++ makes quietly (a float cut down to an int) or
    // refuses in its own words. A whole number may be returned as any integer
    // type or as a float, the way it may be assigned to one.
    void checkMainReturn(const AstNode& ret) const {
        if (mainRetType_.empty() || ret.children.empty()) return;
        const std::string& want = mainRetType_;
        const std::string got = inferExprNexaType(ret.children[0]);
        if (got.empty() || got == want) return;
        if (nexaIsNumericIntType(want) && nexaIsNumericIntType(got)) return;
        if (nexaIsFloatType(want) && (nexaIsFloatType(got) || nexaIsNumericIntType(got))) return;
        if (nexaIsResultType(want) && nexaIsResultType(got)) return;
        if (isPointerType(want) && isPointerType(got)) return;
        // "struct:P" and "enum:Color" are how those types are kept; the user wrote P.
        auto shown = [](std::string t) {
            for (const char* tag : {"struct:", "enum:"}) {
                size_t at;
                while ((at = t.find(tag)) != std::string::npos) t.erase(at, std::string(tag).size());
            }
            return t;
        };
        const std::string gotShown = shown(got);
        const bool vowel = std::string("aeiou").find(gotShown[0]) != std::string::npos;
        std::string msg = "main returns " + shown(want) + ", but this returns " + (vowel ? "an " : "a ") + gotShown;
        if (ret.line) msg += " at line " + std::to_string(ret.line);
        throw std::runtime_error(msg);
    }
    static void stmtsClassifyReturns(const std::vector<AstNode>& stmts, bool& hasValueReturn, bool& hasVoidReturn) {
        for (const AstNode& s : stmts) astClassifyReturns(s, hasValueReturn, hasVoidReturn);
    }
    static bool stmtsEndWithReturn(const std::vector<AstNode>& stmts) {
        return !stmts.empty() && stmts.back().type == AstNode::Type::Return;
    }

    void emitDefaultReturnForNexaFn(std::ostringstream& out, const std::string& nexaType) const {
        if (isPointerType(nexaType)) {
            out << "    return nullptr;\n";
        } else if (nexaIsNumericIntType(nexaType)) {
            out << "    return 0;\n";
        } else if (nexaType == "bool") {
            out << "    return false;\n";
        } else if (nexaIsFloatType(nexaType)) {
            out << "    return 0.0;\n";
        } else if (nexaType == "char") {
            out << "    return '\\0';\n";
        } else if (nexaType == "string") {
            out << "    return \"\";\n";
        } else if (isStructDeclType(nexaType)) {
            std::string cpp = structCppNames_.at(structNameFromDecl(nexaType));
            out << "    return " << cpp << "{};\n";
        } else if (isEnumDeclType(nexaType)) {
            std::string en = enumNameFromDecl(nexaType);
            if (enumHasPayload(en)) out << "    return {};\n";
            else out << "    return " << enumCppNames_.at(en) << "::" << enumFirstVariant_.at(en) << ";\n";
        } else if (nexaIsSliceType(nexaType) || nexaIsMapType(nexaType) || nexaIsFnType(nexaType) || nexaIsResultType(nexaType) || nexaType == "json") {
            out << "    return " << nexaTypeToCpp(nexaType) << "{};\n";
        } else {
            out << "    return 0;\n";
        }
    }

    std::string structMethodReturnCpp(const AstNode& node, bool* voidFnOut) const {
        bool hasValRet = false, hasVoidRet = false;
        stmtsClassifyReturns(node.children, hasValRet, hasVoidRet);
        if (hasValRet && hasVoidRet) {
            throw std::runtime_error("method '" + node.value + "' mixes 'return;' and 'return expr;'");
        }
        bool voidFn = false;
        std::string retCpp;
        if (!node.fnReturnType.empty()) {
            if (node.fnReturnType == "void") {
                if (hasValRet) throw std::runtime_error("cannot return a value from void method '" + node.value + "'");
                voidFn = true;
                retCpp = "void";
            } else {
                if (hasVoidRet) {
                    throw std::runtime_error("return with no value in method '" + node.value + "'");
                }
                retCpp = nexaTypeToCpp(node.fnReturnType);
            }
        } else {
            voidFn = !hasValRet;
            retCpp = hasValRet ? "int" : "void";
        }
        if (voidFnOut) *voidFnOut = voidFn;
        return retCpp;
    }

    void emitStructMethodDecl(std::ostringstream& out, const AstNode& node) {
        if (fnHasTypeParams(node)) return;
        std::string retCpp = structMethodReturnCpp(node, nullptr);
        out << "    " << retCpp << " " << node.value << "(";
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            if (i > 0) out << ", ";
            out << paramSigCpp(node, i);
        }
        out << ");\n";
    }

    // The file-scope names a function body starts from.
    struct GlobalScope {
        const std::map<std::string, std::string>* varMap;
        const std::map<std::string, bool>* isString;
        const std::map<std::string, bool>* isConst;
        const std::map<std::string, bool>* isFloat;
        const std::map<std::string, bool>* isChar;
        const std::map<std::string, bool>* isBool;
        const std::map<std::string, bool>* isEnum;
    };

    void emitStructMethodBody(std::ostringstream& out, const AstNode& node, const std::string& cppStruct,
                              const GlobalScope* globals = nullptr) {
        if (fnHasTypeParams(node)) return;
        bool voidFn = false;
        std::string retCpp = structMethodReturnCpp(node, &voidFn);
        bool hasValRet = false, hasVoidRet = false;
        stmtsClassifyReturns(node.children, hasValRet, hasVoidRet);
        out << retCpp << " " << cppStruct << "::" << node.value << "(";
        std::map<std::string, std::string> varMap;
        if (globals) varMap = *globals->varMap;
        int varIdx = 0;
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            if (i > 0) out << ", ";
            std::string pname = preserveNames_ ? preservedVarName(node.paramNames[i], varMap) : ("__nexa_param_" + std::to_string(i));
            out << paramSigCpp(node, i) << " " << pname;
            varMap[node.paramNames[i]] = pname;
        }
        out << ") {\n";
        varIdx = static_cast<int>(node.paramNames.size());
        std::map<std::string, bool> varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum;
        if (globals) {
            varIsString = *globals->isString;
            varIsConst = *globals->isConst;
            varIsFloat = *globals->isFloat;
            varIsChar = *globals->isChar;
            varIsBool = *globals->isBool;
            varIsEnum = *globals->isEnum;
        }
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            const std::string& pt = canonicalParamType(node, i);
            varIsString[node.paramNames[i]] = (pt == "string");
            varIsFloat[node.paramNames[i]] = nexaIsFloatType(pt);
            varIsChar[node.paramNames[i]] = (pt == "char");
            varIsBool[node.paramNames[i]] = (pt == "bool");
            varIsEnum[node.paramNames[i]] = isEnumDeclType(pt);
        }
        varStructPush();
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            if (isStructDeclType(canonicalParamType(node, i))) {
                varStructDeclare(node.paramNames[i], structNameFromDecl(canonicalParamType(node, i)));
            }
        }
        nexaDeclStack_.push_back(globalNexaDecl_);
        for (size_t i = 0; i < node.paramNames.size(); i++) {
            nexaDeclStack_.back()[node.paramNames[i]] = canonicalParamType(node, i);
        }
        nexaDeclStack_.back()["self"] = node.receiverType.empty() ? std::string("struct:") : node.receiverType;
        if (isStructDeclType(node.receiverType)) {
            varStructDeclare("self", structNameFromDecl(node.receiverType));
        }
        methodSelfType_ = node.receiverType;
        emitFnRet_ = voidFn ? EmitFnRet::VoidFn : EmitFnRet::IntFn;
        tryFnRet_ = node.fnReturnType; tryFnName_ = node.value; tryInMain_ = false;
        inferredIntFn_ = (node.fnReturnType.empty() && hasValRet) ? node.value : std::string();
        emitBlockStatements(out, node.children, varMap, varIdx, varIsString, varIsConst, varIsFloat,
                            varIsChar, varIsBool, varIsEnum);
        emitFnRet_ = EmitFnRet::Main;
        tryInMain_ = true; tryFnRet_.clear(); tryFnName_.clear();
        inferredIntFn_.clear();
        methodSelfType_.clear();
        nexaDeclStack_.pop_back();
        varStructPop();
        emitImplicitFnTail(out, node, hasValRet);
        out << "}\n\n";
    }

    void emitImplicitFnTail(std::ostringstream& out, const AstNode& node, bool hasValRet) const {
        if (stmtsEndWithReturn(node.children)) {
            return;
        }
        if (!node.fnReturnType.empty()) {
            if (node.fnReturnType != "void") {
                emitDefaultReturnForNexaFn(out, node.fnReturnType);
            }
            return;
        }
        if (hasValRet) {
            out << "    return 0;\n";
        }
    }

    void emitBlock(std::ostringstream& out, const std::vector<AstNode>& children,
                   std::map<std::string, std::string>& varMap, int& varIdx,
                   std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                   std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                   std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                   const std::string& indent = "    ", bool inStringSwitchCase = false,
                   const std::map<std::string, std::string>* injectNexaDecl = nullptr) {
        nexaDeclStack_.push_back({});
        if (injectNexaDecl) {
            for (const auto& kv : *injectNexaDecl) nexaDeclStack_.back()[kv.first] = kv.second;
        }
        varStructPush();
        // Lexical scoping: declarations inside this block (including shadows of
        // outer names) must not survive past it, so snapshot the name map and
        // per-variable type flags and restore them on exit.
        std::map<std::string, std::string> savedVarMap = varMap;
        std::map<std::string, bool> savedIsString = varIsString;
        std::map<std::string, bool> savedIsConst = varIsConst;
        std::map<std::string, bool> savedIsFloat = varIsFloat;
        std::map<std::string, bool> savedIsChar = varIsChar;
        std::map<std::string, bool> savedIsBool = varIsBool;
        std::map<std::string, bool> savedIsEnum = varIsEnum;
        emitBlockStatements(out, children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent, inStringSwitchCase);
        varMap = std::move(savedVarMap);
        varIsString = std::move(savedIsString);
        varIsConst = std::move(savedIsConst);
        varIsFloat = std::move(savedIsFloat);
        varIsChar = std::move(savedIsChar);
        varIsBool = std::move(savedIsBool);
        varIsEnum = std::move(savedIsEnum);
        varStructPop();
        nexaDeclStack_.pop_back();
    }

    void emitBlockStatements(std::ostringstream& out, const std::vector<AstNode>& children,
                   std::map<std::string, std::string>& varMap, int& varIdx,
                   std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                   std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                   std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                   const std::string& indent = "    ", bool inStringSwitchCase = false) {
        markPushMoves(children);
        std::vector<const AstNode*> deferOpen;  // scopes opened for a defer that can throw (closed after the loop)
        for (const AstNode& child : children) {
            LineMarkScope lineMark(lineDirectives_, out, child, indent);
            std::vector<const AstNode*> printPieces;  // a print whose lone + chain is printed piece by piece
            if (child.type == AstNode::Type::LetDestructure) {
                if (child.children.empty()) {
                    throw std::runtime_error("let destructure has no value");
                }
                const std::string tmp = "__nexa_d" + std::to_string(varIdx++);
                const std::string rhsT = inferExprNexaType(child.children[0]);
                const std::string applied = isStructDeclType(rhsT) ? structNameFromDecl(rhsT) : child.value;
                out << indent << nexaTypeToCpp("struct:" + applied) << " " << tmp << " = "
                    << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool)
                    << ";\n";
                auto fields = structFields_.find(applied);
                for (const std::string& f : child.paramNames) {
                    std::string vname = preserveNames_ ? preservedVarName(f, varMap)
                                                      : ("__nexa_var_" + std::to_string(varIdx++));
                    std::string ft = (fields != structFields_.end() && fields->second.count(f))
                        ? fields->second.at(f) : std::string("int");
                    out << indent << nexaTypeToCpp(ft) << " " << vname << " = " << tmp << "."
                        << f << ";\n";
                    varMap[f] = vname;
                    varIsString[f] = (ft == "string");
                    varIsFloat[f] = nexaIsFloatType(ft);
                    varIsChar[f] = (ft == "char");
                    varIsBool[f] = (ft == "bool");
                    varIsEnum[f] = isEnumDeclType(ft);
                    varIsConst[f] = false;
                    if (!nexaDeclStack_.empty()) nexaDeclStack_.back()[f] = ft;
                    if (isStructDeclType(ft)) varStructDeclare(f, structNameFromDecl(ft));
                }
                continue;
            }
            if (child.type == AstNode::Type::Variable) {
                std::string vname = preserveNames_ ? preservedVarName(child.value, varMap) : ("__nexa_var_" + std::to_string(varIdx++));
                // `let x = x + 1;` over an outer x reads the outer one: the new name takes
                // over only once the initializer has been written (at the end of this branch).
                const auto shadowed = varMap.find(child.value);
                // The same goes for its type: `let xs = xs.sum();` is an int made from a
                // slice. What the outer x was is put back while the initializer is written.
                struct OuterTypes {
                    bool active = false;
                    std::map<std::string, bool>* maps[6];
                    int had[6] = {0, 0, 0, 0, 0, 0};
                    bool val[6] = {false, false, false, false, false, false};
                    std::string decl;
                } outer;
                if (shadowed != varMap.end() && exprUsesName(child.children, child.value)) {
                    outer.active = true;
                    std::map<std::string, bool>* ms[6] = {&varIsString, &varIsFloat, &varIsChar, &varIsBool, &varIsEnum, &varIsConst};
                    for (int k = 0; k < 6; k++) {
                        outer.maps[k] = ms[k];
                        auto it = ms[k]->find(child.value);
                        outer.had[k] = it != ms[k]->end();
                        outer.val[k] = outer.had[k] && it->second;
                    }
                    outer.decl = lookupNexaDecl(child.value);
                }
                auto swapTypes = [&]() {
                    if (!outer.active) return;
                    for (int k = 0; k < 6; k++) {
                        auto it = outer.maps[k]->find(child.value);
                        const int hadNow = it != outer.maps[k]->end();
                        const bool valNow = hadNow && it->second;
                        if (outer.had[k]) (*outer.maps[k])[child.value] = outer.val[k];
                        else outer.maps[k]->erase(child.value);
                        outer.had[k] = hadNow;
                        outer.val[k] = valNow;
                    }
                    if (!nexaDeclStack_.empty()) {
                        std::string declNow = nexaDeclStack_.back().count(child.value) ? nexaDeclStack_.back()[child.value] : std::string();
                        if (outer.decl.empty()) nexaDeclStack_.back().erase(child.value);
                        else nexaDeclStack_.back()[child.value] = outer.decl;
                        outer.decl = declNow;
                    }
                };
                varMap[child.value] = shadowed != varMap.end() ? shadowed->second : vname;
                varIsConst[child.value] = child.isConst;
                bool isFloat = nexaIsFloatType(child.declType) || child.initIsFloat;
                bool isChar = (!child.declType.empty() && child.declType == "char") || child.initIsChar;
                bool isBool = (!child.declType.empty() && child.declType == "bool") || child.initIsBool;
                varIsFloat[child.value] = isFloat;
                varIsChar[child.value] = isChar;
                varIsBool[child.value] = isBool;
                varIsEnum[child.value] = !child.declType.empty() && isEnumDeclType(child.declType);
                bool isArray = child.initFromArray || (!child.children.empty() && child.children[0].type == AstNode::Type::ExprArrayLiteral);
                bool isStrArr = isArray && !child.children.empty() && arrayInitProducesString(child.children[0], varIsString);
                bool isStr = !isArray && !isPointerType(child.declType) && !isStructDeclType(child.declType) && !isCppDeclType(child.declType) && !isEnumDeclType(child.declType) && (!child.declType.empty() ? (child.declType == "string") : (child.initUninitialized || child.initFromReadln || child.initFromFileRead || (!child.initIsInt && !child.initIsBool && !child.initIsFloat && !child.initIsChar && !child.initFromDllLoad && child.children.empty()) ||
                    (!child.children.empty() && exprProducesString(child.children[0]))));
                // Refine from expression type (e.g. s[i] -> char, parts[i] -> string).
                if (child.declType.empty() && !isArray && !child.children.empty()) {
                    std::string it = inferExprNexaType(child.children[0]);
                    if (isPointerType(it)) {
                        isStr = false;
                        isChar = false;
                        isFloat = false;
                        isBool = false;
                        varIsChar[child.value] = false;
                        varIsFloat[child.value] = false;
                        varIsBool[child.value] = false;
                    } else if (it == "char") {
                        isChar = true;
                        isStr = false;
                        isFloat = false;
                        isBool = false;
                        varIsChar[child.value] = true;
                        varIsFloat[child.value] = false;
                        varIsBool[child.value] = false;
                    } else if (it == "string") {
                        isStr = true;
                        isChar = false;
                        varIsChar[child.value] = false;
                    } else if (it == "int") {
                        isStr = false;
                        isChar = false;
                        varIsChar[child.value] = false;
                    } else if (nexaIsFloatType(it)) {
                        isFloat = true;
                        isStr = false;
                        varIsFloat[child.value] = true;
                    } else if (it == "bool") {
                        isBool = true;
                        isStr = false;
                        varIsBool[child.value] = true;
                    } else if (it == "json" || nexaIsSliceType(it) || nexaIsMapType(it) || nexaIsFnType(it) || nexaIsResultType(it) || isStructDeclType(it)) {
                        isStr = false;
                        isChar = false;
                        isFloat = false;
                        isBool = false;
                        varIsChar[child.value] = false;
                        varIsFloat[child.value] = false;
                        varIsBool[child.value] = false;
                    }
                }
                varIsString[child.value] = isStr || isStrArr;
                {
                    std::string declForStruct = child.declType.empty() ? nexaDeclFromVariableAst(child) : child.declType;
                    if (isStructDeclType(declForStruct) && !child.isFixedArray) {
                        varStructDeclare(child.value, structNameFromDecl(declForStruct));
                    }
                }
                if (!nexaDeclStack_.empty()) {
                    nexaDeclStack_.back()[child.value] = nexaDeclFromVariableAst(child);
                }
                swapTypes();  // the initializer below sees the outer variable's type
                if (child.initFromReadln) {
                    out << indent << "std::string " << vname << " = __nexa_io_readln();\n";
                } else if (child.initFromDllLoad) {
                    out << indent << "#ifdef _WIN32\n";
                    out << indent << "__nexa_dll_handles.push_back((void*)LoadLibraryA(\"" << escapeString(child.initValue) << "\"));\n";
                    out << indent << "#elif defined(NEXA_WASM) && !defined(__EMSCRIPTEN__)\n";
                    out << indent << "__nexa_dll_handles.push_back(nullptr);\n";
                    out << indent << "#else\n";
                    out << indent << "__nexa_dll_handles.push_back(dlopen(\"" << escapeString(child.initValue) << "\", RTLD_LAZY));\n";
                    out << indent << "#endif\n";
                    out << indent << "int " << vname << " = (int)__nexa_dll_handles.size() - 1;\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsGetenv &&
                           child.children[0].children.empty()) {
                    const std::string& envName = child.children[0].value;
                    out << indent << "const char* __nexa_ge_" << varIdx << " = getenv(\"" << escapeString(envName) << "\");\n";
                    out << indent << "std::string " << vname << " = __nexa_ge_" << varIdx << " ? __nexa_ge_" << varIdx << " : \"\";\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsPlatform) {
                    out << indent << "std::string " << vname << " = __nexa_os_platform();\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsExeDir) {
                    out << indent << "std::string " << vname << " = __nexa_exe_dir();\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsGrepKeys) {
                    out << indent << "std::string " << vname << " = __nexa_os_grepkeys();\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsKeyPressed) {
                    out << indent << "int " << vname << " = __nexa_os_keypressed();\n";
                } else if (!child.children.empty() && child.children[0].type == AstNode::Type::OsGetProcessId) {
                    std::string rhs = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    if (!child.declType.empty() && child.declType == "string") {
                        out << indent << "std::string " << vname << " = std::to_string(" << rhs << ");\n";
                    } else {
                        out << indent << "int " << vname << " = " << rhs << ";\n";
                    }
                } else if (child.initUninitialized) {
                    std::string c = child.isConst ? "const " : "";
                    if (child.isFixedArray) {
                        std::string cfix = child.isConst ? "const " : "";
                        if (isStructDeclType(child.declType) || isCppDeclType(child.declType)) {
                            out << indent << cfix << nexaTypeToCpp(child.declType) << " " << vname << "[" << child.arraySize << "]{};\n";
                        } else {
                            std::string cppType = nexaTypeToCpp(child.declType);
                            out << indent << cfix << cppType << " " << vname << "[" << child.arraySize << "];\n";
                        }
                    } else if (!child.declType.empty() && isPointerType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = nullptr;\n";
                    } else if (!child.declType.empty() && nexaIsNumericIntType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = 0;\n";
                    } else if (!child.declType.empty() && child.declType == "bool") {
                        out << indent << c << "bool " << vname << " = false;\n";
                    } else if (!child.declType.empty() && child.declType == "float") {
                        out << indent << c << "double " << vname << " = 0.0;\n";
                    } else if (!child.declType.empty() && child.declType == "float32") {
                        out << indent << c << "float " << vname << " = 0.0f;\n";
                    } else if (!child.declType.empty() && child.declType == "char") {
                        out << indent << c << "char " << vname << " = '\\0';\n";
                    } else if (!child.declType.empty() && isStructDeclType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << "{};\n";
                    } else if (!child.declType.empty() && isCppDeclType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << "{};\n";
                    } else if (!child.declType.empty() && isEnumDeclType(child.declType)) {
                        std::string en = enumNameFromDecl(child.declType);
                        std::string cpp = enumCppNames_.at(en);
                        if (enumHasPayload(en)) out << indent << c << cpp << " " << vname << " = {};\n";
                        else out << indent << c << cpp << " " << vname << " = " << cpp << "::" << enumFirstVariant_.at(en) << ";\n";
                    } else if (!child.declType.empty() && (nexaIsSliceType(child.declType) || nexaIsMapType(child.declType) || nexaIsFnType(child.declType) || nexaIsResultType(child.declType) || child.declType == "json")) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << ";\n";
                    } else {
                        out << indent << c << "std::string " << vname << ";\n";
                    }
                } else if (child.initFromFileRead && !child.children.empty()) {
                    std::string c = child.isConst ? "const " : "";
                    out << indent << c << "std::string " << vname << " = "
                        << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                } else if (isArray && !child.children.empty()) {
                    std::string c = child.isConst ? "const " : "";
                    std::string decl = nexaDeclFromVariableAst(child);
                    if (!nexaIsSliceType(decl)) decl = arrayInitProducesString(child.children[0], varIsString) ? "[]string" : "[]int";
                    out << indent << c << nexaTypeToCpp(decl) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                } else if (!child.children.empty() && !child.declType.empty() &&
                           (nexaIsSliceType(child.declType) || nexaIsMapType(child.declType) || nexaIsFnType(child.declType) || nexaIsResultType(child.declType) || child.declType == "json")) {
                    std::string c = child.isConst ? "const " : "";
                    out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = "
                        << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                } else if (!child.children.empty()) {
                    std::string c = child.isConst ? "const " : "";
                    if (!child.declType.empty() && isPointerType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    } else if (!child.declType.empty() && nexaIsNumericIntType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    } else if (!child.declType.empty() && isEnumDeclType(child.declType)) {
                        std::string en = enumNameFromDecl(child.declType);
                        out << indent << c << enumCppNames_.at(en) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    } else if (!child.declType.empty() && isStructDeclType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    } else if (!child.declType.empty() && isCppDeclType(child.declType)) {
                        out << indent << c << nexaTypeToCpp(child.declType) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    } else {
                        bool useBool = !child.declType.empty() ? (child.declType == "bool") : child.initIsBool;
                        bool useInt = !child.declType.empty() ? nexaIsNumericIntType(child.declType) : child.initIsInt;
                        bool useFloat = !child.declType.empty() ? nexaIsFloatType(child.declType) : child.initIsFloat;
                        bool use32 = child.declType == "float32";
                        bool useChar = !child.declType.empty() ? (child.declType == "char") : child.initIsChar;
                    std::string inferredPtr;
                    std::string inferredInt;
                    std::string inferredOther;
                    if (child.declType.empty()) {
                        std::string it = inferExprNexaType(child.children[0]);
                        if (isPointerType(it)) {
                            inferredPtr = it;
                        } else if (nexaIsNumericIntType(it)) {
                            inferredInt = it;
                        } else if (isStructDeclType(it) || nexaIsSliceType(it) || nexaIsMapType(it) || nexaIsFnType(it) || nexaIsResultType(it) || isEnumDeclType(it) || isCppDeclType(it) || it == "json") {
                            inferredOther = it;
                        } else if (it == "char") {
                                useChar = true;
                                useInt = false;
                                useFloat = false;
                                useBool = false;
                            } else if (it == "string") {
                                useChar = false;
                                useInt = false;
                                useFloat = false;
                                useBool = false;
                            } else if (nexaIsFloatType(it)) {
                                useFloat = true;
                                use32 = it == "float32";
                                useInt = false;
                                useChar = false;
                                useBool = false;
                            } else if (it == "bool") {
                                useBool = true;
                                useInt = false;
                                useChar = false;
                                useFloat = false;
                            }
                        }
                        if (!inferredPtr.empty()) {
                            out << indent << c << nexaTypeToCpp(inferredPtr) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                        } else if (!inferredInt.empty()) {
                            out << indent << c << nexaTypeToCpp(inferredInt) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                        } else if (!inferredOther.empty()) {
                            out << indent << c << nexaTypeToCpp(inferredOther) << " " << vname << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                        } else {
                            const bool asString = !useBool && !useFloat && !useChar && !useInt;
                            std::string cppType = c + (useBool ? "bool " : useFloat ? (use32 ? "float " : "double ") : useChar ? "char " : (useInt ? "int " : "std::string "));
                            std::string init = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                            // A header's const char* can be NULL, which std::string cannot take.
                            if (asString && hasForeignCode_ && semMaybeForeign(child.children[0])) init = "__nexa_text(" + init + ")";
                            out << indent << cppType << vname << " = " << init << ";\n";
                        }
                    }
                } else if (child.initIsBool || (!child.declType.empty() && child.declType == "bool")) {
                    std::string c = child.isConst ? "const " : "";
                    out << indent << c << "bool " << vname << " = " << (child.initValue == "true" ? "true" : "false") << ";\n";
                } else if (child.initIsInt || (!child.declType.empty() && nexaIsNumericIntType(child.declType))) {
                    std::string c = child.isConst ? "const " : "";
                    std::string cppT = (!child.declType.empty() && nexaIsNumericIntType(child.declType)) ? nexaTypeToCpp(child.declType) : "int";
                    out << indent << c << cppT << " " << vname << " = " << emitIntLiteral(child.initValue) << ";\n";
                } else {
                    std::string c = child.isConst ? "const " : "";
                    out << indent << c << "std::string " << vname << " = " << emitCppStringValue(child.initValue) << ";\n";
                }
                swapTypes();  // and from here on, the new variable's
                varMap[child.value] = vname;
            } else if ((child.type == AstNode::Type::IoPrintln || child.type == AstNode::Type::IoPrint) &&
                       printConcatPieces(child, varIsString, printPieces)) {
                const bool err = child.initValue == "stderr";
                std::string call = useStr("put") + std::string("(") + (err ? "stderr" : "stdout") + ", " +
                                   (child.type == AstNode::Type::IoPrintln ? "true" : "false") + ", {";
                for (size_t i = 0; i < printPieces.size(); ++i) {
                    if (i) call += ", ";
                    call += emitCatPiece(*printPieces[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                // io.eprintln flushes stdout first, so what was printed before comes out before it.
                out << indent << (err ? "fflush(stdout); " : "") << call << "});\n";
            } else if ((child.type == AstNode::Type::IoPrintln || child.type == AstNode::Type::IoPrint) &&
                       child.initValue == "stderr" && !printLineFirst(child)) {
                // io.eprint / io.eprintln: each argument written straight to stderr, as
                // println writes to stdout -- after stdout is flushed, so what the
                // program printed before an error comes out before it.
                out << indent << "fflush(stdout);\n";
                emitIoPrintArgs(out, indent, child.children, varMap, varIsString, varIsFloat, varIsChar,
                                varIsBool, varIsEnum, child.type == AstNode::Type::IoPrintln, "stderr");
            } else if ((child.type == AstNode::Type::IoPrintln || child.type == AstNode::Type::IoPrint) &&
                       printHoists(child)) {
                out << indent << "{\n";
                const std::string ind2 = indent + "    ";
                AstNode synth = child;
                std::vector<std::string> names;
                nexaDeclStack_.push_back({});
                for (size_t ai = 0; ai < child.children.size(); ++ai) {
                    const AstNode& a = child.children[ai];
                    if (printValueStays(a)) continue;
                    const std::string t = inferExprNexaType(a);
                    const std::string e = emitExpr(a, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    const std::string name = "__nexa_p" + std::to_string(errCounter_++);
                    out << ind2 << "auto&& " << name << " = " << e << ";\n";
                    AstNode ref{AstNode::Type::ExprVarRef, name, {}};
                    ref.line = a.line;
                    ref.srcFile = a.srcFile;
                    synth.children[ai] = ref;
                    names.push_back(name);
                    varMap[name] = name;
                    nexaDeclStack_.back()[name] = t;
                    varIsString[name] = t == "string";
                    varIsFloat[name] = nexaIsFloatType(t);
                    varIsChar[name] = t == "char";
                    varIsBool[name] = t == "bool";
                }
                std::vector<AstNode> one{synth};
                emitBlock(out, one, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, ind2, inStringSwitchCase);
                for (const std::string& name : names) {
                    varMap.erase(name);
                    varIsString.erase(name);
                    varIsFloat.erase(name);
                    varIsChar.erase(name);
                    varIsBool.erase(name);
                }
                nexaDeclStack_.pop_back();
                out << indent << "}\n";
            } else if ((child.type == AstNode::Type::IoPrintln || child.type == AstNode::Type::IoPrint) &&
                       printLineFirst(child)) {
                // io.println("value ", check(-1)) where check can throw: nothing is printed
                // until every argument has its value, as with one argument.
                std::string line = "std::string()";
                for (const AstNode& a : child.children) {
                    const std::string t = inferExprNexaType(a);
                    const std::string e = emitExpr(a, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    if (nexaIsSliceType(t) || nexaIsMapType(t)) {
                        needShow_ = true;
                        line += " + __nexa_show(" + e + ")";
                    } else if (t == "json") {
                        line += " + (" + e + ").stringify()";
                    } else if (isEnumDeclType(t)) {
                        line += " + std::to_string(" + enumPrintfCast(t, e) + ")";
                    } else {
                        line += " + " + emitConcatOperand(a, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    }
                }
                // An io.eprint whose arguments may throw comes here too, to stderr.
                const bool err = child.initValue == "stderr";
                const char* stream = err ? "stderr" : "stdout";
                out << indent << "{ const std::string __nexa_line = " << line << ";"
                    << (err ? " fflush(stdout);" : "")
                    << " fwrite(__nexa_line.data(), 1, __nexa_line.size(), " << stream << ");"
                    << (child.type == AstNode::Type::IoPrintln ? std::string(" fputc('\\n', ") + stream + ");" : std::string())
                    << " }\n";
            } else if (child.type == AstNode::Type::IoPrintln) {
                if (!child.children.empty()) {
                    emitIoPrintArgs(out, indent, child.children, varMap, varIsString, varIsFloat, varIsChar, varIsBool,
                                    varIsEnum, true, "stdout");
                } else if (child.isVarRef) {
                    std::string v = cppVarName(varMap, child.value);
                    AstNode vref{AstNode::Type::ExprVarRef, child.value, {}};
                    std::string ntype = inferExprNexaType(vref);
                    bool isStr = (ntype == "string");
                    bool isF = nexaIsFloatType(ntype);
                    bool isC = (ntype == "char");
                    bool isNexaEnum = !ntype.empty() && ntype.size() >= 5 && ntype.compare(0, 5, "enum:") == 0;
                    if (nexaIsSliceType(ntype) || nexaIsMapType(ntype)) {
                        needShow_ = true;
                        out << indent << "puts(__nexa_show(" << v << ").c_str());\n";
                    } else if (isStr) {
                        out << indent << "fwrite(" << v << ".data(), 1, " << v << ".size(), stdout); fputc('\\n', stdout);\n";
                    } else if (isF) {
                        out << indent << "printf(\"%g\\n\", " << v << ");\n";
                    } else if (isC) {
                        out << indent << "printf(\"%c\\n\", " << v << ");\n";
                    } else if (ntype == "bool") {
                        out << indent << "fputs(" << v << " ? \"true\\n\" : \"false\\n\", stdout);\n";
                    } else if (nexaIsNumericIntType(ntype)) {
                        emitIntegerPrintf(out, indent, ntype, v, true);
                    } else {
                        std::string arg = isNexaEnum ? enumPrintfCast(ntype, v) : v;
                        out << indent << "printf(\"%d\\n\", " << arg << ");\n";
                    }
                } else {
                    out << indent << "puts(\"" << escapeString(child.value) << "\");\n";
                }
            } else if (child.type == AstNode::Type::IoPrint) {
                if (!child.children.empty()) {
                    emitIoPrintArgs(out, indent, child.children, varMap, varIsString, varIsFloat, varIsChar, varIsBool,
                                    varIsEnum, false, "stdout");
                } else if (child.isVarRef) {
                    std::string v = cppVarName(varMap, child.value);
                    AstNode vref{AstNode::Type::ExprVarRef, child.value, {}};
                    std::string ntype = inferExprNexaType(vref);
                    bool isStr = (ntype == "string");
                    bool isF = nexaIsFloatType(ntype);
                    bool isC = (ntype == "char");
                    bool isNexaEnum = !ntype.empty() && ntype.size() >= 5 && ntype.compare(0, 5, "enum:") == 0;
                    if (isStr) {
                        out << indent << "fwrite(" << v << ".data(), 1, " << v << ".size(), stdout);\n";
                    } else if (isF) {
                        out << indent << "printf(\"%g\", " << v << ");\n";
                    } else if (isC) {
                        out << indent << "printf(\"%c\", " << v << ");\n";
                    } else if (ntype == "bool") {
                        out << indent << "fputs(" << v << " ? \"true\" : \"false\", stdout);\n";
                    } else if (nexaIsNumericIntType(ntype)) {
                        emitIntegerPrintf(out, indent, ntype, v, false);
                    } else {
                        std::string arg = isNexaEnum ? enumPrintfCast(ntype, v) : v;
                        out << indent << "printf(\"%d\", " << arg << ");\n";
                    }
                } else {
                    out << indent << "fputs(\"" << escapeString(child.value) << "\", stdout);\n";
                }
            } else if (child.type == AstNode::Type::IoFlush) {
                out << indent << "fflush(stdout);\n";
            } else if (child.type == AstNode::Type::FileRead) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::TermCall) {
                out << indent << "(void)(" << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::Defer) {
                // One that can throw (NexaC's own errors): its body is a function body for the
                // tests in it, whose error leaves the body and is taken on after the scope. An
                // error already on its way out is put aside while the body runs, and back after.
                const bool ownDefer = ownErrors_ && throwingDefers_.count(&child) > 0;
                if (ownDefer) {
                    if (deferJumpKinds_.count(&child)) {
                        const int id = deferJumpSeq_++;
                        deferJumpIds_[&child] = id;
                        deferJumpUsed_[&child] = 0;
                        if (deferJumpKinds_[&child] & kDeferReturn) out << indent << "int __nexa_dr" << id << " = 0;\n";
                    }
                    out << indent << "{\n";
                    deferOpen.push_back(&child);
                }
                out << indent << "auto __nexa_defer_" << (deferSeq_++) << " = __nexa_make_defer([&]() {\n";
                const AstNode& deferBody = child.children[0];
                if (ownDefer) {
                    out << indent << "    std::string __nexa_dm; const bool __nexa_dw = __nexa_defer_in(__nexa_dm);\n"
                        << indent << "    [&]() /*__nexa_fnbody*/{\n";
                    std::vector<std::string> savedCatch;
                    savedCatch.swap(errCatchLabels_);
                    const EmitFnRet savedRet = emitFnRet_;
                    const std::string savedTryRet = tryFnRet_, savedTryName = tryFnName_, savedMainRet = mainRetType_,
                                      savedInferred = inferredIntFn_;
                    const bool savedTryMain = tryInMain_, savedOnThread = errOnThread_;
                    errOnThread_ = false;
                    emitFnRet_ = EmitFnRet::VoidFn;
                    tryFnRet_ = "void"; tryFnName_ = "a defer"; tryInMain_ = false;
                    mainRetType_.clear();
                    inferredIntFn_.clear();
                    emitBlock(out, deferBody.children, varMap, varIdx, varIsString, varIsConst, varIsFloat,
                              varIsChar, varIsBool, varIsEnum, indent + "        ");
                    errCatchLabels_.swap(savedCatch);
                    emitFnRet_ = savedRet;
                    tryFnRet_ = savedTryRet; tryFnName_ = savedTryName; tryInMain_ = savedTryMain;
                    errOnThread_ = savedOnThread;
                    mainRetType_ = savedMainRet;
                    inferredIntFn_ = savedInferred;
                    out << indent << "    }();\n"
                        << indent << "    __nexa_defer_out(__nexa_dw, __nexa_dm);\n";
                } else {
                    emitBlock(out, deferBody.children, varMap, varIdx, varIsString, varIsConst, varIsFloat,
                              varIsChar, varIsBool, varIsEnum, indent + "    ");
                }
                out << indent << "});\n";
            } else if (child.type == AstNode::Type::FileWrite) {
                emitFileWriteOrAppend(out, indent, child, varMap, varIsString, varIsFloat, varIsChar, varIsBool, 0);
            } else if (child.type == AstNode::Type::FileAppend) {
                emitFileWriteOrAppend(out, indent, child, varMap, varIsString, varIsFloat, varIsChar, varIsBool, 1);
            } else if (child.type == AstNode::Type::FileExists) {
                out << indent << "(void)__nexa_file_exists("
                    << emitFilePathCStr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::FileMkdir) {
                out << indent << "(void)__nexa_file_mkdir("
                    << emitFilePathCStr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::FileCall) {
                out << indent << "(void)(" << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::GfxCall || child.type == AstNode::Type::UiCall) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::Gfx3dCall) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::PhysicsCall) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::JsonCall) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::HttpCall) {
                // An http call whose answer nobody keeps still has to happen:
                // http.reply(...) and http.close(...) are written for what they
                // do, not for the 1/0 they hand back.
                out << indent << "(void)(" << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::TcpCall || child.type == AstNode::Type::UdpCall ||
                       child.type == AstNode::Type::UpnpCall || child.type == AstNode::Type::OsLocalIp) {
                // Same as http: tcp.send(...) and udp.close(...) are written for
                // what they do, not for the count or the 1/0 they hand back.
                out << indent << "(void)(" << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::RandomSeed) {
                std::string seedExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_random_seed(" << seedExpr << ");\n";
            } else if (child.type == AstNode::Type::RandomCall) {
                // Only random.shuffle is a statement; the rest are values.
                out << indent << "__nexa_random_shuffle("
                    << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::RandomInt) {
                std::string minExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string maxExpr = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_random_int(" << minExpr << ", " << maxExpr << ");\n";
            } else if (child.type == AstNode::Type::TimeSleep) {
                const AstNode& dur = child.children[0];
                if (dur.type == AstNode::Type::TimeSeconds && !dur.children.empty()) {
                    out << indent << "__nexa_time_sleep_ms(("
                        << emitExpr(dur.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ") * 1000);\n";
                } else if (dur.type == AstNode::Type::TimeMilliseconds && !dur.children.empty()) {
                    out << indent << "__nexa_time_sleep_ms("
                        << emitExpr(dur.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
                } else {
                    out << indent << "__nexa_time_sleep_ms("
                        << emitExpr(dur, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
                }
            } else if (child.type == AstNode::Type::ThreadLock) {
                const std::string ht = inferExprNexaType(child.children[0]);
                if (!ht.empty() && !nexaIsNumericIntType(ht)) {
                    throw std::runtime_error("thread." + child.value + "(m) takes the mutex thread.mutex() gave, not a " + ht +
                                             (child.line ? " at line " + std::to_string(child.line) : std::string()));
                }
                out << indent << "__nexa_thread_" << child.value << "("
                    << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ");\n";
            } else if (child.type == AstNode::Type::ThreadJoin) {
                std::string idxExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_thread_join(" << idxExpr << ");\n";
            } else if (child.type == AstNode::Type::ThreadRun) {
                std::string idxExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string job = emitThreadJobFn(child.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_thread_worker_run(" << idxExpr << ", " << job << ");\n";
            } else if (child.type == AstNode::Type::ThreadWorkerJoin) {
                std::string idxExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_thread_worker_join(" << idxExpr << ");\n";
            } else if (child.type == AstNode::Type::DllCall) {
                std::string h = cppVarName(varMap, child.children[0].value);
                std::string paramTypes;
                std::string fnArgs;
                for (size_t ai = 1; ai < child.children.size(); ai++) {
                    if (ai > 1) {
                        paramTypes += ", ";
                        fnArgs += ", ";
                    }
                    const AstNode& arg = child.children[ai];
                    std::string nexaT = inferExprNexaType(arg);
                    if (nexaT.empty()) nexaT = exprIsString(arg, varIsString) ? "string" : "int";
                    std::string expr = emitExpr(arg, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    if (nexaT == "string") {
                        // exe is statically linked; DLL is not — std::string cannot cross that boundary.
                        paramTypes += "const char*";
                        if (arg.type == AstNode::Type::ExprStringLiteral) fnArgs += expr;
                        else fnArgs += "(" + expr + ").c_str()";
                    } else {
                        paramTypes += nexaTypeToCpp(nexaT);
                        fnArgs += expr;
                    }
                }
                out << indent << "{\n";
                out << indent << "#ifdef _WIN32\n";
                out << indent << "    void (*fn)(" << paramTypes << ") = (void(*)(" << paramTypes << "))GetProcAddress((HMODULE)__nexa_dll_handles[" << h << "], \"" << escapeString(child.value) << "\");\n";
                out << indent << "#elif defined(NEXA_WASM) && !defined(__EMSCRIPTEN__)\n";
                out << indent << "    void (*fn)(" << paramTypes << ") = nullptr;\n";
                out << indent << "#else\n";
                out << indent << "    void (*fn)(" << paramTypes << ") = (void(*)(" << paramTypes << "))dlsym(__nexa_dll_handles[" << h << "], \"" << escapeString(child.value) << "\");\n";
                out << indent << "#endif\n";
                out << indent << "    if (fn) fn(" << fnArgs << ");\n";
                out << indent << "}\n";
            } else if (child.type == AstNode::Type::OsSystem) {
                out << indent << "fflush(stdout);\n";
                if (cppUsage_.osGrepKeys || cppUsage_.osKeyPressed) {
                    // The child gets the terminal as it was, not os.grepkeys' key mode.
                    out << "#if !defined(_WIN32) && !defined(NEXA_WASM)\n"
                        << indent << "__nexa_os_keys_off();\n#endif\n";
                }
                if (!child.children.empty()) {
                    const AstNode& arg = child.children[0];
                    bool exprIsStr = exprIsString(arg, varIsString);
                    std::string expr = emitExpr(arg, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    if (!exprIsStr) {
                        out << indent << "std::system(" << expr << ");\n";
                    } else if (arg.type == AstNode::Type::ExprStringLiteral) {
                        out << indent << "std::system(" << expr << ");\n";
                    } else if (auto folded = tryFoldStringLiteralChain(arg, varIsString)) {
                        out << indent << "std::system(\"" << escapeString(*folded) << "\");\n";
                    } else {
                        out << indent << "std::system((" << expr << ").c_str());\n";
                    }
                } else if (child.isVarRef) {
                    std::string v = cppVarName(varMap, child.value);
                    out << indent << "std::system(" << v << ".c_str());\n";
                } else {
                    out << indent << "std::system(\"" << escapeString(child.value) << "\");\n";
                }
            } else if (child.type == AstNode::Type::OsHideConsoleWindow) {
                out << indent << "__nexa_os_hide_console_window();\n";
            } else if (child.type == AstNode::Type::OsShowConsoleWindow) {
                out << indent << "__nexa_os_show_console_window();\n";
            } else if (child.type == AstNode::Type::OsMinimizeConsoleWindow) {
                out << indent << "__nexa_os_minimize_console_window();\n";
            } else if (child.type == AstNode::Type::OsMaximizeConsoleWindow) {
                out << indent << "__nexa_os_maximize_console_window();\n";
            } else if (child.type == AstNode::Type::OsLock) {
                out << indent << "__nexa_os_lock();\n";
            } else if (child.type == AstNode::Type::OsShutdown) {
                out << indent << "__nexa_os_shutdown();\n";
            } else if (child.type == AstNode::Type::OsReboot) {
                out << indent << "__nexa_os_reboot();\n";
            } else if (child.type == AstNode::Type::OsSuspend) {
                out << indent << "__nexa_os_suspend();\n";
            } else if (child.type == AstNode::Type::OsLogout) {
                out << indent << "__nexa_os_logout();\n";
            } else if (child.type == AstNode::Type::OsSetVolume) {
                std::string p = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_os_set_volume(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsGetVolume) {
                out << indent << "(void)__nexa_os_get_volume();\n";
            } else if (child.type == AstNode::Type::OsMute) {
                out << indent << "__nexa_os_set_mute(1);\n";
            } else if (child.type == AstNode::Type::OsUnmute) {
                out << indent << "__nexa_os_set_mute(0);\n";
            } else if (child.type == AstNode::Type::OsToggleMute) {
                out << indent << "__nexa_os_toggle_mute();\n";
            } else if (child.type == AstNode::Type::OsSetBrightness) {
                std::string p = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_os_set_brightness(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsGetBrightness) {
                out << indent << "(void)__nexa_os_get_brightness();\n";
            } else if (child.type == AstNode::Type::OsClipSet) {
                std::string e = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                bool isStr = exprIsString(child.children[0], varIsString);
                std::string arg = isStr ? ("std::string(" + e + ")") : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_clip_set(" << arg << ");\n";
            } else if (child.type == AstNode::Type::OsType) {
                std::string e = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                bool isStr = exprIsString(child.children[0], varIsString);
                std::string arg = isStr ? ("std::string(" + e + ")") : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_type(" << arg << ");\n";
            } else if (child.type == AstNode::Type::OsClipGet) {
                out << indent << "(void)__nexa_os_clip_get();\n";
            } else if (child.type == AstNode::Type::OsNotify) {
                std::string te = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string me = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string ta = exprIsString(child.children[0], varIsString) ? ("std::string(" + te + ")") : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string ma = exprIsString(child.children[1], varIsString) ? ("std::string(" + me + ")") : emitConcatOperand(child.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_notify(" << ta << ", " << ma << ");\n";
            } else if (child.type == AstNode::Type::OsOpen) {
                std::string e = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string arg = exprIsString(child.children[0], varIsString) ? ("std::string(" + e + ")") : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_open(" << arg << ");\n";
            } else if (child.type == AstNode::Type::OsLoad) {
                std::string p = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_load(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsSave) {
                std::string p = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string d = emitOsStringArg(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_save(" << p << ", " << d << ");\n";
            } else if (child.type == AstNode::Type::OsPlay) {
                std::string p = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_play(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsSpawn) {
                out << indent << "(void)" << emitOsSpawnCall(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::OsWait) {
                std::string p = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_wait(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsKill) {
                std::string p = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_kill(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsInjectDll) {
                std::string pid = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string path = emitOsStringArg(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_inject_dll(" << pid << ", " << path << ");\n";
            } else if (child.type == AstNode::Type::OsInject) {
                std::string proc = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string dll = emitOsStringArg(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_inject(" << proc << ", " << dll << ");\n";
            } else if (child.type == AstNode::Type::OsAllocConsole) {
                out << indent << "(void)__nexa_os_alloc_console();\n";
            } else if (child.type == AstNode::Type::OsUnsetenv) {
                std::string n = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_os_unsetenv(" << n << ");\n";
            } else if (child.type == AstNode::Type::OsChdir) {
                std::string p = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_chdir(" << p << ");\n";
            } else if (child.type == AstNode::Type::OsTempDir) {
                out << indent << "(void)__nexa_os_tempdir();\n";
            } else if (child.type == AstNode::Type::OsArch) {
                out << indent << "(void)__nexa_os_arch();\n";
            } else if (child.type == AstNode::Type::OsCpuCount) {
                out << indent << "(void)__nexa_os_cpu_count();\n";
            } else if (child.type == AstNode::Type::OsWhich) {
                std::string n = emitOsStringArg(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "(void)__nexa_os_which(" << n << ");\n";
            } else if (child.type == AstNode::Type::OsExecutable) {
                out << indent << "(void)__nexa_os_executable();\n";
            } else if (child.type == AstNode::Type::OsCwd) {
                out << indent << "(void)__nexa_os_cwd();\n";
            } else if (child.type == AstNode::Type::OsInfo) {
                out << indent << "(void)__nexa_os_" << child.value << "();\n";
            } else if (child.type == AstNode::Type::OsExit) {
                std::string code = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "__nexa_os_exit(" << code << ");\n";
            } else if (child.type == AstNode::Type::OsSetenv) {
                std::string ne = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string ve = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string na = exprIsString(child.children[0], varIsString) ? ("std::string(" + ne + ")") : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string va = exprIsString(child.children[1], varIsString) ? ("std::string(" + ve + ")") : emitConcatOperand(child.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_setenv(" << na << ", " << va << ");\n";
            } else if (child.type == AstNode::Type::OsHostname) {
                out << indent << "(void)__nexa_os_hostname();\n";
            } else if (child.type == AstNode::Type::OsUsername) {
                out << indent << "(void)__nexa_os_username();\n";
            } else if (child.type == AstNode::Type::OsHome) {
                out << indent << "(void)__nexa_os_home();\n";
            } else if (child.type == AstNode::Type::OsMessageBox) {
                std::string textExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string titleExpr = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                bool textIsStr = exprIsString(child.children[0], varIsString);
                bool titleIsStr = exprIsString(child.children[1], varIsString);
                std::string textArg = textIsStr ? textExpr : emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string titleArg = titleIsStr ? titleExpr : emitConcatOperand(child.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                out << indent << "__nexa_os_messagebox(" << textArg << ", " << titleArg << ");\n";
            } else if (child.type == AstNode::Type::OsGetProcessId) {
                if (!child.children.empty()) {
                    std::string nameExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                    out << indent << "(void)__nexa_os_getprocessid_by_name(" << nameExpr << ");\n";
                } else {
                    out << indent << "(void)__nexa_os_getprocessid();\n";
                }
            } else if (child.type == AstNode::Type::FnCall) {
                out << indent << emitFnCallCpp(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool)
                    << ";\n";
            } else if (child.type == AstNode::Type::ExprCall || child.type == AstNode::Type::ExprLambda ||
                       child.type == AstNode::Type::ExprStructLit || child.type == AstNode::Type::ExprTry) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::StrMethod) {
                out << indent << emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnMember) {
                std::string lhs = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string rhs = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                const std::string& op = child.value;
                if (op == "=") out << indent << lhs << " = " << rhs << ";\n";
                else if (op == "+=") {
                    if (child.children[0].type == AstNode::Type::ExprMember && !child.children[0].children.empty() &&
                        fieldTypeOfMemberExpr(child.children[0]) == "string") {
                        out << indent << lhs << " += " << emitConcatOperand(child.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) << ";\n";
                    } else {
                        out << indent << lhs << " += " << rhs << ";\n";
                    }
                }
                else if (op == "-=") out << indent << lhs << " -= " << rhs << ";\n";
                else if (op == "*=") out << indent << lhs << " *= " << rhs << ";\n";
                else if (op == "/=") out << indent << lhs << " /= " << rhs << ";\n";
                else if (op == "%=") {
                    if (nexaIsFloatType(inferExprNexaType(child.children[0]))) {
                        out << indent << lhs << " = __builtin_fmod(static_cast<double>(" << lhs << "), static_cast<double>(" << rhs << "));\n";
                    } else {
                        out << indent << lhs << " %= " << rhs << ";\n";
                    }
                }
                else if (op == "&=") out << indent << lhs << " &= " << rhs << ";\n";
                else if (op == "|=") out << indent << lhs << " |= " << rhs << ";\n";
                else if (op == "^=") out << indent << lhs << " ^= " << rhs << ";\n";
                else if (op == "<<=") out << indent << lhs << " <<= " << rhs << ";\n";
                else if (op == ">>=") out << indent << lhs << " >>= " << rhs << ";\n";
                else out << indent << lhs << " = " << rhs << ";\n";
            } else if (child.type == AstNode::Type::AssnDeref) {
                std::string ptr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string rhs = emitExpr(child.children[1], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                const std::string& op = child.value;
                out << indent << "(*" << ptr << ") " << op << " " << rhs << ";\n";
            } else if (child.type == AstNode::Type::StmtDelete) {
                if (child.children.empty()) {
                    throw std::runtime_error("delete requires a pointer expression");
                }
                std::string p = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                if (child.value == "[]") {
                    out << indent << "delete[] " << p << ";\n";
                } else {
                    out << indent << "delete " << p << ";\n";
                }
            } else if (child.type == AstNode::Type::Assignment) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string lhsT = lookupNexaDecl(child.value);
                if (lhsT.empty()) {
                    if (varIsBool.count(child.value) && varIsBool[child.value]) lhsT = "bool";
                    else if (varIsString.count(child.value) && varIsString[child.value]) lhsT = "string";
                }
                std::string rhsT = inferExprNexaType(child.children[0]);
                if (lhsT == "bool" && rhsT == "string") {
                    throw std::runtime_error("Cannot assign string to bool '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnIndex) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                if (child.children.size() < 2) {
                    throw std::runtime_error("Internal: index assignment missing value");
                }
                std::string v = cppVarName(varMap, child.value);
                std::string lhs = v;
                for (size_t i = 0; i + 1 < child.children.size(); i++) {
                    lhs = indexCpp(lhs, emitExpr(child.children[i], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool));
                }
                const AstNode& rhs = child.children.back();
                std::string val = emitExpr(rhs, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string baseT = lookupNexaDecl(child.value);
                const bool single = child.children.size() == 2;
                const std::string idxOp = child.initValue.empty() ? "=" : child.initValue;
                if (idxOp == "%=" && nexaIsFloatType(baseT.substr(baseT.rfind(']') == std::string::npos ? 0 : baseT.rfind(']') + 1))) {
                    // xs[i] %= 2.0 on floats: C++ has no %= on doubles.
                    out << indent << lhs << " = __builtin_fmod(static_cast<double>(" << lhs << "), static_cast<double>(" << val << "));\n";
                } else if (idxOp != "=") {
                    out << indent << lhs << " " << idxOp << " " << val << ";\n";
                } else if (baseT == "json") {
                    std::string rhsT = inferExprNexaType(rhs);
                    if (rhsT != "json") val = "__nexa_json_from(" + val + ")";
                    out << indent << lhs << " = " << val << ";\n";
                } else if (single && baseT == "string") {
                    if (exprIsString(rhs, varIsString)) {
                        out << indent << lhs << " = (" << val << ").empty() ? '\\0' : (" << val << ")[0];\n";
                    } else {
                        out << indent << lhs << " = static_cast<char>(" << val << ");\n";
                    }
                } else {
                    out << indent << lhs << " = " << val << ";\n";
                }
            } else if (child.type == AstNode::Type::AssnAdd) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                if (varIsString.count(child.value) && varIsString.at(child.value)) {
                    // `s += x` appends in place. Emitting `s = s + x` instead built a whole
                    // new string every time, which turns the ordinary "build a string in a
                    // loop" into quadratic work. A struct field (`p.label += x`) has always
                    // emitted `+=`; a plain variable now does too. emitConcatOperand always
                    // yields a string-typed expression, so the two forms are equivalent.
                    out << indent << v << " += " << emitConcatOperand(child.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) << ";\n";
                } else {
                    out << indent << v << " = " << v << " + " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                }
            } else if (child.type == AstNode::Type::AssnSub) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " - " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnMul) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " * " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnDiv) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " / " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnMod) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                std::string r = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                if (varIsFloat.count(child.value) && varIsFloat[child.value]) {
                    // x %= 2.0 on a float is fmod, as x % 2.0 is.
                    out << indent << v << " = __builtin_fmod(static_cast<double>(" << v << "), static_cast<double>(" << r << "));\n";
                } else {
                    out << indent << v << " = " << v << " % " << r << ";\n";
                }
            } else if (child.type == AstNode::Type::AssnBitAnd) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " & " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnBitOr) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " | " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnBitXor) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                std::string rhs = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                if (varIsString.count(child.value) && varIsString.at(child.value)) {
                    out << indent << "{ int __nexa_k = " << rhs << "; for (size_t __nexa_i = 0; __nexa_i < " << v << ".size(); __nexa_i++) "
                        << v << "[__nexa_i] = (char)((unsigned char)" << v << "[__nexa_i] ^ (__nexa_k & 0xFF)); }\n";
                } else {
                    out << indent << v << " = " << v << " ^ " << rhs << ";\n";
                }
            } else if (child.type == AstNode::Type::AssnShl) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " << " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::AssnShr) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " >> " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
            } else if (child.type == AstNode::Type::InlineCpp) {
                emitInlineCppRaw(out, stripInlineCppIncludeLines(child.value), indent);
            } else if (child.type == AstNode::Type::InlineAsm) {
                for (size_t i = 0; i < child.paramNames.size(); ++i) {
                    const std::string& nm = child.paramNames[i];
                    if (child.paramTypes[i].rfind("in:", 0) != 0 && child.paramTypes[i] != "in" &&
                        varIsConst.count(nm) && varIsConst[nm]) {
                        throw std::runtime_error("inline_asm! writes const variable '" + nm + "' (it is " +
                                                 child.paramTypes[i].substr(0, child.paramTypes[i].find(':')) +
                                                 ") at line " + std::to_string(child.line));
                    }
                }
                emitInlineAsm(out, child, varMap, indent);
            } else if (child.type == AstNode::Type::IfElse) {
                emitIfElse(out, child, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent, inStringSwitchCase);
            } else if (child.type == AstNode::Type::Switch) {
                emitSwitch(out, child, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent, inStringSwitchCase);
            } else if (child.type == AstNode::Type::MatchExpr) {
                emitMatch(out, child, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent);
            } else if (child.type == AstNode::Type::While) {
                std::string cond = emitCond(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "while (" << cond << ") {\n";
                emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                out << indent << "}\n";
            } else if (forIsRange(child)) {
                // for (T i = a, end = b; i <= end; i++): the ends read once, before i is named.
                const std::string lo = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                const std::string hi = emitExpr(child.children[2], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                const std::string stepE = forRangeStep(child)
                    ? emitExpr(*forRangeStep(child), varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool)
                    : std::string();
                std::string loopT = forRangeType(child);
                if (loopT.empty()) loopT = "int";
                const std::string loopVar = preserveNames_ ? preservedVarName(child.value, varMap) : ("__nexa_for_" + std::to_string(varIdx++));
                const std::string endVar = "__nexa_end_" + std::to_string(varIdx++);
                const std::string& name = child.value;
                struct Saved { bool had; std::string v; bool s, c, f, ch, b, e; };
                auto it = varMap.find(name);
                const Saved sv{it != varMap.end(), it != varMap.end() ? it->second : std::string(), varIsString[name],
                               varIsConst[name], varIsFloat[name], varIsChar[name], varIsBool[name], varIsEnum[name]};
                bool hadDecl = false;
                std::string prevDecl;
                if (!nexaDeclStack_.empty()) {
                    auto dit = nexaDeclStack_.back().find(name);
                    if (dit != nexaDeclStack_.back().end()) { hadDecl = true; prevDecl = dit->second; }
                    nexaDeclStack_.back()[name] = loopT;
                }
                varMap[name] = loopVar;
                varIsString[name] = false;
                varIsConst[name] = false;
                varIsFloat[name] = false;
                varIsChar[name] = loopT == "char" || loopT == "unsigned char";
                varIsBool[name] = false;
                varIsEnum[name] = false;
                if (const AstNode* stepNode = forRangeStep(child)) {
                    // for (i in a..b step s): the ends and the step read once, before i is named.
                    // A turn moves on only when the end is at least s away, worked out on the
                    // distance in unsigned, so i never steps past the end: 10..0 step -1 on a
                    // size_t stops at 0, and 0..2147483647 step 2 on an int never overflows.
                    // A step only known when the loop runs takes its direction from its sign,
                    // and a step of 0 runs nothing.
                    const std::string cppT = nexaTypeToCpp(loopT);
                    const std::string stepVar = "__nexa_step_" + std::to_string(varIdx++);
                    const std::string moreVar = "__nexa_more_" + std::to_string(varIdx++);
                    const bool open = child.initValue == "..<";
                    const std::string U = "(unsigned long long)(long long)";
                    long long sv = 0;
                    const bool lit = forStepLiteral(*stepNode, sv);
                    auto upStart = loopVar + (open ? " < " : " <= ") + endVar;
                    auto downStart = loopVar + (open ? " > " : " >= ") + endVar;
                    auto upNext = U + endVar + " - " + U + loopVar + (open ? " > " : " >= ") + "(unsigned long long)" + stepVar;
                    auto downNext = U + loopVar + " - " + U + endVar + (open ? " > " : " >= ") + "0ull - (unsigned long long)" + stepVar;
                    std::string start, next;
                    if (lit) {
                        start = sv > 0 ? upStart : downStart;
                        next = sv > 0 ? upNext : downNext;
                    } else {
                        start = "(" + stepVar + " > 0 ? " + upStart + " : " + stepVar + " < 0 && " + downStart + ")";
                        next = "(" + stepVar + " > 0 ? " + upNext + " : " + downNext + ")";
                    }
                    out << indent << "{\n";
                    out << indent << "    " << cppT << " " << loopVar << " = " << lo << ", " << endVar << " = " << hi << ";\n";
                    out << indent << "    const long long " << stepVar << " = " << stepE << ";\n";
                    out << indent << "    for (bool " << moreVar << " = " << start << "; " << moreVar << "; " << moreVar << " = "
                        << next << " && ((" << loopVar << " = (" << cppT << ")(" << loopVar << " + " << stepVar << ")), true)) {\n";
                    emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "        ", inStringSwitchCase);
                    out << indent << "    }\n";
                    out << indent << "}\n";
                } else {
                out << indent << "for (" << nexaTypeToCpp(loopT) << " " << loopVar << " = " << lo << ", " << endVar << " = " << hi
                    << "; " << loopVar << (child.initValue == "..<" ? " < " : " <= ") << endVar << "; " << loopVar << "++) {\n";
                emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                out << indent << "}\n";
                }
                if (sv.had) {
                    varMap[name] = sv.v; varIsString[name] = sv.s; varIsConst[name] = sv.c; varIsFloat[name] = sv.f;
                    varIsChar[name] = sv.ch; varIsBool[name] = sv.b; varIsEnum[name] = sv.e;
                } else {
                    varMap.erase(name); varIsString.erase(name); varIsConst.erase(name); varIsFloat.erase(name);
                    varIsChar.erase(name); varIsBool.erase(name); varIsEnum.erase(name);
                }
                if (!nexaDeclStack_.empty()) {
                    if (hadDecl) nexaDeclStack_.back()[name] = prevDecl;
                    else nexaDeclStack_.back().erase(name);
                }
            } else if (child.type == AstNode::Type::For) {
                std::string loopVar = preserveNames_ ? preservedVarName(child.value, varMap) : ("__nexa_for_" + std::to_string(varIdx++));
                auto it = varMap.find(child.value);
                std::string prevVal = (it != varMap.end()) ? it->second : "";
                bool prevStr = varIsString.count(child.value) ? varIsString[child.value] : false;
                bool prevConst = varIsConst.count(child.value) ? varIsConst[child.value] : false;
                bool prevFloat = varIsFloat.count(child.value) ? varIsFloat[child.value] : false;
                bool prevChar = varIsChar.count(child.value) ? varIsChar[child.value] : false;
                bool prevBool = varIsBool.count(child.value) ? varIsBool[child.value] : false;
                bool prevEnum = varIsEnum.count(child.value) ? varIsEnum[child.value] : false;
                varMap[child.value] = loopVar;
                varIsString[child.value] = false;
                varIsConst[child.value] = false;
                varIsFloat[child.value] = false;
                varIsChar[child.value] = false;
                varIsBool[child.value] = false;
                varIsEnum[child.value] = false;
                std::string countExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "for (int " << loopVar << " = 0; " << loopVar << " < " << countExpr << "; " << loopVar << "++) {\n";
                emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                out << indent << "}\n";
                if (!prevVal.empty()) { varMap[child.value] = prevVal; varIsString[child.value] = prevStr; varIsConst[child.value] = prevConst; varIsFloat[child.value] = prevFloat; varIsChar[child.value] = prevChar; varIsBool[child.value] = prevBool; varIsEnum[child.value] = prevEnum; }
                else { varMap.erase(child.value); varIsString.erase(child.value); varIsConst.erase(child.value); varIsFloat.erase(child.value); varIsChar.erase(child.value); varIsBool.erase(child.value); varIsEnum.erase(child.value); }
            } else if (child.type == AstNode::Type::ForIn) {
                std::string loopVar = preserveNames_ ? preservedVarName(child.value, varMap) : ("__nexa_for_" + std::to_string(varIdx++));
                auto it = varMap.find(child.value);
                std::string prevVal = (it != varMap.end()) ? it->second : "";
                bool prevStr = varIsString.count(child.value) ? varIsString[child.value] : false;
                bool prevConst = varIsConst.count(child.value) ? varIsConst[child.value] : false;
                bool prevFloat = varIsFloat.count(child.value) ? varIsFloat[child.value] : false;
                bool prevChar = varIsChar.count(child.value) ? varIsChar[child.value] : false;
                bool prevBool = varIsBool.count(child.value) ? varIsBool[child.value] : false;
                bool prevEnum = varIsEnum.count(child.value) ? varIsEnum[child.value] : false;
                std::string prevDecl;
                bool hadDecl = false;
                if (!nexaDeclStack_.empty()) {
                    auto dit = nexaDeclStack_.back().find(child.value);
                    if (dit != nexaDeclStack_.back().end()) {
                        prevDecl = dit->second;
                        hadDecl = true;
                    }
                }
                std::string collT = inferExprNexaType(child.children[0]);
                if (child.children[0].type == AstNode::Type::ExprVarRef) {
                    std::string d = lookupNexaDecl(child.children[0].value);
                    if (!d.empty()) collT = d;
                }
                std::string elemT = "int";
                bool mapKeys = false;
                std::string mapKeyT;
                std::string mapValT;
                const std::string& valueName = child.initValue;
                bool kv = !valueName.empty();
                if (nexaIsSliceType(collT)) {
                    elemT = nexaSliceElem(collT);
                } else if (nexaIsMapType(collT)) {
                    mapKeys = true;
                    std::string mk, mv;
                    nexaSplitMapType(collT, mk, mv);
                    mapKeyT = mk;
                    mapValT = mv;
                    elemT = mk;
                } else if (collT == "string") {
                    elemT = "char";  // for (c in s): each character of a string
                } else if (forInElementIsString(child.children[0])) {
                    elemT = "string";
                }
                if (kv && !mapKeys) {
                    throw std::runtime_error("for (k, v in ...) requires a map");
                }
                // Evaluate collection before binding the loop variable (avoids shadowing).
                std::string collExpr = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                varMap[child.value] = loopVar;
                varIsString[child.value] = (elemT == "string");
                varIsConst[child.value] = false;
                varIsFloat[child.value] = nexaIsFloatType(elemT);
                varIsChar[child.value] = (elemT == "char");
                varIsBool[child.value] = (elemT == "bool");
                varIsEnum[child.value] = isEnumDeclType(elemT);
                if (!nexaDeclStack_.empty()) {
                    nexaDeclStack_.back()[child.value] = elemT;
                }
                std::string loopVal;
                std::string prevVal2;
                bool prevStr2 = false, prevConst2 = false, prevFloat2 = false, prevChar2 = false, prevBool2 = false, prevEnum2 = false;
                std::string prevDecl2;
                bool hadDecl2 = false;
                if (kv) {
                    loopVal = preserveNames_ ? preservedVarName(valueName, varMap) : ("__nexa_forv_" + std::to_string(varIdx++));
                    auto vit = varMap.find(valueName);
                    prevVal2 = (vit != varMap.end()) ? vit->second : "";
                    prevStr2 = varIsString.count(valueName) ? varIsString[valueName] : false;
                    prevConst2 = varIsConst.count(valueName) ? varIsConst[valueName] : false;
                    prevFloat2 = varIsFloat.count(valueName) ? varIsFloat[valueName] : false;
                    prevChar2 = varIsChar.count(valueName) ? varIsChar[valueName] : false;
                    prevBool2 = varIsBool.count(valueName) ? varIsBool[valueName] : false;
                    prevEnum2 = varIsEnum.count(valueName) ? varIsEnum[valueName] : false;
                    if (!nexaDeclStack_.empty()) {
                        auto dit = nexaDeclStack_.back().find(valueName);
                        if (dit != nexaDeclStack_.back().end()) {
                            prevDecl2 = dit->second;
                            hadDecl2 = true;
                        }
                    }
                    varMap[valueName] = loopVal;
                    varIsString[valueName] = (mapValT == "string");
                    varIsConst[valueName] = false;
                    varIsFloat[valueName] = nexaIsFloatType(mapValT);
                    varIsChar[valueName] = (mapValT == "char");
                    varIsBool[valueName] = (mapValT == "bool");
                    varIsEnum[valueName] = isEnumDeclType(mapValT);
                    if (!nexaDeclStack_.empty()) nexaDeclStack_.back()[valueName] = mapValT;
                }
                std::string collTmp = "__nexa_forin_" + std::to_string(varIdx++);
                // The loop variable is each element; a body that calls a method on it,
                // changes it or indexes a map in it gets its own copy, as a const
                // reference allows none of those.
                auto ownCopy = [&](const std::string& name, const std::string& t) {
                    std::set<std::string> seen;
                    return bodyMutatesName(child.children[1].children, name, t, !typeMentionsMap(t, seen));
                };
                const bool snapshot = !child.children.empty() &&
                    !exprRootVarName(child.children[0]).empty() &&
                    bodyReshapes(child.children[1].children, exprRootVarName(child.children[0]));
                const std::string holdAs = snapshot ? " " : "& ";
                out << indent << "{\n";
                if (mapKeys) {
                    out << indent << "    const " << nexaTypeToCpp(collT) << holdAs << collTmp << " = " << collExpr << ";\n";
                    out << indent << "    for (const auto& __nexa_kv : " << collTmp << ") {\n";
                    out << indent << "        const " << nexaTypeToCpp(mapKeyT) << "& " << loopVar << " = __nexa_kv.first;\n";
                    if (kv) {
                        const bool copy = ownCopy(valueName, mapValT);
                        out << indent << "        " << (copy ? "" : "const ") << nexaTypeToCpp(mapValT)
                            << (copy ? " " : "& ") << loopVal << " = __nexa_kv.second;\n";
                    }
                } else {
                    const std::string heldT = nexaIsSliceType(collT) || collT == "string" ? collT : ("[]" + elemT);
                    const bool copy = ownCopy(child.value, elemT);
                    out << indent << "    const " << nexaTypeToCpp(heldT)
                        << holdAs << collTmp << " = " << collExpr << ";\n";
                    out << indent << "    for (" << (copy ? "" : "const ") << nexaTypeToCpp(elemT)
                        << (copy ? " " : "& ") << loopVar << " : " << collTmp << ") {\n";
                }
                emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "        ", inStringSwitchCase);
                out << indent << "    }\n";
                out << indent << "}\n";
                if (!prevVal.empty()) {
                    varMap[child.value] = prevVal;
                    varIsString[child.value] = prevStr;
                    varIsConst[child.value] = prevConst;
                    varIsFloat[child.value] = prevFloat;
                    varIsChar[child.value] = prevChar;
                    varIsBool[child.value] = prevBool;
                    varIsEnum[child.value] = prevEnum;
                } else {
                    varMap.erase(child.value);
                    varIsString.erase(child.value);
                    varIsConst.erase(child.value);
                    varIsFloat.erase(child.value);
                    varIsChar.erase(child.value);
                    varIsBool.erase(child.value);
                    varIsEnum.erase(child.value);
                }
                if (!nexaDeclStack_.empty()) {
                    if (hadDecl) nexaDeclStack_.back()[child.value] = prevDecl;
                    else nexaDeclStack_.back().erase(child.value);
                }
                if (kv) {
                    if (!prevVal2.empty()) {
                        varMap[valueName] = prevVal2;
                        varIsString[valueName] = prevStr2;
                        varIsConst[valueName] = prevConst2;
                        varIsFloat[valueName] = prevFloat2;
                        varIsChar[valueName] = prevChar2;
                        varIsBool[valueName] = prevBool2;
                        varIsEnum[valueName] = prevEnum2;
                    } else {
                        varMap.erase(valueName);
                        varIsString.erase(valueName);
                        varIsConst.erase(valueName);
                        varIsFloat.erase(valueName);
                        varIsChar.erase(valueName);
                        varIsBool.erase(valueName);
                        varIsEnum.erase(valueName);
                    }
                    if (!nexaDeclStack_.empty()) {
                        if (hadDecl2) nexaDeclStack_.back()[valueName] = prevDecl2;
                        else nexaDeclStack_.back().erase(valueName);
                    }
                }
            } else if (child.type == AstNode::Type::TryCatch && ownErrors_) {
                if (child.children.size() < 2) {
                    throw std::runtime_error("internal: try/catch missing try or catch block");
                }
                // The try block runs as a plain block; an error in it (a throw, or a call
                // that set the flag) goes to the label, which only that goto reaches.
                const std::string label = "__nexa_catch" + std::to_string(errCounter_++);
                out << indent << "{\n";
                errCatchLabels_.push_back(label);
                emitBlock(out, child.children[0].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                errCatchLabels_.pop_back();
                out << indent << "}\n";
                out << indent << "if (false) {\n";
                out << indent << label << ":;\n";
                const std::string indIn = indent + "    ";
                const std::string& catchNexa = child.value;
                if (catchNexa.empty()) {
                    out << indIn << "__nexa_err = false;\n";
                    out << indIn << "__nexa_err_msg.clear();\n";
                    emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indIn, inStringSwitchCase);
                } else {
                    auto it = varMap.find(catchNexa);
                    const bool hadMap = it != varMap.end();
                    const std::string prevMapped = hadMap ? it->second : "";
                    const bool hadStr = varIsString.count(catchNexa) > 0, prevStr = hadStr && varIsString[catchNexa];
                    const bool hadConst = varIsConst.count(catchNexa) > 0, prevConst = hadConst && varIsConst[catchNexa];
                    const bool hadFloat = varIsFloat.count(catchNexa) > 0, prevFloat = hadFloat && varIsFloat[catchNexa];
                    const bool hadChar = varIsChar.count(catchNexa) > 0, prevChar = hadChar && varIsChar[catchNexa];
                    const bool hadBool = varIsBool.count(catchNexa) > 0, prevBool = hadBool && varIsBool[catchNexa];
                    const bool hadEnum = varIsEnum.count(catchNexa) > 0, prevEnum = hadEnum && varIsEnum[catchNexa];
                    const std::string cppCatch = preserveNames_ ? preservedVarName(catchNexa, varMap) : ("__nexa_var_" + std::to_string(varIdx++));
                    varMap[catchNexa] = cppCatch;
                    varIsString[catchNexa] = true;
                    varIsConst[catchNexa] = false;
                    varIsFloat.erase(catchNexa);
                    varIsChar.erase(catchNexa);
                    varIsBool.erase(catchNexa);
                    varIsEnum.erase(catchNexa);
                    out << indIn << "std::string " << cppCatch << " = std::move(__nexa_err_msg);\n";
                    out << indIn << "__nexa_err = false;\n";
                    out << indIn << "__nexa_err_msg.clear();\n";
                    std::map<std::string, std::string> inj{{catchNexa, "string"}};
                    emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indIn, inStringSwitchCase, &inj);
                    if (hadMap) varMap[catchNexa] = prevMapped; else varMap.erase(catchNexa);
                    if (hadStr) varIsString[catchNexa] = prevStr; else varIsString.erase(catchNexa);
                    if (hadConst) varIsConst[catchNexa] = prevConst; else varIsConst.erase(catchNexa);
                    if (hadFloat) varIsFloat[catchNexa] = prevFloat; else varIsFloat.erase(catchNexa);
                    if (hadChar) varIsChar[catchNexa] = prevChar; else varIsChar.erase(catchNexa);
                    if (hadBool) varIsBool[catchNexa] = prevBool; else varIsBool.erase(catchNexa);
                    if (hadEnum) varIsEnum[catchNexa] = prevEnum; else varIsEnum.erase(catchNexa);
                }
                out << indent << "}\n";
            } else if (child.type == AstNode::Type::Throw && ownErrors_) {
                if (child.children.empty()) {
                    throw std::runtime_error("internal: throw without expression");
                }
                if (inferExprNexaType(child.children[0]) != "string") ownErrorsReject_ = true;
                const std::string thrown = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                out << indent << "{ __nexa_raise(" << thrown << "); /*__nexa_chk*/" << errPropagate() << " }\n";
            } else if (child.type == AstNode::Type::TryCatch) {
                if (child.children.size() < 2) {
                    throw std::runtime_error("internal: try/catch missing try or catch block");
                }
                out << indent << "try {\n";
                emitBlock(out, child.children[0].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                const std::string& catchNexa = child.value;
                if (catchNexa.empty()) {
                    out << indent << "} catch (...) {\n";
                    emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                    out << indent << "}\n";
                } else {
                    auto it = varMap.find(catchNexa);
                    std::string prevMapped = (it != varMap.end()) ? it->second : "";
                    bool hadMap = (it != varMap.end());
                    bool prevStr = varIsString.count(catchNexa) ? varIsString[catchNexa] : false;
                    bool hadStr = varIsString.count(catchNexa) > 0;
                    bool prevConst = varIsConst.count(catchNexa) ? varIsConst[catchNexa] : false;
                    bool hadConst = varIsConst.count(catchNexa) > 0;
                    bool prevFloat = varIsFloat.count(catchNexa) ? varIsFloat[catchNexa] : false;
                    bool hadFloat = varIsFloat.count(catchNexa) > 0;
                    bool prevChar = varIsChar.count(catchNexa) ? varIsChar[catchNexa] : false;
                    bool hadChar = varIsChar.count(catchNexa) > 0;
                    bool prevBool = varIsBool.count(catchNexa) ? varIsBool[catchNexa] : false;
                    bool hadBool = varIsBool.count(catchNexa) > 0;
                    bool prevEnum = varIsEnum.count(catchNexa) ? varIsEnum[catchNexa] : false;
                    bool hadEnum = varIsEnum.count(catchNexa) > 0;

                    std::string cppCatch = preserveNames_ ? preservedVarName(catchNexa, varMap) : ("__nexa_var_" + std::to_string(varIdx++));
                    varMap[catchNexa] = cppCatch;
                    varIsString[catchNexa] = true;
                    varIsConst[catchNexa] = false;

                    out << indent << "} catch (...) {\n";
                    std::string indIn = indent + "    ";
                    std::string indDeep = indent + "        ";
                    out << indIn << "std::string " << cppCatch << ";\n";
                    out << indIn << "try {\n";
                    out << indDeep << "throw;\n";
                    out << indIn << "} catch (const std::exception& __nexa_ex) {\n";
                    out << indDeep << cppCatch << " = std::string(__nexa_ex.what());\n";
                    // Text a C/C++ header function returned and the program threw.
                    out << indIn << "} catch (const std::string& __nexa_ex) {\n";
                    out << indDeep << cppCatch << " = __nexa_ex;\n";
                    out << indIn << "} catch (const char* __nexa_ex) {\n";
                    out << indDeep << cppCatch << " = std::string(__nexa_ex ? __nexa_ex : \"\");\n";
                    out << indIn << "} catch (...) {\n";
                    out << indDeep << cppCatch << " = std::string(\"\");\n";
                    out << indIn << "}\n";

                    std::map<std::string, std::string> inj{{catchNexa, "string"}};
                    emitBlock(out, child.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indIn, inStringSwitchCase, &inj);

                    if (hadMap) varMap[catchNexa] = prevMapped;
                    else varMap.erase(catchNexa);
                    if (hadStr) varIsString[catchNexa] = prevStr;
                    else varIsString.erase(catchNexa);
                    if (hadConst) varIsConst[catchNexa] = prevConst;
                    else varIsConst.erase(catchNexa);
                    if (hadFloat) varIsFloat[catchNexa] = prevFloat;
                    else varIsFloat.erase(catchNexa);
                    if (hadChar) varIsChar[catchNexa] = prevChar;
                    else varIsChar.erase(catchNexa);
                    if (hadBool) varIsBool[catchNexa] = prevBool;
                    else varIsBool.erase(catchNexa);
                    if (hadEnum) varIsEnum[catchNexa] = prevEnum;
                    else varIsEnum.erase(catchNexa);

                    out << indent << "}\n";
                }
            } else if (child.type == AstNode::Type::Throw) {
                if (child.children.empty()) {
                    throw std::runtime_error("internal: throw without expression");
                }
                std::string thrown = emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
                std::string ntype = inferExprNexaType(child.children[0]);
                if (ntype == "string") {
                    out << indent << "throw std::runtime_error(" << thrown << ");\n";
                } else {
                    out << indent << "throw (" << thrown << ");\n";
                }
            } else if (child.type == AstNode::Type::Return) {
                if (ownErrors_ && deferJumps_.count(&child) && deferJumpIds_.count(deferJumps_.at(&child))) {
                    if (!child.children.empty()) {
                        checkMainReturn(child);
                        const int id = deferJumpIds_.at(deferJumps_.at(&child));
                        out << indent << "__nexa_dr" << id << " = "
                            << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                    }
                    out << indent << deferJump(child, kDeferReturn, "");
                } else if (child.children.empty()) {
                    if (emitFnRet_ == EmitFnRet::Main) {
                        out << indent << "return 0;\n";
                    } else if (emitFnRet_ == EmitFnRet::VoidFn) {
                        out << indent << "return;\n";
                    } else {
                        throw std::runtime_error("return with no value in function that returns a value");
                    }
                } else {
                    if (emitFnRet_ == EmitFnRet::VoidFn) {
                        throw std::runtime_error("cannot return a value from void function");
                    }
                    checkInferredIntReturn(child);
                    checkMainReturn(child);
                    out << indent << "return " << emitExpr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ";\n";
                }
            } else if (child.type == AstNode::Type::Break) {
                if (!inStringSwitchCase) out << indent << deferJump(child, kDeferBreak, "break;");
            } else if (child.type == AstNode::Type::Continue) {
                if (!inStringSwitchCase) out << indent << deferJump(child, kDeferContinue, "continue;");
            } else if (child.type == AstNode::Type::Goto) {
                out << indent << "goto nxa_lbl_" << child.value << ";\n";
            } else if (child.type == AstNode::Type::Label) {
                out << "nxa_lbl_" << child.value << ":;\n";
            } else if (child.type == AstNode::Type::IncPost) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " + 1;\n";
            } else if (child.type == AstNode::Type::DecPost) {
                if (varIsConst.count(child.value) && varIsConst[child.value]) {
                    throw std::runtime_error("Cannot assign to const variable '" + child.value + "'");
                }
                std::string v = cppVarName(varMap, child.value);
                out << indent << v << " = " << v << " - 1;\n";
            }
        }
        // A defer that can throw has a scope of its own, to the end of this block: it
        // runs as the scope closes, and the test after it takes its error on from there.
        for (; !deferOpen.empty(); deferOpen.pop_back()) {
            const std::string chk = "/*__nexa_chk*/if (__builtin_expect(__nexa_err, 0)) " + errPropagate();
            out << indent << "}\n" << indent << chk << "\n";
            // The landings of the jumps out of the scope: the defer has run, its error is
            // taken on, and the jump goes on to where it was going.
            const auto used = deferJumpUsed_.find(deferOpen.back());
            if (used == deferJumpUsed_.end() || !used->second) continue;
            const std::string id = std::to_string(deferJumpIds_.at(deferOpen.back()));
            if (used->second & kDeferBreak) out << indent << "if (false) { __nexa_djb" << id << ":; " << chk << " break; }\n";
            if (used->second & kDeferContinue) out << indent << "if (false) { __nexa_djc" << id << ":; " << chk << " continue; }\n";
            if (used->second & kDeferReturn) out << indent << "if (false) { __nexa_djr" << id << ":; " << chk << " return __nexa_dr" << id << "; }\n";
        }
    }

    void emitIfElse(std::ostringstream& out, const AstNode& node,
                   std::map<std::string, std::string>& varMap, int& varIdx,
                   std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                   std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                   std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                   const std::string& indent, bool inStringSwitchCase = false) {
        std::string cond = emitCond(node.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
        out << indent << "if (" << cond << ") {\n";
        emitBlock(out, node.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
        out << indent << "}";
        if (node.children.size() > 2) {
            const AstNode& elsePart = node.children[2];
            if (elsePart.type == AstNode::Type::IfElse) {
                out << " else if (" << emitCond(elsePart.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ") {\n";
                emitBlock(out, elsePart.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                out << indent << "}";
                if (elsePart.children.size() > 2) {
                    emitIfElseTail(out, elsePart.children[2], varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent, inStringSwitchCase);
                }
            } else {
                out << " else {\n";
                emitBlock(out, elsePart.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
                out << indent << "}";
            }
        }
        out << "\n";
    }

    void emitSwitch(std::ostringstream& out, const AstNode& node,
                   std::map<std::string, std::string>& varMap, int& varIdx,
                   std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                   std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                   std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                   const std::string& indent, bool inStringSwitchCase = false) {
        std::string expr = emitExpr(node.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
        bool useStringSwitch = false;
        for (size_t i = 1; i < node.children.size(); i++) {
            if (node.children[i].type == AstNode::Type::SwitchCase && node.children[i].caseIsString) {
                useStringSwitch = true;
                break;
            }
        }
        std::string scrutEn;
        std::string scrutVar;
        if (!useStringSwitch && !node.children.empty()) {
            std::string t = inferExprNexaType(node.children[0]);
            if (node.children[0].type == AstNode::Type::ExprVarRef) {
                scrutVar = node.children[0].value;
                const std::string d = lookupNexaDecl(scrutVar);
                if (!d.empty()) t = d;
            }
            if (isEnumDeclType(t) && enumHasPayload(enumNameFromDecl(t))) scrutEn = enumNameFromDecl(t);
        }
        if (!scrutEn.empty()) {
            const std::string sw = "__nexa_sw_" + std::to_string(varIdx++);
            const bool lvalue = node.children[0].type == AstNode::Type::ExprVarRef;
            out << indent << "{\n";
            out << indent << "    " << (lvalue ? "auto& " : "auto ") << sw << " = " << expr << ";\n";
            out << indent << "    switch (" << sw << ".__tag) {\n";
            for (size_t i = 1; i < node.children.size(); i++) {
                const AstNode& c = node.children[i];
                if (c.type != AstNode::Type::SwitchCase) continue;
                if (c.value == "default") out << indent << "    default:";
                else if (c.caseIsEnum) {
                    // case Option.Some matches a scrutinee of Option[int].
                    if (c.value != scrutEn && nexaTypeAppBase(c.value) != nexaTypeAppBase(scrutEn)) {
                        throw std::runtime_error("Unknown enum '" + c.value + "' in switch case");
                    }
                    auto vsIt = enumVariants_.find(scrutEn);
                    if (vsIt == enumVariants_.end() || !vsIt->second.count(c.initValue)) {
                        throw std::runtime_error("Unknown enum variant '" + c.initValue + "'" + variantSuggestion(scrutEn, c.initValue) + " for '" + scrutEn + "'");
                    }
                    out << indent << "    case " << enumVariantIndex(scrutEn, c.initValue) << ":";
                } else {
                    out << indent << "    case " << c.value << ":";
                }
                out << " {\n";
                struct Hold {
                    bool hadM = false; std::string map;
                    bool hadS = false, s = false, hadF = false, f = false, hadC = false, c = false;
                    bool hadB = false, b = false, hadE = false, e = false, hadD = false;
                    std::string decl;
                };
                std::vector<std::pair<std::string, Hold>> saved;
                const bool bind = c.caseIsEnum &&
                    (c.value == scrutEn || nexaTypeAppBase(c.value) == nexaTypeAppBase(scrutEn));
                if (bind) {
                    payloadEmit_.push_back(PayloadFrame{scrutVar, sw, scrutEn, c.initValue});
                    for (const EnumField& f : enumPayloadFields(scrutEn, c.initValue)) {
                        Hold h;
                        auto mit = varMap.find(f.name);
                        if (mit != varMap.end()) { h.hadM = true; h.map = mit->second; }
                        auto take = [](std::map<std::string, bool>& m, const std::string& n, bool& had, bool& v) {
                            auto it = m.find(n);
                            if (it != m.end()) { had = true; v = it->second; }
                        };
                        take(varIsString, f.name, h.hadS, h.s);
                        take(varIsFloat, f.name, h.hadF, h.f);
                        take(varIsChar, f.name, h.hadC, h.c);
                        take(varIsBool, f.name, h.hadB, h.b);
                        take(varIsEnum, f.name, h.hadE, h.e);
                        if (!nexaDeclStack_.empty()) {
                            auto dit = nexaDeclStack_.back().find(f.name);
                            if (dit != nexaDeclStack_.back().end()) { h.hadD = true; h.decl = dit->second; }
                            nexaDeclStack_.back()[f.name] = f.type;
                        }
                        varMap[f.name] = sw + "." + enumFieldCpp(scrutEn, c.initValue, f.name);
                        varIsString[f.name] = f.type == "string";
                        varIsFloat[f.name] = nexaIsFloatType(f.type);
                        varIsChar[f.name] = f.type == "char";
                        varIsBool[f.name] = f.type == "bool";
                        varIsEnum[f.name] = isEnumDeclType(f.type);
                        saved.push_back({f.name, h});
                    }
                }
                emitBlock(out, c.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "        ");
                if (bind) payloadEmit_.pop_back();
                for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
                    const std::string& n = it->first;
                    const Hold& h = it->second;
                    if (h.hadM) varMap[n] = h.map; else varMap.erase(n);
                    auto put = [](std::map<std::string, bool>& m, const std::string& name, bool had, bool v) {
                        if (had) m[name] = v; else m.erase(name);
                    };
                    put(varIsString, n, h.hadS, h.s);
                    put(varIsFloat, n, h.hadF, h.f);
                    put(varIsChar, n, h.hadC, h.c);
                    put(varIsBool, n, h.hadB, h.b);
                    put(varIsEnum, n, h.hadE, h.e);
                    if (!nexaDeclStack_.empty()) {
                        if (h.hadD) nexaDeclStack_.back()[n] = h.decl;
                        else nexaDeclStack_.back().erase(n);
                    }
                }
                out << indent << "    }\n";
            }
            out << indent << "    }\n";
            out << indent << "}\n";
            return;
        }
        if (useStringSwitch) {
            // The text picks a case number once, and a C++ switch on that number
            // does the rest: stacked labels, fall-through, break and continue all
            // behave as they do in an int switch.
            const std::string text = "__nexa_sws_" + std::to_string(varIdx++);
            const std::string pick = "__nexa_swi_" + std::to_string(varIdx++);
            out << indent << "{\n";
            out << indent << "    const std::string& " << text << " = " << expr << ";\n";
            out << indent << "    int " << pick << " = -1;\n";
            bool first = true;
            for (size_t i = 1; i < node.children.size(); i++) {
                const AstNode& c = node.children[i];
                if (c.type != AstNode::Type::SwitchCase || c.value == "default") continue;
                out << indent << "    " << (first ? "" : "else ") << "if (" << text << " == "
                    << emitCppStringValue(c.initValue) << ") " << pick << " = " << i << ";\n";
                first = false;
            }
            out << indent << "    switch (" << pick << ") {\n";
            for (size_t i = 1; i < node.children.size(); i++) {
                const AstNode& c = node.children[i];
                if (c.type != AstNode::Type::SwitchCase) continue;
                if (c.value == "default") out << indent << "    default: {\n";
                else out << indent << "    case " << i << ": {\n";
                emitBlock(out, c.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar,
                          varIsBool, varIsEnum, indent + "        ");
                out << indent << "    }\n";
            }
            out << indent << "    }\n";
            out << indent << "}\n";
        } else {
            out << indent << "switch (" << expr << ") {\n";
            for (size_t i = 1; i < node.children.size(); i++) {
                const AstNode& c = node.children[i];
                if (c.type != AstNode::Type::SwitchCase) continue;
                if (c.value == "default") {
                    out << indent << "default:";
                } else if (c.caseIsEnum) {
                    auto enIt = enumCppNames_.find(c.value);
                    if (enIt == enumCppNames_.end()) {
                        throw std::runtime_error("Unknown enum '" + c.value + "' in switch case");
                    }
                    auto vsIt = enumVariants_.find(c.value);
                    if (vsIt == enumVariants_.end() || !vsIt->second.count(c.initValue)) {
                        throw std::runtime_error("Unknown enum variant '" + c.initValue + "'" + variantSuggestion(c.value, c.initValue) + " for '" + c.value + "'");
                    }
                    out << indent << "case " << enIt->second << "::" << c.initValue << ":";
                } else {
                    out << indent << "case " << c.value << ":";
                }
                // Each case body gets its own braces. A case body is already a scope on the Nexa
                // side (the semantic checker and emitBlock both pop its declarations), and without
                // the braces a `let` here is a declaration a later case label jumps over, which
                // C++ rejects outright. Braces keep fall-through working: control still leaves the
                // block at the closing brace and lands on the next case label.
                out << " {\n";
                emitBlock(out, c.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ");
                out << indent << "}\n";
            }
            out << indent << "}\n";
        }
    }

    // The enum behind an Option -- an Option with Some { value } and None, the built-in
    // one or a program's own of that shape -- or "" for anything else. Its methods and
    // ? read the tag and the value field directly.
    std::string optionEnumOf(std::string t) const {
        if (!isEnumDeclType(t)) {
            if (nexaTypeAppBase(t) != "Option") return std::string();
            t = "enum:" + t;
        }
        const std::string en = enumNameFromDecl(t);
        if (nexaTypeAppBase(en) != "Option" || en.find('[') == std::string::npos) return std::string();
        auto vs = enumVariants_.find(en);
        if (vs == enumVariants_.end() || vs->second.size() != 2 || !vs->second.count("Some") || !vs->second.count("None")) {
            return std::string();
        }
        const std::vector<EnumField> f = enumPayloadFields(en, "Some");
        if (f.size() != 1 || f[0].name != "value" || !enumPayloadFields(en, "None").empty()) return std::string();
        return en;
    }
    // An Option of type optT made in place: Some(value) when cond holds, else None. setup
    // runs first and holds what cond and value read.
    std::string emitOptionMake(const std::string& optT, const std::string& setup, const std::string& cond,
                               const std::string& value, const std::string& what) {
        const std::string en = optionEnumOf(optT);
        if (en.empty()) {
            throw std::runtime_error(what + " answers an Option with Some { value } and None, "
                "and this program's own Option is not that shape");
        }
        const std::string cpp = nexaTypeToCpp(optT);
        return std::string(emitAtFileScope_ ? "([]() { " : "([&]() { ") + setup + " " + cpp + " __o{}; if (" + cond +
            ") { __o.__tag = " + std::to_string(enumVariantIndex(en, "Some")) + "; __o." +
            enumFieldCpp(en, "Some", "value") + " = " + value + "; } else { __o.__tag = " +
            std::to_string(enumVariantIndex(en, "None")) + "; } return __o; })()";
    }
    // xs.find / any / all / filter / map take one function, of one element of xs. Checks
    // it and answers what it returns; a test (all but map) answers true or false.
    std::string sliceFnArgRet(const AstNode& e, const std::string& elem) {
        const bool test = e.value != "map";
        const std::string at = e.line ? " at line " + std::to_string(e.line) : std::string();
        const std::string shownElem = nexaTypeForMessage(elem);
        const std::string example = "xs." + e.value + "(fn (x: " + shownElem + ") { return " +
            (test ? "x == y" : "x") + "; })";
        if (e.children.size() != 2) {
            throw std::runtime_error(e.value + " takes one function, as in " + example + at);
        }
        std::vector<std::string> pts;
        std::string ret;
        const std::string ft = inferExprNexaType(e.children[1]);
        if (!nexaSplitFnType(ft, pts, ret)) {
            throw std::runtime_error(e.value + "(...) takes a function, as in " + example + "; this is " +
                                     withArticle(nexaTypeForMessage(ft)) + at);
        }
        if (pts.size() != 1 || pts[0] != elem) {
            std::string got;
            for (size_t i = 0; i < pts.size(); i++) got += (i ? ", " : "") + nexaTypeForMessage(pts[i]);
            throw std::runtime_error("the function " + e.value + "(...) is given is called with one " + shownElem +
                ", an element of the list, so it takes (x: " + shownElem + ") or just (x); this one takes (" + got + ")" + at);
        }
        if (test && ret != "bool" && !nexaIsNumericIntType(ret)) {
            throw std::runtime_error("the function " + e.value + "(...) is given answers whether an element fits, "
                "so it returns a bool; this one returns " + (ret == "void" ? std::string("nothing") :
                withArticle(nexaTypeForMessage(ret))) + at);
        }
        if (!test && ret == "void") {
            throw std::runtime_error("the function map(...) is given makes each new element, so it returns a value; "
                "this one returns nothing" + at);
        }
        return ret;
    }
    // xs.sort_by(f): f(a, b) takes two elements and answers whether a goes before b.
    void sortByArgCheck(const AstNode& e, const std::string& elem) {
        const std::string at = e.line ? " at line " + std::to_string(e.line) : std::string();
        const std::string shown = nexaTypeForMessage(elem);
        const std::string example = "xs.sort_by(fn (a, b) { return a < b; })";
        if (e.children.size() != 2) {
            throw std::runtime_error("sort_by takes one function, as in " + example + at);
        }
        std::vector<std::string> pts;
        std::string ret;
        const std::string ft = inferExprNexaType(e.children[1]);
        if (!nexaSplitFnType(ft, pts, ret)) {
            throw std::runtime_error("sort_by(...) takes a function, as in " + example + "; this is " +
                                     withArticle(nexaTypeForMessage(ft)) + at);
        }
        if (pts.size() != 2 || pts[0] != elem || pts[1] != elem) {
            std::string got;
            for (size_t i = 0; i < pts.size(); i++) got += (i ? ", " : "") + nexaTypeForMessage(pts[i]);
            throw std::runtime_error("the function sort_by(...) is given is called with two elements of the list, "
                "so it takes (a: " + shown + ", b: " + shown + ") or just (a, b); this one takes (" + got + ")" + at);
        }
        if (ret != "bool" && !nexaIsNumericIntType(ret)) {
            throw std::runtime_error("the function sort_by(...) is given answers whether a goes before b, "
                "so it returns a bool; this one returns " + (ret == "void" ? std::string("nothing") :
                withArticle(nexaTypeForMessage(ret))) + at);
        }
    }
    std::string optionInner(const std::string& en) const {
        const std::vector<EnumField> f = enumPayloadFields(en, "Some");
        return f.empty() ? std::string() : f[0].type;
    }
    // A name, or fields of one (a.b.c): reading it twice costs nothing and changes nothing.
    static bool exprIsPlainPlace(const AstNode& e) {
        if (e.type == AstNode::Type::ExprVarRef) return true;
        if (e.type == AstNode::Type::ExprMember && !e.isArrowMember && e.children.size() == 1) {
            return exprIsPlainPlace(e.children[0]);
        }
        return false;
    }

    // What a match looks at: its Nexa type; the enum, when it is one; whether it is a
    // Result or a plain value (an int, char, string or bool); and the variable's name when
    // it is one, so s.radius reads inside a Shape.Circle arm.
    struct MatchScrut {
        std::string type, en, var;
        bool result = false;
        bool value = false;
    };
    MatchScrut matchScrut(const AstNode& m) const {
        MatchScrut ms;
        if (m.children.empty()) return ms;
        const AstNode& scrut = m.children[0];
        ms.type = inferExprNexaType(scrut);
        if (scrut.type == AstNode::Type::ExprVarRef) {
            ms.var = scrut.value;
            const std::string d = lookupNexaDecl(scrut.value);
            if (!d.empty()) ms.type = d;
        }
        if (isEnumDeclType(ms.type)) ms.en = enumNameFromDecl(ms.type);
        else if (nexaIsResultType(ms.type)) ms.result = true;
        else ms.value = nexaIsIntegerType(ms.type) || ms.type == "string" || ms.type == "bool";
        return ms;
    }

    static bool matchArmIsWild(const AstNode& arm) {
        return arm.value == "_" && !arm.caseIsEnum && !arm.armIsLiteral;
    }
    static bool matchArmIsResult(const AstNode& arm) {
        return !arm.caseIsEnum && !arm.armIsLiteral && (arm.value == "Ok" || arm.value == "Err");
    }
    static const AstNode* matchArmGuard(const AstNode& arm) {
        return arm.armHasGuard && !arm.paramDefaults.empty() ? &arm.paramDefaults.back() : nullptr;
    }
    static size_t matchArmLiteralCount(const AstNode& arm) {
        if (!arm.armIsLiteral) return 0;
        return arm.paramDefaults.size() - (arm.armHasGuard ? 1 : 0);
    }

    // A name an arm binds, its Nexa type, and the member of the matched value it reads
    // (empty when the field does not exist; the semantic pass reports that).
    struct MatchBind { std::string name, type, member; };
    std::vector<MatchBind> matchArmBinds(const MatchScrut& ms, const AstNode& arm) const {
        std::vector<MatchBind> out;
        if (arm.caseIsEnum && !ms.en.empty()) {
            const std::vector<EnumField> fields = enumPayloadFields(ms.en, arm.initValue);
            for (size_t k = 0; k < arm.paramNames.size(); k++) {
                const std::string& fn = arm.paramNames[k];
                MatchBind b{fn, "int", ""};
                if (arm.armPositional) {
                    // Some { v }: v is the variant's first field, whatever it is called.
                    if (k < fields.size()) {
                        b.type = fields[k].type;
                        b.member = enumFieldCpp(ms.en, arm.initValue, fields[k].name);
                    }
                } else {
                    for (const EnumField& ef : fields) {
                        if (ef.name == fn) { b.type = ef.type; b.member = enumFieldCpp(ms.en, arm.initValue, fn); break; }
                    }
                }
                out.push_back(b);
            }
        } else if (matchArmIsResult(arm) && ms.result && !arm.paramNames.empty()) {
            if (arm.value == "Ok") out.push_back({arm.paramNames[0], nexaResultInner(ms.type), "_value"});
            else out.push_back({arm.paramNames[0], "string", "_error"});
        }
        return out;
    }

    // The scope an arm is read in: the names it binds, and -- when the arm names a
    // variant that holds fields -- the scrutinee as that variant, so s.radius reads.
    bool matchArmIsVariant(const MatchScrut& ms, const AstNode& arm) const {
        return arm.caseIsEnum && !ms.en.empty() && enumHasPayload(ms.en);
    }
    void openMatchArm(const MatchScrut& ms, const AstNode& arm) const {
        nexaDeclStack_.push_back({});
        for (const MatchBind& b : matchArmBinds(ms, arm)) nexaDeclStack_.back()[b.name] = b.type;
        if (matchArmIsVariant(ms, arm)) payloadSem_.push_back(PayloadFrame{ms.var, "", ms.en, arm.initValue});
    }
    void closeMatchArm(const MatchScrut& ms, const AstNode& arm) const {
        if (matchArmIsVariant(ms, arm)) payloadSem_.pop_back();
        nexaDeclStack_.pop_back();
    }

    std::string inferMatchArmType(const MatchScrut& ms, const AstNode& arm) const {
        if (arm.children.empty()) return std::string();
        openMatchArm(ms, arm);
        std::string t = inferExprNexaType(arm.children[0]);
        closeMatchArm(ms, arm);
        return t;
    }

    // The one type two arms' values share: an int arm and a float arm give a float.
    // "" when they share none (a string and an int).
    static std::string matchJoinTypes(const std::string& a, const std::string& b) {
        if (a == b) return a;
        const std::string fm = nexaFloatMix(a, b);
        if (!fm.empty()) return fm;
        static const std::set<std::string> ints = {"int", "unsigned int", "short", "unsigned short", "long",
            "unsigned long", "size_t", "char", "unsigned char"};
        if (ints.count(a) && ints.count(b)) return a == "char" || a == "unsigned char" ? b : a;
        return std::string();
    }

    static std::string matchArmLabel(const AstNode& arm) {
        if (arm.caseIsEnum) return arm.value + "." + arm.initValue;
        return arm.value;
    }

    static std::string withArticle(const std::string& shown) {
        if (shown.empty()) return "something else";
        return (std::string("aeiou").find(shown[0]) != std::string::npos ? "an " : "a ") + shown;
    }

    // A literal pattern's value, to find two arms for the same one: 3, -3, 'a', "a", true.
    static std::string matchLiteralKey(const AstNode& lit) {
        if (lit.type == AstNode::Type::ExprSub && lit.children.size() == 2) return "-" + lit.children[1].value;
        return lit.value;
    }

    // A match pattern's value as a number: 3, -3, 0x1F, and a char as its byte (0..255).
    static bool matchLitValue(const AstNode& lit, __int128& v) {
        if (lit.type == AstNode::Type::ExprCharLiteral) {
            if (lit.value.empty()) return false;
            v = static_cast<unsigned char>(lit.value[0]);
            return true;
        }
        bool neg = false;
        std::string s;
        if (lit.type == AstNode::Type::ExprSub && lit.children.size() == 2) { neg = true; s = lit.children[1].value; }
        else if (lit.type == AstNode::Type::ExprIntLiteral) s = lit.value;
        else return false;
        if (!s.empty() && s[0] == '-') { neg = !neg; s.erase(0, 1); }
        if (s.empty()) return false;
        char* end = nullptr;
        const unsigned long long u = std::strtoull(s.c_str(), &end, 0);
        if (end != s.c_str() + s.size()) return false;
        v = neg ? -static_cast<__int128>(u) : static_cast<__int128>(u);
        return true;
    }
    // The values a match on an int or char can see; a char is read as its byte.
    bool matchDomain(const MatchScrut& ms, __int128& lo, __int128& hi) const {
        if (ms.type == "char" || ms.type == "unsigned char") { lo = 0; hi = 255; return true; }
        const NexaIntRange r = nexaIntTypeRange(ms.type);
        if (!r.valid) return false;
        lo = -static_cast<__int128>(r.maxNegMagnitude);
        hi = static_cast<__int128>(r.maxValue);
        return true;
    }
    static std::string matchValueText(__int128 v, bool isChar) {
        if (isChar) {
            if (v >= 32 && v <= 126 && v != '\\' && v != '\'') return std::string("'") + static_cast<char>(v) + "'";
            static const char* hex = "0123456789ABCDEF";
            return std::string("'\\x") + hex[(v >> 4) & 15] + hex[v & 15] + "'";
        }
        const bool neg = v < 0;
        unsigned __int128 u = neg ? -static_cast<unsigned __int128>(v) : static_cast<unsigned __int128>(v);
        std::string d;
        do { d.insert(d.begin(), static_cast<char>('0' + static_cast<int>(u % 10))); u /= 10; } while (u);
        return neg ? "-" + d : d;
    }
    // A range part's two ends, the open ones at the domain's edge.
    static void matchRangeBounds(const AstNode& r, __int128 dlo, __int128 dhi, __int128& lo, __int128& hi) {
        lo = dlo;
        hi = dhi;
        if (r.initValue == "hi") { if (!r.children.empty()) matchLitValue(r.children[0], hi); return; }
        if (!r.children.empty()) matchLitValue(r.children[0], lo);
        if (r.initValue == "both" && r.children.size() == 2) matchLitValue(r.children[1], hi);
    }

    // for (i in a..b) and for (i in a..<b): a For holding the start, the body and the end.
    static bool forIsRange(const AstNode& n) {
        return n.type == AstNode::Type::For && (n.children.size() == 3 || n.children.size() == 4) &&
               (n.initValue == ".." || n.initValue == "..<");
    }
    // The `step s` of a range loop, when it has one.
    static const AstNode* forRangeStep(const AstNode& n) {
        return forIsRange(n) && n.children.size() == 4 ? &n.children[3] : nullptr;
    }
    // A step written as a literal: its value, or false.
    static bool forStepLiteral(const AstNode& e, long long& v) {
        if (e.type == AstNode::Type::ExprIntLiteral) {
            v = std::strtoll(e.value.c_str(), nullptr, 0);
            return true;
        }
        if (exprIsIntLiteral(e)) {
            v = -std::strtoll(e.children[1].value.c_str(), nullptr, 0);
            return true;
        }
        return false;
    }
    static bool exprIsIntLiteral(const AstNode& e) {
        if (e.type == AstNode::Type::ExprIntLiteral) return true;
        return e.type == AstNode::Type::ExprSub && e.children.size() == 2 && e.children[0].initValue == "unary-minus" &&
               e.children[1].type == AstNode::Type::ExprIntLiteral;
    }
    // The loop variable's type, from the ends: a literal end takes the other's type
    // (0..<n with n a size_t counts in size_t), else the wider; chars count in char.
    // "" when the ends are not ints or chars alike, with why.
    std::string forRangeType(const AstNode& n, std::string* why = nullptr) const {
        const AstNode& a = n.children[0];
        const AstNode& b = n.children[2];
        const std::string ta = inferExprNexaType(a), tb = inferExprNexaType(b);
        auto isCh = [](const std::string& t) { return t == "char" || t == "unsigned char"; };
        for (const std::string* t : {&ta, &tb}) {
            if (!nexaIsIntegerType(*t)) {
                if (why) *why = "a range loop counts ints or chars, and " + withArticle(nexaTypeForMessage(*t)) +
                    " is neither: use for (x in xs) for a list, or while for a float";
                return std::string();
            }
        }
        if (isCh(ta) != isCh(tb)) {
            if (why) *why = "a range loop's two ends are both ints or both chars, and these are " +
                withArticle(nexaTypeForMessage(ta)) + " and " + withArticle(nexaTypeForMessage(tb));
            return std::string();
        }
        if (isCh(ta)) return ta == tb ? ta : std::string("char");
        if (exprIsIntLiteral(a) && !exprIsIntLiteral(b)) return tb;
        if (exprIsIntLiteral(b)) return ta;
        auto rank = [](const std::string& t) {
            if (t == "short" || t == "unsigned short") return 1;
            if (t == "int" || t == "unsigned int") return 2;
            return 3;
        };
        return rank(tb) > rank(ta) ? tb : ta;
    }

    // An arm's guard is a condition, read where the arm's names are in scope.
    void semMatchGuard(const AstNode& arm) {
        const AstNode* g = matchArmGuard(arm);
        if (!g) return;
        semExpr(*g);
        const std::string t = inferExprNexaType(*g);
        if (nexaIsResultType(t) || t == "json" || nexaIsSliceType(t) || nexaIsMapType(t)) {
            semError(*g, "an arm's if guard is a condition, and this is " + withArticle(nexaTypeForMessage(t)));
        }
    }

    // What every match checks, the statement and the value alike: each arm fits what the
    // match looks at, no arm is hidden behind an earlier one, and together they cover it.
    // An arm with an if guard covers nothing, since its guard may not hold.
    void semCheckMatchArms(const AstNode& m, const MatchScrut& ms) {
        if (m.children.empty()) return;
        const std::string looksAt = withArticle(nexaTypeForMessage(ms.type));
        if (ms.en.empty() && !ms.result && !ms.value) {
            semError(m, "match looks at an enum, a Result, or an int, char, string or bool, and this is " + looksAt);
        }
        const bool isChar = ms.type == "char" || ms.type == "unsigned char";
        std::set<std::string> covered, guardedOnly;
        bool wild = false;
        // For ranges: the values arms without a guard take, each with the arm and whether
        // it came from a range, and the values a match on this type can see.
        struct Taken { __int128 lo, hi; bool range; std::string label; };
        std::vector<Taken> taken;
        bool anyRange = false;
        __int128 dlo = 0, dhi = 0;
        const bool haveDomain = ms.value && ms.type != "string" && ms.type != "bool" && matchDomain(ms, dlo, dhi);
        for (size_t i = 1; i < m.children.size(); i++) {
            const AstNode& arm = m.children[i];
            if (arm.type != AstNode::Type::MatchArm) continue;
            const bool guarded = arm.armHasGuard;
            if (wild) {
                if (matchArmIsWild(arm)) semError(m, "match has two _ arms");
                semError(m, "the arm " + matchArmLabel(arm) + " comes after _, which takes everything, so it never runs");
            }
            if (matchArmIsWild(arm)) {
                if (!guarded) wild = true;
                continue;
            }
            std::vector<std::string> keys;  // what this arm covers
            if (arm.caseIsEnum) {
                if (ms.en.empty()) {
                    semError(m, "the arm " + matchArmLabel(arm) + " names an enum variant, but this match looks at " + looksAt);
                }
                if (arm.value != ms.en && nexaTypeAppBase(arm.value) != nexaTypeAppBase(ms.en)) {
                    semError(m, "the arm " + matchArmLabel(arm) + " names " + arm.value + ", but this match looks at a " + ms.en);
                }
                auto vsIt = enumVariants_.find(ms.en);
                if (vsIt == enumVariants_.end() || !vsIt->second.count(arm.initValue)) {
                    semError(m, ms.en + " has no variant '" + arm.initValue + "'" + variantSuggestion(ms.en, arm.initValue));
                }
                const std::vector<EnumField> fields = enumPayloadFields(ms.en, arm.initValue);
                if (arm.armPositional && arm.paramNames.size() > fields.size()) {
                    semError(m, fields.empty() ? arm.initValue + " holds no value: write " + arm.initValue + " =>"
                                               : arm.initValue + " holds one value: write " + arm.initValue + " { name }");
                }
                for (const std::string& fn : arm.armPositional ? std::vector<std::string>() : arm.paramNames) {
                    bool found = false;
                    for (const EnumField& ef : fields) found = found || ef.name == fn;
                    if (!found) {
                        std::string have;
                        for (const EnumField& ef : fields) have += (have.empty() ? "" : ", ") + ef.name;
                        semError(m, ms.en + "." + arm.initValue + " has no field '" + fn + "'" +
                            (have.empty() ? std::string(" (it holds no fields)") : " (its fields: " + have + ")"));
                    }
                }
                keys.push_back(arm.initValue);
            } else if (matchArmIsResult(arm)) {
                if (!ms.result) {
                    semError(m, "the arm " + arm.value + " is for a Result, but this match looks at " + looksAt);
                }
                if (arm.paramNames.size() > 1) {
                    semError(m, arm.value + " holds one " + (arm.value == "Ok" ? "value" : "error text") +
                        ": write " + arm.value + " { name }");
                }
                if (arm.value == "Ok" && !arm.paramNames.empty() && nexaResultInner(ms.type) == "void") {
                    semError(m, "Ok of a Result[void] holds no value: write Ok =>");
                }
                keys.push_back(arm.value);
            } else if (arm.armIsLiteral) {
                if (!ms.value) {
                    semError(m, "the arm " + arm.value + " is a value, but this match looks at " + looksAt);
                }
                for (size_t k = 0; k < matchArmLiteralCount(arm); k++) {
                    const AstNode& part = arm.paramDefaults[k];
                    const bool isRange = part.type == AstNode::Type::MatchRange;
                    const AstNode& lit = isRange && !part.children.empty() ? part.children[0] : part;
                    const std::string lt = lit.type == AstNode::Type::ExprStringLiteral ? "string" :
                        lit.type == AstNode::Type::ExprCharLiteral ? "char" :
                        lit.type == AstNode::Type::ExprBoolLiteral ? "bool" : "int";
                    const bool fits = ms.type == "string" ? lt == "string" : ms.type == "bool" ? lt == "bool" :
                        isChar ? lt == "char" : lt == "int";
                    if (!fits) {
                        semError(m, "the arm " + arm.value + " is " + (isRange ? "a range of " + lt + "s" : withArticle(lt)) +
                            ", but this match looks at " + looksAt);
                    }
                    if (!isRange) {
                        keys.push_back(matchLiteralKey(lit));
                        __int128 v;
                        if (haveDomain && matchLitValue(lit, v)) {
                            for (const Taken& t : taken) {
                                if (t.range && v >= t.lo && v <= t.hi) {
                                    semError(m, "the arm " + matchArmLabel(arm) + " never runs: " + t.label +
                                        " above it takes " + matchValueText(v, isChar));
                                }
                            }
                            if (!guarded) taken.push_back({v, v, false, matchArmLabel(arm)});
                        }
                        continue;
                    }
                    anyRange = true;
                    if (!haveDomain) continue;
                    __int128 lo, hi;
                    matchRangeBounds(part, dlo, dhi, lo, hi);
                    std::string shownPart = part.initValue == "hi" ? ".." : "";
                    if (part.initValue != "hi") shownPart = matchValueText(lo, isChar) + "..";
                    if (part.initValue != "lo") shownPart += matchValueText(hi, isChar);
                    if (lo > hi) {
                        semError(m, "the range " + shownPart + " takes nothing: write its low end first, as in " +
                            matchValueText(hi, isChar) + ".." + matchValueText(lo, isChar));
                    }
                    if (lo < dlo || hi > dhi) {
                        semError(m, "the range " + shownPart + " goes past what " + looksAt + " holds (" +
                            matchValueText(dlo, isChar) + ".." + matchValueText(dhi, isChar) + ")");
                    }
                    for (const Taken& t : taken) {
                        if (!t.range) continue;
                        // 1..10 then 10..20: likely meant to stop short of 10, so say both take it.
                        const __int128 shared = t.hi == lo ? lo : t.lo == hi ? hi : dlo - 1;
                        if (shared >= dlo && !(lo >= t.lo && hi <= t.hi)) {
                            semError(m, "the arms " + t.label + " and " + matchArmLabel(arm) + " both take " +
                                matchValueText(shared, isChar) + ": a range takes both its ends, so " +
                                t.label + " already has it");
                        }
                    }
                    // Every value in it already taken: by earlier arms, together.
                    std::vector<std::pair<__int128, __int128>> iv;
                    for (const Taken& t : taken) iv.push_back({t.lo, t.hi});
                    std::sort(iv.begin(), iv.end());
                    __int128 at = lo;
                    for (const auto& p : iv) {
                        if (p.first > at) break;
                        if (p.second >= at) { if (p.second >= hi) { at = hi + 1; break; } at = p.second + 1; }
                    }
                    if (at > hi) {
                        semError(m, "the arm " + matchArmLabel(arm) + " never runs: the arms above it take every value in " +
                            shownPart);
                    }
                    if (!guarded) taken.push_back({lo, hi, true, matchArmLabel(arm)});
                }
            }
            for (const std::string& k : keys) {
                if (covered.count(k)) {
                    semError(m, "match has two arms for " + matchArmLabel(arm) + "; only the first would run");
                }
            }
            for (const std::string& k : keys) (guarded ? guardedOnly : covered).insert(k);
        }
        if (wild) return;
        auto missing = [&](const std::string& what, const std::string& key) {
            semError(m, "match is not exhaustive: missing " + what +
                (guardedOnly.count(key) ? std::string(" (an arm with an if guard does not count: its guard may not hold)")
                                        : std::string()));
        };
        if (!ms.en.empty()) {
            auto ordIt = enumOrder_.find(ms.en);
            if (ordIt != enumOrder_.end()) {
                for (const std::string& v : ordIt->second) {
                    if (!covered.count(v)) missing("variant '" + v + "' of '" + ms.en + "'", v);
                }
            }
        } else if (ms.result) {
            if (!covered.count("Ok")) missing("Ok", "Ok");
            if (!covered.count("Err")) missing("Err", "Err");
        } else if (ms.type == "bool") {
            if (!covered.count("true")) missing("true", "true");
            if (!covered.count("false")) missing("false", "false");
        } else {
            if (haveDomain && anyRange) {
                // Ranges can cover every value: ..-1 | 0 | 1.. needs no _.
                std::vector<std::pair<__int128, __int128>> iv;
                for (const Taken& t : taken) iv.push_back({t.lo, t.hi});
                std::sort(iv.begin(), iv.end());
                __int128 at = dlo;
                bool done = false;
                for (const auto& p : iv) {
                    if (p.first > at) break;
                    if (p.second >= at) { if (p.second >= dhi) { done = true; break; } at = p.second + 1; }
                }
                if (done) return;
                __int128 gapEnd = dhi;
                for (const auto& p : iv) if (p.first > at && p.first - 1 < gapEnd) gapEnd = p.first - 1;
                std::string gap = at == gapEnd ? matchValueText(at, isChar) :
                    gapEnd == dhi ? matchValueText(at, isChar) + " and up" :
                    at == dlo ? matchValueText(gapEnd, isChar) + " and below" :
                    matchValueText(at, isChar) + ".." + matchValueText(gapEnd, isChar);
                semError(m, "match is not exhaustive: no arm takes " + gap + ", so it needs an arm for that or a _ arm");
            }
            semError(m, "match is not exhaustive: " + looksAt + " has more values than its arms name, so it needs a _ arm");
        }
    }

    // The C++ test for one arm against the matched value sw: the variant's tag, Ok or Err,
    // the values (sw == 3 || sw == 4), then && the guard. "" when the arm takes everything.
    std::string matchArmTest(const MatchScrut& ms, const AstNode& arm, const std::string& sw,
                             const std::map<std::string, std::string>& varMap,
                             const std::map<std::string, bool>* varIsString,
                             const std::map<std::string, bool>* varIsFloat,
                             const std::map<std::string, bool>* varIsChar,
                             const std::map<std::string, bool>* varIsBool) {
        std::string t;
        if (arm.caseIsEnum) {
            if (enumHasPayload(ms.en)) t = sw + ".__tag == " + std::to_string(enumVariantIndex(ms.en, arm.initValue));
            else t = sw + " == " + enumCppNames_.at(ms.en) + "::" + arm.initValue;
        } else if (matchArmIsResult(arm)) {
            t = arm.value == "Ok" ? sw + "._ok" : "!" + sw + "._ok";
        } else if (arm.armIsLiteral) {
            const size_t n = matchArmLiteralCount(arm);
            for (size_t k = 0; k < n; k++) {
                if (k) t += " || ";
                const AstNode& part = arm.paramDefaults[k];
                if (part.type == AstNode::Type::MatchRange) {
                    // lo <= sw && sw <= hi, an end left out where the type cannot pass it.
                    // A char compares as its byte, so '\x80'..'\xFF' means the same everywhere.
                    // Two ASCII ends, the low one past 0, compare as written: whether char is signed
                    // or not, no byte past 127 falls between them.
                    __int128 dlo = 0, dhi = 0, lo = 0, hi = 0;
                    const bool dom = matchDomain(ms, dlo, dhi);
                    if (dom) matchRangeBounds(part, dlo, dhi, lo, hi);
                    const bool isCh = (ms.type == "char" || ms.type == "unsigned char") &&
                                      !(part.initValue == "both" && lo > 0 && hi <= 127);
                    const std::string v = isCh ? "static_cast<unsigned char>(" + sw + ")" : sw;
                    auto bound = [&](const AstNode& lit, __int128 val) {
                        return isCh ? matchValueText(val, false)
                                    : emitExpr(lit, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    };
                    std::vector<std::string> c;
                    if (part.initValue != "hi" && !part.children.empty() && !(dom && lo <= dlo)) {
                        c.push_back(v + " >= " + bound(part.children[0], lo));
                    }
                    if (part.initValue != "lo" && !part.children.empty() && !(dom && hi >= dhi)) {
                        c.push_back(v + " <= " + bound(part.children.back(), hi));
                    }
                    if (c.empty()) t += "true";
                    else if (c.size() == 1) t += c[0];
                    else t += (n > 1 ? "(" : "") + c[0] + " && " + c[1] + (n > 1 ? ")" : "");
                    continue;
                }
                t += sw + " == " + emitExpr(part, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            }
            if (n > 1) t = "(" + t + ")";
        }
        if (const AstNode* g = matchArmGuard(arm)) {
            const std::string gc = emitCond(*g, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            t = t.empty() ? gc : t + " && (" + gc + ")";
        }
        return t;
    }

    // How the matched value is held: a string by const reference, so a "text" scrutinee
    // compares as text rather than as a pointer; anything else as it comes.
    static std::string matchHoldDecl(const MatchScrut& ms) {
        return ms.type == "string" ? "const std::string& " : "auto&& ";
    }

    // let a = match (s) { Shape.Circle { r } => r * r, _ => 0.0 } as one C++ expression:
    //   ({ auto&& __nexa_m0 = s; (__nexa_m0.__tag == 0) ? (r * r) : (0.0); })
    // The scrutinee is read once; the arms are a chain of ?: on their tests, the last arm
    // (or _) the final else -- the semantic pass has already proved the arms cover it.
    std::string emitMatchValue(const AstNode& e, const std::map<std::string, std::string>& varMap,
                               const std::map<std::string, bool>* varIsString,
                               const std::map<std::string, bool>* varIsFloat,
                               const std::map<std::string, bool>* varIsChar,
                               const std::map<std::string, bool>* varIsBool) {
        const MatchScrut ms = matchScrut(e);
        if (ms.en.empty() && !ms.result && !ms.value) throw std::runtime_error("match requires an enum, a Result, or an int, char, string or bool");
        const bool payload = !ms.en.empty() && enumHasPayload(ms.en);
        const bool isStr = inferExprNexaType(e) == "string";
        const std::string sw = "__nexa_m" + std::to_string(matchValueSeq_++);
        const std::string scrut = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        static const std::map<std::string, bool> kNone;
        std::vector<std::pair<std::string, std::string>> arms;  // test, value
        std::string wildValue;
        bool haveWild = false;
        for (size_t i = 1; i < e.children.size() && !haveWild; i++) {
            const AstNode& arm = e.children[i];
            if (arm.type != AstNode::Type::MatchArm || arm.children.empty()) continue;
            std::string v, test;
            openMatchArm(ms, arm);
            if (payload && arm.caseIsEnum) payloadEmit_.push_back(PayloadFrame{ms.var, sw, ms.en, arm.initValue});
            const std::vector<MatchBind> binds = matchArmBinds(ms, arm);
            if (binds.empty()) {
                test = matchArmTest(ms, arm, sw, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                v = emitExpr(arm.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            } else {
                std::map<std::string, std::string> vm = varMap;
                std::map<std::string, bool> vs = varIsString ? *varIsString : kNone;
                std::map<std::string, bool> vf = varIsFloat ? *varIsFloat : kNone;
                std::map<std::string, bool> vc = varIsChar ? *varIsChar : kNone;
                std::map<std::string, bool> vb = varIsBool ? *varIsBool : kNone;
                for (const MatchBind& b : binds) {
                    vm[b.name] = sw + "." + b.member;
                    vs[b.name] = b.type == "string";
                    vf[b.name] = nexaIsFloatType(b.type);
                    vc[b.name] = b.type == "char";
                    vb[b.name] = b.type == "bool";
                }
                test = matchArmTest(ms, arm, sw, vm, &vs, &vf, &vc, &vb);
                v = emitExpr(arm.children[0], vm, &vs, &vf, &vc, &vb);
            }
            if (payload && arm.caseIsEnum) payloadEmit_.pop_back();
            closeMatchArm(ms, arm);
            if (isStr && arm.children[0].type == AstNode::Type::ExprStringLiteral) v = "std::string(" + v + ")";
            if (test.empty()) {
                wildValue = v;
                haveWild = true;
                continue;
            }
            arms.push_back({test, v});
        }
        if (!haveWild) {
            if (arms.empty()) throw std::runtime_error("match has no arms");
            wildValue = arms.back().second;
            arms.pop_back();
        }
        std::string chain;
        for (const auto& a : arms) chain += "(" + a.first + ") ? (" + a.second + ") : ";
        chain += "(" + wildValue + ")";
        const std::string hold = matchHoldDecl(ms) + sw + " = " + scrut + "; " + (arms.empty() ? "(void)" + sw + "; " : std::string());
        // File scope has no ({ }); a lambda that captures nothing reads the globals directly.
        if (emitAtFileScope_) return "[]() { " + hold + "return " + chain + "; }()";
        return "({ " + hold + chain + "; })";
    }

    // The statement: the matched value held once, then an if / else if chain over the
    // arms in order. A break or continue in an arm is the enclosing loop's.
    void emitMatch(std::ostringstream& out, const AstNode& node,
                   std::map<std::string, std::string>& varMap, int& varIdx,
                   std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                   std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                   std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                   const std::string& indent) {
        const MatchScrut ms = matchScrut(node);
        if (ms.en.empty() && !ms.result && !ms.value) throw std::runtime_error("match requires an enum, a Result, or an int, char, string or bool");
        const std::string expr = emitExpr(node.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
        const bool payload = !ms.en.empty() && enumHasPayload(ms.en);
        const std::string sw = "__nexa_sw_" + std::to_string(varIdx++);
        std::ostringstream body;
        bool first = true, tested = false;
        for (size_t i = 1; i < node.children.size(); i++) {
            const AstNode& arm = node.children[i];
            if (arm.type != AstNode::Type::MatchArm) continue;
            // Bind the arm's names, saving whatever they named outside it.
            struct Hold {
                bool hadM = false; std::string map;
                bool hadS = false, s = false, hadF = false, f = false, hadC = false, c = false;
                bool hadB = false, b = false, hadE = false, e = false, hadD = false;
                std::string decl;
            };
            std::vector<std::pair<std::string, Hold>> saved;
            // Pushed even with no { fields }: s.radius in the arm reads the variant's field.
            const bool bindVariant = payload && arm.caseIsEnum;
            if (bindVariant) payloadEmit_.push_back(PayloadFrame{ms.var, sw, ms.en, arm.initValue});
            for (const MatchBind& mb : matchArmBinds(ms, arm)) {
                const std::string& fn = mb.name;
                Hold h;
                auto mit = varMap.find(fn);
                if (mit != varMap.end()) { h.hadM = true; h.map = mit->second; }
                auto take = [](std::map<std::string, bool>& m, const std::string& n, bool& had, bool& v) {
                    auto it = m.find(n);
                    if (it != m.end()) { had = true; v = it->second; }
                };
                take(varIsString, fn, h.hadS, h.s);
                take(varIsFloat, fn, h.hadF, h.f);
                take(varIsChar, fn, h.hadC, h.c);
                take(varIsBool, fn, h.hadB, h.b);
                take(varIsEnum, fn, h.hadE, h.e);
                if (!nexaDeclStack_.empty()) {
                    auto dit = nexaDeclStack_.back().find(fn);
                    if (dit != nexaDeclStack_.back().end()) { h.hadD = true; h.decl = dit->second; }
                    nexaDeclStack_.back()[fn] = mb.type;
                }
                varMap[fn] = sw + "." + mb.member;
                varIsString[fn] = mb.type == "string";
                varIsFloat[fn] = nexaIsFloatType(mb.type);
                varIsChar[fn] = mb.type == "char";
                varIsBool[fn] = mb.type == "bool";
                varIsEnum[fn] = isEnumDeclType(mb.type);
                saved.push_back({fn, h});
            }
            const std::string test = matchArmTest(ms, arm, sw, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
            if (!test.empty()) tested = true;
            if (first) body << indent << "    " << (test.empty() ? std::string("{\n") : "if (" + test + ") {\n");
            else body << (test.empty() ? std::string(" else {\n") : " else if (" + test + ") {\n");
            first = false;
            emitBlock(body, arm.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "        ");
            body << indent << "    }";
            if (bindVariant) payloadEmit_.pop_back();
            for (auto it = saved.rbegin(); it != saved.rend(); ++it) {
                const std::string& n = it->first;
                const Hold& h = it->second;
                if (h.hadM) varMap[n] = h.map; else varMap.erase(n);
                auto put = [](std::map<std::string, bool>& m, const std::string& name, bool had, bool v) {
                    if (had) m[name] = v; else m.erase(name);
                };
                put(varIsString, n, h.hadS, h.s);
                put(varIsFloat, n, h.hadF, h.f);
                put(varIsChar, n, h.hadC, h.c);
                put(varIsBool, n, h.hadB, h.b);
                put(varIsEnum, n, h.hadE, h.e);
                if (!nexaDeclStack_.empty()) {
                    if (h.hadD) nexaDeclStack_.back()[n] = h.decl;
                    else nexaDeclStack_.back().erase(n);
                }
            }
            if (test.empty()) break;  // _ takes the rest; the semantic pass refused arms after it
        }
        out << indent << "{\n";
        out << indent << "    " << matchHoldDecl(ms) << sw << " = " << expr << ";\n";
        if (!tested) out << indent << "    (void)" << sw << ";\n";
        if (!first) out << body.str() << "\n";
        out << indent << "}\n";
    }

    void emitIfElseTail(std::ostringstream& out, const AstNode& part,
                       std::map<std::string, std::string>& varMap, int& varIdx,
                       std::map<std::string, bool>& varIsString, std::map<std::string, bool>& varIsConst,
                       std::map<std::string, bool>& varIsFloat, std::map<std::string, bool>& varIsChar,
                       std::map<std::string, bool>& varIsBool, std::map<std::string, bool>& varIsEnum,
                       const std::string& indent, bool inStringSwitchCase = false) {
        if (part.type == AstNode::Type::IfElse) {
            out << " else if (" << emitCond(part.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool) << ") {\n";
            emitBlock(out, part.children[1].children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
            out << indent << "}";
            if (part.children.size() > 2) {
                emitIfElseTail(out, part.children[2], varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent, inStringSwitchCase);
            }
        } else {
            out << " else {\n";
            emitBlock(out, part.children, varMap, varIdx, varIsString, varIsConst, varIsFloat, varIsChar, varIsBool, varIsEnum, indent + "    ", inStringSwitchCase);
            out << indent << "}";
        }
    }

    // A comparison operand may itself be a comparison (a > b == c < d);
    // route those through emitCond with parens, everything else through emitExpr.
    std::string emitCmpOperand(const AstNode& c, const std::map<std::string, std::string>& varMap,
                               const std::map<std::string, bool>* varIsString = nullptr,
                               const std::map<std::string, bool>* varIsFloat = nullptr,
                               const std::map<std::string, bool>* varIsChar = nullptr,
                               const std::map<std::string, bool>* varIsBool = nullptr) {
        switch (c.type) {
            case AstNode::Type::CondEq:
            case AstNode::Type::CondNe:
            case AstNode::Type::CondLt:
            case AstNode::Type::CondLe:
            case AstNode::Type::CondGt:
            case AstNode::Type::CondGe:
            case AstNode::Type::CondAnd:
            case AstNode::Type::CondOr:
            case AstNode::Type::CondIn:
                return "(" + emitCond(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            default:
                return emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
    }

    // The six nodes emitComparison handles: == != < <= > >=.
    static bool isComparisonNodeType(AstNode::Type t) {
        return t == AstNode::Type::CondEq || t == AstNode::Type::CondNe ||
               t == AstNode::Type::CondLt || t == AstNode::Type::CondLe ||
               t == AstNode::Type::CondGt || t == AstNode::Type::CondGe;
    }

    // Nothing but a literal, or a + of literals. Such an operand always constant-folds,
    // so a comparison between two of them emits `true`/`false` and no std::string at all.
    static bool isPlainStringLiteralChain(const AstNode& n) {
        if (n.type == AstNode::Type::ExprStringLiteral) return true;
        if (n.type == AstNode::Type::ExprAdd && n.children.size() >= 2) {
            return isPlainStringLiteralChain(n.children[0]) && isPlainStringLiteralChain(n.children[1]);
        }
        return false;
    }

    // Over-approximates "emitExpr may render this as a bare "..." rather than a std::string
    // value": the node kinds that fold a compile-time-known string through emitCppStringValue.
    // Deliberately syntactic -- callers may run before name resolution.
    static bool mayEmitBareCppStringLiteral(const AstNode& n) {
        switch (n.type) {
            case AstNode::Type::ExprStringLiteral:
            case AstNode::Type::ExprAdd:
            case AstNode::Type::StrMethod:
            case AstNode::Type::ExprSlice:
            case AstNode::Type::CryptoCall:
                return true;
            default:
                return false;
        }
    }

    // Apply a Nexa comparison operator to the result of std::string::compare (or of any
    // other three-way "negative / zero / positive" result).
    static bool comparisonHolds(const std::string& op, int cmp) {
        if (op == "==") return cmp == 0;
        if (op == "!=") return cmp != 0;
        if (op == "<") return cmp < 0;
        if (op == "<=") return cmp <= 0;
        if (op == ">") return cmp > 0;
        return cmp >= 0;  // ">="
    }

    // One emitter for all six comparison operators, because they share a trap: a comparison
    // with a string on BOTH sides must compare characters, not addresses.
    //
    // A bare C++ string literal is a `const char[N]` that decays to `const char*`, so
    // `"abc" < "abd"` in the generated code compares two addresses. That is unspecified, it
    // is not what the Nexa program asked for, and clang says so twice (-Warray-compare,
    // -Wstring-compare) right in the user's face. Only `==`/`!=` between *identical* spellings
    // appear to work, and only because the C++ compiler happens to pool equal literals.
    //
    // Two defences, in order:
    //   1. Constant-fold when both sides are known at compile time. This is the common case --
    //      NexaC already folds literal receivers for string methods -- and it emits no
    //      comparison at all, so there is nothing left to get wrong.
    //   2. Otherwise, if both sides still emit as bare literals, promote the left one to
    //      std::string so the operator resolves to a by-value comparison.
    // A string *variable* on either side needs neither: that side is already a std::string and
    // drags the other into a value comparison.
    std::string emitComparison(const AstNode& c, const std::string& op,
                               const std::map<std::string, std::string>& varMap,
                               const std::map<std::string, bool>* varIsString,
                               const std::map<std::string, bool>* varIsFloat,
                               const std::map<std::string, bool>* varIsChar,
                               const std::map<std::string, bool>* varIsBool) {
        if (c.children.size() >= 2) {
            if (auto L = tryFoldComparableString(c.children[0], varIsString)) {
                if (auto R = tryFoldComparableString(c.children[1], varIsString)) {
                    // std::string::compare orders by char_traits<char>, which is the same
                    // ordering the generated code would use at runtime.
                    return comparisonHolds(op, L->compare(*R)) ? "true" : "false";
                }
            }
        }
        std::string lhs = emitCmpOperand(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        std::string rhs = emitCmpOperand(c.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        // s[i] == ";" -- a char against text. A one-character literal is compared as
        // the char it holds; any other text as a one-character string, so "ab" is
        // simply never equal (C++ would compare the char with an address).
        if (c.children.size() >= 2) {
            static const std::map<std::string, bool> kNone;
            const auto& vCh = varIsChar ? *varIsChar : kNone;
            const auto& vStr = varIsString ? *varIsString : kNone;
            for (int side = 0; side < 2; side++) {
                const AstNode& ch = c.children[side];
                const AstNode& other = c.children[1 - side];
                if (!exprIsChar(ch, vCh) || exprIsChar(other, vCh)) continue;
                if (!(exprIsString(other, vStr) || exprProducesString(other))) continue;
                std::string& otherCpp = side == 0 ? rhs : lhs;
                if (other.type == AstNode::Type::ExprStringLiteral && other.value.size() == 1) {
                    const unsigned char k = static_cast<unsigned char>(other.value[0]);
                    if (k >= 32 && k < 127 && k != '\'' && k != '\\') {
                        otherCpp = std::string("'") + static_cast<char>(k) + "'";
                    } else {
                        otherCpp = "(char)" + std::to_string(static_cast<int>(static_cast<signed char>(k)));
                    }
                } else {
                    std::string& chCpp = side == 0 ? lhs : rhs;
                    chCpp = "std::string(1, " + chCpp + ")";
                }
                break;
            }
        }
        if (isBareCppStringLiteral(lhs) && isBareCppStringLiteral(rhs)) lhs = asCppStdString(lhs);
        return lhs + " " + op + " " + rhs;
    }

    // x in [a, b, c].
    //
    // The value is named once, which is the point of the form: written out by
    // hand as x == a || x == b, a call on the left runs once per value, and
    // something like io.read_line() in ["y", "yes"] would read two lines. A
    // lambda is how an expression gets a name without a statement to put it in;
    // it inlines away, so what is left is the same chain of comparisons.
    //
    // Operands go through emitCmpOperand, so == means here exactly what it
    // means in a comparison. A bare C++ string literal on the left is promoted
    // the way emitComparison promotes it: bound to const auto& it would be a
    // char array, and comparing one with == compares addresses.
    std::string emitIn(const AstNode& c,
                       const std::map<std::string, std::string>& varMap,
                       const std::map<std::string, bool>* varIsString,
                       const std::map<std::string, bool>* varIsFloat,
                       const std::map<std::string, bool>* varIsChar,
                       const std::map<std::string, bool>* varIsBool) {
        std::string lhs = emitCmpOperand(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        if (isBareCppStringLiteral(lhs)) lhs = asCppStdString(lhs);
        std::string out = "[&]() { const auto& __nexa_in = (" + lhs + "); return ";
        for (size_t k = 1; k < c.children.size(); k++) {
            if (k > 1) out += " || ";
            out += "__nexa_in == " +
                   emitCmpOperand(c.children[k], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        out += "; }()";
        return out;
    }

    // A value written where a condition goes.
    //
    // Nexa's truthiness rules are not written down anywhere else, so they are
    // here: text is true when it is not empty, a number when it is not zero, a
    // pointer when it is not null. That is the whole list, and it is decided
    // from the expression's Nexa type rather than from which node it happens
    // to be -- which is why this replaced a switch that had to name every node
    // type and silently answered "false" for the ones nobody had added yet.
    //
    // `if (a + b)`, `if (len(xs))`, `if (os.getenv("HOME"))`, `if (math.abs(x))`
    // and every gfx.key in every program were all that default. They compiled,
    // they ran, and the branch never happened.
    //
    // What has no reading as a condition is refused by name instead. A Result
    // is the long-standing one; a json value, a slice and a map are the same
    // mistake wearing different clothes, and each is one call away from the
    // thing the program meant.
    std::string emitCondValue(const AstNode& c, const std::map<std::string, std::string>& varMap,
                              const std::map<std::string, bool>* varIsString,
                              const std::map<std::string, bool>* varIsFloat,
                              const std::map<std::string, bool>* varIsChar,
                              const std::map<std::string, bool>* varIsBool) {
        const std::string t = inferExprNexaType(c);
        if (nexaIsResultType(t)) {
            throw std::runtime_error("Result is not a condition; use .ok()");
        }
        if (t == "json") {
            throw std::runtime_error("a json value is not a condition; use .ok(), .is_null() or a comparison");
        }
        if (t.size() >= 2 && t[0] == '[' && t[1] == ']') {
            throw std::runtime_error("a slice is not a condition; use len(x) > 0");
        }
        if (t.size() >= 4 && t.compare(0, 4, "map[") == 0) {
            throw std::runtime_error("a map is not a condition; use len(x) > 0");
        }
        std::string v = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        if (t == "string") return "!(" + v + ").empty()";
        return v;
    }

    std::string emitCond(const AstNode& c, const std::map<std::string, std::string>& varMap,
                         const std::map<std::string, bool>* varIsString = nullptr,
                         const std::map<std::string, bool>* varIsFloat = nullptr,
                         const std::map<std::string, bool>* varIsChar = nullptr,
                         const std::map<std::string, bool>* varIsBool = nullptr) {
        switch (c.type) {
            case AstNode::Type::CondIn:
                return emitIn(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondEq:
                return emitComparison(c, "==", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondNe:
                return emitComparison(c, "!=", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondLt:
                return emitComparison(c, "<", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondLe:
                return emitComparison(c, "<=", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondGt:
                return emitComparison(c, ">", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondGe:
                return emitComparison(c, ">=", varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::CondAnd: {
                std::string L = emitCond(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.children[0].type == AstNode::Type::CondOr) L = "(" + L + ")";
                std::string R = emitCond(c.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.children[1].type == AstNode::Type::CondOr) R = "(" + R + ")";
                return L + " && " + R;
            }
            case AstNode::Type::CondOr: {
                std::string L = emitCond(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.children[0].type == AstNode::Type::CondAnd) L = "(" + L + ")";
                std::string R = emitCond(c.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.children[1].type == AstNode::Type::CondAnd) R = "(" + R + ")";
                return L + " || " + R;
            }
            case AstNode::Type::CondNot:
                return "!(" + emitCond(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprTernary:
            case AstNode::Type::ExprTry:
            case AstNode::Type::ExprMatch:
                return emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprBoolLiteral:
                return c.value;
            case AstNode::Type::StrMethod:
                return emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprIntLiteral:
            case AstNode::Type::ExprFloatLiteral:
            case AstNode::Type::ExprCharLiteral:
            case AstNode::Type::ExprVarRef:
                // A bare name goes through the same rules as anything else:
                // a string variable in an `if` is "not empty" rather than a
                // C++ error about std::string, and a Result or a slice is
                // told what to use instead.
                return emitCondValue(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::FileExists: {
                return "__nexa_file_exists(" + emitFilePathCStr(c.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            }
            case AstNode::Type::FnCall:
            case AstNode::Type::ExprCall:
            case AstNode::Type::ExprLambda:
            case AstNode::Type::ExprStructLit:
            case AstNode::Type::ExprArrayIndex:
            case AstNode::Type::ExprSlice:
            case AstNode::Type::ExprMember:
            case AstNode::Type::JsonCall:
                return emitCondValue(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            // Every tcp.* call but recv is an int, and a handle or a byte count
            // is true exactly when it is not 0 -- so `if (tcp.connect(...))`
            // reads the way the failure value was chosen to read. recv is the
            // one that hands back bytes, and there "true" is "got some".
            case AstNode::Type::TcpCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return c.value == "recv" ? "!(" + call + ").empty()" : call;
            }
            // udp.* is the same int-or-bytes split: a handle or a count is true
            // when it is not 0, and the two calls that hand back text are true
            // when there is text.
            case AstNode::Type::UdpCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return (c.value == "recv" || c.value == "sender")
                    ? "!(" + call + ").empty()" : call;
            }
            case AstNode::Type::UpnpCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return c.value == "external_ip" ? "!(" + call + ").empty()" : call;
            }
            // gfx.* and gfx3d.* answer 1/0, a handle or a count, and any of
            // those is true when it is not zero. The few that answer text are
            // true when there is text, which is the rule tcp.recv already
            // follows two cases up.
            //
            // Without these, `if (gfx.key("w"))` fell through to the default
            // below and became `if (false)`: the whole input family of both
            // modules read as never-happening, silently, in a program that
            // compiled and ran.
            case AstNode::Type::UiCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.value == "textbox" || ((c.value == "theme" || c.value == "style") && c.children.empty())) return "!(" + call + ").empty()";
                return call;
            }
            case AstNode::Type::GfxCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                const std::string& m = c.value;
                if (m == "drop" || m == "typed" || m == "opendialog" || m == "openfile"
                        || (m == "title" && c.children.empty())) {
                    return "!(" + call + ").empty()";
                }
                return call;
            }
            case AstNode::Type::Gfx3dCall: {
                std::string call = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (c.value == "backend" || c.value == "typed") {
                    return "!(" + call + ").empty()";
                }
                return call;
            }
            case AstNode::Type::HttpCall:
            case AstNode::Type::ResultMake:
                throw std::runtime_error("Result is not a condition; use .ok()");
            default:
                // Everything else is a value, and a value is a condition by
                // the rules above -- not by whether anyone remembered to add
                // it to this switch.
                return emitCondValue(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
    }

    // A struct field's default value, emitted in struct scope (no locals). Used both as a
    // C++ default member initializer and in place of an omitted field in a struct literal.
    std::string emitStructFieldDefault(const AstNode& def, const std::string& /*fieldType*/) {
        std::map<std::string, std::string> noVars;
        std::map<std::string, bool> noFlags;
        return emitExpr(def, noVars, &noFlags, &noFlags, &noFlags, &noFlags);
    }

    std::string emitStructLiteral(const AstNode& e,
                                 const std::map<std::string, std::string>& varMap,
                                 const std::map<std::string, bool>* varIsString,
                                 const std::map<std::string, bool>* varIsFloat,
                                 const std::map<std::string, bool>* varIsChar,
                                 const std::map<std::string, bool>* varIsBool) {
        const std::string litName = structLitUseName(e);
        auto oit = structFieldOrder_.find(litName);
        if (oit == structFieldOrder_.end()) {
            throw std::runtime_error("Unknown struct type: " + litName);
        }
        std::map<std::string, const AstNode*> provided;
        for (size_t i = 0; i < e.paramNames.size(); i++) {
            if (i < e.children.size()) provided[e.paramNames[i]] = &e.children[i];
        }
        const auto& fields = structFields_[litName];
        for (const auto& kv : provided) {
            if (!fields.count(kv.first)) {
                NexaSuggest near(kv.first);
                for (const auto& f : fields) near.consider(f.first);
                throw std::runtime_error("Unknown field '" + kv.first + "'" + near.text() + " in " + litName);
            }
        }
        std::string s = nexaTypeToCpp("struct:" + litName) + "{";
        const std::vector<std::string>& order = oit->second;
        for (size_t i = 0; i < order.size(); i++) {
            if (i) s += ", ";
            auto pit = provided.find(order[i]);
            if (pit == provided.end()) {
                // Omitted: use the field's declared default if it has one, else zero-init.
                // (An explicit `{}` here would override the struct's default member
                // initializer, so a defaulted field must emit its default expression.)
                auto dit = structFieldDefaults_.find(litName);
                const AstNode* def = nullptr;
                if (dit != structFieldDefaults_.end()) {
                    auto fit = dit->second.find(order[i]);
                    if (fit != dit->second.end()) def = fit->second;
                }
                if (def) s += emitStructFieldDefault(*def, fields.count(order[i]) ? fields.at(order[i]) : std::string());
                else s += "{}";
            } else {
                s += emitExpr(*pit->second, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            }
        }
        s += "}";
        return s;
    }

    bool bareLambda_ = false;
    std::string emitLambdaExpr(const AstNode& e,
                              const std::map<std::string, std::string>& varMap,
                              const std::map<std::string, bool>* varIsString,
                              const std::map<std::string, bool>* varIsFloat,
                              const std::map<std::string, bool>* varIsChar,
                              const std::map<std::string, bool>* varIsBool) {
        // A closure in a global let has no locals around it to capture, and C++ refuses
        // a capture-default ([&]) at file scope; its body is still a function body.
        const bool atFileScope = emitAtFileScope_;
        // A literal handed straight to xs.find / any / all / filter / map is called right
        // there, so it stays a plain lambda: a std::function would stop it inlining.
        const bool bare = bareLambda_;
        bareLambda_ = false;
        struct FileScopeOff {
            bool& f; bool was;
            explicit FileScopeOff(bool& flag) : f(flag), was(flag) { f = false; }
            ~FileScopeOff() { f = was; }
        } fileScopeOff(emitAtFileScope_);
        std::string ty = fnTypeFromLambdaAst(e);
        std::vector<std::string> pts;
        std::string ret;
        if (!nexaSplitFnType(ty, pts, ret)) {
            throw std::runtime_error("Internal: invalid lambda type");
        }
        std::map<std::string, std::string> localMap = varMap;
        std::map<std::string, bool> localStr = varIsString ? *varIsString : std::map<std::string, bool>{};
        std::map<std::string, bool> localConst;
        std::map<std::string, bool> localFloat = varIsFloat ? *varIsFloat : std::map<std::string, bool>{};
        std::map<std::string, bool> localChar = varIsChar ? *varIsChar : std::map<std::string, bool>{};
        std::map<std::string, bool> localBool = varIsBool ? *varIsBool : std::map<std::string, bool>{};
        std::map<std::string, bool> localEnum;
        int varIdx = 10000;
        nexaDeclStack_.push_back({});
        varStructPush();
        std::string sig;
        for (size_t i = 0; i < e.paramNames.size(); i++) {
            if (i) sig += ", ";
            std::string nexaT = (i < pts.size()) ? pts[i] : "int";
            std::string pname = preserveNames_ ? preservedVarName(e.paramNames[i], localMap) : ("__nexa_lam_" + std::to_string(i));
            sig += nexaTypeToCpp(nexaT) + " " + pname;
            localMap[e.paramNames[i]] = pname;
            localStr[e.paramNames[i]] = (nexaT == "string");
            localFloat[e.paramNames[i]] = nexaIsFloatType(nexaT);
            localChar[e.paramNames[i]] = (nexaT == "char");
            localBool[e.paramNames[i]] = (nexaT == "bool");
            localEnum[e.paramNames[i]] = isEnumDeclType(nexaT);
            nexaDeclStack_.back()[e.paramNames[i]] = nexaT;
            if (isStructDeclType(nexaT)) {
                varStructDeclare(e.paramNames[i], structNameFromDecl(nexaT));
            }
        }
        bool hasValRet = false, hasVoidRet = false;
        stmtsClassifyReturns(e.children, hasValRet, hasVoidRet);
        bool voidFn = (ret == "void");
        EmitFnRet savedRet = emitFnRet_;
        emitFnRet_ = voidFn ? EmitFnRet::VoidFn : EmitFnRet::IntFn;
        std::string savedInferred = inferredIntFn_;
        inferredIntFn_ = (e.fnReturnType.empty() && hasValRet) ? std::string("a function literal") : std::string();
        const std::string savedTryRet = tryFnRet_, savedTryName = tryFnName_;
        const bool savedTryMain = tryInMain_;
        tryFnRet_ = ret; tryFnName_ = "a function literal"; tryInMain_ = false;
        const bool savedOnThread = errOnThread_;
        errOnThread_ = false;
        const std::string savedMainRet = mainRetType_;
        mainRetType_.clear();
        // An error in the literal leaves the literal (return {}), never for a catch of the
        // function around it: a goto cannot leave a lambda.
        std::vector<std::string> savedCatch;
        savedCatch.swap(errCatchLabels_);
        const bool ownErr = ownErrors_ && ownErrLambdas_.count(&e) > 0;
        // Handed to a slice function, NexaC writes the loop that calls it; kept or passed,
        // each call through a value is tested (fnValuesThrow_). Anything else: C++'s.
        if (ownErr && (bare ? atFileScope : !fnValuesThrow_)) ownErrorsReject_ = true;
        std::ostringstream body;
        emitBlockStatements(body, e.children, localMap, varIdx, localStr, localConst, localFloat,
                            localChar, localBool, localEnum);
        emitImplicitFnTail(body, e, hasValRet);
        errCatchLabels_.swap(savedCatch);
        emitFnRet_ = savedRet;
        inferredIntFn_ = savedInferred;
        tryFnRet_ = savedTryRet; tryFnName_ = savedTryName; tryInMain_ = savedTryMain;
        errOnThread_ = savedOnThread;
        mainRetType_ = savedMainRet;
        varStructPop();
        nexaDeclStack_.pop_back();
        // Its body is a function body for the error tests in it (the scanner's 'M').
        const std::string lam = std::string(atFileScope ? "[](" : "[&](") + sig + ") -> " + nexaTypeToCpp(ret) +
                                (ownErr ? " /*__nexa_fnbody*/{\n" : " {\n") + body.str() + "}";
        if (ownErr && bare) return ownErrGuard(lam);
        return bare ? lam : nexaTypeToCpp(ty) + "(" + lam + ")";
    }

    // C++ precedence tier of a Nexa binary node, higher binds tighter.
    // -1 means "not a plain binary operator", so nothing flattens through it.
    static int cppBinaryPrec(AstNode::Type t) {
        switch (t) {
            case AstNode::Type::ExprMul:
            case AstNode::Type::ExprDiv:
            case AstNode::Type::ExprMod:    return 5;
            case AstNode::Type::ExprAdd:
            case AstNode::Type::ExprSub:    return 4;
            case AstNode::Type::ExprShl:
            case AstNode::Type::ExprShr:    return 3;
            case AstNode::Type::ExprBitAnd: return 2;
            case AstNode::Type::ExprBitXor: return 1;
            case AstNode::Type::ExprBitOr:  return 0;
            default:                        return -1;
        }
    }

    static const char* cppBinaryOp(AstNode::Type t) {
        switch (t) {
            case AstNode::Type::ExprMul:    return " * ";
            case AstNode::Type::ExprDiv:    return " / ";
            case AstNode::Type::ExprMod:    return " % ";
            case AstNode::Type::ExprAdd:    return " + ";
            case AstNode::Type::ExprSub:    return " - ";
            case AstNode::Type::ExprShl:    return " << ";
            case AstNode::Type::ExprShr:    return " >> ";
            case AstNode::Type::ExprBitAnd: return " & ";
            case AstNode::Type::ExprBitXor: return " ^ ";
            case AstNode::Type::ExprBitOr:  return " | ";
            default:                        return " ? ";
        }
    }

    // Emit a binary node as a bare `lhs op rhs`, with no parens of its own.
    //
    // Every one of these operators is left-associative in C++, so a left child
    // in the same precedence tier parses identically with or without its
    // parens: `a - b + c` is `(a - b) + c`. Emitting the parens anyway costs
    // one bracket-nesting level per term, and clang stops at 256 — a flat,
    // perfectly valid 300-term sum used to fail to build.
    //
    // Only a *same-tier* left child flattens. That is deliberately narrower
    // than "C++ would parse it the same": it keeps every paren that guards a
    // grouping C++ reads differently from Nexa (comparison and equality bind
    // looser here than `&`), and it stays clear of the mixed-operator shapes
    // compilers warn about — `a & b | c` (-Wparentheses), `a + b << c`
    // (-Wshift-op-parentheses). The right child keeps its parens, which is
    // what makes `a - (b - c)` survive.
    std::string emitBinaryChain(const AstNode& e, const std::map<std::string, std::string>& varMap,
        const std::map<std::string, bool>* varIsString,
        const std::map<std::string, bool>* varIsFloat,
        const std::map<std::string, bool>* varIsChar,
        const std::map<std::string, bool>* varIsBool) {
        static const std::map<std::string, bool> kEmptyTypeMap;
        const std::map<std::string, bool>& vIsStr = varIsString ? *varIsString : kEmptyTypeMap;
        const AstNode& l = e.children[0];
        std::string out = emitsPlainBinaryOp(l, vIsStr) && cppBinaryPrec(l.type) == cppBinaryPrec(e.type)
            ? emitBinaryChain(l, varMap, varIsString, varIsFloat, varIsChar, varIsBool)
            : emitExpr(l, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        out += cppBinaryOp(e.type);
        out += emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        return out;
    }

    // True when this node's C++ is literally `lhs op rhs`, which is the only
    // shape emitBinaryChain may flatten. Two binary nodes are not: `+` over
    // strings folds into a concat, and `^` with a string on the left becomes a
    // per-character lambda.
    bool emitsPlainBinaryOp(const AstNode& e, const std::map<std::string, bool>& varIsString) const {
        if (cppBinaryPrec(e.type) < 0 || e.children.size() < 2) return false;
        if (e.type == AstNode::Type::ExprAdd) return !exprIsString(e, varIsString);
        if (e.type == AstNode::Type::ExprBitXor) return !exprIsString(e.children[0], varIsString);
        return true;
    }

    std::string emitExpr(const AstNode& e, const std::map<std::string, std::string>& varMap,
        const std::map<std::string, bool>* varIsString = nullptr,
        const std::map<std::string, bool>* varIsFloat = nullptr,
        const std::map<std::string, bool>* varIsChar = nullptr,
        const std::map<std::string, bool>* varIsBool = nullptr) {
        static const std::map<std::string, bool> kEmptyTypeMap;
        const std::map<std::string, bool>& vIsStr = varIsString ? *varIsString : kEmptyTypeMap;
        switch (e.type) {
            case AstNode::Type::ExprIntLiteral:
                return emitIntLiteral(e.value);
            case AstNode::Type::ExprFloatLiteral:
                return e.value;
            case AstNode::Type::ExprCharLiteral: {
                if (e.value.empty()) return "'\\0'";
                unsigned char c = static_cast<unsigned char>(e.value[0]);
                if (c == '\'') return "'\\''";
                if (c == '\\') return "'\\\\'";
                if (c == '\n') return "'\\n'";
                if (c == '\t') return "'\\t'";
                if (c == '\r') return "'\\r'";
                if (c < 32 || c >= 127) {
                    char buf[16];
                    snprintf(buf, sizeof(buf), "'\\x%02X'", c);
                    return std::string(buf);
                }
                return "'" + std::string(1, c) + "'";
            }
            case AstNode::Type::ExprBoolLiteral:
                return e.value;
            case AstNode::Type::ExprStringLiteral:
                // C++ string literal (decays to const char*); avoids heap alloc vs std::string("...").
                // String concat must not produce const char* + const char* — see emitConcatOperand folds.
                return emitCppStringValue(e.value);
            case AstNode::Type::OsGetenv: {
                if (!e.children.empty()) {
                    return "([](const std::string& __n){ const char* __p = getenv(__n.c_str()); return __p ? std::string(__p) : std::string(); })(" +
                           emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                }
                std::string s = "([]{ const char* __p = getenv(\"" + escapeString(e.value) + "\"); return __p ? std::string(__p) : std::string(\"\"); }())";
                return s;
            }
            case AstNode::Type::OsExec: {
                std::string cmd = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (exprIsString(e.children[0], *varIsString)) {
                    return "__nexa_os_exec(" + cmd + ")";
                }
                return "__nexa_os_exec(" + emitConcatOperand(e.children[0], varMap, *varIsString, *varIsFloat, *varIsChar, *varIsBool) + ")";
            }
            case AstNode::Type::OsSpawn:
                return emitOsSpawnCall(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::OsWait:
                return "__nexa_os_wait(" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsKill:
                return "__nexa_os_kill(" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::DllLoad:
                return "__nexa_dll_load(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsInjectDll: {
                std::string pid = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string path = emitOsStringArg(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "__nexa_os_inject_dll(" + pid + ", " + path + ")";
            }
            case AstNode::Type::OsInject: {
                std::string proc = emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string dll = emitOsStringArg(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "__nexa_os_inject(" + proc + ", " + dll + ")";
            }
            case AstNode::Type::OsAllocConsole:
                return "__nexa_os_alloc_console()";
            case AstNode::Type::OsTempDir:
                return "__nexa_os_tempdir()";
            case AstNode::Type::OsArch:
                return "__nexa_os_arch()";
            case AstNode::Type::OsCpuCount:
                return "__nexa_os_cpu_count()";
            case AstNode::Type::OsWhich:
                return "__nexa_os_which(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsExecutable:
                return "__nexa_os_executable()";
            case AstNode::Type::OsCwd:
                return "__nexa_os_cwd()";
            case AstNode::Type::OsInfo:
                return "__nexa_os_" + e.value + "()";
            case AstNode::Type::OsChdir:
                return "__nexa_os_chdir(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsPlatform:
                return "__nexa_os_platform()";
            case AstNode::Type::OsGrepKeys:
                return "__nexa_os_grepkeys()";
            case AstNode::Type::OsKeyPressed:
                return "__nexa_os_keypressed()";
            case AstNode::Type::OsGetProcessId:
                if (!e.children.empty()) {
                    std::string nameExpr = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "__nexa_os_getprocessid_by_name(" + nameExpr + ")";
                }
                return "__nexa_os_getprocessid()";
            case AstNode::Type::OsExeDir:
                return "__nexa_exe_dir()";
            case AstNode::Type::OsHostname:
                return "__nexa_os_hostname()";
            case AstNode::Type::OsLocalIp:
                return "__nexa_os_local_ip()";
            case AstNode::Type::UpnpCall: {
                if (e.value == "external_ip") return "__nexa_upnp_external_ip()";
                const std::string port = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                const std::string proto = e.children.size() > 1
                    ? emitOsStringArg(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool)
                    : std::string("std::string(\"TCP\")");
                return std::string(e.value == "forward" ? "__nexa_upnp_forward(" : "__nexa_upnp_remove(") +
                       port + ", " + proto + ")";
            }
            case AstNode::Type::OsUsername:
                return "__nexa_os_username()";
            case AstNode::Type::OsHome:
                return "__nexa_os_home()";
            case AstNode::Type::OsGetVolume:
                return "__nexa_os_get_volume()";
            case AstNode::Type::OsGetBrightness:
                return "__nexa_os_get_brightness()";
            case AstNode::Type::OsClipGet:
                return "__nexa_os_clip_get()";
            case AstNode::Type::OsLoad:
                return "__nexa_os_load(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsSave:
                return "__nexa_os_save(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ", " +
                    emitOsStringArg(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::OsPlay:
                return "__nexa_os_play(" + emitOsStringArg(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::IoReadln: {
                return "__nexa_io_readln()";
            }
            case AstNode::Type::IoEof: {
                return "__nexa_io_eof()";
            }
            case AstNode::Type::IoGetline: {
                std::string src = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (e.children.size() >= 2) {
                    bool argIsString = exprIsString(e.children[1], vIsStr);
                    std::string arg2 = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    if (argIsString) {
                        return "__nexa_io_getline_by_key(" + src + ", " + arg2 + ")";
                    }
                    return "__nexa_io_getline(" + src + ", " + arg2 + ")";
                }
                return "__nexa_io_getline(" + src + ", 1)";
            }
            case AstNode::Type::IoToInt: {
                {
                    // Text in, number out: a number handed in has nothing to parse,
                    // and used to reach the C++ compiler as a call it could not match.
                    // A bare variable is judged by what it was emitted as: an
                    // untyped `let x;` later given a line of text is a string,
                    // whatever its declaration alone would say.
                    const AstNode& arg = e.children[0];
                    bool sure = true;
                    if (arg.type == AstNode::Type::ExprVarRef) {
                        auto it = varIsString ? varIsString->find(arg.value) : std::map<std::string, bool>::const_iterator();
                        sure = varIsString && it != varIsString->end() && !it->second;
                    }
                    const std::string at = inferExprNexaType(arg);
                    if (sure && !at.empty() && at != "string") {
                        const std::string name = "io." + (e.value.empty() ? std::string("to_int") : e.value);
                        std::string msg = name + "(s) takes text, not " +
                            (at == "int" || at == "float" ? "a" + std::string(at == "int" ? "n " : " ") + at : at) +
                            "; to turn a value into text first, use \"\" + value";
                        if (e.line) msg += " at line " + std::to_string(e.line);
                        throw std::runtime_error(msg);
                    }
                }
                std::string s = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (e.value == "to_float") return "__nexa_to_float(" + s + ")";
                if (e.value == "parse_int") return "__nexa_parse_int(" + s + ")";
                if (e.value == "parse_long") return "__nexa_parse_long(" + s + ")";
                if (e.value == "parse_float") return "__nexa_parse_float(" + s + ")";
                return "__nexa_to_int(" + s + ")";
            }
            case AstNode::Type::FileRead: {
                return "__nexa_file_read(" + emitFilePathCStr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            }
            case AstNode::Type::FileWrite:
            case AstNode::Type::FileAppend: {
                static const std::map<std::string, bool> emptyFlags;
                return emitFileWriteOrAppendExpr(e, varMap,
                                                 varIsString ? *varIsString : emptyFlags,
                                                 varIsFloat ? *varIsFloat : emptyFlags,
                                                 varIsChar ? *varIsChar : emptyFlags,
                                                 varIsBool ? *varIsBool : emptyFlags,
                                                 e.type == AstNode::Type::FileAppend ? 1 : 0);
            }
            case AstNode::Type::FileExists: {
                return "(__nexa_file_exists(" + emitFilePathCStr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + "))";
            }
            case AstNode::Type::FileMkdir: {
                return "__nexa_file_mkdir(" + emitFilePathCStr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            }
            case AstNode::Type::FileCall: {
                const std::string& fn = e.value;
                if (fn == "cwd") return "__nexa_file_cwd()";
                std::string a0 = e.children.empty() ? "" : emitFilePathCStr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (fn == "remove") return "__nexa_file_remove(" + a0 + ")";
                if (fn == "remove_all") return "__nexa_file_remove_all(" + a0 + ")";
                if (fn == "list") return "__nexa_file_list(" + a0 + ")";
                if (fn == "isdir") return "__nexa_file_isdir(" + a0 + ")";
                if (fn == "isfile") return "__nexa_file_isfile(" + a0 + ")";
                if (fn == "size") return "__nexa_file_size64(" + a0 + ")";
                if (fn == "modified") return "__nexa_file_modified(" + a0 + ")";
                if (fn == "stem") return "__nexa_file_stem(" + a0 + ")";
                if (fn == "lines") return "__nexa_file_lines(" + a0 + ")";
                if (fn == "walk") return "__nexa_file_walk(" + a0 + ")";
                if (fn == "chdir") return "__nexa_file_chdir(" + a0 + ")";
                if (fn == "abspath") return "__nexa_file_abspath(" + a0 + ")";
                if (fn == "dirname") return "__nexa_file_dirname(" + a0 + ")";
                if (fn == "basename") return "__nexa_file_basename(" + a0 + ")";
                if (fn == "extension") return "__nexa_file_extension(" + a0 + ")";
                if (fn == "write_at") {
                    std::string data = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string off = emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "__nexa_file_write_at(" + a0 + ", " + asCppStdString(data) + ", (long long)(" + off + "))";
                }
                if (fn == "rename" || fn == "copy" || fn == "join") {
                    std::string a1 = emitFilePathCStr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    if (fn == "rename") return "__nexa_file_rename(" + a0 + ", " + a1 + ")";
                    if (fn == "copy") return "__nexa_file_copy(" + a0 + ", " + a1 + ")";
                    return "__nexa_file_join(" + a0 + ", " + a1 + ")";
                }
                throw std::runtime_error("Internal: unknown file method '" + fn + "'");
            }
            case AstNode::Type::ExprLen: {
                if (e.children[0].type == AstNode::Type::ExprStringLiteral) {
                    return std::to_string(e.children[0].value.size());  // len("abc") is a constant
                }
                std::string s = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "(int)((" + asCppStdString(s) + ").size())";
            }
            case AstNode::Type::ExprTrim: {
                std::string w = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (e.children.size() >= 2) {
                    std::string p = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "([](const std::string& __w, const std::string& __p){ auto __nst = [](const std::string& __t)->std::string { size_t __a = __t.find_first_not_of(\" \\t\\n\\r\\f\\v\"); if (__a == std::string::npos) return std::string(); size_t __b = __t.find_last_not_of(\" \\t\\n\\r\\f\\v\"); return __t.substr(__a, __b - __a + 1); }; std::string __s = __nst(__w); if (!__p.empty() && __s.size() >= __p.size() && __s.compare(0, __p.size(), __p) == 0) return __nst(__s.substr(__p.size())); return __s; })(" + w + ", " + p + ")";
                }
                return useStr("trim") + "(" + w + ")";
            }
            case AstNode::Type::RandomInt: {
                std::string minExpr = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string maxExpr = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "__nexa_random_int(" + minExpr + ", " + maxExpr + ")";
            }
            case AstNode::Type::RandomCall: {
                const std::string& fn = e.value;
                auto arg = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                if (fn == "float") {
                    if (e.children.size() < 2) return std::string("__nexa_random_float()");
                    return "__nexa_random_float(static_cast<double>(" + arg(0) + "), static_cast<double>(" + arg(1) + "))";
                }
                if (fn == "bool") return std::string("__nexa_random_bool()");
                if (fn == "chance") return "__nexa_random_chance(static_cast<double>(" + arg(0) + "))";
                if (fn == "shuffle") return "__nexa_random_shuffle(" + arg(0) + ")";
                // "index": where random.choice(list) looks
                return "__nexa_random_index(std::size(" + arg(0) + "))";
            }
            case AstNode::Type::MathCall: {
                const std::string& fn = e.value;
                if (fn == "pi") return "3.14159265358979323846";
                if (fn == "e") return "2.71828182845904523536";
                if (fn == "tau") return "6.28318530717958647692";
                if (fn == "inf") return "__builtin_inf()";
                std::string a0 = e.children.empty() ? "" : emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string da0 = "static_cast<double>(" + a0 + ")";
                if (fn == "abs") return "std::abs(" + da0 + ")";
                if (fn == "min" || fn == "max") {
                    std::string a1 = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    // Explicit template argument keeps both operands double (avoids deduction failure on mixed int/float).
                    return "std::" + fn + "<double>(" + da0 + ", static_cast<double>(" + a1 + "))";
                }
                if (fn == "pow") {
                    std::string a1 = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "std::pow(" + da0 + ", static_cast<double>(" + a1 + "))";
                }
                if (fn == "atan2" || fn == "hypot" || fn == "mod") {
                    std::string a1 = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "std::" + std::string(fn == "mod" ? "fmod" : fn) + "(" + da0 + ", static_cast<double>(" + a1 + "))";
                }
                if (fn == "clamp" || fn == "lerp") {
                    std::string a1 = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string a2 = emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    // A lambda, so each argument is evaluated once.
                    const char* body = fn == "clamp" ? "return __x < __a ? __a : (__x > __b ? __b : __x);"
                                                     : "return __x + (__a - __x) * __b;";
                    return std::string("([](double __x, double __a, double __b) { ") + body + " })(" + da0 +
                           ", static_cast<double>(" + a1 + "), static_cast<double>(" + a2 + "))";
                }
                if (fn == "sign") return "([](double __x) { return static_cast<double>((__x > 0) - (__x < 0)); })(" + da0 + ")";
                if (fn == "deg") return "(" + da0 + " * 57.29577951308232087680)";
                if (fn == "rad") return "(" + da0 + " * 0.01745329251994329577)";
                // sqrt, floor, ceil, round, trunc, sin, cos, tan, asin, acos, atan, sinh, cosh, tanh,
                // log, log2, log10, exp, cbrt
                return "std::" + fn + "(" + da0 + ")";
            }
            case AstNode::Type::PhysicsCall: {
                const std::string& fn = e.value;
                auto num = [&](size_t i) {
                    return "static_cast<double>(" + emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                };
                auto id = [&](size_t i) {
                    return "(int)(" + emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                };
                if (fn == "overlap_spheres")
                    return "__nexa_phys_overlap_spheres(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ")";
                if (fn == "overlap_boxes")
                    return "__nexa_phys_overlap_boxes(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ", " + num(10) + ", " + num(11) + ")";
                if (fn == "overlap_sphere_box")
                    return "__nexa_phys_overlap_sphere_box(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ")";
                if (fn == "overlap_sphere_capsule")
                    return "__nexa_phys_overlap_sphere_capsule(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ", " + num(10) + ")";
                if (fn == "ray_sphere")
                    return "__nexa_phys_ray_sphere(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ")";
                if (fn == "ray_box")
                    return "__nexa_phys_ray_box(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ", " + num(10) + ", " + num(11) + ")";
                if (fn == "ray_capsule")
                    return "__nexa_phys_ray_capsule(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ", " + num(10) + ", " + num(11) + ", " + num(12) + ")";
                if (fn == "hx") return "__nexa_phys_hitx()";
                if (fn == "hy") return "__nexa_phys_hity()";
                if (fn == "hz") return "__nexa_phys_hitz()";
                if (fn == "nx") return "__nexa_phys_hitnx()";
                if (fn == "ny") return "__nexa_phys_hitny()";
                if (fn == "nz") return "__nexa_phys_hitnz()";
                if (fn == "sphere") return "__nexa_phys_sphere(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ")";
                if (fn == "box") return "__nexa_phys_box(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ")";
                if (fn == "capsule") return "__nexa_phys_capsule(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ")";
                if (fn == "mesh") return "__nexa_phys_mesh(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ")";
                if (fn == "ray_mesh") return "__nexa_phys_ray_mesh(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ", " + num(8) + ", " + num(9) + ", " + num(10) + ")";
                if (fn == "cloth") return "__nexa_phys_cloth(" + num(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ", " + num(4) + ", " + num(5) + ", " + num(6) + ", " + num(7) + ")";
                if (fn == "pin") return "__nexa_phys_cloth_pin(" + id(0) + ", " + num(1) + ", " + num(2) + ", 1)";
                if (fn == "unpin") return "__nexa_phys_cloth_pin(" + id(0) + ", " + num(1) + ", " + num(2) + ", 0)";
                if (fn == "wind") return "__nexa_phys_wind(" + num(0) + ", " + num(1) + ", " + num(2) + ")";
                if (fn == "cx") return "__nexa_phys_cloth_at(" + id(0) + ", " + num(1) + ", " + num(2) + ", 0)";
                if (fn == "cy") return "__nexa_phys_cloth_at(" + id(0) + ", " + num(1) + ", " + num(2) + ", 1)";
                if (fn == "cz") return "__nexa_phys_cloth_at(" + id(0) + ", " + num(1) + ", " + num(2) + ", 2)";
                if (fn == "squishy") return "__nexa_phys_squishy(" + num(0) + ")";
                if (fn == "soft") return "__nexa_phys_soft(" + id(0) + ", " + num(1) + ")";
                if (fn == "squash") return "__nexa_phys_squash(" + id(0) + ")";
                if (fn == "snx") return "__nexa_phys_sn(" + id(0) + ", 0)";
                if (fn == "sny") return "__nexa_phys_sn(" + id(0) + ", 1)";
                if (fn == "snz") return "__nexa_phys_sn(" + id(0) + ", 2)";
                if (fn == "mass") return "__nexa_phys_mass(" + id(0) + ", " + num(1) + ")";
                if (fn == "bounce") return "__nexa_phys_bounce(" + id(0) + ", " + num(1) + ")";
                if (fn == "velocity") return "__nexa_phys_velocity(" + id(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ")";
                if (fn == "set") return "__nexa_phys_set(" + id(0) + ", " + num(1) + ", " + num(2) + ", " + num(3) + ")";
                if (fn == "remove") return "__nexa_phys_remove(" + id(0) + ")";
                if (fn == "gravity") return "__nexa_phys_gravity(" + num(0) + ", " + num(1) + ", " + num(2) + ")";
                if (fn == "step") return "__nexa_phys_step(" + num(0) + ")";
                int which = 0;
                if (fn == "y") which = 1;
                else if (fn == "z") which = 2;
                else if (fn == "vx") which = 3;
                else if (fn == "vy") which = 4;
                else if (fn == "vz") which = 5;
                else if (fn == "x1") which = 6;
                else if (fn == "y1") which = 7;
                else if (fn == "z1") which = 8;
                else if (fn == "x2") which = 9;
                else if (fn == "y2") which = 10;
                else if (fn == "z2") which = 11;
                return "__nexa_phys_coord(" + id(0) + ", " + std::to_string(which) + ")";
            }
            case AstNode::Type::CryptoCall: {
                const std::string& fn = e.value;
                if (fn == "xor") {
                    std::string data = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::map<std::string, bool> emptyStr;
                    const auto& vIsStr = varIsString ? *varIsString : emptyStr;
                    if (e.children.size() == 2 && exprIsString(e.children[1], vIsStr)) {
                        std::string key = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                        return "__nexa_crypto_xor_key(" + data + ", " + key + ")";
                    }
                    std::string keys = "std::vector<int>{";
                    for (size_t i = 1; i < e.children.size(); ++i) {
                        if (i > 1) keys += ", ";
                        keys += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    }
                    keys += "}";
                    return "__nexa_crypto_xor(" + data + ", " + keys + ")";
                }
                if (fn == "hex_encode" || fn == "hex_decode") {
                    if (!e.children.empty()) {
                        if (auto folded = tryFoldCryptoHex(fn, e.children[0], varIsString)) {
                            return emitCppStringValue(*folded);
                        }
                    }
                    std::map<std::string, bool> emptyM;
                    const auto& vs = varIsString ? *varIsString : emptyM;
                    const auto& vf = varIsFloat ? *varIsFloat : emptyM;
                    const auto& vc = varIsChar ? *varIsChar : emptyM;
                    const auto& vb = varIsBool ? *varIsBool : emptyM;
                    std::string a0 = emitConcatOperand(e.children[0], varMap, vs, vf, vc, vb);
                    return "__nexa_crypto_" + fn + "(" + a0 + ")";
                }
                if (fn == "sha256" || fn == "sha1" || fn == "base64_encode" || fn == "base64_decode") {
                    std::map<std::string, bool> emptyM;
                    const auto& vs = varIsString ? *varIsString : emptyM;
                    const auto& vf = varIsFloat ? *varIsFloat : emptyM;
                    const auto& vc = varIsChar ? *varIsChar : emptyM;
                    const auto& vb = varIsBool ? *varIsBool : emptyM;
                    std::string a0 = emitConcatOperand(e.children[0], varMap, vs, vf, vc, vb);
                    return "__nexa_crypto_" + fn + "(" + a0 + ")";
                }
                if (fn == "random_bytes") {
                    std::string n = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "__nexa_crypto_random_bytes(" + n + ")";
                }
                if (fn == "hmac_sha256") {
                    std::map<std::string, bool> emptyM;
                    const auto& vs = varIsString ? *varIsString : emptyM;
                    const auto& vf = varIsFloat ? *varIsFloat : emptyM;
                    const auto& vc = varIsChar ? *varIsChar : emptyM;
                    const auto& vb = varIsBool ? *varIsBool : emptyM;
                    std::string key = emitConcatOperand(e.children[0], varMap, vs, vf, vc, vb);
                    std::string data = emitConcatOperand(e.children[1], varMap, vs, vf, vc, vb);
                    return "__nexa_crypto_hmac_sha256(" + key + ", " + data + ")";
                }
                throw std::runtime_error("Internal: unknown crypto method '" + fn + "'");
            }
            case AstNode::Type::TermCall: {
                const std::string& fn = e.value;
                auto s = [&](size_t i) {
                    std::map<std::string, bool> em;
                    const auto& vs = varIsString ? *varIsString : em;
                    const auto& vf = varIsFloat ? *varIsFloat : em;
                    const auto& vc = varIsChar ? *varIsChar : em;
                    const auto& vb = varIsBool ? *varIsBool : em;
                    return emitConcatOperand(e.children[i], varMap, vs, vf, vc, vb);
                };
                auto n = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                if (fn == "color") return "__nexa_term_color(" + s(0) + ", " + s(1) + ", 0)";
                if (fn == "bg") return "__nexa_term_color(" + s(0) + ", " + s(1) + ", 1)";
                if (fn == "bold") return "__nexa_term_attr(" + s(0) + ", \"1\", \"22\")";
                if (fn == "dim") return "__nexa_term_attr(" + s(0) + ", \"2\", \"22\")";
                if (fn == "italic") return "__nexa_term_attr(" + s(0) + ", \"3\", \"23\")";
                if (fn == "underline") return "__nexa_term_attr(" + s(0) + ", \"4\", \"24\")";
                if (fn == "reverse") return "__nexa_term_attr(" + s(0) + ", \"7\", \"27\")";
                if (fn == "getkey") return std::string("__nexa_term_getkey()");
                if (fn == "key_available") return std::string("__nexa_term_key_available()");
                if (fn == "width") return std::string("__nexa_term_width()");
                if (fn == "height") return std::string("__nexa_term_height()");
                if (fn == "clear") return std::string("(__nexa_term_clear(), 0)");
                if (fn == "clear_line") return std::string("(__nexa_term_clear_line(), 0)");
                if (fn == "clear_eol") return std::string("(__nexa_term_eol(), 0)");
                if (fn == "progress") return "(__nexa_term_progress(" + n(0) + ", " + n(1) + ", " +
                       (e.children.size() > 2 ? n(2) : std::string("-1")) + "), 0)";
                if (fn == "spinner") return "(__nexa_term_spinner(" + n(0) + ", " +
                       (e.children.size() > 1 ? s(1) : std::string("std::string()")) + "), 0)";
                if (fn == "home") return std::string("(__nexa_term_home(), 0)");
                if (fn == "hide_cursor") return std::string("(__nexa_term_cursor(0), 0)");
                if (fn == "show_cursor") return std::string("(__nexa_term_cursor(1), 0)");
                if (fn == "cursor") return "(__nexa_term_cursor(" + n(0) + "), 0)";
                if (fn == "move") return "(__nexa_term_move(" + n(0) + ", " + n(1) + "), 0)";
                if (fn == "alt_screen") return "(__nexa_term_alt(" + n(0) + "), 0)";
                if (fn == "raw") return "(__nexa_term_raw(" + n(0) + "), 0)";
                if (e.children.empty() && termFlagConst(fn)) return "__nexa_tf_" + fn;
                if (fn == "c_iflag") return std::string("__nexa_term_get_flag(0)");
                if (fn == "c_oflag") return std::string("__nexa_term_get_flag(1)");
                if (fn == "c_cflag") return std::string("__nexa_term_get_flag(2)");
                if (fn == "c_lflag") return std::string("__nexa_term_get_flag(3)");
                if (fn == "set_c_iflag") return "__nexa_term_set_flag(0, " + n(0) + ")";
                if (fn == "set_c_oflag") return "__nexa_term_set_flag(1, " + n(0) + ")";
                if (fn == "set_c_cflag") return "__nexa_term_set_flag(2, " + n(0) + ")";
                if (fn == "set_c_lflag") return "__nexa_term_set_flag(3, " + n(0) + ")";
                if (fn == "c_cc") return "__nexa_term_get_cc(" + n(0) + ")";
                if (fn == "set_c_cc") return "__nexa_term_set_cc(" + n(0) + ", " + n(1) + ")";
                if (fn == "restore") return std::string("__nexa_term_restore()");
                throw std::runtime_error("Internal: unknown term method '" + fn + "'");
            }
            case AstNode::Type::HttpCall: {
                const std::string& fn = e.value;
                auto arg = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                // The optional trailing []string of raw header lines; absent
                // means an empty one, which every backend treats as "none".
                auto headers = [&](size_t i) {
                    return e.children.size() > i ? arg(i) : std::string("std::vector<std::string>()");
                };
                if (fn == "request") {
                    return "__nexa_http_request(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ", " +
                        headers(3) + ")";
                }
                // The server half. http.localhost() with no port asks the OS
                // for a free one, which is port 0 on the wire.
                if (fn == "localhost") {
                    return "__nexa_http_localhost(" + (e.children.empty() ? std::string("0") : arg(0)) + ")";
                }
                if (fn == "accept") return "__nexa_http_accept(" + arg(0) + ")";
                if (fn == "close") return "__nexa_http_close(" + arg(0) + ")";
                if (fn == "raw") return "__nexa_http_raw(" + arg(0) + ", " + arg(1) + ")";
                if (fn == "reply") {
                    return "__nexa_http_reply(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ", " +
                        headers(3) + ")";
                }
                std::string verb;
                for (size_t i = 0; i < fn.size(); i++) verb += (char)std::toupper((unsigned char)fn[i]);
                bool sendsBody = (fn == "post" || fn == "put" || fn == "patch");
                if (!sendsBody && fn != "get" && fn != "delete") {
                    throw std::runtime_error("Internal: unknown http method '" + fn + "'");
                }
                std::string body = sendsBody ? arg(1) : std::string("std::string()");
                return "__nexa_http_simple(\"" + verb + "\", " + arg(0) + ", " + body + ", " +
                    headers(sendsBody ? 2 : 1) + ")";
            }
            case AstNode::Type::TcpCall: {
                const std::string& fn = e.value;
                auto arg = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                if (fn == "connect" && e.children.size() > 2)
                    return "__nexa_tcp_connect_ms(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ")";
                if (fn == "connect") return "__nexa_tcp_connect(" + arg(0) + ", " + arg(1) + ")";
                if (fn == "timeout") return "__nexa_tcp_timeout(" + arg(0) + ", " + arg(1) + ")";
                if (fn == "listen") return "__nexa_tcp_listen(" + arg(0) + ")";
                if (fn == "accept") return "__nexa_tcp_accept(" + arg(0) + ")";
                if (fn == "send") return "__nexa_tcp_send(" + arg(0) + ", " + arg(1) + ")";
                // tcp.recv(h) with no cap: 64K, which is a whole TCP window and
                // more than one read ever returns in practice.
                if (fn == "recv") {
                    return "__nexa_tcp_recv(" + arg(0) + ", " +
                        (e.children.size() > 1 ? arg(1) : std::string("65536")) + ")";
                }
                if (fn == "port") return "__nexa_tcp_port(" + arg(0) + ")";
                if (fn == "close") return "__nexa_tcp_close(" + arg(0) + ")";
                throw std::runtime_error("Internal: unknown tcp method '" + fn + "'");
            }
            case AstNode::Type::UdpCall: {
                const std::string& fn = e.value;
                auto arg = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                if (fn == "open") return "__nexa_udp_open(" + arg(0) + ")";
                if (fn == "port") return "__nexa_udp_port(" + arg(0) + ")";
                if (fn == "send") {
                    return "__nexa_udp_send(" + arg(0) + ", " + arg(1) + ", " + arg(2) + ", " + arg(3) + ")";
                }
                // udp.recv(h) with no cap: 64K, which is past the largest
                // datagram IPv4 can carry, so nothing arrives truncated.
                if (fn == "recv") {
                    return "__nexa_udp_recv(" + arg(0) + ", " +
                        (e.children.size() > 1 ? arg(1) : std::string("65536")) + ")";
                }
                if (fn == "sender") return "__nexa_udp_sender(" + arg(0) + ")";
                if (fn == "sender_port") return "__nexa_udp_sender_port(" + arg(0) + ")";
                if (fn == "close") return "__nexa_udp_close(" + arg(0) + ")";
                throw std::runtime_error("Internal: unknown udp method '" + fn + "'");
            }
            case AstNode::Type::ResultMake: {
                if (e.value == "err") {
                    if (e.children.empty()) throw std::runtime_error("err(...) requires an error message");
                    std::string msg = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string mt = inferExprNexaType(e.children[0]);
                    if (mt != "string") {
                        if (mt == "char" || mt == "unsigned char") {
                            msg = "std::string(1, static_cast<char>(" + msg + "))";
                        } else if (mt == "bool") {
                            msg = "((" + msg + ") ? std::string(\"true\") : std::string(\"false\"))";
                        } else if (nexaIsFloatType(mt)) {
                            msg = "__nexa_f2s(" + msg + ")";
                        } else {
                            msg = "std::to_string(" + msg + ")";
                        }
                    }
                    return "__nexa_result_err(" + msg + ")";
                }
                if (e.children.empty()) return "__nexa_result<void>::make_ok()";
                std::string innerT = inferExprNexaType(e.children[0]);
                std::string inner = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "__nexa_result<" + nexaTypeToCpp(innerT) + ">::make_ok(" + inner + ")";
            }
            case AstNode::Type::JsonCall: {
                const std::string& fn = e.value;
                auto a = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                auto asJson = [&](size_t i) {
                    std::string s = a(i);
                    if (inferExprNexaType(e.children[i]) == "json") return s;
                    return std::string("__nexa_json_from(") + s + ")";
                };
                if (fn == "parse") {
                    if (e.children.empty()) throw std::runtime_error("json.parse expects a string");
                    return "__nexa_json_parse(" + a(0) + ")";
                }
                if (fn == "stringify") {
                    if (e.children.empty()) throw std::runtime_error("json.stringify expects a value");
                    std::string v = asJson(0);
                    if (e.children.size() >= 2) return "(" + v + ").stringify(" + a(1) + ")";
                    return "(" + v + ").stringify()";
                }
                if (fn == "of") {
                    if (e.children.empty()) throw std::runtime_error("json.of expects a value");
                    return asJson(0);
                }
                if (fn == "null") return "__nexa_json::nullv()";
                if (fn == "bool") {
                    if (e.children.empty()) throw std::runtime_error("json.bool expects a value");
                    return "__nexa_json::boolean(" + a(0) + ")";
                }
                if (fn == "int") {
                    if (e.children.empty()) throw std::runtime_error("json.int expects a value");
                    return "__nexa_json::number(static_cast<double>(" + a(0) + "))";
                }
                if (fn == "float") {
                    if (e.children.empty()) throw std::runtime_error("json.float expects a value");
                    return "__nexa_json::number(" + a(0) + ")";
                }
                if (fn == "string") {
                    if (e.children.empty()) throw std::runtime_error("json.string expects a value");
                    return "__nexa_json::str(" + a(0) + ")";
                }
                if (fn == "array") return "__nexa_json::arr()";
                if (fn == "object") return "__nexa_json::obj()";
                throw std::runtime_error("Internal: unknown json method '" + fn + "'");
            }
            case AstNode::Type::Gfx3dCall: {
                const std::string& fn = e.value;
                auto a = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                // Every gfx3d builtin takes its arguments straight through in
                // the order they were written, so unlike gfx -- where open
                // fills in a scale and line picks between two helpers -- one
                // loop covers the lot.
                std::string args;
                for (size_t i = 0; i < e.children.size(); i++) {
                    if (i) args += ", ";
                    args += a(i);
                }
                // gfx3d.ambient reads with no argument and sets with one, so
                // the two forms are two functions rather than a sentinel
                // level that would collide with a real one.
                if (fn == "ambient" && e.children.empty()) {
                    return "__nexa_gfx3d_ambient_get()";
                }
                if (fn == "fog" && e.children.empty()) return "__nexa_gfx3d_fog_off()";
                if (fn == "lamp" && e.children.empty()) return "__nexa_gfx3d_lamp_off()";
                if (fn == "glint" && !e.children.empty()) return "__nexa_gfx3d_glint_set(" + args + ")";
                if (fn == "bloom" && !e.children.empty()) return "__nexa_gfx3d_bloom_set(" + args + ")";
                if (fn == "rays" && !e.children.empty()) return "__nexa_gfx3d_rays_set(" + args + ")";
                if (fn == "use" && e.children.size() == 2) return "__nexa_gfx3d_use_tiled(" + args + ")";
                if (fn == "relief" && e.children.size() == 1) return "__nexa_gfx3d_relief(" + args + ", -1.0)";
                if (fn == "threads") return "__nexa_par_threads(" + (e.children.empty() ? std::string("-1") : args) + ")";
                if (fn == "weather" && e.children.size() == 1) return "__nexa_gfx3d_weather(" + args + ", -1.0)";
                if (fn == "vignette" && !e.children.empty()) return "__nexa_gfx3d_vignette_set(" + args + ")";
                if (fn == "grade" && e.children.empty()) return "__nexa_gfx3d_grade_off()";
                if (fn == "mirror" && e.children.empty()) return "__nexa_gfx3d_mirror_end()";
                if (fn == "vsync" && e.children.empty()) return "__nexa_gfx3d_vsync_get()";
                // Sound goes to the shared mixer, so these are the only gfx3d
                // calls that do not emit a __nexa_gfx3d_ name. There is one
                // mixer for gfx and gfx3d -- see soundStackCpp in
                // GfxRuntime.hpp -- and wrapping it in a set of gfx3d-named
                // forwarders would only be a second name for the same
                // function, since the argument defaults below have to be
                // written here either way.
                //
                // Each default is the one gfx uses, because it is the same
                // call: a play with no volume is full volume, a stop with no
                // voice is every voice, and an audio with no rate is 44100.
                if (fn == "sound") return "__nexa_gfx_sound(" + args + ")";
                if (fn == "play" || fn == "loop") {
                    std::string v = e.children.size() >= 2 ? a(1) : "255";
                    return "__nexa_gfx_voice_start(" + a(0) + ", " + v + ", " +
                        (fn == "loop" ? "1" : "0") + ")";
                }
                if (fn == "stop") {
                    return "__nexa_gfx_stop(" + (e.children.empty() ? "0" : a(0)) + ")";
                }
                if (fn == "volume") {
                    if (e.children.empty()) return "__nexa_gfx_volume_get()";
                    return "__nexa_gfx_volume_set(" + args + ")";
                }
                if (fn == "audio") {
                    return "__nexa_gfx_audio(" + (e.children.empty() ? "44100" : args) + ")";
                }
                if (fn == "sample") return "__nexa_gfx_sample(" + args + ")";
                // Gamepads go to the shared reader for the reason sound does:
                // there is one reader behind both modules (gfxPadStackCpp in
                // GfxRuntime.hpp), so a set of gfx3d-named forwarders would be
                // nothing but a second name for it.
                if (fn == "pads") return "__nexa_gfx_pads()";
                if (fn == "pad") return "__nexa_gfx_pad(" + a(0) + ", " + a(1) + ")";
                if (fn == "pad_pressed") return "__nexa_gfx_pad_pressed(" + a(0) + ", " + a(1) + ")";
                if (fn == "pad_axis") return "__nexa_gfx_pad_axis(" + a(0) + ", " + a(1) + ")";
                // One strength drives both motors; two drive them apart, the
                // heavy one and then the light one.
                if (fn == "rumble") {
                    const std::string hi = e.children.size() >= 3 ? a(2) : a(1);
                    return "__nexa_gfx_rumble(" + a(0) + ", " + a(1) + ", " + hi + ")";
                }
                if (fn == "audio_queued") return "__nexa_gfx_audio_queued()";
                // Flushing is "start playing what I have queued", so the mixer
                // gets its turn first.
                if (fn == "audio_flush") {
                    return "(__nexa_gfx_mix_pump(), __nexa_gfx_audio_flush(), 0)";
                }
                return "__nexa_gfx3d_" + fn + "(" + args + ")";
            }
            case AstNode::Type::UiCall: {
                const std::string& fn = e.value;
                auto a = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                // Text arguments take a number too, turned into text as "..." + n is.
                auto s = [&](size_t i) {
                    return emitOsStringArg(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                auto opt = [&](size_t i, const std::string& dflt) { return e.children.size() > i ? a(i) : dflt; };
                const size_t n = e.children.size();
                if (fn == "open") return "__nexa_ui_open(" + s(0) + ", " + a(1) + ", " + a(2) + ")";
                if (fn == "background") return "__nexa_ui_background()";
                if (fn == "theme") return n ? "__nexa_ui_theme_set(" + s(0) + ")" : std::string("__nexa_ui_theme_get()");
                if (fn == "style") return n ? "__nexa_ui_style_set(" + s(0) + ")" : std::string("__nexa_ui_style_get()");
                if (fn == "accent") return "__nexa_ui_accent_set(" + a(0) + ", " + a(1) + ", " + a(2) + ")";
                if (fn == "rounding") return "__nexa_ui_rounding_set(" + a(0) + ")";
                if (fn == "font_size") return "__nexa_ui_font_size_set(" + a(0) + ")";
                if (fn == "text") {
                    std::string size = opt(3, "0");
                    std::string col = n == 7 ? a(4) + ", " + a(5) + ", " + a(6) : std::string("-1, -1, -1");
                    return "__nexa_ui_text(" + a(0) + ", " + a(1) + ", " + s(2) + ", " + size + ", " + col + ")";
                }
                if (fn == "heading") return "__nexa_ui_heading(" + a(0) + ", " + a(1) + ", " + s(2) + ", " + opt(3, "0") + ")";
                if (fn == "caption") return "__nexa_ui_caption(" + a(0) + ", " + a(1) + ", " + s(2) + ")";
                if (fn == "text_width") return "__nexa_ui_text_width(" + s(0) + ", " + opt(1, "0") + ")";
                if (fn == "text_height") return "__nexa_ui_text_height(" + opt(0, "0") + ")";
                if (fn == "panel") {
                    return "__nexa_ui_panel(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " +
                           (n > 4 ? s(4) : std::string("std::string()")) + ")";
                }
                if (fn == "separator") return "__nexa_ui_separator(" + a(0) + ", " + a(1) + ", " + a(2) + ")";
                if (fn == "button") {
                    return "__nexa_ui_button(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + s(4) + ", " +
                           (n > 5 ? s(5) : std::string("std::string(\"primary\")")) + ")";
                }
                if (fn == "checkbox") return "__nexa_ui_checkbox(" + a(0) + ", " + a(1) + ", " + s(2) + ", static_cast<bool>(" + a(3) + "))";
                if (fn == "toggle") return "__nexa_ui_toggle(" + a(0) + ", " + a(1) + ", " + s(2) + ", static_cast<bool>(" + a(3) + "))";
                if (fn == "radio") return "__nexa_ui_radio(" + a(0) + ", " + a(1) + ", " + s(2) + ", " + a(3) + ", " + a(4) + ")";
                if (fn == "slider") {
                    return "__nexa_ui_slider(" + a(0) + ", " + a(1) + ", " + a(2) + ", static_cast<int>(" + a(3) + "), " +
                           a(4) + ", " + a(5) + ")";
                }
                if (fn == "progress") return "__nexa_ui_progress(" + a(0) + ", " + a(1) + ", " + a(2) + ", static_cast<double>(" + a(3) + "))";
                if (fn == "textbox") {
                    return "__nexa_ui_textbox(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + s(3) + ", " +
                           (n > 4 ? s(4) : std::string("std::string()")) + ")";
                }
                if (fn == "dropdown") return "__nexa_ui_dropdown(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ")";
                if (fn == "tabs") return "__nexa_ui_tabs(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ")";
                if (fn == "list") {
                    return "__nexa_ui_list(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ")";
                }
                if (fn == "table") {
                    return "__nexa_ui_table(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) +
                           ", " + a(6) + ")";
                }
                if (fn == "menubar") return "__nexa_ui_menubar(" + a(0) + ", " + a(1) + ", " + a(2) + ")";
                if (fn == "menu") return "__nexa_ui_menu(" + a(0) + ", " + a(1) + ", " + s(2) + ", " + a(3) + ")";
                if (fn == "dialog") return "__nexa_ui_dialog(" + s(0) + ", " + s(1) + ", " + a(2) + ")";
                if (fn == "tooltip") return "__nexa_ui_tooltip(" + s(0) + ")";
                throw std::runtime_error("Internal: unknown ui method " + fn);
            }
            case AstNode::Type::GfxCall: {
                const std::string& fn = e.value;
                auto a = [&](size_t i) {
                    return emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                };
                if (fn == "open") {
                    std::string sc = e.children.size() >= 4 ? a(3) : "12";
                    return "__nexa_gfx_open(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + sc + ")";
                }
                if (fn == "close") return "__nexa_gfx_close()";
                if (fn == "resize") {
                    std::string sc = e.children.size() >= 3 ? a(2) : "-1";
                    return "__nexa_gfx_resize(" + a(0) + ", " + a(1) + ", " + sc + ")";
                }
                if (fn == "width") return "__nexa_gfx_width()";
                if (fn == "height") return "__nexa_gfx_height()";
                if (fn == "scale") return "__nexa_gfx_scale()";
                if (fn == "poll") return "__nexa_gfx_poll()";
                if (fn == "present") return "__nexa_gfx_present()";
                if (fn == "maxfps") return "__nexa_gfx_maxfps(" + a(0) + ")";
                if (fn == "closed") return "__nexa_gfx_closed()";
                if (fn == "key") return "__nexa_gfx_key(" + a(0) + ")";
                if (fn == "pressed") return "__nexa_gfx_pressed(" + a(0) + ")";
                if (fn == "released") return "__nexa_gfx_released(" + a(0) + ")";
                if (fn == "pads") return "__nexa_gfx_pads()";
                if (fn == "pad") return "__nexa_gfx_pad(" + a(0) + ", " + a(1) + ")";
                if (fn == "pad_pressed") return "__nexa_gfx_pad_pressed(" + a(0) + ", " + a(1) + ")";
                if (fn == "pad_axis") return "__nexa_gfx_pad_axis(" + a(0) + ", " + a(1) + ")";
                // One strength drives both motors; two drive them apart, the
                // heavy one and then the light one.
                if (fn == "rumble") {
                    const std::string hi = e.children.size() >= 3 ? a(2) : a(1);
                    return "__nexa_gfx_rumble(" + a(0) + ", " + a(1) + ", " + hi + ")";
                }
                if (fn == "wheel") return "__nexa_gfx_wheel()";
                if (fn == "wheel_x") return "__nexa_gfx_wheel_x()";
                if (fn == "typed") return "__nexa_gfx_typed()";
                if (fn == "mouse_x") return "__nexa_gfx_mouse_x()";
                if (fn == "mouse_y") return "__nexa_gfx_mouse_y()";
                if (fn == "mouse") return "__nexa_gfx_mouse(" + a(0) + ")";
                if (fn == "clear") return "__nexa_gfx_clear(" + a(0) + ", " + a(1) + ", " + a(2) + ")";
                if (fn == "plot") return "__nexa_gfx_plot(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ")";
                if (fn == "get") return "__nexa_gfx_get(" + a(0) + ", " + a(1) + ")";
                if (fn == "fill") return "__nexa_gfx_fill(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ", " + a(6) + ")";
                if (fn == "rect") return "__nexa_gfx_rect(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ", " + a(6) + ")";
                if (fn == "line") {
                    std::string base = "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ", " + a(6);
                    if (e.children.size() >= 8) return "__nexa_gfx_line_thick" + base + ", " + a(7) + ")";
                    return "__nexa_gfx_line" + base + ")";
                }
                if (fn == "circle" || fn == "fill_circle") {
                    return "__nexa_gfx_" + fn + "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ")";
                }
                if (fn == "ellipse" || fn == "fill_ellipse") {
                    return "__nexa_gfx_" + fn + "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ", " + a(6) + ")";
                }
                // The two angles are the only non-integer arguments any shape
                // takes; the runtime reads them as double, so 45 and 45.5 both
                // arrive as themselves.
                if (fn == "arc" || fn == "pie" || fn == "round_rect" || fn == "fill_round_rect") {
                    return "__nexa_gfx_" + fn + "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " +
                        a(4) + ", " + a(5) + ", " + a(6) + ", " + a(7) + ")";
                }
                if (fn == "tri" || fn == "fill_tri") {
                    return "__nexa_gfx_" + fn + "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " +
                        a(5) + ", " + a(6) + ", " + a(7) + ", " + a(8) + ")";
                }
                // The point lists are checked in semCheckGfxPoly, which has the
                // source line to complain on.
                if (fn == "poly" || fn == "fill_poly") {
                    return "__nexa_gfx_" + fn + "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ")";
                }
                if (fn == "smooth") {
                    std::string cl = e.children.size() >= 6 ? a(5) : "0";
                    return "__nexa_gfx_smooth(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + cl + ")";
                }
                if (fn == "text") {
                    std::string sc = e.children.size() >= 7 ? a(6) : "__nexa_gfx_text_scale()";
                    return "__nexa_gfx_text(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + a(4) + ", " + a(5) + ", " + sc + ")";
                }
                if (fn == "text_size") {
                    if (e.children.empty()) return "__nexa_gfx_text_scale()";
                    return "__nexa_gfx_text_size_set(" + a(0) + ")";
                }
                if (fn == "text_width") {
                    std::string sc = e.children.size() >= 2 ? a(1) : "-1";
                    return "__nexa_gfx_text_width(" + a(0) + ", " + sc + ")";
                }
                if (fn == "text_height") {
                    std::string sc = e.children.size() >= 2 ? a(1) : "-1";
                    return "__nexa_gfx_text_height(" + a(0) + ", " + sc + ")";
                }
                if (fn == "title") {
                    if (e.children.empty()) return "__nexa_gfx_title_get()";
                    return "__nexa_gfx_title_set(" + a(0) + ")";
                }
                if (fn == "drop") return "__nexa_gfx_drop()";
                if (fn == "fullscreen") {
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_gfx_fullscreen(" + v + ")";
                }
                if (fn == "borderless") {
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_gfx_borderless(" + v + ")";
                }
                if (fn == "ontop") {
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_gfx_ontop(" + v + ")";
                }
                // The pool is shared with gfx3d.threads: one call, one name.
                if (fn == "threads") {
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_par_threads(" + v + ")";
                }
                if (fn == "transparent") {
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_gfx_transparent(" + v + ")";
                }
                if (fn == "audio") {
                    std::string r = e.children.empty() ? "44100" : a(0);
                    return "__nexa_gfx_audio(" + r + ")";
                }
                if (fn == "sample") return "__nexa_gfx_sample(" + a(0) + ")";
                if (fn == "audio_queued") return "__nexa_gfx_audio_queued()";
                // Flushing is "start playing what I have queued", so the mixer
                // gets its turn first. __nexa_gfx_mix_pump is an empty body in
                // a program that never plays a sound.
                if (fn == "audio_flush") return "(__nexa_gfx_mix_pump(), __nexa_gfx_audio_flush(), 0)";
                if (fn == "sound") return "__nexa_gfx_sound(" + a(0) + ")";
                if (fn == "play" || fn == "loop") {
                    std::string v = e.children.size() >= 2 ? a(1) : "255";
                    return "__nexa_gfx_voice_start(" + a(0) + ", " + v + ", " +
                        (fn == "loop" ? "1" : "0") + ")";
                }
                // gfx.stop() is every voice, which the runtime spells as voice 0.
                if (fn == "stop") return "__nexa_gfx_stop(" + (e.children.empty() ? "0" : a(0)) + ")";
                if (fn == "volume") {
                    if (e.children.empty()) return "__nexa_gfx_volume_get()";
                    return "__nexa_gfx_volume_set(" + a(0) + ")";
                }
                if (fn == "opendialog" || fn == "openfile") {
                    std::string f = e.children.empty() ? "std::string()" : a(0);
                    return "__nexa_gfx_opendialog(" + f + ")";
                }
                if (fn == "alpha") {
                    if (e.children.empty()) return "__nexa_gfx_alpha_get()";
                    return "__nexa_gfx_alpha_set(" + a(0) + ")";
                }
                if (fn == "save") return "__nexa_gfx_save(" + a(0) + ")";
                if (fn == "image") return "__nexa_gfx_image(" + a(0) + ")";
                if (fn == "decode") return "__nexa_gfx_decode(" + a(0) + ")";
                if (fn == "image_w") return "__nexa_gfx_image_w(" + a(0) + ")";
                if (fn == "image_h") return "__nexa_gfx_image_h(" + a(0) + ")";
                if (fn == "upload") {
                    // A picture the program made: a []int of 0xRRGGBB (gfx.get's shape) or
                    // a string of RGBA bytes. The fourth argument is a handle to refill.
                    const std::string pt = inferExprNexaType(e.children[2]);
                    const bool list = nexaIsSliceType(pt) && nexaIsNumericIntType(nexaSliceElem(pt));
                    if (!pt.empty() && !list && pt != "string") {
                        throw std::runtime_error("gfx.upload(w, h, pixels[, into]) takes the pixels as a []int of "
                            "0xRRGGBB, one a pixel, or a string of RGBA bytes, four a pixel -- not a " + pt);
                    }
                    return "__nexa_gfx_upload(" + a(0) + ", " + a(1) + ", " + a(2) + ", " +
                           (e.children.size() > 3 ? a(3) : std::string("0")) + ")";
                }
                if (fn == "blit") {
                    std::string dw = "0", dh = "0", sx = "0", sy = "0", sw = "0", sh = "0";
                    if (e.children.size() == 5) {
                        dw = a(3);
                        dh = a(4);
                    } else if (e.children.size() == 7) {
                        sx = a(3);
                        sy = a(4);
                        sw = a(5);
                        sh = a(6);
                    } else if (e.children.size() >= 9) {
                        sx = a(3);
                        sy = a(4);
                        sw = a(5);
                        sh = a(6);
                        dw = a(7);
                        dh = a(8);
                    }
                    if (inferExprNexaType(e.children[2]) == "string") {
                        return "__nexa_gfx_blit_path(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + dw + ", " + dh + ", " + sx + ", " + sy + ", " + sw + ", " + sh + ")";
                    }
                    return "__nexa_gfx_blit(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + dw + ", " + dh + ", " + sx + ", " + sy + ", " + sw + ", " + sh + ")";
                }
                if (fn == "blit_rot") {
                    // 0 for an omitted destination size is the same "native
                    // size" sentinel gfx.blit uses.
                    std::string dw = "0", dh = "0";
                    if (e.children.size() >= 6) {
                        dw = a(4);
                        dh = a(5);
                    }
                    std::string base = "(" + a(0) + ", " + a(1) + ", " + a(2) + ", " + a(3) + ", " + dw + ", " + dh + ")";
                    if (inferExprNexaType(e.children[2]) == "string") {
                        return "__nexa_gfx_blit_rot_path" + base;
                    }
                    return "__nexa_gfx_blit_rot" + base;
                }
                if (fn == "icon") {
                    if (inferExprNexaType(e.children[0]) == "string") {
                        return "__nexa_gfx_icon_path(" + a(0) + ")";
                    }
                    return "__nexa_gfx_icon(" + a(0) + ")";
                }
                if (fn == "cursor") {
                    // -1 means "report the state", the way gfx.fullscreen's does.
                    std::string v = e.children.empty() ? "-1" : a(0);
                    return "__nexa_gfx_cursor(" + v + ")";
                }
                throw std::runtime_error("Internal: unknown gfx method '" + fn + "'");
            }
            case AstNode::Type::StrMethod: {
                // Through a pointer (p.contains(x) with p a *[]string): the method of
                // what it points at.
                if (!e.children.empty() && isPointerType(inferExprNexaType(e.children[0]))) {
                    AstNode through = e;
                    AstNode deref{AstNode::Type::ExprDeref, "", {e.children[0]}};
                    deref.line = e.children[0].line;
                    through.children[0] = std::move(deref);
                    return emitExpr(through, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                if (auto folded = tryFoldStrMethodToExpr(e, varIsString)) return *folded;
                const std::string& m = e.value;
                std::string R = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (m == "__fmt") return emitFmtCall(e, R);
                std::string A0 = e.children.size() > 1 ? emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) : "";
                std::string A1 = e.children.size() > 2 ? emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool) : "";
                // A call that can throw in the receiver or an argument: all three first, in
                // order, so its test sits in the function and not in a helper's lambda.
                const std::string hoist = ownHoist({&R, &A0, &A1});
                auto strBody = [&]() -> std::string {
                if (m == "upper") return useStr("upper") + "(" + R + ")";
                if (m == "lower") return useStr("lower") + "(" + R + ")";
                if (m == "trim") return useStr("trim") + "(" + R + ")";
                if (m == "len") {
                    if (inferExprNexaType(e.children[0]) == "json") return R + ".len()";
                    return "([](const std::string& __s){ return (int)__s.size(); })(" + R + ")";
                }
                if (m == "contains") {
                    // A map holds keys, so containing one is finding it. This is
                    // what "key in m" reaches, and it makes m.contains(k) mean
                    // what m.has(k) means rather than failing in the C++.
                    if (nexaIsMapType(inferExprNexaType(e.children[0]))) {
                        return "((" + R + ").find(" + A0 + ") != (" + R + ").end())";
                    }
                    if (nexaIsSliceType(inferExprNexaType(e.children[0]))) {
                        return lamOpen() + " const auto& __nexa_v = " + R + "; const auto& __nexa_x = " + A0 +
                            "; for (const auto& __nexa_e : __nexa_v) { if (__nexa_e == __nexa_x) return true; } return false; })()";
                    }
                    return "([](const std::string& __s, const std::string& __p){ return __s.find(__p) != std::string::npos; })(" + R + ", " + A0 + ")";
                }
                if (m == "starts_with")
                    return "([](const std::string& __s, const std::string& __p){ return __s.size() >= __p.size() && __s.compare(0, __p.size(), __p) == 0; })(" + R + ", " + A0 + ")";
                if (m == "ends_with")
                    return "([](const std::string& __s, const std::string& __p){ return __s.size() >= __p.size() && __s.compare(__s.size() - __p.size(), __p.size(), __p) == 0; })(" + R + ", " + A0 + ")";
                if (m == "index_of") {
                    // index_of(x, from): the first match at or after from. A from below 0
                    // searches from the start; past the end, there is nothing to find.
                    const std::string from = A1.empty() ? std::string("0") : A1;
                    if (nexaIsSliceType(inferExprNexaType(e.children[0]))) {
                        return lamOpen() + " const auto& __nexa_v = " + R + "; const auto& __nexa_x = " + A0 +
                            "; int __nexa_i = (int)(" + from + "); if (__nexa_i < 0) __nexa_i = 0;"
                            " for (; __nexa_i < (int)__nexa_v.size(); __nexa_i++) { if (__nexa_v[(size_t)__nexa_i] == __nexa_x) return __nexa_i; } return -1; })()";
                    }
                    if (A1.empty()) return useStr("index_of") + "(" + R + ", " + A0 + ")";
                    return useStr("index_of_from") + "(" + R + ", " + A0 + ", " + from + ")";
                }
                if (m == "last_index_of") {
                    if (nexaIsSliceType(inferExprNexaType(e.children[0]))) {
                        return lamOpen() + " const auto& __nexa_v = " + R + "; const auto& __nexa_x = " + A0 +
                            "; for (int __nexa_i = (int)__nexa_v.size() - 1; __nexa_i >= 0; __nexa_i--) { if (__nexa_v[(size_t)__nexa_i] == __nexa_x) return __nexa_i; } return -1; })()";
                    }
                    return useStr("last_index_of") + "(" + R + ", " + A0 + ")";
                }
                if (m == "count") {
                    // Non-overlapping, left to right, as replace() walks: "aaaa".count("aa") is 2.
                    if (nexaIsSliceType(inferExprNexaType(e.children[0]))) {
                        return lamOpen() + " const auto& __nexa_v = " + R + "; const auto& __nexa_x = " + A0 +
                            "; int __nexa_c = 0; for (const auto& __nexa_e : __nexa_v) { if (__nexa_e == __nexa_x) __nexa_c++; } return __nexa_c; })()";
                    }
                    return useStr("count") + "(" + R + ", " + A0 + ")";
                }
                if (m == "repeat") return useStr("repeat") + "(" + R + ", " + A0 + ")";
                if (m == "replace") return useStr("replace") + "(" + R + ", " + A0 + ", " + A1 + ")";
                if (m == "substring") return useStr("substring") + "(" + R + ", " + A0 + ", " + A1 + ")";
                if (m == "split") return useStr("split") + "(" + R + ", " + A0 + ")";
                if (m == "tokens") {
                    // strtok's rule without its state: any of the delimiter bytes ends a
                    // token, and a run of them yields no empty tokens. No delims: whitespace.
                    const std::string D = e.children.size() > 1 ? A0 : "std::string(\" \\t\\n\\r\\f\\v\")";
                    return useStr("tokens") + "(" + R + ", " + D + ")";
                }
                return R;
                };
                const std::string out = strBody();
                return hoist.empty() ? out : hoist + out + "; })";
            }
            case AstNode::Type::TimeSeconds: {
                std::string n = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "((" + n + ") * 1000)";
            }
            case AstNode::Type::TimeMilliseconds: {
                std::string n = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                return "(" + n + ")";
            }
            case AstNode::Type::TimeNowMs:
                return "__nexa_time_now_ms()";
            case AstNode::Type::TimeCall: {
                const std::string& fn = e.value;
                if (fn == "unix") return "__nexa_time_unix()";
                if (fn == "unix_ms") return "__nexa_time_unix_ms()";
                auto where = [&]() { return e.line ? " at line " + std::to_string(e.line) : std::string(); };
                // A time is a count of seconds; text or a truth value is a slip.
                auto timeArg = [&](size_t i) {
                    const std::string t = inferExprNexaType(e.children[i]);
                    if (t == "string" || t == "bool" || nexaIsFloatType(t)) {
                        throw std::runtime_error("time." + fn + " takes a time as seconds since 1970 -- an int or "
                                                 "long, as time.unix() gives -- not a " + t + where());
                    }
                    return "(long long)(" + emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                };
                if (fn == "format" || fn == "format_utc") {
                    const std::string ft = inferExprNexaType(e.children[0]);
                    if (!ft.empty() && ft != "string") {
                        throw std::runtime_error("time." + fn + "(pattern[, t]) takes the pattern as text, e.g. "
                                                 "\"%Y-%m-%d %H:%M\"" + where());
                    }
                    std::string pat = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string t = e.children.size() > 1 ? timeArg(1) : std::string("__nexa_time_unix()");
                    return "__nexa_time_format(" + pat + ", " + t + ", " + (fn == "format_utc" ? "true" : "false") + ")";
                }
                static const char* parts[] = {"year", "month", "day", "hour", "minute", "second", "weekday"};
                int k = 0;
                for (int i = 0; i < 7; i++) if (fn == parts[i]) k = i;
                std::string t = e.children.empty() ? std::string("__nexa_time_unix()") : timeArg(0);
                return "__nexa_time_part(" + t + ", " + std::to_string(k) + ")";
            }
            case AstNode::Type::ThreadSpawn: {
                if (e.children.empty() && !(ownErrors_ && mayThrowFns_.count(e.value))) {
                    size_t z = slotForZeroArgFunctionNamed(e.value);
                    return "__nexa_thread_spawn(&" + cppFnUseName(z) + ")";
                }
                return "__nexa_thread_spawn_fn(" + emitThreadJobFn(e, varMap,
                    varIsString ? *varIsString : std::map<std::string, bool>{},
                    varIsFloat ? *varIsFloat : std::map<std::string, bool>{},
                    varIsChar ? *varIsChar : std::map<std::string, bool>{},
                    varIsBool ? *varIsBool : std::map<std::string, bool>{}) + ")";
            }
            case AstNode::Type::ThreadWorker:
                return "__nexa_thread_worker_create()";
            case AstNode::Type::ThreadMutex:
                return "__nexa_thread_mutex()";
            case AstNode::Type::ExprBits: {
                // The same bits, read as the other type: memcpy, which the compiler
                // turns into one register move -- no conversion, no rounding.
                const std::string at = e.line ? " at line " + std::to_string(e.line) : std::string();
                const std::string t = inferExprNexaType(e.children[0]);
                const std::string x = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (e.value == "bits") {
                    if (t == "float32") return "__nexa_bits32(" + x + ")";
                    if (t == "float" || t.empty()) return "__nexa_bits64(" + x + ")";
                    throw std::runtime_error("bits(x) takes a float or a float32, not " +
                        std::string(nexaIsNumericIntType(t) || t == "unsigned int" ? "an " : "a ") + t +
                        "; (float32)x or (float)x makes one" + at);
                }
                if (!t.empty() && !nexaIsNumericIntType(t)) {
                    throw std::runtime_error(e.value + "(u) takes the bits as an unsigned int" +
                        std::string(e.value == "from_bits64" ? " or long" : "") + ", as bits() gives them, not a " + t + at);
                }
                if (e.value == "from_bits32") return "__nexa_from_bits32(static_cast<unsigned int>(" + x + "))";
                return "__nexa_from_bits64(static_cast<unsigned long long>(" + x + "))";
            }
            case AstNode::Type::ExprVarRef: {
                if (e.value == "self" && !methodSelfType_.empty()) {
                    auto sit = varMap.find("self");
                    if (sit != varMap.end()) return sit->second;
                    return "(*this)";
                }
                auto it = varMap.find(e.value);
                if (it != varMap.end()) return it->second;
                if (lookupNexaDecl(e.value).empty() && !uniqueNamedFnType(e.value, e.srcFile).empty()) {
                    return cppFnUseName(uniqueNamedFnSlot(e.value, e.srcFile));
                }
                return e.value;
            }
            case AstNode::Type::ExprLambda:
                return emitLambdaExpr(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprStructLit:
                return emitStructLiteral(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprCall: {
                if (e.children.empty()) return "0";
                std::string s = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + "(";
                for (size_t i = 1; i < e.children.size(); i++) {
                    if (i > 1) s += ", ";
                    s += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                s += ")";
                if (ownErrors_ && fnValuesThrow_) return valueCallChecked(e, s, inferExprNexaType(e.children[0]));
                return s;
            }
            case AstNode::Type::ExprMapLiteral: {
                const std::string t = mapLiteralNexaType(e);
                std::string k, v;
                if (!nexaIsMapType(t) || !nexaSplitMapType(t, k, v)) {
                    throw std::runtime_error("An empty map literal {} needs a type: write it where one is "
                                             "named (let m: map[string]int = {};) at line " + std::to_string(e.line));
                }
                auto part = [&](const AstNode& c, const std::string& want) {
                    std::string x = emitExpr(c, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string got = inferExprNexaType(c);
                    if (got.size() >= 9 && got.compare(0, 9, "arrayelt:") == 0) got = got.substr(9);
                    const bool num = [](const std::string& z) { return nexaIsFloatType(z) || nexaIsNumericIntType(z) || z == "char" || z == "bool"; }(want);
                    if (num && got != want) return "static_cast<" + nexaTypeToCpp(want) + ">(" + x + ")";
                    if (want == "string" && got != "string") return "std::string(" + x + ")";
                    return x;
                };
                if (e.children.size() < 2) return nexaTypeToCpp(t) + "{}";
                // Filled where it stands, pair by pair through operator[]: the code
                // m[k] = v makes, so a literal costs nothing more and a repeated key
                // keeps its last value. The map is the lambda's return, made in place.
                // At file scope there is nothing to capture, and C++ allows none.
                std::string s = std::string(emitAtFileScope_ ? "[]" : "[&]") + " { " + nexaTypeToCpp(t) + " __nexa_ml; ";
                for (size_t i = 0; i + 1 < e.children.size(); i += 2)
                    s += "__nexa_ml[" + part(e.children[i], k) + "] = " + part(e.children[i + 1], v) + "; ";
                return s + "return __nexa_ml; }()";
            }
            case AstNode::Type::ExprArrayLiteral: {
                const std::string elemT = e.children.empty() ? emptySliceElemNexaType(e)
                                                             : arrayLiteralElemNexaType(e);
                std::string s = "std::vector<" + nexaTypeToCpp(elemT) + ">{";
                for (size_t i = 0; i < e.children.size(); i++) {
                    if (i > 0) s += ", ";
                    s += emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                s += "}";
                return s;
            }
            case AstNode::Type::ExprArrayIndex: {
                if (e.children.size() >= 2) {
                    return indexCpp(emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool),
                                    emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool));
                }
                auto it = varMap.find(e.value);
                std::string v = (it != varMap.end()) ? it->second : e.value;
                return indexCpp(v, emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool));
            }
            case AstNode::Type::ExprSlice: {
                if (e.children.empty()) {
                    throw std::runtime_error("Internal: slice missing base");
                }
                std::string v = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string baseT = inferExprNexaType(e.children[0]);
                std::string startExpr = "0";
                std::string endExpr = "(int)__nexa_s.size()";
                const bool sliceKnown = baseT == "string" || nexaIsSliceType(baseT);
                if (e.initValue == "both" && e.children.size() >= 3) {
                    startExpr = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    endExpr = emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                } else if (e.initValue == "start" && e.children.size() >= 2) {
                    startExpr = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                } else if (e.initValue == "end" && e.children.size() >= 2) {
                    endExpr = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                std::string bounds = "int __nexa_n = (int)__nexa_s.size(); int __nexa_a = " + startExpr +
                    "; int __nexa_b = " + endExpr +
                    "; if (__nexa_a < 0) __nexa_a = __nexa_n + __nexa_a; if (__nexa_b < 0) __nexa_b = __nexa_n + __nexa_b;"
                    " if (__nexa_a < 0) __nexa_a = 0; if (__nexa_b < 0) __nexa_b = 0;"
                    " if (__nexa_a > __nexa_n) __nexa_a = __nexa_n; if (__nexa_b > __nexa_n) __nexa_b = __nexa_n;"
                    " if (__nexa_b < __nexa_a) __nexa_b = __nexa_a; ";
                if (sliceKnown) {
                    // No end: past it, which the bounds take as the end.
                    const std::string endArg = endExpr == "(int)__nexa_s.size()" ? std::string("2147483647") : endExpr;
                    const std::string resT = baseT == "string" ? std::string("std::string") : nexaTypeToCpp(baseT);
                    return useStr("slice") + "<" + resT + ">(" + asCppStdString(v) + ", " + startExpr + ", " + endArg + ")";
                }
                if (baseT == "string") {
                    return lamOpen() + " const auto& __nexa_s = " + asCppStdString(v) + "; " + bounds +
                        "return __nexa_s.substr((size_t)__nexa_a, (size_t)(__nexa_b - __nexa_a)); })()";
                }
                std::string cppT = nexaTypeToCpp(nexaIsSliceType(baseT) ? baseT : std::string("[]int"));
                return lamOpen() + " const auto& __nexa_s = " + asCppStdString(v) + "; " + bounds +
                    "return " + cppT + "(__nexa_s.begin() + __nexa_a, __nexa_s.begin() + __nexa_b); })()";
            }
            case AstNode::Type::ExprEnumLit: {
                const std::string en = enumLitUseName(e);
                std::vector<std::pair<std::string, std::string>> assigns;
                for (size_t i = 0; i < e.paramNames.size() && i < e.children.size(); i++) {
                    assigns.push_back({e.paramNames[i],
                        emitExpr(e.children[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool)});
                }
                return emitPayloadCtor(en, e.initValue, assigns);
            }
            case AstNode::Type::ExprMember: {
                if (e.children.empty()) return e.value;
                if (e.children[0].type == AstNode::Type::ExprVarRef && !payloadEmit_.empty() &&
                    payloadEmit_.back().nexaVar == e.children[0].value) {
                    const PayloadFrame& fr = payloadEmit_.back();
                    bool found = false;
                    for (const EnumField& f : enumPayloadFields(fr.en, fr.variant)) {
                        if (f.name == e.value) found = true;
                    }
                    if (!found) throw std::runtime_error(fr.variant + " has no field '" + e.value + "'");
                    return fr.sw + "." + enumFieldCpp(fr.en, fr.variant, e.value);
                }
                if (!e.children.empty() && e.children[0].type == AstNode::Type::ExprVarRef) {
                    std::string base = e.children[0].value;
                    const std::string applied = enumMemberUseName(e);
                    if (!applied.empty()) base = applied;
                    if (varMap.find(e.children[0].value) == varMap.end()) {
                        auto enIt = enumCppNames_.find(base);
                        if (enIt != enumCppNames_.end()) {
                            auto evIt = enumVariants_.find(base);
                            if (evIt != enumVariants_.end() && evIt->second.count(e.value)) {
                                if (enumHasPayload(base)) {
                                    if (!enumPayloadFields(base, e.value).empty()) {
                                        throw std::runtime_error(e.value + " has fields; write " + base + "." + e.value + " { ... }");
                                    }
                                    return emitPayloadCtor(base, e.value, {});
                                }
                                return enIt->second + "::" + e.value;
                            }
                            throw std::runtime_error("Unknown enum variant '" + e.value + "'" + variantSuggestion(base, e.value) + " for '" + base + "'");
                        }
                        if (genericEnums_.count(nexaTypeAppBase(base))) {
                            throw std::runtime_error(nexaTypeAppBase(base) + " names a type; write " +
                                genericTypeSpell(*genericEnums_[nexaTypeAppBase(base)]));
                        }
                    }
                }
                // store.todos with store a *Store: a field through a pointer reads
                // the same with a dot as with ->
                bool arrow = e.isArrowMember;
                if (!arrow && isPointerType(inferExprNexaType(e.children[0]))) arrow = true;
                return emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool)
                    + (arrow ? "->" : ".") + e.value;
            }
            case AstNode::Type::FnCall:
                return emitFnCallCpp(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprAdd:
                if (exprIsString(e, vIsStr)) {
                    const std::map<std::string, bool>& vFl = varIsFloat ? *varIsFloat : kEmptyTypeMap;
                    const std::map<std::string, bool>& vCh = varIsChar ? *varIsChar : kEmptyTypeMap;
                    const std::map<std::string, bool>& vBo = varIsBool ? *varIsBool : kEmptyTypeMap;
                    // Delegate so literal chains fold to one "..." and never become const char* + const char*.
                    return emitConcatOperand(e, varMap, vIsStr, vFl, vCh, vBo);
                }
                [[fallthrough]];
            case AstNode::Type::ExprSub:
                // -x on a float is a negation: 0 - x would turn -0.0 into +0.0. (On an
                // integer the two are the same, and it stays 0 - x.)
                if (e.type == AstNode::Type::ExprSub && e.children.size() == 2 &&
                    e.children[0].type == AstNode::Type::ExprIntLiteral &&
                    e.children[0].initValue == "unary-minus" &&
                    nexaIsFloatType(inferExprNexaType(e.children[1]))) {
                    return "(-" + emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
                }
                [[fallthrough]];
            case AstNode::Type::ExprMul:
            case AstNode::Type::ExprDiv:
            case AstNode::Type::ExprMod:
                // C++ has no % on doubles: 7.5 % 2.0 is fmod, truncated like the
                // integer %, so it keeps the sign of the left side. The builtin
                // needs no <cmath>.
                if (e.type == AstNode::Type::ExprMod && e.children.size() == 2) {
                    const std::string mt = inferExprNexaType(e);
                    if (nexaIsFloatType(mt)) {
                        std::string a = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                        std::string b = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                        if (mt == "float32") {
                            return "__builtin_fmodf(static_cast<float>(" + a + "), static_cast<float>(" + b + "))";
                        }
                        return "__builtin_fmod(static_cast<double>(" + a + "), static_cast<double>(" + b + "))";
                    }
                }
                [[fallthrough]];
            case AstNode::Type::ExprBitAnd:
            case AstNode::Type::ExprBitOr:
            case AstNode::Type::ExprShl:
            case AstNode::Type::ExprShr:
                return "(" + emitBinaryChain(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprBitXor: {
                if (exprIsString(e.children[0], vIsStr) && !exprIsString(e.children[1], vIsStr)) {
                    std::string lhs = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    std::string rhs = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "([&]{ std::string __nexa_s = " + lhs + "; int __nexa_k = " + rhs
                        + "; for (size_t __nexa_i = 0; __nexa_i < __nexa_s.size(); __nexa_i++) "
                        "__nexa_s[__nexa_i] = (char)((unsigned char)__nexa_s[__nexa_i] ^ (__nexa_k & 0xFF)); return __nexa_s; }())";
                }
                return "(" + emitBinaryChain(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            }
            case AstNode::Type::ExprBitNot:
                return "(~" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprAddrOf:
                return "(&" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprDeref:
                return "(*" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprNull:
                return "nullptr";
            case AstNode::Type::ExprNew: {
                std::string cppT = nexaTypeToCpp(e.value);
                if (e.isFixedArray) {
                    if (e.children.empty()) {
                        throw std::runtime_error("new T[] requires a length");
                    }
                    std::string n = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    return "(new " + cppT + "[" + n + "]())";
                }
                return "(new " + cppT + "())";
            }
            case AstNode::Type::ExprSizeof: {
                if (!e.value.empty()) {
                    return "static_cast<int>(sizeof(" + nexaTypeToCpp(e.value) + "))";
                }
                if (e.children.empty()) return "0";
                return "static_cast<int>(sizeof(" +
                    emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + "))";
            }
            case AstNode::Type::ExprCast: {
                if (e.children.empty()) return "0";
                const std::string& to = e.value;
                std::string fromT = inferExprNexaType(e.children[0]);
                std::string inner = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (to == "int") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; long __v=std::strtol(__s.c_str(),&__e,10); return (__e==__s.c_str())?0:static_cast<int>(__v); })(std::string(" + inner + "))";
                    }
                    if (fromT == "bool") return "((" + inner + ") ? 1 : 0)";
                    return "static_cast<int>(" + inner + ")";
                }
                if (to == "float32") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; float __v=std::strtof(__s.c_str(),&__e); return (__e==__s.c_str())?0.0f:__v; })(std::string(" + inner + "))";
                    }
                    return "static_cast<float>(" + inner + ")";
                }
                if (to == "float") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; double __v=std::strtod(__s.c_str(),&__e); return (__e==__s.c_str())?0.0:__v; })(std::string(" + inner + "))";
                    }
                    return "static_cast<double>(" + inner + ")";
                }
                if (to == "char") {
                    if (fromT == "string") {
                        return "((" + inner + ").empty() ? '\\0' : (" + inner + ")[0])";
                    }
                    return "static_cast<char>(" + inner + ")";
                }
                if (to == "unsigned char") {
                    if (fromT == "string") {
                        return "static_cast<unsigned char>((" + inner + ").empty() ? '\\0' : (" + inner + ")[0])";
                    }
                    return "static_cast<unsigned char>(" + inner + ")";
                }
                if (to == "unsigned int") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; unsigned long __v=std::strtoul(__s.c_str(),&__e,10); return (__e==__s.c_str())?0u:static_cast<unsigned int>(__v); })(std::string(" + inner + "))";
                    }
                    return "static_cast<unsigned int>(" + inner + ")";
                }
                if (to == "short") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; long __v=std::strtol(__s.c_str(),&__e,10); return (__e==__s.c_str())?static_cast<short>(0):static_cast<short>(__v); })(std::string(" + inner + "))";
                    }
                    return "static_cast<short>(" + inner + ")";
                }
                if (to == "unsigned short") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; unsigned long __v=std::strtoul(__s.c_str(),&__e,10); return (__e==__s.c_str())?static_cast<unsigned short>(0):static_cast<unsigned short>(__v); })(std::string(" + inner + "))";
                    }
                    return "static_cast<unsigned short>(" + inner + ")";
                }
                if (to == "long") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; long long __v=std::strtoll(__s.c_str(),&__e,10); return (__e==__s.c_str())?0LL:__v; })(std::string(" + inner + "))";
                    }
                    return "static_cast<long long>(" + inner + ")";
                }
                if (to == "unsigned long") {
                    if (fromT == "string") {
                        return "([](const std::string& __s){ char* __e=nullptr; unsigned long long __v=std::strtoull(__s.c_str(),&__e,10); return (__e==__s.c_str())?0ULL:__v; })(std::string(" + inner + "))";
                    }
                    return "static_cast<unsigned long long>(" + inner + ")";
                }
                if (to == "size_t") {
                    if (fromT == "string") {
                        const std::string st = sizeTCpp();
                        return "([](const std::string& __s){ char* __e=nullptr; unsigned long long __v=std::strtoull(__s.c_str(),&__e,10); return (__e==__s.c_str())?static_cast<" + st + ">(0):static_cast<" + st + ">(__v); })(std::string(" + inner + "))";
                    }
                    return std::string("static_cast<") + sizeTCpp() + ">(" + inner + ")";
                }
                if (to == "bool") {
                    if (fromT == "string") return "(!(" + inner + ").empty())";
                    return "static_cast<bool>(" + inner + ")";
                }
                if (to == "string") {
                    if (fromT == "string") return "std::string(" + inner + ")";
                    if (fromT == "char" || fromT == "unsigned char") return "std::string(1, static_cast<char>(" + inner + "))";
                    if (fromT == "bool") return "((" + inner + ") ? std::string(\"true\") : std::string(\"false\"))";
                    if (nexaIsFloatType(fromT)) return "__nexa_f2s(" + inner + ")";
                    return "std::to_string(" + inner + ")";
                }
                return inner;
            }
            case AstNode::Type::CondNot:
                return "(!" + emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            case AstNode::Type::ExprTry: {
                // expr? : the value when the Result is ok; otherwise the enclosing
                // function returns the error (the Result converts to whatever
                // Result it returns), or main prints it and exits 1. A statement
                // expression, so it sits anywhere an expression does -- clang and
                // gcc, the only compilers NexaC drives, both take it.
                const std::string at = e.line ? " at line " + std::to_string(e.line) : std::string();
                const std::string rt = inferExprNexaType(e.children[0]);
                if (const std::string oen = nexaIsResultType(rt) ? std::string() : optionEnumOf(rt); !oen.empty()) {
                    // o? : the value when the Option holds one; otherwise the function
                    // returns None at once. It has to return an Option (of any type).
                    const std::string fret = tryInMain_ ? std::string() : optionEnumOf(tryFnRet_);
                    if (tryInMain_) {
                        throw std::runtime_error("? passes a None up, and main cannot return one: "
                            "take the Option apart with match, or use .or(fallback)" + at);
                    }
                    if (fret.empty()) {
                        const std::string who = tryFnName_ == "a function literal" ? tryFnName_ : "function '" + tryFnName_ + "'";
                        throw std::runtime_error("? passes a None up, so " + who +
                            " has to return an Option: declare it : Option[...]" + at);
                    }
                    const std::string q = "__nexa_q" + std::to_string(tryCounter_++);
                    const std::string inner = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                    const std::string none = "{ " + nexaTypeToCpp("enum:" + fret) + " __n{}; __n.__tag = " +
                        std::to_string(enumVariantIndex(fret, "None")) + "; return __n; }";
                    return "({ auto " + q + " = (" + inner + "); if (" + q + ".__tag != " +
                        std::to_string(enumVariantIndex(oen, "Some")) + ") " + none + " std::move(" + q + "." +
                        enumFieldCpp(oen, "Some", "value") + "); })";
                }
                if (!nexaIsResultType(rt)) {
                    const bool vowel = !rt.empty() && std::string("aeiou").find(rt[0]) != std::string::npos;
                    throw std::runtime_error("? passes on the error of a Result, and this is " +
                        (rt.empty() ? std::string("not one") : (vowel ? "an " : "a ") + rt) + at);
                }
                if (!tryInMain_ && !nexaIsResultType(tryFnRet_)) {
                    const std::string who = tryFnName_ == "a function literal" ? tryFnName_ : "function '" + tryFnName_ + "'";
                    throw std::runtime_error("? passes an error up, so " + who +
                        " has to return a Result: declare it : Result[...]" + at);
                }
                const std::string q = "__nexa_q" + std::to_string(tryCounter_++);
                const std::string inner = emitExpr(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string fail;
                if (tryInMain_) {
                    fail = "{ std::fflush(stdout); std::fputs(\"error: \", stderr); std::fputs(" + q +
                           ".error().c_str(), stderr); std::fputc('\\n', stderr); " +
                           (tryMainExit_ ? "std::exit(1); }" : "return 1; }");
                } else {
                    fail = "return __nexa_result_err(" + q + ".error());";
                }
                const bool isVoid = nexaResultInner(rt) == "void";
                return "({ auto " + q + " = (" + inner + "); if (!" + q + ".ok()) " + fail + " " +
                       (isVoid ? std::string("(void)0; })") : "std::move(" + q + "._value); })");
            }
            case AstNode::Type::ExprMatch:
                return emitMatchValue(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
            case AstNode::Type::ExprTernary: {
                std::string cond = emitCond(e.children[0], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string t = emitExpr(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                std::string f = emitExpr(e.children[2], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                if (exprIsString(e, vIsStr) || exprProducesString(e)) {
                    if (e.children[1].type == AstNode::Type::ExprStringLiteral) t = "std::string(" + t + ")";
                    if (e.children[2].type == AstNode::Type::ExprStringLiteral) f = "std::string(" + f + ")";
                }
                return "((" + cond + ") ? (" + t + ") : (" + f + "))";
            }
            case AstNode::Type::CondAnd:
            case AstNode::Type::CondOr:
            case AstNode::Type::CondEq:
            case AstNode::Type::CondNe:
            case AstNode::Type::CondLt:
            case AstNode::Type::CondLe:
            case AstNode::Type::CondGt:
            case AstNode::Type::CondGe:
            case AstNode::Type::CondIn:
                return "(" + emitCond(e, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
            default:
                return "0";
        }
    }

    std::string emitFilePathCStr(const AstNode& path,
                                const std::map<std::string, std::string>& varMap,
                                const std::map<std::string, bool>* varIsString,
                                const std::map<std::string, bool>* varIsFloat,
                                const std::map<std::string, bool>* varIsChar,
                                const std::map<std::string, bool>* varIsBool) {
        static const std::map<std::string, bool> empty;
        const auto& vs = varIsString ? *varIsString : empty;
        if (auto folded = tryFoldStringLiteralChain(path, vs)) {
            return "\"" + escapeString(*folded) + "\"";
        }
        return "(" + emitExpr(path, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ").c_str()";
    }

    // file.write/file.append as a single int-valued C++ expression (1 = success, 0 = failure).
    // Used for both statement position (the caller appends ';') and value position
    // (`let ok: int = file.write(p, s);`) so the two can never disagree.
    //
    // A foldable literal payload becomes a direct call. Anything else is passed to a lambda
    // taking `const std::string&`, which binds a string lvalue without copying and extends the
    // lifetime of a concat temporary across the call. The content argument is evaluated before
    // the path expression in the lambda body, matching the previous statement-only codegen.
    std::string emitFileWriteOrAppendExpr(const AstNode& child,
                                          const std::map<std::string, std::string>& varMap,
                                          const std::map<std::string, bool>& varIsString,
                                          const std::map<std::string, bool>& varIsFloat,
                                          const std::map<std::string, bool>& varIsChar,
                                          const std::map<std::string, bool>& varIsBool,
                                          int append) {
        std::string path = emitFilePathCStr(child.children[0], varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool);
        const AstNode& content = child.children[1];
        const std::string appendArg = std::to_string(append);
        if (auto folded = tryFoldStringLiteralChain(content, varIsString)) {
            return "__nexa_file_write(" + path + ", \"" + escapeString(*folded) + "\", " +
                   std::to_string(folded->size()) + ", " + appendArg + ")";
        }
        std::string contentCpp = exprIsString(content, varIsString)
            ? emitExpr(content, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool)
            : emitConcatOperand(content, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        return "([&](const std::string& __nexa_fc) -> int { return __nexa_file_write(" + path +
               ", __nexa_fc.data(), __nexa_fc.size(), " + appendArg + "); })(" + contentCpp + ")";
    }

    void emitFileWriteOrAppend(std::ostringstream& out, const std::string& indent, const AstNode& child,
                               const std::map<std::string, std::string>& varMap,
                               const std::map<std::string, bool>& varIsString,
                               const std::map<std::string, bool>& varIsFloat,
                               const std::map<std::string, bool>& varIsChar,
                               const std::map<std::string, bool>& varIsBool,
                               int append) {
        // The int result is deliberately discarded here: bare `file.write(p, s);` stays legal.
        out << indent
            << emitFileWriteOrAppendExpr(child, varMap, varIsString, varIsFloat, varIsChar, varIsBool, append)
            << ";\n";
    }

    static std::optional<int> tryFoldIntLiteral(const AstNode& n) {
        if (n.type != AstNode::Type::ExprIntLiteral) return std::nullopt;
        try {
            return std::stoi(n.value);
        } catch (...) {
            return std::nullopt;
        }
    }

    std::optional<std::string> tryFoldStrReceiver(const AstNode& n,
                                                 const std::map<std::string, bool>* varIsString) const {
        static const std::map<std::string, bool> empty;
        const auto& vs = varIsString ? *varIsString : empty;
        if (auto folded = tryFoldStringLiteralChain(n, vs)) return folded;
        if (n.type == AstNode::Type::ExprBoolLiteral || n.type == AstNode::Type::ExprIntLiteral ||
            n.type == AstNode::Type::ExprCharLiteral) {
            return n.value;
        }
        return std::nullopt;
    }

    std::optional<std::string> tryFoldStrMethodToRawString(const AstNode& e,
                                                          const std::map<std::string, bool>* varIsString) const {
        if (e.type != AstNode::Type::StrMethod || e.children.empty()) return std::nullopt;
        const std::string& m = e.value;
        if (!strMethodReturnsString(m)) return std::nullopt;
        auto recv = tryFoldStrReceiver(e.children[0], varIsString);
        if (!recv) return std::nullopt;
        std::string s = *recv;
        if (m == "upper") {
            for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return s;
        }
        if (m == "lower") {
            for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return s;
        }
        if (m == "trim") {
            const char* ws = " \t\n\r\f\v";
            size_t a = s.find_first_not_of(ws);
            if (a == std::string::npos) return std::string();
            size_t b = s.find_last_not_of(ws);
            return s.substr(a, b - a + 1);
        }
        if (m == "repeat") {
            if (e.children.size() < 2) return std::nullopt;
            auto nrep = tryFoldIntLiteral(e.children[1]);
            if (!nrep) return std::nullopt;
            // Folded, the text is in the exe as data: "0123456789".repeat(12000) was
            // 120KB of it. Past a small size the call builds it at run time instead.
            if (*nrep > 0 && s.size() * static_cast<size_t>(*nrep) > 1024) return std::nullopt;
            std::string out;
            for (int i = 0; i < *nrep; i++) out += s;
            return out;
        }
        if (m == "replace") {
            if (e.children.size() < 3) return std::nullopt;
            auto a0 = tryFoldStrReceiver(e.children[1], varIsString);
            auto a1 = tryFoldStrReceiver(e.children[2], varIsString);
            if (!a0 || !a1) return std::nullopt;
            if (a0->empty()) return s;
            size_t p = 0;
            while ((p = s.find(*a0, p)) != std::string::npos) {
                s.replace(p, a0->size(), *a1);
                p += a1->size();
            }
            return s;
        }
        if (m == "substring") {
            if (e.children.size() < 3) return std::nullopt;
            auto a = tryFoldIntLiteral(e.children[1]);
            auto n = tryFoldIntLiteral(e.children[2]);
            if (!a || !n) return std::nullopt;
            int start = *a;
            int count = *n;
            if (start < 0) start = 0;
            if (static_cast<size_t>(start) >= s.size()) return std::string();
            if (count < 0) return s.substr(static_cast<size_t>(start));
            return s.substr(static_cast<size_t>(start), static_cast<size_t>(count));
        }
        return std::nullopt;
    }

    std::optional<std::string> tryFoldComparableString(const AstNode& n,
                                                       const std::map<std::string, bool>* varIsString) const {
        static const std::map<std::string, bool> empty;
        const auto& vs = varIsString ? *varIsString : empty;
        if (auto s = tryFoldStringLiteralChain(n, vs)) return s;
        if (auto s = tryFoldStrMethodToRawString(n, varIsString)) return s;
        if (n.type == AstNode::Type::CryptoCall && (n.value == "hex_encode" || n.value == "hex_decode") &&
            !n.children.empty()) {
            return tryFoldCryptoHex(n.value, n.children[0], varIsString);
        }
        return std::nullopt;
    }

    std::optional<std::string> tryFoldStrMethodToExpr(const AstNode& e,
                                                      const std::map<std::string, bool>* varIsString) const {
        if (e.type != AstNode::Type::StrMethod || e.children.empty()) return std::nullopt;
        if (auto raw = tryFoldStrMethodToRawString(e, varIsString)) {
            return emitCppStringValue(*raw);
        }
        const std::string& m = e.value;
        if (m == "split" || m == "tokens") return std::nullopt;
        auto recv = tryFoldStrReceiver(e.children[0], varIsString);
        if (!recv) return std::nullopt;
        std::string s = *recv;
        if (m == "len") return std::to_string(static_cast<int>(s.size()));
        if (e.children.size() < 2) return std::nullopt;
        auto a0 = tryFoldStrReceiver(e.children[1], varIsString);
        if (m == "contains") {
            if (!a0) return std::nullopt;
            return s.find(*a0) != std::string::npos ? "true" : "false";
        }
        if (m == "starts_with") {
            if (!a0) return std::nullopt;
            return (s.size() >= a0->size() && s.compare(0, a0->size(), *a0) == 0) ? "true" : "false";
        }
        if (m == "ends_with") {
            if (!a0) return std::nullopt;
            return (s.size() >= a0->size() && s.compare(s.size() - a0->size(), a0->size(), *a0) == 0) ? "true" : "false";
        }
        if (m == "index_of") {
            if (!a0) return std::nullopt;
            size_t from = 0;
            if (e.children.size() > 2) {
                auto f = tryFoldIntLiteral(e.children[2]);
                if (!f) return std::nullopt;
                if (*f > 0) from = static_cast<size_t>(*f);
                if (from > s.size()) return "-1";
            }
            size_t p = s.find(*a0, from);
            return p == std::string::npos ? "-1" : std::to_string(static_cast<int>(p));
        }
        if (m == "last_index_of") {
            if (!a0) return std::nullopt;
            size_t p = s.rfind(*a0);
            return p == std::string::npos ? "-1" : std::to_string(static_cast<int>(p));
        }
        if (m == "count") {
            if (!a0) return std::nullopt;
            if (a0->empty()) return "0";
            int c = 0;
            for (size_t i = 0; (i = s.find(*a0, i)) != std::string::npos; i += a0->size()) c++;
            return std::to_string(c);
        }
        return std::nullopt;
    }

    // Records which gfx feature group a call reaches, so gfxRuntimeCpp can emit only
    // those (see GfxNeed in GfxRuntime.hpp). Only the program's own calls are recorded
    // here; the runtime's internal dependencies -- a blit needing the image table, a
    // filled circle needing the ellipse maths -- are closed over in Modules.hpp and
    // gfxRuntimeCpp respectively.
    //
    // open/close/closed/poll/present/clear/fullscreen need no flag: they are always
    // emitted. Anything not listed below is a call that reaches only core.
    // std/gfx3d's slicing, which is only ever about sound. The drawing half is
    // one block that comes as it is; these two flags decide whether the shared
    // sound stack is emitted at all, and they are the gfx3d half of the answer
    // -- Modules.hpp ors them with gfx's, because there is one mixer for both.
    static void noteGfx3dUsage(const AstNode& n, Modules::CppUsage& cppUsage) {
        const std::string& fn = n.value;
        if (fn == "ellipsoid") {
            cppUsage.gfx3dEllipsoid = true;
        } else if (fn == "model" || fn == "draw" || fn == "model_tris") {
            cppUsage.gfx3dModel = true;
        } else if (fn == "texture" || fn == "use") {
            // The image decoder, and on Windows and macOS the system codecs
            // behind it: a program that never loads a texture carries neither.
            cppUsage.gfx3dTexture = true;
            if (fn == "use" && n.children.size() == 2) cppUsage.gfx3dTile = true;
        } else if (fn == "threads") {
            // The same pool as gfx.threads.
            cppUsage.gfxThreads = true;
        } else if (fn == "weather" || fn == "wind") {
            // Weather closes the distance in with gfx3d.fog's machinery.
            cppUsage.gfx3dWeather = true;
            cppUsage.gfx3dFog = true;
        } else if (fn == "terrain" || fn == "ground") {
            // A terrain is a model in the world's coordinates, as a merge
            // is, built from a texture's pixels.
            cppUsage.gfx3dTerrain = true;
            cppUsage.gfx3dMerge = true;
            cppUsage.gfx3dModel = true;
            cppUsage.gfx3dTexture = true;
        } else if (fn == "merge" || fn == "merged") {
            // The merged shape is a model, drawn by gfx3d.draw.
            cppUsage.gfx3dMerge = true;
            cppUsage.gfx3dModel = true;
        } else if (fn == "relief") {
            // Drawn by the shadow's receiver shader, so that comes too; a
            // program with no gfx3d.shadow call never takes a shadow with it.
            cppUsage.gfx3dRelief = true;
            cppUsage.gfx3dShadow = true;
            cppUsage.gfx3dTexture = true;
        } else if (fn == "audio" || fn == "sample" || fn == "audio_queued" ||
            fn == "audio_flush") {
            cppUsage.gfx3dAudio = true;
        } else if (fn == "pads" || fn == "pad" || fn == "pad_pressed" ||
                   fn == "pad_axis") {
            // The shared gamepad reader, and on Windows the XInput DLL it
            // loads: a program that draws in 3D and reads no pad has neither.
            cppUsage.gfx3dPad = true;
        } else if (fn == "antialias") {
            cppUsage.gfx3dAa = true;
        } else if (fn == "cursor" || fn == "mouse_lock" || fn == "mouse_dx" ||
                   fn == "mouse_dy") {
            cppUsage.gfx3dMouseLook = true;
        } else if (fn == "save") {
            cppUsage.gfx3dSave = true;
        } else if (fn == "gltf" || fn == "model_texture" || fn == "clips" || fn == "clip" ||
                   fn == "clip_length" || fn == "pose") {
            // A glTF model is a model, and its picture is a texture.
            cppUsage.gfx3dGltf = true;
            cppUsage.gfx3dModel = true;
            cppUsage.gfx3dTexture = true;
        } else if (fn == "fog") {
            cppUsage.gfx3dFog = true;
        } else if (fn == "mirror") {
            cppUsage.gfx3dMirror = true;
        } else if (fn == "shadow") {
            cppUsage.gfx3dShadow = true;
        } else if (fn == "lamp") {
            cppUsage.gfx3dLamp = true;
        } else if (fn == "glint") {
            cppUsage.gfx3dGlint = true;
        } else if (fn == "bloom") {
            cppUsage.gfx3dBloom = true;
        } else if (fn == "rays") {
            cppUsage.gfx3dRays = true;
        } else if (fn == "exposure" || fn == "grade" || fn == "vignette") {
            cppUsage.gfx3dGrade = true;
        } else if (fn == "renderer") {
            cppUsage.gfx3dRendererAsked = true;
            // SPIR-V is only for a name written as Vulkan in the source.
            // The default window is legacy OpenGL, and a name built at run
            // time is not a reason to install the Vulkan SDK. Taken one call
            // at a time rather than last-wins: naming Vulkan anywhere is enough.
            if (!n.children.empty() &&
                n.children[0].type == AstNode::Type::ExprStringLiteral) {
                std::string want = n.children[0].value;
                for (char& c : want) {
                    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                }
                if (want.compare(0, 6, "vulkan") == 0)
                    cppUsage.gfx3dMayUseVulkan = true;
            }
        } else if (fn == "shader" || fn == "use_shader" || fn == "shader_set" ||
                   fn == "shader_error") {
            // Both paths written out? Then NexaC can compile them for Vulkan.
            // A path built at runtime is the program's own business.
            if (fn == "shader" && n.children.size() >= 2 &&
                n.children[0].type == AstNode::Type::ExprStringLiteral &&
                n.children[1].type == AstNode::Type::ExprStringLiteral) {
                cppUsage.gfx3dShaderFiles.emplace_back(n.children[0].value, n.children[1].value);
            }
            // The shader table, the file reader and the driver's info logs: a
            // program drawing with the built-in shader carries none of them.
            cppUsage.gfx3dShader = true;
        } else if (fn == "rumble") {
            cppUsage.gfx3dPadRumble = true;
        } else if (fn == "sound" || fn == "play" || fn == "loop" ||
                   fn == "stop" || fn == "volume") {
            // Both forms of gfx3d.volume pull the mixer in, for the reason
            // gfx.volume does: a master volume with nothing to scale would be
            // a reader of nothing.
            cppUsage.gfx3dSound = true;
        }
    }

    static void noteGfxUsage(const AstNode& n, Modules::CppUsage& cppUsage) {
        const std::string& fn = n.value;
        // gfx.alpha(v) is the setter, which gfx.open calls itself; gfx.alpha() is the
        // reader, and only that needs emitting.
        if (fn == "alpha") {
            if (n.children.empty()) cppUsage.gfxAlpha = true;
        } else if (fn == "plot") {
            cppUsage.gfxPlot = true;
        } else if (fn == "get") {
            cppUsage.gfxGet = true;
        } else if (fn == "fill" || fn == "rect" || fn == "fill_circle" ||
                   fn == "fill_ellipse" || fn == "fill_tri" || fn == "fill_poly") {
            cppUsage.gfxShapesFill = true;
        } else if (fn == "circle" || fn == "ellipse" || fn == "tri" || fn == "poly") {
            cppUsage.gfxShapesOutline = true;
        } else if (fn == "arc") {
            cppUsage.gfxArc = true;
        } else if (fn == "pie") {
            cppUsage.gfxPie = true;
        } else if (fn == "round_rect") {
            cppUsage.gfxRoundRect = true;
        } else if (fn == "fill_round_rect") {
            cppUsage.gfxFillRoundRect = true;
        } else if (fn == "smooth") {
            cppUsage.gfxSmooth = true;
        } else if (fn == "line") {
            // An eighth argument is the thickness, which is a different rasterizer.
            if (n.children.size() >= 8) cppUsage.gfxLineThick = true;
            else cppUsage.gfxLine = true;
        } else if (fn == "text" || fn == "text_size" || fn == "text_width" ||
                   fn == "text_height") {
            cppUsage.gfxText = true;
        } else if (fn == "mouse" || fn == "mouse_x" || fn == "mouse_y") {
            cppUsage.gfxMouse = true;
        } else if (fn == "key" || fn == "pressed" || fn == "released") {
            // gfx.key() is a live read every backend but the browser answers on
            // the spot; gfx.pressed/gfx.released compare this frame with the
            // last and need the snapshots, the name table and the pass over it
            // that gfx.poll() makes. The closure in Modules.hpp makes the edge
            // readers pull the live one in, since a snapshot is taken by asking
            // it once per name.
            cppUsage.gfxKeys = true;
            if (fn != "key") cppUsage.gfxKeyEdge = true;
        } else if (fn == "typed") {
            cppUsage.gfxTyped = true;
        } else if (fn == "wheel" || fn == "wheel_x") {
            cppUsage.gfxWheel = true;
        } else if (fn == "rumble") {
            cppUsage.gfxPadRumble = true;
        } else if (fn == "pads" || fn == "pad" || fn == "pad_pressed" || fn == "pad_axis") {
            cppUsage.gfxPad = true;
        } else if (fn == "image" || fn == "decode") {
            cppUsage.gfxImage = true;
        } else if (fn == "blit") {
            // A path blit loads the file itself, and which overload a gfx.blit takes is
            // not known until the third argument's type is inferred, well after this
            // scan. Counting every blit as a load costs nothing: a handle blit has to
            // get its handle from gfx.image or gfx.decode, which set the flag anyway.
            cppUsage.gfxImage = true;
            cppUsage.gfxBlit = true;
        } else if (fn == "blit_rot") {
            // Same reasoning as gfx.blit: the path overload loads the file
            // itself, and which overload this is resolves too late to tell.
            cppUsage.gfxImage = true;
            cppUsage.gfxBlitRot = true;
        } else if (fn == "icon") {
            cppUsage.gfxImage = true;
            cppUsage.gfxIcon = true;
        } else if (fn == "cursor") {
            cppUsage.gfxCursor = true;
        } else if (fn == "image_w" || fn == "image_h") {
            cppUsage.gfxImageStore = true;
        } else if (fn == "upload") {
            cppUsage.gfxUpload = true;
            cppUsage.gfxImageStore = true;
        } else if (fn == "save") {
            cppUsage.gfxSave = true;
        } else if (fn == "opendialog" || fn == "openfile") {
            cppUsage.gfxOpenDialog = true;
        } else if (fn == "drop") {
            cppUsage.gfxDrop = true;
        } else if (fn == "audio" || fn == "sample" || fn == "audio_queued" ||
                   fn == "audio_flush") {
            cppUsage.gfxAudio = true;
        } else if (fn == "sound" || fn == "play" || fn == "loop" ||
                   fn == "stop" || fn == "volume") {
            // The master volume is part of the mixer rather than draw state, so
            // unlike gfx.alpha both forms of gfx.volume pull the mixer in: a
            // volume with nothing to scale would be a reader of nothing.
            cppUsage.gfxSound = true;
        } else if (fn == "resize" || fn == "width" || fn == "height" ||
                   fn == "scale" || fn == "title") {
            cppUsage.gfxWindow = true;
        } else if (fn == "borderless") {
            // Both forms: unlike gfx.alpha, the reader is the only thing that
            // can answer, because nothing else in the runtime takes a frame
            // off and so there is no state to read without this call.
            cppUsage.gfxBorderless = true;
        } else if (fn == "ontop") {
            // Both forms again, and for the same reason: the field is always
            // emitted, but the only thing that ever writes it is this call.
            cppUsage.gfxOntop = true;
        } else if (fn == "threads") {
            cppUsage.gfxThreads = true;
        } else if (fn == "transparent") {
            // And a third time, with more riding on it: this flag is what the
            // X11 window's visual is chosen from, so a program that only ever
            // *asks* whether it is transparent still has to get the window
            // that could have been -- gfx.open runs long before the question.
            cppUsage.gfxTransparent = true;
        }
    }

    static bool cryptoArgIsLiteral(const AstNode& a) {
        return a.type == AstNode::Type::ExprStringLiteral ||
               a.type == AstNode::Type::ExprBoolLiteral ||
               a.type == AstNode::Type::ExprIntLiteral ||
               a.type == AstNode::Type::ExprCharLiteral;
    }

    static std::string cryptoHexEncodeBytes(const std::string& s) {
        static const char* hex = "0123456789abcdef";
        std::string out;
        out.resize(s.size() * 2);
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            out[i * 2] = hex[c >> 4];
            out[i * 2 + 1] = hex[c & 0xF];
        }
        return out;
    }

    static std::string cryptoHexDecodeBytes(const std::string& hex) {
        auto nib = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        if (hex.size() % 2 != 0) return std::string();
        std::string out;
        out.resize(hex.size() / 2);
        for (size_t i = 0; i < out.size(); ++i) {
            int hi = nib(hex[i * 2]);
            int lo = nib(hex[i * 2 + 1]);
            if (hi < 0 || lo < 0) return std::string();
            out[i] = static_cast<char>((hi << 4) | lo);
        }
        return out;
    }

    static std::string cryptoLiteralBytes(const AstNode& a) {
        if (a.type == AstNode::Type::ExprStringLiteral) return a.value;
        if (a.type == AstNode::Type::ExprBoolLiteral) return a.value;
        if (a.type == AstNode::Type::ExprIntLiteral) return a.value;
        if (a.type == AstNode::Type::ExprCharLiteral) return a.value;
        return std::string();
    }

    std::optional<std::string> tryFoldCryptoHex(const std::string& fn, const AstNode& arg,
                                               const std::map<std::string, bool>* varIsString) const {
        std::string bytes;
        if (cryptoArgIsLiteral(arg)) {
            bytes = cryptoLiteralBytes(arg);
        } else {
            static const std::map<std::string, bool> empty;
            const auto& vs = varIsString ? *varIsString : empty;
            auto folded = tryFoldStringLiteralChain(arg, vs);
            if (!folded) return std::nullopt;
            bytes = *folded;
        }
        if (fn == "hex_encode") return cryptoHexEncodeBytes(bytes);
        if (fn == "hex_decode") return cryptoHexDecodeBytes(bytes);
        return std::nullopt;
    }

    std::optional<std::string> tryFoldStringLiteralChain(const AstNode& n,
                                                         const std::map<std::string, bool>& varIsString) const {
        if (n.type == AstNode::Type::ExprStringLiteral) return n.value;
        if (n.type == AstNode::Type::ExprAdd && n.children.size() >= 2 && exprIsString(n, varIsString)) {
            auto L = tryFoldStringLiteralChain(n.children[0], varIsString);
            auto R = tryFoldStringLiteralChain(n.children[1], varIsString);
            if (L && R) return *L + *R;
        }
        return std::nullopt;
    }

    // A string concat chain, emitted bare: `a + b + c`, not `((a + b) + c)`.
    // std::string's operator+ is left-associative too, so the nesting was pure
    // bracket depth — see emitBinaryChain. The std::string promotion only has
    // to happen once, at the head of the chain: everything after it is a
    // std::string + something, which is already a valid overload.
    std::string emitConcatChain(const AstNode& e,
                                const std::map<std::string, std::string>& varMap,
                                const std::map<std::string, bool>& varIsString,
                                const std::map<std::string, bool>& varIsFloat,
                                const std::map<std::string, bool>& varIsChar,
                                const std::map<std::string, bool>& varIsBool) {
        const AstNode& l = e.children[0];
        bool flatten = l.type == AstNode::Type::ExprAdd && l.children.size() >= 2
            && exprIsString(l, varIsString)
            && !tryFoldStringLiteralChain(l, varIsString).has_value();
        std::string out = flatten
            ? emitConcatChain(l, varMap, varIsString, varIsFloat, varIsChar, varIsBool)
            : asCppStdString(emitConcatOperand(l, varMap, varIsString, varIsFloat, varIsChar, varIsBool));
        out += " + ";
        out += emitConcatOperand(e.children[1], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        return out;
    }

    // The pieces of a string + chain, left to right: a + b is a string either way it is
    // grouped, so both sides open up. What folds to one literal stays one piece.
    void collectConcatParts(const AstNode& n, const std::map<std::string, bool>& varIsString,
                            std::vector<const AstNode*>& parts) const {
        if (n.type == AstNode::Type::ExprAdd && n.children.size() == 2 && exprIsString(n, varIsString) &&
            !tryFoldStringLiteralChain(n, varIsString).has_value()) {
            collectConcatParts(n.children[0], varIsString, parts);
            collectConcatParts(n.children[1], varIsString, parts);
            return;
        }
        parts.push_back(&n);
    }

    // Does anything under n name `name`? Erring on yes: any node whose value or
    // initValue is the name, a parameter of that name, or (inline C++ and asm, whose
    // text NexaC does not read) the name anywhere in the text.
    static bool astMentions(const AstNode& n, const std::string& name) {
        if (n.value == name || n.initValue == name) return true;
        for (const std::string& p : n.paramNames) if (p == name) return true;
        if ((n.type == AstNode::Type::InlineCpp || n.type == AstNode::Type::InlineAsm) &&
            n.value.find(name) != std::string::npos) {
            return true;
        }
        for (const AstNode& c : n.children) if (astMentions(c, name)) return true;
        for (const AstNode& d : n.paramDefaults) if (astMentions(d, name)) return true;
        return false;
    }

    // Anything that can read v after the statement it sits in has run: a defer (it
    // runs at the end of the block), a function literal (it can be kept and called
    // later), or &v (a pointer can be read later).
    static bool astMayReadLater(const AstNode& n, const std::string& name) {
        if ((n.type == AstNode::Type::Defer || n.type == AstNode::Type::ExprLambda ||
             n.type == AstNode::Type::ExprAddrOf) && astMentions(n, name)) {
            return true;
        }
        for (const AstNode& c : n.children) if (astMayReadLater(c, name)) return true;
        for (const AstNode& d : n.paramDefaults) if (astMayReadLater(d, name)) return true;
        return false;
    }

    // xs.push(v) where it is v's last use: v is a let of this block (so a loop's next
    // pass has a new one), nothing after the push in the block names it, and nothing
    // can read it later. Then v is moved into the list rather than copied: a string's
    // copy was ~250 bytes of code and an allocation a push.
    mutable std::set<const AstNode*> pushMoves_;
    void markPushMoves(const std::vector<AstNode>& kids) const {
        for (size_t i = 0; i < kids.size(); ++i) {
            const AstNode& st = kids[i];
            if (st.type != AstNode::Type::FnCall || st.initValue != "." || st.value != "push" ||
                st.children.size() != 2 || st.children[1].type != AstNode::Type::ExprVarRef) {
                continue;
            }
            const std::string& v = st.children[1].value;
            if (astMentions(st.children[0], v)) continue;
            bool declared = false;
            for (size_t j = 0; j < i; ++j) {
                if (kids[j].type == AstNode::Type::Variable && kids[j].value == v) declared = true;
            }
            if (!declared) continue;
            bool keep = false;
            for (size_t k = i + 1; k < kids.size() && !keep; ++k) keep = astMentions(kids[k], v);
            for (size_t k = 0; k < kids.size() && !keep; ++k) keep = astMayReadLater(kids[k], v);
            if (!keep) pushMoves_.insert(&st.children[1]);
        }
    }

    // A piece of __nexa_str_cat / __nexa_str_put: emitConcatOperand's choices, step for
    // step, but a number or a char is formatted into the piece itself (__nexa_sv_n is
    // std::to_string's overloads and text, __nexa_sv_g is __nexa_f2s's %g) rather than
    // into a std::string made and freed at every use.
    std::string emitCatPiece(const AstNode& child,
                             const std::map<std::string, std::string>& varMap,
                             const std::map<std::string, bool>& varIsString,
                             const std::map<std::string, bool>& varIsFloat,
                             const std::map<std::string, bool>& varIsChar,
                             const std::map<std::string, bool>& varIsBool) {
        if ((child.type == AstNode::Type::ExprAdd && exprIsString(child, varIsString)) || foreignText(child)) {
            return emitConcatOperand(child, varMap, varIsString, varIsFloat, varIsChar, varIsBool);
        }
        auto E = [&]() { return emitExpr(child, varMap, &varIsString, &varIsFloat, &varIsChar, &varIsBool); };
        if (child.type == AstNode::Type::ExprAdd) {
            return (exprIsFloat(child, varIsFloat) ? "__nexa_sv_g(" : "__nexa_sv_n(") + E() + ")";
        }
        if (exprIsString(child, varIsString) || exprProducesString(child)) return E();
        if (child.type == AstNode::Type::FnCall && inferExprNexaType(child) == "string") return E();
        if (exprIsFloat(child, varIsFloat) || nexaIsFloatType(inferExprNexaType(child))) return "__nexa_sv_g(" + E() + ")";
        if (exprIsChar(child, varIsChar)) return "__nexa_sv_c(" + E() + ")";
        if (exprIsBool(child, varIsBool)) return "((" + E() + ") ? \"true\" : \"false\")";
        return "__nexa_sv_n(" + E() + ")";
    }

    std::string emitConcatOperand(const AstNode& child,
                                  const std::map<std::string, std::string>& varMap,
                                  const std::map<std::string, bool>& varIsString,
                                  const std::map<std::string, bool>& varIsFloat,
                                  const std::map<std::string, bool>& varIsChar,
                                  const std::map<std::string, bool>& varIsBool) {
        const std::map<std::string, bool>* pStr = &varIsString;
        const std::map<std::string, bool>* pFl = &varIsFloat;
        const std::map<std::string, bool>* pCh = &varIsChar;
        const std::map<std::string, bool>* pBo = &varIsBool;
        if (child.type == AstNode::Type::ExprAdd && exprIsString(child, varIsString)) {
            if (auto folded = tryFoldStringLiteralChain(child, varIsString)) {
                return emitCppStringValue(*folded);
            }
            // Three pieces or more: one call that sizes the result, allocates once and
            // copies each piece in. A chain of + made a temporary at each step, inlined:
            // ~460 bytes a use on Windows, 1.2KB on Linux, and an allocation a step.
            std::vector<const AstNode*> parts;
            collectConcatParts(child, varIsString, parts);
            if (parts.size() >= 3) {
                std::string s = useStr("cat") + "({";
                for (size_t i = 0; i < parts.size(); ++i) {
                    if (i) s += ", ";
                    s += emitCatPiece(*parts[i], varMap, varIsString, varIsFloat, varIsChar, varIsBool);
                }
                return s + "})";
            }
            return "(" + emitConcatChain(child, varMap, varIsString, varIsFloat, varIsChar, varIsBool) + ")";
        }
        if (foreignText(child)) return "__nexa_text(" + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
        if (child.type == AstNode::Type::ExprAdd) {
            if (exprIsFloat(child, varIsFloat)) {
                return "__nexa_f2s(" + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
            }
            return "std::to_string(" + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
        }
        if (exprIsString(child, varIsString) || exprProducesString(child)) {
            return emitExpr(child, varMap, pStr, pFl, pCh, pBo);
        }
        if (child.type == AstNode::Type::FnCall && inferExprNexaType(child) == "string") {
            return emitExpr(child, varMap, pStr, pFl, pCh, pBo);
        }
        // A float from a call, an index or a ?: as well as from a name: "x " + f() prints
        // 12 as `let a = f(); "x " + a` does, not std::to_string's 12.000000.
        if (exprIsFloat(child, varIsFloat) || nexaIsFloatType(inferExprNexaType(child))) {
            return "__nexa_f2s(" + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
        }
        if (exprIsChar(child, varIsChar)) {
            return "std::string(1, " + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
        }
        if (exprIsBool(child, varIsBool)) {
            std::string v = emitExpr(child, varMap, pStr, pFl, pCh, pBo);
            return "std::string(" + v + " ? \"true\" : \"false\")";
        }
        return "std::to_string(" + emitExpr(child, varMap, pStr, pFl, pCh, pBo) + ")";
    }

    // ---- inline_asm! -------------------------------------------------------------------

    // How an operand of Nexa type `t` is held and written: the register class, and how the
    // text names it. "" when the type cannot be an operand.
    static bool asmOperandClass(const std::string& t, std::string& reg, std::string& ref) {
        if (t == "float") { reg = "__NEXA_ASM_FREG"; ref = "__NEXA_ASM_F64"; return true; }
        if (t == "float32") { reg = "__NEXA_ASM_FREG"; ref = "__NEXA_ASM_F32"; return true; }
        reg = "\"r\"";
        if (t == "long" || t == "unsigned long" || t == "size_t" || isPointerType(t)) {
            ref = "\"%\"";
            return true;
        }
        if (nexaIsIntegerType(t) || t == "bool") { ref = "__NEXA_ASM_R32"; return true; }
        return false;
    }

    static bool asmIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
    static bool asmIdentChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }

    // The block's lines, with // comments and blank lines gone and the ends trimmed.
    static std::vector<std::string> asmLines(const std::string& body) {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= body.size()) {
            size_t nl = body.find('\n', start);
            std::string line = body.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
            bool inStr = false;
            for (size_t i = 0; i < line.size(); ++i) {
                if (line[i] == '"' && (i == 0 || line[i - 1] != '\\')) inStr = !inStr;
                if (!inStr && line[i] == '/' && i + 1 < line.size() && line[i + 1] == '/') { line.resize(i); break; }
            }
            size_t a = line.find_first_not_of(" \t\r");
            size_t b = line.find_last_not_of(" \t\r");
            if (a != std::string::npos) lines.push_back(line.substr(a, b - a + 1));
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
        return lines;
    }

    // The {word}s a block writes, for the check that each one is an operand.
    static std::vector<std::string> asmBraceNames(const std::string& body) {
        std::vector<std::string> names;
        for (size_t i = 0; i + 1 < body.size(); ++i) {
            if (body[i] == '{' && body[i + 1] == '{') { ++i; continue; }
            if (body[i] != '{' || !asmIdentStart(body[i + 1])) continue;
            size_t j = i + 1;
            while (j < body.size() && asmIdentChar(body[j])) ++j;
            if (j < body.size() && body[j] == '}') names.push_back(body.substr(i + 1, j - i - 1));
        }
        return names;
    }

    // The text as a run of C string literals and the operand macros between them. In a
    // function (extended asm): {name} is the operand, % is written %%, and a label the
    // block defines is made unique to this asm statement with %=, so the compiler may
    // inline or unroll it. At file scope (basic asm) the text is taken as it is.
    std::string asmTemplate(const AstNode& n, bool extended) const {
        std::map<std::string, std::string> ref;
        for (size_t i = 0; i < n.paramNames.size(); ++i) {
            std::string reg, r;
            const std::string& kt = n.paramTypes[i];
            const size_t colon = kt.find(':');
            asmOperandClass(colon == std::string::npos ? std::string("int") : kt.substr(colon + 1), reg, r);
            ref[n.paramNames[i]] = r;
        }
        const std::vector<std::string> lines = asmLines(n.value);
        std::set<std::string> labels;
        if (extended) {
            for (const std::string& l : lines) {
                size_t j = 0;
                if (l.empty() || !asmIdentStart(l[0])) continue;
                while (j < l.size() && asmIdentChar(l[j])) ++j;
                if (j < l.size() && l[j] == ':') labels.insert(l.substr(0, j));
            }
        }
        std::string out;     // C++: "..." MACRO "..."
        std::string lit;     // the literal being built
        auto flush = [&]() { out += "\"" + lit + "\""; lit.clear(); };
        for (size_t li = 0; li < lines.size(); ++li) {
            const std::string& l = lines[li];
            if (li) lit += "\\n\\t";
            bool sawWord = false;  // the first word of a statement is its mnemonic, never a label use
            bool inStr = false;
            for (size_t i = 0; i < l.size(); ++i) {
                const char c = l[i];
                if (c == '"') {
                    if (!(i > 0 && l[i - 1] == '\\')) inStr = !inStr;  // .ascii "a\"b"
                    lit += "\\\"";
                    continue;
                }
                if (c == '\\') { lit += "\\\\"; continue; }
                if (c == '%') { lit += extended ? "%%" : "%"; continue; }
                if (inStr) { lit += c; continue; }
                if (extended && c == '{' && i + 1 < l.size() && l[i + 1] == '{') { lit += '{'; ++i; continue; }
                if (extended && c == '}' && i + 1 < l.size() && l[i + 1] == '}') { lit += '}'; ++i; continue; }
                if (extended && c == '{' && i + 1 < l.size() && asmIdentStart(l[i + 1])) {
                    size_t j = i + 1;
                    while (j < l.size() && asmIdentChar(l[j])) ++j;
                    const std::string name = l.substr(i + 1, j - i - 1);
                    auto it = ref.find(name);
                    if (j < l.size() && l[j] == '}' && it != ref.end()) {
                        if (it->second == "\"%\"") {
                            lit += "%[" + name + "]";
                        } else {
                            flush();
                            out += " " + it->second + " ";
                            lit += "[" + name + "]";
                        }
                        i = j;
                        sawWord = true;
                        continue;
                    }
                }
                if (asmIdentStart(c) && (i == 0 || !asmIdentChar(l[i - 1])) && (i == 0 || l[i - 1] != '.')) {
                    size_t j = i;
                    while (j < l.size() && asmIdentChar(l[j])) ++j;
                    const std::string word = l.substr(i, j - i);
                    const bool defines = i == 0 && j < l.size() && l[j] == ':';
                    if (labels.count(word) && (defines || sawWord)) {
                        lit += ".Lnexa_" + word + "_%=";
                    } else {
                        lit += word;
                    }
                    if (!defines) sawWord = true;
                    i = j - 1;
                    continue;
                }
                if (c == ';') sawWord = false;  // a second statement on the line
                lit += c;
            }
        }
        const bool intel = n.declType != "att";
        std::string text = "\"" + lit + "\"";
        if (!out.empty()) text = out + " " + text;
        if (intel && extended) text = "__NEXA_ASM_INTEL " + text + " __NEXA_ASM_ATT";
        if (intel && !extended) text = "__NEXA_ASM_FS_INTEL " + text + " __NEXA_ASM_FS_ATT";
        return text;
    }

    void emitInlineAsm(std::ostringstream& out, const AstNode& n, const std::map<std::string, std::string>& varMap,
                       const std::string& indent) {
        std::string outs, ins;
        for (size_t i = 0; i < n.paramNames.size(); ++i) {
            const std::string& kt = n.paramTypes[i];
            const size_t colon = kt.find(':');
            const std::string kind = kt.substr(0, colon);
            std::string reg, r;
            asmOperandClass(colon == std::string::npos ? std::string("int") : kt.substr(colon + 1), reg, r);
            // out may not share a register with an input (it can be written before every
            // input is read); inout is one register, read and written.
            const std::string prefix = kind == "out" ? "\"=&\" " : kind == "inout" ? "\"+\" " : "";
            const std::string one = "[" + n.paramNames[i] + "] " + prefix + reg + " (" +
                                    cppVarName(varMap, n.paramNames[i]) + ")";
            std::string& list = kind == "in" ? ins : outs;
            list += (list.empty() ? "" : ", ") + one;
        }
        std::string clobbers = "\"cc\", \"memory\"";
        size_t at = 0;
        while (at < n.initValue.size()) {
            size_t comma = n.initValue.find(',', at);
            if (comma == std::string::npos) comma = n.initValue.size();
            clobbers += ", \"" + n.initValue.substr(at, comma - at) + "\"";
            at = comma + 1;
        }
        out << indent << "__asm__ volatile(" << asmTemplate(n, true) << "\n" << indent << "    : " << outs
            << "\n" << indent << "    : " << ins << "\n" << indent << "    : " << clobbers << ");\n";
    }

    // File-scope / namespace-scope C++ (no wrapping braces); required for top-level inline_cpp! with functions or main().
    void emitInlineCppFileScope(std::ostringstream& out, const std::string& body) {
        if (body.empty()) return;
        size_t start = 0;
        while (start < body.size()) {
            size_t nl = body.find('\n', start);
            if (nl == std::string::npos) {
                std::string line = body.substr(start);
                while (!line.empty() && line.back() == '\r') line.pop_back();
                out << line << "\n";
                break;
            }
            std::string line = body.substr(start, nl - start);
            while (!line.empty() && line.back() == '\r') line.pop_back();
            out << line << "\n";
            start = nl + 1;
        }
    }

    void emitInlineCppRaw(std::ostringstream& out, const std::string& body, const std::string& indent) {
        out << indent << "{\n";
        if (body.empty()) {
            out << indent << "}\n";
            return;
        }
        size_t start = 0;
        while (start < body.size()) {
            size_t nl = body.find('\n', start);
            if (nl == std::string::npos) {
                std::string line = body.substr(start);
                while (!line.empty() && line.back() == '\r') line.pop_back();
                out << indent << "    " << line << "\n";
                break;
            }
            std::string line = body.substr(start, nl - start);
            while (!line.empty() && line.back() == '\r') line.pop_back();
            out << indent << "    " << line << "\n";
            start = nl + 1;
        }
        out << indent << "}\n";
    }

    // String literals (and compile-time folds of them, e.g. "AB".lower() or
    // crypto.hex_encode("AB")) are emitted as bare C++ literals of type const char[N] so
    // that the common cases stay allocation-free. Any context that calls a std::string
    // member on the result, or adds two of them together, has to promote first —
    // `("a" + "b")` and `("abc").size()` are both ill-formed C++.
    static bool isBareCppStringLiteral(const std::string& emitted) {
        return !emitted.empty() && emitted[0] == '"';
    }

    static std::string asCppStdString(const std::string& emitted) {
        return isBareCppStringLiteral(emitted) ? "std::string(" + emitted + ")" : emitted;
    }

    std::string emitCppStringValue(const std::string& s) const {
        std::string esc = escapeString(s);
        if (s.find('\0') != std::string::npos) {
            return "std::string(\"" + esc + "\", " + std::to_string(s.size()) + ")";
        }
        return "\"" + esc + "\"";
    }

    std::string escapeString(const std::string& s) const {
        std::string out;
        bool hexPending = false;
        auto isHexDigit = [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
        };
        for (unsigned char c : s) {
            if (c == '\\') {
                out += "\\\\";
                hexPending = false;
            } else if (c == '"') {
                out += "\\\"";
                hexPending = false;
            } else if (c == '\n') {
                out += "\\n";
                hexPending = false;
            } else if (c == '\t') {
                out += "\\t";
                hexPending = false;
            } else if (c == '\r') {
                out += "\\r";
                hexPending = false;
            } else if (c < 32 || c >= 127) {
                char buf[8];
                snprintf(buf, sizeof(buf), "\\x%02X", c);
                out += buf;
                hexPending = true;
            } else {
                // C++ \x consumes every following hex digit. "\x89PNG" is one
                // value, not 0x89 + "PNG" — P is a hex digit. Close the literal.
                if (hexPending && isHexDigit(c)) out += "\"\"";
                out += static_cast<char>(c);
                hexPending = false;
            }
        }
        return out;
    }
};

}  // namespace nexa
